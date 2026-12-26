#include "sol_test.h"

static void test_yuv_conversions(void) {
    uint32_t out_px[4 * 4];
    sol_surface_t dst;
    sol_video_frame_t frame;

    TEST_ASSERT(sol_surface_init(&dst, out_px, 4, 4, 4) == SOL_OK);

    /* BT.709 Limited: pure white (Y=235, UV=128) and pure black (Y=16, UV=128) */
    {
        uint8_t y_plane[4 * 4];
        uint8_t u_plane[2 * 2] = {128u, 128u, 128u, 128u};
        uint8_t v_plane[2 * 2] = {128u, 128u, 128u, 128u};
        size_t i;
        for (i = 0u; i < 8u; ++i) {
            y_plane[i] = 235u;
        }
        for (i = 8u; i < 16u; ++i) {
            y_plane[i] = 16u;
        }
        TEST_MEMZERO(&frame, sizeof(frame));
        frame.planes[0] = y_plane;
        frame.planes[1] = u_plane;
        frame.planes[2] = v_plane;
        frame.strides[0] = 4;
        frame.strides[1] = 2;
        frame.strides[2] = 2;
        frame.width = 4;
        frame.height = 4;
        frame.fmt = SOL_VFMT_I420;
        frame.colorspace = SOL_YUV_BT709_LIMITED;

        TEST_ASSERT(sol_video_convert_to_surface(&frame, &dst) == SOL_OK);
        TEST_ASSERT(sol_get_pixel(&dst, 0, 0) == SOL_COLOR_WHITE);
        TEST_ASSERT(sol_get_pixel(&dst, 3, 2) == SOL_COLOR_BLACK);
    }

    /* NV12 vs NV21 chroma order check (BT.601 Full, red: Y=76, Cb=85, Cr=255) */
    {
        uint8_t y_plane[4] = {76u, 76u, 76u, 76u};
        uint8_t uv_nv12[2] = {85u, 255u};
        uint8_t vu_nv21[2] = {255u, 85u};
        sol_color_t c1;
        sol_color_t c2;

        TEST_MEMZERO(&frame, sizeof(frame));
        frame.planes[0] = y_plane;
        frame.planes[1] = uv_nv12;
        frame.strides[0] = 2;
        frame.strides[1] = 2;
        frame.width = 2;
        frame.height = 2;
        frame.fmt = SOL_VFMT_NV12;
        frame.colorspace = SOL_YUV_BT601_FULL;
        TEST_ASSERT(sol_video_convert_to_surface(&frame, &dst) == SOL_OK);
        c1 = sol_get_pixel(&dst, 0, 0);
        TEST_ASSERT(SOL_COLOR_R(c1) > 240u && SOL_COLOR_G(c1) < 20u && SOL_COLOR_B(c1) < 20u);

        frame.planes[1] = vu_nv21;
        frame.fmt = SOL_VFMT_NV21;
        TEST_ASSERT(sol_video_convert_to_surface(&frame, &dst) == SOL_OK);
        c2 = sol_get_pixel(&dst, 0, 0);
        TEST_ASSERT(c1 == c2);
    }

    /* YUY2 packed 4:2:2 white/black pair */
    {
        uint8_t yuy2[8] = {255u, 128u, 0u, 128u, 255u, 128u, 0u, 128u};
        TEST_MEMZERO(&frame, sizeof(frame));
        frame.planes[0] = yuy2;
        frame.strides[0] = 4;
        frame.width = 2;
        frame.height = 2;
        frame.fmt = SOL_VFMT_YUY2;
        frame.colorspace = SOL_YUV_BT601_FULL;
        TEST_ASSERT(sol_video_convert_to_surface(&frame, &dst) == SOL_OK);
        TEST_ASSERT(sol_get_pixel(&dst, 0, 0) == SOL_COLOR_WHITE);
        TEST_ASSERT(sol_get_pixel(&dst, 1, 0) == SOL_COLOR_BLACK);
    }
}

static void test_av_sync_and_gpu_record(void) {
    sol_video_sync_t sync;
    sol_video_frame_t frame;
    sol_cmd_t backing[4];
    sol_cmd_list_t cmds;

    sol_video_sync_init(&sync);
    sol_video_sync_set_audio_clock(&sync, 100000);

    TEST_ASSERT(sol_video_sync_decide(&sync, 120000) == SOL_VIDEO_WAIT);
    TEST_ASSERT(sol_video_sync_decide(&sync, 100000) == SOL_VIDEO_PRESENT);
    TEST_ASSERT(sol_video_sync_decide(&sync, 40000) == SOL_VIDEO_DROP);
    TEST_ASSERT(sync.presented_frames == 1u && sync.dropped_frames == 1u);

    TEST_ASSERT(sol_video_sync_step(&sync, 16667) == 116667);

    /* Zero-copy external GPU texture record */
    TEST_ASSERT(sol_cmd_list_init_fixed(&cmds, backing, 4u) == SOL_OK);
    TEST_MEMZERO(&frame, sizeof(frame));
    frame.width = 1920;
    frame.height = 1080;
    frame.native_tex_handle = 0xDEADBEEFu;
    TEST_ASSERT(sol_video_frame_record(&cmds, &frame, SOL_RECT(0, 0, 1280, 720), true) == SOL_OK);
    TEST_ASSERT(cmds.count == 1u && cmds.cmds[0].kind == SOL_CMD_BLIT_GPU_TEX);
}

int main(void) {
    test_yuv_conversions();
    test_av_sync_and_gpu_record();

    TEST_REPORT("test_video");
    return 0;
}
