/* legacy_gl_imgui.cpp - Dear ImGui backend for the legacy-gl renderer.
 *
 * Stock SDL3 + OpenGL3 backends on the legacy GL context. The legacy
 * renderer uses GL 3.3 core, so the OpenGL3 backend is initialized with
 * GLSL "#version 330".
 */
#include "legacy_gl_imgui.hpp"

#include <cstdio>

#include <SDL3/SDL.h>
#include <imgui.h>
#include <backends/imgui_impl_opengl3.h>
#include <backends/imgui_impl_sdl3.h>

#include "aurora_debug.h"

namespace {

bool s_initialized = false;

/* Forward SDL events to ImGui. The game's input router does not forward to
 * ImGui in this build, so the watch is how the debug overlay sees keys
 * and mouse. Return true so the event stays in the queue for the game. */
bool SDLCALL imgui_event_watch(void* /*userdata*/, SDL_Event* event) {
  if (s_initialized) {
    ImGui_ImplSDL3_ProcessEvent(event);
  }
  return true;
}

} // namespace

int legacy_gl_imgui_initialize(SDL_Window* window, SDL_GLContext gl_context) {
  if (s_initialized) {
    return 0;
  }
  if (window == nullptr || gl_context == nullptr) {
    std::fprintf(stderr, "[legacy-gl-imgui] null window or GL context\n");
    return -1;
  }

  IMGUI_CHECKVERSION();
  ImGui::CreateContext();
  if (!ImGui_ImplSDL3_InitForOpenGL(window, gl_context)) {
    std::fprintf(stderr, "[legacy-gl-imgui] ImGui_ImplSDL3_InitForOpenGL failed: %s\n", SDL_GetError());
    ImGui::DestroyContext();
    return -1;
  }
  if (!ImGui_ImplOpenGL3_Init("#version 330")) {
    std::fprintf(stderr, "[legacy-gl-imgui] ImGui_ImplOpenGL3_Init failed\n");
    ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext();
    return -1;
  }

  /* Aurora's imGuiInitCallback (set in aurora_main.cpp): styles the debug
   * overlay. Aurora calls it from initialize_ui, which is GX-gated, so the
   * legacy build calls it here instead. */
  const AuroraWindowSize size = aurora_get_window_size();
  ac_debug_imgui_init(&size);

  SDL_AddEventWatch(imgui_event_watch, nullptr);
  s_initialized = true;
  std::fprintf(stderr, "[legacy-gl-imgui] ImGui ready (SDL3 + OpenGL3)\n");
  return 0;
}

void legacy_gl_imgui_shutdown(void) {
  if (!s_initialized) {
    return;
  }
  s_initialized = false;
  SDL_RemoveEventWatch(imgui_event_watch, nullptr);
  ImGui_ImplOpenGL3_Shutdown();
  ImGui_ImplSDL3_Shutdown();
  ImGui::DestroyContext();
}

void legacy_gl_imgui_new_frame(void) {
  if (!s_initialized) {
    return;
  }
  ImGui_ImplOpenGL3_NewFrame();
  ImGui_ImplSDL3_NewFrame();
  ImGui::NewFrame();
}

void legacy_gl_imgui_render(void) {
  if (!s_initialized) {
    return;
  }
  ImGui::Render();
  ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
}
