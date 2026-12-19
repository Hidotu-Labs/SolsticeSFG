/*
 * SolsticeSFG - macOS Cocoa / Metal native handle access
 * SPDX-License-Identifier: Zlib OR MIT
 */

#ifndef SOL_BACKEND_COCOA_H
#define SOL_BACKEND_COCOA_H

#include "../sol_backend.h"

void *sol_cocoa_get_metal_device(const sol_window_t *win);
void *sol_cocoa_get_metal_queue(const sol_window_t *win);
void *sol_cocoa_get_metal_layer(const sol_window_t *win);

#endif /* SOL_BACKEND_COCOA_H */
