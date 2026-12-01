/* legacy_gl_texture_pack.h - stub texture-pack hook for the restored legacy
 * OpenGL renderer.
 *
 * The legacy renderer called into pc_texture_pack.c (DDS/BC7 HD texture
 * packs) for HD replacements. That system was replaced in 1.0 by
 * acgc_texture_replacements.cpp, which is built on Aurora textures and has
 * no GL-side lookup API. The legacy hook is therefore disabled in the
 * legacy-gl build: pc_texture_pack_active() always returns 0, so the
 * renderer falls back to decoding the game's own textures.
 */
#ifndef LEGACY_GL_TEXTURE_PACK_H
#define LEGACY_GL_TEXTURE_PACK_H

#include "pc_platform.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Returns GL texture ID for an HD replacement, or 0 if none found.
 * Legacy-gl build: always 0 (no HD replacement). */
static inline GLuint pc_texture_pack_lookup(const void* data, int data_size,
                                            int w, int h, unsigned int fmt,
                                            const void* tlut_data, int tlut_entries,
                                            int tlut_is_be, int* out_w, int* out_h) {
    (void)data; (void)data_size; (void)w; (void)h; (void)fmt;
    (void)tlut_data; (void)tlut_entries; (void)tlut_is_be;
    (void)out_w; (void)out_h;
    return 0;
}

/* Legacy-gl build: texture packs are never active. */
static inline int pc_texture_pack_active(void) {
    return 0;
}

#ifdef __cplusplus
}
#endif

#endif /* LEGACY_GL_TEXTURE_PACK_H */
