// w64devkit Tools: Library Installer
//
// Native Windows GUI (libui-ng) that installs C/C++ libraries into a
// w64devkit prefix by running the shell installers in scripts/. See README.md
// for the build, usage, and trust model.

#include "ui.h"

#include <windows.h>
#include <process.h>

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <functional>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace {

// ---- Output pane limits ---------------------------------------------------

constexpr std::size_t kOutputTrimAt = 25000;   // trim once the pane exceeds this
constexpr std::size_t kOutputKeepAt = 20000;   // bytes kept after a trim
constexpr std::size_t kPendingLimit = 256 * 1024;  // worker -> UI backlog cap
constexpr DWORD kUiDrainGraceMs = 5000;        // worker waits this long for the UI
constexpr DWORD kWorkerJoinMs = 3000;          // UI joins the worker for this long
constexpr DWORD kInstalledLockMs = 5000;       // cross-process state lock budget

// ---- Catalog model --------------------------------------------------------

struct Library {
    std::string name;          // stable identifier used by #deps:
    std::string version;       // #version:, may be empty
    std::string desc;          // #desc:
    std::string deps;          // normalized comma separated identifiers
    std::wstring script;       // absolute path to scripts/install_<x>.sh
    int level = 0;             // dependency level, 0 = no dependencies
};

struct Test {
    std::string desc;          // #desc:
    std::string deps;          // normalized comma separated library names
    std::wstring script;       // absolute path to tests/test_<x>.sh
};

// One package the worker has to install; captured before the thread starts so
// the worker never reads catalog state that the UI thread can still mutate.
struct JobItem {
    std::string name;
    std::string version;
    std::wstring script;
    bool isTest = false;
};

struct InstallJob {
    std::vector<JobItem> order;
    std::wstring prefix;        // canonical absolute install prefix
    std::wstring toolchainBin;  // directory holding bash.exe/sh.exe and gcc
    std::wstring iniPath;       // absolute path to res/installed.ini
    bool forceUpdate = false;
};

// ---- Catalogs -------------------------------------------------------------

std::vector<Library> libs;
std::vector<int> selected;               // 0/1 flags, indexed like libs
std::vector<Test> tests;
std::vector<int> testSelected;           // 0/1 flags, indexed like tests

std::wstring appDir;                     // executable directory, trailing separator
std::string appDirUtf8;                  // same directory, for display only

// ---- UI controls ----------------------------------------------------------

uiWindow *window = nullptr;
uiEntry *prefixEntry = nullptr;
uiEntry *filterEntry = nullptr;
uiEntry *testFilterEntry = nullptr;
uiTable *libTable = nullptr;
uiTableModel *libTableModel = nullptr;
uiTable *testTable = nullptr;
uiTableModel *testTableModel = nullptr;
uiCheckbox *forceUpdateCb = nullptr;
uiButton *installBtn = nullptr;
uiButton *buildTestBtn = nullptr;
uiMultilineEntry *outputPane = nullptr;

std::string libFilter;
std::vector<int> libFilteredIndices;     // visible row -> catalog index
int lastLibRowCount = 0;

std::string testFilter;
std::vector<int> testFilteredIndices;
int lastTestRowCount = 0;

std::string displayedLog;                // UI-side mirror of the output pane
bool windowDestroyed = false;

// ---- Job state ------------------------------------------------------------

bool jobActive = false;                  // UI thread only
bool closeWhenIdle = false;              // UI thread only
bool jobOutcomeOk = false;               // UI thread only, set by drainOutput
bool buttonsAlive = false;               // installBtn/buildTestBtn still exist
HANDLE workerThread = nullptr;           // UI thread only
HANDLE jobObject = nullptr;              // may be null if jobs are unavailable
std::mutex jobLock;                      // orders cancellation against launch
std::atomic<bool> cancelRequested{false};
std::atomic<bool> jobChildUncontained{false};  // last child could not join the job

// Worker -> UI hand-off. Always posted with a null payload so a failed
// PostMessage can never leak memory, and bounded so a chatty build cannot
// grow the queue without limit.
std::mutex outLock;
std::string pendingOut;
bool drainQueued = false;
bool droppedNotice = false;
bool finishPending = false;
bool finishOk = false;
std::string finishMessage;
std::string workerUtf8Carry;             // worker thread only

// Headless mode (--run-script) writes straight to a log file instead of the
// UI queue; it exercises the same process runner without a window.
std::atomic<bool> headlessOutput{false};
std::FILE *headlessLog = nullptr;

// ---- Text helpers ---------------------------------------------------------

std::string wstrToUtf8(const std::wstring &in) {
    if (in.empty()) return std::string();
    const int need = WideCharToMultiByte(CP_UTF8, 0, in.c_str(), static_cast<int>(in.size()),
                                         nullptr, 0, nullptr, nullptr);
    if (need <= 0) return std::string();
    std::string out(static_cast<std::size_t>(need), '\0');
    WideCharToMultiByte(CP_UTF8, 0, in.c_str(), static_cast<int>(in.size()),
                        &out[0], need, nullptr, nullptr);
    return out;
}

// Returns false when the input is not valid UTF-8; callers must report that
// instead of substituting bytes that may name a different path.
bool utf8ToWstr(const std::string &in, std::wstring &out) {
    out.clear();
    if (in.empty()) return true;
    const int need = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, in.c_str(),
                                         static_cast<int>(in.size()), nullptr, 0);
    if (need <= 0) return false;
    out.resize(static_cast<std::size_t>(need));
    return MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, in.c_str(),
                               static_cast<int>(in.size()), &out[0], need) == need;
}

std::string asciiLower(std::string text) {
    for (char &c : text) {
        unsigned char u = static_cast<unsigned char>(c);
        if (u >= 'A' && u <= 'Z') c = static_cast<char>(u - 'A' + 'a');
    }
    return text;
}

std::string trimAscii(const std::string &in) {
    const std::size_t first = in.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return std::string();
    const std::size_t last = in.find_last_not_of(" \t\r\n");
    return in.substr(first, last - first + 1);
}

// ---- Safe Win32 path handling --------------------------------------------

// Returns an absolute path without a trailing separator. Fails rather than
// silently truncating when the caller passes something unusable.
bool toAbsolutePath(const std::wstring &in, std::wstring &out) {
    out.clear();
    if (in.empty()) return false;
    const DWORD need = GetFullPathNameW(in.c_str(), 0, nullptr, nullptr);
    if (need == 0) return false;
    std::wstring buffer(static_cast<std::size_t>(need), L'\0');
    const DWORD written = GetFullPathNameW(in.c_str(), need, &buffer[0], nullptr);
    if (written == 0 || written >= need) return false;
    buffer.resize(written);
    while (buffer.size() > 3 && (buffer.back() == L'\\' || buffer.back() == L'/'))
        buffer.pop_back();
    out = buffer;
    return true;
}

std::wstring stripTrailingSeparators(std::wstring path) {
    while (path.size() > 3 && (path.back() == L'\\' || path.back() == L'/'))
        path.pop_back();
    return path;
}

// Key used in res/installed.ini: forward slashes, ASCII lower case, no trailing
// slash. Windows path comparison is case-insensitive, so this is canonical.
std::string normalizeKeyString(std::string text) {
    std::replace(text.begin(), text.end(), '\\', '/');
    text = trimAscii(text);
    while (text.size() > 3 && text.back() == '/') text.pop_back();
    return asciiLower(text);
}

std::string prefixKey(const std::wstring &path) {
    std::wstring normalized = stripTrailingSeparators(path);
    std::replace(normalized.begin(), normalized.end(), L'\\', L'/');
    for (wchar_t &c : normalized) {
        if (c >= L'A' && c <= L'Z') c = static_cast<wchar_t>(c - L'A' + L'a');
    }
    return wstrToUtf8(normalized);
}

bool readFileBytes(const std::wstring &path, std::string &out) {
    out.clear();
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    char buffer[8192];
    bool ok = true;
    for (;;) {
        DWORD got = 0;
        if (!ReadFile(h, buffer, sizeof buffer, &got, nullptr)) { ok = false; break; }
        if (got == 0) break;
        out.append(buffer, got);
    }
    CloseHandle(h);
    return ok;
}

bool replaceFileAtomic(const std::wstring &path, const std::string &bytes) {
    const std::wstring temp = path + L".tmp";
    HANDLE h = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr,
                           CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    bool ok = true;
    std::size_t offset = 0;
    while (offset < bytes.size()) {
        const DWORD chunk = static_cast<DWORD>(std::min<std::size_t>(bytes.size() - offset, 1u << 20));
        DWORD wrote = 0;
        if (!WriteFile(h, bytes.data() + offset, chunk, &wrote, nullptr) || wrote == 0) {
            ok = false;
            break;
        }
        offset += wrote;
    }
    if (ok && !FlushFileBuffers(h)) ok = false;
    CloseHandle(h);
    if (!ok) {
        DeleteFileW(temp.c_str());
        return false;
    }
    if (!MoveFileExW(temp.c_str(), path.c_str(),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(temp.c_str());
        return false;
    }
    return true;
}

// ---- Installed package tracking -----------------------------------------
//
// Format: "<prefix-key>=<name>@<version> <name>@<version> ..." one line per
// prefix. Records are hints only: an entry with a different version than the
// catalog no longer suppresses the installer, and a failing write is reported.

std::string installedToken(const std::string &name, const std::string &version) {
    return version.empty() ? name : name + "@" + version;
}

std::unordered_set<std::string> parseInstalledLine(const std::string &line,
                                                   const std::string &key) {
    std::unordered_set<std::string> tokens;
    const std::size_t eq = line.find('=');
    if (eq == std::string::npos) return tokens;
    if (normalizeKeyString(line.substr(0, eq)) != key) return tokens;
    std::istringstream stream(line.substr(eq + 1));
    std::string token;
    while (stream >> token) tokens.insert(token);
    return tokens;
}

std::unordered_set<std::string> loadInstalled(const std::wstring &path,
                                              const std::string &key) {
    std::unordered_set<std::string> result;
    std::string bytes;
    if (!readFileBytes(path, bytes)) return result;
    std::size_t pos = 0;
    while (pos < bytes.size()) {
        std::size_t eol = bytes.find('\n', pos);
        if (eol == std::string::npos) eol = bytes.size();
        const auto line = parseInstalledLine(bytes.substr(pos, eol - pos), key);
        result.insert(line.begin(), line.end());
        pos = eol + 1;
    }
    return result;
}

// Serializes read-modify-write of the shared state file across processes, then
// publishes the new content with an atomic replace.
bool updateInstalledFile(const std::wstring &path, const std::string &key,
                         const std::string &token) {
    const std::wstring lockPath = path + L".lock";
    HANDLE lock = CreateFileW(lockPath.c_str(), GENERIC_READ | GENERIC_WRITE,
                              FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                              nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (lock == INVALID_HANDLE_VALUE) return false;

    OVERLAPPED overlapped{};
    bool locked = false;
    for (DWORD waited = 0; waited < kInstalledLockMs; waited += 50) {
        if (LockFileEx(lock, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY,
                       0, MAXDWORD, MAXDWORD, &overlapped)) {
            locked = true;
            break;
        }
        Sleep(50);
    }
    if (!locked) {
        CloseHandle(lock);
        return false;
    }

    std::string bytes;
    readFileBytes(path, bytes);
    std::vector<std::string> lines;
    bool found = false;
    std::size_t pos = 0;
    while (pos < bytes.size()) {
        std::size_t eol = bytes.find('\n', pos);
        if (eol == std::string::npos) eol = bytes.size();
        std::string line = bytes.substr(pos, eol - pos);
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t'))
            line.pop_back();
        pos = eol + 1;
        if (line.empty()) continue;
        const std::size_t eq = line.find('=');
        if (!found && eq != std::string::npos &&
            normalizeKeyString(line.substr(0, eq)) == key) {
            std::unordered_set<std::string> existing = parseInstalledLine(line, key);
            if (existing.insert(token).second) {
                std::string rebuilt = key + "=";
                for (const auto &entry : existing) {
                    if (rebuilt.size() > key.size() + 1) rebuilt += " ";
                    rebuilt += entry;
                }
                line = rebuilt;
            }
            found = true;
        }
        lines.push_back(line);
    }
    if (!found) lines.push_back(key + "=" + token);

    std::string updated;
    for (const auto &line : lines) {
        updated += line;
        updated += "\n";
    }

    const bool ok = replaceFileAtomic(path, updated);
    UnlockFileEx(lock, 0, MAXDWORD, MAXDWORD, &overlapped);
    CloseHandle(lock);
    return ok;
}

// ---- Metadata parsing -----------------------------------------------------

std::string getField(const std::string &content, const std::string &prefix) {
    std::istringstream stream(content);
    std::string line;
    while (std::getline(stream, line)) {
        if (line.rfind(prefix, 0) == 0) return trimAscii(line.substr(prefix.size()));
    }
    return std::string();
}

// Accepts "a b", "a,b", "a, b", "a;b" and trailing separators. The documented
// comma form is the common one, so whitespace must not be required.
std::vector<std::string> parseDeps(const std::string &raw) {
    std::vector<std::string> result;
    if (trimAscii(raw).empty() || trimAscii(raw) == "none") return result;
    std::string text = raw;
    for (char &c : text) {
        if (c == ',' || c == ';' || c == '\t' || c == '\r' || c == '\n') c = ' ';
    }
    std::istringstream stream(text);
    std::string token;
    while (stream >> token) result.push_back(token);
    return result;
}

std::string joinDeps(const std::vector<std::string> &deps) {
    std::string out;
    for (std::size_t i = 0; i < deps.size(); ++i) {
        if (i > 0) out += ", ";
        out += deps[i];
    }
    return out;
}

int findLibrary(const std::string &name) {
    for (std::size_t i = 0; i < libs.size(); ++i)
        if (libs[i].name == name) return static_cast<int>(i);
    return -1;
}

// Level assignment is O(V + E) in practice: names resolve through a map and
// each round only revisits unresolved entries.
void calculateLevels() {
    std::unordered_map<std::string, int> index;
    for (std::size_t i = 0; i < libs.size(); ++i) index.emplace(libs[i].name, static_cast<int>(i));

    std::vector<int> assigned(libs.size(), -1);
    bool changed = true;
    while (changed) {
        changed = false;
        for (std::size_t i = 0; i < libs.size(); ++i) {
            if (assigned[i] >= 0) continue;
            if (libs[i].deps.empty()) {
                assigned[i] = 0;
                changed = true;
                continue;
            }
            int maxDep = -1;
            bool resolved = true;
            for (const auto &dep : parseDeps(libs[i].deps)) {
                const auto it = index.find(dep);
                if (it == index.end() || assigned[static_cast<std::size_t>(it->second)] < 0) {
                    resolved = false;
                    break;
                }
                maxDep = std::max(maxDep, assigned[static_cast<std::size_t>(it->second)]);
            }
            if (resolved) {
                assigned[i] = maxDep + 1;
                changed = true;
            }
        }
    }
    for (std::size_t i = 0; i < libs.size(); ++i) {
        if (assigned[i] < 0) {
            std::fprintf(stderr, "warning: circular dependency for '%s'; using level 0\n",
                         libs[i].name.c_str());
            assigned[i] = 0;
        }
    }
    for (std::size_t i = 0; i < libs.size(); ++i) libs[i].level = assigned[i];
}

void initLibs() {
    const std::wstring pattern = appDir + L"scripts\\install_*.sh";
    WIN32_FIND_DATAW data{};
    HANDLE find = FindFirstFileW(pattern.c_str(), &data);
    if (find == INVALID_HANDLE_VALUE) {
        std::fprintf(stderr, "warning: no install scripts found next to the executable\n");
        return;
    }

    std::vector<Library> found;
    std::unordered_set<std::string> seen;
    do {
        if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        const std::wstring fileName(data.cFileName);
        if (fileName.size() <= 11) continue;

        Library lib;
        const std::wstring path = appDir + L"scripts\\" + fileName;
        std::string content;
        if (!readFileBytes(path, content)) {
            std::fprintf(stderr, "warning: cannot read %s\n", wstrToUtf8(path).c_str());
            continue;
        }

        lib.name = getField(content, "#name:");
        lib.version = getField(content, "#version:");
        lib.desc = getField(content, "#desc:");
        lib.deps = joinDeps(parseDeps(getField(content, "#deps:")));
        lib.script = path;

        if (lib.name.empty()) lib.name = wstrToUtf8(fileName.substr(8, fileName.size() - 11));
        if (!seen.insert(lib.name).second) {
            std::fprintf(stderr, "warning: duplicate library name '%s'; ignoring %s\n",
                         lib.name.c_str(), wstrToUtf8(fileName).c_str());
            continue;
        }
        found.push_back(lib);
    } while (FindNextFileW(find, &data));
    FindClose(find);

    libs = std::move(found);
    calculateLevels();
    std::sort(libs.begin(), libs.end(), [](const Library &a, const Library &b) {
        if (a.level != b.level) return a.level < b.level;
        return a.name < b.name;
    });

    selected.assign(libs.size(), 0);

    for (const auto &lib : libs) {
        for (const auto &dep : parseDeps(lib.deps)) {
            if (findLibrary(dep) < 0) {
                std::fprintf(stderr, "warning: library '%s' depends on unknown library '%s'\n",
                             lib.name.c_str(), dep.c_str());
            }
        }
    }
}

void initTests() {
    const std::wstring pattern = appDir + L"tests\\test_*.sh";
    WIN32_FIND_DATAW data{};
    HANDLE find = FindFirstFileW(pattern.c_str(), &data);
    if (find == INVALID_HANDLE_VALUE) {
        std::fprintf(stderr, "warning: no test scripts found next to the executable\n");
        return;
    }

    std::vector<Test> found;
    do {
        if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        Test test;
        test.script = appDir + L"tests\\" + data.cFileName;
        std::string content;
        if (!readFileBytes(test.script, content)) continue;
        test.desc = getField(content, "#desc:");
        test.deps = joinDeps(parseDeps(getField(content, "#deps:")));
        if (test.desc.empty()) test.desc = "Test for " + wstrToUtf8(data.cFileName);
        found.push_back(test);
    } while (FindNextFileW(find, &data));
    FindClose(find);

    std::sort(found.begin(), found.end(), [](const Test &a, const Test &b) {
        return a.script < b.script;
    });
    tests = std::move(found);
    testSelected.assign(tests.size(), 0);
}

// ---- Output pane ----------------------------------------------------------

std::size_t utf8SequenceLength(unsigned char lead) {
    if (lead < 0x80) return 1;
    if ((lead & 0xE0) == 0xC0) return 2;
    if ((lead & 0xF0) == 0xE0) return 3;
    if ((lead & 0xF8) == 0xF0) return 4;
    return 1;  // invalid lead byte; pass it through one byte at a time
}

// Script output is arbitrary bytes. Replace NULs (which would truncate the
// libui string) and hold back an incomplete trailing UTF-8 sequence so a chunk
// boundary cannot corrupt the display.
std::string sanitizeChunk(const std::string &chunk, std::string &carry) {
    std::string data = carry;
    carry.clear();
    data += chunk;

    std::size_t cut = data.size();
    if (!data.empty()) {
        std::size_t back = 0;
        std::size_t i = data.size();
        while (i > 0 && back < 4) {
            --i;
            ++back;
            const unsigned char c = static_cast<unsigned char>(data[i]);
            if ((c & 0xC0) == 0x80) continue;       // continuation byte
            if (utf8SequenceLength(c) > back) cut = i;
            break;
        }
    }

    std::string out;
    out.reserve(cut);
    for (std::size_t i = 0; i < cut; ++i) out.push_back(data[i] == '\0' ? ' ' : data[i]);
    if (cut < data.size()) carry = data.substr(cut);
    return out;
}

void appendToPane(const std::string &text) {
    if (text.empty() || !outputPane || windowDestroyed) return;
    displayedLog += text;
    if (displayedLog.size() > kOutputTrimAt) {
        std::size_t start = displayedLog.size() > kOutputKeepAt
                                ? displayedLog.size() - kOutputKeepAt
                                : 0;
        const std::size_t newline = displayedLog.find('\n', start);
        if (newline != std::string::npos && newline + 1 < displayedLog.size())
            start = newline + 1;
        while (start < displayedLog.size() &&
               (static_cast<unsigned char>(displayedLog[start]) & 0xC0) == 0x80)
            ++start;
        displayedLog = "--- trimmed (output limit) ---\n" + displayedLog.substr(start);
        uiMultilineEntrySetText(outputPane, displayedLog.c_str());
    } else {
        uiMultilineEntryAppend(outputPane, text.c_str());
    }
}

void joinWorker(DWORD timeoutMs) {
    if (!workerThread) return;
    if (WaitForSingleObject(workerThread, timeoutMs) == WAIT_OBJECT_0) {
        CloseHandle(workerThread);
        workerThread = nullptr;
    }
}

// Completion can only be declared once the worker thread is gone; the handle
// and the job object stay owned by the app until then.
bool workerExited() {
    if (!workerThread) return true;
    return WaitForSingleObject(workerThread, 0) == WAIT_OBJECT_0;
}

// Forward declarations for the completion path.
void finishUiJob();
void settleOrPoll();
int retryCompletion(void *data);
int waitForClose(void *data);
int requestClose(void *data);

bool completionPollPending = false;      // UI thread only

// libui timers belong to the UI loop, not to a window, so polling keeps
// working while a close is pending. Nonzero return = repeat.

// Copies and clears the worker backlog (UI thread).
std::string pendingOutputText() {
    std::string text;
    {
        std::lock_guard<std::mutex> lock(outLock);
        text.swap(pendingOut);
    }
    return text;
}

void destroyWindowAndQuit() {
    if (window && !windowDestroyed) {
        windowDestroyed = true;
        uiControlDestroy(uiControl(window));
        window = nullptr;
    }
    outputPane = nullptr;
    buttonsAlive = false;
    displayedLog.clear();
    displayedLog.shrink_to_fit();
    {
        // Nothing may keep referencing pending output after teardown.
        std::lock_guard<std::mutex> lock(outLock);
        pendingOut.clear();
        pendingOut.shrink_to_fit();
        drainQueued = false;
        finishPending = false;
    }
    uiQuit();
}

// Settles a finished job. Only called once the worker thread has exited, so
// the job object can be closed and the controls re-enabled safely. `ok` is the
// outcome committed by the worker; a close request that arrives after the
// worker committed success does not rewrite it.
void finishUiJob() {
    if (workerThread) joinWorker(kWorkerJoinMs);  // reap only; it already exited
    jobActive = false;
    if (jobObject) {
        TerminateJobObject(jobObject, 1);  // deterministic leftover cleanup
        CloseHandle(jobObject);
        jobObject = nullptr;
    }
    // Whatever the worker could not place all the way through the pipe is
    // still in the backlog; show it before the controls go away.
    bool lateFinish = false;
    bool lateOk = false;
    {
        std::lock_guard<std::mutex> lock(outLock);
        lateFinish = finishPending;
        lateOk = finishOk;
        finishPending = false;
        drainQueued = false;
    }
    appendToPane(pendingOutputText());
    if (lateFinish) jobOutcomeOk = lateOk;

    if (buttonsAlive && window && !windowDestroyed) {
        uiControlEnable(uiControl(installBtn));
        uiControlEnable(uiControl(buildTestBtn));
        if (!jobOutcomeOk && !closeWhenIdle)
            appendToPane("--- job stopped; see the messages above ---\n");
    }
    if (closeWhenIdle) {
        closeWhenIdle = false;
        destroyWindowAndQuit();
    }
}

// Two-phase close: signal the worker, then wait in the UI loop until it has
// actually exited before destroying any control it might still touch.
int waitForClose(void *) {
    if (jobActive && workerExited()) finishUiJob();
    return windowDestroyed ? 0 : 1;
}

int requestClose(void *) {
    closeWhenIdle = true;
    {
        std::lock_guard<std::mutex> lock(jobLock);
        cancelRequested.store(true);
        if (jobObject) TerminateJobObject(jobObject, 1);
    }
    // The close timers stop once the window is gone; uiUninit() frees any that
    // are still registered, so they never reference destroyed controls.
    return windowDestroyed ? 0 : 1;
}

// Runs on the UI thread. The payload is always null, so a failed PostMessage
// loses nothing but one scheduling attempt.
void drainOutput(void *) {
    std::string chunk;
    bool finished = false;
    bool ok = false;
    std::string message;
    {
        std::lock_guard<std::mutex> lock(outLock);
        chunk.swap(pendingOut);
        finished = finishPending;
        if (finished) {
            finishPending = false;
            ok = finishOk;
            message.swap(finishMessage);
        } else {
            droppedNotice = false;
        }
        drainQueued = false;
    }

    appendToPane(chunk);
    appendToPane(message);

    if (!finished) {
        bool requeue = false;
        {
            std::lock_guard<std::mutex> lock(outLock);
            if (!pendingOut.empty()) {
                drainQueued = true;
                requeue = true;
            }
        }
        if (requeue) uiQueueMain(drainOutput, nullptr);
        return;
    }

    jobOutcomeOk = ok;
    settleOrPoll();
}

// Settles the job once the worker has exited; otherwise keeps polling from the
// UI timer (armed at job start and on every completion notification).
void settleOrPoll() {
    if (workerExited()) {
        finishUiJob();
        return;
    }
    if (!completionPollPending) {
        completionPollPending = true;
        uiTimer(100, retryCompletion, nullptr);
    }
}

// Timer callback: libui repeats while this returns non-zero.
int retryCompletion(void *) {
    if (!jobActive) {
        completionPollPending = false;
        return 0;
    }
    if (workerExited()) {
        completionPollPending = false;
        finishUiJob();
        return 0;
    }
    return 1;
}

// Worker thread. Appends to the bounded backlog and asks the UI to drain once.
void queueOutput(const std::string &raw) {
    if (headlessOutput.load()) {
        const std::string headlessText = sanitizeChunk(raw, workerUtf8Carry);
        if (headlessLog) {
            std::fwrite(headlessText.data(), 1, headlessText.size(), headlessLog);
            std::fflush(headlessLog);
        }
        return;
    }
    const std::string text = sanitizeChunk(raw, workerUtf8Carry);
    bool post = false;
    {
        std::lock_guard<std::mutex> lock(outLock);
        // Keep the newest bytes. If the backlog limit is exceeded, output is
        // dropped (announced once) rather than growing without bound.
        if (pendingOut.size() + text.size() > kPendingLimit) {
            std::size_t drop = pendingOut.size() + text.size() - kPendingLimit;
            if (drop >= pendingOut.size()) {
                pendingOut.clear();
            } else {
                const std::size_t boundary = pendingOut.find('\n', drop);
                pendingOut.erase(0, boundary == std::string::npos ? drop : boundary + 1);
            }
            if (!droppedNotice) {
                pendingOut += "--- output dropped (UI backlog full) ---\n";
                droppedNotice = true;
            }
        }
        pendingOut += text;
        if (!drainQueued) {
            drainQueued = true;
            post = true;
        }
    }
    if (post) uiQueueMain(drainOutput, nullptr);
}

void reportFinish(bool ok, const std::string &message) {
    bool post = false;
    {
        std::lock_guard<std::mutex> lock(outLock);
        finishPending = true;
        finishOk = ok;
        finishMessage = message;
        if (!drainQueued) {
            drainQueued = true;
            post = true;
        }
    }
    if (post) uiQueueMain(drainOutput, nullptr);

    // If the UI never runs the drain, do not vanish silently: retry within a
    // bounded budget so a lost window message cannot strand the job state.
    for (DWORD waited = 0; waited < kUiDrainGraceMs; waited += 25) {
        {
            std::lock_guard<std::mutex> lock(outLock);
            if (!drainQueued && !finishPending) return;
        }
        Sleep(25);
        uiQueueMain(drainOutput, nullptr);
    }
}

// Commits the terminal outcome of a job exactly once.
//
// The outcome is decided here, synchronously, by the worker: cancellation is
// claimed with an atomic exchange so a cancel that arrives afterwards cannot
// relabel the run, and a genuine launch failure or script exit code is recorded
// before any cancellation is considered. The UI only mirrors this value; the
// finish callback carries presentation, never bookkeeping.
bool gOutcomeCommitted = false;
bool gOutcomeCancelled = false;

int finishJob(bool successBecauseNothingWasSkipped, bool /*reserved*/) {
    const bool cancelObserved = cancelRequested.load();
    // Single writer: only the worker thread (or the self test) calls this.
    if (!gOutcomeCommitted) {
        gOutcomeCommitted = true;
        gOutcomeCancelled = cancelObserved && !successBecauseNothingWasSkipped;
    }
    // A run whose work all completed stays a success even if a close request
    // arrives while it is being announced.
    const bool ok = successBecauseNothingWasSkipped && !gOutcomeCancelled;
    reportFinish(ok, "");
    return ok ? 0 : 1;
}

// ---- Process runner -------------------------------------------------------

enum class RunStage { Exited, Launch, Pipe, Wait, ExitCode };

struct RunResult {
    RunStage stage = RunStage::Exited;
    DWORD code = 0;  // child exit code when Exited, Win32 error otherwise
};

// Quote one argument for the MSVCRT/CommandLineToArgvW convention used by the
// w64devkit shells, so paths containing spaces or quotes survive intact.
// Embedded newlines are rejected by path validation before this point.
std::wstring quoteArg(const std::wstring &arg) {
    if (!arg.empty() && arg.find_first_of(L" \t\v\"") == std::wstring::npos) return arg;
    std::wstring out = L"\"";
    for (auto it = arg.begin();; ++it) {
        std::size_t backslashes = 0;
        while (it != arg.end() && *it == L'\\') {
            ++it;
            ++backslashes;
        }
        if (it == arg.end()) {
            out.append(backslashes * 2, L'\\');
            break;
        }
        if (*it == L'"') {
            out.append(backslashes * 2 + 1, L'\\');
            out.push_back(L'"');
        } else {
            out.append(backslashes, L'\\');
            out.push_back(*it);
        }
    }
    out.push_back(L'"');
    return out;
}

// Child-only environment: the toolchain bin goes first on PATH. The parent
// process PATH is never modified, so concurrent work and the UI are unaffected.
// Windows expects a case-insensitively sorted block here; entries are compared
// by name so an inherited `Path=` is replaced rather than duplicated, and
// `=C:` style drive entries are preserved.
std::vector<wchar_t> buildChildEnvironment(const std::wstring &toolchainBin) {
    std::vector<std::pair<std::wstring, std::wstring>> entries;  // name -> NAME=value
    std::wstring previousPath;
    bool havePath = false;

    if (LPWCH env = GetEnvironmentStringsW()) {
        for (LPWCH p = env; *p; p += std::wcslen(p) + 1) {
            std::wstring entry(p);
            const std::size_t eq = entry.find(L'=');
            if (eq == std::wstring::npos) continue;
            // A leading '=' marks a drive-current-directory entry (=C:=...);
            // its name is everything up to the second '='.
            const std::wstring name =
                eq == 0 ? entry.substr(0, entry.find(L'=', 1)) : entry.substr(0, eq);
            if (_wcsicmp(name.c_str(), L"path") == 0) {
                previousPath = entry.substr(eq + 1);
                havePath = true;
                continue;
            }
            entries.emplace_back(name, entry);
        }
        FreeEnvironmentStringsW(env);
    }

    std::wstring path = toolchainBin;
    while (!path.empty() && (path.back() == L'\\' || path.back() == L'/')) path.pop_back();
    // Only append the inherited PATH when it actually has content; an empty
    // tail would leave a trailing separator pointing at the current directory.
    const std::wstring trimmedPath =
        previousPath.substr(0, previousPath.find_last_not_of(L"; \t") + 1);
    if (!trimmedPath.empty()) path += L";" + trimmedPath;
    entries.emplace_back(L"Path", L"Path=" + path);
    (void)havePath;

    std::sort(entries.begin(), entries.end(), [](const auto &a, const auto &b) {
        return _wcsicmp(a.first.c_str(), b.first.c_str()) < 0;
    });

    std::vector<wchar_t> block;
    for (const auto &entry : entries) {
        block.insert(block.end(), entry.second.begin(), entry.second.end());
        block.push_back(L'\0');
    }
    block.push_back(L'\0');  // double NUL terminator
    return block;
}

// A persistent notice in the output pane that is not part of the job log.
std::string paneNotice;

// Forward declarations for the prefix validation helpers defined below.
bool readEntryUtf8(uiEntry *entry, std::string &out);
bool resolveDirectory(const std::string &typed, const std::wstring &fallback,
                      std::wstring &out, std::string &error);
bool validateW64devkitPrefix(const std::wstring &prefix, std::wstring &shell,
                             std::string &error);

void appendPaneNotice(const std::string &text) {
    paneNotice = text;
    if (outputPane && !jobActive && !windowDestroyed)
        uiMultilineEntrySetText(outputPane, text.c_str());
}

void clearPaneNotice() {
    paneNotice.clear();
    if (outputPane && !jobActive && !windowDestroyed)
        uiMultilineEntrySetText(outputPane, "");
}

// w64devkit ships sh.exe (and bash.exe) in <prefix>/bin; the install destination
// is therefore also the toolchain location. A missing sh.exe means the prefix is
// not a w64devkit root, which is checked at startup and again on every job.
bool w64devkitShell(const std::wstring &prefix, std::wstring &shell) {
    const std::wstring candidate = stripTrailingSeparators(prefix) + L"\\bin\\sh.exe";
    const DWORD attributes = GetFileAttributesW(candidate.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES) return false;
    if (attributes & FILE_ATTRIBUTE_DIRECTORY) return false;
    shell = candidate;
    return true;
}

std::wstring defaultPrefix() {
    return L"C:\\w64devkit";
}

// Startup availability report (text form, used by the self test).
std::wstring checkW64devkit(const std::wstring &prefix) {
    std::wstring shell;
    std::string error;
    if (validateW64devkitPrefix(prefix, shell, error)) return std::wstring();
    return L"w64devkit not found: " + prefix + L"\n" + std::wstring(error.begin(), error.end()) +
           L"\nEnter the folder that contains a w64devkit distribution (bin, include, lib).\n";
}

// Re-checks the prefix entry and updates the buttons and the pane notice.
// Returns true when the prefix currently looks like a w64devkit distribution.
bool refreshPrefixState() {
    std::string typed;
    readEntryUtf8(prefixEntry, typed);

    std::wstring prefix;
    std::string error;
    std::wstring shell;
    bool ok = false;
    if (!resolveDirectory(typed, defaultPrefix(), prefix, error)) {
        appendPaneNotice("Install prefix: " + error + "\n");
    } else if (!validateW64devkitPrefix(prefix, shell, error)) {
        appendPaneNotice(error + "\n");
    } else {
        ok = true;
        clearPaneNotice();
    }

    if (buttonsAlive) {
        if (ok) {
            uiControlEnable(uiControl(installBtn));
            uiControlEnable(uiControl(buildTestBtn));
        } else {
            uiControlDisable(uiControl(installBtn));
            uiControlDisable(uiControl(buildTestBtn));
        }
    }
    return ok;
}

void onPrefixChanged(uiEntry *, void *) {
    if (jobActive) return;  // the running job uses the snapshot it was started with
    refreshPrefixState();
}

// Prefix validation for the UI and for jobs: w64devkit ships sh.exe in
// <prefix>/bin, so that single file decides whether a folder is usable.
bool validateW64devkitPrefix(const std::wstring &prefix, std::wstring &shell,
                             std::string &error) {
    shell.clear();
    DWORD attributes = GetFileAttributesW(prefix.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES || !(attributes & FILE_ATTRIBUTE_DIRECTORY)) {
        error = "folder does not exist: " + wstrToUtf8(prefix);
        return false;
    }
    if (!w64devkitShell(prefix, shell)) {
        error = "not a w64devkit folder: " + wstrToUtf8(prefix) +
                "\\bin\\sh.exe is missing (sh.exe is shipped with w64devkit)";
        return false;
    }
    return true;
}

std::string describeRunResult(const RunResult &result) {
    switch (result.stage) {
    case RunStage::Exited: return "exit code " + std::to_string(result.code);
    case RunStage::Launch: return "failed to start process (error " + std::to_string(result.code) + ")";
    case RunStage::Pipe: return "pipe setup failed (error " + std::to_string(result.code) + ")";
    case RunStage::Wait: return "waiting for process failed (error " + std::to_string(result.code) + ")";
    case RunStage::ExitCode: return "exit code unavailable (error " + std::to_string(result.code) + ")";
    }
    return "unknown failure";
}

RunResult runScriptStreamed(const std::wstring &shell, const std::wstring &script,
                            const std::wstring &prefix, bool forceUpdate,
                            const std::wstring &workingDir) {
    SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
    HANDLE readPipe = nullptr;
    HANDLE writePipe = nullptr;
    if (!CreatePipe(&readPipe, &writePipe, &sa, 0))
        return {RunStage::Pipe, GetLastError()};
    if (!SetHandleInformation(readPipe, HANDLE_FLAG_INHERIT, 0)) {
        const DWORD err = GetLastError();
        CloseHandle(readPipe);
        CloseHandle(writePipe);
        return {RunStage::Pipe, err};
    }

    // The scripts expect POSIX-style separators in their arguments. Each
    // argument is quoted independently so spaces and quotes survive intact.
    std::wstring bashScript = script;
    std::wstring bashPrefix = prefix;
    std::replace(bashScript.begin(), bashScript.end(), L'\\', L'/');
    std::replace(bashPrefix.begin(), bashPrefix.end(), L'\\', L'/');
    const std::wstring commandLine = quoteArg(shell) + L" " + quoteArg(bashScript) + L" " +
                                     quoteArg(bashPrefix) + L" " +
                                     quoteArg(forceUpdate ? L"true" : L"false");

    std::vector<wchar_t> env =
        buildChildEnvironment(shell.substr(0, shell.find_last_of(L"\\/")));

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.hStdOutput = writePipe;
    si.hStdError = writePipe;
    si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    si.wShowWindow = SW_HIDE;

    PROCESS_INFORMATION pi{};
    std::vector<wchar_t> mutableCommand(commandLine.begin(), commandLine.end());
    mutableCommand.push_back(L'\0');

    if (!CreateProcessW(shell.c_str(), mutableCommand.data(), nullptr, nullptr, TRUE,
                        CREATE_UNICODE_ENVIRONMENT | CREATE_SUSPENDED, env.data(),
                        workingDir.c_str(), &si, &pi)) {
        const DWORD err = GetLastError();
        CloseHandle(writePipe);
        CloseHandle(readPipe);
        return {RunStage::Launch, err};
    }

    CloseHandle(writePipe);

    // Serialize cancellation against launch: this block is the commit point.
    // The final cancellation check, the job-object assignment, and the resume
    // all happen under jobLock, so either cancellation wins and the still-
    // suspended child is never allowed to run, or launch wins and the child is
    // already inside the job when a later cancellation can observe it.
    bool contained = false;
    {
        std::lock_guard<std::mutex> lock(jobLock);
        const bool cancelled = cancelRequested.load();

        if (!cancelled && jobObject) {
            if (AssignProcessToJobObject(jobObject, pi.hProcess)) {
                contained = true;
            } else {
                const DWORD err = GetLastError();
                BOOL parentInJob = FALSE;
                IsProcessInJob(GetCurrentProcess(), nullptr, &parentInJob);
                queueOutput("!!! warning: cannot assign the child to the job object (error " +
                            std::to_string(err) + ", parent in job: " +
                            (parentInJob ? "yes" : "no") +
                            "); cancellation will still stop the script itself, but a"
                            " descendant it starts may survive\r\n");
            }
        }

        if (cancelled) {
            TerminateProcess(pi.hProcess, 1);  // suspended: no script code ran
        } else {
            // Resume first, then publish containment. A cancellation that lands
            // from here on holds jobLock and can only run after this block.
            ResumeThread(pi.hThread);
        }
    }

    if (!contained) jobChildUncontained = true;

    char buffer[4096];
    for (;;) {
        // The direct child is always terminated on cancel, whether or not it
        // could be placed in the job object.
        if (cancelRequested.load()) {
            if (jobObject) TerminateJobObject(jobObject, 1);
            TerminateProcess(pi.hProcess, 1);
        }
        DWORD got = 0;
        if (!ReadFile(readPipe, buffer, sizeof buffer, &got, nullptr) || got == 0) break;
        queueOutput(std::string(buffer, got));
    }

    CloseHandle(readPipe);
    const DWORD waitResult = WaitForSingleObject(pi.hProcess, INFINITE);
    if (waitResult != WAIT_OBJECT_0) {
        const DWORD err = GetLastError();
        CloseHandle(pi.hProcess);
        CloseHandle(pi.hThread);
        return {RunStage::Wait, waitResult == WAIT_FAILED ? err : waitResult};
    }

    DWORD exitCode = 0;
    const bool haveExitCode = GetExitCodeProcess(pi.hProcess, &exitCode) != 0;
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    if (!haveExitCode) return {RunStage::ExitCode, GetLastError()};
    return {RunStage::Exited, exitCode};
}

HANDLE createJobObjectHandle() {
    HANDLE job = CreateJobObjectW(nullptr, nullptr);
    if (!job) {
        queueOutput("!!! warning: CreateJobObject failed (error " +
                    std::to_string(GetLastError()) + ")\r\n");
        return nullptr;
    }
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (!SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof limits)) {
        queueOutput("!!! warning: SetInformationJobObject failed (error " +
                    std::to_string(GetLastError()) + ")\r\n");
        CloseHandle(job);
        return nullptr;
    }
    return job;
}

// ---- Worker thread --------------------------------------------------------

unsigned int __stdcall workerMain(void *data) {
    std::unique_ptr<InstallJob> job(static_cast<InstallJob *>(data));
    workerUtf8Carry.clear();

    // w64devkit ships sh.exe in <prefix>/bin; it is the only supported shell.
    std::wstring shell;
    std::string shellError;
    if (!validateW64devkitPrefix(job->prefix, shell, shellError)) {
        queueOutput("!!! " + shellError + "\r\n");
        return finishJob(false, false);
    }

    // Scripts are run from their own directory so relative files land next to
    // the script rather than next to the executable.
    const std::wstring workingDir = appDir + (job->order.front().isTest ? L"tests" : L"scripts");
    const std::string key = prefixKey(job->prefix);

    for (std::size_t index = 0; index < job->order.size(); ++index) {
        const auto &item = job->order[index];
        // Cancellation is only ever reported for work that was actually
        // skipped. A close that arrives after the last item finished must not
        // rewrite a completed run as cancelled.
        if (cancelRequested.load()) {
            queueOutput("\r\n--- cancelled before " + item.name + " ---\r\n");
            return finishJob(false, false);
            return 1;
        }

        if (item.isTest) {
            queueOutput(">>> Building " + item.name + "...\r\n");
        } else {
            queueOutput(">>> Installing " + item.name +
                        (item.version.empty() ? "..." : " (" + item.version + ")...") + "\r\n");
        }

        const RunResult result =
            runScriptStreamed(shell, item.script, job->prefix, job->forceUpdate, workingDir);
        if (result.stage != RunStage::Exited) {
            queueOutput("!!! " + item.name + ": " + describeRunResult(result) + "\r\n");
            return finishJob(false, false);
            return 1;
        }
        if (result.code != 0) {
            // A non-zero exit caused by our own cancellation is reported as a
            // cancellation, not as a build failure.
            if (cancelRequested.load()) {
                queueOutput("\r\n--- cancelled during " + item.name + " ---\r\n");
            } else {
                queueOutput("!!! " + item.name + " FAILED (exit code " +
                            std::to_string(result.code) + ")\r\n");
            }
            return finishJob(false, false);
            return 1;
        }

        if (!item.isTest) {
            if (!updateInstalledFile(job->iniPath, key,
                                     installedToken(item.name, item.version))) {
                queueOutput("!!! warning: could not record " + item.name +
                            " in installed.ini (file locked or unwritable)\r\n");
            }
            queueOutput("<<< " + item.name + " done\r\n");
        } else {
            queueOutput("<<< " + item.name + " built successfully\r\n");
        }

        // Only announce cancellation if it means work will be skipped.
        if (cancelRequested.load() && index + 1 < job->order.size()) {
            queueOutput("\r\n--- cancelled; remaining steps skipped ---\r\n");
            return finishJob(false, false);
            return 1;
        }
    }

    queueOutput(job->order.empty() ? ""
                                   : (job->order.front().isTest
                                          ? "\r\n=== All selected tests built successfully ===\r\n"
                                          : "\r\n=== All selected libraries installed successfully ===\r\n"));
    return finishJob(true, false);
    return 0;
}

// ---- UI helpers -----------------------------------------------------------

void notifyLibraryChanged(int actualIndex) {
    for (std::size_t row = 0; row < libFilteredIndices.size(); ++row) {
        if (libFilteredIndices[row] == actualIndex) {
            if (libTableModel) uiTableModelRowChanged(libTableModel, static_cast<int>(row));
            return;
        }
    }
}

void selectDeps(int index) {
    std::vector<int> pending{index};
    std::unordered_set<int> visited;
    while (!pending.empty()) {
        const int current = pending.back();
        pending.pop_back();
        if (!visited.insert(current).second) continue;
        if (current < 0 || static_cast<std::size_t>(current) >= libs.size()) continue;
        for (const auto &depName : parseDeps(libs[static_cast<std::size_t>(current)].deps)) {
            const int dep = findLibrary(depName);
            if (dep < 0) continue;
            if (!selected[static_cast<std::size_t>(dep)]) {
                selected[static_cast<std::size_t>(dep)] = 1;
                notifyLibraryChanged(dep);
            }
            pending.push_back(dep);
        }
    }
}

bool selectLibraryClosure(const std::vector<int> &roots, std::vector<int> &order,
                          std::string &error) {
    std::vector<unsigned char> state(libs.size(), 0);
    std::function<bool(int)> visit = [&](int idx) {
        if (idx < 0 || static_cast<std::size_t>(idx) >= libs.size()) {
            error = "internal error: invalid library index";
            return false;
        }
        const std::size_t i = static_cast<std::size_t>(idx);
        if (state[i] == 2) return true;
        if (state[i] == 1) {
            error = "Dependency cycle detected at " + libs[i].name;
            return false;
        }
        state[i] = 1;
        for (const auto &depName : parseDeps(libs[i].deps)) {
            const int dep = findLibrary(depName);
            if (dep < 0) {
                error = "Unknown dependency '" + depName + "' required by " + libs[i].name;
                return false;
            }
            if (!visit(dep)) return false;
        }
        state[i] = 2;
        order.push_back(idx);
        return true;
    };
    for (int root : roots) {
        if (!visit(root)) return false;
    }
    return true;
}

int onClosing(uiWindow *, void *) {
    // Closing is a two-phase operation. Returning 0 keeps the window and all
    // controls alive; closeWhenIdle is honoured by finishUiJob() once the
    // worker has exited. Meanwhile keep polling so a stuck UI message cannot
    // leave the app in a half-closed state.
    closeWhenIdle = true;
    appendToPane("\n--- closing: stopping the current step ---\n");
    uiTimer(50, requestClose, nullptr);
    uiTimer(100, waitForClose, nullptr);
    if (!jobActive) destroyWindowAndQuit();
    return 0;
}

// ---- Table models ---------------------------------------------------------

int libModelNumColumns(uiTableModelHandler *, uiTableModel *) { return 3; }

uiTableValueType libModelColumnType(uiTableModelHandler *, uiTableModel *, int column) {
    return column == 0 ? uiTableValueTypeInt : uiTableValueTypeString;
}

int libModelNumRows(uiTableModelHandler *, uiTableModel *) {
    return static_cast<int>(libFilteredIndices.size());
}

uiTableValue *libModelCellValue(uiTableModelHandler *, uiTableModel *, int row, int column) {
    if (row < 0 || static_cast<std::size_t>(row) >= libFilteredIndices.size())
        return uiNewTableValueString("");
    const int actualRow = libFilteredIndices[static_cast<std::size_t>(row)];
    if (actualRow < 0 || static_cast<std::size_t>(actualRow) >= libs.size())
        return uiNewTableValueString("");
    if (column == 0) return uiNewTableValueInt(selected[static_cast<std::size_t>(actualRow)]);

    const Library &lib = libs[static_cast<std::size_t>(actualRow)];
    if (column == 2) return uiNewTableValueString(lib.deps.c_str());

    std::string text = lib.name;
    if (!lib.version.empty()) text += " (" + lib.version + ")";
    if (!lib.desc.empty()) text += " - " + lib.desc;
    return uiNewTableValueString(text.c_str());
}

// A column callback receives the *visible* row, which the filter maps back to
// the catalog index.
void libModelSetCellValue(uiTableModelHandler *, uiTableModel *m, int row, int column,
                          const uiTableValue *value) {
    if (row < 0 || static_cast<std::size_t>(row) >= libFilteredIndices.size() ||
        value == nullptr)
        return;
    const int actualRow = libFilteredIndices[static_cast<std::size_t>(row)];
    if (actualRow < 0 || static_cast<std::size_t>(actualRow) >= libs.size()) return;
    if (column != 0) return;

    const bool checked = uiTableValueInt(value) != 0;
    if (checked && !selected[static_cast<std::size_t>(actualRow)]) {
        selected[static_cast<std::size_t>(actualRow)] = 1;
        selectDeps(actualRow);
    } else if (!checked) {
        selected[static_cast<std::size_t>(actualRow)] = 0;
    }
    uiTableModelRowChanged(m, row);
}

uiTableModelHandler libTableModelHandler = {
    libModelNumColumns,
    libModelColumnType,
    libModelNumRows,
    libModelCellValue,
    libModelSetCellValue,
};

int testModelNumColumns(uiTableModelHandler *, uiTableModel *) { return 3; }

uiTableValueType testModelColumnType(uiTableModelHandler *, uiTableModel *, int column) {
    return column == 0 ? uiTableValueTypeInt : uiTableValueTypeString;
}

int testModelNumRows(uiTableModelHandler *, uiTableModel *) {
    return static_cast<int>(testFilteredIndices.size());
}

uiTableValue *testModelCellValue(uiTableModelHandler *, uiTableModel *, int row, int column) {
    if (row < 0 || static_cast<std::size_t>(row) >= testFilteredIndices.size())
        return uiNewTableValueString("");
    const int actualRow = testFilteredIndices[static_cast<std::size_t>(row)];
    if (actualRow < 0 || static_cast<std::size_t>(actualRow) >= tests.size())
        return uiNewTableValueString("");
    if (column == 0) return uiNewTableValueInt(testSelected[static_cast<std::size_t>(actualRow)]);

    const Test &test = tests[static_cast<std::size_t>(actualRow)];
    if (column == 2) return uiNewTableValueString(test.deps.c_str());

    std::string text = wstrToUtf8(test.script);
    const std::size_t sep = text.find_last_of("/\\");
    if (sep != std::string::npos) text = text.substr(sep + 1);
    if (!test.desc.empty()) text += ": " + test.desc;
    return uiNewTableValueString(text.c_str());
}

void testModelSetCellValue(uiTableModelHandler *, uiTableModel *m, int row, int column,
                           const uiTableValue *value) {
    if (row < 0 || static_cast<std::size_t>(row) >= testFilteredIndices.size() ||
        value == nullptr)
        return;
    const int actualRow = testFilteredIndices[static_cast<std::size_t>(row)];
    if (actualRow < 0 || static_cast<std::size_t>(actualRow) >= tests.size()) return;
    if (column != 0) return;

    const bool checked = uiTableValueInt(value) != 0;
    if (checked && !testSelected[static_cast<std::size_t>(actualRow)]) {
        testSelected[static_cast<std::size_t>(actualRow)] = 1;
        for (const auto &depName : parseDeps(tests[static_cast<std::size_t>(actualRow)].deps)) {
            const int dep = findLibrary(depName);
            if (dep < 0) continue;
            if (!selected[static_cast<std::size_t>(dep)]) {
                selected[static_cast<std::size_t>(dep)] = 1;
                notifyLibraryChanged(dep);
            }
            selectDeps(dep);
        }
    } else if (!checked) {
        testSelected[static_cast<std::size_t>(actualRow)] = 0;
    }
    uiTableModelRowChanged(m, row);
}

uiTableModelHandler testTableModelHandler = {
    testModelNumColumns,
    testModelColumnType,
    testModelNumRows,
    testModelCellValue,
    testModelSetCellValue,
};

// ---- Filtering ------------------------------------------------------------

void rebuildLibFilter() {
    libFilteredIndices.clear();
    const std::string needle = asciiLower(libFilter);
    for (std::size_t i = 0; i < libs.size(); ++i) {
        if (needle.empty()) {
            libFilteredIndices.push_back(static_cast<int>(i));
            continue;
        }
        std::string text = libs[i].name;
        if (!libs[i].version.empty()) text += " (" + libs[i].version + ")";
        if (!libs[i].desc.empty()) text += " - " + libs[i].desc;
        if (asciiLower(text).find(needle) != std::string::npos)
            libFilteredIndices.push_back(static_cast<int>(i));
    }
}

void rebuildTestFilter() {
    testFilteredIndices.clear();
    const std::string needle = asciiLower(testFilter);
    for (std::size_t i = 0; i < tests.size(); ++i) {
        if (needle.empty()) {
            testFilteredIndices.push_back(static_cast<int>(i));
            continue;
        }
        std::string text = wstrToUtf8(tests[i].script);
        if (!tests[i].desc.empty()) text += ": " + tests[i].desc;
        if (asciiLower(text).find(needle) != std::string::npos)
            testFilteredIndices.push_back(static_cast<int>(i));
    }
}

void syncRowCount(uiTableModel *model, int newCount, int &lastCount) {
    if (!model) return;
    if (newCount < lastCount) {
        for (int i = lastCount - 1; i >= newCount; --i) uiTableModelRowDeleted(model, i);
    } else if (newCount > lastCount) {
        for (int i = lastCount; i < newCount; ++i) uiTableModelRowInserted(model, i);
    }
    lastCount = newCount;
    for (int i = 0; i < newCount; ++i) uiTableModelRowChanged(model, i);
}

void onFilterChanged(uiEntry *entry, void *) {
    char *text = uiEntryText(entry);
    libFilter = text ? text : "";
    uiFreeText(text);
    rebuildLibFilter();
    syncRowCount(libTableModel, static_cast<int>(libFilteredIndices.size()), lastLibRowCount);
}

void onTestFilterChanged(uiEntry *entry, void *) {
    char *text = uiEntryText(entry);
    testFilter = text ? text : "";
    uiFreeText(text);
    rebuildTestFilter();
    syncRowCount(testTableModel, static_cast<int>(testFilteredIndices.size()), lastTestRowCount);
}

// ---- Buttons --------------------------------------------------------------

void onSelectAll(uiButton *, void *) {
    for (std::size_t row = 0; row < libFilteredIndices.size(); ++row) {
        selected[static_cast<std::size_t>(libFilteredIndices[row])] = 1;
        if (libTableModel) uiTableModelRowChanged(libTableModel, static_cast<int>(row));
    }
}

void onDeselectAll(uiButton *, void *) {
    for (std::size_t row = 0; row < libFilteredIndices.size(); ++row) {
        selected[static_cast<std::size_t>(libFilteredIndices[row])] = 0;
        if (libTableModel) uiTableModelRowChanged(libTableModel, static_cast<int>(row));
    }
}

void onSelectAllTests(uiButton *, void *) {
    for (std::size_t row = 0; row < testFilteredIndices.size(); ++row) {
        const int actualTest = testFilteredIndices[row];
        testSelected[static_cast<std::size_t>(actualTest)] = 1;
        if (testTableModel) uiTableModelRowChanged(testTableModel, static_cast<int>(row));
        for (const auto &depName : parseDeps(tests[static_cast<std::size_t>(actualTest)].deps)) {
            const int dep = findLibrary(depName);
            if (dep < 0) continue;
            if (!selected[static_cast<std::size_t>(dep)]) {
                selected[static_cast<std::size_t>(dep)] = 1;
                notifyLibraryChanged(dep);
            }
            selectDeps(dep);
        }
    }
}

void onDeselectAllTests(uiButton *, void *) {
    for (std::size_t row = 0; row < testFilteredIndices.size(); ++row) {
        testSelected[static_cast<std::size_t>(testFilteredIndices[row])] = 0;
        if (testTableModel) uiTableModelRowChanged(testTableModel, static_cast<int>(row));
    }
    for (std::size_t row = 0; row < libFilteredIndices.size(); ++row) {
        if (libTableModel) uiTableModelRowChanged(libTableModel, static_cast<int>(row));
    }
}

// ---- Job submission -------------------------------------------------------

bool readEntryUtf8(uiEntry *entry, std::string &out) {
    char *text = uiEntryText(entry);
    out = text ? text : "";
    uiFreeText(text);
    return true;
}

// Rejects input that cannot name a path unambiguously. Quoting is handled by
// the argument quoter, so this only refuses control bytes and invalid UTF-8.
bool resolveDirectory(const std::string &typed, const std::wstring &fallback,
                      std::wstring &out, std::string &error) {
    std::wstring wide;
    if (!typed.empty() && !utf8ToWstr(typed, wide)) {
        error = "path is not valid UTF-8";
        return false;
    }
    if (wide.empty()) {
        out = fallback;
        return true;
    }
    for (wchar_t c : wide) {
        if (c < 0x20 || c == 0x7f) {
            error = "path contains control characters";
            return false;
        }
    }
    if (!toAbsolutePath(wide, out)) {
        error = "path is invalid or too long";
        return false;
    }
    return true;
}

// Builds the job for either mode. Returns false after reporting to the pane.
bool startJob(bool tests_mode) {
    std::string typedPrefix;
    readEntryUtf8(prefixEntry, typedPrefix);

    std::wstring prefix;
    std::string error;
    if (!resolveDirectory(typedPrefix, defaultPrefix(), prefix, error)) {
        appendToPane("Error: install prefix: " + error + ".\n");
        return false;
    }
    std::wstring shell;
    std::string shellError;
    if (!validateW64devkitPrefix(prefix, shell, shellError)) {
        appendToPane("Error: " + shellError + ".\n");
        refreshPrefixState();
        return false;
    }

    auto job = std::make_unique<InstallJob>();
    job->prefix = prefix;
    job->toolchainBin = prefix + L"\\bin";
    job->iniPath = appDir + L"res\\installed.ini";
    job->forceUpdate = tests_mode ? false : (uiCheckboxChecked(forceUpdateCb) != 0);

    const std::string key = prefixKey(job->prefix);
    const auto installed =
        job->forceUpdate ? std::unordered_set<std::string>() : loadInstalled(job->iniPath, key);

    uiMultilineEntrySetText(outputPane, "");
    displayedLog.clear();

    std::vector<int> closure;
    int skipped = 0;
    if (!tests_mode) {
        std::vector<int> roots;
        for (std::size_t i = 0; i < selected.size(); ++i)
            if (selected[i]) roots.push_back(static_cast<int>(i));

        std::string dependencyError;
        if (!selectLibraryClosure(roots, closure, dependencyError)) {
            appendToPane("Error: " + dependencyError + "\n");
            return false;
        }
        // Keep the visible checkboxes consistent with what will actually run.
        for (int index : closure) {
            if (!selected[static_cast<std::size_t>(index)]) {
                selected[static_cast<std::size_t>(index)] = 1;
                notifyLibraryChanged(index);
            }
        }
        for (int index : closure) {
            const Library &lib = libs[static_cast<std::size_t>(index)];
            if (installed.find(installedToken(lib.name, lib.version)) != installed.end()) {
                ++skipped;
                appendToPane("--- " + lib.name + " already installed, skipping\n");
                continue;
            }
            job->order.push_back(JobItem{lib.name, lib.version, lib.script, false});
        }
        if (job->order.empty()) {
            appendToPane(skipped > 0 ? "All selected libraries already installed.\n"
                                     : "No libraries selected.\n");
            return false;
        }
    } else {
        for (std::size_t i = 0; i < testSelected.size(); ++i) {
            if (!testSelected[i]) continue;
            const Test &test = tests[i];
            std::string label = wstrToUtf8(test.script);
            const std::size_t sep = label.find_last_of("/\\");
            if (sep != std::string::npos) label = label.substr(sep + 1);
            job->order.push_back(JobItem{label, std::string(), test.script, true});
        }
        if (job->order.empty()) {
            appendToPane("No tests selected.\n");
            return false;
        }
    }

    char header[256];
    std::snprintf(header, sizeof header,
                  tests_mode ? "=== Building %zu test%s ===\n"
                             : "=== Installing %zu library%s%s%s ===\n",
                  job->order.size(),
                  job->order.size() == 1 ? "" : "s",
                  tests_mode ? "" : (job->forceUpdate ? " (force update)" : ""),
                  (!tests_mode && skipped > 0) ? " (skipping already installed)" : "");
    appendToPane(header);

    jobObject = createJobObjectHandle();
    if (!jobObject) {
        appendToPane("warning: could not create a job object; cancellation and child-"
                     "process cleanup will be limited.\n");
    }
    cancelRequested.store(false);
    jobActive = true;
    uiControlDisable(uiControl(installBtn));
    uiControlDisable(uiControl(buildTestBtn));

    workerThread = reinterpret_cast<HANDLE>(
        _beginthreadex(nullptr, 0, workerMain, job.get(), 0, nullptr));
    if (!workerThread) {
        // job is still owned by the unique_ptr here, so the snapshot is freed.
        jobActive = false;
        if (jobObject) {
            CloseHandle(jobObject);
            jobObject = nullptr;
        }
        appendToPane("Error: failed to create the worker thread.\n");
        uiControlEnable(uiControl(installBtn));
        uiControlEnable(uiControl(buildTestBtn));
        return false;
    }
    job.release();  // ownership moved to workerMain

    // Arm completion polling for the whole lifetime of the job. A worker can
    // finish before its first uiQueueMain lands (or every post can fail), so the
    // UI must not depend solely on wakeups to learn that the job is done.
    if (!completionPollPending) {
        completionPollPending = true;
        uiTimer(50, retryCompletion, nullptr);
    }
    return true;
}

void onInstall(uiButton *, void *) {
    if (jobActive) return;
    startJob(false);
}

void onBuildTests(uiButton *, void *) {
    if (jobActive) return;
    startJob(true);
}

// ---- Window icon ----------------------------------------------------------

bool fileExistsW(const wchar_t *path) {
    return GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES;
}

std::wstring findIconPath() {
    if (fileExistsW(L"w64devkit.ico")) return L"w64devkit.ico";
    const std::wstring candidate = appDir + L"w64devkit.ico";
    return fileExistsW(candidate.c_str()) ? candidate : std::wstring();
}

void setWindowIcon(uiWindow *w) {
    HICON icon = LoadIconW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(101));
    if (!icon) {
        const std::wstring path = findIconPath();
        if (!path.empty()) {
            icon = reinterpret_cast<HICON>(
                LoadImageW(nullptr, path.c_str(), IMAGE_ICON, 0, 0,
                           LR_LOADFROMFILE | LR_DEFAULTSIZE | LR_SHARED));
        }
    }
    if (!icon) return;
    HWND hwnd = reinterpret_cast<HWND>(uiControlHandle(uiControl(w)));
    if (!hwnd) return;
    SendMessageW(hwnd, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(icon));
    SendMessageW(hwnd, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(icon));
}

bool resolveAppDir() {
    std::wstring path(MAX_PATH, L'\0');
    for (;;) {
        const DWORD written =
            GetModuleFileNameW(nullptr, &path[0], static_cast<DWORD>(path.size()));
        if (written == 0) return false;
        if (written < path.size()) {
            path.resize(written);
            break;
        }
        if (path.size() > 32768) return false;
        path.resize(path.size() * 2);
    }
    const std::size_t sep = path.find_last_of(L"\\/");
    if (sep == std::wstring::npos) return false;
    appDir = path.substr(0, sep + 1);
    appDirUtf8 = wstrToUtf8(appDir);
    return true;
}

uiTable *makeTable(uiTableModel **model, uiTableModelHandler *handler) {
    uiTableParams params{};
    params.Model = uiNewTableModel(handler);
    *model = params.Model;
    return uiNewTable(&params);
}

// ---- Non-interactive self test -------------------------------------------
// Exercised with `w64devkit-tools.exe --self-test=<logfile>`; it never opens a
// window and returns non-zero when a check fails.

int selfTestFailures = 0;
std::string gSelfTestLog;

void check(bool condition, const char *what, const std::string &detail = std::string()) {
    if (condition) return;
    ++selfTestFailures;
    std::fprintf(stderr, "FAIL %s %s\n", what, detail.c_str());
    gSelfTestLog += "FAIL ";
    gSelfTestLog += what;
    if (!detail.empty()) {
        gSelfTestLog += " (";
        gSelfTestLog += detail;
        gSelfTestLog += ")";
    }
    gSelfTestLog += "\n";
}

// Logged lines are collected here and written once, so the self test needs no
// attached console (the release build is linked with -mwindows).
void selfTestPassed(const char *what) {
    gSelfTestLog += "ok   ";
    gSelfTestLog += what;
    gSelfTestLog += "\n";
}

int runSelfTest(const std::wstring &logPath);
bool selfTestOutcome(bool success);

int runSelfTest(const std::wstring &logPath) {
    // Dependency parsing accepts the documented comma form without spaces.
    check(parseDeps("zlib, zstd, brotli").size() == 3, "deps comma+space");
    check(parseDeps("zlib,zstd").size() == 2, "deps comma");
    check(parseDeps("none").empty(), "deps none");
    check(parseDeps("  ").empty(), "deps blank");
    check(parseDeps("a;b").size() == 2, "deps semicolon");
    selfTestPassed("dependency parsing");

    // Path keys normalize separators, case, and trailing separators.
    check(normalizeKeyString("C:\\w64devkit\\") == "c:/w64devkit", "key canonical");
    check(normalizeKeyString("c:/w64devkit") == "c:/w64devkit", "key idempotent");
    {
        std::wstring absolute;
        check(toAbsolutePath(L"C:\\w64devkit\\", absolute) && absolute == L"C:\\w64devkit",
              "absolute path");
        check(prefixKey(absolute) == "c:/w64devkit", "prefix key");
    }
    selfTestPassed("path normalization");

    // UTF-8 conversion must reject invalid input instead of guessing.
    {
        std::wstring wide;
        check(!utf8ToWstr("\xC3", wide), "invalid utf8 rejected");
        check(utf8ToWstr("lib", wide) && wide == L"lib", "ascii utf8");
    }
    selfTestPassed("utf8 conversion");

    // Argument quoting follows the CreateProcess/MSVCRT rules.
    check(quoteArg(L"plain") == L"plain", "quote plain");
    check(quoteArg(L"a b") == L"\"a b\"", "quote space");
    check(quoteArg(L"C:\\my dir\\") == L"\"C:\\my dir\\\\\"", "quote trailing slash");
    check(quoteArg(L"say \"hi\"") == L"\"say \\\"hi\\\"\"", "quote embedded quote");
    selfTestPassed("argument quoting");

    // Output sanitizing holds back split UTF-8 sequences and drops NULs.
    {
        std::string carry;
        const std::string first = sanitizeChunk(std::string("ok ") + "\xE2\x82", carry);
        const std::string second = sanitizeChunk(std::string("\xAC") + std::string("\0x", 3), carry);
        check(first == "ok ", "utf8 split head");
        check(carry.empty() || second.find("\xE2\x82\xAC") != std::string::npos,
              "utf8 split rejoined");
        check(second.find('\0') == std::string::npos, "nul replaced");
    }
    selfTestPassed("output sanitizing");

    // installed.ini: create, merge, idempotent rewrite, and version tokens.
    {
        wchar_t tempDir[MAX_PATH] = {0};
        wchar_t tempFile[MAX_PATH] = {0};
        if (GetTempPathW(MAX_PATH, tempDir) && GetTempFileNameW(tempDir, L"w64t", 0, tempFile)) {
            const std::wstring ini(tempFile);
            DeleteFileW(ini.c_str());
            const std::string key = "c:/w64devkit";
            check(updateInstalledFile(ini, key, installedToken("zlib", "1.3.2")),
                  "state create");
            check(updateInstalledFile(ini, key, installedToken("curl", "8.11.0")),
                  "state append");
            check(updateInstalledFile(ini, key, installedToken("zlib", "1.3.2")),
                  "state idempotent");
            const auto loaded = loadInstalled(ini, key);
            check(loaded.size() == 2, "state count", std::to_string(loaded.size()));
            check(loaded.count("zlib@1.3.2") == 1, "state version token");
            check(loadInstalled(ini, "c:/other").empty(), "state prefix isolation");
            check(updateInstalledFile(ini, "c:/other", "zlib@1.3.2"), "state second prefix");
            check(loadInstalled(ini, key).size() == 2, "state first prefix intact");
            DeleteFileW(ini.c_str());
            DeleteFileW((ini + L".lock").c_str());
            selfTestPassed("installed state store");
        } else {
            check(false, "temp file");
        }
    }

    // Terminal outcome: a cancel that arrives after a run completed must not
    // relabel it, and a cancel that actually stopped work must be reported.
    {
        cancelRequested.store(false);
        check(selfTestOutcome(true), "outcome success without cancel");
        cancelRequested.store(true);
        check(!selfTestOutcome(false), "outcome cancelled reported as not-ok");
        cancelRequested.store(false);
        selfTestPassed("terminal outcome");
    }

    // w64devkit availability: the prefix must contain bin\sh.exe, which the
    // distribution ships. Uses a scratch prefix so nothing outside the temp
    // directory is touched.
    {
        wchar_t tempDir[MAX_PATH] = {0};
        if (GetTempPathW(MAX_PATH, tempDir)) {
            std::wstring fake = std::wstring(tempDir) + L"w64selftest-prefix";
            CreateDirectoryW(fake.c_str(), nullptr);
            std::wstring shell;
            check(!w64devkitShell(fake, shell), "missing sh.exe rejected");
            check(!checkW64devkit(fake).empty(), "missing sh.exe reported");
            CreateDirectoryW((fake + L"\\bin").c_str(), nullptr);
            check(!w64devkitShell(fake, shell), "missing sh.exe in bin rejected");
            const std::wstring shPath = fake + L"\\bin\\sh.exe";
            HANDLE sh = CreateFileW(shPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                                    FILE_ATTRIBUTE_NORMAL, nullptr);
            if (sh != INVALID_HANDLE_VALUE) CloseHandle(sh);
            check(w64devkitShell(fake, shell), "sh.exe accepted", wstrToUtf8(fake));
            check(shell == shPath, "shell path resolved", wstrToUtf8(shell));
            check(checkW64devkit(fake).empty(), "valid prefix reported clean");
            DeleteFileW(shPath.c_str());
            RemoveDirectoryW((fake + L"\\bin").c_str());
            RemoveDirectoryW(fake.c_str());
            selfTestPassed("w64devkit prefix check");
        } else {
            check(false, "temp dir for prefix check");
        }
    }

    std::string log;
    log += selfTestFailures == 0 ? "SELFTEST OK\n" : "SELFTEST FAILED\n";
    log += gSelfTestLog;
    replaceFileAtomic(logPath, log);
    return selfTestFailures == 0 ? 0 : 1;
}

// ---- Headless single-script runner ---------------------------------------
// `--run-script=<file> --log=<file> [--prefix=<dir>] [--toolchain=<dir>]
// [--cancel-after-ms=<n>]` drives the same process runner as the GUI without a
// window. Used to verify exit-code propagation, output streaming, cancellation,
// and child-process cleanup.

// Apply one previously committed outcome. Safe to call before launch: the
// terminal outcome of a completed run is never rewritten as cancelled.
bool selfTestOutcome(bool success) {
    gOutcomeCommitted = false;
    gOutcomeCancelled = false;
    const bool ok = finishJob(success, false) == 0;
    gOutcomeCommitted = false;
    gOutcomeCancelled = false;
    return ok;
}

int runHeadless(const std::wstring &script, const std::wstring &prefix,
                DWORD cancelAfterMs, const std::wstring &logPath) {
    headlessLog = _wfopen(logPath.c_str(), L"wb");
    if (!headlessLog) return 2;
    headlessOutput.store(true);

    std::wstring shell;
    std::string shellError;
    if (!validateW64devkitPrefix(prefix, shell, shellError)) {
        const std::string message = "error: " + shellError + "\n";
        std::fwrite(message.data(), 1, message.size(), headlessLog);
        std::fclose(headlessLog);
        headlessLog = nullptr;
        headlessOutput.store(false);
        return 2;
    }
    {
        const std::string note = "shell: " + wstrToUtf8(shell) + "\n";
        std::fwrite(note.data(), 1, note.size(), headlessLog);
        std::fflush(headlessLog);
    }

    jobObject = createJobObjectHandle();
    cancelRequested.store(false);

    std::thread watchdog;
    if (cancelAfterMs > 0) {
        watchdog = std::thread([cancelAfterMs] {
            Sleep(cancelAfterMs);
            std::lock_guard<std::mutex> lock(jobLock);
            cancelRequested.store(true);
            if (HANDLE job = jobObject) TerminateJobObject(job, 1);
        });
    }

    const std::size_t sep = script.find_last_of(L"\\/");
    const std::wstring workingDir = sep == std::wstring::npos ? appDir : script.substr(0, sep);
    const RunResult result = runScriptStreamed(shell, script, prefix, false, workingDir);

    const bool cancelled = cancelRequested.load();
    if (watchdog.joinable()) watchdog.join();

    // Report what the job still holds, so a leaked child is visible in the log
    // instead of only in the task list.
    if (jobObject) {
        JOBOBJECT_BASIC_ACCOUNTING_INFORMATION accounting{};
        if (QueryInformationJobObject(jobObject, JobObjectBasicAccountingInformation,
                                      &accounting, sizeof accounting, nullptr)) {
            std::fprintf(headlessLog, "job: %lu process(es) still running at end\n",
                         static_cast<unsigned long>(accounting.ActiveProcesses));
        }
    }

    int status = 0;
    if (result.stage != RunStage::Exited) {
        std::fprintf(headlessLog, "RESULT: %s\n", describeRunResult(result).c_str());
        status = 4;
    } else if (cancelled) {
        std::fprintf(headlessLog, "RESULT: cancelled (child exit code %lu)\n",
                     static_cast<unsigned long>(result.code));
        status = 3;
    } else if (result.code != 0) {
        std::fprintf(headlessLog, "RESULT: failed (exit code %lu)\n",
                     static_cast<unsigned long>(result.code));
        status = 1;
    } else {
        std::fwrite("RESULT: ok\n", 1, 12, headlessLog);
    }

    std::fflush(headlessLog);
    std::fclose(headlessLog);
    headlessLog = nullptr;
    headlessOutput.store(false);

    // Closing the job object kills anything the script left running.
    if (jobObject) {
        CloseHandle(jobObject);
        jobObject = nullptr;
    }
    return status;
}

// `--record-installed=<ini> --prefix=<dir> --token=<name@version>` applies one
// production-path updateInstalledFile() call and exits. Used by the state-lock
// test so the real LockFileEx path is exercised across separate processes.
int runRecord(const std::wstring &ini, const std::wstring &prefix, const std::string &token) {
    const std::string key = prefixKey(prefix);
    return updateInstalledFile(ini, key, token) ? 0 : 1;
}

int runRecordMain(int argc, char **argv);

int runRecordMain(int argc, char **argv) {
    std::string iniArg, prefixArg, tokenArg;
    for (int i = 1; i < argc; ++i) {
        const char *arg = argv[i];
        auto take = [&](const char *name, std::string &out) {
            const std::size_t len = std::strlen(name);
            if (std::strncmp(arg, name, len) == 0 && arg[len] == '=') out = arg + len + 1;
        };
        take("--record-installed", iniArg);
        take("--prefix", prefixArg);
        take("--token", tokenArg);
    }
    if (iniArg.empty() || prefixArg.empty() || tokenArg.empty()) {
        std::fprintf(stderr, "--record-installed, --prefix and --token are required\n");
        return 2;
    }

    std::wstring ini, prefix;
    std::string error;
    if (!utf8ToWstr(iniArg, ini)) {
        std::fprintf(stderr, "invalid state file path\n");
        return 2;
    }
    if (!resolveDirectory(prefixArg, L"C:\\w64devkit", prefix, error)) {
        std::fprintf(stderr, "invalid prefix: %s\n", error.c_str());
        return 2;
    }
    return runRecord(ini, stripTrailingSeparators(prefix), tokenArg);
}

int runHeadlessMain(int argc, char **argv) {
    std::string scriptArg, logArg, prefixArg, toolchainArg, cancelArg;
    for (int i = 1; i < argc; ++i) {
        const char *arg = argv[i];
        auto take = [&](const char *name, std::string &out) {
            const std::size_t len = std::strlen(name);
            if (std::strncmp(arg, name, len) == 0 && arg[len] == '=') out = arg + len + 1;
        };
        take("--run-script", scriptArg);
        take("--log", logArg);
        take("--prefix", prefixArg);
        take("--toolchain", toolchainArg);
        take("--cancel-after-ms", cancelArg);
    }
    if (scriptArg.empty() || logArg.empty()) {
        std::fprintf(stderr, "--run-script and --log are required together\n");
        return 2;
    }

    // The executable's own directory is optional here: a failure to resolve it
    // must not block a headless run.
    resolveAppDir();

    std::wstring script, logPath, prefix, toolchain;
    std::string error;
    if (!resolveDirectory(scriptArg, std::wstring(), script, error) || script.empty()) {
        std::fprintf(stderr, "invalid script path: %s\n", error.c_str());
        return 2;
    }
    if (GetFileAttributesW(script.c_str()) == INVALID_FILE_ATTRIBUTES) {
        std::fprintf(stderr, "script not found: %s\n", wstrToUtf8(script).c_str());
        return 2;
    }
    if (!utf8ToWstr(logArg, logPath)) {
        std::fprintf(stderr, "invalid log path\n");
        return 2;
    }
    if (!resolveDirectory(prefixArg, L"C:\\w64devkit", prefix, error)) {
        std::fprintf(stderr, "invalid prefix: %s\n", error.c_str());
        return 2;
    }
    if (!resolveDirectory(prefixArg, defaultPrefix(), prefix, error)) {
        std::fprintf(stderr, "invalid prefix: %s\n", error.c_str());
        return 2;
    }
    if (!toolchainArg.empty()) {
        // Accepted for compatibility with existing scripts; the shell is always
        // resolved from <prefix>/bin.
        std::fprintf(stderr, "note: --toolchain is ignored; using <prefix>/bin\n");
    }
    const DWORD cancelAfterMs =
        cancelArg.empty() ? 0 : static_cast<DWORD>(std::strtoul(cancelArg.c_str(), nullptr, 10));
    return runHeadless(script, stripTrailingSeparators(prefix), cancelAfterMs, logPath);
}

}  // namespace

// ---- Entry point ----------------------------------------------------------

int main(int argc, char **argv) {
    if (argc > 1 && std::strncmp(argv[1], "--self-test", 11) == 0) {
        std::wstring logPath;
        const char *inlinePath = std::strchr(argv[1], '=');
        if (inlinePath && *(inlinePath + 1) && !utf8ToWstr(inlinePath + 1, logPath))
            return 2;
        if (logPath.empty()) {
            wchar_t tempDir[MAX_PATH] = {0};
            if (!GetTempPathW(MAX_PATH, tempDir)) return 2;
            logPath = std::wstring(tempDir) + L"w64devkit-tools-selftest.log";
        }
        return runSelfTest(logPath);
    }

    for (int i = 1; i < argc; ++i) {
        const char *arg = argv[i];
        if (std::strncmp(arg, "--record-installed", 18) == 0) return runRecordMain(argc, argv);
        if (std::strncmp(arg, "--run-script", 12) == 0 || std::strncmp(arg, "--log=", 6) == 0)
            return runHeadlessMain(argc, argv);
    }

    if (!resolveAppDir()) {
        std::fprintf(stderr, "Error: unable to resolve the application directory.\n");
        return 1;
    }

    uiInitOptions options{};
    options.Size = sizeof(uiInitOptions);
    const char *initError = uiInit(&options);
    if (initError) {
        std::fprintf(stderr, "Error initializing libui: %s\n", initError);
        uiFreeInitError(initError);
        return 1;
    }

    initLibs();
    rebuildLibFilter();
    initTests();
    rebuildTestFilter();

    window = uiNewWindow("w64devkit Tools", 900, 760, 0);
    uiWindowSetMargined(window, 1);

    auto *vbox = uiNewVerticalBox();
    uiBoxSetPadded(vbox, 1);
    uiWindowSetChild(window, uiControl(vbox));

    auto *hbox = uiNewHorizontalBox();
    uiBoxSetPadded(hbox, 1);
    uiBoxAppend(vbox, uiControl(hbox), 0);

    uiBoxAppend(hbox, uiControl(uiNewLabel("Install prefix:")), 0);
    prefixEntry = uiNewEntry();
    uiEntrySetText(prefixEntry, "C:/w64devkit");
    uiEntryOnChanged(prefixEntry, onPrefixChanged, nullptr);
    uiBoxAppend(hbox, uiControl(prefixEntry), 1);

    // The toolchain always lives in <prefix>/bin (w64devkit ships sh.exe there),
    // so there is no separate toolchain field. Availability is checked below.
    uiBoxAppend(vbox,
                uiControl(uiNewLabel("The prefix must be a w64devkit folder (its bin\\ folder "
                                     "contains sh.exe, shipped with w64devkit).")),
                0);

    uiBoxAppend(vbox, uiControl(uiNewHorizontalSeparator()), 0);

    auto *tab = uiNewTab();
    uiBoxAppend(vbox, uiControl(tab), 1);

    // ===== Install tab =====
    auto *installVBox = uiNewVerticalBox();
    uiBoxSetPadded(installVBox, 1);
    uiTabAppend(tab, "Install", uiControl(installVBox));

    auto *libGroup = uiNewGroup("Libraries");
    uiBoxAppend(installVBox, uiControl(libGroup), 1);

    libTable = makeTable(&libTableModel, &libTableModelHandler);
    uiTableHeaderSetVisible(libTable, 1);
    uiTableAppendCheckboxColumn(libTable, "#", 0, uiTableModelColumnAlwaysEditable);
    uiTableAppendTextColumn(libTable, "Description", 1, uiTableModelColumnNeverEditable, nullptr);
    uiTableAppendTextColumn(libTable, "Dependencies", 2, uiTableModelColumnNeverEditable, nullptr);
    uiGroupSetChild(libGroup, uiControl(libTable));
    uiTableColumnSetWidth(libTable, 0, 20);
    uiTableColumnSetWidth(libTable, 1, 400);
    uiTableColumnSetWidth(libTable, 2, 200);
    lastLibRowCount = static_cast<int>(libFilteredIndices.size());

    auto *filterBox = uiNewHorizontalBox();
    uiBoxSetPadded(filterBox, 1);
    uiBoxAppend(installVBox, uiControl(filterBox), 0);
    uiBoxAppend(filterBox, uiControl(uiNewLabel("Filter:")), 0);
    filterEntry = uiNewEntry();
    uiEntryOnChanged(filterEntry, onFilterChanged, nullptr);
    uiBoxAppend(filterBox, uiControl(filterEntry), 1);

    auto *installBtnBox = uiNewHorizontalBox();
    uiBoxSetPadded(installBtnBox, 1);
    uiBoxAppend(installVBox, uiControl(installBtnBox), 0);

    auto *selectAllBtn = uiNewButton(" Select All ");
    uiButtonOnClicked(selectAllBtn, onSelectAll, nullptr);
    uiBoxAppend(installBtnBox, uiControl(selectAllBtn), 0);

    auto *deselectAllBtn = uiNewButton(" Deselect All ");
    uiButtonOnClicked(deselectAllBtn, onDeselectAll, nullptr);
    uiBoxAppend(installBtnBox, uiControl(deselectAllBtn), 0);

    installBtn = uiNewButton(" Install Selected ");
    uiButtonOnClicked(installBtn, onInstall, nullptr);
    uiBoxAppend(installBtnBox, uiControl(installBtn), 0);

    forceUpdateCb = uiNewCheckbox("Force Update");
    uiBoxAppend(installBtnBox, uiControl(forceUpdateCb), 0);

    // ===== Test tab =====
    auto *testVBox = uiNewVerticalBox();
    uiBoxSetPadded(testVBox, 1);
    uiTabAppend(tab, "Test", uiControl(testVBox));

    auto *testGroup = uiNewGroup("Tests");
    uiBoxAppend(testVBox, uiControl(testGroup), 1);

    testTable = makeTable(&testTableModel, &testTableModelHandler);
    uiTableHeaderSetVisible(testTable, 1);
    uiTableAppendCheckboxColumn(testTable, "#", 0, uiTableModelColumnAlwaysEditable);
    uiTableAppendTextColumn(testTable, "Description", 1, uiTableModelColumnNeverEditable, nullptr);
    uiTableAppendTextColumn(testTable, "Dependencies", 2, uiTableModelColumnNeverEditable, nullptr);
    uiGroupSetChild(testGroup, uiControl(testTable));
    uiTableColumnSetWidth(testTable, 0, 20);
    uiTableColumnSetWidth(testTable, 1, 400);
    uiTableColumnSetWidth(testTable, 2, 200);
    lastTestRowCount = static_cast<int>(testFilteredIndices.size());

    auto *testFilterBox = uiNewHorizontalBox();
    uiBoxSetPadded(testFilterBox, 1);
    uiBoxAppend(testVBox, uiControl(testFilterBox), 0);
    uiBoxAppend(testFilterBox, uiControl(uiNewLabel("Filter:")), 0);
    testFilterEntry = uiNewEntry();
    uiEntryOnChanged(testFilterEntry, onTestFilterChanged, nullptr);
    uiBoxAppend(testFilterBox, uiControl(testFilterEntry), 1);

    auto *testBtnBox = uiNewHorizontalBox();
    uiBoxSetPadded(testBtnBox, 1);
    uiBoxAppend(testVBox, uiControl(testBtnBox), 0);

    auto *selectAllTestsBtn = uiNewButton(" Select All ");
    uiButtonOnClicked(selectAllTestsBtn, onSelectAllTests, nullptr);
    uiBoxAppend(testBtnBox, uiControl(selectAllTestsBtn), 0);

    auto *deselectAllTestsBtn = uiNewButton(" Deselect All ");
    uiButtonOnClicked(deselectAllTestsBtn, onDeselectAllTests, nullptr);
    uiBoxAppend(testBtnBox, uiControl(deselectAllTestsBtn), 0);

    buildTestBtn = uiNewButton(" Build Selected ");
    buttonsAlive = true;
    uiButtonOnClicked(buildTestBtn, onBuildTests, nullptr);
    uiBoxAppend(testBtnBox, uiControl(buildTestBtn), 0);

    uiBoxAppend(vbox, uiControl(uiNewLabel("Output:")), 0);
    outputPane = uiNewMultilineEntry();
    uiMultilineEntrySetReadOnly(outputPane, 1);
    uiBoxAppend(vbox, uiControl(outputPane), 1);

    uiWindowOnClosing(window, onClosing, nullptr);
    uiControlShow(uiControl(window));
    setWindowIcon(window);
    // Startup availability check: a prefix without bin\sh.exe cannot run any
    // script, so say so before the first click and keep the buttons disabled.
    refreshPrefixState();
    uiMain();

    // Backstop: the UI is gone, so make sure no worker or child survives the
    // process. The worker stops its loop as soon as cancellation is visible.
    if (jobActive) {
        cancelRequested.store(true);
        if (jobObject) TerminateJobObject(jobObject, 1);
        joinWorker(15000);
    }
    if (jobObject) {
        CloseHandle(jobObject);
        jobObject = nullptr;
    }
    if (libTableModel) {
        uiFreeTableModel(libTableModel);
        libTableModel = nullptr;
    }
    if (testTableModel) {
        uiFreeTableModel(testTableModel);
        testTableModel = nullptr;
    }
    uiUninit();
    return 0;
}
