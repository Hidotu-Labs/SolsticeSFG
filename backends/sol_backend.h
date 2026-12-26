/*
 * SolsticeSFG - Cross-OS Platform Backend Interface (Phase 7.1 & 7.4)
 * SPDX-License-Identifier: Zlib OR MIT
 */

#ifndef SOL_BACKEND_H
#define SOL_BACKEND_H

#include "solsticesfg.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SOL_WINDOW_POS_DEFAULT ((int32_t)0x7FFFFFFF)
#define SOL_WINDOW_POS_CENTERED ((int32_t)0x7FFFFFFE)

typedef enum sol_event_type {
    SOL_EVENT_NONE = 0,
    SOL_EVENT_QUIT,
    SOL_EVENT_RESIZE,
    SOL_EVENT_MOUSE_MOVE,
    SOL_EVENT_MOUSE_DOWN,
    SOL_EVENT_MOUSE_UP,
    SOL_EVENT_MOUSE_WHEEL,
    SOL_EVENT_KEY_DOWN,
    SOL_EVENT_KEY_UP,
    SOL_EVENT_TEXT_INPUT,
    SOL_EVENT_FOCUS,
    SOL_EVENT_DPI_CHANGE,
    SOL_EVENT_DROP_FILE,
    SOL_EVENT_HOTKEY
} sol_event_type_t;

typedef enum sol_mouse_btn {
    SOL_MOUSE_NONE = 0,
    SOL_MOUSE_LEFT = 1,
    SOL_MOUSE_RIGHT = 2,
    SOL_MOUSE_MIDDLE = 3
} sol_mouse_btn_t;

typedef enum sol_cursor {
    SOL_CURSOR_ARROW = 0,
    SOL_CURSOR_IBEAM,
    SOL_CURSOR_HAND,
    SOL_CURSOR_CROSSHAIR,
    SOL_CURSOR_RESIZE_NS,
    SOL_CURSOR_RESIZE_EW,
    SOL_CURSOR_RESIZE_NWSE,
    SOL_CURSOR_RESIZE_NESW,
    SOL_CURSOR_MOVE,
    SOL_CURSOR_HIDDEN
} sol_cursor_t;

enum sol_window_flags {
    SOL_WIN_RESIZABLE = 1u << 0,
    SOL_WIN_BORDERLESS = 1u << 1,
    SOL_WIN_TRANSPARENT = 1u << 2, /* Per-pixel alpha (WS_EX_LAYERED on Windows) */
    SOL_WIN_TOPMOST = 1u << 3,
    SOL_WIN_TOOLWINDOW = 1u << 4, /* Hidden from Alt+Tab & taskbar (for widgets/docks) */
    SOL_WIN_MAXIMIZED = 1u << 5,
    SOL_WIN_CLICK_THROUGH = 1u << 6
};

typedef struct sol_window_desc {
    const char *title;
    int32_t x;
    int32_t y;
    int32_t width;
    int32_t height;
    uint32_t flags;
} sol_window_desc_t;

typedef struct sol_event {
    sol_event_type_t type;
    int32_t x;
    int32_t y;
    int32_t wheel_delta; /* +1 up, -1 down */
    sol_mouse_btn_t button;
    int32_t width;
    int32_t height;
    uint32_t keycode; /* Raw ASCII / OS keycode */
    sol_key_t key;    /* Normalized Solstice key */
    uint32_t mods;    /* SOL_MOD_SHIFT | SOL_MOD_CTRL | SOL_MOD_ALT */
    char text_utf8[8];
    uint8_t text_len;
    bool focused;        /* SOL_EVENT_FOCUS */
    int32_t dpi_pct;     /* SOL_EVENT_DPI_CHANGE (100 = 1.0x, 150 = 1.5x) */
    int32_t hotkey_id;   /* SOL_EVENT_HOTKEY */
    char drop_path[512]; /* SOL_EVENT_DROP_FILE (UTF-8 path) */
} sol_event_t;

typedef struct sol_window sol_window_t;
typedef void (*sol_paint_fn)(sol_window_t *win, void *user_data);

/* Window Creation & Lifecycle */
sol_window_t *sol_window_create(const char *title, int32_t width, int32_t height);
sol_window_t *sol_window_create_ex(const sol_window_desc_t *desc);
void sol_window_destroy(sol_window_t *win);
void sol_window_set_title(sol_window_t *win, const char *title);
void sol_window_set_paint_cb(sol_window_t *win, sol_paint_fn cb, void *user_data);

/* Window Properties & Control */
void sol_window_set_pos(sol_window_t *win, int32_t x, int32_t y);
void sol_window_get_pos(const sol_window_t *win, int32_t *out_x, int32_t *out_y);
void sol_window_set_size(sol_window_t *win, int32_t width, int32_t height);
void sol_window_get_size(const sol_window_t *win, int32_t *out_w, int32_t *out_h);
void sol_window_show(sol_window_t *win);
void sol_window_hide(sol_window_t *win);
void sol_window_focus(sol_window_t *win);
void sol_window_minimize(sol_window_t *win);
void sol_window_maximize(sol_window_t *win);
void sol_window_restore(sol_window_t *win);
void sol_window_set_fullscreen(sol_window_t *win, bool fullscreen);
bool sol_window_is_fullscreen(const sol_window_t *win);
void sol_window_set_topmost(sol_window_t *win, bool topmost);
void sol_window_set_click_through(sol_window_t *win, bool click_through);
void sol_window_set_opacity(sol_window_t *win, uint8_t alpha);
void sol_window_set_cursor(sol_window_t *win, sol_cursor_t cursor);
int32_t sol_window_get_dpi_scale_pct(const sol_window_t *win);

/* Events, Surface & Presentation */
bool sol_window_poll_event(sol_window_t *win, sol_event_t *out_ev);
sol_surface_t *sol_window_surface(sol_window_t *win);
void sol_window_present(sol_window_t *win);
void sol_window_present_rect(sol_window_t *win, sol_rect_t dirty);

/* Clipboard */
size_t sol_window_get_clipboard(sol_window_t *win, char *dst, size_t dst_cap);
void sol_window_set_clipboard(sol_window_t *win, const char *utf8, size_t byte_len);

/* Displays, Desktop Capture & High-Res Timing */
int32_t sol_backend_get_display_count(void);
bool sol_backend_get_display_bounds(int32_t index, sol_rect_t *out_bounds,
                                    sol_rect_t *out_work_area);
bool sol_backend_get_cursor_screen_pos(int32_t *out_x, int32_t *out_y);
bool sol_backend_capture_screen(sol_surface_t *dst_surf, sol_rect_t screen_rect);

uint64_t sol_time_ms(void);
uint64_t sol_time_ns(void);
void sol_sleep_ms(uint32_t ms);

/* ============================================================================
 * Windows DE / Shell Extensions (AppBar, Global Hotkeys, Window Enumeration)
 * ============================================================================ */
#ifdef _WIN32
typedef enum sol_appbar_edge {
    SOL_EDGE_LEFT = 0,
    SOL_EDGE_TOP = 1,
    SOL_EDGE_RIGHT = 2,
    SOL_EDGE_BOTTOM = 3
} sol_appbar_edge_t;

typedef struct sol_win32_window_info {
    uintptr_t handle;
    sol_rect_t rect;
    bool minimized;
    bool maximized;
    bool focused;
    char title_utf8[128];
} sol_win32_window_info_t;

bool sol_win32_appbar_register(sol_window_t *win, sol_appbar_edge_t edge, int32_t thickness);
void sol_win32_appbar_unregister(sol_window_t *win);

bool sol_win32_register_hotkey(sol_window_t *win, int32_t id, uint32_t mods, uint32_t vk);
void sol_win32_unregister_hotkey(sol_window_t *win, int32_t id);

int32_t sol_win32_enum_windows(sol_win32_window_info_t *out_list, int32_t max_count);
void sol_win32_activate_window(uintptr_t handle);
void sol_win32_minimize_window(uintptr_t handle);
void sol_win32_close_window(uintptr_t handle);
#endif

/* Bare-Metal / Freestanding Raw Framebuffer Helpers (sol_backend_fb_raw.c) */
size_t sol_raw_fb_storage_size(void);
sol_window_t *sol_raw_fb_attach(void *storage, size_t storage_size, void *hw_fb, int32_t width,
                                int32_t height, int32_t hw_pitch_bytes, sol_pixel_format_t hw_fmt,
                                uint32_t *back_pixels, bool dither);
void sol_raw_fb_push_event(sol_window_t *win, const sol_event_t *ev);
void sol_raw_fb_set_timers(uint64_t (*time_ns_fn)(void), void (*sleep_ms_fn)(uint32_t));

void *sol_win32_get_hwnd(const sol_window_t *win);

#ifdef __cplusplus
}
#endif

#endif /* SOL_BACKEND_H */
