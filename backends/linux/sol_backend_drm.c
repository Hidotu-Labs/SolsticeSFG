/*
 * SolsticeSFG - Linux / FreeBSD / EquantOS Direct KMS/DRM + evdev Backend (Phase 7.3 & 7.6)
 * Double-buffered dumb buffers with VSync page flipping and virtual-GPU fallback.
 * Link with: -ldrm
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

#include <poll.h>
#include <sys/mman.h>
#if defined(__clang__)
    #pragma clang diagnostic push
    #pragma clang diagnostic ignored "-Wc11-extensions"
#endif
#include <xf86drm.h>
#include <xf86drmMode.h>
#if defined(__clang__)
    #pragma clang diagnostic pop
#endif
#include "sol_linux_evdev.h"

#define SOL__DRM_CLIP_CAP 1024
static sol_window_t *g_drm_active_win = NULL;

typedef struct sol_drm_buf {
    uint32_t fb_id;
    uint32_t handle;
    uint32_t pitch;
    uint64_t size;
    uint8_t *map;
} sol_drm_buf_t;

struct sol_window {
    int drm_fd;
    uint32_t conn_id;
    uint32_t crtc_id;
    drmModeModeInfo mode;
    drmModeCrtc *saved_crtc;

    sol_drm_buf_t bufs[2];
    int front_idx;
    bool flip_pending;

    uint32_t *back_pixels;
    sol_surface_t surface;
    sol_evdev_ctx_t evdev;

    sol_cursor_t cursor;
    sol_paint_fn paint_cb;
    void *paint_user;
    char clipboard[SOL__DRM_CLIP_CAP];
    size_t clipboard_len;
    bool fullscreen;
};

static void sol__drm_page_flip_cb(int fd, unsigned int frame, unsigned int sec, unsigned int usec,
                                  void *data) {
    sol_window_t *win = (sol_window_t *)data;
    (void)fd;
    (void)frame;
    (void)sec;
    (void)usec;
    if (win != NULL) {
        win->flip_pending = false;
    }
}

static bool sol__drm_create_buf(int fd, uint32_t w, uint32_t h, sol_drm_buf_t *out) {
    struct drm_mode_create_dumb creq;
    struct drm_mode_map_dumb mreq;
    struct drm_mode_destroy_dumb dreq;

    memset(out, 0, sizeof(*out));
    memset(&creq, 0, sizeof(creq));
    creq.width = w;
    creq.height = h;
    creq.bpp = 32u;

    if (drmIoctl(fd, DRM_IOCTL_MODE_CREATE_DUMB, &creq) < 0) {
        return false;
    }
    out->handle = creq.handle;
    out->pitch = creq.pitch;
    out->size = creq.size;

    if (drmModeAddFB(fd, w, h, 24u, 32u, out->pitch, out->handle, &out->fb_id) != 0) {
        goto fail_dumb;
    }

    memset(&mreq, 0, sizeof(mreq));
    mreq.handle = out->handle;
    if (drmIoctl(fd, DRM_IOCTL_MODE_MAP_DUMB, &mreq) < 0) {
        goto fail_fb;
    }

    out->map = (uint8_t *)mmap(NULL, (size_t)out->size, PROT_READ | PROT_WRITE, MAP_SHARED, fd,
                               (off_t)mreq.offset);
    if (out->map == MAP_FAILED) {
        out->map = NULL;
        goto fail_fb;
    }

    memset(out->map, 0, (size_t)out->size);
    return true;

fail_fb:
    drmModeRmFB(fd, out->fb_id);
fail_dumb:
    memset(&dreq, 0, sizeof(dreq));
    dreq.handle = out->handle;
    drmIoctl(fd, DRM_IOCTL_MODE_DESTROY_DUMB, &dreq);
    return false;
}

static void sol__drm_destroy_buf(int fd, sol_drm_buf_t *buf) {
    struct drm_mode_destroy_dumb dreq;
    if (buf->map != NULL) {
        munmap(buf->map, (size_t)buf->size);
        buf->map = NULL;
    }
    if (buf->fb_id != 0u) {
        drmModeRmFB(fd, buf->fb_id);
        buf->fb_id = 0u;
    }
    if (buf->handle != 0u) {
        memset(&dreq, 0, sizeof(dreq));
        dreq.handle = buf->handle;
        drmIoctl(fd, DRM_IOCTL_MODE_DESTROY_DUMB, &dreq);
        buf->handle = 0u;
    }
}

static bool sol__drm_find_display(int fd, uint32_t *out_conn, uint32_t *out_crtc,
                                  drmModeModeInfo *out_mode) {
    drmModeRes *res = drmModeGetResources(fd);
    int i;
    if (res == NULL) {
        return false;
    }

    for (i = 0; i < res->count_connectors; ++i) {
        drmModeConnector *conn = drmModeGetConnector(fd, res->connectors[i]);
        if (conn == NULL) {
            continue;
        }
        if (conn->connection == DRM_MODE_CONNECTED && conn->count_modes > 0) {
            int m;
            drmModeEncoder *enc = NULL;
            uint32_t crtc_id = 0u;

            *out_mode = conn->modes[0];
            for (m = 0; m < conn->count_modes; ++m) {
                if ((conn->modes[m].type & DRM_MODE_TYPE_PREFERRED) != 0u) {
                    *out_mode = conn->modes[m];
                    break;
                }
            }

            if (conn->encoder_id != 0u) {
                enc = drmModeGetEncoder(fd, conn->encoder_id);
            }
            if (enc != NULL) {
                crtc_id = enc->crtc_id;
                drmModeFreeEncoder(enc);
            }
            if (crtc_id == 0u && res->count_crtcs > 0) {
                crtc_id = res->crtcs[0];
            }
            if (crtc_id != 0u) {
                *out_conn = conn->connector_id;
                *out_crtc = crtc_id;
                drmModeFreeConnector(conn);
                drmModeFreeResources(res);
                return true;
            }
        }
        drmModeFreeConnector(conn);
    }

    drmModeFreeResources(res);
    return false;
}

sol_window_t *sol_window_create_ex(const sol_window_desc_t *desc) {
    sol_window_t *win;
    int card;
    uint32_t w;
    uint32_t h;
    (void)desc;

    win = (sol_window_t *)calloc(1u, sizeof(sol_window_t));
    if (win == NULL) {
        return NULL;
    }
    win->drm_fd = -1;

    for (card = 0; card < 4; ++card) {
        char path[32];
        int fd;
        uint64_t has_dumb = 0u;

        snprintf(path, sizeof(path), "/dev/dri/card%d", card);
        fd = open(path, O_RDWR | O_CLOEXEC);
        if (fd < 0) {
            continue;
        }
        if (drmGetCap(fd, DRM_CAP_DUMB_BUFFER, &has_dumb) == 0 && has_dumb != 0u &&
            sol__drm_find_display(fd, &win->conn_id, &win->crtc_id, &win->mode)) {
            win->drm_fd = fd;
            break;
        }
        close(fd);
    }

    if (win->drm_fd < 0) {
        free(win);
        return NULL;
    }

    w = win->mode.hdisplay;
    h = win->mode.vdisplay;
    win->saved_crtc = drmModeGetCrtc(win->drm_fd, win->crtc_id);

    if (!sol__drm_create_buf(win->drm_fd, w, h, &win->bufs[0]) ||
        !sol__drm_create_buf(win->drm_fd, w, h, &win->bufs[1])) {
        sol_window_destroy(win);
        return NULL;
    }

    if (drmModeSetCrtc(win->drm_fd, win->crtc_id, win->bufs[0].fb_id, 0u, 0u, &win->conn_id, 1,
                       &win->mode) != 0) {
        sol_window_destroy(win);
        return NULL;
    }

    win->back_pixels = (uint32_t *)calloc((size_t)w * (size_t)h, sizeof(uint32_t));
    if (win->back_pixels == NULL || sol_surface_init(&win->surface, win->back_pixels, (int32_t)w,
                                                     (int32_t)h, (int32_t)w) != SOL_OK) {
        sol_window_destroy(win);
        return NULL;
    }

    sol_evdev_init(&win->evdev, (int32_t)w, (int32_t)h);
    g_drm_active_win = win;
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
    if (win == g_drm_active_win) {
        g_drm_active_win = NULL;
    }
    if (win == NULL) {
        return;
    }
    sol_evdev_shutdown(&win->evdev);
    if (win->drm_fd >= 0 && win->saved_crtc != NULL) {
        drmModeSetCrtc(win->drm_fd, win->saved_crtc->crtc_id, win->saved_crtc->buffer_id,
                       win->saved_crtc->x, win->saved_crtc->y, &win->conn_id, 1,
                       &win->saved_crtc->mode);
        drmModeFreeCrtc(win->saved_crtc);
    }
    sol__drm_destroy_buf(win->drm_fd, &win->bufs[0]);
    sol__drm_destroy_buf(win->drm_fd, &win->bufs[1]);
    free(win->back_pixels);
    if (win->drm_fd >= 0) {
        close(win->drm_fd);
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

static void sol__drm_wait_flip(sol_window_t *win) {
    drmEventContext evctx;
    memset(&evctx, 0, sizeof(evctx));
    evctx.version = 2;
    evctx.page_flip_handler = sol__drm_page_flip_cb;

    while (win->flip_pending) {
        struct pollfd pfd;
        pfd.fd = win->drm_fd;
        pfd.events = POLLIN;
        pfd.revents = 0;
        if (poll(&pfd, 1, 50) <= 0) {
            win->flip_pending = false;
            break;
        }
        if ((pfd.revents & POLLIN) != 0) {
            drmHandleEvent(win->drm_fd, &evctx);
        }
    }
}

void sol_window_present(sol_window_t *win) {
    int back_idx;
    sol_drm_buf_t *dst_buf;

    if (win == NULL || win->drm_fd < 0 || win->surface.pixels == NULL) {
        return;
    }

    if (win->flip_pending) {
        sol__drm_wait_flip(win);
    }

    back_idx = win->front_idx ^ 1;
    dst_buf = &win->bufs[back_idx];
    sol_present_to_buffer(dst_buf->map, (int32_t)dst_buf->pitch, SOL_FMT_XRGB8888, &win->surface,
                          false);

    win->flip_pending = true;
    if (drmModePageFlip(win->drm_fd, win->crtc_id, dst_buf->fb_id, DRM_MODE_PAGE_FLIP_EVENT, win) ==
        0) {
        win->front_idx = back_idx;
        sol__drm_wait_flip(win);
    } else {
        /* Fallback for virtual GPUs (simpledrm / bochs-drm) without page-flip */
        win->flip_pending = false;
        drmModeSetCrtc(win->drm_fd, win->crtc_id, dst_buf->fb_id, 0u, 0u, &win->conn_id, 1,
                       &win->mode);
        drmModeDirtyFB(win->drm_fd, dst_buf->fb_id, NULL, 0u);
        win->front_idx = back_idx;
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
    n = (byte_len < SOL__DRM_CLIP_CAP) ? byte_len : (SOL__DRM_CLIP_CAP - 1u);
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
    if (index != 0 || g_drm_active_win == NULL) {
        return false;
    }
    r = SOL_RECT(0, 0, (int32_t)g_drm_active_win->mode.hdisplay,
                 (int32_t)g_drm_active_win->mode.vdisplay);
    if (out_bounds != NULL) {
        *out_bounds = r;
    }
    if (out_work_area != NULL) {
        *out_work_area = r;
    }
    return true;
}

bool sol_backend_get_cursor_screen_pos(int32_t *out_x, int32_t *out_y) {
    if (g_drm_active_win == NULL) {
        return false;
    }
    if (out_x != NULL) {
        *out_x = g_drm_active_win->evdev.mouse_x;
    }
    if (out_y != NULL) {
        *out_y = g_drm_active_win->evdev.mouse_y;
    }
    return true;
}

bool sol_backend_capture_screen(sol_surface_t *dst_surf, sol_rect_t screen_rect) {
    if (g_drm_active_win == NULL || dst_surf == NULL || dst_surf->pixels == NULL) {
        return false;
    }
    sol_blit_rect(dst_surf, 0, 0, &g_drm_active_win->surface, screen_rect, SOL_BLEND_NONE);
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
