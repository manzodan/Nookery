/* legacy_gl_rmlui.hpp - GL RmlUi backend for the legacy-gl renderer.
 *
 * Aurora's RmlUi stack is GX-gated and WebGPU-based (extern/aurora/lib/
 * rmlui.cpp renders the UI into an offscreen WebGPU target composited by
 * the GX present pass), so it cannot be used when AURORA_ENABLE_GX is OFF.
 * This file implements the same public aurora::rmlui API (see
 * <aurora/rmlui.hpp>) on top of RmlUi's stock GL3 renderer and SDL system
 * interface, rendering the UI directly into the GL back buffer on top of
 * the scene the legacy renderer already drew that frame.
 *
 * Differences from Aurora's backend, by design:
 * - No offscreen render target and no letterboxed present viewport: the
 *   RmlUi context covers the whole window framebuffer, and window input
 *   coordinates map linearly onto it.
 * - The "glass" backdrop filter is registered (documents can use it) but
 *   the stock GL3 renderer has no filter shader for it, so it renders as
 *   no filter instead of refracting the scene behind the element. No
 *   current document uses it.
 * - Textures load from PNG via SDL3's built-in PNG loader (the prelaunch
 *   logo is a PNG); the stock GL3 renderer only understands TGA.
 */
#pragma once

/* Initialize the RmlUi GL backend: load RmlUi's GL functions, create the
 * system/render/file interfaces, Rml::Initialise, register the glass
 * filter and image effects, and create the "main" context sized to the
 * framebuffer. Call once from pc_legacy_gl_init(), after the GL context
 * is current. Returns 0 on success, -1 on failure. */
int legacy_gl_rmlui_initialize(void);

/* Tear down RmlUi (Rml::Shutdown + RmlGL3::Shutdown). Safe to call when
 * not initialized. Call after acgc::ui::shutdown(), before the GL context
 * is destroyed. */
void legacy_gl_rmlui_shutdown(void);

/* Render one UI frame into the current GL back buffer: sync the context
 * metrics to the framebuffer size, Update, and draw the context on top of
 * the scene already rendered this frame. Call from
 * pc_legacy_gl_end_frame(), before the swap. No-op when not initialized.
 * Does NOT clear the back buffer. */
void legacy_gl_rmlui_render_frame(void);
