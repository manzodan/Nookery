// legacy_gl_macos_diag.mm - macOS-only drawable probe for the black-screen
// diagnosis (2026-12-02). See legacy_gl_macos_diag.h.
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

#import <Cocoa/Cocoa.h>
#import <OpenGL/OpenGL.h>
#import <SDL3/SDL.h>

#include <cstdio>
#include <cstring>

#include <glad/gl.h>

#include "legacy_gl_macos_diag.h"

namespace {

// Runs block on the main thread (NSView/NSOpenGLContext are main-thread
// only). The game loop already runs on the main thread, so this is
// normally a direct call.
template <typename F> void on_main_thread(F&& block) {
    if ([NSThread isMainThread]) {
        block();
    } else {
        dispatch_sync(dispatch_get_main_queue(), ^{
          block();
        });
    }
}

bool class_name_contains(NSString* name, const char* needle) {
    if (!name) {
        return false;
    }
    return [name rangeOfString:[NSString stringWithUTF8String:needle]
                       options:NSCaseInsensitiveSearch]
               .location != NSNotFound;
}

} // namespace

extern "C" int pc_legacy_gl_macos_drawable_diag(void* sdl_window, char* buf,
                                               size_t len) {
    if (!buf || len == 0) {
        return 0;
    }
    buf[0] = '\0';

    // Values filled in on the main thread.
    __block const char* nswin_state = "nil";
    __block char cv_class[64] = "(nil)";
    __block int wants_layer = 0;
    __block char layer_class[64] = "(nil)";
    __block unsigned long subview_count = 0;
    __block int metal_subview = 0;
    __block int cur_ctx = 0;
    __block const char* ctx_view_state = "nil";
    __block int ctx_view_is_cv = 0;
    __block int vscreen = -1;
    __block int renderer_id = -1;
    __block unsigned fb_before = 0;
    __block unsigned fb_after = 0;
    __block unsigned gl_err = 0;
    __block int repaired = 0;

    on_main_thread([&] {
      @autoreleasepool {
        SDL_Window* window = static_cast<SDL_Window*>(sdl_window);
        NSWindow* nswindow = nullptr;
        if (window) {
            SDL_PropertiesID props = SDL_GetWindowProperties(window);
            void* p = props ? SDL_GetPointerProperty(
                                  props, SDL_PROP_WINDOW_COCOA_WINDOW_POINTER,
                                  nullptr)
                            : nullptr;
            nswindow = (__bridge NSWindow*)p;
        }
        NSView* content_view = nswindow ? nswindow.contentView : nullptr;
        if (nswindow) {
            nswin_state = "yes";
        }
        if (content_view) {
            std::snprintf(cv_class, sizeof(cv_class), "%s",
                          NSStringFromClass([content_view class]).UTF8String);
            wants_layer = content_view.wantsLayer ? 1 : 0;
            if (content_view.layer) {
                std::snprintf(
                    layer_class, sizeof(layer_class), "%s",
                    NSStringFromClass([content_view.layer class]).UTF8String);
            }
            subview_count = content_view.subviews.count;
            for (NSView* sv in content_view.subviews) {
                if (class_name_contains(NSStringFromClass([sv class]),
                                        "metal")) {
                    metal_subview = 1;
                }
            }
        }
        NSOpenGLContext* cur = [NSOpenGLContext currentContext];
        cur_ctx = cur ? 1 : 0;
        if (cur) {
            NSView* ctx_view = cur.view;
            ctx_view_state = ctx_view ? "set" : "nil";
            ctx_view_is_cv = (ctx_view && ctx_view == content_view) ? 1 : 0;
            CGLContextObj cgl = CGLGetCurrentContext();
            if (cgl) {
                vscreen = CGLGetVirtualScreen(cgl);
                GLint rid = -1;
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
            if (content_view.wantsLayer) {
                content_view.wantsLayer = NO;
                content_view.layer = nil;
                repaired = 1;
            }
            if (metal_subview) {
                for (NSView* sv in [content_view.subviews copy]) {
                    if (class_name_contains(NSStringFromClass([sv class]),
                                            "metal")) {
                        [sv removeFromSuperview];
                        repaired = 1;
                    }
                }
            }
            [cur setView:content_view];
            [cur update];
            repaired = 1;
            fb_after = (unsigned)glCheckFramebufferStatus(GL_FRAMEBUFFER);
        } else {
            fb_after = fb_before;
        }
        gl_err = (unsigned)glGetError();
      }
    });

    std::snprintf(buf, len,
                  "macos: nswin=%s contentView=%s wantsLayer=%d layer=%s "
                  "subviews=%lu metalSub=%d curCtx=%d ctxView=%s "
                  "ctxViewIsCV=%d vscreen=%d renderer=0x%08x fb_before=0x%04X "
                  "fb_after=0x%04X repaired=%d gl_err=0x%04X",
                  nswin_state, cv_class, wants_layer, layer_class,
                  subview_count, metal_subview, cur_ctx, ctx_view_state,
                  ctx_view_is_cv, vscreen, (unsigned)renderer_id, fb_before,
                  fb_after, repaired, gl_err);
    return fb_after == GL_FRAMEBUFFER_COMPLETE ? 1 : 0;
}
