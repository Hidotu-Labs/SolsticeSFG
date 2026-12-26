/*
 * SolsticeSFG - X11 native window access
 * SPDX-License-Identifier: Zlib OR MIT
 */

#ifndef SOL_BACKEND_X11_H
#define SOL_BACKEND_X11_H

#include <X11/Xlib.h>
#include "../sol_backend.h"

/* The window backend owns the display connection and window. */
bool sol_x11_get_window(const sol_window_t *win, Display **display, Window *window);

#endif
