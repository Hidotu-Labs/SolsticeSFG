/*
 * SolsticeSFG - OpenGL GPU integration test with a headless EGL context
 * SPDX-License-Identifier: Zlib OR MIT
 */

#define GL_GLEXT_PROTOTYPES
#include <GL/glcorearb.h>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <stdio.h>
#include <stdlib.h>

#include "sol_gpu_gl.h"

enum { WIDTH = 64, HEIGHT = 32 };

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            fprintf(stderr, "%s:%d: %s failed\n", __FILE__, __LINE__, #condition);                 \
            exit(EXIT_FAILURE);                                                                    \
        }                                                                                          \
    } while (0)

static sol_color_t pixel(int x, int y, int height) {
    uint8_t rgba[4] = {0};
    glReadPixels(x, height - 1 - y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    CHECK(glGetError() == GL_NO_ERROR);
    return SOL_ARGB(rgba[3], rgba[0], rgba[1], rgba[2]);
}

static void render(sol_gpu_gl_t *gl, sol_cmd_list_t *cmds, int width, int height) {
    CHECK(!cmds->oom);
    CHECK(sol_gpu_gl_exec(gl, cmds, width, height));
    CHECK(sol_gpu_gl_copy_frame(gl));
    sol_cmd_list_reset(cmds);
}

static void test_shapes(sol_gpu_gl_t *gl, sol_cmd_list_t *cmds) {
    const sol_color_t red = SOL_RGB(255, 0, 0);
    const sol_color_t green = SOL_RGB(0, 255, 0);
    const sol_color_t blue = SOL_RGB(0, 0, 255);
    const sol_color_t black = SOL_RGB(0, 0, 0);
    const sol_color_t transparent = SOL_ARGB(0, 0, 0, 0);
    sol_color_t c;
    int i;

    sol_cmd_clear(cmds, black);
    sol_cmd_fill_rect(cmds, SOL_RECT(0, 0, 10, 10), green);
    sol_cmd_set_clip(cmds, SOL_RECT(0, 0, 5, 5));
    sol_cmd_clear(cmds, transparent);
    sol_cmd_fill_rect(cmds, SOL_RECT(0, 0, 5, 5), SOL_ARGB(128, 0, 0, 255));
    sol_cmd_set_clip(cmds, SOL_RECT(0, 0, WIDTH, HEIGHT));
    sol_cmd_fill_rounded_rect_ex(cmds, SOL_RECT(12, 0, 12, 12), SOL_CORNERS(6, 0, 0, 0), red);
    sol_cmd_draw_rounded_rect(cmds, SOL_RECT(26, 0, 12, 12), 2, 1, blue);
    sol_cmd_fill_circle(cmds, 45, 5, 4, red);
    sol_cmd_draw_circle(cmds, 55, 5, 4, 2, green);
    sol_cmd_draw_line_aa(cmds, 2, 18, 10, 18, 2, red);
    sol_cmd_gradient_4(cmds, SOL_RECT(12, 16, 8, 8), red, red, blue, blue);
    sol_cmd_box_shadow(cmds, SOL_RECT(24, 16, 8, 8), 2, 2, 2, 3, 0, green);
    for (i = 0; i < 1100; ++i) {
        sol_cmd_fill_rect(cmds, SOL_RECT(60, 30, 1, 1), i == 1099 ? red : blue);
    }
    render(gl, cmds, WIDTH, HEIGHT);

    c = pixel(1, 1, HEIGHT);
    CHECK(SOL_COLOR_A(c) == 128 && SOL_COLOR_B(c) == 128);
    CHECK(pixel(5, 1, HEIGHT) == green);
    CHECK(pixel(12, 0, HEIGHT) == black);
    CHECK(pixel(23, 0, HEIGHT) == red);
    CHECK(pixel(31, 5, HEIGHT) == black && pixel(32, 0, HEIGHT) == blue);
    CHECK(pixel(45, 5, HEIGHT) == red);
    CHECK(pixel(55, 5, HEIGHT) == black && pixel(59, 5, HEIGHT) == green);
    CHECK(pixel(7, 18, HEIGHT) == red);
    CHECK(pixel(14, 16, HEIGHT) == red);
    CHECK(pixel(14, 23, HEIGHT) == blue);
    CHECK(SOL_COLOR_G(pixel(28, 20, HEIGHT)) > 240);
    CHECK(pixel(60, 30, HEIGHT) == red);
}

static void test_textures(sol_gpu_gl_t *gl, sol_cmd_list_t *cmds) {
    const sol_color_t red = SOL_RGB(255, 0, 0);
    const sol_color_t blue = SOL_RGB(0, 0, 255);
    const sol_color_t green = SOL_RGB(0, 255, 0);
    uint32_t padded[] = {red, blue, 0, green, SOL_RGB(255, 255, 255), 0};
    uint8_t mask[] = {0, 255, 0, 255, 0, 0};
    sol_surface_t image, textures[40];
    uint32_t texels[40];
    sol_color_t c;
    int i;

    CHECK(sol_surface_init(&image, padded, 2, 2, 3) == SOL_OK);
    sol_cmd_clear(cmds, SOL_RGB(0, 0, 0));
    sol_cmd_blit(cmds, SOL_RECT(0, 0, 2, 2), &image, SOL_RECT(0, 0, 2, 2), SOL_COLOR_WHITE, false,
                 SOL_BLEND_NONE, 7);
    sol_cmd_blit(cmds, SOL_RECT(4, 0, 6, 6), &image, SOL_RECT(0, 0, 1, 1), SOL_COLOR_WHITE, true,
                 SOL_BLEND_SRC_OVER, 7);
    sol_cmd_alpha_mask(cmds, 0, 5, mask, 2, 2, 3, SOL_RECT(0, 0, 2, 2), blue, 8);
    sol_cmd_fill_rect(cmds, SOL_RECT(10, 0, 2, 2), red);
    sol_cmd_blit(cmds, SOL_RECT(10, 0, 2, 2), &image, SOL_RECT(1, 0, 1, 1), SOL_COLOR_WHITE, false,
                 SOL_BLEND_SCREEN, 7);
    for (i = 0; i < 40; ++i) {
        texels[i] = SOL_RGB(i * 5, i, 0);
        CHECK(sol_surface_init(&textures[i], &texels[i], 1, 1, 1) == SOL_OK);
        sol_cmd_blit(cmds, SOL_RECT(i, 12, 1, 1), &textures[i], SOL_RECT(0, 0, 1, 1),
                     SOL_COLOR_WHITE, false, SOL_BLEND_NONE, 0);
    }
    render(gl, cmds, WIDTH, HEIGHT);
    CHECK(pixel(0, 0, HEIGHT) == red && pixel(1, 0, HEIGHT) == blue);
    CHECK(pixel(0, 1, HEIGHT) == green);
    CHECK(pixel(9, 5, HEIGHT) == red);
    CHECK(pixel(1, 5, HEIGHT) == blue && pixel(0, 6, HEIGHT) == blue);
    CHECK(pixel(0, 5, HEIGHT) == SOL_RGB(0, 0, 0));
    CHECK(pixel(10, 0, HEIGHT) == SOL_RGB(255, 0, 255));
    for (i = 0; i < 40; ++i) {
        CHECK(pixel(i, 12, HEIGHT) == texels[i]);
    }

    padded[0] = blue;
    sol_cmd_blit(cmds, SOL_RECT(0, 0, 4, 4), &image, SOL_RECT(0, 0, 2, 2), SOL_COLOR_WHITE, true,
                 SOL_BLEND_NONE, 7);
    render(gl, cmds, WIDTH, HEIGHT);
    CHECK(pixel(0, 0, HEIGHT) == blue);
    c = pixel(0, 1, HEIGHT);
    CHECK(SOL_COLOR_G(c) > 0 && SOL_COLOR_B(c) > 0);
}

static void test_image_blends(sol_gpu_gl_t *gl, sol_cmd_list_t *cmds) {
    uint32_t sprite[] = {SOL_ARGB(0, 255, 0, 0), SOL_ARGB(192, 0, 0, 255)};
    const sol_color_t background = SOL_ARGB(140, 100, 60, 160);
    sol_surface_t image;
    int mode;

    CHECK(sol_surface_init(&image, sprite, 2, 1, 2) == SOL_OK);
    sol_cmd_clear(cmds, background);
    for (mode = SOL_BLEND_NONE; mode <= SOL_BLEND_OVERLAY; ++mode) {
        sol_cmd_blit(cmds, SOL_RECT(mode, 0, 1, 1), &image, SOL_RECT(1, 0, 1, 1), SOL_COLOR_WHITE,
                     false, (sol_blend_mode_t)mode, 0);
    }
    sol_cmd_blit(cmds, SOL_RECT(0, 1, 3, 1), &image, SOL_RECT(0, 0, 2, 1), SOL_COLOR_WHITE, true,
                 SOL_BLEND_NONE, 0);
    render(gl, cmds, WIDTH, HEIGHT);
    for (mode = SOL_BLEND_NONE; mode <= SOL_BLEND_OVERLAY; ++mode) {
        sol_color_t got = pixel(mode, 0, HEIGHT);
        sol_color_t expected = sol_color_blend_mode(background, sprite[1], (sol_blend_mode_t)mode);
        unsigned shift;
        for (shift = 0; shift < 32; shift += 8) {
            int delta = (int)((got >> shift) & 255u) - (int)((expected >> shift) & 255u);
            CHECK(abs(delta) <= 2);
        }
    }
    CHECK(pixel(1, 1, HEIGHT) == SOL_ARGB(96, 0, 0, 255));
}

static void test_blur_and_resize(sol_gpu_gl_t *gl, sol_cmd_list_t *cmds) {
    const sol_color_t black = SOL_RGB(0, 0, 0);
    const sol_color_t white = SOL_RGB(255, 255, 255);
    unsigned red;

    sol_cmd_clear(cmds, black);
    sol_cmd_fill_rect(cmds, SOL_RECT(12, 0, 4, 32), white);
    sol_cmd_set_clip(cmds, SOL_RECT(8, 8, 16, 8));
    sol_cmd_blur_rounded(cmds, SOL_RECT(4, 4, 24, 16), 4, 6);
    render(gl, cmds, WIDTH, HEIGHT);
    CHECK(pixel(12, 7, HEIGHT) == white && pixel(12, 16, HEIGHT) == white);
    red = SOL_COLOR_R(pixel(11, 9, HEIGHT));
    CHECK(red > 0 && red < 255);
    CHECK(pixel(11, 7, HEIGHT) == black);

    sol_cmd_clear(cmds, white);
    render(gl, cmds, 20, 12);
    CHECK(pixel(19, 11, 12) == white);
    CHECK(!sol_gpu_gl_exec(gl, cmds, 0, HEIGHT));
    CHECK(!sol_gpu_gl_copy_frame(gl));
    sol_cmd_clear(cmds, black);
    render(gl, cmds, WIDTH, HEIGHT);
    CHECK(pixel(63, 31, HEIGHT) == black);
}

int main(void) {
    const EGLint config_attrs[] = {EGL_SURFACE_TYPE,
                                   EGL_PBUFFER_BIT,
                                   EGL_RENDERABLE_TYPE,
                                   EGL_OPENGL_BIT,
                                   EGL_RED_SIZE,
                                   8,
                                   EGL_GREEN_SIZE,
                                   8,
                                   EGL_BLUE_SIZE,
                                   8,
                                   EGL_ALPHA_SIZE,
                                   8,
                                   EGL_NONE};
    const EGLint surface_attrs[] = {EGL_WIDTH, WIDTH, EGL_HEIGHT, HEIGHT, EGL_NONE};
    const EGLint context_attrs[] = {EGL_CONTEXT_MAJOR_VERSION_KHR,
                                    3,
                                    EGL_CONTEXT_MINOR_VERSION_KHR,
                                    3,
                                    EGL_CONTEXT_OPENGL_PROFILE_MASK_KHR,
                                    EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT_KHR,
                                    EGL_NONE};
    EGLDisplay display =
        eglGetPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, NULL);
    EGLConfig config;
    EGLint count;
    EGLSurface surface;
    EGLContext context;
    sol_gpu_gl_t *gl;
    sol_cmd_list_t cmds;

    CHECK(display != EGL_NO_DISPLAY && eglInitialize(display, NULL, NULL));
    CHECK(eglBindAPI(EGL_OPENGL_API));
    CHECK(eglChooseConfig(display, config_attrs, &config, 1, &count) && count == 1);
    surface = eglCreatePbufferSurface(display, config, surface_attrs);
    context = eglCreateContext(display, config, EGL_NO_CONTEXT, context_attrs);
    CHECK(surface != EGL_NO_SURFACE && context != EGL_NO_CONTEXT);
    CHECK(eglMakeCurrent(display, surface, surface, context));
    gl = sol_gpu_gl_create();
    CHECK(gl != NULL);
    puts(sol_gpu_gl_adapter_name(gl));
    CHECK(sol_cmd_list_init(&cmds, 2) == SOL_OK);

    test_shapes(gl, &cmds);
    test_textures(gl, &cmds);
    test_image_blends(gl, &cmds);
    test_blur_and_resize(gl, &cmds);

    sol_cmd_list_destroy(&cmds);
    sol_gpu_gl_destroy(gl);
    CHECK(eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT));
    CHECK(eglDestroyContext(display, context));
    CHECK(eglDestroySurface(display, surface));
    CHECK(eglTerminate(display));
    puts("OpenGL integration tests passed.");
    return EXIT_SUCCESS;
}
