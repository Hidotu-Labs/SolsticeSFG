/*
 * SolsticeSFG - Linux / FreeBSD Wayland Backend (Phase 7.3 & 7.6)
 * Uses wl_shm (ARGB8888 zero-conversion) + xdg-shell + wl_seat.
 * Link with: -lwayland-client
 * SPDX-License-Identifier: Zlib OR MIT
 */

#if !defined(__FreeBSD__) && !defined(__OpenBSD__) && !defined(__NetBSD__)
    #ifndef _POSIX_C_SOURCE
        #define _POSIX_C_SOURCE 200809L
    #endif
    #ifndef _DEFAULT_SOURCE
        #define _DEFAULT_SOURCE
    #endif
#endif

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#include <wayland-client.h>

#if defined(__FreeBSD__)
    #include <dev/evdev/input-event-codes.h>
#else
    #include <linux/input-event-codes.h>
#endif

#if defined(__GNUC__) || defined(__clang__)
    #pragma GCC diagnostic push
    #pragma GCC diagnostic ignored "-Wcast-qual"
#endif
#include "xdg-shell-client-protocol.h"
#if defined(__GNUC__) || defined(__clang__)
    #pragma GCC diagnostic pop
#endif
#include "../sol_backend.h"

#define SOL__WL_EV_CAP 256
#define SOL__WL_CLIP_CAP 4096

typedef struct sol_wl_shm_buf {
    struct wl_buffer *wl_buf;
    uint32_t *data;
    size_t size_bytes;
    int32_t width;
    int32_t height;
    bool busy;
} sol_wl_shm_buf_t;

struct sol_window {
    struct wl_display *display;
    struct wl_registry *registry;
    struct wl_compositor *compositor;
    struct wl_shm *shm;
    struct xdg_wm_base *xdg_wm;
    struct wl_seat *seat;
    struct wl_pointer *pointer;
    struct wl_keyboard *keyboard;
    struct wl_output *output;

    struct wl_surface *wl_surf;
    struct xdg_surface *xdg_surf;
    struct xdg_toplevel *xdg_top;

    sol_wl_shm_buf_t bufs[2];
    uint32_t *fb_pixels;
    sol_surface_t surface;

    int32_t pending_w;
    int32_t pending_h;
    bool need_resize;
    bool configured;
    int32_t scale;

    int32_t mouse_x;
    int32_t mouse_y;
    uint32_t mods;
    bool caps_lock;

    sol_event_t queue[SOL__WL_EV_CAP];
    uint32_t q_head;
    uint32_t q_tail;

    char clipboard[SOL__WL_CLIP_CAP];
    size_t clipboard_len;

    sol_cursor_t cursor;
    sol_paint_fn paint_cb;
    void *paint_user;
};

static void sol__wl_push(sol_window_t *win, const sol_event_t *ev) {
    uint32_t nxt = (win->q_tail + 1u) % SOL__WL_EV_CAP;
    if (nxt == win->q_head) {
        return;
    }
    win->queue[win->q_tail] = *ev;
    win->q_tail = nxt;
}

static sol_key_t sol__wl_map_key(uint32_t code, char *out_ch, bool shift, bool caps) {
    static const char k_num_norm[10] = {'1', '2', '3', '4', '5', '6', '7', '8', '9', '0'};
    static const char k_num_sh[10] = {'!', '@', '#', '$', '%', '^', '&', '*', '(', ')'};
    static const sol_key_t k_num_keys[10] = {SOL_KEY_1, SOL_KEY_2, SOL_KEY_3, SOL_KEY_4, SOL_KEY_5,
                                             SOL_KEY_6, SOL_KEY_7, SOL_KEY_8, SOL_KEY_9, SOL_KEY_0};
    static const char k_row1[] = "qwertyuiop";
    static const sol_key_t k_row1_k[] = {SOL_KEY_Q, SOL_KEY_W, SOL_KEY_E, SOL_KEY_R, SOL_KEY_T,
                                         SOL_KEY_Y, SOL_KEY_U, SOL_KEY_I, SOL_KEY_O, SOL_KEY_P};
    static const char k_row2[] = "asdfghjkl";
    static const sol_key_t k_row2_k[] = {SOL_KEY_A, SOL_KEY_S, SOL_KEY_D, SOL_KEY_F, SOL_KEY_G,
                                         SOL_KEY_H, SOL_KEY_J, SOL_KEY_K, SOL_KEY_L};
    static const char k_row3[] = "zxcvbnm";
    static const sol_key_t k_row3_k[] = {SOL_KEY_Z, SOL_KEY_X, SOL_KEY_C, SOL_KEY_V,
                                         SOL_KEY_B, SOL_KEY_N, SOL_KEY_M};
    bool upper = shift ^ caps;
    *out_ch = '\0';

    if (code >= KEY_1 && code <= KEY_0) {
        int idx = (int)(code - KEY_1);
        *out_ch = shift ? k_num_sh[idx] : k_num_norm[idx];
        return k_num_keys[idx];
    }
    if (code >= KEY_Q && code <= KEY_P) {
        int idx = (int)(code - KEY_Q);
        char c = k_row1[idx];
        *out_ch = upper ? (char)(c - 'a' + 'A') : c;
        return k_row1_k[idx];
    }
    if (code >= KEY_A && code <= KEY_L) {
        int idx = (int)(code - KEY_A);
        char c = k_row2[idx];
        *out_ch = upper ? (char)(c - 'a' + 'A') : c;
        return k_row2_k[idx];
    }
    if (code >= KEY_Z && code <= KEY_M) {
        int idx = (int)(code - KEY_Z);
        char c = k_row3[idx];
        *out_ch = upper ? (char)(c - 'a' + 'A') : c;
        return k_row3_k[idx];
    }
    if (code >= KEY_F1 && code <= KEY_F10) {
        return (sol_key_t)(SOL_KEY_F1 + (code - KEY_F1));
    }

    switch (code) {
    case KEY_F11:
        return SOL_KEY_F11;
    case KEY_F12:
        return SOL_KEY_F12;
    case KEY_SPACE:
        *out_ch = ' ';
        return SOL_KEY_SPACE;
    case KEY_BACKSPACE:
        return SOL_KEY_BACKSPACE;
    case KEY_DELETE:
        return SOL_KEY_DELETE;
    case KEY_ENTER:
    case KEY_KPENTER:
        return SOL_KEY_ENTER;
    case KEY_TAB:
        return SOL_KEY_TAB;
    case KEY_ESC:
        return SOL_KEY_ESCAPE;
    case KEY_LEFT:
        return SOL_KEY_LEFT;
    case KEY_RIGHT:
        return SOL_KEY_RIGHT;
    case KEY_UP:
        return SOL_KEY_UP;
    case KEY_DOWN:
        return SOL_KEY_DOWN;
    case KEY_HOME:
        return SOL_KEY_HOME;
    case KEY_END:
        return SOL_KEY_END;
    case KEY_PAGEUP:
        return SOL_KEY_PAGE_UP;
    case KEY_PAGEDOWN:
        return SOL_KEY_PAGE_DOWN;
    case KEY_MINUS:
        *out_ch = shift ? '_' : '-';
        return SOL_KEY_MINUS;
    case KEY_EQUAL:
        *out_ch = shift ? '+' : '=';
        return SOL_KEY_EQUAL;
    case KEY_LEFTBRACE:
        *out_ch = shift ? '{' : '[';
        return SOL_KEY_LBRACKET;
    case KEY_RIGHTBRACE:
        *out_ch = shift ? '}' : ']';
        return SOL_KEY_RBRACKET;
    case KEY_COMMA:
        *out_ch = shift ? '<' : ',';
        return SOL_KEY_COMMA;
    case KEY_DOT:
        *out_ch = shift ? '>' : '.';
        return SOL_KEY_PERIOD;
    case KEY_SLASH:
        *out_ch = shift ? '?' : '/';
        return SOL_KEY_SLASH;
    default:
        return SOL_KEY_NONE;
    }
}

/* ============================================================================
 * SHM Pool & Double-Buffered wl_buffer Helpers
 * ============================================================================ */

static void sol__wl_buf_release(void *data, struct wl_buffer *wl_buffer) {
    sol_wl_shm_buf_t *b = (sol_wl_shm_buf_t *)data;
    (void)wl_buffer;
    if (b != NULL) {
        b->busy = false;
    }
}

static const struct wl_buffer_listener k_wl_buf_listener = {
    .release = sol__wl_buf_release,
};

static int sol__wl_create_anon_file(size_t size) {
    const char *dir = getenv("XDG_RUNTIME_DIR");
    char path[512];
    int fd;

    if (dir == NULL || dir[0] == '\0') {
        dir = "/tmp";
    }
    snprintf(path, sizeof(path), "%.480s/solstice-shm-XXXXXX", dir);
    fd = mkstemp(path);
    if (fd < 0) {
        return -1;
    }
    unlink(path);
    if (ftruncate(fd, (off_t)size) < 0) {
        close(fd);
        return -1;
    }
    return fd;
}

static void sol__wl_destroy_shm_buf(sol_wl_shm_buf_t *b) {
    if (b->wl_buf != NULL) {
        wl_buffer_destroy(b->wl_buf);
        b->wl_buf = NULL;
    }
    if (b->data != NULL && b->data != MAP_FAILED) {
        munmap(b->data, b->size_bytes);
        b->data = NULL;
    }
    b->size_bytes = 0u;
    b->busy = false;
}

static bool sol__wl_create_shm_buf(struct wl_shm *shm, sol_wl_shm_buf_t *b, int32_t w, int32_t h) {
    size_t sz = (size_t)w * (size_t)h * sizeof(uint32_t);
    int fd;
    void *map;
    struct wl_shm_pool *pool;

    sol__wl_destroy_shm_buf(b);
    fd = sol__wl_create_anon_file(sz);
    if (fd < 0) {
        return false;
    }
    map = mmap(NULL, sz, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (map == MAP_FAILED) {
        close(fd);
        return false;
    }
    pool = wl_shm_create_pool(shm, fd, (int32_t)sz);
    close(fd);
    if (pool == NULL) {
        munmap(map, sz);
        return false;
    }

    b->wl_buf = wl_shm_pool_create_buffer(pool, 0, w, h, w * 4, WL_SHM_FORMAT_ARGB8888);
    wl_shm_pool_destroy(pool);
    if (b->wl_buf == NULL) {
        munmap(map, sz);
        return false;
    }

    b->data = (uint32_t *)map;
    b->size_bytes = sz;
    b->width = w;
    b->height = h;
    b->busy = false;
    wl_buffer_add_listener(b->wl_buf, &k_wl_buf_listener, b);
    return true;
}

static bool sol__wl_resize_buffers(sol_window_t *win, int32_t w, int32_t h) {
    uint32_t *new_px;
    if (w <= 0 || h <= 0 || win->shm == NULL) {
        return false;
    }
    new_px = (uint32_t *)calloc((size_t)w * (size_t)h, sizeof(uint32_t));
    if (new_px == NULL) {
        return false;
    }
    if (!sol__wl_create_shm_buf(win->shm, &win->bufs[0], w, h) ||
        !sol__wl_create_shm_buf(win->shm, &win->bufs[1], w, h)) {
        free(new_px);
        return false;
    }
    free(win->fb_pixels);
    win->fb_pixels = new_px;
    sol_surface_init(&win->surface, win->fb_pixels, w, h, w);
    return true;
}

/* ============================================================================
 * Wayland Protocol Listeners
 * ============================================================================ */

static void sol__wl_xdg_ping(void *data, struct xdg_wm_base *wm, uint32_t serial) {
    (void)data;
    xdg_wm_base_pong(wm, serial);
}

static const struct xdg_wm_base_listener k_xdg_wm_listener = {
    .ping = sol__wl_xdg_ping,
};

static void sol__wl_xdg_surf_cfg(void *data, struct xdg_surface *xs, uint32_t serial) {
    sol_window_t *win = (sol_window_t *)data;
    xdg_surface_ack_configure(xs, serial);
    win->configured = true;

    if (win->need_resize && win->pending_w > 0 && win->pending_h > 0 &&
        (win->pending_w != win->surface.width || win->pending_h != win->surface.height)) {
        if (sol__wl_resize_buffers(win, win->pending_w, win->pending_h)) {
            sol_event_t ev;
            memset(&ev, 0, sizeof(ev));
            ev.type = SOL_EVENT_RESIZE;
            ev.width = win->pending_w;
            ev.height = win->pending_h;
            sol__wl_push(win, &ev);
            if (win->paint_cb != NULL) {
                win->paint_cb(win, win->paint_user);
            }
        }
        win->need_resize = false;
    }
}

static const struct xdg_surface_listener k_xdg_surf_listener = {
    .configure = sol__wl_xdg_surf_cfg,
};

static void sol__wl_top_cfg(void *data, struct xdg_toplevel *top, int32_t w, int32_t h,
                            struct wl_array *states) {
    sol_window_t *win = (sol_window_t *)data;
    (void)top;
    (void)states;
    if (w > 0 && h > 0) {
        win->pending_w = w * win->scale;
        win->pending_h = h * win->scale;
        win->need_resize = true;
    }
}

static void sol__wl_top_close(void *data, struct xdg_toplevel *top) {
    sol_window_t *win = (sol_window_t *)data;
    sol_event_t ev;
    (void)top;
    memset(&ev, 0, sizeof(ev));
    ev.type = SOL_EVENT_QUIT;
    sol__wl_push(win, &ev);
}

static const struct xdg_toplevel_listener k_xdg_top_listener = {
    .configure = sol__wl_top_cfg,
    .close = sol__wl_top_close,
};

static void sol__wl_ptr_enter(void *data, struct wl_pointer *p, uint32_t serial,
                              struct wl_surface *s, wl_fixed_t sx, wl_fixed_t sy) {
    sol_window_t *win = (sol_window_t *)data;
    (void)p;
    (void)serial;
    (void)s;
    win->mouse_x = wl_fixed_to_int(sx) * win->scale;
    win->mouse_y = wl_fixed_to_int(sy) * win->scale;
}

static void sol__wl_ptr_leave(void *data, struct wl_pointer *p, uint32_t serial,
                              struct wl_surface *s) {
    (void)data;
    (void)p;
    (void)serial;
    (void)s;
}

static void sol__wl_ptr_motion(void *data, struct wl_pointer *p, uint32_t time_ms, wl_fixed_t sx,
                               wl_fixed_t sy) {
    sol_window_t *win = (sol_window_t *)data;
    sol_event_t ev;
    (void)p;
    (void)time_ms;
    win->mouse_x = wl_fixed_to_int(sx) * win->scale;
    win->mouse_y = wl_fixed_to_int(sy) * win->scale;
    memset(&ev, 0, sizeof(ev));
    ev.type = SOL_EVENT_MOUSE_MOVE;
    ev.x = win->mouse_x;
    ev.y = win->mouse_y;
    sol__wl_push(win, &ev);
}

static void sol__wl_ptr_button(void *data, struct wl_pointer *p, uint32_t serial, uint32_t time_ms,
                               uint32_t button, uint32_t state) {
    sol_window_t *win = (sol_window_t *)data;
    sol_event_t ev;
    (void)p;
    (void)serial;
    (void)time_ms;
    memset(&ev, 0, sizeof(ev));
    ev.type =
        (state == WL_POINTER_BUTTON_STATE_PRESSED) ? SOL_EVENT_MOUSE_DOWN : SOL_EVENT_MOUSE_UP;
    ev.x = win->mouse_x;
    ev.y = win->mouse_y;
    ev.button = (button == BTN_LEFT) ? SOL_MOUSE_LEFT
                                     : ((button == BTN_RIGHT) ? SOL_MOUSE_RIGHT : SOL_MOUSE_MIDDLE);
    sol__wl_push(win, &ev);
}

static void sol__wl_ptr_axis(void *data, struct wl_pointer *p, uint32_t time_ms, uint32_t axis,
                             wl_fixed_t val) {
    sol_window_t *win = (sol_window_t *)data;
    (void)p;
    (void)time_ms;
    if (axis == WL_POINTER_AXIS_VERTICAL_SCROLL && val != 0) {
        sol_event_t ev;
        memset(&ev, 0, sizeof(ev));
        ev.type = SOL_EVENT_MOUSE_WHEEL;
        ev.x = win->mouse_x;
        ev.y = win->mouse_y;
        ev.wheel_delta = (val < 0) ? 1 : -1;
        sol__wl_push(win, &ev);
    }
}

static void sol__wl_ptr_frame(void *data, struct wl_pointer *p) {
    (void)data;
    (void)p;
}

static const struct wl_pointer_listener k_wl_ptr_listener = {
    .enter = sol__wl_ptr_enter,
    .leave = sol__wl_ptr_leave,
    .motion = sol__wl_ptr_motion,
    .button = sol__wl_ptr_button,
    .axis = sol__wl_ptr_axis,
    .frame = sol__wl_ptr_frame,
};

static void sol__wl_kb_keymap(void *data, struct wl_keyboard *kb, uint32_t fmt, int32_t fd,
                              uint32_t sz) {
    (void)data;
    (void)kb;
    (void)fmt;
    (void)sz;
    if (fd >= 0) {
        close(fd);
    }
}

static void sol__wl_kb_enter(void *data, struct wl_keyboard *kb, uint32_t serial,
                             struct wl_surface *s, struct wl_array *keys) {
    sol_window_t *win = (sol_window_t *)data;
    sol_event_t ev;
    (void)kb;
    (void)serial;
    (void)s;
    (void)keys;
    memset(&ev, 0, sizeof(ev));
    ev.type = SOL_EVENT_FOCUS;
    ev.focused = true;
    sol__wl_push(win, &ev);
}

static void sol__wl_kb_leave(void *data, struct wl_keyboard *kb, uint32_t serial,
                             struct wl_surface *s) {
    sol_window_t *win = (sol_window_t *)data;
    sol_event_t ev;
    (void)kb;
    (void)serial;
    (void)s;
    memset(&ev, 0, sizeof(ev));
    ev.type = SOL_EVENT_FOCUS;
    ev.focused = false;
    sol__wl_push(win, &ev);
}

static void sol__wl_kb_key(void *data, struct wl_keyboard *kb, uint32_t serial, uint32_t time_ms,
                           uint32_t key, uint32_t state) {
    sol_window_t *win = (sol_window_t *)data;
    char ch = '\0';
    sol_key_t sk;
    sol_event_t ev;
    (void)kb;
    (void)serial;
    (void)time_ms;

    if (key == KEY_CAPSLOCK && state == WL_KEYBOARD_KEY_STATE_PRESSED) {
        win->caps_lock = !win->caps_lock;
    }

    sk = sol__wl_map_key(key, &ch, (win->mods & SOL_MOD_SHIFT) != 0u, win->caps_lock);
    memset(&ev, 0, sizeof(ev));
    ev.type = (state == WL_KEYBOARD_KEY_STATE_PRESSED) ? SOL_EVENT_KEY_DOWN : SOL_EVENT_KEY_UP;
    ev.keycode = key;
    ev.key = sk;
    ev.mods = win->mods;
    sol__wl_push(win, &ev);

    if (state == WL_KEYBOARD_KEY_STATE_PRESSED && ch != '\0' && (win->mods & SOL_MOD_CTRL) == 0u) {
        sol_event_t tev;
        memset(&tev, 0, sizeof(tev));
        tev.type = SOL_EVENT_TEXT_INPUT;
        tev.text_utf8[0] = ch;
        tev.text_len = 1u;
        sol__wl_push(win, &tev);
    }
}

static void sol__wl_kb_mods(void *data, struct wl_keyboard *kb, uint32_t serial, uint32_t depressed,
                            uint32_t latched, uint32_t locked, uint32_t group) {
    sol_window_t *win = (sol_window_t *)data;
    (void)kb;
    (void)serial;
    (void)latched;
    (void)group;
    win->mods = 0u;
    if ((depressed & 1u) != 0u) {
        win->mods |= SOL_MOD_SHIFT;
    }
    if ((depressed & 4u) != 0u) {
        win->mods |= SOL_MOD_CTRL;
    }
    if ((depressed & 8u) != 0u) {
        win->mods |= SOL_MOD_ALT;
    }
    win->caps_lock = (locked & 2u) != 0u;
}

static void sol__wl_kb_repeat(void *data, struct wl_keyboard *kb, int32_t rate, int32_t delay) {
    (void)data;
    (void)kb;
    (void)rate;
    (void)delay;
}

static const struct wl_keyboard_listener k_wl_kb_listener = {
    .keymap = sol__wl_kb_keymap,
    .enter = sol__wl_kb_enter,
    .leave = sol__wl_kb_leave,
    .key = sol__wl_kb_key,
    .modifiers = sol__wl_kb_mods,
    .repeat_info = sol__wl_kb_repeat,
};

static void sol__wl_seat_caps(void *data, struct wl_seat *seat, uint32_t caps) {
    sol_window_t *win = (sol_window_t *)data;
    if ((caps & WL_SEAT_CAPABILITY_POINTER) != 0u && win->pointer == NULL) {
        win->pointer = wl_seat_get_pointer(seat);
        wl_pointer_add_listener(win->pointer, &k_wl_ptr_listener, win);
    }
    if ((caps & WL_SEAT_CAPABILITY_KEYBOARD) != 0u && win->keyboard == NULL) {
        win->keyboard = wl_seat_get_keyboard(seat);
        wl_keyboard_add_listener(win->keyboard, &k_wl_kb_listener, win);
    }
}

static void sol__wl_seat_name(void *data, struct wl_seat *seat, const char *name) {
    (void)data;
    (void)seat;
    (void)name;
}

static const struct wl_seat_listener k_wl_seat_listener = {
    .capabilities = sol__wl_seat_caps,
    .name = sol__wl_seat_name,
};

static void sol__wl_out_geom(void *data, struct wl_output *o, int32_t x, int32_t y, int32_t pw,
                             int32_t ph, int32_t sub, const char *mk, const char *md, int32_t tr) {
    (void)data;
    (void)o;
    (void)x;
    (void)y;
    (void)pw;
    (void)ph;
    (void)sub;
    (void)mk;
    (void)md;
    (void)tr;
}

static void sol__wl_out_mode(void *data, struct wl_output *o, uint32_t fl, int32_t w, int32_t h,
                             int32_t ref) {
    (void)data;
    (void)o;
    (void)fl;
    (void)w;
    (void)h;
    (void)ref;
}

static void sol__wl_out_done(void *data, struct wl_output *o) {
    (void)data;
    (void)o;
}

static void sol__wl_out_scale(void *data, struct wl_output *o, int32_t factor) {
    sol_window_t *win = (sol_window_t *)data;
    (void)o;
    if (factor > 0 && factor != win->scale) {
        sol_event_t ev;
        win->scale = factor;
        if (win->wl_surf != NULL) {
            wl_surface_set_buffer_scale(win->wl_surf, factor);
        }
        memset(&ev, 0, sizeof(ev));
        ev.type = SOL_EVENT_DPI_CHANGE;
        ev.dpi_pct = factor * 100;
        sol__wl_push(win, &ev);
    }
}

static const struct wl_output_listener k_wl_out_listener = {
    .geometry = sol__wl_out_geom,
    .mode = sol__wl_out_mode,
    .done = sol__wl_out_done,
    .scale = sol__wl_out_scale,
};

static void sol__wl_reg_global(void *data, struct wl_registry *reg, uint32_t name,
                               const char *iface, uint32_t ver) {
    sol_window_t *win = (sol_window_t *)data;
    if (strcmp(iface, wl_compositor_interface.name) == 0) {
        uint32_t v = (ver < 4u) ? ver : 4u;
        win->compositor =
            (struct wl_compositor *)wl_registry_bind(reg, name, &wl_compositor_interface, v);
    } else if (strcmp(iface, wl_shm_interface.name) == 0) {
        win->shm = (struct wl_shm *)wl_registry_bind(reg, name, &wl_shm_interface, 1u);
    } else if (strcmp(iface, xdg_wm_base_interface.name) == 0) {
        win->xdg_wm = (struct xdg_wm_base *)wl_registry_bind(reg, name, &xdg_wm_base_interface, 1u);
        xdg_wm_base_add_listener(win->xdg_wm, &k_xdg_wm_listener, win);
    } else if (strcmp(iface, wl_seat_interface.name) == 0) {
        uint32_t v = (ver < 5u) ? ver : 5u;
        win->seat = (struct wl_seat *)wl_registry_bind(reg, name, &wl_seat_interface, v);
        wl_seat_add_listener(win->seat, &k_wl_seat_listener, win);
    } else if (strcmp(iface, wl_output_interface.name) == 0 && win->output == NULL) {
        uint32_t v = (ver < 2u) ? ver : 2u;
        win->output = (struct wl_output *)wl_registry_bind(reg, name, &wl_output_interface, v);
        if (v >= 2u) {
            wl_output_add_listener(win->output, &k_wl_out_listener, win);
        }
    }
}

static void sol__wl_reg_remove(void *data, struct wl_registry *reg, uint32_t name) {
    (void)data;
    (void)reg;
    (void)name;
}

static const struct wl_registry_listener k_wl_reg_listener = {
    .global = sol__wl_reg_global,
    .global_remove = sol__wl_reg_remove,
};

/* ============================================================================
 * Public Backend API
 * ============================================================================ */

sol_window_t *sol_window_create_ex(const sol_window_desc_t *desc) {
    sol_window_t *win;

    if (desc == NULL || desc->width <= 0 || desc->height <= 0) {
        return NULL;
    }

    win = (sol_window_t *)calloc(1u, sizeof(sol_window_t));
    if (win == NULL) {
        return NULL;
    }
    win->scale = 1;

    win->display = wl_display_connect(NULL);
    if (win->display == NULL) {
        free(win);
        return NULL;
    }

    win->registry = wl_display_get_registry(win->display);
    wl_registry_add_listener(win->registry, &k_wl_reg_listener, win);
    wl_display_roundtrip(win->display);

    if (win->compositor == NULL || win->shm == NULL || win->xdg_wm == NULL) {
        sol_window_destroy(win);
        return NULL;
    }

    win->wl_surf = wl_compositor_create_surface(win->compositor);
    win->xdg_surf = xdg_wm_base_get_xdg_surface(win->xdg_wm, win->wl_surf);
    win->xdg_top = xdg_surface_get_toplevel(win->xdg_surf);

    xdg_surface_add_listener(win->xdg_surf, &k_xdg_surf_listener, win);
    xdg_toplevel_add_listener(win->xdg_top, &k_xdg_top_listener, win);
    xdg_toplevel_set_title(win->xdg_top, (desc->title != NULL) ? desc->title : "SolsticeSFG");

    if ((desc->flags & SOL_WIN_MAXIMIZED) != 0u) {
        xdg_toplevel_set_maximized(win->xdg_top);
    }

    wl_surface_commit(win->wl_surf);
    wl_display_roundtrip(win->display);

    if (win->surface.pixels == NULL) {
        if (!sol__wl_resize_buffers(win, desc->width * win->scale, desc->height * win->scale)) {
            sol_window_destroy(win);
            return NULL;
        }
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
    sol__wl_destroy_shm_buf(&win->bufs[0]);
    sol__wl_destroy_shm_buf(&win->bufs[1]);
    free(win->fb_pixels);

    if (win->xdg_top != NULL) {
        xdg_toplevel_destroy(win->xdg_top);
    }
    if (win->xdg_surf != NULL) {
        xdg_surface_destroy(win->xdg_surf);
    }
    if (win->wl_surf != NULL) {
        wl_surface_destroy(win->wl_surf);
    }
    if (win->pointer != NULL) {
        wl_pointer_destroy(win->pointer);
    }
    if (win->keyboard != NULL) {
        wl_keyboard_destroy(win->keyboard);
    }
    if (win->output != NULL) {
        wl_output_destroy(win->output);
    }
    if (win->seat != NULL) {
        wl_seat_destroy(win->seat);
    }
    if (win->xdg_wm != NULL) {
        xdg_wm_base_destroy(win->xdg_wm);
    }
    if (win->shm != NULL) {
        wl_shm_destroy(win->shm);
    }
    if (win->compositor != NULL) {
        wl_compositor_destroy(win->compositor);
    }
    if (win->registry != NULL) {
        wl_registry_destroy(win->registry);
    }
    if (win->display != NULL) {
        wl_display_disconnect(win->display);
    }
    free(win);
}

void sol_window_set_title(sol_window_t *win, const char *title) {
    if (win != NULL && win->xdg_top != NULL && title != NULL) {
        xdg_toplevel_set_title(win->xdg_top, title);
        wl_display_flush(win->display);
    }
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
    if (win != NULL && win->xdg_top != NULL) {
        xdg_toplevel_set_minimized(win->xdg_top);
        wl_display_flush(win->display);
    }
}

void sol_window_maximize(sol_window_t *win) {
    if (win != NULL && win->xdg_top != NULL) {
        xdg_toplevel_set_maximized(win->xdg_top);
        wl_display_flush(win->display);
    }
}

void sol_window_restore(sol_window_t *win) {
    if (win != NULL && win->xdg_top != NULL) {
        xdg_toplevel_unset_maximized(win->xdg_top);
        wl_display_flush(win->display);
    }
}

void sol_window_set_fullscreen(sol_window_t *win, bool fullscreen) {
    if (win != NULL && win->xdg_top != NULL) {
        if (fullscreen) {
            xdg_toplevel_set_fullscreen(win->xdg_top, NULL);
        } else {
            xdg_toplevel_unset_fullscreen(win->xdg_top);
        }
        wl_display_flush(win->display);
    }
}

bool sol_window_is_fullscreen(const sol_window_t *win) {
    (void)win;
    return false;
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
    if (win != NULL) {
        win->cursor = cursor;
    }
}

int32_t sol_window_get_dpi_scale_pct(const sol_window_t *win) {
    return (win != NULL && win->scale > 0) ? (win->scale * 100) : 100;
}

bool sol_window_poll_event(sol_window_t *win, sol_event_t *out_ev) {
    if (win == NULL || win->display == NULL || out_ev == NULL) {
        return false;
    }

    wl_display_dispatch_pending(win->display);
    wl_display_flush(win->display);

    if (win->q_head == win->q_tail) {
        struct pollfd pfd;
        pfd.fd = wl_display_get_fd(win->display);
        pfd.events = POLLIN;
        pfd.revents = 0;

        if (wl_display_prepare_read(win->display) == 0) {
            if (poll(&pfd, 1, 0) > 0 && (pfd.revents & POLLIN) != 0) {
                wl_display_read_events(win->display);
            } else {
                wl_display_cancel_read(win->display);
            }
        }
        wl_display_dispatch_pending(win->display);
    }

    if (win->q_head == win->q_tail) {
        return false;
    }
    *out_ev = win->queue[win->q_head];
    win->q_head = (win->q_head + 1u) % SOL__WL_EV_CAP;
    return true;
}

sol_surface_t *sol_window_surface(sol_window_t *win) {
    return (win != NULL) ? &win->surface : NULL;
}

void sol_window_present_rect(sol_window_t *win, sol_rect_t dirty) {
    sol_wl_shm_buf_t *b = NULL;
    int32_t i;

    if (win == NULL || win->wl_surf == NULL || win->fb_pixels == NULL || !win->configured) {
        return;
    }

    for (i = 0; i < 2; ++i) {
        if (!win->bufs[i].busy && win->bufs[i].wl_buf != NULL) {
            b = &win->bufs[i];
            break;
        }
    }
    if (b == NULL) {
        b = &win->bufs[0];
    }

    memcpy(b->data, win->fb_pixels, b->size_bytes);
    b->busy = true;
    wl_surface_attach(win->wl_surf, b->wl_buf, 0, 0);
    wl_surface_damage_buffer(win->wl_surf, dirty.x, dirty.y, dirty.w, dirty.h);
    wl_surface_commit(win->wl_surf);
    wl_display_flush(win->display);
}

void sol_window_present(sol_window_t *win) {
    if (win != NULL) {
        sol_window_present_rect(win, SOL_RECT(0, 0, win->surface.width, win->surface.height));
    }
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
    n = (byte_len < SOL__WL_CLIP_CAP) ? byte_len : (SOL__WL_CLIP_CAP - 1u);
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
