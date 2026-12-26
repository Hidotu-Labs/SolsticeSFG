/*
 * SolsticeSFG - Android NDK native window & app glue bridge
 * SPDX-License-Identifier: Zlib OR MIT
 */

#ifndef SOL_BACKEND_ANDROID_H
#define SOL_BACKEND_ANDROID_H

#include <android/native_window.h>
#include "../sol_backend.h"

#ifdef __cplusplus
extern "C" {
#endif

struct android_app;

/* Call once at the start of android_main(struct android_app *state) before sol_window_create(). */
void sol_android_set_app(struct android_app *app);
ANativeWindow *sol_android_get_native_window(const sol_window_t *win);

#ifdef __cplusplus
}
#endif

#endif /* SOL_BACKEND_ANDROID_H */
