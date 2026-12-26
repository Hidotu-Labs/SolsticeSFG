/*
 * SolsticeSFG - Linux & FreeBSD X11 + MIT-SHM Backend (Phase 7.3 & 7.6)
 * Link with: -lX11 -lXext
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

#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/cursorfont.h>
#include <X11/keysym.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/ipc.h>
#include <sys/shm.h>
#include <X11/extensions/XShm.h>
#include <time.h>
#include <unistd.h>

#include "sol_backend_x11.h"

#define SOL__X11_EV_CAP 256
#define SOL__X11_CLIP_CAP 4096

static int g_xshm_err = 0;

static int sol__x11_shm_err_handler(Display *dpy, XErrorEvent *ev) {
    (void)dpy;
    (void)ev;
    g_xshm_err = 1;
    return 0;
}

struct sol_window {
    Display *dpy;
    int screen;
    Window window;
    GC gc;
    Visual *visual;
    int depth;
    Colormap colormap;
    bool owns_colormap;

    XIM xim;
    XIC xic;

    XImage *ximg;
    XShmSegmentInfo shminfo;
    bool use_shm;

    uint32_t *fb_pixels;
    sol_surface_t surface;
    uint32_t flags;
    sol_cursor_t cursor;
    Cursor hidden_cursor;

    Atom wm_delete;
    Atom atom_clipboard;
    Atom atom_utf8;
    Atom atom_targets;
    Atom atom_net_wm_state;
    Atom atom_above;
    Atom atom_max_v;
    Atom atom_max_h;
    Atom atom_skip_tb;
    Atom atom_skip_pg;
    Atom atom_motif;
    Atom atom_win_opac;

    sol_event_t queue[SOL__X11_EV_CAP];
    uint32_t q_head;
    uint32_t q_tail;

    char clipboard[SOL__X11_CLIP_CAP];
    size_t clipboard_len;

    sol_paint_fn paint_cb;
    void *paint_user;
    bool mapped;
    bool fullscreen;
};

static uint32_t sol__x11_mods(unsigned int state) {
    uint32_t m = 0u;
    if ((state & ShiftMask) != 0u) {
        m |= SOL_MOD_SHIFT;
    }
    if ((state & ControlMask) != 0u) {
        m |= SOL_MOD_CTRL;
    }
    if ((state & Mod1Mask) != 0u) {
        m |= SOL_MOD_ALT;
    }
    return m;
}

static sol_key_t sol__x11_map_keysym(KeySym ks) {
    if (ks >= XK_0 && ks <= XK_9) {
        return (sol_key_t)('0' + (ks - XK_0));
    }
    if (ks >= XK_a && ks <= XK_z) {
        return (sol_key_t)('A' + (ks - XK_a));
    }
    if (ks >= XK_A && ks <= XK_Z) {
        return (sol_key_t)('A' + (ks - XK_A));
    }
    if (ks >= XK_F1 && ks <= XK_F12) {
        return (sol_key_t)(SOL_KEY_F1 + (ks - XK_F1));
    }

    switch (ks) {
    case XK_space:
        return SOL_KEY_SPACE;
    case XK_BackSpace:
        return SOL_KEY_BACKSPACE;
    case XK_Delete:
        return SOL_KEY_DELETE;
    case XK_Return:
    case XK_KP_Enter:
        return SOL_KEY_ENTER;
    case XK_Tab:
    case XK_ISO_Left_Tab:
        return SOL_KEY_TAB;
    case XK_Escape:
        return SOL_KEY_ESCAPE;
    case XK_Left:
        return SOL_KEY_LEFT;
    case XK_Right:
        return SOL_KEY_RIGHT;
    case XK_Up:
        return SOL_KEY_UP;
    case XK_Down:
        return SOL_KEY_DOWN;
    case XK_Home:
        return SOL_KEY_HOME;
    case XK_End:
        return SOL_KEY_END;
    case XK_Page_Up:
        return SOL_KEY_PAGE_UP;
    case XK_Page_Down:
        return SOL_KEY_PAGE_DOWN;
    case XK_minus:
        return SOL_KEY_MINUS;
    case XK_equal:
        return SOL_KEY_EQUAL;
    case XK_bracketleft:
        return SOL_KEY_LBRACKET;
    case XK_bracketright:
        return SOL_KEY_RBRACKET;
    case XK_comma:
        return SOL_KEY_COMMA;
    case XK_period:
        return SOL_KEY_PERIOD;
    case XK_slash:
        return SOL_KEY_SLASH;
    default:
        return SOL_KEY_NONE;
    }
}

static void sol__x11_push(sol_window_t *win, const sol_event_t *ev) {
    uint32_t nxt = (win->q_tail + 1u) % SOL__X11_EV_CAP;
    if (nxt == win->q_head) {
        return;
    }
    win->queue[win->q_tail] = *ev;
    win->q_tail = nxt;
}

static void sol__x11_free_image(sol_window_t *win) {
    if (win->ximg != NULL) {
        if (win->use_shm) {
            XShmDetach(win->dpy, &win->shminfo);
            win->ximg->data = NULL;
            XDestroyImage(win->ximg);
            shmdt(win->shminfo.shmaddr);
            shmctl(win->shminfo.shmid, IPC_RMID, NULL);
            win->use_shm = false;
        } else {
            free(win->ximg->data);
            win->ximg->data = NULL;
            XDestroyImage(win->ximg);
        }
        win->ximg = NULL;
    }
    win->fb_pixels = NULL;
}

static bool sol__x11_resize_image(sol_window_t *win, int32_t w, int32_t h) {
    size_t bytes;

    if (w <= 0 || h <= 0) {
        return false;
    }
    bytes = (size_t)w * (size_t)h * sizeof(uint32_t);
    sol__x11_free_image(win);

    if (XShmQueryExtension(win->dpy)) {
        XImage *img = XShmCreateImage(win->dpy, win->visual, (unsigned int)win->depth, ZPixmap,
                                      NULL, &win->shminfo, (unsigned int)w, (unsigned int)h);
        if (img != NULL) {
            win->shminfo.shmid = shmget(IPC_PRIVATE, bytes, IPC_CREAT | 0600);
            if (win->shminfo.shmid >= 0) {
                win->shminfo.shmaddr = (char *)shmat(win->shminfo.shmid, NULL, 0);
                if (win->shminfo.shmaddr != (char *)-1) {
                    int (*old_handler)(Display *, XErrorEvent *);
                    win->shminfo.readOnly = False;
                    img->data = win->shminfo.shmaddr;
                    g_xshm_err = 0;
                    old_handler = XSetErrorHandler(sol__x11_shm_err_handler);
                    XShmAttach(win->dpy, &win->shminfo);
                    XSync(win->dpy, False);
                    XSetErrorHandler(old_handler);
                    if (g_xshm_err == 0) {
                        win->ximg = img;
                        win->use_shm = true;
                        win->fb_pixels = (uint32_t *)win->shminfo.shmaddr;
                        memset(win->fb_pixels, 0, bytes);
                        sol_surface_init(&win->surface, win->fb_pixels, w, h, w);
                        return true;
                    }
                    shmdt(win->shminfo.shmaddr);
                }
                shmctl(win->shminfo.shmid, IPC_RMID, NULL);
            }
            img->data = NULL;
            XDestroyImage(img);
        }
    }

    /* Fallback to regular XImage */
    win->fb_pixels = (uint32_t *)calloc((size_t)w * (size_t)h, sizeof(uint32_t));
    if (win->fb_pixels == NULL) {
        return false;
    }
    win->ximg = XCreateImage(win->dpy, win->visual, (unsigned int)win->depth, ZPixmap, 0,
                             (char *)win->fb_pixels, (unsigned int)w, (unsigned int)h, 32, 0);
    if (win->ximg == NULL) {
        free(win->fb_pixels);
        win->fb_pixels = NULL;
        return false;
    }
    win->use_shm = false;
    sol_surface_init(&win->surface, win->fb_pixels, w, h, w);
    return true;
}

static void sol__x11_send_wm_state(sol_window_t *win, int action, Atom a1, Atom a2) {
    XEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = ClientMessage;
    ev.xclient.window = win->window;
    ev.xclient.message_type = win->atom_net_wm_state;
    ev.xclient.format = 32;
    ev.xclient.data.l[0] = action; /* 0=remove, 1=add, 2=toggle */
    ev.xclient.data.l[1] = (long)a1;
    ev.xclient.data.l[2] = (long)a2;
    ev.xclient.data.l[3] = 1;
    XSendEvent(win->dpy, RootWindow(win->dpy, win->screen), False,
               SubstructureRedirectMask | SubstructureNotifyMask, &ev);
    XFlush(win->dpy);
}

sol_window_t *sol_window_create_ex(const sol_window_desc_t *desc) {
    Display *dpy;
    sol_window_t *win;
    XSetWindowAttributes swa;
    unsigned long mask;
    int32_t wx = 0;
    int32_t wy = 0;

    if (desc == NULL || desc->width <= 0 || desc->height <= 0) {
        return NULL;
    }

    dpy = XOpenDisplay(NULL);
    if (dpy == NULL) {
        return NULL;
    }

    win = (sol_window_t *)calloc(1u, sizeof(sol_window_t));
    if (win == NULL) {
        XCloseDisplay(dpy);
        return NULL;
    }

    win->dpy = dpy;
    win->screen = DefaultScreen(dpy);
    win->flags = desc->flags;
    win->visual = DefaultVisual(dpy, win->screen);
    win->depth = DefaultDepth(dpy, win->screen);

    memset(&swa, 0, sizeof(swa));
    mask = CWEventMask | CWBackPixel | CWBorderPixel;

    if ((desc->flags & SOL_WIN_TRANSPARENT) != 0u) {
        XVisualInfo vi;
        if (XMatchVisualInfo(dpy, win->screen, 32, TrueColor, &vi)) {
            win->visual = vi.visual;
            win->depth = 32;
            win->colormap =
                XCreateColormap(dpy, RootWindow(dpy, win->screen), win->visual, AllocNone);
            win->owns_colormap = true;
            swa.colormap = win->colormap;
            mask |= CWColormap;
        }
    }

    swa.background_pixel = 0u;
    swa.border_pixel = 0u;
    swa.event_mask = ExposureMask | KeyPressMask | KeyReleaseMask | ButtonPressMask |
                     ButtonReleaseMask | PointerMotionMask | StructureNotifyMask | FocusChangeMask;

    if (desc->x == SOL_WINDOW_POS_CENTERED) {
        wx = (DisplayWidth(dpy, win->screen) - desc->width) / 2;
    } else if (desc->x != SOL_WINDOW_POS_DEFAULT) {
        wx = desc->x;
    }
    if (desc->y == SOL_WINDOW_POS_CENTERED) {
        wy = (DisplayHeight(dpy, win->screen) - desc->height) / 2;
    } else if (desc->y != SOL_WINDOW_POS_DEFAULT) {
        wy = desc->y;
    }

    win->window = XCreateWindow(dpy, RootWindow(dpy, win->screen), wx, wy,
                                (unsigned int)desc->width, (unsigned int)desc->height, 0u,
                                win->depth, InputOutput, win->visual, mask, &swa);
    if (win->window == None) {
        sol_window_destroy(win);
        return NULL;
    }

    win->gc = XCreateGC(dpy, win->window, 0u, NULL);

    /* Atoms */
    win->wm_delete = XInternAtom(dpy, "WM_DELETE_WINDOW", False);
    win->atom_clipboard = XInternAtom(dpy, "CLIPBOARD", False);
    win->atom_utf8 = XInternAtom(dpy, "UTF8_STRING", False);
    win->atom_targets = XInternAtom(dpy, "TARGETS", False);
    win->atom_net_wm_state = XInternAtom(dpy, "_NET_WM_STATE", False);
    win->atom_above = XInternAtom(dpy, "_NET_WM_STATE_ABOVE", False);
    win->atom_max_v = XInternAtom(dpy, "_NET_WM_STATE_MAXIMIZED_VERT", False);
    win->atom_max_h = XInternAtom(dpy, "_NET_WM_STATE_MAXIMIZED_HORZ", False);
    win->atom_skip_tb = XInternAtom(dpy, "_NET_WM_STATE_SKIP_TASKBAR", False);
    win->atom_skip_pg = XInternAtom(dpy, "_NET_WM_STATE_SKIP_PAGER", False);
    win->atom_motif = XInternAtom(dpy, "_MOTIF_WM_HINTS", False);
    win->atom_win_opac = XInternAtom(dpy, "_NET_WM_WINDOW_OPACITY", False);
    XSetWMProtocols(dpy, win->window, &win->wm_delete, 1);

    if ((desc->flags & SOL_WIN_BORDERLESS) != 0u) {
        long hints[5] = {2L, 0L, 0L, 0L, 0L};
        XChangeProperty(dpy, win->window, win->atom_motif, win->atom_motif, 32, PropModeReplace,
                        (unsigned char *)hints, 5);
    }
    if ((desc->flags & SOL_WIN_RESIZABLE) == 0u) {
        XSizeHints *sh = XAllocSizeHints();
        if (sh != NULL) {
            sh->flags = PMinSize | PMaxSize;
            sh->min_width = desc->width;
            sh->max_width = desc->width;
            sh->min_height = desc->height;
            sh->max_height = desc->height;
            XSetWMNormalHints(dpy, win->window, sh);
            XFree(sh);
        }
    }

    sol_window_set_title(win, (desc->title != NULL) ? desc->title : "SolsticeSFG");

    /* Hidden cursor pixmap */
    {
        XColor black;
        char empty_bits[1] = {0};
        Pixmap empty = XCreateBitmapFromData(dpy, win->window, empty_bits, 1u, 1u);
        memset(&black, 0, sizeof(black));
        win->hidden_cursor = XCreatePixmapCursor(dpy, empty, empty, &black, &black, 0, 0);
        XFreePixmap(dpy, empty);
    }

    win->xim = XOpenIM(dpy, NULL, NULL, NULL);
    if (win->xim != NULL) {
        win->xic = XCreateIC(win->xim, XNInputStyle, XIMPreeditNothing | XIMStatusNothing,
                             XNClientWindow, win->window, XNFocusWindow, win->window, NULL);
    }

    if (!sol__x11_resize_image(win, desc->width, desc->height)) {
        sol_window_destroy(win);
        return NULL;
    }

    XMapWindow(dpy, win->window);
    win->mapped = true;

    if ((desc->flags & SOL_WIN_TOPMOST) != 0u) {
        sol__x11_send_wm_state(win, 1, win->atom_above, None);
    }
    if ((desc->flags & SOL_WIN_TOOLWINDOW) != 0u) {
        sol__x11_send_wm_state(win, 1, win->atom_skip_tb, win->atom_skip_pg);
    }
    if ((desc->flags & SOL_WIN_MAXIMIZED) != 0u) {
        sol__x11_send_wm_state(win, 1, win->atom_max_h, win->atom_max_v);
    }

    XFlush(dpy);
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
    sol__x11_free_image(win);
    if (win->xic != NULL) {
        XDestroyIC(win->xic);
    }
    if (win->xim != NULL) {
        XCloseIM(win->xim);
    }
    if (win->hidden_cursor != None) {
        XFreeCursor(win->dpy, win->hidden_cursor);
    }
    if (win->gc != NULL) {
        XFreeGC(win->dpy, win->gc);
    }
    if (win->window != None) {
        XDestroyWindow(win->dpy, win->window);
    }
    if (win->owns_colormap) {
        XFreeColormap(win->dpy, win->colormap);
    }
    if (win->dpy != NULL) {
        XCloseDisplay(win->dpy);
    }
    free(win);
}

void sol_window_set_title(sol_window_t *win, const char *title) {
    if (win != NULL && win->dpy != NULL && win->window != None && title != NULL) {
        Atom net_name = XInternAtom(win->dpy, "_NET_WM_NAME", False);
        char tmp_title[256];
        snprintf(tmp_title, sizeof(tmp_title), "%s", title);
        XStoreName(win->dpy, win->window, tmp_title);
        XChangeProperty(win->dpy, win->window, net_name, win->atom_utf8, 8, PropModeReplace,
                        (unsigned char *)tmp_title, (int)strlen(tmp_title));
        XFlush(win->dpy);
    }
}

void sol_window_set_paint_cb(sol_window_t *win, sol_paint_fn cb, void *user_data) {
    if (win != NULL) {
        win->paint_cb = cb;
        win->paint_user = user_data;
    }
}

void sol_window_set_pos(sol_window_t *win, int32_t x, int32_t y) {
    if (win != NULL && win->dpy != NULL) {
        XMoveWindow(win->dpy, win->window, x, y);
        XFlush(win->dpy);
    }
}

void sol_window_get_pos(const sol_window_t *win, int32_t *out_x, int32_t *out_y) {
    int x = 0;
    int y = 0;
    Window child = None;
    if (win != NULL && win->dpy != NULL) {
        XTranslateCoordinates(win->dpy, win->window, RootWindow(win->dpy, win->screen), 0, 0, &x,
                              &y, &child);
    }
    if (out_x != NULL) {
        *out_x = (int32_t)x;
    }
    if (out_y != NULL) {
        *out_y = (int32_t)y;
    }
}

void sol_window_set_size(sol_window_t *win, int32_t width, int32_t height) {
    if (win != NULL && win->dpy != NULL && width > 0 && height > 0) {
        XResizeWindow(win->dpy, win->window, (unsigned int)width, (unsigned int)height);
        XFlush(win->dpy);
    }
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
    if (win != NULL && win->dpy != NULL) {
        XMapWindow(win->dpy, win->window);
        XFlush(win->dpy);
    }
}

void sol_window_hide(sol_window_t *win) {
    if (win != NULL && win->dpy != NULL) {
        XUnmapWindow(win->dpy, win->window);
        XFlush(win->dpy);
    }
}

void sol_window_focus(sol_window_t *win) {
    if (win != NULL && win->dpy != NULL) {
        XRaiseWindow(win->dpy, win->window);
        XSetInputFocus(win->dpy, win->window, RevertToParent, CurrentTime);
        XFlush(win->dpy);
    }
}

void sol_window_minimize(sol_window_t *win) {
    if (win != NULL && win->dpy != NULL) {
        XIconifyWindow(win->dpy, win->window, win->screen);
        XFlush(win->dpy);
    }
}

void sol_window_maximize(sol_window_t *win) {
    if (win != NULL && win->dpy != NULL) {
        sol__x11_send_wm_state(win, 1, win->atom_max_h, win->atom_max_v);
    }
}

void sol_window_restore(sol_window_t *win) {
    if (win != NULL && win->dpy != NULL) {
        sol__x11_send_wm_state(win, 0, win->atom_max_h, win->atom_max_v);
        XMapWindow(win->dpy, win->window);
        XFlush(win->dpy);
    }
}

void sol_window_set_fullscreen(sol_window_t *win, bool fullscreen) {
    if (win != NULL && win->dpy != NULL) {
        Atom fs = XInternAtom(win->dpy, "_NET_WM_STATE_FULLSCREEN", False);
        win->fullscreen = fullscreen;
        sol__x11_send_wm_state(win, fullscreen ? 1 : 0, fs, None);
    }
}

bool sol_window_is_fullscreen(const sol_window_t *win) {
    return (win != NULL) ? win->fullscreen : false;
}

void sol_window_set_topmost(sol_window_t *win, bool topmost) {
    if (win != NULL && win->dpy != NULL) {
        sol__x11_send_wm_state(win, topmost ? 1 : 0, win->atom_above, None);
    }
}

void sol_window_set_click_through(sol_window_t *win, bool click_through) {
    (void)win;
    (void)click_through;
}

void sol_window_set_opacity(sol_window_t *win, uint8_t alpha) {
    if (win != NULL && win->dpy != NULL) {
        unsigned long val = ((unsigned long)alpha * 0xFFFFFFFFul) / 255ul;
        XChangeProperty(win->dpy, win->window, win->atom_win_opac, XA_CARDINAL, 32, PropModeReplace,
                        (unsigned char *)&val, 1);
        XFlush(win->dpy);
    }
}

void sol_window_set_cursor(sol_window_t *win, sol_cursor_t cursor) {
    unsigned int shape = XC_left_ptr;
    Cursor cur;
    if (win == NULL || win->dpy == NULL || win->cursor == cursor) {
        return;
    }
    win->cursor = cursor;
    if (cursor == SOL_CURSOR_HIDDEN) {
        XDefineCursor(win->dpy, win->window, win->hidden_cursor);
        XFlush(win->dpy);
        return;
    }
    switch (cursor) {
    case SOL_CURSOR_IBEAM:
        shape = XC_xterm;
        break;
    case SOL_CURSOR_HAND:
        shape = XC_hand2;
        break;
    case SOL_CURSOR_CROSSHAIR:
        shape = XC_crosshair;
        break;
    case SOL_CURSOR_RESIZE_NS:
        shape = XC_sb_v_double_arrow;
        break;
    case SOL_CURSOR_RESIZE_EW:
        shape = XC_sb_h_double_arrow;
        break;
    case SOL_CURSOR_RESIZE_NWSE:
        shape = XC_bottom_right_corner;
        break;
    case SOL_CURSOR_RESIZE_NESW:
        shape = XC_bottom_left_corner;
        break;
    case SOL_CURSOR_MOVE:
        shape = XC_fleur;
        break;
    default:
        shape = XC_left_ptr;
        break;
    }
    cur = XCreateFontCursor(win->dpy, shape);
    XDefineCursor(win->dpy, win->window, cur);
    XFreeCursor(win->dpy, cur);
    XFlush(win->dpy);
}

int32_t sol_window_get_dpi_scale_pct(const sol_window_t *win) {
    if (win != NULL && win->dpy != NULL) {
        double px = (double)DisplayWidth(win->dpy, win->screen);
        double mm = (double)DisplayWidthMM(win->dpy, win->screen);
        if (mm > 0.0) {
            int32_t dpi = (int32_t)((px * 25.4) / mm + 0.5);
            int32_t pct = (dpi * 100 + 48) / 96;
            if (pct >= 75 && pct <= 400) {
                return pct;
            }
        }
    }
    return 100;
}

static void sol__x11_handle_selection_req(sol_window_t *win, const XSelectionRequestEvent *req) {
    XEvent resp;
    memset(&resp, 0, sizeof(resp));
    resp.xselection.type = SelectionNotify;
    resp.xselection.display = req->display;
    resp.xselection.requestor = req->requestor;
    resp.xselection.selection = req->selection;
    resp.xselection.target = req->target;
    resp.xselection.property = req->property;
    resp.xselection.time = req->time;

    if (req->target == win->atom_targets) {
        Atom list[2] = {win->atom_utf8, XA_STRING};
        XChangeProperty(win->dpy, req->requestor, req->property, XA_ATOM, 32, PropModeReplace,
                        (unsigned char *)list, 2);
    } else if (req->target == win->atom_utf8 || req->target == XA_STRING) {
        XChangeProperty(win->dpy, req->requestor, req->property, req->target, 8, PropModeReplace,
                        (unsigned char *)win->clipboard, (int)win->clipboard_len);
    } else {
        resp.xselection.property = None;
    }

    XSendEvent(win->dpy, req->requestor, False, 0L, &resp);
    XFlush(win->dpy);
}

bool sol_window_poll_event(sol_window_t *win, sol_event_t *out_ev) {
    XEvent xev;

    if (win == NULL || win->dpy == NULL || out_ev == NULL) {
        return false;
    }

    while (win->q_head == win->q_tail && XPending(win->dpy) > 0) {
        XNextEvent(win->dpy, &xev);
        if (XFilterEvent(&xev, None)) {
            continue;
        }

        switch (xev.type) {
        case ClientMessage:
            if ((Atom)xev.xclient.data.l[0] == win->wm_delete) {
                sol_event_t ev;
                memset(&ev, 0, sizeof(ev));
                ev.type = SOL_EVENT_QUIT;
                sol__x11_push(win, &ev);
            }
            break;

        case SelectionRequest:
            sol__x11_handle_selection_req(win, &xev.xselectionrequest);
            break;

        case ConfigureNotify:
            if (xev.xconfigure.width > 0 && xev.xconfigure.height > 0 &&
                (xev.xconfigure.width != win->surface.width ||
                 xev.xconfigure.height != win->surface.height)) {
                if (sol__x11_resize_image(win, xev.xconfigure.width, xev.xconfigure.height)) {
                    sol_event_t ev;
                    memset(&ev, 0, sizeof(ev));
                    ev.type = SOL_EVENT_RESIZE;
                    ev.width = xev.xconfigure.width;
                    ev.height = xev.xconfigure.height;
                    sol__x11_push(win, &ev);
                    if (win->paint_cb != NULL) {
                        win->paint_cb(win, win->paint_user);
                    }
                }
            }
            break;

        case Expose:
            if (xev.xexpose.count == 0 && win->paint_cb != NULL) {
                win->paint_cb(win, win->paint_user);
            }
            break;

        case FocusIn:
        case FocusOut: {
            sol_event_t ev;
            memset(&ev, 0, sizeof(ev));
            ev.type = SOL_EVENT_FOCUS;
            ev.focused = (xev.type == FocusIn);
            sol__x11_push(win, &ev);
            break;
        }

        case MotionNotify: {
            sol_event_t ev;
            memset(&ev, 0, sizeof(ev));
            ev.type = SOL_EVENT_MOUSE_MOVE;
            ev.x = xev.xmotion.x;
            ev.y = xev.xmotion.y;
            sol__x11_push(win, &ev);
            break;
        }

        case ButtonPress:
        case ButtonRelease:
            if (xev.type == ButtonPress && (xev.xbutton.button == 4u || xev.xbutton.button == 5u)) {
                sol_event_t ev;
                memset(&ev, 0, sizeof(ev));
                ev.type = SOL_EVENT_MOUSE_WHEEL;
                ev.x = xev.xbutton.x;
                ev.y = xev.xbutton.y;
                ev.wheel_delta = (xev.xbutton.button == 4u) ? 1 : -1;
                sol__x11_push(win, &ev);
            } else if (xev.xbutton.button >= 1u && xev.xbutton.button <= 3u) {
                sol_event_t ev;
                memset(&ev, 0, sizeof(ev));
                ev.type = (xev.type == ButtonPress) ? SOL_EVENT_MOUSE_DOWN : SOL_EVENT_MOUSE_UP;
                ev.x = xev.xbutton.x;
                ev.y = xev.xbutton.y;
                ev.button = (xev.xbutton.button == 1u)
                                ? SOL_MOUSE_LEFT
                                : ((xev.xbutton.button == 3u) ? SOL_MOUSE_RIGHT : SOL_MOUSE_MIDDLE);
                sol__x11_push(win, &ev);
            }
            break;

        case KeyPress:
        case KeyRelease: {
            KeySym ks = XLookupKeysym(&xev.xkey, 0);
            sol_event_t ev;
            memset(&ev, 0, sizeof(ev));
            ev.type = (xev.type == KeyPress) ? SOL_EVENT_KEY_DOWN : SOL_EVENT_KEY_UP;
            ev.keycode = (uint32_t)ks;
            ev.key = sol__x11_map_keysym(ks);
            ev.mods = sol__x11_mods(xev.xkey.state);
            sol__x11_push(win, &ev);

            if (xev.type == KeyPress && (ev.mods & SOL_MOD_CTRL) == 0u) {
                char buf[16];
                int n = 0;
                Status st = 0;
                if (win->xic != NULL) {
                    n = Xutf8LookupString(win->xic, &xev.xkey, buf, (int)sizeof(buf) - 1, NULL,
                                          &st);
                } else {
                    n = XLookupString(&xev.xkey, buf, (int)sizeof(buf) - 1, NULL, NULL);
                }
                if (n > 0 && (unsigned char)buf[0] >= 32u && (unsigned char)buf[0] != 127u) {
                    sol_event_t tev;
                    size_t copy_n =
                        ((size_t)n <= sizeof(tev.text_utf8)) ? (size_t)n : sizeof(tev.text_utf8);
                    memset(&tev, 0, sizeof(tev));
                    tev.type = SOL_EVENT_TEXT_INPUT;
                    memcpy(tev.text_utf8, buf, copy_n);
                    tev.text_len = (uint8_t)copy_n;
                    sol__x11_push(win, &tev);
                }
            }
            break;
        }

        default:
            break;
        }
    }

    if (win->q_head == win->q_tail) {
        return false;
    }
    *out_ev = win->queue[win->q_head];
    win->q_head = (win->q_head + 1u) % SOL__X11_EV_CAP;
    return true;
}

bool sol_x11_get_window(const sol_window_t *win, Display **display, Window *window) {
    if (win == NULL || display == NULL || window == NULL) {
        return false;
    }
    *display = win->dpy;
    *window = win->window;
    return *display != NULL && *window != None;
}

sol_surface_t *sol_window_surface(sol_window_t *win) {
    return (win != NULL) ? &win->surface : NULL;
}

void sol_window_present(sol_window_t *win) {
    if (win == NULL || win->dpy == NULL || win->ximg == NULL) {
        return;
    }
    if (win->use_shm) {
        XShmPutImage(win->dpy, win->window, win->gc, win->ximg, 0, 0, 0, 0,
                     (unsigned int)win->surface.width, (unsigned int)win->surface.height, False);
    } else {
        XPutImage(win->dpy, win->window, win->gc, win->ximg, 0, 0, 0, 0,
                  (unsigned int)win->surface.width, (unsigned int)win->surface.height);
    }
    XFlush(win->dpy);
}

void sol_window_present_rect(sol_window_t *win, sol_rect_t dirty) {
    sol_rect_t r;
    if (win == NULL || win->dpy == NULL || win->ximg == NULL) {
        return;
    }
    r = sol_rect_intersect(SOL_RECT(0, 0, win->surface.width, win->surface.height), dirty);
    if (r.w <= 0 || r.h <= 0) {
        return;
    }
    if (win->use_shm) {
        XShmPutImage(win->dpy, win->window, win->gc, win->ximg, r.x, r.y, r.x, r.y,
                     (unsigned int)r.w, (unsigned int)r.h, False);
    } else {
        XPutImage(win->dpy, win->window, win->gc, win->ximg, r.x, r.y, r.x, r.y, (unsigned int)r.w,
                  (unsigned int)r.h);
    }
    XFlush(win->dpy);
}

size_t sol_window_get_clipboard(sol_window_t *win, char *dst, size_t dst_cap) {
    Window owner;
    Atom prop;
    XEvent ev;
    int tries = 0;

    if (win == NULL || win->dpy == NULL || dst == NULL || dst_cap == 0u) {
        return 0u;
    }
    dst[0] = '\0';

    owner = XGetSelectionOwner(win->dpy, win->atom_clipboard);
    if (owner == None) {
        return 0u;
    }
    if (owner == win->window) {
        size_t n = (win->clipboard_len < dst_cap) ? win->clipboard_len : (dst_cap - 1u);
        memcpy(dst, win->clipboard, n);
        dst[n] = '\0';
        return n;
    }

    prop = XInternAtom(win->dpy, "SOL_CLIP_PROP", False);
    XConvertSelection(win->dpy, win->atom_clipboard, win->atom_utf8, prop, win->window,
                      CurrentTime);
    XFlush(win->dpy);

    while (tries++ < 25) {
        if (XCheckTypedWindowEvent(win->dpy, win->window, SelectionNotify, &ev)) {
            if (ev.xselection.property != None) {
                Atom actual_type = None;
                int actual_fmt = 0;
                unsigned long nitems = 0ul;
                unsigned long bytes_after = 0ul;
                unsigned char *data = NULL;
                if (XGetWindowProperty(win->dpy, win->window, prop, 0L, (long)(dst_cap / 4u + 1u),
                                       True, AnyPropertyType, &actual_type, &actual_fmt, &nitems,
                                       &bytes_after, &data) == Success &&
                    data != NULL) {
                    size_t n = (nitems < dst_cap) ? (size_t)nitems : (dst_cap - 1u);
                    memcpy(dst, data, n);
                    dst[n] = '\0';
                    XFree(data);
                    return n;
                }
            }
            break;
        }
        sol_sleep_ms(2u);
    }
    return 0u;
}

void sol_window_set_clipboard(sol_window_t *win, const char *utf8, size_t byte_len) {
    size_t n;
    if (win == NULL || win->dpy == NULL || utf8 == NULL) {
        return;
    }
    n = (byte_len < SOL__X11_CLIP_CAP) ? byte_len : (SOL__X11_CLIP_CAP - 1u);
    if (n > 0u) {
        memcpy(win->clipboard, utf8, n);
    }
    win->clipboard[n] = '\0';
    win->clipboard_len = n;
    XSetSelectionOwner(win->dpy, win->atom_clipboard, win->window, CurrentTime);
    XFlush(win->dpy);
}

int32_t sol_backend_get_display_count(void) {
    Display *dpy = XOpenDisplay(NULL);
    int32_t cnt = 1;
    if (dpy != NULL) {
        cnt = (int32_t)ScreenCount(dpy);
        XCloseDisplay(dpy);
    }
    return (cnt > 0) ? cnt : 1;
}

bool sol_backend_get_display_bounds(int32_t index, sol_rect_t *out_bounds,
                                    sol_rect_t *out_work_area) {
    Display *dpy;
    int32_t w;
    int32_t h;
    if (index < 0) {
        return false;
    }
    dpy = XOpenDisplay(NULL);
    if (dpy == NULL) {
        return false;
    }
    if (index >= ScreenCount(dpy)) {
        XCloseDisplay(dpy);
        return false;
    }
    w = (int32_t)DisplayWidth(dpy, index);
    h = (int32_t)DisplayHeight(dpy, index);
    XCloseDisplay(dpy);

    if (out_bounds != NULL) {
        *out_bounds = SOL_RECT(0, 0, w, h);
    }
    if (out_work_area != NULL) {
        *out_work_area = SOL_RECT(0, 0, w, h);
    }
    return true;
}

bool sol_backend_get_cursor_screen_pos(int32_t *out_x, int32_t *out_y) {
    Display *dpy = XOpenDisplay(NULL);
    Window root_ret;
    Window child_ret;
    int rx = 0;
    int ry = 0;
    int wx = 0;
    int wy = 0;
    unsigned int mask = 0u;
    bool ok = false;

    if (dpy != NULL) {
        if (XQueryPointer(dpy, DefaultRootWindow(dpy), &root_ret, &child_ret, &rx, &ry, &wx, &wy,
                          &mask)) {
            ok = true;
        }
        XCloseDisplay(dpy);
    }
    if (ok) {
        if (out_x != NULL) {
            *out_x = (int32_t)rx;
        }
        if (out_y != NULL) {
            *out_y = (int32_t)ry;
        }
    }
    return ok;
}

bool sol_backend_capture_screen(sol_surface_t *dst_surf, sol_rect_t screen_rect) {
    Display *dpy;
    XImage *img;
    int32_t w;
    int32_t h;
    int32_t y;
    int32_t x;

    if (dst_surf == NULL || dst_surf->pixels == NULL || screen_rect.w <= 0 || screen_rect.h <= 0) {
        return false;
    }
    dpy = XOpenDisplay(NULL);
    if (dpy == NULL) {
        return false;
    }
    w = (screen_rect.w < dst_surf->width) ? screen_rect.w : dst_surf->width;
    h = (screen_rect.h < dst_surf->height) ? screen_rect.h : dst_surf->height;
    img = XGetImage(dpy, DefaultRootWindow(dpy), screen_rect.x, screen_rect.y, (unsigned int)w,
                    (unsigned int)h, AllPlanes, ZPixmap);
    if (img == NULL) {
        XCloseDisplay(dpy);
        return false;
    }
    for (y = 0; y < h; ++y) {
        uint32_t *d_row = dst_surf->pixels + (size_t)y * (size_t)dst_surf->stride;
        for (x = 0; x < w; ++x) {
            d_row[x] = 0xFF000000u | (uint32_t)XGetPixel(img, x, y);
        }
    }
    XDestroyImage(img);
    XCloseDisplay(dpy);
    return true;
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
