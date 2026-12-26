/*
 * SolsticeSFG - Freestanding / Bare-Metal Raw Linear Framebuffer Backend (Phase 7.2)
 * Zero libc / zero OS dependencies. Compiles cleanly under -ffreestanding -nostdlib.
 * SPDX-License-Identifier: Zlib OR MIT
 */

#include "sol_backend.h"

#ifndef SOL_FREESTANDING
    #include <stdlib.h>
    #include <string.h>
#endif

#define SOL__RAW_EV_CAP 128
#define SOL__RAW_CLIP_CAP 512
static sol_window_t *g_raw_active_win = NULL;

struct sol_window {
    uint8_t *hw_fb;
    int32_t hw_pitch_bytes;
    sol_pixel_format_t hw_fmt;
    bool dither;

    sol_surface_t surface;
    sol_event_t queue[SOL__RAW_EV_CAP];
    uint32_t q_head;
    uint32_t q_tail;

    int32_t cursor_x;
    int32_t cursor_y;
    sol_cursor_t cursor;
    sol_paint_fn paint_cb;
    void *paint_user;

    char clipboard[SOL__RAW_CLIP_CAP];
    size_t clipboard_len;
    bool owns_storage;
};

static uint64_t (*g_raw_time_ns_fn)(void) = NULL;
static void (*g_raw_sleep_ms_fn)(uint32_t ms) = NULL;

void sol_raw_fb_set_timers(uint64_t (*time_ns_fn)(void), void (*sleep_ms_fn)(uint32_t)) {
    g_raw_time_ns_fn = time_ns_fn;
    g_raw_sleep_ms_fn = sleep_ms_fn;
}

size_t sol_raw_fb_storage_size(void) {
    return sizeof(struct sol_window);
}

sol_window_t *sol_raw_fb_attach(void *storage, size_t storage_size, void *hw_fb, int32_t width,
                                int32_t height, int32_t hw_pitch_bytes, sol_pixel_format_t hw_fmt,
                                uint32_t *back_pixels, bool dither) {
    sol_window_t *win;
    int32_t bpp;

    if (storage == NULL || storage_size < sizeof(struct sol_window) || hw_fb == NULL ||
        back_pixels == NULL || width <= 0 || height <= 0) {
        return NULL;
    }

    bpp = sol_format_bpp(hw_fmt);
    if (bpp <= 0 || hw_pitch_bytes < width * bpp) {
        return NULL;
    }

    win = (sol_window_t *)storage;
    sol__memset(win, 0, sizeof(*win));
    win->hw_fb = (uint8_t *)hw_fb;
    win->hw_pitch_bytes = hw_pitch_bytes;
    win->hw_fmt = hw_fmt;
    win->dither = dither;
    win->cursor_x = width / 2;
    win->cursor_y = height / 2;
    win->owns_storage = false;

    if (sol_surface_init(&win->surface, back_pixels, width, height, width) != SOL_OK) {
        return NULL;
    }
    g_raw_active_win = win;
    return win;
}

void sol_raw_fb_push_event(sol_window_t *win, const sol_event_t *ev) {
    uint32_t next_tail;
    if (win == NULL || ev == NULL) {
        return;
    }
    next_tail = (win->q_tail + 1u) % SOL__RAW_EV_CAP;
    if (next_tail == win->q_head) {
        return;
    }
    win->queue[win->q_tail] = *ev;
    win->q_tail = next_tail;
    if (ev->type == SOL_EVENT_MOUSE_MOVE || ev->type == SOL_EVENT_MOUSE_DOWN ||
        ev->type == SOL_EVENT_MOUSE_UP) {
        win->cursor_x = ev->x;
        win->cursor_y = ev->y;
    }
}

sol_window_t *sol_window_create(const char *title, int32_t width, int32_t height) {
    (void)title;
    (void)width;
    (void)height;
    /* Freestanding raw FB requires caller-provided hardware memory via sol_raw_fb_attach */
    return NULL;
}

sol_window_t *sol_window_create_ex(const sol_window_desc_t *desc) {
    (void)desc;
    return NULL;
}

void sol_window_destroy(sol_window_t *win) {
    if (win != NULL) {
        if (win == g_raw_active_win) {
            g_raw_active_win = NULL;
        }
#ifndef SOL_FREESTANDING
        if (win->owns_storage) {
            free(win);
        }
#endif
    }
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
    if (win == NULL) {
        return;
    }
    if (out_w != NULL) {
        *out_w = win->surface.width;
    }
    if (out_h != NULL) {
        *out_h = win->surface.height;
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
    (void)win;
    return 100;
}

bool sol_window_poll_event(sol_window_t *win, sol_event_t *out_ev) {
    if (win == NULL || out_ev == NULL || win->q_head == win->q_tail) {
        return false;
    }
    *out_ev = win->queue[win->q_head];
    win->q_head = (win->q_head + 1u) % SOL__RAW_EV_CAP;
    return true;
}

sol_surface_t *sol_window_surface(sol_window_t *win) {
    return (win != NULL) ? &win->surface : NULL;
}

void sol_window_present(sol_window_t *win) {
    if (win == NULL || win->hw_fb == NULL || win->surface.pixels == NULL) {
        return;
    }
    sol_present_to_buffer(win->hw_fb, win->hw_pitch_bytes, win->hw_fmt, &win->surface, win->dither);
}

void sol_window_present_rect(sol_window_t *win, sol_rect_t dirty) {
    sol_rect_t r;
    int32_t bpp;
    int32_t y;

    if (win == NULL || win->hw_fb == NULL || win->surface.pixels == NULL) {
        return;
    }
    r = sol_rect_intersect(SOL_RECT(0, 0, win->surface.width, win->surface.height), dirty);
    if (r.w <= 0 || r.h <= 0) {
        return;
    }

    bpp = sol_format_bpp(win->hw_fmt);
    for (y = r.y; y < r.y + r.h; ++y) {
        uint8_t *dst_row =
            win->hw_fb + (size_t)y * (size_t)win->hw_pitch_bytes + (size_t)r.x * (size_t)bpp;
        const uint32_t *src_row =
            win->surface.pixels + (size_t)y * (size_t)win->surface.stride + (size_t)r.x;
        if (win->dither) {
            sol_convert_row_dithered(dst_row, win->hw_fmt, src_row, r.w, y);
        } else {
            sol_convert_row(dst_row, win->hw_fmt, src_row, r.w);
        }
    }
}

size_t sol_window_get_clipboard(sol_window_t *win, char *dst, size_t dst_cap) {
    size_t n;
    if (win == NULL || dst == NULL || dst_cap == 0u) {
        return 0u;
    }
    n = (win->clipboard_len < dst_cap) ? win->clipboard_len : (dst_cap - 1u);
    if (n > 0u) {
        sol__memcpy(dst, win->clipboard, n);
    }
    dst[n] = '\0';
    return n;
}

void sol_window_set_clipboard(sol_window_t *win, const char *utf8, size_t byte_len) {
    size_t n;
    if (win == NULL || utf8 == NULL) {
        return;
    }
    n = (byte_len < SOL__RAW_CLIP_CAP) ? byte_len : (SOL__RAW_CLIP_CAP - 1u);
    if (n > 0u) {
        sol__memcpy(win->clipboard, utf8, n);
    }
    win->clipboard[n] = '\0';
    win->clipboard_len = n;
}

int32_t sol_backend_get_display_count(void) {
    return 1;
}

bool sol_backend_get_display_bounds(int32_t index, sol_rect_t *out_bounds,
                                    sol_rect_t *out_work_area) {
    sol_rect_t r;
    if (index != 0 || g_raw_active_win == NULL) {
        return false;
    }
    r = SOL_RECT(0, 0, g_raw_active_win->surface.width, g_raw_active_win->surface.height);
    if (out_bounds != NULL) {
        *out_bounds = r;
    }
    if (out_work_area != NULL) {
        *out_work_area = r;
    }
    return true;
}

bool sol_backend_get_cursor_screen_pos(int32_t *out_x, int32_t *out_y) {
    if (g_raw_active_win == NULL) {
        return false;
    }
    if (out_x != NULL) {
        *out_x = g_raw_active_win->cursor_x;
    }
    if (out_y != NULL) {
        *out_y = g_raw_active_win->cursor_y;
    }
    return true;
}

bool sol_backend_capture_screen(sol_surface_t *dst_surf, sol_rect_t screen_rect) {
    if (g_raw_active_win == NULL || dst_surf == NULL || dst_surf->pixels == NULL) {
        return false;
    }
    sol_blit_rect(dst_surf, 0, 0, &g_raw_active_win->surface, screen_rect, SOL_BLEND_NONE);
    return true;
}
uint64_t sol_time_ns(void) {
    return (g_raw_time_ns_fn != NULL) ? g_raw_time_ns_fn() : 0u;
}

uint64_t sol_time_ms(void) {
    return sol_time_ns() / 1000000ull;
}

void sol_sleep_ms(uint32_t ms) {
    if (g_raw_sleep_ms_fn != NULL) {
        g_raw_sleep_ms_fn(ms);
    }
}
