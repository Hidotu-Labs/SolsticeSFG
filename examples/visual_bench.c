#include <stdio.h>
#include <string.h>

#include "sol_backend.h"

#ifdef SOL_USE_GPU
    #include "gpu/sol_gpu.h"
#endif

#define VB_HISTORY 120
#define VB_SPRITE_SZ 96
#define VB_SCENE_COUNT 6
#define VB_WARMUP_MS 400u
#define VB_MEASURE_MS 2000u

typedef enum vb_render_mode { VB_MODE_CPU = 0, VB_MODE_D3D11 = 1, VB_MODE_GL = 2 } vb_render_mode_t;

typedef struct vb_scene_stat {
    uint32_t frames;
    double total_ms;
    double avg_fps;
    double avg_ms;
    double avg_mpix;
    bool done;
} vb_scene_stat_t;

typedef struct vb_app {
    int32_t scene; /* 0..5 = active scenes, 6 = summary card */
    bool suite_running;
    bool summary_printed;
    uint64_t start_ms;
    uint64_t scene_start_ms;
    int32_t last_w;
    int32_t last_h;

    sol_font_t font;
    uint8_t fallback_bmp[64 * 8];

    uint32_t sprite_px[VB_SPRITE_SZ * VB_SPRITE_SZ];
    sol_surface_t sprite_surf;

    double frame_ms_hist[VB_HISTORY];
    int32_t hist_pos;
    double cur_fps;
    double cur_ms;
    double cur_mpix;

    vb_scene_stat_t stats[VB_SCENE_COUNT];

    vb_render_mode_t mode;
#ifdef SOL_USE_GPU
    sol_gpu_t *gpu;
    sol_cmd_list_t cmds;
#endif
} vb_app_t;

static const char *const k_vb_names[VB_SCENE_COUNT] = {
    "1: DE Frame (Grad4 + Shadows + Blur)",
    "2: 48x AA Cards + Shadows",
    "3: Linear Gamma + Radial Glow",
    "4: 4x StackBlur Frosted Glass",
    "5: 24x Bilinear Sprites",
    "6: 16x Fullscreen Alpha Overdraw",
};

static int32_t vb_max_i32(int32_t a, int32_t b) {
    return (a > b) ? a : b;
}

static int32_t vb_min_i32(int32_t a, int32_t b) {
    return (a < b) ? a : b;
}

static const char *vb_mode_short_name(const vb_app_t *app) {
#ifdef SOL_USE_GPU
    if (app->gpu != NULL) {
        if (app->mode == VB_MODE_D3D11) {
            return "GPU D3D11";
        }
        if (app->mode == VB_MODE_GL) {
            return "GPU OpenGL 3.3";
        }
    }
#else
    (void)app;
#endif
    return "CPU";
}

static const char *vb_backend_label(const vb_app_t *app) {
#ifdef SOL_USE_GPU
    if (app->gpu != NULL && (app->mode == VB_MODE_D3D11 || app->mode == VB_MODE_GL)) {
        return sol_gpu_adapter_name(app->gpu);
    }
#else
    (void)app;
#endif
    return sol_simd_backend_name();
}

static void vb_update_window_title(sol_window_t *win, const vb_app_t *app) {
    char title[256];
    snprintf(title, sizeof(title), "SolsticeSFG Visual Benchmark [%s] - %.190s",
             vb_mode_short_name(app), vb_backend_label(app));
    sol_window_set_title(win, title);
}

static void vb_init_fallback_font(uint8_t table[64 * 8], sol_font_t *out_font) {
    size_t i;
    memset(table, 0, 64u * 8u);
    for (i = 33u; i < 96u; ++i) {
        size_t off = (i - 32u) * 8u;
        table[off + 1u] = 0x3Cu;
        table[off + 2u] = 0x66u;
        table[off + 3u] = 0x7Eu;
        table[off + 4u] = 0x66u;
        table[off + 5u] = 0x66u;
        table[off + 6u] = 0x3Cu;
    }
    sol_font_init_bitmap(out_font, table, 8, 8, 32u, 64u, true);
}

static void vb_init_assets(vb_app_t *app) {
    static const char *const k_font_paths[] = {
        "C:\\Windows\\Fonts\\consola.ttf",
        "C:\\Windows\\Fonts\\segoeui.ttf",
        "/usr/share/fonts/TTF/DejaVuSansMono.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf",
    };
    size_t i;
    bool loaded = false;

    for (i = 0u; i < sizeof(k_font_paths) / sizeof(k_font_paths[0]); ++i) {
        if (sol_font_load_ttf_file(&app->font, k_font_paths[i], 16, NULL) == SOL_OK) {
            loaded = true;
            break;
        }
    }
    if (!loaded) {
        vb_init_fallback_font(app->fallback_bmp, &app->font);
    }

    sol_surface_init(&app->sprite_surf, app->sprite_px, VB_SPRITE_SZ, VB_SPRITE_SZ, VB_SPRITE_SZ);
    sol_clear(&app->sprite_surf, SOL_COLOR_TRANSPARENT);
    sol_fill_rounded_rect_aa(&app->sprite_surf, SOL_RECT(4, 4, VB_SPRITE_SZ - 8, VB_SPRITE_SZ - 8),
                             18, SOL_ARGB(230, 50, 90, 210));
    sol_fill_circle_aa(&app->sprite_surf, VB_SPRITE_SZ / 2, VB_SPRITE_SZ / 2, 24,
                       SOL_RGB(255, 195, 70));
    sol_draw_rounded_rect_aa(&app->sprite_surf, SOL_RECT(4, 4, VB_SPRITE_SZ - 8, VB_SPRITE_SZ - 8),
                             18, 2, SOL_COLOR_WHITE);
}

static void vb_start_suite(vb_app_t *app) {
    int i;
    app->scene = 0;
    app->suite_running = true;
    app->summary_printed = false;
    app->scene_start_ms = sol_time_ms();
    for (i = 0; i < VB_SCENE_COUNT; ++i) {
        memset(&app->stats[i], 0, sizeof(app->stats[i]));
    }
}

/* ============================================================================
 * CPU Direct Scenes
 * ============================================================================ */

static void vb_scene_de_frame(sol_surface_t *surf, uint64_t tick) {
    int32_t w = surf->width;
    int32_t h = surf->height;
    int32_t half_w = (w - 48) / 2;
    int32_t pan_h = h - 40;
    int32_t ox = (int32_t)((tick / 12u) % 240u);
    int32_t fx = (w / 2 - 210) + ((ox < 120) ? (ox - 60) : (180 - ox));
    int32_t fy = h / 2 - 130;
    int i;

    sol_fill_rect_gradient_4(surf, SOL_RECT(0, 0, w, h), SOL_RGB(18, 28, 72), SOL_RGB(120, 35, 95),
                             SOL_RGB(45, 95, 130), SOL_RGB(18, 55, 78));

    sol_draw_box_shadow(surf, SOL_RECT(16, 20, half_w, pan_h), 12, 0, 8, 16, 0,
                        SOL_ARGB(140, 0, 0, 0));
    sol_fill_rounded_rect_aa(surf, SOL_RECT(16, 20, half_w, pan_h), 12, SOL_ARGB(195, 22, 25, 44));

    sol_draw_box_shadow(surf, SOL_RECT(32 + half_w, 20, half_w, pan_h), 12, 0, 8, 16, 0,
                        SOL_ARGB(140, 0, 0, 0));
    sol_fill_rounded_rect_aa(surf, SOL_RECT(32 + half_w, 20, half_w, pan_h), 12,
                             SOL_ARGB(195, 22, 25, 44));

    for (i = 0; i < 20; ++i) {
        int32_t by = 36 + i * 36;
        if (by + 30 < h - 20) {
            sol_fill_rounded_rect_aa(surf, SOL_RECT(48 + half_w, by, half_w - 32, 28), 8,
                                     SOL_RGB(34, 38, 66));
        }
    }

    sol_draw_box_shadow(surf, SOL_RECT(fx, fy, 420, 260), 12, 0, 10, 20, 0, SOL_ARGB(160, 0, 0, 0));
    sol_blur_rounded_rect(surf, SOL_RECT(fx, fy, 420, 260), 12, 10);
    sol_fill_rounded_rect_aa(surf, SOL_RECT(fx, fy, 420, 260), 12, SOL_ARGB(175, 22, 25, 44));
    sol_draw_rounded_rect_aa(surf, SOL_RECT(fx, fy, 420, 260), 12, 1, SOL_ARGB(130, 160, 190, 255));
}

static void vb_scene_cards_shadows(sol_surface_t *surf, uint64_t tick) {
    int i;
    int32_t wave = (int32_t)((tick / 10u) % 40u);
    int32_t shift = (wave < 20) ? wave : (40 - wave);

    sol_clear(surf, SOL_RGB(16, 18, 28));
    for (i = 0; i < 48; ++i) {
        int32_t col = i % 8;
        int32_t row = i / 8;
        int32_t cw = (surf->width - 100) / 8;
        int32_t ch = (surf->height - 100) / 6;
        sol_rect_t card = SOL_RECT(20 + col * (cw + 8) + (shift / 2), 20 + row * (ch + 8), cw, ch);
        sol_draw_box_shadow(surf, card, 12, 0, 6, 12, 0, SOL_ARGB(150, 0, 0, 0));
        sol_fill_rounded_rect_aa(
            surf, card, 12, SOL_ARGB(220, (uint8_t)(40 + col * 22), (uint8_t)(50 + row * 28), 110));
        sol_draw_rounded_rect_aa(surf, card, 12, 1, SOL_ARGB(80, 255, 255, 255));
    }
}

static void vb_scene_gradients(sol_surface_t *surf, uint64_t tick) {
    sol_gradient_stop_t stops[3] = {{0u, SOL_ARGB(240, 255, 255, 220)},
                                    {128u, SOL_ARGB(180, 90, 180, 255)},
                                    {255u, SOL_ARGB(0, 20, 20, 40)}};
    sol_gradient_stop_t sky[3] = {
        {0u, SOL_RGB(25, 15, 55)}, {128u, SOL_RGB(185, 50, 110)}, {255u, SOL_RGB(255, 190, 90)}};
    int32_t t = (int32_t)((tick / 6u) % 600u);
    int32_t osc = (t < 300) ? t : (600 - t);
    int32_t cx = surf->width / 2 + (osc - 150) * 2;
    int32_t cy = surf->height / 2;

    sol_fill_rect_gradient_linear(surf, SOL_RECT(0, 0, surf->width, surf->height), 0, 0,
                                  surf->width, surf->height, sky, 3u, true);
    sol_fill_rect_gradient_radial(surf, SOL_RECT(0, 0, surf->width, surf->height), cx, cy,
                                  surf->height / 2, stops, 3u, true);
}

static void vb_scene_blur_storm(sol_surface_t *surf, uint64_t tick) {
    int i;
    int32_t ox = (int32_t)((tick / 8u) % 200u);
    int32_t mv = (ox < 100) ? ox : (200 - ox);

    sol_fill_rect_gradient_4(surf, SOL_RECT(0, 0, surf->width, surf->height), SOL_RGB(30, 50, 140),
                             SOL_RGB(220, 60, 120), SOL_RGB(240, 180, 50), SOL_RGB(25, 160, 140));
    sol_fill_circle_aa(surf, surf->width / 3 + mv, surf->height / 2, 130, SOL_RGB(255, 90, 90));
    sol_fill_circle_aa(surf, (surf->width * 2) / 3 - mv, surf->height / 2, 110,
                       SOL_RGB(70, 230, 160));

    for (i = 0; i < 4; ++i) {
        int32_t px = 40 + (i % 2) * (surf->width / 2 - 20) + mv / 2;
        int32_t py = 40 + (i / 2) * (surf->height / 2 - 20);
        int32_t pw = surf->width / 2 - 100;
        int32_t ph = surf->height / 2 - 80;
        sol_rect_t pane = SOL_RECT(px, py, pw, ph);
        sol_blur_rounded_rect(surf, pane, 16, 14);
        sol_fill_rounded_rect_aa(surf, pane, 16, SOL_ARGB(95, 20, 24, 42));
        sol_draw_rounded_rect_aa(surf, pane, 16, 1, SOL_ARGB(140, 255, 255, 255));
    }
}

static void vb_scene_blit_storm(sol_surface_t *surf, const vb_app_t *app, uint64_t tick) {
    int i;
    int32_t pulse = (int32_t)((tick / 8u) % 120u);
    int32_t sz = 64 + ((pulse < 60) ? pulse : (120 - pulse));
    sol_clear(surf, SOL_RGB(14, 16, 26));

    for (i = 0; i < 24; ++i) {
        int32_t col = i % 6;
        int32_t row = i / 6;
        int32_t dx = 80 + col * ((surf->width - 160) / 6);
        int32_t dy = 80 + row * ((surf->height - 140) / 4);
        sol_blit_scaled(surf, SOL_RECT(dx, dy, sz, sz), &app->sprite_surf,
                        SOL_RECT(0, 0, VB_SPRITE_SZ, VB_SPRITE_SZ), true, SOL_BLEND_SRC_OVER);
    }
}

static void vb_scene_alpha_overdraw(sol_surface_t *surf, uint64_t tick) {
    int i;
    int32_t s = (int32_t)((tick / 10u) % 120u);
    sol_clear(surf, SOL_RGB(10, 12, 20));
    for (i = 0; i < 16; ++i) {
        int32_t inset = i * 12 + (s / 4);
        sol_fill_rect(surf,
                      SOL_RECT(inset, inset, surf->width - inset * 2, surf->height - inset * 2),
                      SOL_ARGB(42, (uint8_t)(40 + i * 12), (uint8_t)(220 - i * 10), 255u));
    }
}

#ifdef SOL_USE_GPU
/* ============================================================================
 * GPU Command Stream Recorders
 * ============================================================================ */

static void vb_rec_de_frame(sol_cmd_list_t *cmds, int32_t w, int32_t h, uint64_t tick) {
    int32_t half_w = (w - 48) / 2;
    int32_t pan_h = h - 40;
    int32_t ox = (int32_t)((tick / 12u) % 240u);
    int32_t fx = (w / 2 - 210) + ((ox < 120) ? (ox - 60) : (180 - ox));
    int32_t fy = h / 2 - 130;
    int i;

    sol_cmd_gradient_4(cmds, SOL_RECT(0, 0, w, h), SOL_RGB(18, 28, 72), SOL_RGB(120, 35, 95),
                       SOL_RGB(45, 95, 130), SOL_RGB(18, 55, 78));

    sol_cmd_box_shadow(cmds, SOL_RECT(16, 20, half_w, pan_h), 12, 0, 8, 16, 0,
                       SOL_ARGB(140, 0, 0, 0));
    sol_cmd_fill_rounded_rect_ex(cmds, SOL_RECT(16, 20, half_w, pan_h), SOL_CORNERS(12, 12, 12, 12),
                                 SOL_ARGB(195, 22, 25, 44));

    sol_cmd_box_shadow(cmds, SOL_RECT(32 + half_w, 20, half_w, pan_h), 12, 0, 8, 16, 0,
                       SOL_ARGB(140, 0, 0, 0));
    sol_cmd_fill_rounded_rect_ex(cmds, SOL_RECT(32 + half_w, 20, half_w, pan_h),
                                 SOL_CORNERS(12, 12, 12, 12), SOL_ARGB(195, 22, 25, 44));

    for (i = 0; i < 20; ++i) {
        int32_t by = 36 + i * 36;
        if (by + 30 < h - 20) {
            sol_cmd_fill_rounded_rect_ex(cmds, SOL_RECT(48 + half_w, by, half_w - 32, 28),
                                         SOL_CORNERS(8, 8, 8, 8), SOL_RGB(34, 38, 66));
        }
    }

    sol_cmd_box_shadow(cmds, SOL_RECT(fx, fy, 420, 260), 12, 0, 10, 20, 0, SOL_ARGB(160, 0, 0, 0));
    sol_cmd_blur_rounded(cmds, SOL_RECT(fx, fy, 420, 260), 12, 10);
    sol_cmd_fill_rounded_rect_ex(cmds, SOL_RECT(fx, fy, 420, 260), SOL_CORNERS(12, 12, 12, 12),
                                 SOL_ARGB(175, 22, 25, 44));
    sol_cmd_draw_rounded_rect(cmds, SOL_RECT(fx, fy, 420, 260), 12, 1,
                              SOL_ARGB(130, 160, 190, 255));
}

static void vb_rec_cards_shadows(sol_cmd_list_t *cmds, int32_t w, int32_t h, uint64_t tick) {
    int i;
    int32_t wave = (int32_t)((tick / 10u) % 40u);
    int32_t shift = (wave < 20) ? wave : (40 - wave);

    sol_cmd_clear(cmds, SOL_RGB(16, 18, 28));
    for (i = 0; i < 48; ++i) {
        int32_t col = i % 8;
        int32_t row = i / 8;
        int32_t cw = (w - 100) / 8;
        int32_t ch = (h - 100) / 6;
        sol_rect_t card = SOL_RECT(20 + col * (cw + 8) + (shift / 2), 20 + row * (ch + 8), cw, ch);
        sol_cmd_box_shadow(cmds, card, 12, 0, 6, 12, 0, SOL_ARGB(150, 0, 0, 0));
        sol_cmd_fill_rounded_rect_ex(
            cmds, card, SOL_CORNERS(12, 12, 12, 12),
            SOL_ARGB(220, (uint8_t)(40 + col * 22), (uint8_t)(50 + row * 28), 110));
        sol_cmd_draw_rounded_rect(cmds, card, 12, 1, SOL_ARGB(80, 255, 255, 255));
    }
}

static void vb_rec_gradients(sol_cmd_list_t *cmds, int32_t w, int32_t h, uint64_t tick) {
    int32_t t = (int32_t)((tick / 6u) % 600u);
    int32_t osc = (t < 300) ? t : (600 - t);
    int32_t cx = w / 2 + (osc - 150) * 2;
    int32_t cy = h / 2;
    int32_t rad = h / 3;

    sol_cmd_gradient_4(cmds, SOL_RECT(0, 0, w, h), SOL_RGB(25, 15, 55), SOL_RGB(185, 50, 110),
                       SOL_RGB(255, 190, 90), SOL_RGB(60, 25, 90));
    sol_cmd_box_shadow(cmds, SOL_RECT(cx - rad / 2, cy - rad / 2, rad, rad), rad / 2, 0, 0, rad, 0,
                       SOL_ARGB(220, 90, 180, 255));
    sol_cmd_box_shadow(cmds, SOL_RECT(cx - rad / 4, cy - rad / 4, rad / 2, rad / 2), rad / 4, 0, 0,
                       rad / 2, 0, SOL_ARGB(240, 255, 255, 220));
}

static void vb_rec_blur_storm(sol_cmd_list_t *cmds, int32_t w, int32_t h, uint64_t tick) {
    int i;
    int32_t ox = (int32_t)((tick / 8u) % 200u);
    int32_t mv = (ox < 100) ? ox : (200 - ox);

    sol_cmd_gradient_4(cmds, SOL_RECT(0, 0, w, h), SOL_RGB(30, 50, 140), SOL_RGB(220, 60, 120),
                       SOL_RGB(240, 180, 50), SOL_RGB(25, 160, 140));
    sol_cmd_fill_circle(cmds, w / 3 + mv, h / 2, 130, SOL_RGB(255, 90, 90));
    sol_cmd_fill_circle(cmds, (w * 2) / 3 - mv, h / 2, 110, SOL_RGB(70, 230, 160));

    for (i = 0; i < 4; ++i) {
        int32_t px = 40 + (i % 2) * (w / 2 - 20) + mv / 2;
        int32_t py = 40 + (i / 2) * (h / 2 - 20);
        int32_t pw = w / 2 - 100;
        int32_t ph = h / 2 - 80;
        sol_rect_t pane = SOL_RECT(px, py, pw, ph);
        sol_cmd_blur_rounded(cmds, pane, 16, 14);
        sol_cmd_fill_rounded_rect_ex(cmds, pane, SOL_CORNERS(16, 16, 16, 16),
                                     SOL_ARGB(95, 20, 24, 42));
        sol_cmd_draw_rounded_rect(cmds, pane, 16, 1, SOL_ARGB(140, 255, 255, 255));
    }
}

static void vb_rec_blit_storm(sol_cmd_list_t *cmds, const vb_app_t *app, int32_t w, int32_t h,
                              uint64_t tick) {
    int i;
    int32_t pulse = (int32_t)((tick / 8u) % 120u);
    int32_t sz = 64 + ((pulse < 60) ? pulse : (120 - pulse));
    sol_cmd_clear(cmds, SOL_RGB(14, 16, 26));

    for (i = 0; i < 24; ++i) {
        int32_t col = i % 6;
        int32_t row = i / 6;
        int32_t dx = 80 + col * ((w - 160) / 6);
        int32_t dy = 80 + row * ((h - 140) / 4);
        sol_cmd_blit(cmds, SOL_RECT(dx, dy, sz, sz), &app->sprite_surf,
                     SOL_RECT(0, 0, VB_SPRITE_SZ, VB_SPRITE_SZ), SOL_COLOR_WHITE, true,
                     SOL_BLEND_SRC_OVER, 1u);
    }
}

static void vb_rec_alpha_overdraw(sol_cmd_list_t *cmds, int32_t w, int32_t h, uint64_t tick) {
    int i;
    int32_t s = (int32_t)((tick / 10u) % 120u);
    sol_cmd_clear(cmds, SOL_RGB(10, 12, 20));
    for (i = 0; i < 16; ++i) {
        int32_t inset = i * 12 + (s / 4);
        sol_cmd_fill_rect(cmds, SOL_RECT(inset, inset, w - inset * 2, h - inset * 2),
                          SOL_ARGB(42, (uint8_t)(40 + i * 12), (uint8_t)(220 - i * 10), 255u));
    }
}
#endif /* SOL_USE_GPU */

/* ============================================================================
 * Summary & HUD Drawing (CPU + GPU Command List)
 * ============================================================================ */

static void vb_print_summary_console(const vb_app_t *app) {
    int i;
    double fps_sum = 0.0;
    printf("\n====================================================================\n");
    printf(" SolsticeSFG Live Visual Benchmark Summary (%dx%d)\n", app->last_w, app->last_h);
    printf(" Mode: %s  |  Device: %s  |  Threads: %d (%s)\n", vb_mode_short_name(app),
           vb_backend_label(app), sol_mt_thread_count(), (sol_mt_thread_count() > 1) ? "MT" : "1T");
    printf("====================================================================\n");
    for (i = 0; i < VB_SCENE_COUNT; ++i) {
        const vb_scene_stat_t *st = &app->stats[i];
        fps_sum += st->avg_fps;
        printf("  %-36s | %6.1f FPS | %6.2f ms | %6.0f MPix/s\n", k_vb_names[i], st->avg_fps,
               st->avg_ms, st->avg_mpix);
    }
    printf("--------------------------------------------------------------------\n");
    printf("  Overall Average                      | %6.1f FPS\n", fps_sum / VB_SCENE_COUNT);
    printf("====================================================================\n");
}

static void vb_emit_summary(sol_surface_t *surf, sol_cmd_list_t *cmds, vb_app_t *app, int32_t w,
                            int32_t h) {
    int32_t cw = vb_min_i32(840, w - 32);
    int32_t ch = vb_min_i32(430, h - 32);
    sol_rect_t card = SOL_RECT((w - cw) / 2, (h - ch) / 2, cw, ch);
    sol_text_style_t st;
    char line[220];
    double fps_sum = 0.0;
    int i;

    if (cmds != NULL) {
        sol_cmd_gradient_4(cmds, SOL_RECT(0, 0, w, h), SOL_RGB(14, 18, 40), SOL_RGB(48, 22, 62),
                           SOL_RGB(20, 48, 72), SOL_RGB(12, 16, 28));
        sol_cmd_box_shadow(cmds, card, 14, 0, 10, 24, 0, SOL_ARGB(170, 0, 0, 0));
        sol_cmd_fill_rounded_rect_ex(cmds, card, SOL_CORNERS(14, 14, 14, 14),
                                     SOL_ARGB(220, 18, 20, 34));
        sol_cmd_draw_rounded_rect(cmds, card, 14, 1, SOL_ARGB(140, 140, 180, 255));
    } else {
        sol_fill_rect_gradient_4(surf, SOL_RECT(0, 0, w, h), SOL_RGB(14, 18, 40),
                                 SOL_RGB(48, 22, 62), SOL_RGB(20, 48, 72), SOL_RGB(12, 16, 28));
        sol_draw_box_shadow(surf, card, 14, 0, 10, 24, 0, SOL_ARGB(170, 0, 0, 0));
        sol_fill_rounded_rect_aa(surf, card, 14, SOL_ARGB(220, 18, 20, 34));
        sol_draw_rounded_rect_aa(surf, card, 14, 1, SOL_ARGB(140, 140, 180, 255));
    }

    snprintf(line, sizeof(line), "SolsticeSFG Visual Benchmark Summary [%s]",
             vb_mode_short_name(app));
    st = sol_text_style_default(SOL_COLOR_WHITE);
    st.px_height = 22;
    st.flags = SOL_TEXT_BOLD;
    if (cmds != NULL) {
        sol_text_record_box(cmds, &app->font, SOL_RECT(card.x + 24, card.y + 20, card.w - 48, 28),
                            line, (size_t)-1, &st, SOL_ALIGN_LEFT, SOL_VALIGN_TOP, SOL_WRAP_NONE);
    } else {
        sol_text_draw(surf, &app->font, card.x + 24, card.y + 20, line, (size_t)-1, &st);
    }

    snprintf(line, sizeof(line), "Resolution: %dx%d  |  Device: %.120s  |  Threads: %d", w, h,
             vb_backend_label(app), sol_mt_thread_count());
    st = sol_text_style_default(SOL_RGB(165, 205, 255));
    st.px_height = 14;
    if (cmds != NULL) {
        sol_text_record_box(cmds, &app->font, SOL_RECT(card.x + 24, card.y + 52, card.w - 48, 20),
                            line, (size_t)-1, &st, SOL_ALIGN_LEFT, SOL_VALIGN_TOP, SOL_WRAP_NONE);
        sol_cmd_fill_rect(cmds, SOL_RECT(card.x + 24, card.y + 78, card.w - 48, 1),
                          SOL_ARGB(80, 255, 255, 255));
    } else {
        sol_text_draw(surf, &app->font, card.x + 24, card.y + 52, line, (size_t)-1, &st);
        sol_draw_hline(surf, card.x + 24, card.y + 78, card.w - 48, SOL_ARGB(80, 255, 255, 255));
    }

    for (i = 0; i < VB_SCENE_COUNT; ++i) {
        const vb_scene_stat_t *sc = &app->stats[i];
        int32_t ry = card.y + 92 + i * 40;
        sol_color_t row_bg = (i % 2 == 0) ? SOL_ARGB(80, 35, 42, 70) : SOL_ARGB(40, 25, 30, 52);
        sol_color_t col_fps =
            (sc->avg_fps >= 60.0)
                ? SOL_RGB(95, 245, 150)
                : ((sc->avg_fps >= 30.0) ? SOL_RGB(255, 210, 80) : SOL_RGB(255, 95, 110));

        fps_sum += sc->avg_fps;
        if (cmds != NULL) {
            sol_cmd_fill_rounded_rect_ex(cmds, SOL_RECT(card.x + 24, ry, card.w - 48, 32),
                                         SOL_CORNERS(6, 6, 6, 6), row_bg);
        } else {
            sol_fill_rounded_rect_aa(surf, SOL_RECT(card.x + 24, ry, card.w - 48, 32), 6, row_bg);
        }

        st = sol_text_style_default(SOL_RGB(230, 235, 250));
        st.px_height = 15;
        if (cmds != NULL) {
            sol_text_record_box(cmds, &app->font, SOL_RECT(card.x + 36, ry + 7, 360, 24),
                                k_vb_names[i], (size_t)-1, &st, SOL_ALIGN_LEFT, SOL_VALIGN_TOP,
                                SOL_WRAP_NONE);
        } else {
            sol_text_draw(surf, &app->font, card.x + 36, ry + 7, k_vb_names[i], (size_t)-1, &st);
        }

        snprintf(line, sizeof(line), "%6.1f FPS   |   %5.2f ms   |   %5.0f MPix/s", sc->avg_fps,
                 sc->avg_ms, sc->avg_mpix);
        st = sol_text_style_default(col_fps);
        st.px_height = 15;
        st.flags = SOL_TEXT_BOLD;
        if (cmds != NULL) {
            sol_text_record_box(cmds, &app->font, SOL_RECT(card.x + card.w - 390, ry, 354, 32),
                                line, (size_t)-1, &st, SOL_ALIGN_RIGHT, SOL_VALIGN_MIDDLE,
                                SOL_WRAP_NONE);
        } else {
            sol_text_draw_box(surf, &app->font, SOL_RECT(card.x + card.w - 390, ry, 354, 32), line,
                              (size_t)-1, &st, SOL_ALIGN_RIGHT, SOL_VALIGN_MIDDLE, SOL_WRAP_NONE);
        }
    }

    snprintf(line, sizeof(line), "Overall Mean: %.1f FPS", fps_sum / VB_SCENE_COUNT);
    st = sol_text_style_default(SOL_RGB(120, 255, 175));
    st.px_height = 18;
    st.flags = SOL_TEXT_BOLD;
    if (cmds != NULL) {
        sol_cmd_fill_rect(cmds, SOL_RECT(card.x + 24, card.y + 342, card.w - 48, 1),
                          SOL_ARGB(80, 255, 255, 255));
        sol_text_record_box(cmds, &app->font, SOL_RECT(card.x + 24, card.y + 356, card.w - 48, 24),
                            line, (size_t)-1, &st, SOL_ALIGN_LEFT, SOL_VALIGN_TOP, SOL_WRAP_NONE);
        st = sol_text_style_default(SOL_RGB(160, 170, 200));
        st.px_height = 13;
        sol_text_record_box(
            cmds, &app->font, SOL_RECT(card.x + 24, card.y + 390, card.w - 48, 20),
            "[G] D3D11/GL/CPU  [F11] Fullscreen  [R] Re-run  [1-6] Scene  [M] MT  [V] SIMD",
            (size_t)-1, &st, SOL_ALIGN_LEFT, SOL_VALIGN_TOP, SOL_WRAP_NONE);
    } else {
        sol_draw_hline(surf, card.x + 24, card.y + 342, card.w - 48, SOL_ARGB(80, 255, 255, 255));
        sol_text_draw(surf, &app->font, card.x + 24, card.y + 356, line, (size_t)-1, &st);
        st = sol_text_style_default(SOL_RGB(160, 170, 200));
        st.px_height = 13;
        sol_text_draw(
            surf, &app->font, card.x + 24, card.y + 390,
            "[G] D3D11/GL/CPU  [F11] Fullscreen  [R] Re-run  [1-6] Scene  [M] MT  [V] SIMD",
            (size_t)-1, &st);
    }
}

static void vb_emit_hud(sol_surface_t *surf, sol_cmd_list_t *cmds, vb_app_t *app, int32_t w,
                        int32_t h, uint64_t elapsed_ms) {
    sol_rect_t hud = SOL_RECT(w - 456, 16, 440, 236);
    sol_text_style_t st;
    char line[220];
    int i;
    sol_color_t fps_col = (app->cur_fps >= 60.0) ? SOL_RGB(95, 245, 150)
                                                 : ((app->cur_fps >= 30.0) ? SOL_RGB(255, 210, 80)
                                                                           : SOL_RGB(255, 95, 110));

    if (cmds != NULL) {
        sol_cmd_box_shadow(cmds, hud, 12, 0, 6, 14, 0, SOL_ARGB(170, 0, 0, 0));
        sol_cmd_fill_rounded_rect_ex(cmds, hud, SOL_CORNERS(12, 12, 12, 12),
                                     SOL_ARGB(215, 16, 18, 30));
        sol_cmd_draw_rounded_rect(cmds, hud, 12, 1, SOL_ARGB(130, 140, 180, 255));
    } else {
        sol_draw_box_shadow(surf, hud, 12, 0, 6, 14, 0, SOL_ARGB(170, 0, 0, 0));
        sol_fill_rounded_rect_aa(surf, hud, 12, SOL_ARGB(215, 16, 18, 30));
        sol_draw_rounded_rect_aa(surf, hud, 12, 1, SOL_ARGB(130, 140, 180, 255));
    }

    st = sol_text_style_default(SOL_COLOR_WHITE);
    st.px_height = 15;
    st.flags = SOL_TEXT_BOLD;
    if (cmds != NULL) {
        sol_text_record_box(cmds, &app->font, SOL_RECT(hud.x + 14, hud.y + 12, hud.w - 28, 20),
                            k_vb_names[app->scene], (size_t)-1, &st, SOL_ALIGN_LEFT, SOL_VALIGN_TOP,
                            SOL_WRAP_NONE);
    } else {
        sol_text_draw(surf, &app->font, hud.x + 14, hud.y + 12, k_vb_names[app->scene], (size_t)-1,
                      &st);
    }

    snprintf(line, sizeof(line), "%.1f FPS  |  %.2f ms  |  %.0f MPix/s", app->cur_fps, app->cur_ms,
             app->cur_mpix);
    st = sol_text_style_default(fps_col);
    st.px_height = 20;
    st.flags = SOL_TEXT_BOLD;
    if (cmds != NULL) {
        sol_text_record_box(cmds, &app->font, SOL_RECT(hud.x + 14, hud.y + 36, hud.w - 28, 24),
                            line, (size_t)-1, &st, SOL_ALIGN_LEFT, SOL_VALIGN_TOP, SOL_WRAP_NONE);
    } else {
        sol_text_draw(surf, &app->font, hud.x + 14, hud.y + 36, line, (size_t)-1, &st);
    }

    snprintf(line, sizeof(line), "[G] %s | %.40s | [M] %dT", vb_mode_short_name(app),
             vb_backend_label(app), sol_mt_thread_count());
    st = sol_text_style_default(SOL_RGB(180, 215, 255));
    st.px_height = 13;
    if (cmds != NULL) {
        sol_text_record_box(cmds, &app->font, SOL_RECT(hud.x + 14, hud.y + 66, hud.w - 28, 18),
                            line, (size_t)-1, &st, SOL_ALIGN_LEFT, SOL_VALIGN_TOP, SOL_WRAP_NONE);
    } else {
        sol_text_draw(surf, &app->font, hud.x + 14, hud.y + 66, line, (size_t)-1, &st);
    }

    if (app->suite_running) {
        uint64_t total_dur = VB_WARMUP_MS + VB_MEASURE_MS;
        int32_t pct = (int32_t)((elapsed_ms * 100u) / total_dur);
        if (pct > 100) {
            pct = 100;
        }
        snprintf(line, sizeof(line), "AUTO %d/%d (%d%%) | %dx%d | [F11] Fullscreen",
                 (int)(app->scene + 1), VB_SCENE_COUNT, (int)pct, w, h);
        st = sol_text_style_default(SOL_RGB(255, 210, 95));
    } else {
        snprintf(line, sizeof(line), "%dx%d | [F11] Fullscreen | [R] Re-run | [1-6]", w, h);
        st = sol_text_style_default(SOL_RGB(160, 170, 200));
    }
    st.px_height = 13;
    if (cmds != NULL) {
        sol_text_record_box(cmds, &app->font, SOL_RECT(hud.x + 14, hud.y + 88, hud.w - 28, 18),
                            line, (size_t)-1, &st, SOL_ALIGN_LEFT, SOL_VALIGN_TOP, SOL_WRAP_NONE);
    } else {
        sol_text_draw(surf, &app->font, hud.x + 14, hud.y + 88, line, (size_t)-1, &st);
    }

    if (app->suite_running) {
        int32_t bar_w = hud.w - 28;
        int32_t fill_w = (int32_t)(((uint64_t)bar_w * elapsed_ms) / (VB_WARMUP_MS + VB_MEASURE_MS));
        if (fill_w > bar_w) {
            fill_w = bar_w;
        }
        if (cmds != NULL) {
            sol_cmd_fill_rounded_rect_ex(cmds, SOL_RECT(hud.x + 14, hud.y + 109, bar_w, 6),
                                         SOL_CORNERS(3, 3, 3, 3), SOL_RGB(35, 40, 62));
            if (fill_w > 0) {
                sol_cmd_fill_rounded_rect_ex(cmds, SOL_RECT(hud.x + 14, hud.y + 109, fill_w, 6),
                                             SOL_CORNERS(3, 3, 3, 3), SOL_RGB(95, 220, 165));
            }
        } else {
            sol_fill_rounded_rect_aa(surf, SOL_RECT(hud.x + 14, hud.y + 109, bar_w, 6), 3,
                                     SOL_RGB(35, 40, 62));
            if (fill_w > 0) {
                sol_fill_rounded_rect_aa(surf, SOL_RECT(hud.x + 14, hud.y + 109, fill_w, 6), 3,
                                         SOL_RGB(95, 220, 165));
            }
        }
    }

    {
        sol_rect_t gr = SOL_RECT(hud.x + 14, hud.y + 124, hud.w - 28, 96);
        int32_t y_60fps = gr.y + gr.h - (int32_t)((16.66 / 33.33) * gr.h);
        if (cmds != NULL) {
            sol_cmd_fill_rect(cmds, gr, SOL_RGB(10, 12, 22));
            sol_cmd_fill_rect(cmds, SOL_RECT(gr.x, y_60fps, gr.w, 1), SOL_ARGB(100, 95, 245, 150));
        } else {
            sol_fill_rect(surf, gr, SOL_RGB(10, 12, 22));
            sol_draw_hline(surf, gr.x, y_60fps, gr.w, SOL_ARGB(100, 95, 245, 150));
        }

        for (i = 0; i < VB_HISTORY; ++i) {
            int idx = (app->hist_pos + i) % VB_HISTORY;
            double ms = app->frame_ms_hist[idx];
            int32_t bx = gr.x + (i * gr.w) / VB_HISTORY;
            int32_t bw = vb_max_i32(1, gr.w / VB_HISTORY);
            int32_t bh;
            sol_color_t bar_c;

            if (ms <= 0.0) {
                continue;
            }
            if (ms > 33.33) {
                ms = 33.33;
            }
            bh = (int32_t)((ms / 33.33) * (double)(gr.h - 2));
            if (bh < 1) {
                bh = 1;
            }
            bar_c = (ms <= 16.66) ? SOL_RGB(90, 235, 150) : SOL_RGB(255, 130, 90);
            if (cmds != NULL) {
                sol_cmd_fill_rect(cmds, SOL_RECT(bx, gr.y + gr.h - bh, bw, bh), bar_c);
            } else {
                sol_fill_rect(surf, SOL_RECT(bx, gr.y + gr.h - bh, bw, bh), bar_c);
            }
        }
        if (cmds != NULL) {
            sol_cmd_draw_rounded_rect(cmds, gr, 0, 1, SOL_ARGB(90, 255, 255, 255));
        } else {
            sol_draw_rect(surf, gr, SOL_ARGB(90, 255, 255, 255));
        }
    }
}

static void vb_render_frame(sol_window_t *win, vb_app_t *app) {
    sol_surface_t *surf = sol_window_surface(win);
    uint64_t now_ms = sol_time_ms();
    uint64_t t0 = sol_time_ns();
    uint64_t tick = now_ms - app->start_ms;
    uint64_t t1;
    double ms;
    int32_t w;
    int32_t h;

    if (surf == NULL) {
        return;
    }
    w = surf->width;
    h = surf->height;

    if (w != app->last_w || h != app->last_h) {
        app->last_w = w;
        app->last_h = h;
        if (app->suite_running && app->scene < VB_SCENE_COUNT) {
            memset(&app->stats[app->scene], 0, sizeof(app->stats[app->scene]));
            app->scene_start_ms = now_ms;
        }
    }

#ifdef SOL_USE_GPU
    if (app->mode != VB_MODE_CPU && app->gpu != NULL) {
        sol_cmd_list_reset(&app->cmds);
        if (app->scene >= VB_SCENE_COUNT) {
            vb_emit_summary(NULL, &app->cmds, app, w, h);
        } else {
            switch (app->scene) {
            case 0:
                vb_rec_de_frame(&app->cmds, w, h, tick);
                break;
            case 1:
                vb_rec_cards_shadows(&app->cmds, w, h, tick);
                break;
            case 2:
                vb_rec_gradients(&app->cmds, w, h, tick);
                break;
            case 3:
                vb_rec_blur_storm(&app->cmds, w, h, tick);
                break;
            case 4:
                vb_rec_blit_storm(&app->cmds, app, w, h, tick);
                break;
            default:
                vb_rec_alpha_overdraw(&app->cmds, w, h, tick);
                break;
            }
            vb_emit_hud(NULL, &app->cmds, app, w, h, now_ms - app->scene_start_ms);
        }

        if (sol_gpu_exec(app->gpu, &app->cmds, w, h)) {
            sol_gpu_present(app->gpu, false);
            if (app->scene >= VB_SCENE_COUNT) {
                return;
            }
        } else {
            fprintf(stderr, "[GPU] Frame execution failed, falling back to CPU.\n");
            app->mode = VB_MODE_CPU;
            vb_update_window_title(win, app);
            if (app->suite_running) {
                vb_start_suite(app);
            }
        }
    }
    if (app->mode == VB_MODE_CPU)
#endif
    {
        if (app->scene >= VB_SCENE_COUNT) {
            vb_emit_summary(surf, NULL, app, w, h);
            sol_window_present(win);
            return;
        }

        switch (app->scene) {
        case 0:
            vb_scene_de_frame(surf, tick);
            break;
        case 1:
            vb_scene_cards_shadows(surf, tick);
            break;
        case 2:
            vb_scene_gradients(surf, tick);
            break;
        case 3:
            vb_scene_blur_storm(surf, tick);
            break;
        case 4:
            vb_scene_blit_storm(surf, app, tick);
            break;
        default:
            vb_scene_alpha_overdraw(surf, tick);
            break;
        }

        vb_emit_hud(surf, NULL, app, w, h, now_ms - app->scene_start_ms);
        sol_window_present(win);
    }

    t1 = sol_time_ns();
    ms = (double)(t1 - t0) / 1e6;
    if (ms < 0.01) {
        ms = 0.01;
    }
    app->cur_ms = app->cur_ms * 0.85 + ms * 0.15;
    app->cur_fps = 1000.0 / app->cur_ms;
    app->cur_mpix = ((double)w * (double)h) / (app->cur_ms * 1000.0);
    app->frame_ms_hist[app->hist_pos] = ms;
    app->hist_pos = (app->hist_pos + 1) % VB_HISTORY;

    if (app->suite_running) {
        uint64_t elapsed = now_ms - app->scene_start_ms;
        if (elapsed >= VB_WARMUP_MS) {
            vb_scene_stat_t *st = &app->stats[app->scene];
            st->frames++;
            st->total_ms += ms;
        }
        if (elapsed >= VB_WARMUP_MS + VB_MEASURE_MS) {
            vb_scene_stat_t *st = &app->stats[app->scene];
            if (st->frames > 0u && st->total_ms > 0.0) {
                st->avg_ms = st->total_ms / (double)st->frames;
                st->avg_fps = 1000.0 / st->avg_ms;
                st->avg_mpix = ((double)w * (double)h) / (st->avg_ms * 1000.0);
            }
            st->done = true;
            app->scene++;
            app->scene_start_ms = now_ms;
            if (app->scene >= VB_SCENE_COUNT) {
                app->suite_running = false;
                if (!app->summary_printed) {
                    app->summary_printed = true;
                    vb_print_summary_console(app);
                }
            }
        }
    }
}

static void vb_paint_cb(sol_window_t *win, void *user_data) {
    vb_render_frame(win, (vb_app_t *)user_data);
}

#ifdef SOL_USE_GPU
static bool vb_recreate_for_mode(sol_window_t **win_ptr, vb_app_t *app, vb_render_mode_t new_mode) {
    sol_window_t *old_win = *win_ptr;
    bool was_fs = false;
    int32_t ww = 1280;
    int32_t wh = 720;
    sol_window_t *new_win;

    if (old_win != NULL) {
        was_fs = sol_window_is_fullscreen(old_win);
        if (!was_fs) {
            sol_window_get_size(old_win, &ww, &wh);
            if (ww < 320) {
                ww = 1280;
            }
            if (wh < 240) {
                wh = 720;
            }
        }
        sol_window_set_paint_cb(old_win, NULL, NULL);
    }

    if (app->gpu != NULL) {
        sol_gpu_destroy(app->gpu);
        app->gpu = NULL;
    }
    if (old_win != NULL) {
        sol_window_destroy(old_win);
        *win_ptr = NULL;
    }

    new_win = sol_window_create("SolsticeSFG Visual Benchmark", ww, wh);
    if (new_win == NULL) {
        return false;
    }
    *win_ptr = new_win;
    app->mode = new_mode;

    if (new_mode == VB_MODE_D3D11 || new_mode == VB_MODE_GL) {
        sol_gpu_api_t api = (new_mode == VB_MODE_D3D11) ? SOL_GPU_D3D11 : SOL_GPU_OPENGL;
        app->gpu = sol_gpu_create_api(new_win, api);
        if (app->gpu == NULL) {
            fprintf(stderr, "[GPU] Failed to init %s, falling back to CPU.\n",
                    (new_mode == VB_MODE_D3D11) ? "D3D11" : "OpenGL 3.3");
            app->mode = VB_MODE_CPU;
        }
    }

    if (was_fs) {
        sol_window_set_fullscreen(new_win, true);
    }
    sol_window_set_paint_cb(new_win, vb_paint_cb, app);
    vb_update_window_title(new_win, app);
    printf("[Mode] Switched to %s (%s)\n", vb_mode_short_name(app), vb_backend_label(app));

    memset(app->frame_ms_hist, 0, sizeof(app->frame_ms_hist));
    app->hist_pos = 0;
    app->last_w = 0;
    app->last_h = 0;
    vb_start_suite(app);
    return true;
}
#endif

int main(void) {
    sol_window_t *win = NULL;
    static vb_app_t app;
    sol_event_t ev;
    bool running = true;

    memset(&app, 0, sizeof(app));
    app.start_ms = sol_time_ms();
    app.cur_ms = 16.0;
    app.cur_fps = 60.0;
    app.mode = VB_MODE_CPU;

    sol_mt_init(0);
    vb_init_assets(&app);

#ifdef SOL_USE_GPU
    sol_cmd_list_init(&app.cmds, 256u);
    if (!vb_recreate_for_mode(&win, &app, VB_MODE_D3D11)) {
        fprintf(stderr, "Failed to create benchmark window\n");
        sol_cmd_list_destroy(&app.cmds);
        sol_font_destroy(&app.font);
        sol_mt_shutdown();
        return 1;
    }
#else
    win = sol_window_create("SolsticeSFG Visual Benchmark", 1280, 720);
    if (win == NULL) {
        fprintf(stderr, "Failed to create benchmark window\n");
        sol_font_destroy(&app.font);
        sol_mt_shutdown();
        return 1;
    }
    sol_window_set_paint_cb(win, vb_paint_cb, &app);
    vb_update_window_title(win, &app);
    vb_start_suite(&app);
#endif

    while (running) {
        int32_t pending_mode = -1;

        while (sol_window_poll_event(win, &ev)) {
            if (ev.type == SOL_EVENT_QUIT) {
                running = false;
            } else if (ev.type == SOL_EVENT_KEY_DOWN) {
                if (ev.key == SOL_KEY_ESCAPE) {
                    if (sol_window_is_fullscreen(win)) {
                        sol_window_set_fullscreen(win, false);
                    } else {
                        running = false;
                    }
                } else if (ev.key == SOL_KEY_F11) {
                    bool next_fs = !sol_window_is_fullscreen(win);
                    sol_window_set_fullscreen(win, next_fs);
                    app.last_w = 0;
                    app.last_h = 0;
                    if (app.suite_running) {
                        vb_start_suite(&app);
                    }
                } else if (ev.key == SOL_KEY_R) {
                    vb_start_suite(&app);
                } else if (ev.key >= SOL_KEY_1 && ev.key <= SOL_KEY_6) {
                    app.scene = (int32_t)(ev.key - SOL_KEY_1);
                    app.suite_running = false;
                } else if (ev.key == SOL_KEY_M) {
                    if (sol_mt_thread_count() > 1) {
                        sol_mt_shutdown();
                    } else {
                        sol_mt_init(0);
                    }
                    if (app.suite_running) {
                        vb_start_suite(&app);
                    }
                } else if (ev.key == SOL_KEY_V) {
                    sol_simd_set_enabled(!sol_simd_is_enabled());
                    if (app.suite_running) {
                        vb_start_suite(&app);
                    }
                }
#ifdef SOL_USE_GPU
                else if (ev.key == SOL_KEY_G) {
                    if (app.mode == VB_MODE_D3D11) {
                        pending_mode = VB_MODE_GL;
                    } else if (app.mode == VB_MODE_GL) {
                        pending_mode = VB_MODE_CPU;
                    } else {
                        pending_mode = VB_MODE_D3D11;
                    }
                    break;
                }
#endif
            }
        }

#ifdef SOL_USE_GPU
        if (pending_mode >= 0) {
            if (!vb_recreate_for_mode(&win, &app, (vb_render_mode_t)pending_mode)) {
                running = false;
                break;
            }
            continue;
        }
#else
        (void)pending_mode;
#endif

        vb_render_frame(win, &app);
        sol_sleep_ms(0u);
    }

#ifdef SOL_USE_GPU
    sol_gpu_destroy(app.gpu);
    sol_cmd_list_destroy(&app.cmds);
#endif
    sol_window_destroy(win);
    sol_font_destroy(&app.font);
    sol_mt_shutdown();
    return 0;
}
