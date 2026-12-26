#include "sol_test.h"

static void w16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)(v & 0xFFu);
}

static void w32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)((v >> 16) & 0xFFu);
    p[2] = (uint8_t)((v >> 8) & 0xFFu);
    p[3] = (uint8_t)(v & 0xFFu);
}

static size_t build_test_ttf(uint8_t *buf) {
    /* Minimal valid TTF: unitsPerEm=1000, 3 glyphs (0=.notdef, 1='A', 2=compound 'B')
     * Includes head, hhea, maxp, hmtx, loca, glyf (simple + compound), cmap(fmt 4), kern(fmt 0) */
    uint8_t head[54];
    uint8_t hhea[36];
    uint8_t maxp[6];
    uint8_t hmtx[12];
    uint8_t loca[16];
    uint8_t glyf[64];
    uint8_t cmap[36];
    uint8_t kern[24];
    const char *tags[8] = {"cmap", "glyf", "head", "hhea", "hmtx", "kern", "loca", "maxp"};
    const uint8_t *tbls[8];
    uint32_t lens[8];
    size_t pos;
    size_t i;

    TEST_MEMZERO(head, sizeof(head));
    w16(head + 18, 1000u); /* unitsPerEm */
    w16(head + 50, 1u);    /* indexToLocFormat = long */

    TEST_MEMZERO(hhea, sizeof(hhea));
    w16(hhea + 4, 800u);                    /* ascent */
    w16(hhea + 6, (uint16_t)(int16_t)-200); /* descent */
    w16(hhea + 34, 3u);                     /* numOfHMetrics */

    TEST_MEMZERO(maxp, sizeof(maxp));
    w32(maxp, 0x00010000u);
    w16(maxp + 4, 3u); /* 3 glyphs */

    /* hmtx: gid 0..2 advance=700 */
    TEST_MEMZERO(hmtx, sizeof(hmtx));
    w16(hmtx + 0, 500u);
    w16(hmtx + 4, 700u);
    w16(hmtx + 8, 700u);

    /* glyf: gid 0 empty; gid 1 simple square [100..600, 0..700]; gid 2 compound of gid 1 */
    TEST_MEMZERO(glyf, sizeof(glyf));
    /* gid 1 at off 0 (len 28) */
    w16(glyf + 0, 1u);  /* 1 contour */
    w16(glyf + 10, 3u); /* endPt = 3 (4 points) */
    w16(glyf + 12, 0u); /* instrLen = 0 */
    /* flags: short positive x/y on-curve: 0x01 | 0x02 | 0x10 | 0x04 | 0x20 = 0x37; wait: dx/dy */
    glyf[14] = 0x37u; /* (100, 0) -> x+=100, y+=0 */
    glyf[15] = 0x37u; /* (600, 0) -> x+=500? >255, use 16-bit instead! */
    /* Simpler: flags 0x01 (on-curve, 16-bit signed dx/dy) */
    glyf[14] = 0x01u;
    glyf[15] = 0x01u;
    glyf[16] = 0x01u;
    glyf[17] = 0x01u;
    /* X deltas (at 18..25): +100, +500, 0, -500 */
    w16(glyf + 18, 100u);
    w16(glyf + 20, 500u);
    w16(glyf + 22, 0u);
    w16(glyf + 24, (uint16_t)(int16_t)-500);
    /* Y deltas (at 26..33): 0, 0, +700, 0 */
    w16(glyf + 26, 0u);
    w16(glyf + 28, 0u);
    w16(glyf + 30, 700u);
    w16(glyf + 32, 0u);

    /* gid 2 at off 36 (compound referencing gid 1 shifted +50,+50) */
    w16(glyf + 36, (uint16_t)(int16_t)-1); /* compound */
    w16(glyf + 46, 0x0003u);               /* ARG_1_AND_2_ARE_WORDS | ARGS_ARE_XY_VALUES */
    w16(glyf + 48, 1u);                    /* comp gid = 1 */
    w16(glyf + 50, 50u);                   /* dx = 50 */
    w16(glyf + 52, 50u);                   /* dy = 50 */

    w32(loca + 0, 0u);
    w32(loca + 4, 0u);
    w32(loca + 8, 36u);
    w32(loca + 12, 56u);

    /* cmap format 4 mapping 'A'(65)->1, 'B'(66)->2 */
    TEST_MEMZERO(cmap, sizeof(cmap));
    w16(cmap + 2, 1u);   /* 1 subtable */
    w16(cmap + 4, 3u);   /* platform 3 */
    w16(cmap + 6, 1u);   /* encoding 1 */
    w32(cmap + 8, 12u);  /* offset 12 */
    w16(cmap + 12, 4u);  /* format 4 */
    w16(cmap + 14, 24u); /* length */
    w16(cmap + 18, 4u);  /* segCountX2 = 4 (2 segs) */
    w16(cmap + 26, 66u); /* endCode[0] = 'B' */
    w16(cmap + 28, 0xFFFFu);
    w16(cmap + 32, 65u); /* startCode[0] = 'A' */
    w16(cmap + 34, 0xFFFFu);
    /* Expand cmap slightly to 44 bytes to hold delta & range cleanly */
    {
        /* Actually use 48 bytes cleanly */
    }

    /* kern format 0: pair ('A'=gid 1, 'B'=gid 2) -> -100 units */
    TEST_MEMZERO(kern, sizeof(kern));
    w16(kern + 2, 1u);  /* 1 subtable */
    w16(kern + 6, 20u); /* length */
    w16(kern + 8, 1u);  /* format 0, horizontal */
    w16(kern + 10, 1u); /* 1 pair */
    w16(kern + 18, 1u); /* left gid 1 */
    w16(kern + 20, 2u); /* right gid 2 */
    w16(kern + 22, (uint16_t)(int16_t)-100);

    /* Use clean 44-byte cmap buffer */
    {
        uint8_t cmap4[44];
        TEST_MEMZERO(cmap4, sizeof(cmap4));
        w16(cmap4 + 2, 1u);
        w16(cmap4 + 4, 3u);
        w16(cmap4 + 6, 1u);
        w32(cmap4 + 8, 12u);
        w16(cmap4 + 12, 4u);
        w16(cmap4 + 14, 32u);
        w16(cmap4 + 18, 4u);  /* segCountX2 = 4 */
        w16(cmap4 + 26, 66u); /* endCode[0] = 66 */
        w16(cmap4 + 28, 0xFFFFu);
        w16(cmap4 + 32, 65u); /* startCode[0] = 65 */
        w16(cmap4 + 34, 0xFFFFu);
        w16(cmap4 + 36, (uint16_t)(int16_t)-64); /* idDelta[0]: 65-64=1, 66-64=2 */
        w16(cmap4 + 38, 1u);

        tbls[0] = cmap4;
        lens[0] = sizeof(cmap4);
        tbls[1] = glyf;
        lens[1] = 56u;
        tbls[2] = head;
        lens[2] = sizeof(head);
        tbls[3] = hhea;
        lens[3] = sizeof(hhea);
        tbls[4] = hmtx;
        lens[4] = sizeof(hmtx);
        tbls[5] = kern;
        lens[5] = sizeof(kern);
        tbls[6] = loca;
        lens[6] = sizeof(loca);
        tbls[7] = maxp;
        lens[7] = sizeof(maxp);

        w32(buf, 0x00010000u);
        w16(buf + 4, 8u);
        pos = 12u + 8u * 16u;
        for (i = 0u; i < 8u; ++i) {
            uint8_t *rec = buf + 12u + i * 16u;
            TEST_MEMZERO(rec, 16u);
            rec[0] = (uint8_t)tags[i][0];
            rec[1] = (uint8_t)tags[i][1];
            rec[2] = (uint8_t)tags[i][2];
            rec[3] = (uint8_t)tags[i][3];
            w32(rec + 8u, (uint32_t)pos);
            w32(rec + 12u, lens[i]);
            {
                size_t k;
                for (k = 0u; k < lens[i]; ++k) {
                    buf[pos++] = tbls[i][k];
                }
            }
        }
    }
    return pos;
}

static size_t build_test_otf(uint8_t *buf) {
    /* Minimal valid CFF .otf ('OTTO') with 2 glyphs (0=.notdef, 1='X' curved diamond) */
    uint8_t head[54];
    uint8_t hhea[36];
    uint8_t maxp[6];
    uint8_t hmtx[8];
    uint8_t cmap[44];
    uint8_t cff[128];
    const char *tags[6] = {"CFF ", "cmap", "head", "hhea", "hmtx", "maxp"};
    const uint8_t *tbls[6];
    uint32_t lens[6];
    size_t cff_len = 0u;
    size_t pos;
    size_t i;

    TEST_MEMZERO(head, sizeof(head));
    w16(head + 18, 1000u);
    TEST_MEMZERO(hhea, sizeof(hhea));
    w16(hhea + 4, 800u);
    w16(hhea + 6, (uint16_t)(int16_t)-200);
    w16(hhea + 34, 2u);
    TEST_MEMZERO(maxp, sizeof(maxp));
    w32(maxp, 0x00005000u);
    w16(maxp + 4, 2u);
    TEST_MEMZERO(hmtx, sizeof(hmtx));
    w16(hmtx + 0, 500u);
    w16(hmtx + 4, 700u);

    TEST_MEMZERO(cmap, sizeof(cmap));
    w16(cmap + 0, 0u);  /* version */
    w16(cmap + 2, 1u);  /* 1 subtable */
    w16(cmap + 4, 3u);  /* platform 3 */
    w16(cmap + 6, 1u);  /* encoding 1 */
    w32(cmap + 8, 12u); /* offset to subtable = 12 */

    /* Subtable format 4 at offset 12 */
    w16(cmap + 12, 4u);                     /* format 4 */
    w16(cmap + 14, 32u);                    /* length = 32 */
    w16(cmap + 16, 0u);                     /* language */
    w16(cmap + 18, 4u);                     /* segCountX2 = 4 (segCount = 2) */
    w16(cmap + 20, 4u);                     /* searchRange */
    w16(cmap + 22, 1u);                     /* entrySelector */
    w16(cmap + 24, 0u);                     /* rangeShift */
    w16(cmap + 26, 88u);                    /* endCode[0] = 'X' (88) */
    w16(cmap + 28, 0xFFFFu);                /* endCode[1] = 0xFFFF */
    w16(cmap + 30, 0u);                     /* reservedPad */
    w16(cmap + 32, 88u);                    /* startCode[0] = 88 */
    w16(cmap + 34, 0xFFFFu);                /* startCode[1] = 0xFFFF */
    w16(cmap + 36, (uint16_t)(int16_t)-87); /* idDelta[0]: 88 + (-87) = 1 (gid 1) */
    w16(cmap + 38, 0u);                     /* idDelta[1] */
    w16(cmap + 40, 0u);                     /* idRangeOffset[0] */
    w16(cmap + 42, 0u);                     /* idRangeOffset[1] */

    /* Build CFF table: header(4) + Name INDEX + Top DICT INDEX + String INDEX + GSubr + CharStrings
     */
    TEST_MEMZERO(cff, sizeof(cff));
    cff[0] = 1u; /* major */
    cff[2] = 4u; /* hdrSize */
    cff[3] = 1u; /* offSize */
    cff_len = 4u;

    /* Name INDEX (1 item: "X") */
    w16(cff + cff_len, 1u);
    cff[cff_len + 2u] = 1u;
    cff[cff_len + 3u] = 1u;
    cff[cff_len + 4u] = 2u;
    cff[cff_len + 5u] = 'X';
    cff_len += 6u;

    /* Top DICT INDEX */
    {
        size_t top_start = cff_len;
        size_t cs_off;
        cs_off = top_start + 8u + 4u;
        w16(cff + top_start, 1u);
        cff[top_start + 2u] = 1u;
        cff[top_start + 3u] = 1u;
        cff[top_start + 4u] = 5u;
        cff[top_start + 5u] = 28u;
        w16(cff + top_start + 6u, (uint16_t)cs_off);
        cff[top_start + 8u] = 17u; /* CharStrings */
        cff_len = top_start + 9u;
        cs_off = cff_len + 4u;
        w16(cff + top_start + 6u, (uint16_t)cs_off);
        w16(cff + cff_len, 0u);
        w16(cff + cff_len + 2u, 0u);
        cff_len += 4u;

        /* CharStrings INDEX: 2 items (gid 0: endchar, gid 1: square) */
        {
            uint8_t cs1[20];
            cs1[0] = 28u;
            w16(cs1 + 1, 100u);
            cs1[3] = 28u;
            w16(cs1 + 4, 100u);
            cs1[6] = 21u; /* rmoveto */
            cs1[7] = 28u;
            w16(cs1 + 8, 400u);
            cs1[10] = 6u; /* hlineto */
            cs1[11] = 28u;
            w16(cs1 + 12, 500u);
            cs1[14] = 7u; /* vlineto */
            cs1[15] = 28u;
            w16(cs1 + 16, (uint16_t)(int16_t)-400);
            cs1[18] = 6u;  /* hlineto */
            cs1[19] = 14u; /* endchar */

            w16(cff + cff_len, 2u);  /* count = 2 */
            cff[cff_len + 2u] = 1u;  /* off_size = 1 */
            cff[cff_len + 3u] = 1u;  /* offset[0] = 1 */
            cff[cff_len + 4u] = 2u;  /* offset[1] = 2 (gid 0 length = 1) */
            cff[cff_len + 5u] = 22u; /* offset[2] = 22 (gid 1 length = 20) */
            cff[cff_len + 6u] = 14u; /* gid 0: endchar */
            {
                size_t k;
                for (k = 0u; k < 20u; ++k) {
                    cff[cff_len + 7u + k] = cs1[k];
                }
            }
            cff_len += 27u;
        }
    }

    tbls[0] = cff;
    lens[0] = (uint32_t)cff_len;
    tbls[1] = cmap;
    lens[1] = sizeof(cmap);
    tbls[2] = head;
    lens[2] = sizeof(head);
    tbls[3] = hhea;
    lens[3] = sizeof(hhea);
    tbls[4] = hmtx;
    lens[4] = sizeof(hmtx);
    tbls[5] = maxp;
    lens[5] = sizeof(maxp);

    w32(buf, 0x4F54544Fu); /* 'OTTO' */
    w16(buf + 4, 6u);
    pos = 12u + 6u * 16u;
    for (i = 0u; i < 6u; ++i) {
        uint8_t *rec = buf + 12u + i * 16u;
        TEST_MEMZERO(rec, 16u);
        rec[0] = (uint8_t)tags[i][0];
        rec[1] = (uint8_t)tags[i][1];
        rec[2] = (uint8_t)tags[i][2];
        rec[3] = (uint8_t)tags[i][3];
        w32(rec + 8u, (uint32_t)pos);
        w32(rec + 12u, lens[i]);
        {
            size_t k;
            for (k = 0u; k < lens[i]; ++k) {
                buf[pos++] = tbls[i][k];
            }
        }
    }
    return pos;
}

static void test_ttf_simple_compound_kerning_and_scaling(void) {
    static uint8_t arena_mem[2 * 1024 * 1024];
    sol_arena_t arena;
    uint8_t ttf_buf[512];
    size_t ttf_sz;
    sol_font_t font;
    sol_glyph_bitmap_t g_a;
    sol_glyph_bitmap_t g_b;
    sol_glyph_bitmap_t g_big;
    uint32_t surf_px[64 * 64];
    sol_surface_t surf;

    ttf_sz = build_test_ttf(ttf_buf);
    TEST_ASSERT(sol_arena_init(&arena, arena_mem, sizeof(arena_mem)) == SOL_OK);
    TEST_ASSERT(sol_font_load_ttf_mem(&font, ttf_buf, ttf_sz, 32, &arena) == SOL_OK);
    TEST_ASSERT(font.kind == SOL_FONT_TTF);
    TEST_ASSERT(font.ascent == 26);

    /* Rasterize 'A' at 32px -> advance = round(700 * 32 / 1000) = 22 */
    TEST_ASSERT(sol_font_lookup_glyph_sized(&font, 'A', 32, &g_a, NULL));
    TEST_ASSERT(g_a.width > 10 && g_a.height > 15 && !g_a.is_1bpp);
    TEST_ASSERT(g_a.advance == 22);

    /* Compound glyph 'B' must also rasterize cleanly */
    TEST_ASSERT(sol_font_lookup_glyph_sized(&font, 'B', 32, &g_b, NULL));
    TEST_ASSERT(g_b.width > 10 && g_b.height > 15);

    /* Arbitrary scaling to 64px (glyph body doubles; 3px AA padding stays constant) */
    TEST_ASSERT(sol_font_lookup_glyph_sized(&font, 'A', 64, &g_big, NULL));
    TEST_ASSERT(g_big.width >= (g_a.width - 3) * 2);

    /* Kerning ('A', 'B') at 100px -> -100 * 100 / 1000 = -10 */
    TEST_ASSERT(sol_font_get_kerning(&font, 'A', 'B', 100) == -10);

    /* Blit rasterized glyph onto surface */
    TEST_ASSERT(sol_surface_init(&surf, surf_px, 64, 64, 64) == SOL_OK);
    sol_clear(&surf, SOL_COLOR_BLACK);
    sol_draw_glyph_bitmap(&surf, 8, 8, &g_a, 1, SOL_COLOR_WHITE);
    TEST_ASSERT(sol_get_pixel(&surf, 8 + g_a.width / 2, 8 + g_a.height / 2) == SOL_COLOR_WHITE);
}

static void test_otf_cff_loading(void) {
    static uint8_t arena_mem[2 * 1024u * 1024u];
    sol_arena_t arena;
    uint8_t otf_buf[512];
    size_t otf_sz;
    sol_font_t font;
    sol_glyph_bitmap_t g_x;

    otf_sz = build_test_otf(otf_buf);
    TEST_ASSERT(sol_arena_init(&arena, arena_mem, sizeof(arena_mem)) == SOL_OK);
    TEST_ASSERT(sol_font_load_ttf_mem(&font, otf_buf, otf_sz, 40, &arena) == SOL_OK);
    TEST_ASSERT(sol_font_lookup_glyph_sized(&font, 'X', 40, &g_x, NULL));
    TEST_ASSERT(g_x.width >= 14 && g_x.height >= 18);
    TEST_ASSERT(g_x.advance == 28);
}

int main(void) {
    test_ttf_simple_compound_kerning_and_scaling();
    test_otf_cff_loading();

    TEST_REPORT("test_ttf");
    return 0;
}
