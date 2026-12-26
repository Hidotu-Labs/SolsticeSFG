#include "sol_test.h"

static void test_cmd_stream_parity(void) {
    static uint32_t fb_direct[64 * 64];
    static uint32_t fb_cmd[64 * 64];
    uint8_t mask[16];
    sol_surface_t s_dir;
    sol_surface_t s_cmd;
    sol_cmd_t fixed_buf[32];
    sol_cmd_list_t list;
    size_t i;

    for (i = 0u; i < 16u; ++i) {
        mask[i] = (uint8_t)(i * 16u);
    }

    TEST_ASSERT(sol_surface_init(&s_dir, fb_direct, 64, 64, 64) == SOL_OK);
    TEST_ASSERT(sol_surface_init(&s_cmd, fb_cmd, 64, 64, 64) == SOL_OK);
    TEST_ASSERT(sol_cmd_list_init_fixed(&list, fixed_buf, 32u) == SOL_OK);

    /* Direct CPU render */
    sol_fill_rect_gradient_4(&s_dir, SOL_RECT(0, 0, 64, 64), SOL_RGB(20, 30, 60),
                             SOL_RGB(90, 40, 80), SOL_RGB(30, 80, 100), SOL_RGB(10, 20, 40));
    sol_draw_box_shadow(&s_dir, SOL_RECT(10, 10, 44, 44), 8, 0, 2, 4, 0, SOL_ARGB(140, 0, 0, 0));
    sol_fill_rounded_rect_ex_aa(&s_dir, SOL_RECT(10, 10, 44, 44), SOL_CORNERS(8, 8, 8, 8),
                                SOL_ARGB(200, 40, 50, 90));
    sol_draw_rounded_rect_aa(&s_dir, SOL_RECT(10, 10, 44, 44), 8, 1, SOL_COLOR_WHITE);
    sol_surface_set_clip(&s_dir, SOL_RECT(12, 12, 40, 40));
    sol_fill_circle_aa(&s_dir, 32, 32, 16, SOL_ARGB(190, 255, 110, 80));
    sol_draw_line_thick_aa(&s_dir, 14, 48, 50, 16, 3, SOL_CAP_ROUND, SOL_COLOR_CYAN);
    sol_blit_alpha_mask(&s_dir, 20, 20, mask, 4, 4, 4, SOL_RECT(0, 0, 4, 4), SOL_COLOR_YELLOW);
    sol_surface_reset_clip(&s_dir);

    /* Command stream record + replay */
    sol_cmd_gradient_4(&list, SOL_RECT(0, 0, 64, 64), SOL_RGB(20, 30, 60), SOL_RGB(90, 40, 80),
                       SOL_RGB(30, 80, 100), SOL_RGB(10, 20, 40));
    sol_cmd_box_shadow(&list, SOL_RECT(10, 10, 44, 44), 8, 0, 2, 4, 0, SOL_ARGB(140, 0, 0, 0));
    sol_cmd_fill_rounded_rect_ex(&list, SOL_RECT(10, 10, 44, 44), SOL_CORNERS(8, 8, 8, 8),
                                 SOL_ARGB(200, 40, 50, 90));
    sol_cmd_draw_rounded_rect(&list, SOL_RECT(10, 10, 44, 44), 8, 1, SOL_COLOR_WHITE);
    sol_cmd_set_clip(&list, SOL_RECT(12, 12, 40, 40));
    sol_cmd_fill_circle(&list, 32, 32, 16, SOL_ARGB(190, 255, 110, 80));
    sol_cmd_draw_line_aa(&list, 14, 48, 50, 16, 3, SOL_COLOR_CYAN);
    sol_cmd_alpha_mask(&list, 20, 20, mask, 4, 4, 4, SOL_RECT(0, 0, 4, 4), SOL_COLOR_YELLOW, 1u);

    TEST_ASSERT(list.count == 8u && !list.oom);
    sol_cmd_exec_software(&list, &s_cmd);

    TEST_ASSERT(sol__memcmp(fb_direct, fb_cmd, sizeof(fb_direct)) == 0);
    TEST_ASSERT(sol_rect_equals(s_cmd.clip, SOL_RECT(0, 0, 64, 64)));
    /* Zero-copy external GPU texture command records cleanly and replays safely */
    sol_cmd_list_reset(&list);
    sol_cmd_blit_gpu_tex(&list, SOL_RECT(0, 0, 16, 16), 0x1234u, SOL_RECT(0, 0, 16, 16), 16, 16,
                         SOL_COLOR_WHITE, true, SOL_BLEND_SRC_OVER);
    TEST_ASSERT(list.count == 1u && !list.oom);
    sol_cmd_exec_software(&list, &s_cmd);

#ifndef SOL_FREESTANDING
    /* Heap dynamic growth check */
    {
        sol_cmd_list_t dyn;
        TEST_ASSERT(sol_cmd_list_init(&dyn, 2u) == SOL_OK);
        for (i = 0u; i < 20u; ++i) {
            sol_cmd_fill_rect(&dyn, SOL_RECT(0, 0, 4, 4), SOL_COLOR_RED);
        }
        TEST_ASSERT(dyn.count == 20u && dyn.capacity >= 20u && !dyn.oom);
        sol_cmd_list_destroy(&dyn);
    }
#endif
}

static void test_ui_record_parity(void) {
    static uint32_t fb_direct[320 * 200];
    static uint32_t fb_cmd[320 * 200];
    uint8_t bmp[64 * 8];
    sol_font_t font;
    sol_ui_ctx_t ctx;
    sol_widget_t root;
    sol_widget_t btn;
    sol_widget_t sld;
    sol_widget_t tog;
    sol_surface_t s_dir;
    sol_surface_t s_cmd;
    static sol_cmd_t fixed_cmds[1024];
    sol_cmd_list_t list;
    sol_input_t in;
    size_t i;

    TEST_MEMZERO(bmp, sizeof(bmp));
    for (i = 33u; i < 96u; ++i) {
        size_t off = (i - 32u) * 8u;
        bmp[off + 1u] = 0x3Cu;
        bmp[off + 2u] = 0x66u;
        bmp[off + 3u] = 0x7Eu;
        bmp[off + 4u] = 0x66u;
        bmp[off + 5u] = 0x66u;
        bmp[off + 6u] = 0x3Cu;
    }
    TEST_ASSERT(sol_font_init_bitmap(&font, bmp, 8, 8, 32u, 64u, true) == SOL_OK);
    TEST_ASSERT(sol_surface_init(&s_dir, fb_direct, 320, 200, 320) == SOL_OK);
    TEST_ASSERT(sol_surface_init(&s_cmd, fb_cmd, 320, 200, 320) == SOL_OK);
    TEST_ASSERT(sol_cmd_list_init_fixed(&list, fixed_cmds, 1024u) == SOL_OK);

    sol_ui_init(&ctx, &font, NULL);
    sol_ui_box(&ctx, &root, NULL);
    sol_ui_button(&ctx, &btn, &root, "GPU");
    sol_ui_toggle(&ctx, &tog, &root, "ON", true);
    sol_ui_slider(&ctx, &sld, &root, 0, 100, 65);

    TEST_MEMZERO(&in, sizeof(in));
    sol_ui_step(&ctx, &root, SOL_RECT(0, 0, 320, 200), &in);

    sol_clear(&s_dir, SOL_COLOR_BLACK);
    sol_ui_render(&ctx, &root, &s_dir);

    sol_clear(&s_cmd, SOL_COLOR_BLACK);
    sol_ui_record(&ctx, &root, &list);
    TEST_ASSERT(list.count > 0u && !list.oom);
    sol_cmd_exec_software(&list, &s_cmd);

    TEST_ASSERT(sol__memcmp(fb_direct, fb_cmd, sizeof(fb_direct)) == 0);
}

int main(void) {
    test_cmd_stream_parity();
    test_ui_record_parity();

    TEST_REPORT("test_cmd");
    return 0;
}
