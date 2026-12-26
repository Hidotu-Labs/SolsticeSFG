/*
 * SolsticeSFG - Android EGL / OpenGL ES 3.0 GPU Backend (Phase 10.5)
 * Links against -lEGL -lGLESv3 -landroid.
 * Handles Android ANativeWindow suspend/resume surface recreation seamlessly.
 * SPDX-License-Identifier: Zlib OR MIT
 */

#ifdef __ANDROID__

    #include <EGL/egl.h>
    #include <EGL/eglext.h>
    #include <stdlib.h>
    #include <string.h>

    #include "../android/sol_backend_android.h"
    #include "sol_gpu.h"
    #include "sol_gpu_gl.h"

    #ifndef EGL_OPENGL_ES3_BIT
        #define EGL_OPENGL_ES3_BIT 0x00000040
    #endif

typedef struct sol_gpu_egl {
    sol_gpu_t base;
    sol_window_t *win;
    ANativeWindow *nwin;
    EGLDisplay display;
    EGLConfig config;
    EGLContext context;
    EGLSurface surface;
    sol_gpu_gl_t *gl;
    int swap_interval;
} sol_gpu_egl_t;

static void sol__egl_destroy(sol_gpu_t *base);
static bool sol__egl_exec(sol_gpu_t *base, const sol_cmd_list_t *cmds, int32_t width,
                          int32_t height);
static void sol__egl_present(sol_gpu_t *base, bool vsync);
static const char *sol__egl_adapter_name(const sol_gpu_t *base);

static const sol_gpu_vtbl_t k_egl_vtbl = {
    SOL_GPU_OPENGL, sol__egl_destroy, sol__egl_exec, sol__egl_present, sol__egl_adapter_name,
};

static bool sol__egl_create_surface(sol_gpu_egl_t *gpu, ANativeWindow *nwin) {
    EGLint format = 0;
    if (nwin == NULL) {
        return false;
    }
    if (gpu->surface != EGL_NO_SURFACE) {
        eglDestroySurface(gpu->display, gpu->surface);
        gpu->surface = EGL_NO_SURFACE;
    }
    if (eglGetConfigAttrib(gpu->display, gpu->config, EGL_NATIVE_VISUAL_ID, &format)) {
        ANativeWindow_setBuffersGeometry(nwin, 0, 0, format);
    }
    gpu->surface =
        eglCreateWindowSurface(gpu->display, gpu->config, (EGLNativeWindowType)nwin, NULL);
    if (gpu->surface == EGL_NO_SURFACE) {
        gpu->nwin = NULL;
        return false;
    }
    gpu->nwin = nwin;
    gpu->swap_interval = -1;
    return true;
}

sol_gpu_t *sol_gpu_create_gl(sol_window_t *win) {
    static const EGLint cfg_attrs[] = {EGL_SURFACE_TYPE,
                                       EGL_WINDOW_BIT,
                                       EGL_RENDERABLE_TYPE,
                                       EGL_OPENGL_ES3_BIT,
                                       EGL_RED_SIZE,
                                       8,
                                       EGL_GREEN_SIZE,
                                       8,
                                       EGL_BLUE_SIZE,
                                       8,
                                       EGL_ALPHA_SIZE,
                                       8,
                                       EGL_NONE};
    static const EGLint ctx_attrs[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
    ANativeWindow *nwin;
    EGLDisplay dpy;
    EGLConfig cfg;
    EGLint count = 0;
    sol_gpu_egl_t *gpu;

    nwin = sol_android_get_native_window(win);
    if (nwin == NULL) {
        return NULL;
    }

    dpy = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (dpy == EGL_NO_DISPLAY || !eglInitialize(dpy, NULL, NULL)) {
        return NULL;
    }
    if (!eglChooseConfig(dpy, cfg_attrs, &cfg, 1, &count) || count < 1) {
        eglTerminate(dpy);
        return NULL;
    }

    gpu = (sol_gpu_egl_t *)calloc(1u, sizeof(*gpu));
    if (gpu == NULL) {
        eglTerminate(dpy);
        return NULL;
    }
    gpu->base.vtbl = &k_egl_vtbl;
    gpu->win = win;
    gpu->display = dpy;
    gpu->config = cfg;
    gpu->surface = EGL_NO_SURFACE;
    gpu->context = eglCreateContext(dpy, cfg, EGL_NO_CONTEXT, ctx_attrs);
    gpu->swap_interval = -1;

    if (gpu->context == EGL_NO_CONTEXT || !sol__egl_create_surface(gpu, nwin) ||
        !eglMakeCurrent(dpy, gpu->surface, gpu->surface, gpu->context)) {
        sol__egl_destroy(&gpu->base);
        return NULL;
    }

    gpu->gl = sol_gpu_gl_create();
    eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    if (gpu->gl == NULL) {
        sol__egl_destroy(&gpu->base);
        return NULL;
    }
    return &gpu->base;
}

static void sol__egl_destroy(sol_gpu_t *base) {
    sol_gpu_egl_t *gpu = (sol_gpu_egl_t *)base;
    if (gpu == NULL) {
        return;
    }
    if (gpu->display != EGL_NO_DISPLAY) {
        if (gpu->context != EGL_NO_CONTEXT) {
            if (gpu->gl != NULL && gpu->surface != EGL_NO_SURFACE &&
                eglMakeCurrent(gpu->display, gpu->surface, gpu->surface, gpu->context)) {
                sol_gpu_gl_destroy(gpu->gl);
                gpu->gl = NULL;
            } else {
                sol_gpu_gl_discard(gpu->gl);
                gpu->gl = NULL;
            }
            eglMakeCurrent(gpu->display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
            eglDestroyContext(gpu->display, gpu->context);
        } else {
            sol_gpu_gl_discard(gpu->gl);
        }
        if (gpu->surface != EGL_NO_SURFACE) {
            eglDestroySurface(gpu->display, gpu->surface);
        }
        eglTerminate(gpu->display);
    }
    free(gpu);
}

static bool sol__egl_exec(sol_gpu_t *base, const sol_cmd_list_t *cmds, int32_t width,
                          int32_t height) {
    sol_gpu_egl_t *gpu = (sol_gpu_egl_t *)base;
    ANativeWindow *cur_nwin;
    bool ok;

    if (gpu == NULL) {
        return false;
    }
    cur_nwin = sol_android_get_native_window(gpu->win);
    if (cur_nwin == NULL) {
        return false;
    }
    if (cur_nwin != gpu->nwin && !sol__egl_create_surface(gpu, cur_nwin)) {
        return false;
    }
    if (!eglMakeCurrent(gpu->display, gpu->surface, gpu->surface, gpu->context)) {
        return false;
    }
    ok = sol_gpu_gl_exec(gpu->gl, cmds, width, height);
    eglMakeCurrent(gpu->display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    return ok;
}

static void sol__egl_present(sol_gpu_t *base, bool vsync) {
    sol_gpu_egl_t *gpu = (sol_gpu_egl_t *)base;
    int interval = vsync ? 1 : 0;
    if (gpu == NULL || gpu->surface == EGL_NO_SURFACE || gpu->nwin == NULL) {
        return;
    }
    if (!eglMakeCurrent(gpu->display, gpu->surface, gpu->surface, gpu->context)) {
        return;
    }
    if (sol_gpu_gl_copy_frame(gpu->gl)) {
        if (gpu->swap_interval != interval) {
            eglSwapInterval(gpu->display, interval);
            gpu->swap_interval = interval;
        }
        eglSwapBuffers(gpu->display, gpu->surface);
    }
    eglMakeCurrent(gpu->display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
}

static const char *sol__egl_adapter_name(const sol_gpu_t *base) {
    const sol_gpu_egl_t *gpu = (const sol_gpu_egl_t *)base;
    return sol_gpu_gl_adapter_name((gpu != NULL) ? gpu->gl : NULL);
}

#endif /* __ANDROID__ */
