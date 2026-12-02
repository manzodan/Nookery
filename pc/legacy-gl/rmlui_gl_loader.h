/* rmlui_gl_loader.h - custom GL loader for RmlUi's stock GL3 renderer.
 *
 * RmlUi's bundled glad2 loader (Backends/RmlUi_Include_GL3.h) defines the
 * same `glad_gl*` / `gladLoadGL` symbols as the legacy renderer's glad1
 * loader (pc/legacy-gl/glad/), so linking both collides. Point RmlUi at
 * the legacy glad1 loader instead via RMLUI_GL3_CUSTOM_LOADER: RmlUi
 * then uses the legacy glad1 function pointers, loaded by
 * pc_legacy_gl_init() before the RmlUi backend is initialized, and
 * RmlGL3::Initialize()/Shutdown() become no-ops.
 *
 * This header must NOT be included anywhere except through RmlUi's
 * RmlUi_Renderer_GL3.cpp (via the RMLUI_GL3_CUSTOM_LOADER definition on
 * the rmlui_backends_gl target). It is deliberately not a public header
 * of the legacy renderer.
 */
#pragma once

#include <glad/gl.h>
