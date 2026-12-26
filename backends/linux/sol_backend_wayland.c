/*
 * SolsticeSFG - Linux / FreeBSD Wayland Backend (Phase 11.1 DE-Ready)
 * Triple-buffered wl_shm, wl_surface.frame throttling, dynamic XKB via dlopen,
 * and wl_data_device_manager clipboard support.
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

#include <dlfcn.h>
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
#include "sol_backend_wayland.h"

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

/* Dynamic xkbcommon function pointers */
typedef struct xkb_context *(*sol_pfn_xkb_context_new)(int);
typedef void (*sol_pfn_xkb_context_unref)(struct xkb_context *);
typedef struct xkb_keymap *(*sol_pfn_xkb_keymap_new_from_string)(struct xkb_context *, const char *,
                                                                 int, int);
typedef void (*sol_pfn_xkb_keymap_unref)(struct xkb_keymap *);
typedef struct xkb_state *(*sol_pfn_xkb_state_new)(struct xkb_keymap *);
typedef void (*sol_pfn_xkb_state_unref)(struct xkb_state *);
typedef uint32_t (*sol_pfn_xkb_state_key_get_one_sym)(struct xkb_state *, uint32_t);
typedef int (*sol_pfn_xkb_state_key_get_utf8)(struct xkb_state *, uint32_t, char *, size_t);
typedef int (*sol_pfn_xkb_state_update_mask)(struct xkb_state *, uint32_t, uint32_t, uint32_t,
                                             uint32_t, uint32_t, uint32_t);
struct wl_cursor_image {
    uint32_t width;
    uint32_t height;
    uint32_t hotspot_x;
    uint32_t hotspot_y;
    uint32_t delay;
};

struct wl_cursor {
    unsigned int image_count;
    struct wl_cursor_image **images;
    char *name;
};

typedef struct wl_cursor_theme *(*sol_pfn_wl_cursor_theme_load)(const char *, int, struct wl_shm *);
typedef struct wl_cursor *(*sol_pfn_wl_cursor_theme_get_cursor)(struct wl_cursor_theme *,
                                                                const char *);
typedef struct wl_buffer *(*sol_pfn_wl_cursor_image_get_buffer)(struct wl_cursor_image *);
typedef void (*sol_pfn_wl_cursor_theme_destroy)(struct wl_cursor_theme *);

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
    struct wl_data_device_manager *data_device_manager;
    struct wl_data_device *data_device;
    struct wl_data_source *data_source;
    struct wl_data_offer *data_offer;

    struct wl_surface *wl_surf;
    struct xdg_surface *xdg_surf;
    struct xdg_toplevel *xdg_top;
    struct wl_callback *frame_cb;

    sol_wl_shm_buf_t bufs[3];
    uint32_t *fb_pixels;
    sol_surface_t surface;

    int32_t pending_w;
    int32_t pending_h;
    bool need_resize;
    bool configured;
    bool frame_busy;
    bool fullscreen;
    int32_t scale;

    int32_t mouse_x;
    int32_t mouse_y;
    uint32_t mods;
    bool caps_lock;

    /* xkb state */
    void *xkb_lib;
    struct xkb_context *xkb_ctx;
    struct xkb_keymap *xkb_map;
    struct xkb_state *xkb_st;
    sol_pfn_xkb_context_new xkb_context_new;
    sol_pfn_xkb_context_unref xkb_context_unref;
    sol_pfn_xkb_keymap_new_from_string xkb_keymap_new_from_string;
    sol_pfn_xkb_keymap_unref xkb_keymap_unref;
    sol_pfn_xkb_state_new xkb_state_new;
    sol_pfn_xkb_state_unref xkb_state_unref;
    sol_pfn_xkb_state_key_get_one_sym xkb_state_key_get_one_sym;
    sol_pfn_xkb_state_key_get_utf8 xkb_state_key_get_utf8;
    sol_pfn_xkb_state_update_mask xkb_state_update_mask;

    sol_event_t queue[SOL__WL_EV_CAP];
    uint32_t q_head;
    uint32_t q_tail;

    char clipboard[SOL__WL_CLIP_CAP];
    size_t clipboard_len;

    sol_cursor_t cursor;
    sol_paint_fn paint_cb;
    void *paint_user;
    int32_t output_x;
    int32_t output_y;
    int32_t output_w;
    int32_t output_h;

    /* Wayland Cursor */
    void *cursor_lib;
    struct wl_cursor_theme *cursor_theme;
    struct wl_surface *cursor_surf;
    uint32_t pointer_enter_serial;
    sol_pfn_wl_cursor_theme_load cursor_theme_load;
    sol_pfn_wl_cursor_theme_get_cursor cursor_theme_get_cursor;
    sol_pfn_wl_cursor_image_get_buffer cursor_image_get_buffer;
    sol_pfn_wl_cursor_theme_destroy cursor_theme_destroy;
};

static void sol__wl_push(sol_window_t *win, const sol_event_t *ev) {
    uint32_t nxt = (win->q_tail + 1u) % SOL__WL_EV_CAP;
    if (nxt == win->q_head) {
        return;
    }
    win->queue[win->q_tail] = *ev;
    win->q_tail = nxt;
}

static void sol__wl_frame_done(void *data, struct wl_callback *cb, uint32_t time) {
    sol_window_t *win = (sol_window_t *)data;
    (void)time;
    if (cb != NULL) {
        wl_callback_destroy(cb);
    }
    if (win != NULL) {
        win->frame_cb = NULL;
        win->frame_busy = false;
    }
}

static const struct wl_callback_listener k_wl_frame_listener = {
    .done = sol__wl_frame_done,
};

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
        !sol__wl_create_shm_buf(win->shm, &win->bufs[1], w, h) ||
        !sol__wl_create_shm_buf(win->shm, &win->bufs[2], w, h)) {
        free(new_px);
        return false;
    }
    free(win->fb_pixels);
    win->fb_pixels = new_px;
    sol_surface_init(&win->surface, win->fb_pixels, w, h, w);
    return true;
}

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
    uint32_t *s;
    (void)top;
    win->fullscreen = false;
    wl_array_for_each(s, states) {
        if (*s == XDG_TOPLEVEL_STATE_FULLSCREEN) {
            win->fullscreen = true;
        }
    }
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
    win->pointer_enter_serial = serial;
    sol__wl_update_cursor(win);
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

static void sol__wl_init_xkb(sol_window_t *win) {
    win->xkb_lib = dlopen("libxkbcommon.so.0", RTLD_LAZY);
    if (win->xkb_lib == NULL) {
        return;
    }
    win->xkb_context_new = (sol_pfn_xkb_context_new)dlsym(win->xkb_lib, "xkb_context_new");
    win->xkb_context_unref = (sol_pfn_xkb_context_unref)dlsym(win->xkb_lib, "xkb_context_unref");
    win->xkb_keymap_new_from_string =
        (sol_pfn_xkb_keymap_new_from_string)dlsym(win->xkb_lib, "xkb_keymap_new_from_string");
    win->xkb_keymap_unref = (sol_pfn_xkb_keymap_unref)dlsym(win->xkb_lib, "xkb_keymap_unref");
    win->xkb_state_new = (sol_pfn_xkb_state_new)dlsym(win->xkb_lib, "xkb_state_new");
    win->xkb_state_unref = (sol_pfn_xkb_state_unref)dlsym(win->xkb_lib, "xkb_state_unref");
    win->xkb_state_key_get_one_sym =
        (sol_pfn_xkb_state_key_get_one_sym)dlsym(win->xkb_lib, "xkb_state_key_get_one_sym");
    win->xkb_state_key_get_utf8 =
        (sol_pfn_xkb_state_key_get_utf8)dlsym(win->xkb_lib, "xkb_state_key_get_utf8");
    win->xkb_state_update_mask =
        (sol_pfn_xkb_state_update_mask)dlsym(win->xkb_lib, "xkb_state_update_mask");

    if (win->xkb_context_new != NULL) {
        win->xkb_ctx = win->xkb_context_new(0);
    }
}

static void sol__wl_kb_keymap(void *data, struct wl_keyboard *kb, uint32_t fmt, int32_t fd,
                              uint32_t sz) {
    sol_window_t *win = (sol_window_t *)data;
    (void)kb;
    if (fmt == 1 && fd >= 0 && win->xkb_ctx != NULL && win->xkb_keymap_new_from_string != NULL) {
        char *map_str = (char *)mmap(NULL, sz, PROT_READ, MAP_SHARED, fd, 0);
        if (map_str != MAP_FAILED) {
            if (win->xkb_st != NULL) {
                win->xkb_state_unref(win->xkb_st);
            }
            if (win->xkb_map != NULL) {
                win->xkb_keymap_unref(win->xkb_map);
            }
            win->xkb_map = win->xkb_keymap_new_from_string(win->xkb_ctx, map_str, 1, 0);
            if (win->xkb_map != NULL && win->xkb_state_new != NULL) {
                win->xkb_st = win->xkb_state_new(win->xkb_map);
            }
            munmap(map_str, sz);
        }
    }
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
    sol_event_t ev;
    uint32_t xkb_kc = key + 8u;
    char utf8[16] = {0};
    int utf8_len = 0;
    (void)kb;
    (void)serial;
    (void)time_ms;

    memset(&ev, 0, sizeof(ev));
    ev.type = (state == WL_KEYBOARD_KEY_STATE_PRESSED) ? SOL_EVENT_KEY_DOWN : SOL_EVENT_KEY_UP;
    ev.keycode = key;
    ev.mods = win->mods;

    if (win->xkb_st != NULL && win->xkb_state_key_get_utf8 != NULL) {
        utf8_len = win->xkb_state_key_get_utf8(win->xkb_st, xkb_kc, utf8, sizeof(utf8));
    }

    if (key == KEY_BACKSPACE) {
        ev.key = SOL_KEY_BACKSPACE;
    } else if (key == KEY_DELETE) {
        ev.key = SOL_KEY_DELETE;
    } else if (key == KEY_ENTER || key == KEY_KPENTER) {
        ev.key = SOL_KEY_ENTER;
    } else if (key == KEY_TAB) {
        ev.key = SOL_KEY_TAB;
    } else if (key == KEY_ESC) {
        ev.key = SOL_KEY_ESCAPE;
    } else if (key == KEY_LEFT) {
        ev.key = SOL_KEY_LEFT;
    } else if (key == KEY_RIGHT) {
        ev.key = SOL_KEY_RIGHT;
    } else if (key == KEY_UP) {
        ev.key = SOL_KEY_UP;
    } else if (key == KEY_DOWN) {
        ev.key = SOL_KEY_DOWN;
    } else if (utf8_len == 1 && (unsigned char)utf8[0] >= 32u && (unsigned char)utf8[0] < 127u) {
        char c = utf8[0];
        if (c >= 'a' && c <= 'z') {
            c = (char)('A' + (c - 'a'));
        }
        ev.key = (sol_key_t)c;
    } else {
        ev.key = SOL_KEY_NONE;
    }

    sol__wl_push(win, &ev);

    if (state == WL_KEYBOARD_KEY_STATE_PRESSED && utf8_len > 0 &&
        (win->mods & SOL_MOD_CTRL) == 0u) {
        sol_event_t tev;
        memset(&tev, 0, sizeof(tev));
        tev.type = SOL_EVENT_TEXT_INPUT;
        if (utf8_len > (int)sizeof(tev.text_utf8)) {
            utf8_len = (int)sizeof(tev.text_utf8);
        }
        memcpy(tev.text_utf8, utf8, (size_t)utf8_len);
        tev.text_len = (uint8_t)utf8_len;
        sol__wl_push(win, &tev);
    }
}

static void sol__wl_kb_mods(void *data, struct wl_keyboard *kb, uint32_t serial, uint32_t depressed,
                            uint32_t latched, uint32_t locked, uint32_t group) {
    sol_window_t *win = (sol_window_t *)data;
    (void)kb;
    (void)serial;
    if (win->xkb_st != NULL && win->xkb_state_update_mask != NULL) {
        win->xkb_state_update_mask(win->xkb_st, depressed, latched, locked, 0, 0, group);
    }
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
    .scale = sol__wl_out_scale,
};

static void sol__wl_data_source_send(void *data, struct wl_data_source *src, const char *mime,
                                     int32_t fd) {
    sol_window_t *win = (sol_window_t *)data;
    (void)src;
    (void)mime;
    if (fd >= 0) {
        if (win != NULL && win->clipboard_len > 0u) {
            ssize_t ret = write(fd, win->clipboard, win->clipboard_len);
            (void)ret;
        }
        close(fd);
    }
}

static void sol__wl_data_source_cancelled(void *data, struct wl_data_source *src) {
    sol_window_t *win = (sol_window_t *)data;
    if (src != NULL) {
        wl_data_source_destroy(src);
    }
    if (win != NULL && win->data_source == src) {
        win->data_source = NULL;
    }
}

static const struct wl_data_source_listener k_data_source_listener = {
    .target = NULL,
    .send = sol__wl_data_source_send,
    .cancelled = sol__wl_data_source_cancelled,
};

static void sol__wl_data_offer_offer(void *data, struct wl_data_offer *offer, const char *mime) {
    (void)data;
    (void)offer;
    (void)mime;
}

static const struct wl_data_offer_listener k_data_offer_listener = {
    .offer = sol__wl_data_offer_offer,
};

static void sol__wl_data_device_data_offer(void *data, struct wl_data_device *dev,
                                           struct wl_data_offer *offer) {
    (void)data;
    (void)dev;
    wl_data_offer_add_listener(offer, &k_data_offer_listener, NULL);
}

static void sol__wl_data_device_selection(void *data, struct wl_data_device *dev,
                                          struct wl_data_offer *offer) {
    sol_window_t *win = (sol_window_t *)data;
    (void)dev;
    if (win->data_offer != NULL) {
        wl_data_offer_destroy(win->data_offer);
    }
    win->data_offer = offer;
}

static const struct wl_data_device_listener k_data_device_listener = {
    .data_offer = sol__wl_data_device_data_offer,
    .enter = NULL,
    .leave = NULL,
    .motion = NULL,
    .drop = NULL,
    .selection = sol__wl_data_device_selection,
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
    } else if (strcmp(iface, wl_data_device_manager_interface.name) == 0) {
        win->data_device_manager = (struct wl_data_device_manager *)wl_registry_bind(
            reg, name, &wl_data_device_manager_interface, 1u);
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

    sol__wl_init_xkb(win);
    sol__wl_init_cursor(win);

    win->registry = wl_display_get_registry(win->display);
    wl_registry_add_listener(win->registry, &k_wl_reg_listener, win);
    wl_display_roundtrip(win->display);

    if (win->compositor == NULL || win->shm == NULL || win->xdg_wm == NULL) {
        sol_window_destroy(win);
        return NULL;
    }

    if (win->data_device_manager != NULL && win->seat != NULL) {
        win->data_device =
            wl_data_device_manager_get_data_device(win->data_device_manager, win->seat);
        wl_data_device_add_listener(win->data_device, &k_data_device_listener, win);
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
    if (win->frame_cb != NULL) {
        wl_callback_destroy(win->frame_cb);
    }
    sol__wl_destroy_shm_buf(&win->bufs[0]);
    sol__wl_destroy_shm_buf(&win->bufs[1]);
    sol__wl_destroy_shm_buf(&win->bufs[2]);
    free(win->fb_pixels);

    if (win->data_source != NULL) {
        wl_data_source_destroy(win->data_source);
    }
    if (win->data_offer != NULL) {
        wl_data_offer_destroy(win->data_offer);
    }
    if (win->data_device != NULL) {
        wl_data_device_destroy(win->data_device);
    }
    if (win->data_device_manager != NULL) {
        wl_data_device_manager_destroy(win->data_device_manager);
    }

    if (win->xkb_st != NULL && win->xkb_state_unref != NULL) {
        win->xkb_state_unref(win->xkb_st);
    }
    if (win->xkb_map != NULL && win->xkb_keymap_unref != NULL) {
        win->xkb_keymap_unref(win->xkb_map);
    }
    if (win->xkb_ctx != NULL && win->xkb_context_unref != NULL) {
        win->xkb_context_unref(win->xkb_ctx);
    }
    if (win->xkb_lib != NULL) {
        dlclose(win->xkb_lib);
    }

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
    if (win->cursor_surf != NULL) {
        wl_surface_destroy(win->cursor_surf);
    }
    if (win->cursor_theme != NULL && win->cursor_theme_destroy != NULL) {
        win->cursor_theme_destroy(win->cursor_theme);
    }
    if (win->cursor_lib != NULL) {
        dlclose(win->cursor_lib);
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
        win->fullscreen = fullscreen;
        if (fullscreen) {
            xdg_toplevel_set_fullscreen(win->xdg_top, NULL);
        } else {
            xdg_toplevel_unset_fullscreen(win->xdg_top);
        }
        wl_display_flush(win->display);
    }
}

bool sol_window_is_fullscreen(const sol_window_t *win) {
    return (win != NULL) ? win->fullscreen : false;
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
    if (win == NULL || win->cursor == cursor) {
        return;
    }
    win->cursor = cursor;
    sol__wl_update_cursor(win);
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

    /* Wait for free buffer in triple-buffer chain to guarantee zero tearing */
    for (i = 0; i < 3; ++i) {
        if (!win->bufs[i].busy && win->bufs[i].wl_buf != NULL) {
            b = &win->bufs[i];
            break;
        }
    }
    if (b == NULL) {
        while (b == NULL) {
            wl_display_roundtrip(win->display);
            for (i = 0; i < 3; ++i) {
                if (!win->bufs[i].busy && win->bufs[i].wl_buf != NULL) {
                    b = &win->bufs[i];
                    break;
                }
            }
        }
    }

    memcpy(b->data, win->fb_pixels, b->size_bytes);
    b->busy = true;

    if (!win->frame_busy) {
        win->frame_busy = true;
        win->frame_cb = wl_surface_frame(win->wl_surf);
        wl_callback_add_listener(win->frame_cb, &k_wl_frame_listener, win);
    }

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
    int fds[2];
    ssize_t rd;
    if (win == NULL || dst == NULL || dst_cap == 0u) {
        return 0u;
    }
    dst[0] = '\0';
    if (win->data_offer == NULL) {
        size_t n = (win->clipboard_len < dst_cap) ? win->clipboard_len : (dst_cap - 1u);
        if (n > 0u) {
            memcpy(dst, win->clipboard, n);
        }
        dst[n] = '\0';
        return n;
    }
    if (pipe2(fds, O_CLOEXEC) < 0) {
        return 0u;
    }
    wl_data_offer_receive(win->data_offer, "text/plain;charset=utf-8", fds[1]);
    close(fds[1]);
    wl_display_roundtrip(win->display);

    rd = read(fds[0], dst, dst_cap - 1u);
    close(fds[0]);
    if (rd > 0) {
        dst[rd] = '\0';
        return (size_t)rd;
    }
    return 0u;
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

    if (win->data_device_manager != NULL && win->data_device != NULL) {
        if (win->data_source != NULL) {
            wl_data_source_destroy(win->data_source);
        }
        win->data_source = wl_data_device_manager_create_data_source(win->data_device_manager);
        wl_data_source_add_listener(win->data_source, &k_data_source_listener, win);
        wl_data_source_offer(win->data_source, "text/plain;charset=utf-8");
        wl_data_source_offer(win->data_source, "UTF8_STRING");
        wl_data_device_set_selection(win->data_device, win->data_source, 0u);
        wl_display_flush(win->display);
    }
}

int32_t sol_backend_get_display_count(void) {
    return 1;
}

bool sol_backend_get_display_bounds(int32_t index, sol_rect_t *out_bounds,
                                    sol_rect_t *out_work_area) {
    sol_rect_t r;
    (void)index;
    r = SOL_RECT(0, 0, 1920, 1080);
    if (out_bounds != NULL) {
        *out_bounds = r;
    }
    if (out_work_area != NULL) {
        *out_work_area = r;
    }
    return true;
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

struct wl_display *sol_wayland_get_display(const sol_window_t *win) {
    return (win != NULL) ? win->display : NULL;
}

struct wl_surface *sol_wayland_get_surface(const sol_window_t *win) {
    return (win != NULL) ? win->wl_surf : NULL;
}

static void sol__wl_init_cursor(sol_window_t *win) {
    win->cursor_lib = dlopen("libwayland-cursor.so.0", RTLD_LAZY);
    if (win->cursor_lib == NULL) {
        return;
    }
    win->cursor_theme_load =
        (sol_pfn_wl_cursor_theme_load)dlsym(win->cursor_lib, "wl_cursor_theme_load");
    win->cursor_theme_get_cursor =
        (sol_pfn_wl_cursor_theme_get_cursor)dlsym(win->cursor_lib, "wl_cursor_theme_get_cursor");
    win->cursor_image_get_buffer =
        (sol_pfn_wl_cursor_image_get_buffer)dlsym(win->cursor_lib, "wl_cursor_image_get_buffer");
    win->cursor_theme_destroy =
        (sol_pfn_wl_cursor_theme_destroy)dlsym(win->cursor_lib, "wl_cursor_theme_destroy");

    if (win->cursor_theme_load != NULL && win->compositor != NULL && win->shm != NULL) {
        win->cursor_surf = wl_compositor_create_surface(win->compositor);
        win->cursor_theme = win->cursor_theme_load(NULL, 24 * win->scale, win->shm);
    }
}

static void sol__wl_update_cursor(sol_window_t *win) {
    const char *names[2] = {NULL, NULL};
    struct wl_cursor *cur = NULL;
    struct wl_cursor_image *img;
    struct wl_buffer *cbuf;

    if (win == NULL || win->pointer == NULL) {
        return;
    }
    if (win->cursor == SOL_CURSOR_HIDDEN) {
        wl_pointer_set_cursor(win->pointer, win->pointer_enter_serial, NULL, 0, 0);
        return;
    }
    if (win->cursor_theme == NULL || win->cursor_surf == NULL ||
        win->cursor_theme_get_cursor == NULL || win->cursor_image_get_buffer == NULL) {
        return;
    }

    switch (win->cursor) {
    case SOL_CURSOR_IBEAM:
        names[0] = "text";
        names[1] = "xterm";
        break;
    case SOL_CURSOR_HAND:
        names[0] = "pointer";
        names[1] = "hand2";
        break;
    case SOL_CURSOR_CROSSHAIR:
        names[0] = "crosshair";
        break;
    case SOL_CURSOR_RESIZE_NS:
        names[0] = "ns-resize";
        names[1] = "v_double_arrow";
        break;
    case SOL_CURSOR_RESIZE_EW:
        names[0] = "ew-resize";
        names[1] = "h_double_arrow";
        break;
    case SOL_CURSOR_RESIZE_NWSE:
        names[0] = "nwse-resize";
        break;
    case SOL_CURSOR_RESIZE_NESW:
        names[0] = "nesw-resize";
        break;
    case SOL_CURSOR_MOVE:
        names[0] = "move";
        names[1] = "fleur";
        break;
    default:
        names[0] = "default";
        names[1] = "left_ptr";
        break;
    }

    if (names[0] != NULL) {
        cur = win->cursor_theme_get_cursor(win->cursor_theme, names[0]);
    }
    if (cur == NULL && names[1] != NULL) {
        cur = win->cursor_theme_get_cursor(win->cursor_theme, names[1]);
    }
    if (cur == NULL || cur->image_count == 0u || cur->images == NULL) {
        return;
    }

    img = cur->images[0];
    cbuf = win->cursor_image_get_buffer(img);
    if (cbuf == NULL) {
        return;
    }

    wl_pointer_set_cursor(win->pointer, win->pointer_enter_serial, win->cursor_surf,
                          (int32_t)img->hotspot_x, (int32_t)img->hotspot_y);
    wl_surface_attach(win->cursor_surf, cbuf, 0, 0);
    wl_surface_damage_buffer(win->cursor_surf, 0, 0, (int32_t)img->width, (int32_t)img->height);
    wl_surface_commit(win->cursor_surf);
}

static void sol__wl_out_geom(void *data, struct wl_output *o, int32_t x, int32_t y, int32_t pw,
                             int32_t ph, int32_t sub, const char *mk, const char *md, int32_t tr) {
    sol_window_t *win = (sol_window_t *)data;
    (void)o;
    (void)pw;
    (void)ph;
    (void)sub;
    (void)mk;
    (void)md;
    (void)tr;
    if (win != NULL) {
        win->output_x = x;
        win->output_y = y;
    }
}

static void sol__wl_out_mode(void *data, struct wl_output *o, uint32_t fl, int32_t w, int32_t h,
                             int32_t ref) {
    sol_window_t *win = (sol_window_t *)data;
    (void)o;
    (void)ref;
    if (win != NULL && (fl & WL_OUTPUT_MODE_CURRENT) != 0u) {
        win->output_w = w;
        win->output_h = h;
    }
}
