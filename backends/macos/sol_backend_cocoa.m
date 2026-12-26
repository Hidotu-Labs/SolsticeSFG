/*
 * SolsticeSFG - macOS Cocoa + Metal Presentation Backend (Phase 7.5)
 * Uses CAMetalLayer + MTLTexture (BGRA8Unorm zero-swizzle) with CGImage
 * fallback. Link with: -framework Cocoa -framework Metal -framework QuartzCore
 * SPDX-License-Identifier: Zlib OR MIT
 */

#import <Cocoa/Cocoa.h>
#import <Metal/Metal.h>
#import <QuartzCore/QuartzCore.h>

#include <mach/mach_time.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "sol_backend_cocoa.h"

#define SOL__COCOA_EV_CAP 256

static const char *const k_sol_metal_msl =
    "#include <metal_stdlib>\n"
    "using namespace metal;\n"
    "struct VOut { float4 pos [[position]]; float2 uv; };\n"
    "vertex VOut sol_vs(uint vid [[vertex_id]]) {\n"
    "    VOut o;\n"
    "    float2 p[3] = { float2(-1.0, -1.0), float2(3.0, -1.0), float2(-1.0, "
    "3.0) };\n"
    "    o.pos = float4(p[vid], 0.0, 1.0);\n"
    "    o.uv = float2((p[vid].x + 1.0) * 0.5, 1.0 - (p[vid].y + 1.0) * 0.5);\n"
    "    return o;\n"
    "}\n"
    "fragment float4 sol_fs(VOut in [[stage_in]], texture2d<float> tex "
    "[[texture(0)]]) {\n"
    "    constexpr sampler s(mag_filter::nearest, min_filter::nearest);\n"
    "    float4 c = tex.sample(s, in.uv);\n"
    "    return float4(c.rgb * c.a, c.a);\n"
    "}\n";

@class SolCocoaView;
@class SolCocoaDelegate;

struct sol_window {
    NSWindow *nswin;
    SolCocoaView *view;
    SolCocoaDelegate *del;

    uint32_t *fb_pixels;
    sol_surface_t surface;
    uint32_t flags;
    sol_cursor_t cursor;

    /* Metal GPU Presentation State */
    bool use_metal;
    id<MTLDevice> mtl_dev;
    id<MTLCommandQueue> mtl_queue;
    id<MTLRenderPipelineState> mtl_pso;
    id<MTLTexture> mtl_tex;
    CAMetalLayer *mtl_layer;

    sol_event_t queue[SOL__COCOA_EV_CAP];
    uint32_t q_head;
    uint32_t q_tail;

    sol_paint_fn paint_cb;
    void *paint_user;
    bool fullscreen;
};

static void sol__cocoa_push(sol_window_t *win, const sol_event_t *ev) {
    uint32_t nxt = (win->q_tail + 1u) % SOL__COCOA_EV_CAP;
    if (nxt == win->q_head) {
        return;
    }
    win->queue[win->q_tail] = *ev;
    win->q_tail = nxt;
}

static uint32_t sol__cocoa_mods(NSEventModifierFlags flags) {
    uint32_t m = 0u;
    if ((flags & NSEventModifierFlagShift) != 0u) {
        m |= SOL_MOD_SHIFT;
    }
    if ((flags & NSEventModifierFlagControl) != 0u ||
        (flags & NSEventModifierFlagCommand) != 0u) {
        m |= SOL_MOD_CTRL;
    }
    if ((flags & NSEventModifierFlagOption) != 0u) {
        m |= SOL_MOD_ALT;
    }
    return m;
}

static sol_key_t sol__cocoa_map_key(unsigned short kc, NSString *chars) {
    switch (kc) {
    case 49:
        return SOL_KEY_SPACE;
    case 51:
        return SOL_KEY_BACKSPACE;
    case 117:
        return SOL_KEY_DELETE;
    case 36:
    case 76:
        return SOL_KEY_ENTER;
    case 48:
        return SOL_KEY_TAB;
    case 53:
        return SOL_KEY_ESCAPE;
    case 123:
        return SOL_KEY_LEFT;
    case 124:
        return SOL_KEY_RIGHT;
    case 126:
        return SOL_KEY_UP;
    case 125:
        return SOL_KEY_DOWN;
    case 115:
        return SOL_KEY_HOME;
    case 119:
        return SOL_KEY_END;
    case 116:
        return SOL_KEY_PAGE_UP;
    case 121:
        return SOL_KEY_PAGE_DOWN;
    case 122:
        return SOL_KEY_F1;
    case 120:
        return SOL_KEY_F2;
    case 99:
        return SOL_KEY_F3;
    case 118:
        return SOL_KEY_F4;
    case 96:
        return SOL_KEY_F5;
    case 97:
        return SOL_KEY_F6;
    case 98:
        return SOL_KEY_F7;
    case 100:
        return SOL_KEY_F8;
    case 101:
        return SOL_KEY_F9;
    case 109:
        return SOL_KEY_F10;
    case 103:
        return SOL_KEY_F11;
    case 111:
        return SOL_KEY_F12;
    default:
        break;
    }
    if (chars != nil && [chars length] > 0u) {
        unichar ch = [chars characterAtIndex:0];
        if (ch >= 'a' && ch <= 'z') {
            return (sol_key_t)('A' + (ch - 'a'));
        }
        if (ch >= 'A' && ch <= 'Z') {
            return (sol_key_t)ch;
        }
        if (ch >= '0' && ch <= '9') {
            return (sol_key_t)ch;
        }
    }
    return SOL_KEY_NONE;
}

static bool sol__cocoa_resize_backing(sol_window_t *win, int32_t w, int32_t h) {
    uint32_t *new_px;
    if (w <= 0 || h <= 0) {
        return false;
    }
    new_px = (uint32_t *)calloc((size_t)w * (size_t)h, sizeof(uint32_t));
    if (new_px == NULL) {
        return false;
    }
    free(win->fb_pixels);
    win->fb_pixels = new_px;
    sol_surface_init(&win->surface, win->fb_pixels, w, h, w);

    if (win->use_metal && win->mtl_dev != nil) {
        MTLTextureDescriptor *td = [MTLTextureDescriptor
            texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                         width:(NSUInteger)w
                                        height:(NSUInteger)h
                                     mipmapped:NO];
        td.usage = MTLTextureUsageShaderRead;
#if !__has_feature(objc_arc)
        [win->mtl_tex release];
#endif
        win->mtl_tex = [win->mtl_dev newTextureWithDescriptor:td];
        win->mtl_layer.drawableSize = CGSizeMake((CGFloat)w, (CGFloat)h);
    }
    return true;
}

@interface SolCocoaView : NSView {
  @public
    sol_window_t *_sol;
}
@end

@implementation SolCocoaView
- (BOOL)isFlipped {
    return YES;
}
- (BOOL)acceptsFirstResponder {
    return YES;
}
- (CALayer *)makeBackingLayer {
    if (_sol != NULL && _sol->use_metal) {
        CAMetalLayer *ml = [CAMetalLayer layer];
        ml.device = _sol->mtl_dev;
        ml.pixelFormat = MTLPixelFormatBGRA8Unorm;
        ml.framebufferOnly = NO;
        ml.opaque = ((_sol->flags & SOL_WIN_TRANSPARENT) == 0u);
        _sol->mtl_layer = ml;
        return ml;
    }
    return [super makeBackingLayer];
}
- (void)resetCursorRects {
    NSCursor *nc = [NSCursor arrowCursor];
    if (_sol != NULL) {
        switch (_sol->cursor) {
        case SOL_CURSOR_IBEAM:
            nc = [NSCursor IBeamCursor];
            break;
        case SOL_CURSOR_HAND:
            nc = [NSCursor pointingHandCursor];
            break;
        case SOL_CURSOR_CROSSHAIR:
            nc = [NSCursor crosshairCursor];
            break;
        case SOL_CURSOR_RESIZE_NS:
            nc = [NSCursor resizeUpDownCursor];
            break;
        case SOL_CURSOR_RESIZE_EW:
            nc = [NSCursor resizeLeftRightCursor];
            break;
        case SOL_CURSOR_MOVE:
            nc = [NSCursor openHandCursor];
            break;
        default:
            nc = [NSCursor arrowCursor];
            break;
        }
    }
    [self addCursorRect:[self bounds] cursor:nc];
}
- (NSDragOperation)draggingEntered:(id<NSDraggingInfo>)sender {
    (void)sender;
    return NSDragOperationCopy;
}
- (BOOL)performDragOperation:(id<NSDraggingInfo>)sender {
    NSPasteboard *pb = [sender draggingPasteboard];
    NSArray<NSURL *> *urls = [pb readObjectsForClasses:@[ [NSURL class] ]
                                               options:nil];
    for (NSURL *url in urls) {
        if ([url isFileURL]) {
            const char *p = [[url path] UTF8String];
            if (p != NULL) {
                sol_event_t ev;
                memset(&ev, 0, sizeof(ev));
                ev.type = SOL_EVENT_DROP_FILE;
                snprintf(ev.drop_path, sizeof(ev.drop_path), "%s", p);
                sol__cocoa_push(_sol, &ev);
            }
        }
    }
    return YES;
}
@end

@interface SolCocoaDelegate : NSObject <NSWindowDelegate> {
  @public
    sol_window_t *_sol;
}
@end

@implementation SolCocoaDelegate
- (BOOL)windowShouldClose:(NSWindow *)sender {
    sol_event_t ev;
    (void)sender;
    memset(&ev, 0, sizeof(ev));
    ev.type = SOL_EVENT_QUIT;
    sol__cocoa_push(_sol, &ev);
    return NO;
}
- (void)windowDidResize:(NSNotification *)notification {
    NSRect cr;
    int32_t nw;
    int32_t nh;
    (void)notification;
    if (_sol == NULL || _sol->nswin == nil) {
        return;
    }
    cr = [_sol->view convertRectToBacking:[_sol->view bounds]];
    nw = (int32_t)cr.size.width;
    nh = (int32_t)cr.size.height;
    if (nw > 0 && nh > 0 &&
        (nw != _sol->surface.width || nh != _sol->surface.height)) {
        if (sol__cocoa_resize_backing(_sol, nw, nh)) {
            sol_event_t ev;
            memset(&ev, 0, sizeof(ev));
            ev.type = SOL_EVENT_RESIZE;
            ev.width = nw;
            ev.height = nh;
            sol__cocoa_push(_sol, &ev);
            if (_sol->paint_cb != NULL) {
                _sol->paint_cb(_sol, _sol->paint_user);
            }
        }
    }
}
- (void)windowDidBecomeKey:(NSNotification *)notification {
    sol_event_t ev;
    (void)notification;
    memset(&ev, 0, sizeof(ev));
    ev.type = SOL_EVENT_FOCUS;
    ev.focused = true;
    sol__cocoa_push(_sol, &ev);
}
- (void)windowDidResignKey:(NSNotification *)notification {
    sol_event_t ev;
    (void)notification;
    memset(&ev, 0, sizeof(ev));
    ev.type = SOL_EVENT_FOCUS;
    ev.focused = false;
    sol__cocoa_push(_sol, &ev);
}
@end

static void sol__cocoa_init_metal(sol_window_t *win) {
    id<MTLDevice> dev = MTLCreateSystemDefaultDevice();
    NSError *err = nil;
    id<MTLLibrary> lib;
    id<MTLFunction> vs;
    id<MTLFunction> fs;
    MTLRenderPipelineDescriptor *desc;

    if (dev == nil) {
        win->use_metal = false;
        return;
    }
    lib = [dev
        newLibraryWithSource:[NSString stringWithUTF8String:k_sol_metal_msl]
                     options:nil
                       error:&err];
    if (lib == nil) {
#if !__has_feature(objc_arc)
        [dev release];
#endif
        win->use_metal = false;
        return;
    }

    vs = [lib newFunctionWithName:@"sol_vs"];
    fs = [lib newFunctionWithName:@"sol_fs"];
    desc = [[MTLRenderPipelineDescriptor alloc] init];
    desc.vertexFunction = vs;
    desc.fragmentFunction = fs;
    desc.colorAttachments[0].pixelFormat = MTLPixelFormatBGRA8Unorm;

    win->mtl_pso = [dev newRenderPipelineStateWithDescriptor:desc error:&err];
    win->mtl_queue = [dev newCommandQueue];
#if !__has_feature(objc_arc)
    [desc release];
    [vs release];
    [fs release];
    [lib release];
#endif

    if (win->mtl_pso == nil || win->mtl_queue == nil) {
#if !__has_feature(objc_arc)
        [win->mtl_pso release];
        [win->mtl_queue release];
        [dev release];
#endif
        win->mtl_pso = nil;
        win->mtl_queue = nil;
        win->use_metal = false;
        return;
    }

    win->mtl_dev = dev;
    win->use_metal = true;
}

sol_window_t *sol_window_create_ex(const sol_window_desc_t *desc) {
    sol_window_t *win;
    NSWindowStyleMask smask;
    NSRect frame;
    NSRect backing;

    if (desc == NULL || desc->width <= 0 || desc->height <= 0) {
        return NULL;
    }

    @autoreleasepool {
        [NSApplication sharedApplication];
        [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];

        win = (sol_window_t *)calloc(1u, sizeof(sol_window_t));
        if (win == NULL) {
            return NULL;
        }
        win->flags = desc->flags;
        sol__cocoa_init_metal(win);

        if ((desc->flags & SOL_WIN_BORDERLESS) != 0u) {
            smask = NSWindowStyleMaskBorderless;
        } else {
            smask = NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
                    NSWindowStyleMaskMiniaturizable;
            if ((desc->flags & SOL_WIN_RESIZABLE) != 0u) {
                smask |= NSWindowStyleMaskResizable;
            }
        }

        frame =
            NSMakeRect(0.0, 0.0, (CGFloat)desc->width, (CGFloat)desc->height);
        win->nswin =
            [[NSWindow alloc] initWithContentRect:frame
                                        styleMask:smask
                                          backing:NSBackingStoreBuffered
                                            defer:NO];
        if (win->nswin == nil) {
            free(win);
            return NULL;
        }

        win->view = [[SolCocoaView alloc] initWithFrame:frame];
        win->view->_sol = win;
        [win->view setWantsLayer:YES];
        [win->view registerForDraggedTypes:@[ NSPasteboardTypeFileURL ]];
        [win->nswin setContentView:win->view];

        win->del = [[SolCocoaDelegate alloc] init];
        win->del->_sol = win;
        [win->nswin setDelegate:win->del];

        if ((desc->flags & SOL_WIN_TRANSPARENT) != 0u) {
            [win->nswin setOpaque:NO];
            [win->nswin setBackgroundColor:[NSColor clearColor]];
        }
        if ((desc->flags & SOL_WIN_TOPMOST) != 0u) {
            [win->nswin setLevel:NSFloatingWindowLevel];
        }
        if ((desc->flags & SOL_WIN_CLICK_THROUGH) != 0u) {
            [win->nswin setIgnoresMouseEvents:YES];
        }
        if (desc->x == SOL_WINDOW_POS_CENTERED ||
            desc->y == SOL_WINDOW_POS_CENTERED) {
            [win->nswin center];
        } else if (desc->x != SOL_WINDOW_POS_DEFAULT &&
                   desc->y != SOL_WINDOW_POS_DEFAULT) {
            [win->nswin setFrameTopLeftPoint:NSMakePoint((CGFloat)desc->x,
                                                         (CGFloat)desc->y)];
        }

        sol_window_set_title(win, (desc->title != NULL) ? desc->title
                                                        : "SolsticeSFG");
        backing = [win->view convertRectToBacking:[win->view bounds]];
        if (!sol__cocoa_resize_backing(win, (int32_t)backing.size.width,
                                       (int32_t)backing.size.height)) {
            sol_window_destroy(win);
            return NULL;
        }

        [win->nswin makeKeyAndOrderFront:nil];
        [NSApp finishLaunching];
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
        [NSApp activateIgnoringOtherApps:YES];
#pragma clang diagnostic pop
        return win;
    }
}

sol_window_t *sol_window_create(const char *title, int32_t width,
                                int32_t height) {
    sol_window_desc_t desc;
    memset(&desc, 0, sizeof(desc));
    desc.title = title;
    desc.x = SOL_WINDOW_POS_CENTERED;
    desc.y = SOL_WINDOW_POS_CENTERED;
    desc.width = width;
    desc.height = height;
    desc.flags = SOL_WIN_RESIZABLE;
    return sol_window_create_ex(&desc);
}

void sol_window_destroy(sol_window_t *win) {
    if (win == NULL) {
        return;
    }
    @autoreleasepool {
        if (win->nswin != nil) {
            [win->nswin setDelegate:nil];
            [win->nswin close];
        }
#if !__has_feature(objc_arc)
        [win->mtl_tex release];
        [win->mtl_pso release];
        [win->mtl_queue release];
        [win->mtl_dev release];
        [win->del release];
        [win->view release];
        [win->nswin release];
#endif
        free(win->fb_pixels);
        free(win);
    }
}

void sol_window_set_title(sol_window_t *win, const char *title) {
    if (win != NULL && win->nswin != nil && title != NULL) {
        @autoreleasepool {
            [win->nswin setTitle:[NSString stringWithUTF8String:title]];
        }
    }
}

void sol_window_set_paint_cb(sol_window_t *win, sol_paint_fn cb,
                             void *user_data) {
    if (win != NULL) {
        win->paint_cb = cb;
        win->paint_user = user_data;
    }
}

void sol_window_set_pos(sol_window_t *win, int32_t x, int32_t y) {
    if (win != NULL && win->nswin != nil) {
        @autoreleasepool {
            CGFloat sh = [[NSScreen mainScreen] frame].size.height;
            [win->nswin
                setFrameTopLeftPoint:NSMakePoint((CGFloat)x, sh - (CGFloat)y)];
        }
    }
}

void sol_window_get_pos(const sol_window_t *win, int32_t *out_x,
                        int32_t *out_y) {
    if (win != NULL && win->nswin != nil) {
        NSRect fr = [win->nswin frame];
        CGFloat sh = [[NSScreen mainScreen] frame].size.height;
        if (out_x != NULL) {
            *out_x = (int32_t)fr.origin.x;
        }
        if (out_y != NULL) {
            *out_y = (int32_t)(sh - (fr.origin.y + fr.size.height));
        }
    }
}

void sol_window_set_size(sol_window_t *win, int32_t width, int32_t height) {
    if (win != NULL && win->nswin != nil && width > 0 && height > 0) {
        [win->nswin setContentSize:NSMakeSize((CGFloat)width, (CGFloat)height)];
    }
}

void sol_window_get_size(const sol_window_t *win, int32_t *out_w,
                         int32_t *out_h) {
    if (win != NULL) {
        if (out_w != NULL) {
            *out_w = win->surface.width;
        }
        if (out_h != NULL) {
            *out_h = win->surface.height;
        }
    }
}

void sol_window_show(sol_window_t *win) {
    if (win != NULL && win->nswin != nil) {
        [win->nswin makeKeyAndOrderFront:nil];
    }
}

void sol_window_hide(sol_window_t *win) {
    if (win != NULL && win->nswin != nil) {
        [win->nswin orderOut:nil];
    }
}

void sol_window_focus(sol_window_t *win) {
    if (win != NULL && win->nswin != nil) {
        [win->nswin makeKeyAndOrderFront:nil];
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
        [NSApp activateIgnoringOtherApps:YES];
#pragma clang diagnostic pop
    }
}

void sol_window_minimize(sol_window_t *win) {
    if (win != NULL && win->nswin != nil) {
        [win->nswin miniaturize:nil];
    }
}

void sol_window_maximize(sol_window_t *win) {
    if (win != NULL && win->nswin != nil && ![win->nswin isZoomed]) {
        [win->nswin zoom:nil];
    }
}

void sol_window_restore(sol_window_t *win) {
    if (win != NULL && win->nswin != nil) {
        if ([win->nswin isMiniaturized]) {
            [win->nswin deminiaturize:nil];
        } else if ([win->nswin isZoomed]) {
            [win->nswin zoom:nil];
        }
    }
}

void sol_window_set_fullscreen(sol_window_t *win, bool fullscreen) {
    if (win == NULL || win->nswin == nil || win->fullscreen == fullscreen) {
        return;
    }
    [win->nswin setCollectionBehavior:NSWindowCollectionBehaviorFullScreenPrimary];
    [win->nswin toggleFullScreen:nil];
    win->fullscreen = fullscreen;
}

bool sol_window_is_fullscreen(const sol_window_t *win) {
    return (win != NULL) ? win->fullscreen : false;
}

void *sol_cocoa_get_metal_device(const sol_window_t *win) {
#if __has_feature(objc_arc)
    return (win != NULL && win->use_metal) ? (__bridge void *)win->mtl_dev : NULL;
#else
    return (win != NULL && win->use_metal) ? (void *)win->mtl_dev : NULL;
#endif
}

void *sol_cocoa_get_metal_queue(const sol_window_t *win) {
#if __has_feature(objc_arc)
    return (win != NULL && win->use_metal) ? (__bridge void *)win->mtl_queue : NULL;
#else
    return (win != NULL && win->use_metal) ? (void *)win->mtl_queue : NULL;
#endif
}

void *sol_cocoa_get_metal_layer(const sol_window_t *win) {
#if __has_feature(objc_arc)
    return (win != NULL && win->use_metal) ? (__bridge void *)win->mtl_layer : NULL;
#else
    return (win != NULL && win->use_metal) ? (void *)win->mtl_layer : NULL;
#endif
}

void sol_window_set_topmost(sol_window_t *win, bool topmost) {
    if (win != NULL && win->nswin != nil) {
        [win->nswin
            setLevel:(topmost ? NSFloatingWindowLevel : NSNormalWindowLevel)];
    }
}

void sol_window_set_click_through(sol_window_t *win, bool click_through) {
    if (win != NULL && win->nswin != nil) {
        [win->nswin setIgnoresMouseEvents:(click_through ? YES : NO)];
    }
}

void sol_window_set_opacity(sol_window_t *win, uint8_t alpha) {
    if (win != NULL && win->nswin != nil) {
        [win->nswin setAlphaValue:((CGFloat)alpha / 255.0)];
    }
}

void sol_window_set_cursor(sol_window_t *win, sol_cursor_t cursor) {
    if (win == NULL || win->cursor == cursor) {
        return;
    }
    if (cursor == SOL_CURSOR_HIDDEN && win->cursor != SOL_CURSOR_HIDDEN) {
        [NSCursor hide];
    } else if (cursor != SOL_CURSOR_HIDDEN &&
               win->cursor == SOL_CURSOR_HIDDEN) {
        [NSCursor unhide];
    }
    win->cursor = cursor;
    [win->nswin invalidateCursorRectsForView:win->view];
}

int32_t sol_window_get_dpi_scale_pct(const sol_window_t *win) {
    if (win != NULL && win->nswin != nil) {
        return (int32_t)([win->nswin backingScaleFactor] * 100.0 + 0.5);
    }
    return 100;
}

bool sol_window_poll_event(sol_window_t *win, sol_event_t *out_ev) {
    if (win == NULL || out_ev == NULL) {
        return false;
    }

    @autoreleasepool {
        while (win->q_head == win->q_tail) {
            NSEvent *nev = [NSApp nextEventMatchingMask:NSEventMaskAny
                                              untilDate:[NSDate distantPast]
                                                 inMode:NSDefaultRunLoopMode
                                                dequeue:YES];
            if (nev == nil) {
                break;
            }

            switch ([nev type]) {
            case NSEventTypeMouseMoved:
            case NSEventTypeLeftMouseDragged:
            case NSEventTypeRightMouseDragged:
            case NSEventTypeOtherMouseDragged: {
                NSPoint pt = [win->view
                    convertPointToBacking:[win->view
                                              convertPoint:[nev
                                                               locationInWindow]
                                                  fromView:nil]];
                sol_event_t ev;
                memset(&ev, 0, sizeof(ev));
                ev.type = SOL_EVENT_MOUSE_MOVE;
                ev.x = (int32_t)pt.x;
                ev.y = (int32_t)pt.y;
                sol__cocoa_push(win, &ev);
                break;
            }

            case NSEventTypeLeftMouseDown:
            case NSEventTypeRightMouseDown:
            case NSEventTypeOtherMouseDown:
            case NSEventTypeLeftMouseUp:
            case NSEventTypeRightMouseUp:
            case NSEventTypeOtherMouseUp: {
                NSPoint pt = [win->view
                    convertPointToBacking:[win->view
                                              convertPoint:[nev
                                                               locationInWindow]
                                                  fromView:nil]];
                sol_event_t ev;
                bool is_down = ([nev type] == NSEventTypeLeftMouseDown ||
                                [nev type] == NSEventTypeRightMouseDown ||
                                [nev type] == NSEventTypeOtherMouseDown);
                memset(&ev, 0, sizeof(ev));
                ev.type = is_down ? SOL_EVENT_MOUSE_DOWN : SOL_EVENT_MOUSE_UP;
                ev.x = (int32_t)pt.x;
                ev.y = (int32_t)pt.y;
                ev.button =
                    ([nev buttonNumber] == 0)
                        ? SOL_MOUSE_LEFT
                        : (([nev buttonNumber] == 1) ? SOL_MOUSE_RIGHT
                                                     : SOL_MOUSE_MIDDLE);
                sol__cocoa_push(win, &ev);
                break;
            }

            case NSEventTypeScrollWheel: {
                CGFloat dy = [nev scrollingDeltaY];
                if (dy != 0.0) {
                    NSPoint pt = [win->view
                        convertPointToBacking:
                            [win->view convertPoint:[nev locationInWindow]
                                           fromView:nil]];
                    sol_event_t ev;
                    memset(&ev, 0, sizeof(ev));
                    ev.type = SOL_EVENT_MOUSE_WHEEL;
                    ev.x = (int32_t)pt.x;
                    ev.y = (int32_t)pt.y;
                    ev.wheel_delta = (dy > 0.0) ? 1 : -1;
                    sol__cocoa_push(win, &ev);
                }
                break;
            }

            case NSEventTypeKeyDown:
            case NSEventTypeKeyUp: {
                NSString *chars = [nev charactersIgnoringModifiers];
                sol_event_t ev;
                memset(&ev, 0, sizeof(ev));
                ev.type = ([nev type] == NSEventTypeKeyDown)
                              ? SOL_EVENT_KEY_DOWN
                              : SOL_EVENT_KEY_UP;
                ev.keycode = (uint32_t)[nev keyCode];
                ev.key = sol__cocoa_map_key([nev keyCode], chars);
                ev.mods = sol__cocoa_mods([nev modifierFlags]);
                sol__cocoa_push(win, &ev);

                if ([nev type] == NSEventTypeKeyDown &&
                    (ev.mods & SOL_MOD_CTRL) == 0u) {
                    const char *u8 = [[nev characters] UTF8String];
                    if (u8 != NULL && (unsigned char)u8[0] >= 32u &&
                        (unsigned char)u8[0] != 127u) {
                        sol_event_t tev;
                        size_t len = strlen(u8);
                        if (len > sizeof(tev.text_utf8)) {
                            len = sizeof(tev.text_utf8);
                        }
                        memset(&tev, 0, sizeof(tev));
                        tev.type = SOL_EVENT_TEXT_INPUT;
                        memcpy(tev.text_utf8, u8, len);
                        tev.text_len = (uint8_t)len;
                        sol__cocoa_push(win, &tev);
                    }
                }
                break;
            }

            default:
                break;
            }

            [NSApp sendEvent:nev];
        }
    }

    if (win->q_head == win->q_tail) {
        return false;
    }
    *out_ev = win->queue[win->q_head];
    win->q_head = (win->q_head + 1u) % SOL__COCOA_EV_CAP;
    return true;
}

sol_surface_t *sol_window_surface(sol_window_t *win) {
    return (win != NULL) ? &win->surface : NULL;
}

void sol_window_present(sol_window_t *win) {
    if (win == NULL || win->fb_pixels == NULL) {
        return;
    }

    @autoreleasepool {
        if (win->use_metal && win->mtl_layer != nil && win->mtl_tex != nil) {
            MTLRegion reg =
                MTLRegionMake2D(0u, 0u, (NSUInteger)win->surface.width,
                                (NSUInteger)win->surface.height);
            id<CAMetalDrawable> drawable;
            [win->mtl_tex replaceRegion:reg
                            mipmapLevel:0u
                              withBytes:win->fb_pixels
                            bytesPerRow:(NSUInteger)win->surface.stride *
                                        sizeof(uint32_t)];

            drawable = [win->mtl_layer nextDrawable];
            if (drawable != nil) {
                MTLRenderPassDescriptor *rpd =
                    [MTLRenderPassDescriptor renderPassDescriptor];
                id<MTLCommandBuffer> cb = [win->mtl_queue commandBuffer];
                id<MTLRenderCommandEncoder> enc;
                rpd.colorAttachments[0].texture = drawable.texture;
                rpd.colorAttachments[0].loadAction = MTLLoadActionDontCare;
                rpd.colorAttachments[0].storeAction = MTLStoreActionStore;
                enc = [cb renderCommandEncoderWithDescriptor:rpd];
                [enc setRenderPipelineState:win->mtl_pso];
                [enc setFragmentTexture:win->mtl_tex atIndex:0u];
                [enc drawPrimitives:MTLPrimitiveTypeTriangle
                        vertexStart:0u
                        vertexCount:3u];
                [enc endEncoding];
                [cb presentDrawable:drawable];
                [cb commit];
            }
            return;
        }

        /* Software CALayer CGImage fallback */
        {
            size_t total =
                (size_t)win->surface.stride * (size_t)win->surface.height * 4u;
            CGColorSpaceRef cs = CGColorSpaceCreateDeviceRGB();
            CGDataProviderRef prov =
                CGDataProviderCreateWithData(NULL, win->fb_pixels, total, NULL);
            CGImageRef img = CGImageCreate(
                (size_t)win->surface.width, (size_t)win->surface.height, 8u,
                32u, (size_t)win->surface.stride * 4u, cs,
                (CGBitmapInfo)(kCGBitmapByteOrder32Little |
                               kCGImageAlphaPremultipliedFirst),
                prov, NULL, false, kCGRenderingIntentDefault);
            if (img != NULL) {
                [CATransaction begin];
                [CATransaction setDisableActions:YES];
                win->view.layer.contents = (__bridge id)img;
                [CATransaction commit];
                CGImageRelease(img);
            }
            CGDataProviderRelease(prov);
            CGColorSpaceRelease(cs);
        }
    }
}

void sol_window_present_rect(sol_window_t *win, sol_rect_t dirty) {
    (void)dirty;
    sol_window_present(win);
}

size_t sol_window_get_clipboard(sol_window_t *win, char *dst, size_t dst_cap) {
    (void)win;
    if (dst == NULL || dst_cap == 0u) {
        return 0u;
    }
    dst[0] = '\0';
    @autoreleasepool {
        NSString *s = [[NSPasteboard generalPasteboard]
            stringForType:NSPasteboardTypeString];
        if (s != nil) {
            const char *u8 = [s UTF8String];
            if (u8 != NULL) {
                size_t len = strlen(u8);
                if (len >= dst_cap) {
                    len = dst_cap - 1u;
                }
                memcpy(dst, u8, len);
                dst[len] = '\0';
                return len;
            }
        }
    }
    return 0u;
}

void sol_window_set_clipboard(sol_window_t *win, const char *utf8,
                              size_t byte_len) {
    (void)win;
    if (utf8 == NULL) {
        return;
    }
    @autoreleasepool {
        NSString *s = [[NSString alloc] initWithBytes:utf8
                                               length:byte_len
                                             encoding:NSUTF8StringEncoding];
        if (s != nil) {
            NSPasteboard *pb = [NSPasteboard generalPasteboard];
            [pb clearContents];
            [pb setString:s forType:NSPasteboardTypeString];
#if !__has_feature(objc_arc)
            [s release];
#endif
        }
    }
}

int32_t sol_backend_get_display_count(void) {
    @autoreleasepool {
        NSUInteger cnt = [[NSScreen screens] count];
        return (cnt > 0u) ? (int32_t)cnt : 1;
    }
}

bool sol_backend_get_display_bounds(int32_t index, sol_rect_t *out_bounds,
                                    sol_rect_t *out_work_area) {
    @autoreleasepool {
        NSArray<NSScreen *> *screens = [NSScreen screens];
        NSScreen *sc;
        NSRect fr;
        NSRect vf;
        if (index < 0 || (NSUInteger)index >= [screens count]) {
            return false;
        }
        sc = [screens objectAtIndex:(NSUInteger)index];
        fr = [sc frame];
        vf = [sc visibleFrame];
        if (out_bounds != NULL) {
            *out_bounds =
                SOL_RECT((int32_t)fr.origin.x, (int32_t)fr.origin.y,
                         (int32_t)fr.size.width, (int32_t)fr.size.height);
        }
        if (out_work_area != NULL) {
            *out_work_area =
                SOL_RECT((int32_t)vf.origin.x, (int32_t)vf.origin.y,
                         (int32_t)vf.size.width, (int32_t)vf.size.height);
        }
        return true;
    }
}

bool sol_backend_get_cursor_screen_pos(int32_t *out_x, int32_t *out_y) {
    @autoreleasepool {
        NSPoint pt = [NSEvent mouseLocation];
        CGFloat sh = [[NSScreen mainScreen] frame].size.height;
        if (out_x != NULL) {
            *out_x = (int32_t)pt.x;
        }
        if (out_y != NULL) {
            *out_y = (int32_t)(sh - pt.y);
        }
        return true;
    }
}

bool sol_backend_capture_screen(sol_surface_t *dst_surf, sol_rect_t screen_rect) {
    if (dst_surf == NULL || dst_surf->pixels == NULL || screen_rect.w <= 0 || screen_rect.h <= 0) {
        return false;
    }
    @autoreleasepool {
        CGRect cg_rect = CGRectMake((CGFloat)screen_rect.x, (CGFloat)screen_rect.y,
                                    (CGFloat)screen_rect.w, (CGFloat)screen_rect.h);
        CGImageRef img = CGWindowListCreateImage(cg_rect, kCGWindowListOptionOnScreenOnly,
                                                kCGNullWindowID, kCGWindowImageDefault);
        CGColorSpaceRef cs;
        CGContextRef ctx;
        int32_t w;
        int32_t h;
        int32_t copy_w;
        int32_t copy_h;

        if (img == NULL) {
            return false;
        }
        w = (int32_t)CGImageGetWidth(img);
        h = (int32_t)CGImageGetHeight(img);
        copy_w = (w < dst_surf->width) ? w : dst_surf->width;
        copy_h = (h < dst_surf->height) ? h : dst_surf->height;

        cs = CGColorSpaceCreateDeviceRGB();
        ctx = CGBitmapContextCreate(dst_surf->pixels, (size_t)dst_surf->width,
                                    (size_t)dst_surf->height, 8u, (size_t)dst_surf->stride * 4u, cs,
                                    (CGBitmapInfo)(kCGBitmapByteOrder32Little |
                                                   kCGImageAlphaPremultipliedFirst));
        if (ctx != NULL) {
            CGContextDrawImage(ctx, CGRectMake(0.0, 0.0, (CGFloat)copy_w, (CGFloat)copy_h), img);
            CGContextRelease(ctx);
        }
        CGColorSpaceRelease(cs);
        CGImageRelease(img);
        return ctx != NULL;
    }
}

uint64_t sol_time_ns(void) {
    static mach_timebase_info_data_t s_tb;
    if (s_tb.denom == 0u) {
        mach_timebase_info(&s_tb);
    }
    return (mach_absolute_time() * (uint64_t)s_tb.numer) / (uint64_t)s_tb.denom;
}

uint64_t sol_time_ms(void) { return sol_time_ns() / 1000000ull; }

void sol_sleep_ms(uint32_t ms) { usleep((useconds_t)ms * 1000u); }
