#include "sol_test.h"

static void fill_pattern(sol_surface_t *surf) {
    int32_t y;
    int32_t x;
    for (y = 0; y < surf->height; ++y) {
        for (x = 0; x < surf->width; ++x) {
            uint8_t a = ((x + y) % 3 == 0) ? 160u : 255u;
            sol_put_pixel(
                surf, x, y,
                SOL_ARGB(a, (uint8_t)(x * 31), (uint8_t)(y * 47), (uint8_t)((x ^ y) * 19)));
        }
    }
}

static void test_ppm_bmp_tga_qoi_roundtrip(void) {
    uint8_t arena_mem[16384];
    sol_arena_t arena;
    uint32_t src_px[8 * 6];
    sol_surface_t src;
    uint8_t enc[4096];
    size_t written = 0u;
    sol_image_t img;

    TEST_ASSERT(sol_arena_init(&arena, arena_mem, sizeof(arena_mem)) == SOL_OK);
    TEST_ASSERT(sol_surface_init(&src, src_px, 8, 6, 8) == SOL_OK);
    fill_pattern(&src);

    /* PPM P6 roundtrip (RGB channels match) */
    TEST_ASSERT(sol_image_encode_ppm(&src, enc, sizeof(enc), &written) == SOL_OK);
    TEST_ASSERT(sol_image_detect(enc, written) == SOL_IMG_PPM);
    TEST_ASSERT(sol_image_load_mem(&img, enc, written, &arena) == SOL_OK);
    TEST_ASSERT(img.surface.width == 8 && img.surface.height == 6);
    TEST_ASSERT((sol_get_pixel(&img.surface, 3, 2) & 0x00FFFFFFu) ==
                (sol_get_pixel(&src, 3, 2) & 0x00FFFFFFu));

    /* BMP 32-bit exact ARGB roundtrip */
    sol_arena_reset(&arena);
    TEST_ASSERT(sol_image_encode_bmp(&src, enc, sizeof(enc), &written) == SOL_OK);
    TEST_ASSERT(sol_image_detect(enc, written) == SOL_IMG_BMP);
    TEST_ASSERT(sol_image_load_mem(&img, enc, written, &arena) == SOL_OK);
    TEST_ASSERT(sol__memcmp(img.pixels, src_px, sizeof(src_px)) == 0);

    /* TGA 32-bit exact ARGB roundtrip */
    sol_arena_reset(&arena);
    TEST_ASSERT(sol_image_encode_tga(&src, enc, sizeof(enc), &written) == SOL_OK);
    TEST_ASSERT(sol_image_load_tga_mem(&img, enc, written, &arena) == SOL_OK);
    TEST_ASSERT(sol__memcmp(img.pixels, src_px, sizeof(src_px)) == 0);

    /* QOI exact ARGB roundtrip */
    sol_arena_reset(&arena);
    TEST_ASSERT(sol_image_encode_qoi(&src, enc, sizeof(enc), &written) == SOL_OK);
    TEST_ASSERT(sol_image_detect(enc, written) == SOL_IMG_QOI);
    TEST_ASSERT(sol_image_load_mem(&img, enc, written, &arena) == SOL_OK);
    TEST_ASSERT(sol__memcmp(img.pixels, src_px, sizeof(src_px)) == 0);
}

static void test_png_and_pnm_variants(void) {
    static const uint8_t k_p3_ascii[] =
        "P3\n# SolsticeSFG test comment\n2 1\n255\n255 0 0  0 255 128\n";
    static const uint8_t k_p5_pgm[] = {'P', '5', '\n', '2',  ' ',   '1',  '\n',
                                       '2', '5', '5',  '\n', 0x00u, 0xFFu};
    uint8_t arena_mem[16384];
    sol_arena_t arena;
    uint32_t src_px[8 * 6];
    sol_surface_t src;
    uint8_t enc[4096];
    size_t queried = 0u;
    size_t written = 0u;
    sol_image_t img;

    TEST_ASSERT(sol_arena_init(&arena, arena_mem, sizeof(arena_mem)) == SOL_OK);
    TEST_ASSERT(sol_surface_init(&src, src_px, 8, 6, 8) == SOL_OK);
    fill_pattern(&src);

    /* Query size + Stored-DEFLATE PNG roundtrip (arena mode) */
    TEST_ASSERT(sol_image_encode_png(&src, NULL, 0u, &queried) == SOL_OK);
    TEST_ASSERT(queried > 0u && queried <= sizeof(enc));
    TEST_ASSERT(sol_image_encode_png(&src, enc, sizeof(enc), &written) == SOL_OK);
    TEST_ASSERT(written == queried);
    TEST_ASSERT(sol_image_detect(enc, written) == SOL_IMG_PNG);
    TEST_ASSERT(sol_image_load_mem(&img, enc, written, &arena) == SOL_OK);
    TEST_ASSERT(img.surface.width == 8 && img.surface.height == 6);
    TEST_ASSERT(sol__memcmp(img.pixels, src_px, sizeof(src_px)) == 0);

    /* Corrupt CRC rejection cleanly rewinds arena */
    enc[15] ^= 0x01u;
    sol_arena_reset(&arena);
    TEST_ASSERT(sol_image_load_png_mem(&img, enc, written, &arena) == SOL_ERR_INVALID_ARG);
    TEST_ASSERT(sol_arena_remaining(&arena) == sizeof(arena_mem));

    /* ASCII P3 with # comment and binary P5 PGM */
    TEST_ASSERT(sol_image_load_mem(&img, k_p3_ascii, sizeof(k_p3_ascii) - 1u, &arena) == SOL_OK);
    TEST_ASSERT(sol_get_pixel(&img.surface, 0, 0) == SOL_RGB(255, 0, 0));
    TEST_ASSERT(sol_get_pixel(&img.surface, 1, 0) == SOL_RGB(0, 255, 128));

    TEST_ASSERT(sol_image_load_mem(&img, k_p5_pgm, sizeof(k_p5_pgm), &arena) == SOL_OK);
    TEST_ASSERT(sol_get_pixel(&img.surface, 0, 0) == SOL_COLOR_BLACK);
    TEST_ASSERT(sol_get_pixel(&img.surface, 1, 0) == SOL_COLOR_WHITE);

#ifndef SOL_FREESTANDING
    /* Hosted heap allocation + destroy */
    TEST_ASSERT(sol_image_load_mem(&img, k_p3_ascii, sizeof(k_p3_ascii) - 1u, NULL) == SOL_OK);
    TEST_ASSERT(img.owns_memory);
    sol_image_destroy(&img);
    TEST_ASSERT(img.pixels == NULL);
#endif
    /* Verify DEFLATE compression shrinks a 64x64 UI-like PNG dramatically */
    {
        static uint32_t ui_px[64 * 64];
        static uint8_t ui_png[8192];
        static uint8_t ui_arena_mem[65536];
        sol_surface_t ui_surf;
        sol_arena_t ui_arena;
        size_t q_sz = 0u;
        size_t w_sz = 0u;

        TEST_ASSERT(sol_arena_init(&ui_arena, ui_arena_mem, sizeof(ui_arena_mem)) == SOL_OK);
        TEST_ASSERT(sol_surface_init(&ui_surf, ui_px, 64, 64, 64) == SOL_OK);
        sol_clear(&ui_surf, SOL_RGB(24, 28, 48));
        sol_fill_rect(&ui_surf, SOL_RECT(10, 10, 44, 20), SOL_RGB(90, 150, 255));
        sol_fill_rect(&ui_surf, SOL_RECT(16, 36, 32, 16), SOL_ARGB(180, 255, 110, 80));

        TEST_ASSERT(sol_image_encode_png(&ui_surf, NULL, 0u, &q_sz) == SOL_OK);
        TEST_ASSERT(q_sz > 0u && q_sz < 1024u); /* Raw RGBA is 16384+ bytes */
        TEST_ASSERT(sol_image_encode_png(&ui_surf, ui_png, sizeof(ui_png), &w_sz) == SOL_OK);
        TEST_ASSERT(w_sz == q_sz);
        TEST_ASSERT(sol_image_load_png_mem(&img, ui_png, w_sz, &ui_arena) == SOL_OK);
        TEST_ASSERT(sol__memcmp(img.pixels, ui_px, sizeof(ui_px)) == 0);
    }
}

static void test_malformed_inputs(void) {
    uint8_t arena_mem[4096];
    sol_arena_t arena;
    sol_image_t img;
    static const uint8_t k_bad_pnm[] = "P6\n999999 999999\n255\n";
    static const uint8_t k_bad_tga[18] = {0, 0, 10, 0, 0, 0, 0, 0, 0, 0, 0, 0, 4, 0, 4, 0, 32, 0};

    TEST_ASSERT(sol_arena_init(&arena, arena_mem, sizeof(arena_mem)) == SOL_OK);
    TEST_ASSERT(sol_image_load_ppm_mem(&img, k_bad_pnm, sizeof(k_bad_pnm) - 1u, &arena) ==
                SOL_ERR_INVALID_ARG);
    TEST_ASSERT(sol_image_load_tga_mem(&img, k_bad_tga, sizeof(k_bad_tga), &arena) ==
                SOL_ERR_INVALID_ARG);
    TEST_ASSERT(sol_arena_remaining(&arena) == sizeof(arena_mem));
}

static void test_probe_and_ico(void) {
    uint8_t arena_mem[16384];
    sol_arena_t arena;
    uint32_t src_px[4 * 4];
    sol_surface_t src;
    uint8_t png_buf[1024];
    size_t png_len = 0u;
    uint8_t ico_buf[2048];
    sol_image_info_t info;
    sol_image_t img;

    TEST_ASSERT(sol_arena_init(&arena, arena_mem, sizeof(arena_mem)) == SOL_OK);
    TEST_ASSERT(sol_surface_init(&src, src_px, 4, 4, 4) == SOL_OK);
    fill_pattern(&src);

    /* Probe PNG without decoding */
    TEST_ASSERT(sol_image_encode_png(&src, png_buf, sizeof(png_buf), &png_len) == SOL_OK);
    TEST_ASSERT(sol_image_probe_mem(&info, png_buf, png_len) == SOL_OK);
    TEST_ASSERT(info.format == SOL_IMG_PNG && info.width == 4 && info.height == 4 &&
                info.has_alpha && info.bits_per_pixel == 32 && info.frame_count == 1u);

    /* Build a 2-entry ICO: entry 0 = 2x2 32-bit DIB, entry 1 = 4x4 embedded PNG */
    TEST_MEMZERO(ico_buf, sizeof(ico_buf));
    /* Header: type=1 (ICO), count=2 */
    ico_buf[2] = 1u;
    ico_buf[4] = 2u;

    /* Entry 0 at off 6: 2x2 DIB (offset 38, size 40 + 16 + 8 = 64) */
    {
        size_t off0 = 38u;
        uint8_t *d = ico_buf + off0;
        ico_buf[6 + 0] = 2u;
        ico_buf[6 + 1] = 2u;
        ico_buf[6 + 6] = 32u;
        ico_buf[6 + 8] = 64u;
        ico_buf[6 + 12] = (uint8_t)off0;

        /* BITMAPINFOHEADER: size=40, w=2, h=4 (doubled!), planes=1, bpp=32 */
        d[0] = 40u;
        d[4] = 2u;
        d[8] = 4u;
        d[12] = 1u;
        d[14] = 32u;
        /* Bottom row (y=0 in DIB -> dst_y=1): blue, transparent */
        d[40] = 255u;
        d[43] = 255u;
        /* Top row (y=1 in DIB -> dst_y=0): red, green */
        d[50] = 255u;
        d[51] = 255u;
        d[53] = 255u;
        d[55] = 255u;
    }

    /* Entry 1 at off 22: 4x4 embedded PNG (offset 102, size png_len) */
    {
        size_t off1 = 102u;
        ico_buf[22 + 0] = 4u;
        ico_buf[22 + 1] = 4u;
        ico_buf[22 + 6] = 32u;
        ico_buf[22 + 8] = (uint8_t)(png_len & 0xFFu);
        ico_buf[22 + 9] = (uint8_t)((png_len >> 8) & 0xFFu);
        ico_buf[22 + 12] = (uint8_t)off1;
        SOL_MEMCPY(ico_buf + off1, png_buf, png_len);

        TEST_ASSERT(sol_image_detect(ico_buf, off1 + png_len) == SOL_IMG_ICO);
        TEST_ASSERT(sol_image_probe_mem(&info, ico_buf, off1 + png_len) == SOL_OK);
        TEST_ASSERT(info.format == SOL_IMG_ICO && info.width == 4 && info.height == 4 &&
                    info.frame_count == 2u);

        /* Default load selects largest entry (4x4 PNG) */
        TEST_ASSERT(sol_image_load_mem(&img, ico_buf, off1 + png_len, &arena) == SOL_OK);
        TEST_ASSERT(img.surface.width == 4 && img.surface.height == 4);
        TEST_ASSERT(sol__memcmp(img.pixels, src_px, sizeof(src_px)) == 0);

        /* Request preferred_size=2 selects 2x2 DIB entry */
        sol_arena_reset(&arena);
        TEST_ASSERT(sol_image_load_ico_mem(&img, ico_buf, off1 + png_len, 2, &arena) == SOL_OK);
        TEST_ASSERT(img.surface.width == 2 && img.surface.height == 2);
        TEST_ASSERT(sol_get_pixel(&img.surface, 0, 0) == SOL_COLOR_RED);
        TEST_ASSERT(sol_get_pixel(&img.surface, 1, 0) == SOL_COLOR_GREEN);
        TEST_ASSERT(sol_get_pixel(&img.surface, 0, 1) == SOL_COLOR_BLUE);
        TEST_ASSERT(SOL_COLOR_A(sol_get_pixel(&img.surface, 1, 1)) == 0u);
    }
}

static void test_gif_anim_roundtrip(void) {
    static uint8_t arena_mem[131072];
    sol_arena_t arena;
    uint32_t f0_px[8 * 8];
    uint32_t f1_px[8 * 8];
    sol_surface_t s0;
    sol_surface_t s1;
    sol_gif_frame_t frames[2];
    uint8_t enc[4096];
    size_t queried = 0u;
    size_t written = 0u;
    sol_image_info_t info;
    sol_gif_anim_t anim;
    sol_image_t single;

    TEST_ASSERT(sol_arena_init(&arena, arena_mem, sizeof(arena_mem)) == SOL_OK);
    TEST_ASSERT(sol_surface_init(&s0, f0_px, 8, 8, 8) == SOL_OK);
    TEST_ASSERT(sol_surface_init(&s1, f1_px, 8, 8, 8) == SOL_OK);

    sol_clear(&s0, SOL_COLOR_TRANSPARENT);
    sol_fill_rect(&s0, SOL_RECT(0, 0, 4, 4), SOL_COLOR_RED);

    sol_clear(&s1, SOL_COLOR_TRANSPARENT);
    sol_fill_rect(&s1, SOL_RECT(4, 4, 4, 4), SOL_COLOR_BLUE);

    frames[0].pixels = f0_px;
    frames[0].delay_ms = 80u;
    frames[1].pixels = f1_px;
    frames[1].delay_ms = 120u;

    TEST_ASSERT(sol_gif_encode_mem(frames, 2u, 8, 8, 0u, NULL, 0u, &queried) == SOL_OK);
    TEST_ASSERT(queried > 0u && queried <= sizeof(enc));
    TEST_ASSERT(sol_gif_encode_mem(frames, 2u, 8, 8, 0u, enc, sizeof(enc), &written) == SOL_OK);
    TEST_ASSERT(written == queried);

    TEST_ASSERT(sol_image_detect(enc, written) == SOL_IMG_GIF);
    TEST_ASSERT(sol_image_probe_mem(&info, enc, written) == SOL_OK);
    TEST_ASSERT(info.format == SOL_IMG_GIF && info.width == 8 && info.height == 8 &&
                info.has_alpha && info.frame_count == 2u);

    TEST_ASSERT(sol_gif_load_mem(&anim, enc, written, &arena) == SOL_OK);
    TEST_ASSERT(anim.width == 8 && anim.height == 8 && anim.frame_count == 2u);
    TEST_ASSERT(anim.frames[0].delay_ms == 80u && anim.frames[1].delay_ms == 120u);
    TEST_ASSERT(sol__memcmp(anim.frames[0].pixels, f0_px, sizeof(f0_px)) == 0);
    /* Disposal mode 2 clears frame 0 before frame 1 */
    TEST_ASSERT(sol__memcmp(anim.frames[1].pixels, f1_px, sizeof(f1_px)) == 0);

    sol_arena_reset(&arena);
    TEST_ASSERT(sol_image_load_mem(&single, enc, written, &arena) == SOL_OK);
    TEST_ASSERT(sol__memcmp(single.pixels, f0_px, sizeof(f0_px)) == 0);
}

static void test_jpeg_roundtrip_and_exif(void) {
    static uint8_t arena_mem[131072];
    sol_arena_t arena;
    uint32_t src_px[16 * 8];
    sol_surface_t src;
    uint8_t enc[8192];
    uint8_t exif_jpg[8192];
    size_t queried = 0u;
    size_t written = 0u;
    sol_image_info_t info;
    sol_image_t img;
    int32_t y;
    int32_t x;

    TEST_ASSERT(sol_arena_init(&arena, arena_mem, sizeof(arena_mem)) == SOL_OK);
    TEST_ASSERT(sol_surface_init(&src, src_px, 16, 8, 16) == SOL_OK);
    sol_clear(&src, SOL_RGB(30, 60, 180));
    sol_fill_rect(&src, SOL_RECT(0, 0, 8, 8), SOL_RGB(230, 40, 40));

    TEST_ASSERT(sol_image_encode_jpeg(&src, 92, NULL, 0u, &queried) == SOL_OK);
    TEST_ASSERT(queried > 0u && queried <= sizeof(enc));
    TEST_ASSERT(sol_image_encode_jpeg(&src, 92, enc, sizeof(enc), &written) == SOL_OK);
    TEST_ASSERT(written == queried);

    TEST_ASSERT(sol_image_detect(enc, written) == SOL_IMG_JPEG);
    TEST_ASSERT(sol_image_probe_mem(&info, enc, written) == SOL_OK);
    TEST_ASSERT(info.format == SOL_IMG_JPEG && info.width == 16 && info.height == 8 &&
                info.bits_per_pixel == 24 && !info.has_alpha && info.frame_count == 1u);

    TEST_ASSERT(sol_image_load_mem(&img, enc, written, &arena) == SOL_OK);
    TEST_ASSERT(img.surface.width == 16 && img.surface.height == 8);
    for (y = 0; y < 8; ++y) {
        for (x = 0; x < 16; ++x) {
            sol_color_t a = sol_get_pixel(&src, x, y);
            sol_color_t b = sol_get_pixel(&img.surface, x, y);
            int dr = (int)SOL_COLOR_R(a) - (int)SOL_COLOR_R(b);
            int dg = (int)SOL_COLOR_G(a) - (int)SOL_COLOR_G(b);
            int db = (int)SOL_COLOR_B(a) - (int)SOL_COLOR_B(b);
            if (dr < 0) {
                dr = -dr;
            }
            if (dg < 0) {
                dg = -dg;
            }
            if (db < 0) {
                db = -db;
            }
            TEST_ASSERT(dr <= 48 && dg <= 48 && db <= 48);
        }
    }

    /* Inject APP1 EXIF Orientation = 6 (90 deg CW) -> 16x8 becomes 8x16 */
    {
        static const uint8_t k_exif_app1[34] = {
            0xFFu, 0xE1u, 0x00u, 0x20u, 'E',   'x',   'i',   'f',   0x00u, 0x00u, 'I',   'I',
            0x2Au, 0x00u, 0x08u, 0x00u, 0x00u, 0x00u, 0x01u, 0x00u, 0x12u, 0x01u, 0x03u, 0x00u,
            0x01u, 0x00u, 0x00u, 0x00u, 0x06u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u};
        size_t total = sizeof(k_exif_app1) + written;
        TEST_ASSERT(total <= sizeof(exif_jpg));
        exif_jpg[0] = 0xFFu;
        exif_jpg[1] = 0xD8u;
        SOL_MEMCPY(exif_jpg + 2u, k_exif_app1, sizeof(k_exif_app1));
        SOL_MEMCPY(exif_jpg + 2u + sizeof(k_exif_app1), enc + 2u, written - 2u);

        sol_arena_reset(&arena);
        TEST_ASSERT(sol_image_load_jpeg_mem(&img, exif_jpg, total, &arena) == SOL_OK);
        TEST_ASSERT(img.surface.width == 8 && img.surface.height == 16);
        /* Top-left red block (0..7, 0..7) rotates 90 CW to top-right (0..7, 0..7) */
        TEST_ASSERT(SOL_COLOR_R(sol_get_pixel(&img.surface, 4, 4)) > 180u);
        TEST_ASSERT(SOL_COLOR_B(sol_get_pixel(&img.surface, 4, 12)) > 130u);
    }

    /* Truncated JPEG fails cleanly and rewinds arena */
    sol_arena_reset(&arena);
    TEST_ASSERT(sol_image_load_jpeg_mem(&img, enc, 12u, &arena) == SOL_ERR_INVALID_ARG);
    TEST_ASSERT(sol_arena_remaining(&arena) == sizeof(arena_mem));
}

int main(void) {
    test_ppm_bmp_tga_qoi_roundtrip();
    test_png_and_pnm_variants();
    test_malformed_inputs();
    test_probe_and_ico();
    test_gif_anim_roundtrip();
    test_jpeg_roundtrip_and_exif();

    TEST_REPORT("test_image");
    return 0;
}
