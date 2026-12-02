/* legacy_gl.h - glue between Aurora's SDL3 window and the restored legacy
 * OpenGL renderer (legacy-gl backend only).
 *
 * The legacy renderer needs a current GL 3.3 core context and a present
 * step; both come from Aurora's SDL3 window in this build. The frame
 * begin/end hooks are called from ac_aurora_begin_frame /
 * ac_aurora_end_frame in pc/src/aurora_platform.cpp.
 */
#ifndef NOOKERY_LEGACY_GL_H
#define NOOKERY_LEGACY_GL_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Create the GL context on Aurora's window, load glad, and run pc_gx_init().
 * Call once, after aurora_initialize(). Returns 0 on success, -1 on failure. */
int pc_legacy_gl_init(void);

/* Run pc_gx_shutdown(), tear down the RmlUi/ImGui backends, and destroy
 * the GL context. Safe to call when init did not complete. */
void pc_legacy_gl_shutdown(void);

/* One frame: runs pc_gx_begin_frame() (clears, resets per-frame state). */
void pc_legacy_gl_begin_frame(void);

/* Present: SDL_GL_SwapWindow on Aurora's window. */
void pc_legacy_gl_end_frame(void);

/* One-line GL-state summary for the black-screen diagnosis (see
 * pc_gx_frame_diagnostics): which framebuffer is bound, viewport,
 * scissor and clear colour at end of frame. Implemented in
 * legacy_gl_gx.c, where the GX state lives. */
void pc_gx_frame_diagnostics(char* buf, size_t len);

/* One-line present-path summary for the black-screen diagnosis:
 * which SDL renderer (if any) owns the window, whether the window was
 * created with the OPENGL flag, whether our GL context is current on
 * this thread, and the pending GL error. Implemented in legacy_gl.cpp,
 * where the context lives. */
void pc_legacy_gl_present_diagnostics(char* buf, size_t len);

/* GX API entry used by the Aurora stubs below (defined in legacy_gl_gx.c). */
void GXFlush(void);

#ifdef __cplusplus
}
#endif

#endif /* NOOKERY_LEGACY_GL_H */
