#include <imgui/imgui.h>
#include <imgui/imgui_impl_glfw.h>
#include <imgui/imgui_impl_opengl3.h>
#include <stdio.h>

/* Keep live references to the backend entry points so the linker has to pull
 * them out of the static archive; taking an address alone can be discarded. */
static void (*volatile keep_glfw)(void) = (void (*)(void))&ImGui_ImplGlfw_InitForOpenGL;
static void (*volatile keep_gl3)(void) = (void (*)(void))&ImGui_ImplOpenGL3_Init;

int main(void) {
    printf("imgui %s\n", IMGUI_VERSION);

    ImGui::CreateContext();
    ImGui::StyleColorsDark();
    ImGui::DestroyContext();

    if (keep_glfw == NULL || keep_gl3 == NULL) {
        fprintf(stderr, "imgui backends were not resolved from the archive\n");
        return 1;
    }

    printf("OK\n");
    return 0;
}
