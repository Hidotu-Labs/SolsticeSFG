/*
 * SolsticeSFG - X11/GLX adapter for the OpenGL command stream renderer
 * SPDX-License-Identifier: Zlib OR MIT
 */

#include <GL/glx.h>
#include <GL/glxext.h>
#include <stdlib.h>
#include <string.h>

#include "../linux/sol_backend_x11.h"
#include "sol_gpu.h"
#include "sol_gpu_gl.h"

typedef struct sol_gpu_glx {
    sol_gpu_t base;
    Display *display;
    Window window;
    GLXContext context;
    sol_gpu_gl_t *gl;
    PFNGLXSWAPINTERVALEXTPROC swap_interval_ext;
    PFNGLXSWAPINTERVALMESAPROC swap_interval_mesa;
    int swap_interval;
} sol_gpu_glx_t;

static void sol__glx_destroy(sol_gpu_t *base);
static bool sol__glx_exec(sol_gpu_t *base, const sol_cmd_list_t *cmds, int32_t width,
                          int32_t height);
static void sol__glx_present(sol_gpu_t *base, bool vsync);
static const char *sol__glx_adapter_name(const sol_gpu_t *base);

static const sol_gpu_vtbl_t k_glx_vtbl = {
    SOL_GPU_OPENGL, sol__glx_destroy, sol__glx_exec, sol__glx_present, sol__glx_adapter_name,
};

static bool sol__glx_has_extension(const char *extensions, const char *name) {
    size_t length = strlen(name);
    const char *match = extensions;
    while (match != NULL && (match = strstr(match, name)) != NULL) {
        if ((match == extensions || match[-1] == ' ') &&
            (match[length] == '\0' || match[length] == ' ')) {
            return true;
        }
        match += length;
    }
    return false;
}

/* GLX can report context creation failures asynchronously through Xlib. */
static int sol__glx_context_error;
static int sol__glx_error_handler(Display *display, XErrorEvent *event) {
    (void)display;
    sol__glx_context_error = event->error_code;
    return 0;
}

static GLXContext sol__glx_create_context(Display *display, Window window, GLXFBConfig config,
                                          PFNGLXCREATECONTEXTATTRIBSARBPROC create_context) {
    static const int attrs[] = {GLX_CONTEXT_MAJOR_VERSION_ARB,
                                3,
                                GLX_CONTEXT_MINOR_VERSION_ARB,
                                3,
                                GLX_CONTEXT_PROFILE_MASK_ARB,
                                GLX_CONTEXT_CORE_PROFILE_BIT_ARB,
                                None};
    XErrorHandler previous;
    GLXContext context;
    bool current;

    XSync(display, False);
    sol__glx_context_error = 0;
    previous = XSetErrorHandler(sol__glx_error_handler);
    context = create_context(display, config, NULL, True, attrs);
    XSync(display, False);
    current =
        context != NULL && sol__glx_context_error == 0 && glXMakeCurrent(display, window, context);
    XSync(display, False);
    if (sol__glx_context_error != 0 || !current) {
        if (current) {
            glXMakeCurrent(display, None, NULL);
        }
        if (context != NULL) {
            glXDestroyContext(display, context);
        }
        XSync(display, False);
        context = NULL;
    }
    XSetErrorHandler(previous);
    return context;
}

static GLXFBConfig sol__glx_config(Display *display, const XWindowAttributes *window) {
    static const int attrs[] = {GLX_X_RENDERABLE,
                                True,
                                GLX_DRAWABLE_TYPE,
                                GLX_WINDOW_BIT,
                                GLX_RENDER_TYPE,
                                GLX_RGBA_BIT,
                                GLX_RED_SIZE,
                                8,
                                GLX_GREEN_SIZE,
                                8,
                                GLX_BLUE_SIZE,
                                8,
                                GLX_DOUBLEBUFFER,
                                True,
                                None};
    int count = 0, i;
    GLXFBConfig config = NULL;
    GLXFBConfig *configs =
        glXChooseFBConfig(display, XScreenNumberOfScreen(window->screen), attrs, &count);
    VisualID id = XVisualIDFromVisual(window->visual);
    for (i = 0; i < count; ++i) {
        int visual = 0, samples = 0;
        glXGetFBConfigAttrib(display, configs[i], GLX_VISUAL_ID, &visual);
        glXGetFBConfigAttrib(display, configs[i], GLX_SAMPLE_BUFFERS, &samples);
        if ((VisualID)visual == id && samples == 0) {
            config = configs[i];
            break;
        }
    }
    if (configs != NULL) {
        XFree(configs);
    }
    return config;
}

sol_gpu_t *sol_gpu_create_gl(sol_window_t *win) {
    Display *display;
    Window window;
    XWindowAttributes attr;
    int major, minor;
    const char *extensions;
    GLXFBConfig config;
    PFNGLXCREATECONTEXTATTRIBSARBPROC create_context;
    sol_gpu_glx_t *gpu;

    if (!sol_x11_get_window(win, &display, &window) ||
        !XGetWindowAttributes(display, window, &attr) ||
        !glXQueryVersion(display, &major, &minor) || major < 1 || (major == 1 && minor < 3)) {
        return NULL;
    }
    extensions = glXQueryExtensionsString(display, XScreenNumberOfScreen(attr.screen));
    if (!sol__glx_has_extension(extensions, "GLX_ARB_create_context") ||
        !sol__glx_has_extension(extensions, "GLX_ARB_create_context_profile")) {
        return NULL;
    }
    create_context = (PFNGLXCREATECONTEXTATTRIBSARBPROC)glXGetProcAddressARB(
        (const GLubyte *)"glXCreateContextAttribsARB");
    config = sol__glx_config(display, &attr);
    if (create_context == NULL || config == NULL) {
        return NULL;
    }

    gpu = calloc(1, sizeof(*gpu));
    if (gpu == NULL) {
        return NULL;
    }
    gpu->base.vtbl = &k_glx_vtbl;
    gpu->display = display;
    gpu->window = window;
    gpu->swap_interval = -1;
    gpu->context = sol__glx_create_context(display, window, config, create_context);
    if (gpu->context != NULL) {
        gpu->gl = sol_gpu_gl_create();
    }
    if (gpu->gl == NULL) {
        sol__glx_destroy(&gpu->base);
        return NULL;
    }
    if (sol__glx_has_extension(extensions, "GLX_EXT_swap_control")) {
        gpu->swap_interval_ext =
            (PFNGLXSWAPINTERVALEXTPROC)glXGetProcAddressARB((const GLubyte *)"glXSwapIntervalEXT");
    }
    if (sol__glx_has_extension(extensions, "GLX_MESA_swap_control")) {
        gpu->swap_interval_mesa = (PFNGLXSWAPINTERVALMESAPROC)glXGetProcAddressARB(
            (const GLubyte *)"glXSwapIntervalMESA");
    }
    glXMakeCurrent(display, None, NULL);
    return &gpu->base;
}

static void sol__glx_destroy(sol_gpu_t *base) {
    sol_gpu_glx_t *gpu = (sol_gpu_glx_t *)base;
    if (gpu == NULL) {
        return;
    }
    if (gpu->context != NULL) {
        if (gpu->gl != NULL && glXGetCurrentContext() == gpu->context) {
            sol_gpu_gl_destroy(gpu->gl);
            gpu->gl = NULL;
        }
        if (glXGetCurrentContext() == gpu->context) {
            glXMakeCurrent(gpu->display, None, NULL);
        }
        glXDestroyContext(gpu->display, gpu->context);
    }
    /* Destroying the dedicated context also releases all of its GL objects. */
    sol_gpu_gl_discard(gpu->gl);
    free(gpu);
}

static bool sol__glx_exec(sol_gpu_t *base, const sol_cmd_list_t *cmds, int32_t width,
                          int32_t height) {
    sol_gpu_glx_t *gpu = (sol_gpu_glx_t *)base;
    bool ok;
    if (gpu == NULL || !glXMakeCurrent(gpu->display, gpu->window, gpu->context)) {
        return false;
    }
    ok = sol_gpu_gl_exec(gpu->gl, cmds, width, height);
    glXMakeCurrent(gpu->display, None, NULL);
    return ok;
}

static void sol__glx_present(sol_gpu_t *base, bool vsync) {
    sol_gpu_glx_t *gpu = (sol_gpu_glx_t *)base;
    int interval = vsync ? 1 : 0;
    if (gpu == NULL || !glXMakeCurrent(gpu->display, gpu->window, gpu->context)) {
        return;
    }
    if (sol_gpu_gl_copy_frame(gpu->gl)) {
        if (gpu->swap_interval != interval) {
            if (gpu->swap_interval_ext != NULL) {
                gpu->swap_interval_ext(gpu->display, gpu->window, interval);
            } else if (gpu->swap_interval_mesa != NULL) {
                gpu->swap_interval_mesa((unsigned int)interval);
            }
            gpu->swap_interval = interval;
        }
        glXSwapBuffers(gpu->display, gpu->window);
    }
    glXMakeCurrent(gpu->display, None, NULL);
}

static const char *sol__glx_adapter_name(const sol_gpu_t *base) {
    const sol_gpu_glx_t *gpu = (const sol_gpu_glx_t *)base;
    return sol_gpu_gl_adapter_name(gpu != NULL ? gpu->gl : NULL);
}
