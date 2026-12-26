/*
 * SolsticeSFG - Android NDK Platform Backend (Phase 10.5)
 * Supports android_native_app_glue lifecycle, touch->mouse, keys, DPI and
 * ANativeWindow_lock software presentation fallback.
 * Link with: -landroid -llog
 * SPDX-License-Identifier: Zlib OR MIT
 */

#ifndef _POSIX_C_SOURCE
    #define _POSIX_C_SOURCE 200809L
#endif

#include <android/configuration.h>
#include <android/input.h>
#include <android/keycodes.h>
#include <android/looper.h>
#include <android/native_window.h>
#include <android_native_app_glue.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "sol_backend_android.h"

#define SOL__AND_EV_CAP 256
#define SOL__AND_CLIP_CAP 4096

struct sol_window {
    struct android_app *app;
    ANativeWindow *nwin;
    uint32_t *fb_pixels;
    sol_surface_t surface;
    uint32_t flags;
    int32_t dpi_pct;

    bool touch_down;
    int32_t touch_x;
    int32_t touch_y;

    sol_event_t queue[SOL__AND_EV_CAP];
    uint32_t q_head;
    uint32_t q_tail;

    char clipboard[SOL__AND_CLIP_CAP];
    size_t clipboard_len;

    sol_paint_fn paint_cb;
    void *paint_user;
};

static struct android_app *g_sol_android_app = NULL;

void sol_android_set_app(struct android_app *app) {
    g_sol_android_app = app;
}

ANativeWindow *sol_android_get_native_window(const sol_window_t *win) {
    return (win != NULL) ? win->nwin : NULL;
}

static void sol__and_push(sol_window_t *win, const sol_event_t *ev) {
    uint32_t nxt = (win->q_tail + 1u) % SOL__AND_EV_CAP;
    if (nxt == win->q_head) {
        return;
    }
    win->queue[win->q_tail] = *ev;
    win->q_tail = nxt;
}

static bool sol__and_resize_backing(sol_window_t *win, int32_t w, int32_t h) {
    uint32_t *new_px;
    if (w <= 0 || h <= 0) {
        return false;
    }
    if (win->fb_pixels != NULL && win->surface.width == w && win->surface.height == h) {
        return true;
    }
    new_px = (uint32_t *)calloc((size_t)w * (size_t)h, sizeof(uint32_t));
    if (new_px == NULL) {
        return false;
    }
    free(win->fb_pixels);
    win->fb_pixels = new_px;
    sol_surface_init(&win->surface, win->fb_pixels, w, h, w);
    return true;
}

static void sol__and_update_dpi(sol_window_t *win) {
    int32_t dens;
    if (win == NULL || win->app == NULL || win->app->config == NULL) {
        return;
    }
    dens = AConfiguration_getDensity(win->app->config);
    if (dens > 0 && dens < 2000) {
        int32_t pct = (dens * 100 + 80) / 160;
        if (pct >= 75 && pct != win->dpi_pct) {
            sol_event_t ev;
            win->dpi_pct = pct;
            memset(&ev, 0, sizeof(ev));
            ev.type = SOL_EVENT_DPI_CHANGE;
            ev.dpi_pct = pct;
            sol__and_push(win, &ev);
        }
    }
}

static sol_key_t sol__and_map_key(int32_t kc, char *out_ch, bool shift) {
    *out_ch = '\0';
    if (kc >= AKEYCODE_0 && kc <= AKEYCODE_9) {
        char c = (char)('0' + (kc - AKEYCODE_0));
        *out_ch = c;
        return (sol_key_t)c;
    }
    if (kc >= AKEYCODE_A && kc <= AKEYCODE_Z) {
        char c = (char)('A' + (kc - AKEYCODE_A));
        *out_ch = shift ? c : (char)('a' + (kc - AKEYCODE_A));
        return (sol_key_t)c;
    }
    switch (kc) {
    case AKEYCODE_SPACE:
        *out_ch = ' ';
        return SOL_KEY_SPACE;
    case AKEYCODE_DEL:
        return SOL_KEY_BACKSPACE;
    case AKEYCODE_FORWARD_DEL:
        return SOL_KEY_DELETE;
    case AKEYCODE_ENTER:
    case AKEYCODE_NUMPAD_ENTER:
        return SOL_KEY_ENTER;
    case AKEYCODE_TAB:
        return SOL_KEY_TAB;
    case AKEYCODE_ESCAPE:
    case AKEYCODE_BACK:
        return SOL_KEY_ESCAPE;
    case AKEYCODE_DPAD_LEFT:
        return SOL_KEY_LEFT;
    case AKEYCODE_DPAD_RIGHT:
        return SOL_KEY_RIGHT;
    case AKEYCODE_DPAD_UP:
        return SOL_KEY_UP;
    case AKEYCODE_DPAD_DOWN:
        return SOL_KEY_DOWN;
    case AKEYCODE_MOVE_HOME:
        return SOL_KEY_HOME;
    case AKEYCODE_MOVE_END:
        return SOL_KEY_END;
    case AKEYCODE_MINUS:
        *out_ch = shift ? '_' : '-';
        return SOL_KEY_MINUS;
    case AKEYCODE_EQUALS:
        *out_ch = shift ? '+' : '=';
        return SOL_KEY_EQUAL;
    case AKEYCODE_COMMA:
        *out_ch = shift ? '<' : ',';
        return SOL_KEY_COMMA;
    case AKEYCODE_PERIOD:
        *out_ch = shift ? '>' : '.';
        return SOL_KEY_PERIOD;
    case AKEYCODE_SLASH:
        *out_ch = shift ? '?' : '/';
        return SOL_KEY_SLASH;
    default:
        return SOL_KEY_NONE;
    }
}

static void sol__and_on_cmd(struct android_app *app, int32_t cmd) {
    sol_window_t *win = (sol_window_t *)app->userData;
    if (win == NULL) {
        return;
    }
    switch (cmd) {
    case APP_CMD_INIT_WINDOW:
        if (app->window != NULL) {
            int32_t w = ANativeWindow_getWidth(app->window);
            int32_t h = ANativeWindow_getHeight(app->window);
            win->nwin = app->window;
            ANativeWindow_setBuffersGeometry(win->nwin, 0, 0, WINDOW_FORMAT_RGBA_8888);
            if (w > 0 && h > 0 && sol__and_resize_backing(win, w, h)) {
                sol_event_t ev;
                memset(&ev, 0, sizeof(ev));
                ev.type = SOL_EVENT_RESIZE;
                ev.width = w;
                ev.height = h;
                sol__and_push(win, &ev);
            }
        }
        break;

    case APP_CMD_WINDOW_RESIZED:
    case APP_CMD_CONTENT_RECT_CHANGED:
        if (win->nwin != NULL) {
            int32_t w = ANativeWindow_getWidth(win->nwin);
            int32_t h = ANativeWindow_getHeight(win->nwin);
            if (w > 0 && h > 0 && (w != win->surface.width || h != win->surface.height)) {
                if (sol__and_resize_backing(win, w, h)) {
                    sol_event_t ev;
                    memset(&ev, 0, sizeof(ev));
                    ev.type = SOL_EVENT_RESIZE;
                    ev.width = w;
                    ev.height = h;
                    sol__and_push(win, &ev);
                    if (win->paint_cb != NULL) {
                        win->paint_cb(win, win->paint_user);
                    }
                }
            }
        }
        break;

    case APP_CMD_TERM_WINDOW:
        win->nwin = NULL;
        break;

    case APP_CMD_CONFIG_CHANGED:
        sol__and_update_dpi(win);
        break;

    case APP_CMD_GAINED_FOCUS:
    case APP_CMD_LOST_FOCUS: {
        sol_event_t ev;
        memset(&ev, 0, sizeof(ev));
        ev.type = SOL_EVENT_FOCUS;
        ev.focused = (cmd == APP_CMD_GAINED_FOCUS);
        sol__and_push(win, &ev);
        break;
    }

    case APP_CMD_DESTROY: {
        sol_event_t ev;
        memset(&ev, 0, sizeof(ev));
        ev.type = SOL_EVENT_QUIT;
        sol__and_push(win, &ev);
        break;
    }

    default:
        break;
    }
}

static int32_t sol__and_on_input(struct android_app *app, AInputEvent *aev) {
    sol_window_t *win = (sol_window_t *)app->userData;
    int32_t etype;
    if (win == NULL || aev == NULL) {
        return 0;
    }
    etype = AInputEvent_getType(aev);

    if (etype == AINPUT_EVENT_TYPE_MOTION) {
        int32_t action = AMotionEvent_getAction(aev) & AMOTION_EVENT_ACTION_MASK;
        int32_t mx = (int32_t)AMotionEvent_getX(aev, 0u);
        int32_t my = (int32_t)AMotionEvent_getY(aev, 0u);
        sol_event_t ev;

        win->touch_x = mx;
        win->touch_y = my;

        if (action == AMOTION_EVENT_ACTION_DOWN || action == AMOTION_EVENT_ACTION_POINTER_DOWN) {
            win->touch_down = true;
            memset(&ev, 0, sizeof(ev));
            ev.type = SOL_EVENT_MOUSE_MOVE;
            ev.x = mx;
            ev.y = my;
            sol__and_push(win, &ev);

            memset(&ev, 0, sizeof(ev));
            ev.type = SOL_EVENT_MOUSE_DOWN;
            ev.x = mx;
            ev.y = my;
            ev.button = SOL_MOUSE_LEFT;
            sol__and_push(win, &ev);
            return 1;
        }
        if (action == AMOTION_EVENT_ACTION_MOVE) {
            memset(&ev, 0, sizeof(ev));
            ev.type = SOL_EVENT_MOUSE_MOVE;
            ev.x = mx;
            ev.y = my;
            sol__and_push(win, &ev);
            return 1;
        }
        if (action == AMOTION_EVENT_ACTION_UP || action == AMOTION_EVENT_ACTION_POINTER_UP ||
            action == AMOTION_EVENT_ACTION_CANCEL) {
            win->touch_down = false;
            memset(&ev, 0, sizeof(ev));
            ev.type = SOL_EVENT_MOUSE_UP;
            ev.x = mx;
            ev.y = my;
            ev.button = SOL_MOUSE_LEFT;
            sol__and_push(win, &ev);
            return 1;
        }
    } else if (etype == AINPUT_EVENT_TYPE_KEY) {
        int32_t action = AKeyEvent_getAction(aev);
        int32_t kc = AKeyEvent_getKeyCode(aev);
        int32_t meta = AKeyEvent_getMetaState(aev);
        uint32_t mods = 0u;
        char ch = '\0';
        sol_key_t sk;
        sol_event_t ev;

        if ((meta & AMETA_SHIFT_ON) != 0) {
            mods |= SOL_MOD_SHIFT;
        }
        if ((meta & AMETA_CTRL_ON) != 0) {
            mods |= SOL_MOD_CTRL;
        }
        if ((meta & AMETA_ALT_ON) != 0) {
            mods |= SOL_MOD_ALT;
        }

        sk = sol__and_map_key(kc, &ch, (mods & SOL_MOD_SHIFT) != 0u);
        memset(&ev, 0, sizeof(ev));
        ev.type = (action == AKEY_EVENT_ACTION_UP) ? SOL_EVENT_KEY_UP : SOL_EVENT_KEY_DOWN;
        ev.keycode = (uint32_t)kc;
        ev.key = sk;
        ev.mods = mods;
        sol__and_push(win, &ev);

        if (action == AKEY_EVENT_ACTION_DOWN && ch != '\0' && (mods & SOL_MOD_CTRL) == 0u) {
            sol_event_t tev;
            memset(&tev, 0, sizeof(tev));
            tev.type = SOL_EVENT_TEXT_INPUT;
            tev.text_utf8[0] = ch;
            tev.text_len = 1u;
            sol__and_push(win, &tev);
        }
        return (kc == AKEYCODE_BACK || sk != SOL_KEY_NONE) ? 1 : 0;
    }

    return 0;
}

static void sol__and_pump_looper(sol_window_t *win, int timeout_ms) {
    int events = 0;
    void *raw_source = NULL;
    int ident = ALooper_pollOnce(timeout_ms, NULL, &events, &raw_source);
    if (ident >= 0 && raw_source != NULL) {
        struct android_poll_source *source = (struct android_poll_source *)raw_source;
        source->process(win->app, source);
    }
    raw_source = NULL;
    while ((ident = ALooper_pollOnce(0, NULL, &events, &raw_source)) >= 0) {
        if (raw_source != NULL) {
            struct android_poll_source *source = (struct android_poll_source *)raw_source;
            source->process(win->app, source);
        }
        raw_source = NULL;
        if (win->app->destroyRequested != 0) {
            break;
        }
    }
}

sol_window_t *sol_window_create_ex(const sol_window_desc_t *desc) {
    sol_window_t *win;
    int32_t init_w;
    int32_t init_h;

    if (g_sol_android_app == NULL) {
        return NULL;
    }

    win = (sol_window_t *)calloc(1u, sizeof(sol_window_t));
    if (win == NULL) {
        return NULL;
    }
    win->app = g_sol_android_app;
    win->flags = (desc != NULL) ? desc->flags : 0u;
    win->dpi_pct = 100;

    win->app->userData = win;
    win->app->onAppCmd = sol__and_on_cmd;
    win->app->onInputEvent = sol__and_on_input;

    while (win->nwin == NULL && win->app->destroyRequested == 0) {
        sol__and_pump_looper(win, 16);
    }
    if (win->app->destroyRequested != 0) {
        sol_window_destroy(win);
        return NULL;
    }

    sol__and_update_dpi(win);

    init_w = (win->nwin != NULL) ? ANativeWindow_getWidth(win->nwin) : 0;
    init_h = (win->nwin != NULL) ? ANativeWindow_getHeight(win->nwin) : 0;
    if (init_w <= 0 || init_h <= 0) {
        init_w = (desc != NULL && desc->width > 0) ? desc->width : 800;
        init_h = (desc != NULL && desc->height > 0) ? desc->height : 600;
    }
    if (!sol__and_resize_backing(win, init_w, init_h)) {
        sol_window_destroy(win);
        return NULL;
    }

    return win;
}

sol_window_t *sol_window_create(const char *title, int32_t width, int32_t height) {
    sol_window_desc_t desc;
    memset(&desc, 0, sizeof(desc));
    desc.title = title;
    desc.width = width;
    desc.height = height;
    desc.flags = SOL_WIN_RESIZABLE;
    return sol_window_create_ex(&desc);
}

void sol_window_destroy(sol_window_t *win) {
    if (win == NULL) {
        return;
    }
    if (win->app != NULL && win->app->userData == win) {
        win->app->userData = NULL;
        win->app->onAppCmd = NULL;
        win->app->onInputEvent = NULL;
    }
    free(win->fb_pixels);
    free(win);
}

void sol_window_set_title(sol_window_t *win, const char *title) {
    (void)win;
    (void)title;
}

void sol_window_set_paint_cb(sol_window_t *win, sol_paint_fn cb, void *user_data) {
    if (win != NULL) {
        win->paint_cb = cb;
        win->paint_user = user_data;
    }
}

void sol_window_set_pos(sol_window_t *win, int32_t x, int32_t y) {
    (void)win;
    (void)x;
    (void)y;
}

void sol_window_get_pos(const sol_window_t *win, int32_t *out_x, int32_t *out_y) {
    (void)win;
    if (out_x != NULL) {
        *out_x = 0;
    }
    if (out_y != NULL) {
        *out_y = 0;
    }
}

void sol_window_set_size(sol_window_t *win, int32_t width, int32_t height) {
    (void)win;
    (void)width;
    (void)height;
}

void sol_window_get_size(const sol_window_t *win, int32_t *out_w, int32_t *out_h) {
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
    (void)win;
}

void sol_window_hide(sol_window_t *win) {
    (void)win;
}

void sol_window_focus(sol_window_t *win) {
    (void)win;
}

void sol_window_minimize(sol_window_t *win) {
    (void)win;
}

void sol_window_maximize(sol_window_t *win) {
    (void)win;
}

void sol_window_restore(sol_window_t *win) {
    (void)win;
}

void sol_window_set_fullscreen(sol_window_t *win, bool fullscreen) {
    (void)win;
    (void)fullscreen;
}

bool sol_window_is_fullscreen(const sol_window_t *win) {
    (void)win;
    return true;
}

void sol_window_set_topmost(sol_window_t *win, bool topmost) {
    (void)win;
    (void)topmost;
}

void sol_window_set_click_through(sol_window_t *win, bool click_through) {
    (void)win;
    (void)click_through;
}

void sol_window_set_opacity(sol_window_t *win, uint8_t alpha) {
    (void)win;
    (void)alpha;
}

void sol_window_set_cursor(sol_window_t *win, sol_cursor_t cursor) {
    (void)win;
    (void)cursor;
}

int32_t sol_window_get_dpi_scale_pct(const sol_window_t *win) {
    return (win != NULL) ? win->dpi_pct : 100;
}

bool sol_window_poll_event(sol_window_t *win, sol_event_t *out_ev) {
    if (win == NULL || out_ev == NULL) {
        return false;
    }
    if (win->q_head == win->q_tail && win->app != NULL) {
        sol__and_pump_looper(win, 0);
        if (win->app->destroyRequested != 0) {
            sol_event_t qev;
            memset(&qev, 0, sizeof(qev));
            qev.type = SOL_EVENT_QUIT;
            sol__and_push(win, &qev);
        }
    }
    if (win->q_head == win->q_tail) {
        return false;
    }
    *out_ev = win->queue[win->q_head];
    win->q_head = (win->q_head + 1u) % SOL__AND_EV_CAP;
    return true;
}

sol_surface_t *sol_window_surface(sol_window_t *win) {
    return (win != NULL) ? &win->surface : NULL;
}

void sol_window_present(sol_window_t *win) {
    ANativeWindow_Buffer buf;
    if (win == NULL || win->nwin == NULL || win->surface.pixels == NULL) {
        return;
    }
    if (ANativeWindow_lock(win->nwin, &buf, NULL) == 0) {
        int32_t copy_w = (buf.width < win->surface.width) ? buf.width : win->surface.width;
        int32_t copy_h = (buf.height < win->surface.height) ? buf.height : win->surface.height;
        int32_t y;
        for (y = 0; y < copy_h; ++y) {
            uint8_t *dst_row = (uint8_t *)buf.bits + (size_t)y * (size_t)buf.stride * 4u;
            const uint32_t *src_row = win->surface.pixels + (size_t)y * (size_t)win->surface.stride;
            sol_convert_row(dst_row, SOL_FMT_ABGR8888, src_row, copy_w);
        }
        ANativeWindow_unlockAndPost(win->nwin);
    }
}

void sol_window_present_rect(sol_window_t *win, sol_rect_t dirty) {
    (void)dirty;
    sol_window_present(win);
}

size_t sol_window_get_clipboard(sol_window_t *win, char *dst, size_t dst_cap) {
    size_t n;
    if (win == NULL || dst == NULL || dst_cap == 0u) {
        return 0u;
    }
    n = (win->clipboard_len < dst_cap) ? win->clipboard_len : (dst_cap - 1u);
    if (n > 0u) {
        memcpy(dst, win->clipboard, n);
    }
    dst[n] = '\0';
    return n;
}

void sol_window_set_clipboard(sol_window_t *win, const char *utf8, size_t byte_len) {
    size_t n;
    if (win == NULL || utf8 == NULL) {
        return;
    }
    n = (byte_len < SOL__AND_CLIP_CAP) ? byte_len : (SOL__AND_CLIP_CAP - 1u);
    if (n > 0u) {
        memcpy(win->clipboard, utf8, n);
    }
    win->clipboard[n] = '\0';
    win->clipboard_len = n;
}

int32_t sol_backend_get_display_count(void) {
    return 1;
}

bool sol_backend_get_display_bounds(int32_t index, sol_rect_t *out_bounds,
                                    sol_rect_t *out_work_area) {
    (void)index;
    (void)out_bounds;
    (void)out_work_area;
    return false;
}

bool sol_backend_get_cursor_screen_pos(int32_t *out_x, int32_t *out_y) {
    if (out_x != NULL) {
        *out_x = 0;
    }
    if (out_y != NULL) {
        *out_y = 0;
    }
    return false;
}

bool sol_backend_capture_screen(sol_surface_t *dst_surf, sol_rect_t screen_rect) {
    (void)dst_surf;
    (void)screen_rect;
    return false;
}

uint64_t sol_time_ns(void) {
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) {
        return 0u;
    }
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

uint64_t sol_time_ms(void) {
    return sol_time_ns() / 1000000ull;
}

void sol_sleep_ms(uint32_t ms) {
    struct timespec req;
    req.tv_sec = (time_t)(ms / 1000u);
    req.tv_nsec = (long)((ms % 1000u) * 1000000u);
    while (nanosleep(&req, &req) == -1 && errno == EINTR) {
    }
}
