#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
    #define _POSIX_C_SOURCE 200809L
#endif

#ifdef _WIN32
    #ifndef WIN32_LEAN_AND_MEAN
        #define WIN32_LEAN_AND_MEAN
    #endif
    #include <windows.h>
#else
    #include <time.h>
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "solsticesfg.h"

static volatile uint32_t g_bench_sink = 0u;

static uint64_t bench_now_ns(void) {
#ifdef _WIN32
    static LARGE_INTEGER s_freq;
    static int s_init = 0;
    LARGE_INTEGER now;
    if (!s_init) {
        QueryPerformanceFrequency(&s_freq);
        s_init = 1;
    }
    QueryPerformanceCounter(&now);
    if (s_freq.QuadPart == 0) {
        return 0u;
    }
    return ((uint64_t)now.QuadPart / (uint64_t)s_freq.QuadPart) * 1000000000ull +
           (((uint64_t)now.QuadPart % (uint64_t)s_freq.QuadPart) * 1000000000ull) /
               (uint64_t)s_freq.QuadPart;
#else
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) {
        return 0u;
    }
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
#endif
}

typedef void (*bench_fn)(sol_surface_t *dst, const sol_surface_t *src, uint32_t *conv_buf);

static double run_timed(const char *label, bench_fn fn, sol_surface_t *dst,
                        const sol_surface_t *src, uint32_t *conv_buf, int iters,
                        double pixels_per_iter) {
    uint64_t t0;
    uint64_t t1;
    double elapsed_s;
    double ms_per_iter;
    double mpix_s;
    int i;

    /* Warmup */
    fn(dst, src, conv_buf);
    fn(dst, src, conv_buf);

    t0 = bench_now_ns();
    for (i = 0; i < iters; ++i) {
        fn(dst, src, conv_buf);
    }
    t1 = bench_now_ns();

    g_bench_sink ^= dst->pixels[(size_t)(dst->width * dst->height / 2)];
    if (conv_buf != NULL) {
        g_bench_sink ^= conv_buf[0];
    }

    elapsed_s = (double)(t1 - t0) / 1e9;
    if (elapsed_s <= 0.0) {
        elapsed_s = 1e-9;
    }
    ms_per_iter = (elapsed_s * 1000.0) / (double)iters;
    mpix_s = (pixels_per_iter * (double)iters) / (elapsed_s * 1e6);

    printf("  %-34s | %7.3f ms | %9.1f MPix/s\n", label, ms_per_iter, mpix_s);
    return ms_per_iter;
}

static void b_solid_fill_1080p(sol_surface_t *dst, const sol_surface_t *src, uint32_t *conv) {
    (void)src;
    (void)conv;
    sol_clear(dst, SOL_RGB(28, 34, 56));
}

static void b_alpha_blend_1080p(sol_surface_t *dst, const sol_surface_t *src, uint32_t *conv) {
    (void)src;
    (void)conv;
    sol_fill_rect(dst, SOL_RECT(0, 0, dst->width, dst->height), SOL_ARGB(180, 70, 120, 220));
}

static void b_blit_over_1080p(sol_surface_t *dst, const sol_surface_t *src, uint32_t *conv) {
    (void)conv;
    sol_blit_rect(dst, 0, 0, src, SOL_RECT(0, 0, src->width, src->height), SOL_BLEND_SRC_OVER);
}

static void b_swizzle_bgra_1080p(sol_surface_t *dst, const sol_surface_t *src, uint32_t *conv) {
    int32_t y;
    (void)src;
    for (y = 0; y < dst->height; ++y) {
        sol_convert_row(conv + (size_t)y * (size_t)dst->width, SOL_FMT_BGRA8888,
                        dst->pixels + (size_t)y * (size_t)dst->stride, dst->width);
    }
}

static void b_radial_grad_1080p(sol_surface_t *dst, const sol_surface_t *src, uint32_t *conv) {
    sol_gradient_stop_t stops[3] = {{0u, SOL_ARGB(240, 255, 255, 220)},
                                    {128u, SOL_ARGB(180, 90, 180, 255)},
                                    {255u, SOL_ARGB(0, 20, 20, 40)}};
    (void)src;
    (void)conv;
    sol_fill_rect_gradient_radial(dst, SOL_RECT(0, 0, dst->width, dst->height), dst->width / 2,
                                  dst->height / 2, 600, stops, 3u, true);
}

static void b_grad4_1080p(sol_surface_t *dst, const sol_surface_t *src, uint32_t *conv) {
    (void)src;
    (void)conv;
    sol_fill_rect_gradient_4(dst, SOL_RECT(0, 0, dst->width, dst->height), SOL_RGB(18, 28, 72),
                             SOL_RGB(120, 35, 95), SOL_RGB(45, 95, 130), SOL_RGB(18, 55, 78));
}

static void b_aa_rounded_cards(sol_surface_t *dst, const sol_surface_t *src, uint32_t *conv) {
    int i;
    (void)src;
    (void)conv;
    for (i = 0; i < 64; ++i) {
        sol_fill_rounded_rect_aa(dst, SOL_RECT((i % 8) * 220 + 20, (i / 8) * 120 + 20, 200, 100),
                                 14, SOL_ARGB(200, 40, 50, 90));
    }
}

static void b_box_shadows(sol_surface_t *dst, const sol_surface_t *src, uint32_t *conv) {
    int i;
    (void)src;
    (void)conv;
    for (i = 0; i < 32; ++i) {
        sol_draw_box_shadow(dst, SOL_RECT((i % 8) * 220 + 20, (i / 8) * 220 + 20, 200, 180), 14, 0,
                            8, 16, 0, SOL_ARGB(150, 0, 0, 0));
    }
}

static void b_stackblur_glass(sol_surface_t *dst, const sol_surface_t *src, uint32_t *conv) {
    (void)src;
    (void)conv;
    sol_blur_rounded_rect(dst, SOL_RECT(400, 250, 480, 360), 16, 12);
}

static void b_full_de_frame(sol_surface_t *dst, const sol_surface_t *src, uint32_t *conv) {
    int i;
    (void)src;
    (void)conv;
    sol_fill_rect_gradient_4(dst, SOL_RECT(0, 0, dst->width, dst->height), SOL_RGB(18, 28, 72),
                             SOL_RGB(120, 35, 95), SOL_RGB(45, 95, 130), SOL_RGB(18, 55, 78));
    sol_draw_box_shadow(dst, SOL_RECT(20, 70, 920, 980), 12, 0, 8, 16, 0, SOL_ARGB(140, 0, 0, 0));
    sol_fill_rounded_rect_aa(dst, SOL_RECT(20, 70, 920, 980), 12, SOL_ARGB(195, 22, 25, 44));
    sol_draw_box_shadow(dst, SOL_RECT(980, 70, 920, 980), 12, 0, 8, 16, 0, SOL_ARGB(140, 0, 0, 0));
    sol_fill_rounded_rect_aa(dst, SOL_RECT(980, 70, 920, 980), 12, SOL_ARGB(195, 22, 25, 44));
    for (i = 0; i < 24; ++i) {
        sol_fill_rounded_rect_aa(dst, SOL_RECT(1000, 90 + i * 38, 880, 32), 8, SOL_RGB(34, 38, 66));
    }
    sol_draw_box_shadow(dst, SOL_RECT(700, 360, 420, 260), 12, 0, 10, 20, 0,
                        SOL_ARGB(160, 0, 0, 0));
    sol_blur_rounded_rect(dst, SOL_RECT(700, 360, 420, 260), 12, 10);
    sol_fill_rounded_rect_aa(dst, SOL_RECT(700, 360, 420, 260), 12, SOL_ARGB(175, 22, 25, 44));
}

int main(void) {
    enum { W = 1920, H = 1080 };
    size_t px_count = (size_t)W * (size_t)H;
    uint32_t *dst_px = (uint32_t *)calloc(px_count, sizeof(uint32_t));
    uint32_t *src_px = (uint32_t *)calloc(px_count, sizeof(uint32_t));
    uint32_t *conv_px = (uint32_t *)calloc(px_count, sizeof(uint32_t));
    sol_surface_t dst;
    sol_surface_t src;
    size_t i;
    double ms_sc;
    double ms_simd;

    if (dst_px == NULL || src_px == NULL || conv_px == NULL) {
        fprintf(stderr, "Failed to allocate 1080p benchmark buffers\n");
        free(dst_px);
        free(src_px);
        free(conv_px);
        return 1;
    }

    sol_surface_init(&dst, dst_px, W, H, W);
    sol_surface_init(&src, src_px, W, H, W);
    for (i = 0u; i < px_count; ++i) {
        uint8_t a = ((i & 3u) == 0u) ? 255u : 160u;
        src_px[i] = SOL_ARGB(a, (uint8_t)i, (uint8_t)(i >> 3), (uint8_t)(i >> 5));
    }

    printf("==================================================================\n");
    printf(" SolsticeSFG Benchmark Suite (1920x1080, v%s)\n", sol_version_string());
    printf(" Active SIMD: %s (flags=0x%X)\n", sol_simd_backend_name(),
           (unsigned int)sol_cpu_features());
    printf("==================================================================\n\n");

    sol_simd_set_enabled(false);
    printf("[Scalar C99 Reference]\n");
    ms_sc = run_timed("1080p Solid Fill", b_solid_fill_1080p, &dst, &src, conv_px, 120,
                      (double)px_count);
    run_timed("1080p Alpha Blend (a=180)", b_alpha_blend_1080p, &dst, &src, conv_px, 80,
              (double)px_count);
    run_timed("1080p Blit SRC_OVER", b_blit_over_1080p, &dst, &src, conv_px, 60, (double)px_count);
    run_timed("1080p Swizzle ARGB->BGRA", b_swizzle_bgra_1080p, &dst, &src, conv_px, 80,
              (double)px_count);

    printf("\n[Active SIMD: %s]\n", (sol_simd_set_enabled(true), sol_simd_backend_name()));
    ms_simd = run_timed("1080p Solid Fill", b_solid_fill_1080p, &dst, &src, conv_px, 120,
                        (double)px_count);
    printf("    -> Solid Fill speedup: %.2fx\n", ms_sc / ms_simd);

    {
        double a_sc;
        double a_sm;
        sol_simd_set_enabled(false);
        a_sc = run_timed("1080p Alpha Blend (Scalar)", b_alpha_blend_1080p, &dst, &src, conv_px, 60,
                         (double)px_count);
        sol_simd_set_enabled(true);
        a_sm = run_timed("1080p Alpha Blend (SIMD)", b_alpha_blend_1080p, &dst, &src, conv_px, 60,
                         (double)px_count);
        printf("    -> Alpha Blend speedup: %.2fx\n", a_sc / a_sm);
    }

    {
        double b_sc;
        double b_sm;
        sol_simd_set_enabled(false);
        b_sc = run_timed("1080p Blit SRC_OVER (Scalar)", b_blit_over_1080p, &dst, &src, conv_px, 60,
                         (double)px_count);
        sol_simd_set_enabled(true);
        b_sm = run_timed("1080p Blit SRC_OVER (SIMD)", b_blit_over_1080p, &dst, &src, conv_px, 60,
                         (double)px_count);
        printf("    -> Blit Over speedup: %.2fx\n", b_sc / b_sm);
    }

    run_timed("1080p Swizzle ARGB->BGRA", b_swizzle_bgra_1080p, &dst, &src, conv_px, 80,
              (double)px_count);

    printf("\n[Composite Graphics & Effects]\n");
    run_timed("1080p 4-Corner Gradient", b_grad4_1080p, &dst, &src, conv_px, 60, (double)px_count);
    run_timed("1080p Radial Glow Gradient", b_radial_grad_1080p, &dst, &src, conv_px, 30,
              (double)px_count);
    run_timed("64x AA Rounded Cards (200x100)", b_aa_rounded_cards, &dst, &src, conv_px, 60,
              64.0 * 200.0 * 100.0);
    run_timed("32x Box Shadows (200x180, r=16)", b_box_shadows, &dst, &src, conv_px, 30,
              32.0 * 232.0 * 212.0);
    run_timed("StackBlur Glass (480x360, r=12)", b_stackblur_glass, &dst, &src, conv_px, 60,
              480.0 * 360.0);

    {
        double de_ms = run_timed("Full 1080p DE Frame Compositing", b_full_de_frame, &dst, &src,
                                 conv_px, 40, (double)px_count);
        printf("    => Theoretical 1080p DE Throughput: %.1f FPS\n", 1000.0 / de_ms);
    }

    if (sol_mt_init(0) == SOL_OK && sol_mt_thread_count() > 1) {
        double mt_de_ms;
        printf("\n[Multi-Threaded (%d threads) + %s]\n", sol_mt_thread_count(),
               sol_simd_backend_name());
        run_timed("1080p 4-Corner Gradient (MT)", b_grad4_1080p, &dst, &src, conv_px, 60,
                  (double)px_count);
        run_timed("1080p Radial Glow Gradient (MT)", b_radial_grad_1080p, &dst, &src, conv_px, 30,
                  (double)px_count);
        run_timed("32x Box Shadows (MT)", b_box_shadows, &dst, &src, conv_px, 30,
                  32.0 * 232.0 * 212.0);
        run_timed("StackBlur Glass (MT)", b_stackblur_glass, &dst, &src, conv_px, 60,
                  480.0 * 360.0);
        mt_de_ms = run_timed("Full 1080p DE Frame (MT)", b_full_de_frame, &dst, &src, conv_px, 40,
                             (double)px_count);
        printf("    => Multi-Threaded 1080p DE Throughput: %.1f FPS\n", 1000.0 / mt_de_ms);
        sol_mt_shutdown();
    }

    free(dst_px);
    free(src_px);
    free(conv_px);
    return 0;
}
