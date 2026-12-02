/* legacy_gl_imgui.hpp - Dear ImGui backend for the legacy-gl renderer.
 *
 * Aurora's ImGui backend (extern/aurora/lib/imgui.cpp) is GX-gated and
 * renders through an SDL_Renderer or WebGPU, so it cannot be used when
 * AURORA_ENABLE_GX is OFF. This file provides the same end result for the
 * legacy build: an ImGui context on the legacy GL context, with the stock
 * SDL3 + OpenGL3 backends, driving the F3 debug overlay in
 * pc/src/aurora_debug.cpp (ac_debug_imgui_init/draw). The prelaunch menu
 * itself is RmlUi, not ImGui; ImGui is only the debug overlay.
 *
 * Input: SDL events reach ImGui through an SDL event watch (the game's
 * input router does not forward to ImGui in this build). The game still
 * sees the same events; there is no capture arbitration between the debug
 * overlay and the game input router, so while the overlay is open the game
 * also receives keyboard/mouse input. The overlay is hidden by default.
 */
#pragma once

/* SDL_Window and SDL_GLContext come from SDL3 itself; do not redeclare
 * them (SDL3 defines SDL_GLContext as struct SDL_GLContextState*). */
#include <SDL3/SDL_video.h>

/* Create the ImGui context and init the SDL3 + OpenGL3 backends on the
 * given window/GL context, then run ac_debug_imgui_init() (Aurora's
 * imGuiInitCallback, which styles the debug overlay). Call once from
 * pc_legacy_gl_init(), after the GL context is current. Returns 0 on
 * success, -1 on failure. */
int legacy_gl_imgui_initialize(SDL_Window* window, SDL_GLContext gl_context);

/* Tear down ImGui (backends + context). Safe to call when not initialized. */
void legacy_gl_imgui_shutdown(void);

/* Start a new ImGui frame. Call once per frame from
 * pc_legacy_gl_begin_frame(), before any ImGui calls (ac_debug_imgui_draw
 * runs later in ac_aurora_end_frame / run_prelaunch). No-op when not
 * initialized. */
void legacy_gl_imgui_new_frame(void);

/* Render the current ImGui frame (ImGui::Render + OpenGL3 draw data) on
 * top of the scene and the RmlUi UI. Call from pc_legacy_gl_end_frame(),
 * after the RmlUi render and before the swap. No-op when not initialized. */
void legacy_gl_imgui_render(void);
