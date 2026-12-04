// legacy_gl_macos_diag.c - macOS-only drawable probe for the black-screen
// diagnosis (2026-12-02). Plain C, deliberately NOT Objective-C.
//
// The GL context is current on the right window, yet the default
// framebuffer reports GL_FRAMEBUFFER_UNDEFINED: the context has no
// drawable, so every clear/draw is rejected with GL_INVALID_FRAMEBUFFER_
// OPERATION (1286) and nothing ever reaches the screen. Resizing/moving
// the window (which re-runs SDL's drawable update) does not fix it, so
// the drawable is fundamentally missing, not stale. This probe reads the
// ground truth from AppKit: the window's content view, whether it is
// layer-backed (an NSOpenGLContext cannot draw into a layer-backed
// view), whether an orphaned Metal subview is covering it, and whether
// the current NSOpenGLContext actually has that view attached. When the
// framebuffer is incomplete it attempts a repair and reports the
// framebuffer status before and after.
//
// Plain C on purpose: it talks to AppKit through the Objective-C
// runtime (objc_msgSend and friends) instead of using the Objective-C
// language. An earlier Objective-C++ (.mm) version required
// enable_language(OBJCXX), which made CMake compile SDL's .m files as
// OBJCXX and broke Danny's build; a pure Objective-C (.m) rewrite then
// failed at configure with CMAKE_OBJC_COMPILE_OBJECT unset — CMake
// could not set up Objective-C compiling at all in a fresh build
// directory. This file needs no OBJC/OBJCXX language support, so it
// cannot break the build that way. It is Apple-only and is never
// compiled on Linux (the subdirectory is skipped there).

#include <objc/message.h>
#include <objc/objc.h>
#include <objc/runtime.h>

#include <OpenGL/OpenGL.h>
#include <SDL3/SDL.h>

#include <pthread.h>
#include <stdio.h>
#include <string.h>

#include <glad/gl.h>

#include "legacy_gl_macos_diag.h"

// objc_msgSend must be cast to the exact signature of each call (the
// standard approach; no struct or floating-point returns are used, so
// the plain objc_msgSend entry point is correct on x86_64 and arm64).
// NSUInteger is unsigned long on 64-bit macOS; it lives in Foundation,
// so it is spelled out here instead.
typedef id (*msg_send_id)(id, SEL);
typedef BOOL (*msg_send_bool)(id, SEL);
typedef void (*msg_send_void)(id, SEL);
typedef void (*msg_send_void_id)(id, SEL, id);
typedef void (*msg_send_void_bool)(id, SEL, BOOL);
typedef unsigned long (*msg_send_ulong)(id, SEL);
typedef id (*msg_send_id_ulong)(id, SEL, unsigned long);

static const char *class_name_of(id obj) {
    Class cls;
    const char *name;
    if (!obj) {
        return "(nil)";
    }
    cls = object_getClass(obj);
    if (!cls) {
        return "(nil)";
    }
    name = class_getName(cls);
    return name ? name : "(nil)";
}

static int class_name_contains(id obj, const char *needle) {
    const char *name = class_name_of(obj);
    return name && strcasestr(name, needle) != NULL;
}

int pc_legacy_gl_macos_drawable_diag(void *sdl_window, char *buf,
                                     size_t len) {
    SDL_Window *window;
    id nswindow;
    id content_view;
    char cv_class[64];
    char layer_class[64];
    int wants_layer;
    unsigned long subview_count;
    int metal_subview;
    id cur;
    int cur_ctx;
    const char *ctx_view_state;
    int ctx_view_is_cv;
    int vscreen;
    int renderer_id;
    unsigned fb_before;
    unsigned fb_after;
    unsigned gl_err;
    int repaired;
    id ctx_view;
    CGLContextObj cgl;
    GLint rid;
    id layer;
    id subviews;
    unsigned long i;
    id sv;
    id subs_copy;
    unsigned long n;

    if (!buf || len == 0) {
        return 0;
    }
    buf[0] = '\0';

    // NSView/NSOpenGLContext are main-thread only; the game loop runs
    // on the main thread, so this is normally true.
    if (!pthread_main_np()) {
        return 0;
    }

    snprintf(cv_class, sizeof(cv_class), "(nil)");
    snprintf(layer_class, sizeof(layer_class), "(nil)");
    wants_layer = 0;
    subview_count = 0;
    metal_subview = 0;
    cur_ctx = 0;
    ctx_view_state = "nil";
    ctx_view_is_cv = 0;
    vscreen = -1;
    renderer_id = -1;
    fb_before = 0;
    fb_after = 0;
    gl_err = 0;
    repaired = 0;

    window = (SDL_Window *)sdl_window;
    nswindow = NULL;
    if (window) {
        SDL_PropertiesID props = SDL_GetWindowProperties(window);
        void *p = props ? SDL_GetPointerProperty(
                              props, SDL_PROP_WINDOW_COCOA_WINDOW_POINTER,
                              NULL)
                        : NULL;
        nswindow = (id)p;
    }

    content_view = NULL;
    if (nswindow) {
        content_view = ((msg_send_id)objc_msgSend)(
            nswindow, sel_registerName("contentView"));
    }
    if (content_view) {
        snprintf(cv_class, sizeof(cv_class), "%s",
                 class_name_of(content_view));
        wants_layer =
            ((msg_send_bool)objc_msgSend)(content_view,
                                          sel_registerName("wantsLayer"))
                ? 1
                : 0;
        layer = ((msg_send_id)objc_msgSend)(content_view,
                                            sel_registerName("layer"));
        if (layer) {
            snprintf(layer_class, sizeof(layer_class), "%s",
                     class_name_of(layer));
        }
        subviews = ((msg_send_id)objc_msgSend)(
            content_view, sel_registerName("subviews"));
        if (subviews) {
            subview_count = ((msg_send_ulong)objc_msgSend)(
                subviews, sel_registerName("count"));
            for (i = 0; i < subview_count; i++) {
                sv = ((msg_send_id_ulong)objc_msgSend)(
                    subviews, sel_registerName("objectAtIndex:"), i);
                if (class_name_contains(sv, "metal")) {
                    metal_subview = 1;
                }
            }
        }
    }

    cur = NULL;
    {
        Class nsgl_class = objc_getClass("NSOpenGLContext");
        if (nsgl_class) {
            cur = ((msg_send_id)objc_msgSend)(
                (id)nsgl_class, sel_registerName("currentContext"));
        }
    }
    cur_ctx = cur ? 1 : 0;
    ctx_view = NULL;
    if (cur) {
        ctx_view =
            ((msg_send_id)objc_msgSend)(cur, sel_registerName("view"));
        ctx_view_state = ctx_view ? "set" : "nil";
        ctx_view_is_cv = (ctx_view && ctx_view == content_view) ? 1 : 0;
        cgl = CGLGetCurrentContext();
        if (cgl) {
            GLint scr = -1;
            if (CGLGetVirtualScreen(cgl, &scr) == kCGLNoError) {
                vscreen = (int)scr;
            }
            rid = -1;
            if (CGLGetParameter(cgl, kCGLCPCurrentRendererID, &rid) ==
                kCGLNoError) {
                renderer_id = (int)rid;
            }
        }
    }

    fb_before = (unsigned)glCheckFramebufferStatus(GL_FRAMEBUFFER);

    // Repair attempt, only when the framebuffer is not complete.
    // Nothing to lose: the screen is already black.
    if (fb_before != GL_FRAMEBUFFER_COMPLETE && content_view && cur) {
        if (wants_layer) {
            ((msg_send_void_bool)objc_msgSend)(
                content_view, sel_registerName("setWantsLayer:"), NO);
            ((msg_send_void_id)objc_msgSend)(
                content_view, sel_registerName("setLayer:"), (id)NULL);
            repaired = 1;
        }
        if (metal_subview) {
            subviews = ((msg_send_id)objc_msgSend)(
                content_view, sel_registerName("subviews"));
            if (subviews) {
                subs_copy = ((msg_send_id)objc_msgSend)(
                    subviews, sel_registerName("copy"));
                n = ((msg_send_ulong)objc_msgSend)(
                    subs_copy, sel_registerName("count"));
                for (i = 0; i < n; i++) {
                    sv = ((msg_send_id_ulong)objc_msgSend)(
                        subs_copy, sel_registerName("objectAtIndex:"), i);
                    if (class_name_contains(sv, "metal")) {
                        ((msg_send_void)objc_msgSend)(
                            sv, sel_registerName("removeFromSuperview"));
                        repaired = 1;
                    }
                }
                ((msg_send_void)objc_msgSend)(subs_copy,
                                              sel_registerName("release"));
            }
        }
        /* clearDrawable detaches whatever (non-)drawable the context
         * currently has, so the setView + update that follow establish
         * a fresh one instead of re-attaching to a broken state. */
        ((msg_send_void)objc_msgSend)(cur,
                                      sel_registerName("clearDrawable"));
        ((msg_send_void_id)objc_msgSend)(cur, sel_registerName("setView:"),
                                         content_view);
        ((msg_send_void)objc_msgSend)(cur, sel_registerName("update"));
        repaired = 1;
        fb_after = (unsigned)glCheckFramebufferStatus(GL_FRAMEBUFFER);
    } else {
        fb_after = fb_before;
    }
    gl_err = (unsigned)glGetError();

    snprintf(buf, len,
             "macos: nswin=%s contentView=%s wantsLayer=%d layer=%s "
             "subviews=%lu metalSub=%d curCtx=%d ctxView=%s "
             "ctxViewIsCV=%d vscreen=%d renderer=0x%08x fb_before=0x%04X "
             "fb_after=0x%04X repaired=%d gl_err=0x%04X",
             nswindow ? "yes" : "nil", cv_class, wants_layer, layer_class,
             subview_count, metal_subview, cur_ctx, ctx_view_state,
             ctx_view_is_cv, vscreen, (unsigned)renderer_id, fb_before,
             fb_after, repaired, gl_err);
    return fb_after == GL_FRAMEBUFFER_COMPLETE ? 1 : 0;
}

/* Resize repair (2026-12-03): after a window resize the default
 * framebuffer can report COMPLETE while the screen is still black — the
 * drawable is stale (old size) rather than missing. The diag probe above
 * only repairs when the framebuffer is incomplete, so on a resize it does
 * nothing at all (fb_after == fb_before, repaired == 0) and the "re-running
 * drawable repair" log line is a no-op. This function always re-attaches
 * the context's view and updates it, regardless of framebuffer status,
 * so the drawable is actually rebuilt at the new size. Returns 1 when
 * the default framebuffer is complete afterwards. */
int pc_legacy_gl_macos_drawable_resize(void* sdl_window) {
    SDL_Window* window = (SDL_Window*)sdl_window;
    id nswindow = NULL;
    id content_view = NULL;
    id cur = NULL;

    if (!pthread_main_np()) {
        return 0;
    }
    if (window) {
        SDL_PropertiesID props = SDL_GetWindowProperties(window);
        void* p = props ? SDL_GetPointerProperty(
                              props, SDL_PROP_WINDOW_COCOA_WINDOW_POINTER,
                              NULL)
                        : NULL;
        nswindow = (id)p;
    }
    if (nswindow) {
        content_view = ((msg_send_id)objc_msgSend)(
            nswindow, sel_registerName("contentView"));
    }
    {
        Class nsgl_class = objc_getClass("NSOpenGLContext");
        if (nsgl_class) {
            cur = ((msg_send_id)objc_msgSend)(
                (id)nsgl_class, sel_registerName("currentContext"));
        }
    }
    if (!content_view || !cur) {
        return 0;
    }
    /* Detach, re-attach to the (resized) content view, re-establish. */
    ((msg_send_void)objc_msgSend)(cur, sel_registerName("clearDrawable"));
    ((msg_send_void_id)objc_msgSend)(cur, sel_registerName("setView:"),
                                     content_view);
    ((msg_send_void)objc_msgSend)(cur, sel_registerName("update"));
    return glCheckFramebufferStatus(GL_FRAMEBUFFER) ==
                   GL_FRAMEBUFFER_COMPLETE
               ? 1
               : 0;
}
