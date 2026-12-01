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

#include <cstdio>

#include <SDL3/SDL.h>
#include <aurora/aurora.h>
#include <aurora/gfx.h>
#include <dolphin/gx/GXAurora.h>
#include <glad/gl.h>

#include "pc_platform.h"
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
    return 0;
}

void pc_legacy_gl_shutdown(void) {
    pc_gx_shutdown();
    SDL_Window* window = aurora_get_window();
    if (s_gl_context && window) {
        SDL_GL_DestroyContext(s_gl_context);
    }
    s_gl_context = nullptr;
}

void pc_legacy_gl_begin_frame(void) {
    pc_gx_begin_frame();
}

void pc_legacy_gl_end_frame(void) {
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
