#include "sol_test.h"

static void test_mt_parity(void) {
    static uint32_t buf_st[320 * 240];
    static uint32_t buf_mt[320 * 240];
    static uint32_t spr_px[128 * 128];
    sol_surface_t s_st;
    sol_surface_t s_mt;
    sol_surface_t spr;
    sol_gradient_stop_t stops[2];
    size_t i;

    stops[0].pos = 0u;
    stops[0].color = SOL_ARGB(220, 255, 80, 120);
    stops[1].pos = 255u;
    stops[1].color = SOL_ARGB(80, 40, 180, 255);

    TEST_ASSERT(sol_surface_init(&s_st, buf_st, 320, 240, 320) == SOL_OK);
    TEST_ASSERT(sol_surface_init(&s_mt, buf_mt, 320, 240, 320) == SOL_OK);
    TEST_ASSERT(sol_surface_init(&spr, spr_px, 128, 128, 128) == SOL_OK);

    for (i = 0u; i < 128u * 128u; ++i) {
        spr_px[i] = SOL_ARGB(200, (uint8_t)i, (uint8_t)(i >> 2), 210u);
    }

    /* 1. Single-threaded baseline */
    sol_mt_shutdown();
    TEST_ASSERT(sol_mt_thread_count() == 1);
    sol_fill_rect_gradient_4(&s_st, SOL_RECT(0, 0, 320, 240), SOL_COLOR_RED, SOL_COLOR_GREEN,
                             SOL_COLOR_WHITE, SOL_COLOR_BLUE);
    sol_fill_rect_gradient_radial(&s_st, SOL_RECT(0, 0, 320, 240), 160, 120, 140, stops, 2u, true);
    sol_draw_box_shadow(&s_st, SOL_RECT(40, 40, 240, 160), 14, 0, 6, 16, 0, SOL_ARGB(160, 0, 0, 0));
    sol_blur_rounded_rect(&s_st, SOL_RECT(40, 40, 240, 160), 14, 8);
    sol_blit_scaled(&s_st, SOL_RECT(10, 10, 300, 220), &spr, SOL_RECT(0, 0, 128, 128), true,
                    SOL_BLEND_SRC_OVER);

    /* 2. Multi-threaded execution */
    TEST_ASSERT(sol_mt_init(4) == SOL_OK);
    TEST_ASSERT(sol_mt_thread_count() >= 1);
    sol_fill_rect_gradient_4(&s_mt, SOL_RECT(0, 0, 320, 240), SOL_COLOR_RED, SOL_COLOR_GREEN,
                             SOL_COLOR_WHITE, SOL_COLOR_BLUE);
    sol_fill_rect_gradient_radial(&s_mt, SOL_RECT(0, 0, 320, 240), 160, 120, 140, stops, 2u, true);
    sol_draw_box_shadow(&s_mt, SOL_RECT(40, 40, 240, 160), 14, 0, 6, 16, 0, SOL_ARGB(160, 0, 0, 0));
    sol_blur_rounded_rect(&s_mt, SOL_RECT(40, 40, 240, 160), 14, 8);
    sol_blit_scaled(&s_mt, SOL_RECT(10, 10, 300, 220), &spr, SOL_RECT(0, 0, 128, 128), true,
                    SOL_BLEND_SRC_OVER);

    TEST_ASSERT(sol__memcmp(buf_st, buf_mt, sizeof(buf_st)) == 0);
    sol_mt_shutdown();
    TEST_ASSERT(sol_mt_thread_count() == 1);
}

int main(void) {
    test_mt_parity();

    TEST_REPORT("test_mt");
    return 0;
}
