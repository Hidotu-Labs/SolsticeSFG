/*
 * SolsticeSFG - Animated GIF Decoder & Encoder (Phase 10.4)
 * Pure C99, zero dependencies, freestanding-safe.
 * Supports GIF87a/GIF89a, LZW 9..12-bit, interlacing, disposal modes 0..3,
 * transparency, NETSCAPE2.0 looping, exact palette & Median-Cut quantization.
 * SPDX-License-Identifier: Zlib OR MIT
 */

#include "sol_internal.h"

#define SOL__GIF_MAX_FRAMES 1024u
#define SOL__GIF_SAMPLE_MAX 2048u

SOL_PRIVATE uint16_t sol__gif_le16(const uint8_t *p) {
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

SOL_PRIVATE void sol__gif_wle16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
}

SOL_PRIVATE bool sol__gif_check_hdr(const uint8_t *data, size_t size) {
    if (data == NULL || size < 14u) {
        return false;
    }
    return (SOL_MEMCMP(data, "GIF87a", 6u) == 0) || (SOL_MEMCMP(data, "GIF89a", 6u) == 0);
}

SOL_PRIVATE void sol__gif_skip_subblocks(const uint8_t *data, size_t size, size_t *pos) {
    while (*pos < size) {
        uint8_t blen = data[(*pos)++];
        if (blen == 0u) {
            break;
        }
        if ((size_t)blen > size - *pos) {
            *pos = size;
            break;
        }
        *pos += (size_t)blen;
    }
}

/* ============================================================================
 * Header-Only Probe (Zero Decode / Zero Allocation)
 * ============================================================================ */

sol_status_t sol__gif_probe(sol_image_info_t *out_info, const uint8_t *data, size_t size) {
    int32_t w;
    int32_t h;
    uint8_t packed;
    size_t pos = 13u;
    uint32_t frames = 0u;
    bool has_alpha = false;

    if (out_info == NULL || !sol__gif_check_hdr(data, size)) {
        return SOL_ERR_INVALID_ARG;
    }
    w = (int32_t)sol__gif_le16(data + 6);
    h = (int32_t)sol__gif_le16(data + 8);
    packed = data[10];

    if (w <= 0 || h <= 0 || w > SOL_IMG_MAX_DIM || h > SOL_IMG_MAX_DIM) {
        return SOL_ERR_INVALID_ARG;
    }
    if ((packed & 0x80u) != 0u) {
        size_t gct_bytes = (size_t)(1u << ((packed & 0x07u) + 1u)) * 3u;
        if (gct_bytes > size - pos) {
            return SOL_ERR_INVALID_ARG;
        }
        pos += gct_bytes;
    }

    while (pos < size && frames < SOL__GIF_MAX_FRAMES) {
        uint8_t tag = data[pos++];
        if (tag == 0x3Bu) {
            break;
        }
        if (tag == 0x21u) {
            uint8_t ext;
            if (pos >= size) {
                break;
            }
            ext = data[pos++];
            if (ext == 0xF9u && pos + 5u <= size && data[pos] >= 4u) {
                if ((data[pos + 1u] & 0x01u) != 0u) {
                    has_alpha = true;
                }
            }
            sol__gif_skip_subblocks(data, size, &pos);
        } else if (tag == 0x2Cu) {
            uint8_t ipacked;
            if (pos + 9u > size) {
                break;
            }
            ipacked = data[pos + 8u];
            pos += 9u;
            if ((ipacked & 0x80u) != 0u) {
                size_t lct_bytes = (size_t)(1u << ((ipacked & 0x07u) + 1u)) * 3u;
                if (lct_bytes > size - pos) {
                    break;
                }
                pos += lct_bytes;
            }
            if (pos >= size) {
                break;
            }
            pos++; /* LZW minimum code size */
            sol__gif_skip_subblocks(data, size, &pos);
            frames++;
        } else {
            break;
        }
    }

    if (frames == 0u) {
        return SOL_ERR_INVALID_ARG;
    }
    out_info->format = SOL_IMG_GIF;
    out_info->width = w;
    out_info->height = h;
    out_info->bits_per_pixel = (int32_t)((packed & 0x07u) + 1u);
    out_info->has_alpha = has_alpha;
    out_info->frame_count = frames;
    return SOL_OK;
}

/* ============================================================================
 * LZW Streaming Sub-Block Decoder (GIF 2..8 min code size -> max 12-bit)
 * ============================================================================ */

typedef struct sol__gif_bs {
    const uint8_t *data;
    size_t size;
    size_t pos;
    uint8_t block_rem;
    bool done;
    uint32_t bit_buf;
    int bit_cnt;
} sol__gif_bs_t;

SOL_PRIVATE bool sol__gif_bs_read_code(sol__gif_bs_t *bs, int nbits, uint32_t *out_code) {
    while (bs->bit_cnt < nbits) {
        if (bs->block_rem == 0u) {
            if (bs->done || bs->pos >= bs->size) {
                return false;
            }
            bs->block_rem = bs->data[bs->pos++];
            if (bs->block_rem == 0u) {
                bs->done = true;
                return false;
            }
        }
        if (bs->pos >= bs->size) {
            return false;
        }
        bs->bit_buf |= ((uint32_t)bs->data[bs->pos++]) << bs->bit_cnt;
        bs->bit_cnt += 8;
        bs->block_rem--;
    }
    *out_code = bs->bit_buf & ((1u << nbits) - 1u);
    bs->bit_buf >>= nbits;
    bs->bit_cnt -= nbits;
    return true;
}

typedef struct sol__gif_lzw_dec {
    int16_t prefix[4096];
    uint8_t suffix[4096];
    uint8_t stack[4096];
} sol__gif_lzw_dec_t;

SOL_PRIVATE void sol__gif_emit_px(uint32_t *canvas, int32_t cw, int32_t ch, int32_t ix, int32_t iy,
                                  int32_t iw, int32_t ih, bool interlaced, uint32_t px_i,
                                  const uint8_t *pal, size_t pal_cnt, bool has_trans,
                                  uint8_t trans_idx, uint8_t cidx) {
    int32_t lx;
    int32_t ly;
    int32_t dx;
    int32_t dy;

    if (has_trans && cidx == trans_idx) {
        return;
    }
    if ((size_t)cidx >= pal_cnt) {
        return;
    }
    lx = (int32_t)(px_i % (uint32_t)iw);
    ly = (int32_t)(px_i / (uint32_t)iw);
    if (ly >= ih) {
        return;
    }
    if (interlaced) {
        int32_t p0 = (ih + 7) / 8;
        int32_t p1 = (ih + 3) / 8;
        int32_t p2 = (ih + 1) / 4;
        if (ly < p0) {
            ly = ly * 8;
        } else if (ly < p0 + p1) {
            ly = (ly - p0) * 8 + 4;
        } else if (ly < p0 + p1 + p2) {
            ly = (ly - p0 - p1) * 4 + 2;
        } else {
            ly = (ly - p0 - p1 - p2) * 2 + 1;
        }
    }
    dx = ix + lx;
    dy = iy + ly;
    if (dx < 0 || dy < 0 || dx >= cw || dy >= ch) {
        return;
    }
    canvas[(size_t)dy * (size_t)cw + (size_t)dx] =
        SOL_RGB(pal[(size_t)cidx * 3u], pal[(size_t)cidx * 3u + 1u], pal[(size_t)cidx * 3u + 2u]);
}

SOL_PRIVATE bool sol__gif_decode_lzw(sol__gif_lzw_dec_t *lzw, const uint8_t *data, size_t size,
                                     size_t *pos, uint8_t min_cs, uint32_t *canvas, int32_t cw,
                                     int32_t ch, int32_t ix, int32_t iy, int32_t iw, int32_t ih,
                                     bool interlaced, const uint8_t *pal, size_t pal_cnt,
                                     bool has_trans, uint8_t trans_idx) {
    sol__gif_bs_t bs;
    uint32_t clear_code = 1u << min_cs;
    uint32_t eoi_code = clear_code + 1u;
    int code_size = (int)min_cs + 1;
    uint32_t next_code = eoi_code + 1u;
    int32_t prev_code = -1;
    uint8_t first_char = 0u;
    uint32_t total_px = (uint32_t)iw * (uint32_t)ih;
    uint32_t px_i = 0u;
    uint32_t i;

    SOL_MEMSET(&bs, 0, sizeof(bs));
    bs.data = data;
    bs.size = size;
    bs.pos = *pos;

    for (i = 0u; i < clear_code; ++i) {
        lzw->prefix[i] = -1;
        lzw->suffix[i] = (uint8_t)i;
    }

    for (;;) {
        uint32_t code = 0u;
        uint32_t cur;
        int sp = 0;

        if (!sol__gif_bs_read_code(&bs, code_size, &code)) {
            break;
        }
        if (code == eoi_code) {
            break;
        }
        if (code == clear_code) {
            code_size = (int)min_cs + 1;
            next_code = eoi_code + 1u;
            prev_code = -1;
            continue;
        }
        if (code > next_code || code >= 4096u) {
            break;
        }

        cur = code;
        if (code == next_code) {
            if (prev_code < 0) {
                break;
            }
            lzw->stack[sp++] = first_char;
            cur = (uint32_t)prev_code;
        }

        while (cur >= clear_code && sp < 4096) {
            lzw->stack[sp++] = lzw->suffix[cur];
            if (lzw->prefix[cur] < 0) {
                break;
            }
            cur = (uint32_t)lzw->prefix[cur];
        }
        if (sp >= 4096 || cur >= 4096u) {
            break;
        }
        first_char = lzw->suffix[cur];
        lzw->stack[sp++] = first_char;

        while (sp > 0 && px_i < total_px) {
            uint8_t cidx = lzw->stack[--sp];
            sol__gif_emit_px(canvas, cw, ch, ix, iy, iw, ih, interlaced, px_i++, pal, pal_cnt,
                             has_trans, trans_idx, cidx);
        }

        if (prev_code >= 0 && next_code < 4096u) {
            lzw->prefix[next_code] = (int16_t)prev_code;
            lzw->suffix[next_code] = first_char;
            next_code++;
            if (next_code == (1u << code_size) && code_size < 12) {
                code_size++;
            }
        }
        prev_code = (int32_t)code;
    }

    /* Advance *pos cleanly past remaining sub-blocks */
    *pos = bs.pos;
    if (!bs.done) {
        if (bs.block_rem > 0u) {
            if ((size_t)bs.block_rem <= size - *pos) {
                *pos += (size_t)bs.block_rem;
            } else {
                *pos = size;
            }
        }
        sol__gif_skip_subblocks(data, size, pos);
    }
    return true;
}

/* ============================================================================
 * Public GIF Loader API (Animated + Single-Frame)
 * ============================================================================ */

void sol_gif_destroy(sol_gif_anim_t *anim) {
    size_t i;
    if (anim == NULL) {
        return;
    }
    if (anim->owns_memory && anim->frames != NULL) {
        for (i = 0u; i < anim->frame_count; ++i) {
            SOL_FREE(anim->frames[i].pixels);
        }
        SOL_FREE(anim->frames);
    }
    SOL_MEMSET(anim, 0, sizeof(*anim));
}

sol_status_t sol_gif_load_mem(sol_gif_anim_t *anim, const uint8_t *data, size_t size,
                              sol_arena_t *arena) {
    sol_image_info_t info;
    size_t entry_mark;
    size_t scratch_mark = 0u;
    int32_t w;
    int32_t h;
    size_t px_count;
    size_t canvas_bytes;
    uint8_t packed;
    const uint8_t *gct = NULL;
    size_t gct_cnt = 0u;
    size_t pos = 13u;
    uint32_t *canvas = NULL;
    uint32_t *prev_canvas = NULL;
    sol__gif_lzw_dec_t *lzw = NULL;
    size_t f_idx = 0u;
    uint32_t gce_delay = 100u;
    uint8_t gce_disposal = 0u;
    bool gce_has_trans = false;
    uint8_t gce_trans_idx = 0u;
    uint32_t loop_count = 0u;
    size_t i;

    if (anim == NULL || sol__gif_probe(&info, data, size) != SOL_OK) {
        return SOL_ERR_INVALID_ARG;
    }
    SOL_MEMSET(anim, 0, sizeof(*anim));
    entry_mark = (arena != NULL) ? sol_arena_mark(arena) : 0u;

    w = info.width;
    h = info.height;
    if (sol__mul_overflow_sz((size_t)w, (size_t)h, &px_count) ||
        sol__mul_overflow_sz(px_count, sizeof(uint32_t), &canvas_bytes)) {
        return SOL_ERR_OUT_OF_BOUNDS;
    }

    packed = data[10];
    if ((packed & 0x80u) != 0u) {
        gct_cnt = (size_t)(1u << ((packed & 0x07u) + 1u));
        gct = data + pos;
        pos += gct_cnt * 3u;
    }

    anim->frames = (sol_gif_frame_t *)sol__tmp_alloc(
        (size_t)info.frame_count * sizeof(sol_gif_frame_t), arena);
    if (anim->frames == NULL) {
        return SOL_ERR_OUT_OF_BOUNDS;
    }
    SOL_MEMSET(anim->frames, 0, (size_t)info.frame_count * sizeof(sol_gif_frame_t));
    anim->owns_memory = (arena == NULL);
    anim->width = w;
    anim->height = h;
    anim->frame_count = (size_t)info.frame_count;

    for (i = 0u; i < anim->frame_count; ++i) {
        anim->frames[i].pixels = (uint32_t *)sol__tmp_alloc(canvas_bytes, arena);
        if (anim->frames[i].pixels == NULL) {
            goto fail;
        }
    }

    scratch_mark = (arena != NULL) ? sol_arena_mark(arena) : 0u;
    canvas = (uint32_t *)sol__tmp_alloc(canvas_bytes, arena);
    prev_canvas = (uint32_t *)sol__tmp_alloc(canvas_bytes, arena);
    lzw = (sol__gif_lzw_dec_t *)sol__tmp_alloc(sizeof(sol__gif_lzw_dec_t), arena);
    if (canvas == NULL || prev_canvas == NULL || lzw == NULL) {
        goto fail;
    }
    SOL_MEMSET(canvas, 0, canvas_bytes);
    SOL_MEMSET(prev_canvas, 0, canvas_bytes);

    while (pos < size && f_idx < anim->frame_count) {
        uint8_t tag = data[pos++];
        if (tag == 0x3Bu) {
            break;
        }
        if (tag == 0x21u) {
            uint8_t ext;
            if (pos >= size) {
                break;
            }
            ext = data[pos++];
            if (ext == 0xF9u && pos + 5u <= size && data[pos] >= 4u) {
                uint8_t gpacked = data[pos + 1u];
                uint16_t d_cs = sol__gif_le16(data + pos + 2u);
                gce_disposal = (uint8_t)((gpacked >> 2) & 0x07u);
                gce_has_trans = (gpacked & 0x01u) != 0u;
                gce_trans_idx = data[pos + 4u];
                gce_delay = (d_cs == 0u) ? 100u : ((uint32_t)d_cs * 10u);
            } else if (ext == 0xFFu && pos + 16u <= size && data[pos] == 11u &&
                       (SOL_MEMCMP(data + pos + 1u, "NETSCAPE2.0", 11u) == 0 ||
                        SOL_MEMCMP(data + pos + 1u, "ANIMEXTS1.0", 11u) == 0)) {
                if (data[pos + 12u] >= 3u && data[pos + 13u] == 1u) {
                    loop_count = (uint32_t)sol__gif_le16(data + pos + 14u);
                }
            }
            sol__gif_skip_subblocks(data, size, &pos);
        } else if (tag == 0x2Cu) {
            int32_t ix;
            int32_t iy;
            int32_t iw;
            int32_t ih;
            uint8_t ipacked;
            bool interlaced;
            const uint8_t *pal = gct;
            size_t pal_cnt = gct_cnt;
            uint8_t min_cs;

            if (pos + 9u > size) {
                goto fail;
            }
            ix = (int32_t)sol__gif_le16(data + pos);
            iy = (int32_t)sol__gif_le16(data + pos + 2);
            iw = (int32_t)sol__gif_le16(data + pos + 4);
            ih = (int32_t)sol__gif_le16(data + pos + 6);
            ipacked = data[pos + 8];
            interlaced = (ipacked & 0x40u) != 0u;
            pos += 9u;

            if ((ipacked & 0x80u) != 0u) {
                pal_cnt = (size_t)(1u << ((ipacked & 0x07u) + 1u));
                if (pal_cnt * 3u > size - pos) {
                    goto fail;
                }
                pal = data + pos;
                pos += pal_cnt * 3u;
            }
            if (pos >= size) {
                goto fail;
            }
            min_cs = data[pos++];
            if (min_cs < 2u || min_cs > 8u || iw <= 0 || ih <= 0 || pal == NULL) {
                goto fail;
            }

            if (gce_disposal == 3u) {
                SOL_MEMCPY(prev_canvas, canvas, canvas_bytes);
            }

            sol__gif_decode_lzw(lzw, data, size, &pos, min_cs, canvas, w, h, ix, iy, iw, ih,
                                interlaced, pal, pal_cnt, gce_has_trans, gce_trans_idx);

            SOL_MEMCPY(anim->frames[f_idx].pixels, canvas, canvas_bytes);
            anim->frames[f_idx].delay_ms = gce_delay;
            f_idx++;

            if (gce_disposal == 2u) {
                int32_t ry0 = (iy < 0) ? 0 : iy;
                int32_t rx0 = (ix < 0) ? 0 : ix;
                int32_t ry1 = (iy + ih > h) ? h : (iy + ih);
                int32_t rx1 = (ix + iw > w) ? w : (ix + iw);
                int32_t ry;
                for (ry = ry0; ry < ry1; ++ry) {
                    if (rx1 > rx0) {
                        SOL_MEMSET(canvas + (size_t)ry * (size_t)w + (size_t)rx0, 0,
                                   (size_t)(rx1 - rx0) * sizeof(uint32_t));
                    }
                }
            } else if (gce_disposal == 3u) {
                SOL_MEMCPY(canvas, prev_canvas, canvas_bytes);
            }

            gce_delay = 100u;
            gce_disposal = 0u;
            gce_has_trans = false;
            gce_trans_idx = 0u;
        } else {
            break;
        }
    }

    anim->frame_count = f_idx;
    anim->loop_count = loop_count;
    if (f_idx == 0u) {
        goto fail;
    }

    if (arena != NULL) {
        sol_arena_rewind(arena, scratch_mark);
    } else {
        sol__tmp_free(canvas, NULL);
        sol__tmp_free(prev_canvas, NULL);
        sol__tmp_free(lzw, NULL);
    }
    return SOL_OK;

fail:
    if (arena != NULL) {
        sol_arena_rewind(arena, entry_mark);
        SOL_MEMSET(anim, 0, sizeof(*anim));
    } else {
        sol__tmp_free(canvas, NULL);
        sol__tmp_free(prev_canvas, NULL);
        sol__tmp_free(lzw, NULL);
        sol_gif_destroy(anim);
    }
    return SOL_ERR_INVALID_ARG;
}

sol_status_t sol_image_load_gif_mem(sol_image_t *img, const uint8_t *data, size_t size,
                                    sol_arena_t *arena) {
    sol_gif_anim_t anim;
    sol_status_t st;
    size_t i;

    if (img == NULL) {
        return SOL_ERR_INVALID_ARG;
    }
    SOL_MEMSET(img, 0, sizeof(*img));

    st = sol_gif_load_mem(&anim, data, size, arena);
    if (st != SOL_OK) {
        return st;
    }

    img->pixels = anim.frames[0].pixels;
    img->owns_memory = anim.owns_memory;
    sol_surface_init(&img->surface, img->pixels, anim.width, anim.height, anim.width);

    if (anim.owns_memory) {
        for (i = 1u; i < anim.frame_count; ++i) {
            SOL_FREE(anim.frames[i].pixels);
        }
        SOL_FREE(anim.frames);
    }
    return SOL_OK;
}

/* ============================================================================
 * GIF89a Encoder (Exact Palette + Median-Cut Quantizer + Variable LZW)
 * ============================================================================ */

typedef struct sol__gif_box {
    size_t start;
    size_t count;
    uint8_t r0, r1, g0, g1, b0, b1;
} sol__gif_box_t;

SOL_PRIVATE void sol__gif_box_bounds(sol__gif_box_t *box, const uint32_t *samples) {
    size_t i;
    box->r0 = 255u;
    box->r1 = 0u;
    box->g0 = 255u;
    box->g1 = 0u;
    box->b0 = 255u;
    box->b1 = 0u;
    for (i = 0u; i < box->count; ++i) {
        uint32_t c = samples[box->start + i];
        uint8_t r = SOL_COLOR_R(c);
        uint8_t g = SOL_COLOR_G(c);
        uint8_t b = SOL_COLOR_B(c);
        if (r < box->r0) {
            box->r0 = r;
        }
        if (r > box->r1) {
            box->r1 = r;
        }
        if (g < box->g0) {
            box->g0 = g;
        }
        if (g > box->g1) {
            box->g1 = g;
        }
        if (b < box->b0) {
            box->b0 = b;
        }
        if (b > box->b1) {
            box->b1 = b;
        }
    }
}

SOL_PRIVATE uint8_t sol__gif_sample_ch(uint32_t c, int ch) {
    return (ch == 0) ? SOL_COLOR_R(c) : ((ch == 1) ? SOL_COLOR_G(c) : SOL_COLOR_B(c));
}

SOL_PRIVATE void sol__gif_sort_samples(uint32_t *arr, size_t n, int ch) {
    size_t gap;
    for (gap = n / 2u; gap > 0u; gap /= 2u) {
        size_t i;
        for (i = gap; i < n; ++i) {
            uint32_t tmp = arr[i];
            uint8_t tv = sol__gif_sample_ch(tmp, ch);
            size_t j = i;
            while (j >= gap && sol__gif_sample_ch(arr[j - gap], ch) > tv) {
                arr[j] = arr[j - gap];
                j -= gap;
            }
            arr[j] = tmp;
        }
    }
}

SOL_PRIVATE size_t sol__gif_build_palette(const sol_gif_frame_t *frames, size_t frame_count,
                                          size_t px_count, uint8_t pal[256 * 3],
                                          bool *out_has_trans) {
    bool has_trans = false;
    size_t exact_cnt = 0u;
    bool overflow = false;
    size_t f;
    size_t i;

    SOL_MEMSET(pal, 0, 256u * 3u);

    /* Fast exact-palette pass (lossless for UI / sprites / pixel art) */
    for (f = 0u; f < frame_count; ++f) {
        const uint32_t *px = frames[f].pixels;
        for (i = 0u; i < px_count; ++i) {
            uint32_t c = px[i];
            if (SOL_COLOR_A(c) < 128u) {
                has_trans = true;
            }
        }
    }

    {
        size_t max_colors = has_trans ? 255u : 256u;
        for (f = 0u; f < frame_count && !overflow; ++f) {
            const uint32_t *px = frames[f].pixels;
            for (i = 0u; i < px_count; ++i) {
                uint32_t c = px[i];
                uint8_t r;
                uint8_t g;
                uint8_t b;
                size_t k;
                bool found = false;

                if (SOL_COLOR_A(c) < 128u) {
                    continue;
                }
                r = SOL_COLOR_R(c);
                g = SOL_COLOR_G(c);
                b = SOL_COLOR_B(c);
                for (k = 0u; k < exact_cnt; ++k) {
                    if (pal[k * 3u] == r && pal[k * 3u + 1u] == g && pal[k * 3u + 2u] == b) {
                        found = true;
                        break;
                    }
                }
                if (!found) {
                    if (exact_cnt >= max_colors) {
                        overflow = true;
                        break;
                    }
                    pal[exact_cnt * 3u + 0u] = r;
                    pal[exact_cnt * 3u + 1u] = g;
                    pal[exact_cnt * 3u + 2u] = b;
                    exact_cnt++;
                }
            }
        }

        *out_has_trans = has_trans;
        if (!overflow) {
            return (exact_cnt > 0u) ? exact_cnt : 1u;
        }

        /* Median-Cut quantization on evenly distributed sample buffer */
        {
            uint32_t samples[SOL__GIF_SAMPLE_MAX];
            sol__gif_box_t boxes[256];
            size_t total_px = frame_count * px_count;
            size_t step = (total_px > SOL__GIF_SAMPLE_MAX) ? (total_px / SOL__GIF_SAMPLE_MAX) : 1u;
            size_t s_cnt = 0u;
            size_t n_boxes = 1u;
            size_t idx = 0u;

            for (f = 0u; f < frame_count && s_cnt < SOL__GIF_SAMPLE_MAX; ++f) {
                const uint32_t *px = frames[f].pixels;
                for (i = 0u; i < px_count && s_cnt < SOL__GIF_SAMPLE_MAX; ++i) {
                    if ((idx % step) == 0u && SOL_COLOR_A(px[i]) >= 128u) {
                        samples[s_cnt++] = px[i];
                    }
                    idx++;
                }
            }
            if (s_cnt == 0u) {
                return 1u;
            }

            boxes[0].start = 0u;
            boxes[0].count = s_cnt;
            sol__gif_box_bounds(&boxes[0], samples);

            while (n_boxes < max_colors) {
                size_t best_b = (size_t)-1;
                int best_span = 0;
                int best_ch = 0;
                size_t b_i;

                for (b_i = 0u; b_i < n_boxes; ++b_i) {
                    int sr = (int)boxes[b_i].r1 - (int)boxes[b_i].r0;
                    int sg = (int)boxes[b_i].g1 - (int)boxes[b_i].g0;
                    int sb = (int)boxes[b_i].b1 - (int)boxes[b_i].b0;
                    int span = sr;
                    int ch = 0;
                    if (sg > span) {
                        span = sg;
                        ch = 1;
                    }
                    if (sb > span) {
                        span = sb;
                        ch = 2;
                    }
                    if (boxes[b_i].count >= 2u && span > best_span) {
                        best_span = span;
                        best_b = b_i;
                        best_ch = ch;
                    }
                }
                if (best_b == (size_t)-1) {
                    break;
                }

                sol__gif_sort_samples(samples + boxes[best_b].start, boxes[best_b].count, best_ch);
                {
                    size_t half = boxes[best_b].count / 2u;
                    boxes[n_boxes].start = boxes[best_b].start + half;
                    boxes[n_boxes].count = boxes[best_b].count - half;
                    boxes[best_b].count = half;
                    sol__gif_box_bounds(&boxes[best_b], samples);
                    sol__gif_box_bounds(&boxes[n_boxes], samples);
                    n_boxes++;
                }
            }

            for (i = 0u; i < n_boxes; ++i) {
                uint64_t sr = 0u;
                uint64_t sg = 0u;
                uint64_t sb = 0u;
                size_t k;
                for (k = 0u; k < boxes[i].count; ++k) {
                    uint32_t c = samples[boxes[i].start + k];
                    sr += SOL_COLOR_R(c);
                    sg += SOL_COLOR_G(c);
                    sb += SOL_COLOR_B(c);
                }
                pal[i * 3u + 0u] = (uint8_t)(sr / boxes[i].count);
                pal[i * 3u + 1u] = (uint8_t)(sg / boxes[i].count);
                pal[i * 3u + 2u] = (uint8_t)(sb / boxes[i].count);
            }
            return n_boxes;
        }
    }
}

SOL_PRIVATE uint8_t sol__gif_nearest_idx(uint32_t c, const uint8_t pal[256 * 3], size_t pal_cnt,
                                         bool has_trans, uint32_t cache_rgb[256],
                                         uint8_t cache_idx[256], bool cache_ok[256]) {
    uint32_t rgb;
    uint32_t slot;
    size_t i;
    int32_t cr;
    int32_t cg;
    int32_t cb;
    int32_t best_d = INT32_MAX;
    uint8_t best_i = 0u;

    if (has_trans && SOL_COLOR_A(c) < 128u) {
        return 255u;
    }
    rgb = c & 0x00FFFFFFu;
    slot = ((rgb ^ (rgb >> 8) ^ (rgb >> 16)) * 131u) & 255u;
    if (cache_ok[slot] && cache_rgb[slot] == rgb) {
        return cache_idx[slot];
    }

    cr = (int32_t)SOL_COLOR_R(c);
    cg = (int32_t)SOL_COLOR_G(c);
    cb = (int32_t)SOL_COLOR_B(c);
    for (i = 0u; i < pal_cnt; ++i) {
        int32_t dr = cr - (int32_t)pal[i * 3u + 0u];
        int32_t dg = cg - (int32_t)pal[i * 3u + 1u];
        int32_t db = cb - (int32_t)pal[i * 3u + 2u];
        int32_t d = dr * dr + dg * dg + db * db;
        if (d < best_d) {
            best_d = d;
            best_i = (uint8_t)i;
            if (d == 0) {
                break;
            }
        }
    }
    cache_ok[slot] = true;
    cache_rgb[slot] = rgb;
    cache_idx[slot] = best_i;
    return best_i;
}

typedef struct sol__gif_enc_w {
    uint8_t *out;
    size_t cap;
    size_t pos;
    uint8_t sub[255];
    uint8_t sub_len;
    uint32_t bit_buf;
    int bit_cnt;
    bool overflow;
} sol__gif_enc_w_t;

SOL_PRIVATE void sol__gif_wbyte(sol__gif_enc_w_t *w, uint8_t b) {
    if (w->out != NULL) {
        if (w->pos < w->cap) {
            w->out[w->pos] = b;
        } else {
            w->overflow = true;
        }
    }
    w->pos++;
}

SOL_PRIVATE void sol__gif_wbytes(sol__gif_enc_w_t *w, const uint8_t *src, size_t len) {
    size_t i;
    for (i = 0u; i < len; ++i) {
        sol__gif_wbyte(w, src[i]);
    }
}

SOL_PRIVATE void sol__gif_sub_flush(sol__gif_enc_w_t *w) {
    if (w->sub_len > 0u) {
        sol__gif_wbyte(w, w->sub_len);
        sol__gif_wbytes(w, w->sub, (size_t)w->sub_len);
        w->sub_len = 0u;
    }
}

SOL_PRIVATE void sol__gif_sub_byte(sol__gif_enc_w_t *w, uint8_t b) {
    w->sub[w->sub_len++] = b;
    if (w->sub_len == 255u) {
        sol__gif_sub_flush(w);
    }
}

SOL_PRIVATE void sol__gif_lzw_bits(sol__gif_enc_w_t *w, uint32_t code, int nbits) {
    w->bit_buf |= (code << w->bit_cnt);
    w->bit_cnt += nbits;
    while (w->bit_cnt >= 8) {
        sol__gif_sub_byte(w, (uint8_t)(w->bit_buf & 0xFFu));
        w->bit_buf >>= 8;
        w->bit_cnt -= 8;
    }
}

SOL_PRIVATE void sol__gif_encode_frame_lzw(sol__gif_enc_w_t *w, const uint32_t *pixels,
                                           size_t px_count, const uint8_t pal[256 * 3],
                                           size_t pal_cnt, bool has_trans, uint32_t cache_rgb[256],
                                           uint8_t cache_idx[256], bool cache_ok[256]) {
    uint32_t htab[4096];
    const uint32_t clear_code = 256u;
    const uint32_t eoi_code = 257u;
    uint32_t next_code = 258u;
    int code_size = 9;
    uint32_t prefix;
    size_t i;

    SOL_MEMSET(htab, 0, sizeof(htab));
    sol__gif_wbyte(w, 8u); /* LZW minimum code size */
    w->sub_len = 0u;
    w->bit_buf = 0u;
    w->bit_cnt = 0;

    sol__gif_lzw_bits(w, clear_code, code_size);
    prefix = (uint32_t)sol__gif_nearest_idx(pixels[0], pal, pal_cnt, has_trans, cache_rgb,
                                            cache_idx, cache_ok);

    for (i = 1u; i < px_count; ++i) {
        uint8_t k = sol__gif_nearest_idx(pixels[i], pal, pal_cnt, has_trans, cache_rgb, cache_idx,
                                         cache_ok);
        uint32_t key = (prefix << 20) | ((uint32_t)k << 12);
        uint32_t slot = ((key >> 12) * 2654435761u) & 4095u;
        bool found = false;

        while (htab[slot] != 0u) {
            if ((htab[slot] & 0xFFFFF000u) == key) {
                prefix = htab[slot] & 0x0FFFu;
                found = true;
                break;
            }
            slot = (slot + 1u) & 4095u;
        }

        if (!found) {
            sol__gif_lzw_bits(w, prefix, code_size);
            if (next_code < 4095u) {
                htab[slot] = key | next_code;
                next_code++;
                if (next_code == (1u << code_size) && code_size < 12) {
                    code_size++;
                }
            } else {
                sol__gif_lzw_bits(w, clear_code, code_size);
                SOL_MEMSET(htab, 0, sizeof(htab));
                next_code = 258u;
                code_size = 9;
            }
            prefix = (uint32_t)k;
        }
    }

    sol__gif_lzw_bits(w, prefix, code_size);
    sol__gif_lzw_bits(w, eoi_code, code_size);
    if (w->bit_cnt > 0) {
        sol__gif_sub_byte(w, (uint8_t)(w->bit_buf & 0xFFu));
        w->bit_buf = 0u;
        w->bit_cnt = 0;
    }
    sol__gif_sub_flush(w);
    sol__gif_wbyte(w, 0u); /* Block terminator */
}

sol_status_t sol_gif_encode_mem(const sol_gif_frame_t *frames, size_t frame_count, int32_t width,
                                int32_t height, uint32_t loop_count, uint8_t *out_buf,
                                size_t capacity, size_t *out_written) {
    uint8_t pal[256 * 3];
    uint32_t cache_rgb[256];
    uint8_t cache_idx[256];
    bool cache_ok[256];
    bool has_trans = false;
    size_t pal_cnt;
    size_t px_count;
    sol__gif_enc_w_t w;
    uint8_t lsd[7];
    size_t f;

    if (frames == NULL || frame_count == 0u || width <= 0 || height <= 0 || width > 65535 ||
        height > 65535) {
        return SOL_ERR_INVALID_ARG;
    }
    if (sol__mul_overflow_sz((size_t)width, (size_t)height, &px_count)) {
        return SOL_ERR_OUT_OF_BOUNDS;
    }
    for (f = 0u; f < frame_count; ++f) {
        if (frames[f].pixels == NULL) {
            return SOL_ERR_INVALID_ARG;
        }
    }

    pal_cnt = sol__gif_build_palette(frames, frame_count, px_count, pal, &has_trans);
    SOL_MEMSET(cache_ok, 0, sizeof(cache_ok));
    SOL_MEMSET(cache_rgb, 0, sizeof(cache_rgb));
    SOL_MEMSET(cache_idx, 0, sizeof(cache_idx));

    SOL_MEMSET(&w, 0, sizeof(w));
    w.out = out_buf;
    w.cap = capacity;

    /* GIF89a header + Logical Screen Descriptor + 256-entry GCT */
    sol__gif_wbytes(&w, (const uint8_t *)"GIF89a", 6u);
    sol__gif_wle16(lsd, (uint16_t)width);
    sol__gif_wle16(lsd + 2, (uint16_t)height);
    lsd[4] = 0xF7u; /* GCT flag=1, color res=7 (8-bit), GCT size=7 (256 entries) */
    lsd[5] = 0u;
    lsd[6] = 0u;
    sol__gif_wbytes(&w, lsd, 7u);
    sol__gif_wbytes(&w, pal, 256u * 3u);

    if (frame_count > 1u) {
        uint8_t netscape[19] = {0x21u, 0xFFu, 11u, 'N', 'E', 'T', 'S', 'C', 'A', 'P',
                                'E',   '2',   '.', '0', 3u,  1u,  0u,  0u,  0u};
        sol__gif_wle16(netscape + 16, (uint16_t)(loop_count > 65535u ? 65535u : loop_count));
        sol__gif_wbytes(&w, netscape, 19u);
    }

    for (f = 0u; f < frame_count; ++f) {
        uint8_t gce[8];
        uint8_t idesc[10];
        uint16_t delay_cs = (uint16_t)((frames[f].delay_ms + 5u) / 10u);

        gce[0] = 0x21u;
        gce[1] = 0xF9u;
        gce[2] = 4u;
        gce[3] = (uint8_t)(((has_trans ? 2u : 1u) << 2) | (has_trans ? 1u : 0u));
        sol__gif_wle16(gce + 4, delay_cs);
        gce[6] = has_trans ? 255u : 0u;
        gce[7] = 0u;
        sol__gif_wbytes(&w, gce, 8u);

        idesc[0] = 0x2Cu;
        sol__gif_wle16(idesc + 1, 0u);
        sol__gif_wle16(idesc + 3, 0u);
        sol__gif_wle16(idesc + 5, (uint16_t)width);
        sol__gif_wle16(idesc + 7, (uint16_t)height);
        idesc[9] = 0u;
        sol__gif_wbytes(&w, idesc, 10u);

        sol__gif_encode_frame_lzw(&w, frames[f].pixels, px_count, pal, pal_cnt, has_trans,
                                  cache_rgb, cache_idx, cache_ok);
    }

    sol__gif_wbyte(&w, 0x3Bu); /* Trailer */

    if (out_written != NULL) {
        *out_written = w.pos;
    }
    if (out_buf != NULL && w.overflow) {
        return SOL_ERR_OUT_OF_BOUNDS;
    }
    return SOL_OK;
}

sol_status_t sol_image_encode_gif(const sol_surface_t *surf, uint8_t *out_buf, size_t capacity,
                                  size_t *out_written) {
    sol_gif_frame_t frame;
    if (surf == NULL || surf->pixels == NULL || surf->width <= 0 || surf->height <= 0 ||
        surf->stride < surf->width) {
        return SOL_ERR_INVALID_ARG;
    }
    if (surf->stride != surf->width) {
        return SOL_ERR_INVALID_ARG;
    }
    frame.pixels = surf->pixels;
    frame.delay_ms = 0u;
    return sol_gif_encode_mem(&frame, 1u, surf->width, surf->height, 0u, out_buf, capacity,
                              out_written);
}
