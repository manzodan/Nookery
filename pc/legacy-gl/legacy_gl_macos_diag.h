/* legacy_gl_macos_diag.h - macOS-only drawable probe for the black-screen
 * diagnosis (2026-12-02).
 *
 * The GL context is current on the right window, yet the default
 * framebuffer reports GL_FRAMEBUFFER_UNDEFINED (0x8219): the context has
 * no drawable. This probe inspects the real NSView / NSOpenGLContext
 * state (content view, layer-backing, current context's view) and, when
 * the framebuffer is not complete, attempts a repair: un-layer-back the
 * content view, drop any orphaned Metal subview, re-attach the current
 * context's view and update it. The result is a one-line summary for the
 * frame-stats log. Implemented in legacy_gl_macos_diag.mm; macOS only. */
#pragma once

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Inspects the SDL window's NSView and current GL context drawable state
 * and attempts a re-attach when the default framebuffer is incomplete.
 * Writes a one-line summary into buf (always NUL-terminated). Returns 1
 * when the default framebuffer is complete after the probe, 0 otherwise.
 * sdl_window is an SDL_Window*. Safe to call from the game thread. */
int pc_legacy_gl_macos_drawable_diag(void* sdl_window, char* buf, size_t len);

/* Resize repair: always detaches, re-attaches and updates the current
 * GL context's drawable, even when the framebuffer already reports
 * complete (after a resize it can be complete yet stale). Returns 1
 * when the default framebuffer is complete afterwards, 0 otherwise.
 * sdl_window is an SDL_Window*. Safe to call from the game thread. */
int pc_legacy_gl_macos_drawable_resize(void* sdl_window);

#ifdef __cplusplus
}
#endif
