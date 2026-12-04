/* legacy_gl.cpp - glue between Aurora's SDL3 window and the restored legacy
 * OpenGL renderer, plus stubs for the Aurora GX symbols that Nookery's pc/
 * code calls but which live in the aurora_gx target (not linked in the
 * legacy-gl build, where AURORA_ENABLE_GX is OFF).
 *
 * GL context: Aurora (BACKEND_NULL) creates the SDL3 window; this file
 * creates a GL 3.3 core context on it, loads glad, and runs pc_gx_init().
 * Present/pacing: pc_gx_begin_frame() runs from ac_aurora_begin_frame()
 * and SDL_GL_SwapWindow from ac_aurora_end_frame().
 *
 * UI: Aurora's RmlUi + ImGui stack is GX-gated, so the legacy build
 * provides its own GL backends (legacy_gl_rmlui.cpp / legacy_gl_imgui.cpp),
 * initialized here after pc_gx_init() and torn down in
 * pc_legacy_gl_shutdown(). RmlUi renders into the back buffer in
 * pc_legacy_gl_end_frame(); ImGui frames start in pc_legacy_gl_begin_frame().
 *
 * Stubs (signatures match <aurora/gfx.h> / <dolphin/gx/GXAurora.h>):
 * - AuroraSetViewportPolicy: no-op; the legacy renderer sizes its own
 *   viewport from g_pc_window_w/h.
 * - AuroraGetRenderSize: returns Aurora's window framebuffer size, which
 *   aurora_main.cpp's update_render_size() copies into g_pc_window_w/h.
 * - AuroraGXSync: flushes pending GX draws (GXFlush).
 * - aurora_get_stats: static zeroed AuroraStats (no pipelines in GL).
 * - aurora_get_fps: 0 (no Aurora frame timing in this build).
 * - aurora_enable_vsync: maps onto SDL_GL_SetSwapInterval.
 */
#include "legacy_gl.h"
#ifdef __APPLE__
#include "legacy_gl_macos_diag.h"
#endif
#include "legacy_gl_imgui.hpp"
#include "legacy_gl_rmlui.hpp"

#include <cstdio>
#include <cstring>

#include <SDL3/SDL.h>
#include <aurora/aurora.h>
#include <aurora/gfx.h>
#include <dolphin/gx/GXAurora.h>
#include <glad/gl.h>

#include "pc_platform.h"
#include "acgc/texture_replacements.hpp"
#include "legacy_gl_gx_internal.h"

static SDL_GLContext s_gl_context = nullptr;

int pc_legacy_gl_init(void) {
    SDL_Window* window = aurora_get_window();
    if (!window) {
        std::fprintf(stderr, "[legacy-gl] aurora_get_window() returned null\n");
        return -1;
    }

    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);

    s_gl_context = SDL_GL_CreateContext(window);
    if (!s_gl_context) {
        std::fprintf(stderr, "[legacy-gl] SDL_GL_CreateContext failed: %s\n", SDL_GetError());
        return -1;
    }
    if (!SDL_GL_MakeCurrent(window, s_gl_context)) {
        std::fprintf(stderr, "[legacy-gl] SDL_GL_MakeCurrent failed: %s\n", SDL_GetError());
        return -1;
    }
    if (!gladLoadGL(reinterpret_cast<GLADloadfunc>(SDL_GL_GetProcAddress))) {
        std::fprintf(stderr, "[legacy-gl] gladLoadGL failed\n");
        return -1;
    }

    /* Window size for the renderer (pc_gx_init/begin_frame use it). */
    AuroraWindowSize size = aurora_get_window_size();
    g_pc_window_w = static_cast<int>(size.fb_width ? size.fb_width : size.width);
    g_pc_window_h = static_cast<int>(size.fb_height ? size.fb_height : size.height);

    pc_gx_init();
    const GLubyte* version = glGetString(GL_VERSION);
    std::fprintf(stderr, "[legacy-gl] GL context ready (%dx%d), %s\n",
                 g_pc_window_w, g_pc_window_h, version ? (const char*)version : "?");

    /* UI backends (GL RmlUi + ImGui). Aurora's UI stack is GX-gated, so the
     * legacy build provides its own; both render into this GL context. */
    if (legacy_gl_rmlui_initialize() != 0) {
        std::fprintf(stderr, "[legacy-gl] legacy_gl_rmlui_initialize failed\n");
        SDL_GL_DestroyContext(s_gl_context);
        s_gl_context = nullptr;
        return -1;
    }
    if (legacy_gl_imgui_initialize(window, s_gl_context) != 0) {
        std::fprintf(stderr, "[legacy-gl] legacy_gl_imgui_initialize failed\n");
        legacy_gl_rmlui_shutdown();
        SDL_GL_DestroyContext(s_gl_context);
        s_gl_context = nullptr;
        return -1;
    }
    return 0;
}

void pc_legacy_gl_shutdown(void) {
    legacy_gl_imgui_shutdown();
    legacy_gl_rmlui_shutdown();
    pc_gx_shutdown();
    SDL_Window* window = aurora_get_window();
    if (s_gl_context && window) {
        SDL_GL_DestroyContext(s_gl_context);
    }
    s_gl_context = nullptr;
}

void pc_legacy_gl_begin_frame(void) {
#ifdef __APPLE__
    /* Persistent drawable repair (2026-12-03): the default framebuffer
     * reports GL_FRAMEBUFFER_UNDEFINED on this Mac, so the context has
     * no drawable. The probe in legacy_gl_macos_diag.c re-attaches the
     * context's view and updates it. The first version of this loop
     * stopped after the first success — but resizing the window destroys
     * the drawable again and the screen went black, with nothing left to
     * re-run the repair. So re-check every frame and re-run the repair
     * whenever the framebuffer is incomplete. The steady-state cost is
     * one status query per frame; the repair itself only runs while the
     * framebuffer is broken. Never give up: a resize can leave the
     * framebuffer incomplete for many frames, and giving up after 600
     * would leave the screen black for good. The counter only drives
     * the log line.
     *
     * Resize note (2026-12-03 evening): after a resize the framebuffer
     * can report COMPLETE while the screen is still black — the drawable
     * is stale (old size) rather than missing, and "drawable fixed" is a
     * false positive. Worse, the diag probe only repairs when the
     * framebuffer is incomplete, so on a resize it did nothing at all and
     * the 5-frame retry was a no-op. So on a resize, use the resize
     * function (pc_legacy_gl_macos_drawable_resize), which always
     * detaches, re-attaches and updates the drawable, and re-bind the
     * GL context each time so the swap presents the rebuilt drawable. */
    {
        static int s_drawable_fails = 0;
        static int s_last_w = -1, s_last_h = -1;
        static int s_resize_repair_frames = 0;
        int w = 0, h = 0;
        SDL_GetWindowSizeInPixels(aurora_get_window(), &w, &h);
        bool size_changed = (s_last_w != -1 && (w != s_last_w || h != s_last_h));
        if (size_changed) {
            std::fprintf(stderr, "[legacy-gl] window resized to %dx%d, re-running drawable repair\n", w, h);
            s_resize_repair_frames = 5;
        }
        s_last_w = w; s_last_h = h;
        if (s_resize_repair_frames > 0) {
            --s_resize_repair_frames;
        }
        if (s_resize_repair_frames > 0 || size_changed) {
            /* Resize path: the diag probe does nothing when the
             * framebuffer already reports complete, so a resize that
             * leaves a stale (old-size) drawable was never actually
             * repaired. Use the resize function, which always
             * re-attaches and updates the drawable. */
            ++s_drawable_fails;
            if (pc_legacy_gl_macos_drawable_resize(aurora_get_window())) {
                if (s_gl_context) {
                    SDL_GL_MakeCurrent(aurora_get_window(), s_gl_context);
                }
                if (s_resize_repair_frames == 0 && !size_changed) {
                    std::fprintf(stderr,
                                 "[legacy-gl] drawable fixed after %d frame(s)\n",
                                 s_drawable_fails);
                    s_drawable_fails = 0;
                }
            } else if (s_drawable_fails == 1) {
                std::fprintf(stderr,
                             "[legacy-gl] drawable resize repair failed\n");
            }
        } else if (glCheckFramebufferStatus(GL_FRAMEBUFFER) !=
                   GL_FRAMEBUFFER_COMPLETE) {
            ++s_drawable_fails;
            char diag[640];
            if (pc_legacy_gl_macos_drawable_diag(aurora_get_window(), diag,
                                                 sizeof(diag))) {
                if (s_gl_context) {
                    SDL_GL_MakeCurrent(aurora_get_window(), s_gl_context);
                }
                std::fprintf(stderr,
                             "[legacy-gl] drawable fixed after %d frame(s)\n",
                             s_drawable_fails);
                s_drawable_fails = 0;
            } else if (s_drawable_fails == 1) {
                std::fprintf(stderr, "[legacy-gl] drawable repair: %s\n",
                             diag);
            }
        } else {
            s_drawable_fails = 0;
        }
    }
#endif
    pc_gx_begin_frame();
    /* Start the ImGui frame now; ac_debug_imgui_draw() populates it later
     * in ac_aurora_end_frame() / run_prelaunch(), and it is rendered in
     * pc_legacy_gl_end_frame(). */
    legacy_gl_imgui_new_frame();
}

void pc_legacy_gl_present_diagnostics(char* buf, size_t len) {
    /* Present-path state for the black-screen diagnosis (2026-12-02):
     * the forced magenta clear and the RmlUi prelaunch menu are both
     * invisible, so nothing the app draws ever reaches the screen. The
     * SDL renderer Aurora creates on this window, the window's OPENGL
     * flag, and whether our GL context is current on this thread are
     * the remaining suspects. Called after the swap in the stats block. */
    SDL_Window* window = aurora_get_window();
    const char* renderer_name = "none";
    if (window) {
        SDL_Renderer* renderer = SDL_GetRenderer(window);
        if (renderer) {
            const char* name = SDL_GetRendererName(renderer);
            renderer_name = name ? name : "?";
        }
    }
    SDL_GLContext cur = SDL_GL_GetCurrentContext();
    snprintf(buf, len,
             "present: renderer=%s win_flags=0x%x opengl_flag=%d ctx_current=%d ctx_is_ours=%d cur_win_is_ours=%d gl_err=%d",
             renderer_name,
             window ? (unsigned)SDL_GetWindowFlags(window) : 0,
             window ? (int)((SDL_GetWindowFlags(window) & SDL_WINDOW_OPENGL) != 0) : 0,
             cur != nullptr, cur == s_gl_context,
             window ? (int)(SDL_GL_GetCurrentWindow() == window) : 0,
             (int)glGetError());
#ifdef __APPLE__
    /* macOS drawable probe (2026-12-02): the default framebuffer is
     * GL_FRAMEBUFFER_UNDEFINED even after window move/resize, so the
     * drawable is fundamentally missing, not stale. Run the probe once
     * (it inspects the NSView/NSOpenGLContext and attempts a re-attach)
     * and append its one-line summary. Later samples show the outcome
     * in the fb_status field of the gl section. */
    static bool s_macos_diag_done = false;
    if (!s_macos_diag_done) {
        s_macos_diag_done = true;
        char diag[640];
        pc_legacy_gl_macos_drawable_diag(window, diag, sizeof(diag));
        size_t used = strlen(buf);
        if (used + 2 < len) {
            snprintf(buf + used, len - used, "; %s", diag);
        }
    }
#endif
}

void pc_legacy_gl_end_frame(void) {
    /* RmlUi first, then the ImGui debug overlay on top, then present. */
    legacy_gl_rmlui_render_frame();
    legacy_gl_imgui_render();
    SDL_Window* window = aurora_get_window();
    if (window) {
        SDL_GL_SwapWindow(window);
    }
}

/* --- Aurora GX stubs (aurora_gx target not linked in legacy-gl) --- */

void AuroraSetViewportPolicy(AuroraViewportPolicy policy) {
    /* No-op: the legacy renderer manages its own viewport. */
    (void)policy;
}

void AuroraGetRenderSize(u32* width, u32* height) {
    AuroraWindowSize size = aurora_get_window_size();
    if (width) *width = size.fb_width ? size.fb_width : size.width;
    if (height) *height = size.fb_height ? size.fb_height : size.height;
}

void AuroraGXSync(void) {
    GXFlush();
}

const AuroraStats* aurora_get_stats() {
    static const AuroraStats s_zero_stats{};
    return &s_zero_stats;
}

float aurora_get_fps() {
    return 0.0f;
}

void aurora_enable_vsync(bool enabled) {
    SDL_GL_SetSwapInterval(enabled ? 1 : 0);
}

/* --- Texture replacements (Aurora GX-gated, not linked in legacy-gl) ---
 * acgc_texture_replacements.cpp drives aurora::texture::*, which only
 * exists with AURORA_ENABLE_GX, so it is excluded from this build (see
 * CMakeLists.txt). The public API is stubbed here instead: the legacy
 * renderer has its own pack system, stubbed inactive
 * (pc_texture_pack_active() == 0), so there are never any replacements.
 * Callers: aurora_main.cpp (reload/shutdown at startup/exit) and the
 * settings UI (registration_count/directory for the pack row). */
namespace acgc::texture_replacements {

const std::filesystem::path& directory() {
    static const std::filesystem::path s_empty_path;
    return s_empty_path;
}

std::size_t registration_count() {
    return 0;
}

void reload() {
    /* No-op: no texture packs in the legacy-gl build. */
}

void shutdown() {
    /* No-op: nothing registered. */
}

} // namespace acgc::texture_replacements
