#include "sol_test.h"

static int32_t custom_step_pulse(int32_t t_fp16, void *user_data) {
    int32_t mult = (user_data != NULL) ? *(const int32_t *)user_data : 1;
    return (t_fp16 < 32768) ? 0 : (SOL_ANIM_FX16_ONE * mult);
}

static void test_easings_and_bezier(void) {
    int e;
    for (e = SOL_EASE_LINEAR; e <= SOL_EASE_IN_OUT_BOUNCE; ++e) {
        sol_ease_kind_t k = (sol_ease_kind_t)e;
        TEST_ASSERT(sol_ease_eval(k, 0) == 0);
        TEST_ASSERT(sol_ease_eval(k, SOL_ANIM_FX16_ONE) == SOL_ANIM_FX16_ONE);
        if (k != SOL_EASE_HOLD) {
            int32_t mid = sol_ease_eval(k, 32768);
            TEST_ASSERT(mid >= -SOL_ANIM_FX16_ONE && mid <= 2 * SOL_ANIM_FX16_ONE);
        }
    }

    TEST_ASSERT(sol_ease_eval(SOL_EASE_HOLD, 32768) == 0);
    TEST_ASSERT(sol_ease_eval(SOL_EASE_IN_QUAD, 32768) == 16384);
    TEST_ASSERT(sol_ease_eval(SOL_EASE_OUT_QUAD, 32768) == 49152);
    TEST_ASSERT(sol_ease_eval(SOL_EASE_OUT_BACK, 32768) > 32768);

    /* Linear Bezier (0,0,1,1) matches t */
    {
        sol_bezier_t lin = SOL_BEZIER(0, 0, SOL_ANIM_FX16_ONE, SOL_ANIM_FX16_ONE);
        int32_t v = sol_bezier_eval(lin, 32768);
        TEST_ASSERT(v >= 32760 && v <= 32776);
    }

    /* Overshoot CSS Bezier exceeds 1.0 */
    {
        sol_bezier_t pop = SOL_BEZIER(22282, 102236, 41943, 65536);
        TEST_ASSERT(sol_bezier_eval(pop, 32768) > SOL_ANIM_FX16_ONE);
    }

    /* Custom callback easing */
    {
        int32_t mult = 2;
        TEST_ASSERT(sol_ease_eval_ex(SOL_EASE_CUSTOM, SOL_BEZIER(0, 0, 0, 0), custom_step_pulse,
                                     &mult, 1000) == 0);
        TEST_ASSERT(sol_ease_eval_ex(SOL_EASE_CUSTOM, SOL_BEZIER(0, 0, 0, 0), custom_step_pulse,
                                     &mult, 50000) == 2 * SOL_ANIM_FX16_ONE);
    }
}

static void test_tracks_and_timeline(void) {
    sol_keyframe_t scalar_kfs[3];
    sol_keyframe_t color_kfs[2];
    sol_keyframe_t rect_kfs[2];
    sol_anim_track_t tr;
    sol_timeline_t tl;
    sol_color_t mid_c;
    sol_rect_t mid_r;

    scalar_kfs[0] = sol_kf_i32(0, 0, SOL_EASE_LINEAR);
    scalar_kfs[1] = sol_kf_i32(1000, 100, SOL_EASE_HOLD);
    scalar_kfs[2] = sol_kf_i32(2000, 200, SOL_EASE_LINEAR);

    TEST_ASSERT(sol_track_init(&tr, scalar_kfs, 3u, SOL_ANIM_VAL_I32, SOL_ANIM_CLAMP) == SOL_OK);
    TEST_ASSERT(sol_track_eval_i32(&tr, -50) == 0);
    TEST_ASSERT(sol_track_eval_i32(&tr, 500) == 50);
    /* HOLD segment stays at 100 until t=2000 */
    TEST_ASSERT(sol_track_eval_i32(&tr, 1500) == 100);
    TEST_ASSERT(sol_track_eval_i32(&tr, 2000) == 200);
    /* Backward seeking is exact and stateless */
    TEST_ASSERT(sol_track_eval_i32(&tr, 250) == 25);

    /* Wrap & Ping-Pong loops */
    tr.loop = SOL_ANIM_WRAP;
    TEST_ASSERT(sol_track_eval_i32(&tr, 2500) == 50);
    tr.loop = SOL_ANIM_PING_PONG;
    TEST_ASSERT(sol_track_eval_i32(&tr, 2500) == 100); /* Reverse into HOLD segment [1000..2000] */
    TEST_ASSERT(sol_track_eval_i32(&tr, 3500) == 50);

    /* Unsorted keyframes must be rejected */
    {
        sol_keyframe_t bad[2];
        bad[0] = sol_kf_i32(100, 0, SOL_EASE_LINEAR);
        bad[1] = sol_kf_i32(50, 10, SOL_EASE_LINEAR);
        TEST_ASSERT(sol_track_init(&tr, bad, 2u, SOL_ANIM_VAL_I32, SOL_ANIM_CLAMP) ==
                    SOL_ERR_INVALID_ARG);
    }

    /* Color track */
    color_kfs[0] = sol_kf_color(0, SOL_COLOR_RED, SOL_EASE_LINEAR);
    color_kfs[1] = sol_kf_color(100, SOL_COLOR_BLUE, SOL_EASE_LINEAR);
    TEST_ASSERT(sol_track_init(&tr, color_kfs, 2u, SOL_ANIM_VAL_COLOR, SOL_ANIM_CLAMP) == SOL_OK);
    mid_c = sol_track_eval_color(&tr, 50);
    TEST_ASSERT(SOL_COLOR_R(mid_c) >= 126u && SOL_COLOR_R(mid_c) <= 129u);
    TEST_ASSERT(SOL_COLOR_B(mid_c) >= 126u && SOL_COLOR_B(mid_c) <= 129u);

    /* Rect track */
    rect_kfs[0] = sol_kf_rect(0, SOL_RECT(0, 0, 10, 20), SOL_EASE_LINEAR);
    rect_kfs[1] = sol_kf_rect(100, SOL_RECT(100, 50, 30, 60), SOL_EASE_LINEAR);
    TEST_ASSERT(sol_track_init(&tr, rect_kfs, 2u, SOL_ANIM_VAL_RECT, SOL_ANIM_CLAMP) == SOL_OK);
    mid_r = sol_track_eval_rect(&tr, 50);
    TEST_ASSERT(sol_rect_equals(mid_r, SOL_RECT(50, 25, 20, 40)));

    /* Timeline play, clamp auto-pause, reverse */
    sol_timeline_init(&tl, 1000, SOL_ANIM_CLAMP);
    sol_timeline_play(&tl);
    TEST_ASSERT(sol_timeline_step(&tl, 600) == 600 && tl.playing);
    TEST_ASSERT(sol_timeline_step(&tl, 600) == 1000 && !tl.playing);

    tl.speed_fp16 = -SOL_ANIM_FX16_ONE;
    sol_timeline_play(&tl);
    TEST_ASSERT(sol_timeline_step(&tl, 400) == 600);
    /* Timeline ping-pong reverses velocity cleanly at bounds */
    sol_timeline_init(&tl, 1000, SOL_ANIM_PING_PONG);
    sol_timeline_play(&tl);
    TEST_ASSERT(sol_timeline_step(&tl, 950) == 950 && tl.speed_fp16 > 0);
    TEST_ASSERT(sol_timeline_step(&tl, 100) == 950 && tl.speed_fp16 < 0);
    TEST_ASSERT(sol_timeline_step(&tl, 500) == 450 && tl.speed_fp16 < 0);
    TEST_ASSERT(sol_timeline_step(&tl, 500) == 50 && tl.speed_fp16 > 0);
}

static void test_spring_and_tween(void) {
    sol_spring_t sp;
    int32_t v_mid;
    int32_t i;
    sol_tween_t tw;

    sol_spring_init(&sp, 0, 200, 24);
    TEST_ASSERT(sol_spring_is_settled(&sp));

    sol_spring_retarget(&sp, 100 * SOL_ANIM_FX16_ONE);
    TEST_ASSERT(!sol_spring_is_settled(&sp));

    for (i = 0; i < 10; ++i) {
        sol_spring_step(&sp, 16u);
    }
    v_mid = sp.value_fp16;
    TEST_ASSERT(v_mid > 0 && sp.velocity_fp16 != 0);

    /* Retarget mid-flight preserves velocity */
    {
        int32_t vel_before = sp.velocity_fp16;
        sol_spring_retarget(&sp, 0);
        TEST_ASSERT(sp.velocity_fp16 == vel_before);
    }

    for (i = 0; i < 150; ++i) {
        sol_spring_step(&sp, 16u);
    }
    TEST_ASSERT(sol_spring_is_settled(&sp) && sp.value_fp16 == 0);

    /* Tween with delay (stagger) */
    sol_tween_init(&tw, 100, 200, SOL_EASE_LINEAR, SOL_ANIM_CLAMP);
    TEST_ASSERT(sol_tween_step(&tw, 50) == 0);
    TEST_ASSERT(sol_tween_step(&tw, 150) == 32768);
    TEST_ASSERT(sol_tween_lerp_i32(&tw, 10, 30) == 20);
    TEST_ASSERT(sol_tween_step(&tw, 200) == SOL_ANIM_FX16_ONE && tw.finished);
}

int main(void) {
    test_easings_and_bezier();
    test_tracks_and_timeline();
    test_spring_and_tween();

    TEST_REPORT("test_anim");
    return 0;
}
