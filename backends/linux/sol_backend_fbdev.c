/*
 * SolsticeSFG - Linux / EquantOS Legacy /dev/fb0 + evdev Backend (Phase 7.3)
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

#include <linux/fb.h>
#include <sys/mman.h>

#include "sol_linux_evdev.h"

#define SOL__FB_CLIP_CAP 1024
static sol_window_t *g_fbdev_active_win = NULL;

struct sol_window {
    int fb_fd;
    uint8_t *fb_map;
    size_t fb_map_size;
    int32_t fb_pitch_bytes;
    sol_pixel_format_t hw_fmt;

    uint32_t *back_pixels;
    sol_surface_t surface;
    sol_evdev_ctx_t evdev;

    sol_cursor_t cursor;
    sol_paint_fn paint_cb;
    void *paint_user;
    char clipboard[SOL__FB_CLIP_CAP];
    size_t clipboard_len;
    bool fullscreen;
};

static sol_pixel_format_t sol__fb_detect_fmt(const struct fb_var_screeninfo *vinfo) {
    if (vinfo->bits_per_pixel == 16u) {
        return (vinfo->red.offset == 0u) ? SOL_FMT_BGR565 : SOL_FMT_RGB565;
    }
    if (vinfo->bits_per_pixel == 24u) {
        return (vinfo->red.offset == 0u) ? SOL_FMT_RGB888 : SOL_FMT_BGR888;
    }
    if (vinfo->red.offset == 16u && vinfo->blue.offset == 0u) {
        return SOL_FMT_XRGB8888;
    }
    if (vinfo->red.offset == 0u && vinfo->blue.offset == 16u) {
        return SOL_FMT_ABGR8888;
    }
    if (vinfo->red.offset == 8u && vinfo->blue.offset == 24u) {
        return SOL_FMT_BGRA8888;
    }
    return SOL_FMT_RGBA8888;
}

sol_window_t *sol_window_create_ex(const sol_window_desc_t *desc) {
    const char *dev_path;
    struct fb_var_screeninfo vinfo;
    struct fb_fix_screeninfo finfo;
    sol_window_t *win;
    int32_t w;
    int32_t h;
    size_t map_sz;
    (void)desc;

    dev_path = getenv("SOL_FBDEV");
    if (dev_path == NULL || dev_path[0] == '\0') {
        dev_path = "/dev/fb0";
    }

    win = (sol_window_t *)calloc(1u, sizeof(sol_window_t));
    if (win == NULL) {
        return NULL;
    }
    win->fb_fd = open(dev_path, O_RDWR | O_CLOEXEC);
    if (win->fb_fd < 0) {
        free(win);
        return NULL;
    }

    if (ioctl(win->fb_fd, FBIOGET_FSCREENINFO, &finfo) < 0 ||
        ioctl(win->fb_fd, FBIOGET_VSCREENINFO, &vinfo) < 0) {
        close(win->fb_fd);
        free(win);
        return NULL;
    }

    w = (int32_t)vinfo.xres;
    h = (int32_t)vinfo.yres;
    if (w <= 0 || h <= 0 || finfo.line_length == 0u) {
        close(win->fb_fd);
        free(win);
        return NULL;
    }

    win->fb_pitch_bytes = (int32_t)finfo.line_length;
    win->hw_fmt = sol__fb_detect_fmt(&vinfo);
    map_sz = (size_t)win->fb_pitch_bytes * (size_t)h;
    win->fb_map_size = (finfo.smem_len > map_sz) ? (size_t)finfo.smem_len : map_sz;

    win->fb_map =
        (uint8_t *)mmap(NULL, win->fb_map_size, PROT_READ | PROT_WRITE, MAP_SHARED, win->fb_fd, 0);
    if (win->fb_map == MAP_FAILED) {
        close(win->fb_fd);
        free(win);
        return NULL;
    }

    win->back_pixels = (uint32_t *)calloc((size_t)w * (size_t)h, sizeof(uint32_t));
    if (win->back_pixels == NULL ||
        sol_surface_init(&win->surface, win->back_pixels, w, h, w) != SOL_OK) {
        free(win->back_pixels);
        munmap(win->fb_map, win->fb_map_size);
        close(win->fb_fd);
        free(win);
        return NULL;
    }

    sol_evdev_init(&win->evdev, w, h);
    g_fbdev_active_win = win;
    return win;
}

sol_window_t *sol_window_create(const char *title, int32_t width, int32_t height) {
    sol_window_desc_t desc;
    memset(&desc, 0, sizeof(desc));
    desc.title = title;
    desc.width = width;
    desc.height = height;
    return sol_window_create_ex(&desc);
}

void sol_window_destroy(sol_window_t *win) {
    if (win == g_fbdev_active_win) {
        g_fbdev_active_win = NULL;
    }
    if (win == NULL) {
        return;
    }
    sol_evdev_shutdown(&win->evdev);
    free(win->back_pixels);
    if (win->fb_map != NULL && win->fb_map != MAP_FAILED) {
        munmap(win->fb_map, win->fb_map_size);
    }
    if (win->fb_fd >= 0) {
        close(win->fb_fd);
    }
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
    if (win == NULL || out_ev == NULL) {
        return false;
    }
    return sol_evdev_pop(&win->evdev, out_ev);
}

sol_surface_t *sol_window_surface(sol_window_t *win) {
    return (win != NULL) ? &win->surface : NULL;
}

void sol_window_present(sol_window_t *win) {
    bool dither;
    if (win == NULL || win->fb_map == NULL || win->surface.pixels == NULL) {
        return;
    }
    dither = (win->hw_fmt == SOL_FMT_RGB565 || win->hw_fmt == SOL_FMT_BGR565);
    sol_present_to_buffer(win->fb_map, win->fb_pitch_bytes, win->hw_fmt, &win->surface, dither);
}

void sol_window_present_rect(sol_window_t *win, sol_rect_t dirty) {
    sol_rect_t r;
    int32_t bpp;
    int32_t y;
    bool dither;

    if (win == NULL || win->fb_map == NULL || win->surface.pixels == NULL) {
        return;
    }
    r = sol_rect_intersect(SOL_RECT(0, 0, win->surface.width, win->surface.height), dirty);
    if (r.w <= 0 || r.h <= 0) {
        return;
    }

    bpp = sol_format_bpp(win->hw_fmt);
    dither = (win->hw_fmt == SOL_FMT_RGB565 || win->hw_fmt == SOL_FMT_BGR565);
    for (y = r.y; y < r.y + r.h; ++y) {
        uint8_t *dst_row =
            win->fb_map + (size_t)y * (size_t)win->fb_pitch_bytes + (size_t)r.x * (size_t)bpp;
        const uint32_t *src_row =
            win->surface.pixels + (size_t)y * (size_t)win->surface.stride + (size_t)r.x;
        if (dither) {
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
    n = (byte_len < SOL__FB_CLIP_CAP) ? byte_len : (SOL__FB_CLIP_CAP - 1u);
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
    sol_rect_t r;
    if (index != 0 || g_fbdev_active_win == NULL) {
        return false;
    }
    r = SOL_RECT(0, 0, g_fbdev_active_win->surface.width, g_fbdev_active_win->surface.height);
    if (out_bounds != NULL) {
        *out_bounds = r;
    }
    if (out_work_area != NULL) {
        *out_work_area = r;
    }
    return true;
}

bool sol_backend_get_cursor_screen_pos(int32_t *out_x, int32_t *out_y) {
    if (g_fbdev_active_win == NULL) {
        return false;
    }
    if (out_x != NULL) {
        *out_x = g_fbdev_active_win->evdev.mouse_x;
    }
    if (out_y != NULL) {
        *out_y = g_fbdev_active_win->evdev.mouse_y;
    }
    return true;
}

bool sol_backend_capture_screen(sol_surface_t *dst_surf, sol_rect_t screen_rect) {
    if (g_fbdev_active_win == NULL || dst_surf == NULL || dst_surf->pixels == NULL) {
        return false;
    }
    sol_blit_rect(dst_surf, 0, 0, &g_fbdev_active_win->surface, screen_rect, SOL_BLEND_NONE);
    return true;
}

uint64_t sol_time_ns(void) {
    return sol_posix_time_ns();
}

uint64_t sol_time_ms(void) {
    return sol_posix_time_ns() / 1000000ull;
}

void sol_sleep_ms(uint32_t ms) {
    sol_posix_sleep_ms(ms);
}
