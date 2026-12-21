#ifndef WIN32_LEAN_AND_MEAN
    #define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shellapi.h>

#include <stdlib.h>
#include <string.h>

#include "sol_backend.h"

#ifndef WM_DPICHANGED
    #define WM_DPICHANGED 0x02E0
#endif

#define SOL__WIN32_CLASS_NAME L"SolsticeSFGWindowClass"
#define SOL__WIN32_EV_CAP 256

struct sol_window {
    HWND hwnd;
    HDC mem_dc;
    HBITMAP dib;
    HBITMAP old_bmp;
    uint32_t *fb_pixels;

    /* Premultiplied DIB used exclusively for WS_EX_LAYERED UpdateLayeredWindow */
    HDC premul_dc;
    HBITMAP premul_dib;
    HBITMAP premul_old_bmp;
    uint32_t *premul_pixels;

    sol_surface_t surface;
    uint32_t flags;
    uint8_t opacity;
    sol_cursor_t cursor;
    HCURSOR current_hcursor;

    sol_event_t queue[SOL__WIN32_EV_CAP];
    uint32_t q_head;
    uint32_t q_tail;
    uint16_t high_surrogate;
    int32_t wheel_accum;
    bool destroyed;
    bool appbar_registered;

    sol_paint_fn paint_cb;
    void *paint_user;
    bool fullscreen;
    DWORD saved_style;
    DWORD saved_ex_style;
    WINDOWPLACEMENT saved_place;
};

static uint32_t sol__win32_mods(void) {
    uint32_t m = 0u;
    if ((GetKeyState(VK_SHIFT) & 0x8000) != 0) {
        m |= SOL_MOD_SHIFT;
    }
    if ((GetKeyState(VK_CONTROL) & 0x8000) != 0) {
        m |= SOL_MOD_CTRL;
    }
    if ((GetKeyState(VK_MENU) & 0x8000) != 0) {
        m |= SOL_MOD_ALT;
    }
    return m;
}

static sol_key_t sol__win32_map_key(WPARAM wp) {
    if (wp >= '0' && wp <= '9') {
        return (sol_key_t)wp;
    }
    if (wp >= 'A' && wp <= 'Z') {
        return (sol_key_t)wp;
    }
    if (wp >= VK_F1 && wp <= VK_F12) {
        return (sol_key_t)(SOL_KEY_F1 + (wp - VK_F1));
    }
    switch (wp) {
    case VK_SPACE:
        return SOL_KEY_SPACE;
    case VK_BACK:
        return SOL_KEY_BACKSPACE;
    case VK_DELETE:
        return SOL_KEY_DELETE;
    case VK_RETURN:
        return SOL_KEY_ENTER;
    case VK_TAB:
        return SOL_KEY_TAB;
    case VK_ESCAPE:
        return SOL_KEY_ESCAPE;
    case VK_LEFT:
        return SOL_KEY_LEFT;
    case VK_RIGHT:
        return SOL_KEY_RIGHT;
    case VK_UP:
        return SOL_KEY_UP;
    case VK_DOWN:
        return SOL_KEY_DOWN;
    case VK_HOME:
        return SOL_KEY_HOME;
    case VK_END:
        return SOL_KEY_END;
    case VK_PRIOR:
        return SOL_KEY_PAGE_UP;
    case VK_NEXT:
        return SOL_KEY_PAGE_DOWN;
    case VK_OEM_MINUS:
        return SOL_KEY_MINUS;
    case VK_OEM_PLUS:
        return SOL_KEY_EQUAL;
    case VK_OEM_4:
        return SOL_KEY_LBRACKET;
    case VK_OEM_6:
        return SOL_KEY_RBRACKET;
    case VK_OEM_COMMA:
        return SOL_KEY_COMMA;
    case VK_OEM_PERIOD:
        return SOL_KEY_PERIOD;
    case VK_OEM_2:
        return SOL_KEY_SLASH;
    default:
        return SOL_KEY_NONE;
    }
}

static HCURSOR sol__win32_load_cursor(sol_cursor_t c) {
    LPCSTR id = IDC_ARROW;
    switch (c) {
    case SOL_CURSOR_ARROW:
        id = IDC_ARROW;
        break;
    case SOL_CURSOR_IBEAM:
        id = IDC_IBEAM;
        break;
    case SOL_CURSOR_HAND:
        id = IDC_HAND;
        break;
    case SOL_CURSOR_CROSSHAIR:
        id = IDC_CROSS;
        break;
    case SOL_CURSOR_RESIZE_NS:
        id = IDC_SIZENS;
        break;
    case SOL_CURSOR_RESIZE_EW:
        id = IDC_SIZEWE;
        break;
    case SOL_CURSOR_RESIZE_NWSE:
        id = IDC_SIZENWSE;
        break;
    case SOL_CURSOR_RESIZE_NESW:
        id = IDC_SIZENESW;
        break;
    case SOL_CURSOR_MOVE:
        id = IDC_SIZEALL;
        break;
    case SOL_CURSOR_HIDDEN:
        return NULL;
    }
    return LoadCursorA(NULL, id);
}

static void sol__win32_enable_dpi_awareness(void) {
    static bool s_done = false;
    typedef BOOL(WINAPI * set_dpi_ctx_fn)(HANDLE);
    HMODULE u32;
    if (s_done) {
        return;
    }
    s_done = true;
    u32 = GetModuleHandleW(L"user32.dll");
    if (u32 != NULL) {
        union {
            FARPROC fp;
            set_dpi_ctx_fn fn;
        } u;
        u.fp = GetProcAddress(u32, "SetProcessDpiAwarenessContext");
        if (u.fn != NULL) {
            /* DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 == (HANDLE)-4 */
            if (u.fn((HANDLE)(intptr_t)-4)) {
                return;
            }
        }
    }
    SetProcessDPIAware();
}

static void sol__win32_push_event(sol_window_t *win, const sol_event_t *ev) {
    uint32_t next_tail = (win->q_tail + 1u) % SOL__WIN32_EV_CAP;
    if (next_tail == win->q_head) {
        return;
    }
    win->queue[win->q_tail] = *ev;
    win->q_tail = next_tail;
}

static void sol__win32_free_dib(sol_window_t *win) {
    if (win->mem_dc != NULL && win->old_bmp != NULL) {
        SelectObject(win->mem_dc, win->old_bmp);
        win->old_bmp = NULL;
    }
    if (win->dib != NULL) {
        DeleteObject(win->dib);
        win->dib = NULL;
    }
    if (win->mem_dc != NULL) {
        DeleteDC(win->mem_dc);
        win->mem_dc = NULL;
    }
    win->fb_pixels = NULL;

    if (win->premul_dc != NULL && win->premul_old_bmp != NULL) {
        SelectObject(win->premul_dc, win->premul_old_bmp);
        win->premul_old_bmp = NULL;
    }
    if (win->premul_dib != NULL) {
        DeleteObject(win->premul_dib);
        win->premul_dib = NULL;
    }
    if (win->premul_dc != NULL) {
        DeleteDC(win->premul_dc);
        win->premul_dc = NULL;
    }
    win->premul_pixels = NULL;
}

static bool sol__win32_resize_dib(sol_window_t *win, int32_t width, int32_t height) {
    BITMAPINFO bmi;
    HDC screen_dc;
    HDC new_dc;
    HBITMAP new_dib;
    void *raw_bits = NULL;
    HDC pm_dc = NULL;
    HBITMAP pm_dib = NULL;
    void *pm_bits = NULL;
    bool is_layered = (win->flags & SOL_WIN_TRANSPARENT) != 0u;

    if (width <= 0 || height <= 0) {
        return false;
    }

    memset(&bmi, 0, sizeof(bmi));
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = (LONG)width;
    bmi.bmiHeader.biHeight = -(LONG)height;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    screen_dc = GetDC(win->hwnd);
    if (screen_dc == NULL) {
        return false;
    }

    new_dc = CreateCompatibleDC(screen_dc);
    new_dib = CreateDIBSection(screen_dc, &bmi, DIB_RGB_COLORS, &raw_bits, NULL, 0);

    if (is_layered) {
        pm_dc = CreateCompatibleDC(screen_dc);
        pm_dib = CreateDIBSection(screen_dc, &bmi, DIB_RGB_COLORS, &pm_bits, NULL, 0);
    }
    ReleaseDC(win->hwnd, screen_dc);

    if (new_dc == NULL || new_dib == NULL || raw_bits == NULL ||
        (is_layered && (pm_dc == NULL || pm_dib == NULL || pm_bits == NULL))) {
        if (new_dib != NULL) {
            DeleteObject(new_dib);
        }
        if (new_dc != NULL) {
            DeleteDC(new_dc);
        }
        if (pm_dib != NULL) {
            DeleteObject(pm_dib);
        }
        if (pm_dc != NULL) {
            DeleteDC(pm_dc);
        }
        return false;
    }

    sol__win32_free_dib(win);
    win->mem_dc = new_dc;
    win->dib = new_dib;
    win->old_bmp = (HBITMAP)SelectObject(win->mem_dc, win->dib);
    win->fb_pixels = (uint32_t *)raw_bits;
    memset(win->fb_pixels, 0, (size_t)width * (size_t)height * sizeof(uint32_t));

    if (is_layered) {
        win->premul_dc = pm_dc;
        win->premul_dib = pm_dib;
        win->premul_old_bmp = (HBITMAP)SelectObject(win->premul_dc, win->premul_dib);
        win->premul_pixels = (uint32_t *)pm_bits;
        memset(win->premul_pixels, 0, (size_t)width * (size_t)height * sizeof(uint32_t));
    }

    sol_surface_init(&win->surface, win->fb_pixels, width, height, width);
    return true;
}

static LRESULT CALLBACK sol__win32_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    sol_window_t *win = (sol_window_t *)(uintptr_t)GetWindowLongPtrW(hwnd, GWLP_USERDATA);

    if (win == NULL) {
        return DefWindowProcW(hwnd, msg, wparam, lparam);
    }

    switch (msg) {
    case WM_CLOSE: {
        sol_event_t ev;
        memset(&ev, 0, sizeof(ev));
        ev.type = SOL_EVENT_QUIT;
        sol__win32_push_event(win, &ev);
        return 0;
    }

    case WM_DESTROY:
        if (win->appbar_registered) {
            sol_win32_appbar_unregister(win);
        }
        win->destroyed = true;
        return 0;

    case WM_SIZE: {
        int32_t w = (int32_t)LOWORD(lparam);
        int32_t h = (int32_t)HIWORD(lparam);
        if (w > 0 && h > 0 && (w != win->surface.width || h != win->surface.height)) {
            if (sol__win32_resize_dib(win, w, h)) {
                sol_event_t ev;
                memset(&ev, 0, sizeof(ev));
                ev.type = SOL_EVENT_RESIZE;
                ev.width = w;
                ev.height = h;
                sol__win32_push_event(win, &ev);
                if (win->paint_cb != NULL) {
                    win->paint_cb(win, win->paint_user);
                }
            }
        }
        return 0;
    }

    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        if (win->paint_cb != NULL) {
            EndPaint(hwnd, &ps);
            win->paint_cb(win, win->paint_user);
            return 0;
        }
        if ((win->flags & SOL_WIN_TRANSPARENT) == 0u && win->mem_dc != NULL) {
            BitBlt(hdc, 0, 0, win->surface.width, win->surface.height, win->mem_dc, 0, 0, SRCCOPY);
        }
        EndPaint(hwnd, &ps);
        return 0;
    }

    case WM_ERASEBKGND:
        return 1;

    case WM_SETCURSOR:
        if (LOWORD(lparam) == HTCLIENT) {
            SetCursor(win->current_hcursor);
            return TRUE;
        }
        return DefWindowProcW(hwnd, msg, wparam, lparam);

    case WM_SETFOCUS:
    case WM_KILLFOCUS: {
        sol_event_t ev;
        memset(&ev, 0, sizeof(ev));
        ev.type = SOL_EVENT_FOCUS;
        ev.focused = (msg == WM_SETFOCUS);
        sol__win32_push_event(win, &ev);
        return 0;
    }

    case WM_DPICHANGED: {
        RECT *suggested = (RECT *)lparam;
        sol_event_t ev;
        if (suggested != NULL) {
            SetWindowPos(hwnd, NULL, suggested->left, suggested->top,
                         suggested->right - suggested->left, suggested->bottom - suggested->top,
                         SWP_NOZORDER | SWP_NOACTIVATE);
        }
        memset(&ev, 0, sizeof(ev));
        ev.type = SOL_EVENT_DPI_CHANGE;
        ev.dpi_pct = (int32_t)(((uint32_t)LOWORD(wparam) * 100u + 48u) / 96u);
        sol__win32_push_event(win, &ev);
        return 0;
    }

    case WM_DROPFILES: {
        HDROP hdrop = (HDROP)wparam;
        UINT count = DragQueryFileW(hdrop, 0xFFFFFFFFu, NULL, 0u);
        UINT i;
        for (i = 0u; i < count; ++i) {
            uint16_t wpath[512];
            UINT wlen = DragQueryFileW(hdrop, i, (LPWSTR)wpath, 512u);
            if (wlen > 0u) {
                sol_event_t ev;
                memset(&ev, 0, sizeof(ev));
                ev.type = SOL_EVENT_DROP_FILE;
                sol_utf16_to_utf8(wpath, (size_t)wlen, ev.drop_path, sizeof(ev.drop_path));
                sol__win32_push_event(win, &ev);
            }
        }
        DragFinish(hdrop);
        return 0;
    }

    case WM_HOTKEY: {
        sol_event_t ev;
        memset(&ev, 0, sizeof(ev));
        ev.type = SOL_EVENT_HOTKEY;
        ev.hotkey_id = (int32_t)wparam;
        sol__win32_push_event(win, &ev);
        return 0;
    }

    case WM_MOUSEMOVE: {
        sol_event_t ev;
        memset(&ev, 0, sizeof(ev));
        ev.type = SOL_EVENT_MOUSE_MOVE;
        ev.x = (int32_t)(int16_t)LOWORD(lparam);
        ev.y = (int32_t)(int16_t)HIWORD(lparam);
        sol__win32_push_event(win, &ev);
        return 0;
    }

    case WM_LBUTTONDOWN:
    case WM_RBUTTONDOWN:
    case WM_MBUTTONDOWN: {
        sol_event_t ev;
        memset(&ev, 0, sizeof(ev));
        ev.type = SOL_EVENT_MOUSE_DOWN;
        ev.x = (int32_t)(int16_t)LOWORD(lparam);
        ev.y = (int32_t)(int16_t)HIWORD(lparam);
        ev.button = (msg == WM_LBUTTONDOWN)
                        ? SOL_MOUSE_LEFT
                        : ((msg == WM_RBUTTONDOWN) ? SOL_MOUSE_RIGHT : SOL_MOUSE_MIDDLE);
        SetCapture(hwnd);
        sol__win32_push_event(win, &ev);
        return 0;
    }

    case WM_LBUTTONUP:
    case WM_RBUTTONUP:
    case WM_MBUTTONUP: {
        sol_event_t ev;
        memset(&ev, 0, sizeof(ev));
        ev.type = SOL_EVENT_MOUSE_UP;
        ev.x = (int32_t)(int16_t)LOWORD(lparam);
        ev.y = (int32_t)(int16_t)HIWORD(lparam);
        ev.button = (msg == WM_LBUTTONUP)
                        ? SOL_MOUSE_LEFT
                        : ((msg == WM_RBUTTONUP) ? SOL_MOUSE_RIGHT : SOL_MOUSE_MIDDLE);
        ReleaseCapture();
        sol__win32_push_event(win, &ev);
        return 0;
    }

    case WM_MOUSEWHEEL: {
        POINT pt;
        int32_t steps;
        win->wheel_accum += (int32_t)(int16_t)HIWORD(wparam);
        steps = win->wheel_accum / 120;
        if (steps != 0) {
            sol_event_t ev;
            win->wheel_accum -= steps * 120;
            memset(&ev, 0, sizeof(ev));
            pt.x = (LONG)(int16_t)LOWORD(lparam);
            pt.y = (LONG)(int16_t)HIWORD(lparam);
            ScreenToClient(hwnd, &pt);
            ev.type = SOL_EVENT_MOUSE_WHEEL;
            ev.x = (int32_t)pt.x;
            ev.y = (int32_t)pt.y;
            ev.wheel_delta = steps;
            sol__win32_push_event(win, &ev);
        }
        return 0;
    }

    case WM_KEYDOWN:
    case WM_SYSKEYDOWN: {
        sol_event_t ev;
        memset(&ev, 0, sizeof(ev));
        ev.type = SOL_EVENT_KEY_DOWN;
        ev.keycode = (uint32_t)wparam;
        ev.key = sol__win32_map_key(wparam);
        ev.mods = sol__win32_mods();
        sol__win32_push_event(win, &ev);
        return 0;
    }

    case WM_KEYUP:
    case WM_SYSKEYUP: {
        sol_event_t ev;
        memset(&ev, 0, sizeof(ev));
        ev.type = SOL_EVENT_KEY_UP;
        ev.keycode = (uint32_t)wparam;
        ev.key = sol__win32_map_key(wparam);
        ev.mods = sol__win32_mods();
        sol__win32_push_event(win, &ev);
        return 0;
    }

    case WM_CHAR: {
        uint16_t ch16 = (uint16_t)wparam;
        if (ch16 < 32u || ch16 == 127u) {
            return 0;
        }
        if (ch16 >= 0xD800u && ch16 <= 0xDBFFu) {
            win->high_surrogate = ch16;
            return 0;
        }
        {
            uint16_t u16[2];
            size_t u16_len;
            sol_event_t ev;
            memset(&ev, 0, sizeof(ev));
            ev.type = SOL_EVENT_TEXT_INPUT;
            if (ch16 >= 0xDC00u && ch16 <= 0xDFFFu && win->high_surrogate != 0u) {
                u16[0] = win->high_surrogate;
                u16[1] = ch16;
                u16_len = 2u;
                win->high_surrogate = 0u;
            } else {
                win->high_surrogate = 0u;
                u16[0] = ch16;
                u16_len = 1u;
            }
            ev.text_len =
                (uint8_t)sol_utf16_to_utf8(u16, u16_len, ev.text_utf8, sizeof(ev.text_utf8));
            if (ev.text_len > 0u) {
                sol__win32_push_event(win, &ev);
            }
        }
        return 0;
    }

    default:
        return DefWindowProcW(hwnd, msg, wparam, lparam);
    }
}

sol_window_t *sol_window_create_ex(const sol_window_desc_t *desc) {
    static bool s_class_registered = false;
    HINSTANCE hinst = GetModuleHandleW(NULL);
    DWORD style = 0;
    DWORD ex_style = 0;
    RECT wr;
    int32_t wx;
    int32_t wy;
    uint16_t wtitle[256];
    sol_window_t *win;

    if (desc == NULL || desc->width <= 0 || desc->height <= 0) {
        return NULL;
    }

    sol__win32_enable_dpi_awareness();

    if (!s_class_registered) {
        WNDCLASSW wc;
        memset(&wc, 0, sizeof(wc));
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = sol__win32_proc;
        wc.hInstance = hinst;
        wc.hCursor = LoadCursorA(NULL, IDC_ARROW);
        wc.lpszClassName = SOL__WIN32_CLASS_NAME;
        if (!RegisterClassW(&wc)) {
            return NULL;
        }
        s_class_registered = true;
    }

    if ((desc->flags & SOL_WIN_BORDERLESS) != 0u) {
        style = WS_POPUP;
    } else {
        style = WS_OVERLAPPEDWINDOW;
        if ((desc->flags & SOL_WIN_RESIZABLE) == 0u) {
            style &= ~(DWORD)(WS_THICKFRAME | WS_MAXIMIZEBOX);
        }
    }
    if ((desc->flags & SOL_WIN_MAXIMIZED) != 0u) {
        style |= WS_MAXIMIZE;
    }

    if ((desc->flags & SOL_WIN_TRANSPARENT) != 0u) {
        ex_style |= WS_EX_LAYERED;
    }
    if ((desc->flags & SOL_WIN_TOPMOST) != 0u) {
        ex_style |= WS_EX_TOPMOST;
    }
    if ((desc->flags & SOL_WIN_TOOLWINDOW) != 0u) {
        ex_style |= WS_EX_TOOLWINDOW;
    }
    if ((desc->flags & SOL_WIN_CLICK_THROUGH) != 0u) {
        ex_style |= WS_EX_TRANSPARENT;
    }

    win = (sol_window_t *)calloc(1u, sizeof(sol_window_t));
    if (win == NULL) {
        return NULL;
    }
    win->flags = desc->flags;
    win->opacity = 255u;
    win->cursor = SOL_CURSOR_ARROW;
    win->current_hcursor = LoadCursorA(NULL, IDC_ARROW);

    wr.left = 0;
    wr.top = 0;
    wr.right = (LONG)desc->width;
    wr.bottom = (LONG)desc->height;
    AdjustWindowRectEx(&wr, style, FALSE, ex_style);

    {
        int32_t full_w = (int32_t)(wr.right - wr.left);
        int32_t full_h = (int32_t)(wr.bottom - wr.top);
        if (desc->x == SOL_WINDOW_POS_CENTERED) {
            int32_t sw = GetSystemMetrics(SM_CXSCREEN);
            wx = (sw - full_w) / 2;
        } else if (desc->x == SOL_WINDOW_POS_DEFAULT) {
            wx = CW_USEDEFAULT;
        } else {
            wx = desc->x;
        }
        if (desc->y == SOL_WINDOW_POS_CENTERED) {
            int32_t sh = GetSystemMetrics(SM_CYSCREEN);
            wy = (sh - full_h) / 2;
        } else if (desc->y == SOL_WINDOW_POS_DEFAULT) {
            wy = CW_USEDEFAULT;
        } else {
            wy = desc->y;
        }

        sol_utf8_to_utf16((desc->title != NULL) ? desc->title : "SolsticeSFG", (size_t)-1, wtitle,
                          256u);
        win->hwnd = CreateWindowExW(ex_style, SOL__WIN32_CLASS_NAME, (LPCWSTR)wtitle, style, wx, wy,
                                    full_w, full_h, NULL, NULL, hinst, NULL);
    }

    if (win->hwnd == NULL) {
        free(win);
        return NULL;
    }

    SetWindowLongPtrW(win->hwnd, GWLP_USERDATA, (LONG_PTR)(uintptr_t)win);
    DragAcceptFiles(win->hwnd, TRUE);

    if (!sol__win32_resize_dib(win, desc->width, desc->height)) {
        DestroyWindow(win->hwnd);
        free(win);
        return NULL;
    }

    ShowWindow(win->hwnd, (desc->flags & SOL_WIN_MAXIMIZED) != 0u ? SW_SHOWMAXIMIZED : SW_SHOW);
    UpdateWindow(win->hwnd);
    return win;
}

sol_window_t *sol_window_create(const char *title, int32_t width, int32_t height) {
    sol_window_desc_t desc;
    memset(&desc, 0, sizeof(desc));
    desc.title = title;
    desc.x = SOL_WINDOW_POS_DEFAULT;
    desc.y = SOL_WINDOW_POS_DEFAULT;
    desc.width = width;
    desc.height = height;
    desc.flags = SOL_WIN_RESIZABLE;
    return sol_window_create_ex(&desc);
}

void sol_window_destroy(sol_window_t *win) {
    if (win == NULL) {
        return;
    }
    if (win->appbar_registered) {
        sol_win32_appbar_unregister(win);
    }
    sol__win32_free_dib(win);
    if (win->hwnd != NULL && !win->destroyed) {
        SetWindowLongPtrW(win->hwnd, GWLP_USERDATA, 0);
        DestroyWindow(win->hwnd);
    }
    free(win);
}

void sol_window_set_title(sol_window_t *win, const char *title) {
    if (win != NULL && win->hwnd != NULL && title != NULL) {
        uint16_t wtitle[256];
        sol_utf8_to_utf16(title, (size_t)-1, wtitle, 256u);
        SetWindowTextW(win->hwnd, (LPCWSTR)wtitle);
    }
}

void sol_window_set_paint_cb(sol_window_t *win, sol_paint_fn cb, void *user_data) {
    if (win != NULL) {
        win->paint_cb = cb;
        win->paint_user = user_data;
    }
}

void sol_window_set_pos(sol_window_t *win, int32_t x, int32_t y) {
    if (win != NULL && win->hwnd != NULL) {
        SetWindowPos(win->hwnd, NULL, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
}

void sol_window_get_pos(const sol_window_t *win, int32_t *out_x, int32_t *out_y) {
    RECT wr;
    if (win == NULL || win->hwnd == NULL) {
        return;
    }
    if (GetWindowRect(win->hwnd, &wr)) {
        if (out_x != NULL) {
            *out_x = (int32_t)wr.left;
        }
        if (out_y != NULL) {
            *out_y = (int32_t)wr.top;
        }
    }
}

void sol_window_set_size(sol_window_t *win, int32_t width, int32_t height) {
    RECT wr;
    DWORD style;
    DWORD ex_style;
    if (win == NULL || win->hwnd == NULL || width <= 0 || height <= 0) {
        return;
    }
    style = (DWORD)GetWindowLongW(win->hwnd, GWL_STYLE);
    ex_style = (DWORD)GetWindowLongW(win->hwnd, GWL_EXSTYLE);
    wr.left = 0;
    wr.top = 0;
    wr.right = width;
    wr.bottom = height;
    AdjustWindowRectEx(&wr, style, FALSE, ex_style);
    SetWindowPos(win->hwnd, NULL, 0, 0, wr.right - wr.left, wr.bottom - wr.top,
                 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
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
    if (win != NULL && win->hwnd != NULL) {
        ShowWindow(win->hwnd, SW_SHOW);
    }
}

void sol_window_hide(sol_window_t *win) {
    if (win != NULL && win->hwnd != NULL) {
        ShowWindow(win->hwnd, SW_HIDE);
    }
}

void sol_window_focus(sol_window_t *win) {
    if (win != NULL && win->hwnd != NULL) {
        SetForegroundWindow(win->hwnd);
        SetFocus(win->hwnd);
    }
}

void sol_window_minimize(sol_window_t *win) {
    if (win != NULL && win->hwnd != NULL) {
        ShowWindow(win->hwnd, SW_MINIMIZE);
    }
}

void sol_window_maximize(sol_window_t *win) {
    if (win != NULL && win->hwnd != NULL) {
        ShowWindow(win->hwnd, SW_MAXIMIZE);
    }
}

void sol_window_restore(sol_window_t *win) {
    if (win != NULL && win->hwnd != NULL) {
        ShowWindow(win->hwnd, SW_RESTORE);
    }
}

void sol_window_set_topmost(sol_window_t *win, bool topmost) {
    if (win != NULL && win->hwnd != NULL) {
        SetWindowPos(win->hwnd, topmost ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
}

void sol_window_set_click_through(sol_window_t *win, bool click_through) {
    LONG ex;
    if (win == NULL || win->hwnd == NULL) {
        return;
    }
    ex = GetWindowLongW(win->hwnd, GWL_EXSTYLE);
    if (click_through) {
        ex |= WS_EX_TRANSPARENT;
    } else {
        ex &= ~WS_EX_TRANSPARENT;
    }
    SetWindowLongW(win->hwnd, GWL_EXSTYLE, ex);
}

void sol_window_set_opacity(sol_window_t *win, uint8_t alpha) {
    if (win == NULL || win->hwnd == NULL) {
        return;
    }
    win->opacity = alpha;
    if ((win->flags & SOL_WIN_TRANSPARENT) == 0u) {
        LONG ex = GetWindowLongW(win->hwnd, GWL_EXSTYLE);
        if (alpha < 255u) {
            SetWindowLongW(win->hwnd, GWL_EXSTYLE, ex | WS_EX_LAYERED);
            SetLayeredWindowAttributes(win->hwnd, 0u, (BYTE)alpha, LWA_ALPHA);
        } else {
            SetWindowLongW(win->hwnd, GWL_EXSTYLE, ex & ~WS_EX_LAYERED);
        }
    }
}

void sol_window_set_cursor(sol_window_t *win, sol_cursor_t cursor) {
    POINT pt;
    RECT cr;
    if (win == NULL || win->hwnd == NULL || win->cursor == cursor) {
        return;
    }
    win->cursor = cursor;
    win->current_hcursor = sol__win32_load_cursor(cursor);
    if (GetCursorPos(&pt) && ScreenToClient(win->hwnd, &pt) && GetClientRect(win->hwnd, &cr)) {
        if (PtInRect(&cr, pt)) {
            SetCursor(win->current_hcursor);
        }
    }
}

int32_t sol_window_get_dpi_scale_pct(const sol_window_t *win) {
    typedef UINT(WINAPI * get_dpi_fn)(HWND);
    HMODULE u32 = GetModuleHandleW(L"user32.dll");
    if (win != NULL && win->hwnd != NULL && u32 != NULL) {
        union {
            FARPROC fp;
            get_dpi_fn fn;
        } u;
        u.fp = GetProcAddress(u32, "GetDpiForWindow");
        if (u.fn != NULL) {
            UINT dpi = u.fn(win->hwnd);
            if (dpi > 0u) {
                return (int32_t)((dpi * 100u + 48u) / 96u);
            }
        }
    }
    return 100;
}

bool sol_window_poll_event(sol_window_t *win, sol_event_t *out_ev) {
    MSG msg;

    if (win == NULL || out_ev == NULL) {
        return false;
    }

    if (win->q_head == win->q_tail) {
        while (PeekMessageW(&msg, NULL, 0u, 0u, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    if (win->q_head == win->q_tail) {
        return false;
    }

    *out_ev = win->queue[win->q_head];
    win->q_head = (win->q_head + 1u) % SOL__WIN32_EV_CAP;
    return true;
}

sol_surface_t *sol_window_surface(sol_window_t *win) {
    if (win == NULL) {
        return NULL;
    }
    return &win->surface;
}

static void sol__win32_present_layered(sol_window_t *win) {
    size_t total;
    size_t i;
    RECT wr;
    POINT pt_dst;
    POINT pt_src;
    SIZE sz;
    BLENDFUNCTION bf;

    if (win->premul_pixels == NULL || win->premul_dc == NULL) {
        return;
    }

    total = (size_t)win->surface.width * (size_t)win->surface.height;
    for (i = 0u; i < total; ++i) {
        uint32_t c = win->fb_pixels[i];
        uint32_t a = (c >> 24) & 0xFFu;
        if (a == 255u) {
            win->premul_pixels[i] = c;
        } else if (a == 0u) {
            win->premul_pixels[i] = 0u;
        } else {
            uint32_t r = (((c >> 16) & 0xFFu) * a + 128u);
            uint32_t g = (((c >> 8) & 0xFFu) * a + 128u);
            uint32_t b = ((c & 0xFFu) * a + 128u);
            r = (r + (r >> 8)) >> 8;
            g = (g + (g >> 8)) >> 8;
            b = (b + (b >> 8)) >> 8;
            win->premul_pixels[i] = (a << 24) | (r << 16) | (g << 8) | b;
        }
    }

    GetWindowRect(win->hwnd, &wr);
    pt_dst.x = wr.left;
    pt_dst.y = wr.top;
    pt_src.x = 0;
    pt_src.y = 0;
    sz.cx = win->surface.width;
    sz.cy = win->surface.height;
    bf.BlendOp = AC_SRC_OVER;
    bf.BlendFlags = 0;
    bf.SourceConstantAlpha = win->opacity;
    bf.AlphaFormat = AC_SRC_ALPHA;

    UpdateLayeredWindow(win->hwnd, NULL, &pt_dst, &sz, win->premul_dc, &pt_src, 0u, &bf, ULW_ALPHA);
}

void sol_window_present(sol_window_t *win) {
    HDC hdc;
    if (win == NULL || win->hwnd == NULL || win->mem_dc == NULL) {
        return;
    }
    if ((win->flags & SOL_WIN_TRANSPARENT) != 0u) {
        sol__win32_present_layered(win);
        return;
    }
    hdc = GetDC(win->hwnd);
    if (hdc != NULL) {
        BitBlt(hdc, 0, 0, win->surface.width, win->surface.height, win->mem_dc, 0, 0, SRCCOPY);
        ReleaseDC(win->hwnd, hdc);
    }
}

void sol_window_present_rect(sol_window_t *win, sol_rect_t dirty) {
    HDC hdc;
    sol_rect_t r;

    if (win == NULL || win->hwnd == NULL || win->mem_dc == NULL) {
        return;
    }
    if ((win->flags & SOL_WIN_TRANSPARENT) != 0u) {
        sol__win32_present_layered(win);
        return;
    }

    r = sol_rect_intersect(SOL_RECT(0, 0, win->surface.width, win->surface.height), dirty);
    if (r.w <= 0 || r.h <= 0) {
        return;
    }

    hdc = GetDC(win->hwnd);
    if (hdc != NULL) {
        BitBlt(hdc, r.x, r.y, r.w, r.h, win->mem_dc, r.x, r.y, SRCCOPY);
        ReleaseDC(win->hwnd, hdc);
    }
}

size_t sol_window_get_clipboard(sol_window_t *win, char *dst, size_t dst_cap) {
    HANDLE hdata;
    const uint16_t *wstr;
    size_t len = 0u;

    if (dst == NULL || dst_cap == 0u) {
        return 0u;
    }
    dst[0] = '\0';
    if (!OpenClipboard((win != NULL) ? win->hwnd : NULL)) {
        return 0u;
    }

    hdata = GetClipboardData(CF_UNICODETEXT);
    if (hdata != NULL) {
        wstr = (const uint16_t *)GlobalLock(hdata);
        if (wstr != NULL) {
            size_t wlen = 0u;
            while (wstr[wlen] != 0u) {
                wlen++;
            }
            len = sol_utf16_to_utf8(wstr, wlen, dst, dst_cap);
            if (len >= dst_cap) {
                len = dst_cap - 1u;
            }
            GlobalUnlock(hdata);
        }
    }
    CloseClipboard();
    return len;
}

void sol_window_set_clipboard(sol_window_t *win, const char *utf8, size_t byte_len) {
    size_t u16_len;
    HGLOBAL hmem;
    uint16_t *wbuf;

    if (utf8 == NULL) {
        return;
    }
    u16_len = sol_utf8_to_utf16(utf8, byte_len, NULL, 0u);
    hmem = GlobalAlloc(GMEM_MOVEABLE, (u16_len + 1u) * sizeof(uint16_t));
    if (hmem == NULL) {
        return;
    }

    wbuf = (uint16_t *)GlobalLock(hmem);
    if (wbuf == NULL) {
        GlobalFree(hmem);
        return;
    }
    sol_utf8_to_utf16(utf8, byte_len, wbuf, u16_len + 1u);
    wbuf[u16_len] = 0u;
    GlobalUnlock(hmem);

    if (OpenClipboard((win != NULL) ? win->hwnd : NULL)) {
        EmptyClipboard();
        if (SetClipboardData(CF_UNICODETEXT, hmem) == NULL) {
            GlobalFree(hmem);
        }
        CloseClipboard();
    } else {
        GlobalFree(hmem);
    }
}

/* ============================================================================
 * Displays, Desktop Capture & High-Res Timing
 * ============================================================================ */

typedef struct sol__mon_enum {
    int32_t target;
    int32_t current;
    bool found;
    sol_rect_t bounds;
    sol_rect_t work;
} sol__mon_enum_t;

static BOOL CALLBACK sol__win32_mon_cb(HMONITOR hmon, HDC hdc, LPRECT lprc, LPARAM lparam) {
    sol__mon_enum_t *st = (sol__mon_enum_t *)lparam;
    MONITORINFO mi;
    (void)hdc;
    (void)lprc;

    if (st->current == st->target) {
        mi.cbSize = sizeof(mi);
        if (GetMonitorInfoW(hmon, &mi)) {
            st->bounds = SOL_RECT(mi.rcMonitor.left, mi.rcMonitor.top,
                                  mi.rcMonitor.right - mi.rcMonitor.left,
                                  mi.rcMonitor.bottom - mi.rcMonitor.top);
            st->work = SOL_RECT(mi.rcWork.left, mi.rcWork.top, mi.rcWork.right - mi.rcWork.left,
                                mi.rcWork.bottom - mi.rcWork.top);
            st->found = true;
        }
        return FALSE;
    }
    st->current++;
    return TRUE;
}

int32_t sol_backend_get_display_count(void) {
    int32_t cnt = (int32_t)GetSystemMetrics(SM_CMONITORS);
    return (cnt > 0) ? cnt : 1;
}

bool sol_backend_get_display_bounds(int32_t index, sol_rect_t *out_bounds,
                                    sol_rect_t *out_work_area) {
    sol__mon_enum_t st;
    if (index < 0) {
        return false;
    }
    memset(&st, 0, sizeof(st));
    st.target = index;
    EnumDisplayMonitors(NULL, NULL, sol__win32_mon_cb, (LPARAM)&st);
    if (!st.found) {
        return false;
    }
    if (out_bounds != NULL) {
        *out_bounds = st.bounds;
    }
    if (out_work_area != NULL) {
        *out_work_area = st.work;
    }
    return true;
}

bool sol_backend_get_cursor_screen_pos(int32_t *out_x, int32_t *out_y) {
    POINT pt;
    if (!GetCursorPos(&pt)) {
        return false;
    }
    if (out_x != NULL) {
        *out_x = (int32_t)pt.x;
    }
    if (out_y != NULL) {
        *out_y = (int32_t)pt.y;
    }
    return true;
}

bool sol_backend_capture_screen(sol_surface_t *dst_surf, sol_rect_t screen_rect) {
    HDC screen_dc;
    HDC mem_dc;
    BITMAPINFO bmi;
    HBITMAP dib;
    void *raw_bits = NULL;
    int32_t w;
    int32_t h;

    if (dst_surf == NULL || dst_surf->pixels == NULL || screen_rect.w <= 0 || screen_rect.h <= 0) {
        return false;
    }

    w = (screen_rect.w < dst_surf->width) ? screen_rect.w : dst_surf->width;
    h = (screen_rect.h < dst_surf->height) ? screen_rect.h : dst_surf->height;

    screen_dc = GetDC(NULL);
    if (screen_dc == NULL) {
        return false;
    }
    mem_dc = CreateCompatibleDC(screen_dc);
    memset(&bmi, 0, sizeof(bmi));
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    dib = CreateDIBSection(screen_dc, &bmi, DIB_RGB_COLORS, &raw_bits, NULL, 0);

    if (mem_dc == NULL || dib == NULL || raw_bits == NULL) {
        if (dib != NULL) {
            DeleteObject(dib);
        }
        if (mem_dc != NULL) {
            DeleteDC(mem_dc);
        }
        ReleaseDC(NULL, screen_dc);
        return false;
    }

    {
        HBITMAP old = (HBITMAP)SelectObject(mem_dc, dib);
        BitBlt(mem_dc, 0, 0, w, h, screen_dc, screen_rect.x, screen_rect.y, SRCCOPY);
        SelectObject(mem_dc, old);
    }

    {
        const uint32_t *src = (const uint32_t *)raw_bits;
        int32_t row;
        int32_t col;
        for (row = 0; row < h; ++row) {
            uint32_t *d_row = dst_surf->pixels + (size_t)row * (size_t)dst_surf->stride;
            const uint32_t *s_row = src + (size_t)row * (size_t)w;
            for (col = 0; col < w; ++col) {
                d_row[col] = 0xFF000000u | s_row[col];
            }
        }
    }

    DeleteObject(dib);
    DeleteDC(mem_dc);
    ReleaseDC(NULL, screen_dc);
    return true;
}

uint64_t sol_time_ns(void) {
    static LARGE_INTEGER s_freq;
    static bool s_init = false;
    LARGE_INTEGER now;

    if (!s_init) {
        QueryPerformanceFrequency(&s_freq);
        s_init = true;
    }
    QueryPerformanceCounter(&now);
    if (s_freq.QuadPart == 0) {
        return 0u;
    }
    /* Split sec + rem to prevent uint64 overflow */
    {
        uint64_t q = (uint64_t)now.QuadPart;
        uint64_t f = (uint64_t)s_freq.QuadPart;
        return (q / f) * 1000000000ull + ((q % f) * 1000000000ull) / f;
    }
}

uint64_t sol_time_ms(void) {
    return sol_time_ns() / 1000000ull;
}

void sol_sleep_ms(uint32_t ms) {
    Sleep((DWORD)ms);
}

/* ============================================================================
 * Windows DE / Shell Extensions
 * ============================================================================ */

bool sol_win32_appbar_register(sol_window_t *win, sol_appbar_edge_t edge, int32_t thickness) {
    APPBARDATA abd;
    sol_rect_t mon_bounds;
    UINT uedge = ABE_TOP;

    if (win == NULL || win->hwnd == NULL || thickness <= 0) {
        return false;
    }

    if (edge == SOL_EDGE_LEFT) {
        uedge = ABE_LEFT;
    } else if (edge == SOL_EDGE_RIGHT) {
        uedge = ABE_RIGHT;
    } else if (edge == SOL_EDGE_BOTTOM) {
        uedge = ABE_BOTTOM;
    }

    memset(&abd, 0, sizeof(abd));
    abd.cbSize = sizeof(abd);
    abd.hWnd = win->hwnd;
    abd.uCallbackMessage = WM_USER + 100;

    if (!win->appbar_registered) {
        if (!SHAppBarMessage(ABM_NEW, &abd)) {
            return false;
        }
        win->appbar_registered = true;
    }

    if (!sol_backend_get_display_bounds(0, &mon_bounds, NULL)) {
        mon_bounds = SOL_RECT(0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN));
    }

    abd.uEdge = uedge;
    abd.rc.left = mon_bounds.x;
    abd.rc.top = mon_bounds.y;
    abd.rc.right = mon_bounds.x + mon_bounds.w;
    abd.rc.bottom = mon_bounds.y + mon_bounds.h;

    if (uedge == ABE_TOP) {
        abd.rc.bottom = abd.rc.top + thickness;
    } else if (uedge == ABE_BOTTOM) {
        abd.rc.top = abd.rc.bottom - thickness;
    } else if (uedge == ABE_LEFT) {
        abd.rc.right = abd.rc.left + thickness;
    } else {
        abd.rc.left = abd.rc.right - thickness;
    }

    SHAppBarMessage(ABM_QUERYPOS, &abd);
    if (uedge == ABE_TOP) {
        abd.rc.bottom = abd.rc.top + thickness;
    } else if (uedge == ABE_BOTTOM) {
        abd.rc.top = abd.rc.bottom - thickness;
    } else if (uedge == ABE_LEFT) {
        abd.rc.right = abd.rc.left + thickness;
    } else {
        abd.rc.left = abd.rc.right - thickness;
    }

    SHAppBarMessage(ABM_SETPOS, &abd);
    MoveWindow(win->hwnd, abd.rc.left, abd.rc.top, abd.rc.right - abd.rc.left,
               abd.rc.bottom - abd.rc.top, TRUE);
    return true;
}

void sol_win32_appbar_unregister(sol_window_t *win) {
    APPBARDATA abd;
    if (win == NULL || win->hwnd == NULL || !win->appbar_registered) {
        return;
    }
    memset(&abd, 0, sizeof(abd));
    abd.cbSize = sizeof(abd);
    abd.hWnd = win->hwnd;
    SHAppBarMessage(ABM_REMOVE, &abd);
    win->appbar_registered = false;
}

bool sol_win32_register_hotkey(sol_window_t *win, int32_t id, uint32_t mods, uint32_t vk) {
    UINT win_mods = 0u;
    if (win == NULL || win->hwnd == NULL) {
        return false;
    }
    if ((mods & SOL_MOD_SHIFT) != 0u) {
        win_mods |= MOD_SHIFT;
    }
    if ((mods & SOL_MOD_CTRL) != 0u) {
        win_mods |= MOD_CONTROL;
    }
    if ((mods & SOL_MOD_ALT) != 0u) {
        win_mods |= MOD_ALT;
    }
    return RegisterHotKey(win->hwnd, id, win_mods, vk) != FALSE;
}

void sol_win32_unregister_hotkey(sol_window_t *win, int32_t id) {
    if (win != NULL && win->hwnd != NULL) {
        UnregisterHotKey(win->hwnd, id);
    }
}

typedef struct sol__enum_win_ctx {
    sol_win32_window_info_t *list;
    int32_t max_cnt;
    int32_t count;
    HWND fg;
} sol__enum_win_ctx_t;

static BOOL CALLBACK sol__win32_enum_cb(HWND hwnd, LPARAM lparam) {
    sol__enum_win_ctx_t *ctx = (sol__enum_win_ctx_t *)lparam;
    LONG ex;
    int title_len;
    uint16_t wtitle[128];
    RECT wr;
    sol_win32_window_info_t *info;

    if (ctx->count >= ctx->max_cnt) {
        return FALSE;
    }
    if (!IsWindowVisible(hwnd)) {
        return TRUE;
    }
    ex = GetWindowLongW(hwnd, GWL_EXSTYLE);
    if ((ex & WS_EX_TOOLWINDOW) != 0) {
        return TRUE;
    }
    title_len = GetWindowTextLengthW(hwnd);
    if (title_len <= 0) {
        return TRUE;
    }

    info = &ctx->list[ctx->count++];
    memset(info, 0, sizeof(*info));
    info->handle = (uintptr_t)hwnd;
    info->minimized = IsIconic(hwnd) != FALSE;
    info->maximized = IsZoomed(hwnd) != FALSE;
    info->focused = (hwnd == ctx->fg);
    if (GetWindowRect(hwnd, &wr)) {
        info->rect = SOL_RECT(wr.left, wr.top, wr.right - wr.left, wr.bottom - wr.top);
    }
    GetWindowTextW(hwnd, (LPWSTR)wtitle, 128);
    sol_utf16_to_utf8(wtitle, 128u, info->title_utf8, sizeof(info->title_utf8));
    return TRUE;
}

int32_t sol_win32_enum_windows(sol_win32_window_info_t *out_list, int32_t max_count) {
    sol__enum_win_ctx_t ctx;
    if (out_list == NULL || max_count <= 0) {
        return 0;
    }
    ctx.list = out_list;
    ctx.max_cnt = max_count;
    ctx.count = 0;
    ctx.fg = GetForegroundWindow();
    EnumWindows(sol__win32_enum_cb, (LPARAM)&ctx);
    return ctx.count;
}

void sol_win32_activate_window(uintptr_t handle) {
    HWND hwnd = (HWND)handle;
    if (IsWindow(hwnd)) {
        if (IsIconic(hwnd)) {
            ShowWindow(hwnd, SW_RESTORE);
        }
        SetForegroundWindow(hwnd);
    }
}

void sol_win32_minimize_window(uintptr_t handle) {
    HWND hwnd = (HWND)handle;
    if (IsWindow(hwnd)) {
        ShowWindow(hwnd, SW_MINIMIZE);
    }
}

void sol_win32_close_window(uintptr_t handle) {
    HWND hwnd = (HWND)handle;
    if (IsWindow(hwnd)) {
        PostMessageW(hwnd, WM_CLOSE, 0, 0);
    }
}

void *sol_win32_get_hwnd(const sol_window_t *win) {
    return (win != NULL) ? (void *)win->hwnd : NULL;
}

void sol_window_set_fullscreen(sol_window_t *win, bool fullscreen) {
    DWORD style;
    if (win == NULL || win->hwnd == NULL || win->fullscreen == fullscreen) {
        return;
    }
    if (fullscreen) {
        MONITORINFO mi;
        win->saved_place.length = sizeof(WINDOWPLACEMENT);
        GetWindowPlacement(win->hwnd, &win->saved_place);
        win->saved_style = (DWORD)GetWindowLongW(win->hwnd, GWL_STYLE);
        win->saved_ex_style = (DWORD)GetWindowLongW(win->hwnd, GWL_EXSTYLE);

        memset(&mi, 0, sizeof(mi));
        mi.cbSize = sizeof(mi);
        if (GetMonitorInfoW(MonitorFromWindow(win->hwnd, MONITOR_DEFAULTTONEAREST), &mi)) {
            style = (win->saved_style & ~(DWORD)WS_OVERLAPPEDWINDOW) | WS_POPUP;
            SetWindowLongW(win->hwnd, GWL_STYLE, (LONG)style);
            SetWindowPos(win->hwnd, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top,
                         mi.rcMonitor.right - mi.rcMonitor.left,
                         mi.rcMonitor.bottom - mi.rcMonitor.top,
                         SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
            win->fullscreen = true;
        }
    } else {
        SetWindowLongW(win->hwnd, GWL_STYLE, (LONG)win->saved_style);
        SetWindowLongW(win->hwnd, GWL_EXSTYLE, (LONG)win->saved_ex_style);
        SetWindowPlacement(win->hwnd, &win->saved_place);
        SetWindowPos(win->hwnd, NULL, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
        win->fullscreen = false;
    }
}

bool sol_window_is_fullscreen(const sol_window_t *win) {
    return (win != NULL) ? win->fullscreen : false;
}
