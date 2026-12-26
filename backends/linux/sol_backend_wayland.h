/*
 * SolsticeSFG - Wayland native handle access
 * SPDX-License-Identifier: Zlib OR MIT
 */

#ifndef SOL_BACKEND_WAYLAND_H
#define SOL_BACKEND_WAYLAND_H

#include <wayland-client.h>
#include "../sol_backend.h"

#ifdef __cplusplus
extern "C" {
#endif

struct wl_display *sol_wayland_get_display(const sol_window_t *win);
struct wl_surface *sol_wayland_get_surface(const sol_window_t *win);

#ifdef __cplusplus
}
#endif

#endif /* SOL_BACKEND_WAYLAND_H */
