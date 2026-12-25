/*
 * SolsticeSFG - Baseline & Progressive JPEG Decoder + Baseline Encoder (Phase 10.4)
 * Pure C99 integer/fixed-point DCT/IDCT (zero float, zero libm, zero deps).
 * Supports SOF0/SOF1/SOF2 (progressive), grayscale & YCbCr (4:4:4/4:2:2/4:2:0/4:1:1),
 * DRI/RSTn restart markers, 8/16-bit DQT, EXIF Orientation (1..8), and
 * baseline 4:4:4 encoding with exact size query.
 * SPDX-License-Identifier: Zlib OR MIT
 */

#include "sol_internal.h"

static const uint8_t k_jpg_zigzag[64] = {
    0,  1,  8,  16, 9,  2,  3,  10, 17, 24, 32, 25, 18, 11, 4,  5,  12, 19, 26, 33, 40, 48,
    41, 34, 27, 20, 13, 6,  7,  14, 21, 28, 35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23,
    30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63};

SOL_PRIVATE uint16_t sol__jpg_be16(const uint8_t *p) {
    return ((uint16_t)p[0] << 8) | (uint16_t)p[1];
}

SOL_PRIVATE uint16_t sol__jpg_le16(const uint8_t *p) {
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

SOL_PRIVATE uint32_t sol__jpg_u32_e(const uint8_t *p, bool le) {
    if (le) {
        return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
               ((uint32_t)p[3] << 24);
    }
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

SOL_PRIVATE uint16_t sol__jpg_u16_e(const uint8_t *p, bool le) {
    return le ? sol__jpg_le16(p) : sol__jpg_be16(p);
}

SOL_PRIVATE int32_t sol__jpg_clamp_u8(int32_t v) {
    if (v < 0) {
        return 0;
    }
    if (v > 255) {
        return 255;
    }
    return v;
}

SOL_PRIVATE int32_t sol__jpg_div_round(int64_t num, int64_t den) {
    int64_t half = den / 2;
    if (num >= 0) {
        return (int32_t)((num + half) / den);
    }
    return (int32_t)(-(((-num) + half) / den));
}

/* cos(idx * pi / 16) scaled by 4096 (exact 12-bit integer LUT, zero float) */
SOL_PRIVATE int32_t sol__jpg_cos12(int idx) {
    static const int16_t k_c8[8] = {4096, 4017, 3784, 3406, 2896, 2276, 1567, 799};
    int m = idx & 31;
    if (m <= 8) {
        return (m == 8) ? 0 : (int32_t)k_c8[m];
    }
    if (m <= 16) {
        return (m == 16) ? -4096 : -(int32_t)k_c8[16 - m];
    }
    if (m <= 24) {
        return (m == 24) ? 0 : -(int32_t)k_c8[m - 16];
    }
    return (int32_t)k_c8[32 - m];
}

SOL_PRIVATE int32_t sol__jpg_basis_w(int u, int x) {
    if (u == 0) {
        return 2896; /* 4096 / sqrt(2) */
    }
    return sol__jpg_cos12((2 * x + 1) * u);
}

SOL_PRIVATE void sol__jpg_idct8x8(const int32_t coef[64], uint8_t out[64]) {
    int32_t tmp[64];
    int r;
    int c;
    int k;

    for (r = 0; r < 8; ++r) {
        for (c = 0; c < 8; ++c) {
            int64_t sum = 0;
            for (k = 0; k < 8; ++k) {
                sum += (int64_t)coef[r * 8 + k] * (int64_t)sol__jpg_basis_w(k, c);
            }
            tmp[r * 8 + c] = sol__jpg_div_round(sum, 512);
        }
    }

    for (c = 0; c < 8; ++c) {
        for (r = 0; r < 8; ++r) {
            int64_t sum = 0;
            int32_t val;
            for (k = 0; k < 8; ++k) {
                sum += (int64_t)tmp[k * 8 + c] * (int64_t)sol__jpg_basis_w(k, r);
            }
            val = sol__jpg_div_round(sum, 131072) + 128;
            out[r * 8 + c] = (uint8_t)sol__jpg_clamp_u8(val);
        }
    }
}

SOL_PRIVATE void sol__jpg_fdct8x8(const int32_t in_s[64], int32_t out_coef[64]) {
    int32_t tmp[64];
    int r;
    int c;
    int k;

    for (r = 0; r < 8; ++r) {
        for (c = 0; c < 8; ++c) {
            int64_t sum = 0;
            for (k = 0; k < 8; ++k) {
                sum += (int64_t)in_s[r * 8 + k] * (int64_t)sol__jpg_basis_w(c, k);
            }
            tmp[r * 8 + c] = sol__jpg_div_round(sum, 512);
        }
    }

    for (c = 0; c < 8; ++c) {
        for (r = 0; r < 8; ++r) {
            int64_t sum = 0;
            for (k = 0; k < 8; ++k) {
                sum += (int64_t)tmp[k * 8 + c] * (int64_t)sol__jpg_basis_w(r, k);
            }
            out_coef[r * 8 + c] = sol__jpg_div_round(sum, 131072);
        }
    }
}

/* ============================================================================
 * Header-Only Probe & EXIF Orientation Parser
 * ============================================================================ */

SOL_PRIVATE uint16_t sol__jpg_parse_exif_orient(const uint8_t *payload, size_t len) {
    const uint8_t *tiff;
    size_t tiff_len;
    bool le;
    uint32_t ifd_off;
    uint16_t n_ent;
    uint16_t i;

    if (len < 14u || SOL_MEMCMP(payload, "Exif\0\0", 6u) != 0) {
        return 1u;
    }
    tiff = payload + 6u;
    tiff_len = len - 6u;

    if (tiff[0] == 'I' && tiff[1] == 'I') {
        le = true;
    } else if (tiff[0] == 'M' && tiff[1] == 'M') {
        le = false;
    } else {
        return 1u;
    }

    if (sol__jpg_u16_e(tiff + 2u, le) != 0x002Au) {
        return 1u;
    }
    ifd_off = sol__jpg_u32_e(tiff + 4u, le);
    if ((size_t)ifd_off + 2u > tiff_len) {
        return 1u;
    }
    n_ent = sol__jpg_u16_e(tiff + (size_t)ifd_off, le);
    if ((size_t)ifd_off + 2u + (size_t)n_ent * 12u > tiff_len) {
        return 1u;
    }

    for (i = 0u; i < n_ent; ++i) {
        const uint8_t *e = tiff + (size_t)ifd_off + 2u + (size_t)i * 12u;
        uint16_t tag = sol__jpg_u16_e(e, le);
        uint16_t type = sol__jpg_u16_e(e + 2u, le);
        uint32_t cnt = sol__jpg_u32_e(e + 4u, le);
        if (tag == 0x0112u && type == 3u && cnt == 1u) {
            uint16_t orient = sol__jpg_u16_e(e + 8u, le);
            return (orient >= 1u && orient <= 8u) ? orient : 1u;
        }
    }
    return 1u;
}

sol_status_t sol__jpeg_probe(sol_image_info_t *out_info, const uint8_t *data, size_t size) {
    size_t pos = 2u;

    if (out_info == NULL || data == NULL || size < 4u || data[0] != 0xFFu || data[1] != 0xD8u) {
        return SOL_ERR_INVALID_ARG;
    }

    while (pos + 1u < size) {
        uint8_t marker;
        uint16_t seg_len;

        while (pos < size && data[pos] != 0xFFu) {
            pos++;
        }
        while (pos < size && data[pos] == 0xFFu) {
            pos++;
        }
        if (pos >= size) {
            break;
        }
        marker = data[pos++];
        if (marker == 0xD9u || marker == 0xDAu) {
            break;
        }
        if (marker == 0x00u || marker == 0x01u || (marker >= 0xD0u && marker <= 0xD7u)) {
            continue;
        }
        if (pos + 2u > size) {
            break;
        }
        seg_len = sol__jpg_be16(data + pos);
        if (seg_len < 2u || (size_t)seg_len > size - pos) {
            break;
        }
        if ((marker == 0xC0u || marker == 0xC1u || marker == 0xC2u) && seg_len >= 8u) {
            int32_t h = (int32_t)sol__jpg_be16(data + pos + 3u);
            int32_t w = (int32_t)sol__jpg_be16(data + pos + 5u);
            uint8_t nf = data[pos + 7u];
            if (w <= 0 || h <= 0 || w > SOL_IMG_MAX_DIM || h > SOL_IMG_MAX_DIM ||
                (nf != 1u && nf != 3u)) {
                return SOL_ERR_INVALID_ARG;
            }
            out_info->format = SOL_IMG_JPEG;
            out_info->width = w;
            out_info->height = h;
            out_info->bits_per_pixel = (int32_t)nf * 8;
            out_info->has_alpha = false;
            out_info->frame_count = 1u;
            return SOL_OK;
        }
        pos += (size_t)seg_len;
    }

    return SOL_ERR_INVALID_ARG;
}

/* ============================================================================
 * Baseline & Progressive JPEG Decoder
 * ============================================================================ */

typedef struct sol__jpg_huff {
    bool valid;
    uint8_t syms[256];
    int32_t maxcode[17];
    int32_t mincode[17];
    uint16_t valptr[17];
} sol__jpg_huff_t;

typedef struct sol__jpg_comp {
    uint8_t id;
    uint8_t h_samp;
    uint8_t v_samp;
    uint8_t q_id;
    uint8_t dc_id;
    uint8_t ac_id;
    int32_t dc_pred;
} sol__jpg_comp_t;

typedef struct sol__jpg_bs {
    const uint8_t *data;
    size_t size;
    size_t pos;
    uint32_t bit_buf;
    int bit_cnt;
    bool hit_marker;
    uint8_t marker;
} sol__jpg_bs_t;

SOL_PRIVATE bool sol__jpg_bs_refill(sol__jpg_bs_t *bs) {
    while (bs->bit_cnt <= 24) {
        uint8_t b;
        if (bs->hit_marker || bs->pos >= bs->size) {
            return false;
        }
        b = bs->data[bs->pos++];
        if (b == 0xFFu) {
            uint8_t nxt;
            while (bs->pos < bs->size && bs->data[bs->pos] == 0xFFu) {
                bs->pos++;
            }
            if (bs->pos >= bs->size) {
                bs->hit_marker = true;
                bs->marker = 0xD9u;
                return false;
            }
            nxt = bs->data[bs->pos++];
            if (nxt != 0x00u) {
                bs->hit_marker = true;
                bs->marker = nxt;
                return false;
            }
        }
        bs->bit_buf = (bs->bit_buf << 8) | (uint32_t)b;
        bs->bit_cnt += 8;
    }
    return true;
}

SOL_PRIVATE bool sol__jpg_bs_bits(sol__jpg_bs_t *bs, int n, uint32_t *out) {
    if (n == 0) {
        *out = 0u;
        return true;
    }
    if (bs->bit_cnt < n) {
        sol__jpg_bs_refill(bs);
    }
    if (bs->bit_cnt < n) {
        return false;
    }
    bs->bit_cnt -= n;
    *out = (bs->bit_buf >> bs->bit_cnt) & ((1u << n) - 1u);
    return true;
}

SOL_PRIVATE void sol__jpg_bs_consume_rst(sol__jpg_bs_t *bs) {
    bs->bit_buf = 0u;
    bs->bit_cnt = 0;
    if (bs->hit_marker) {
        if (bs->marker >= 0xD0u && bs->marker <= 0xD7u) {
            bs->hit_marker = false;
            bs->marker = 0u;
        }
        return;
    }
    while (bs->pos + 1u < bs->size) {
        if (bs->data[bs->pos] == 0xFFu) {
            uint8_t m = bs->data[bs->pos + 1u];
            if (m == 0xFFu) {
                bs->pos++;
                continue;
            }
            if (m >= 0xD0u && m <= 0xD7u) {
                bs->pos += 2u;
            }
            break;
        }
        bs->pos++;
    }
}

SOL_PRIVATE uint8_t sol__jpg_bs_next_marker(const sol__jpg_bs_t *bs, size_t *out_pos) {
    if (bs->hit_marker && !(bs->marker >= 0xD0u && bs->marker <= 0xD7u)) {
        *out_pos = bs->pos;
        return bs->marker;
    }
    {
        size_t p = bs->pos;
        while (p + 1u < bs->size) {
            if (bs->data[p] == 0xFFu) {
                uint8_t m;
                while (p + 1u < bs->size && bs->data[p + 1u] == 0xFFu) {
                    p++;
                }
                if (p + 1u >= bs->size) {
                    break;
                }
                m = bs->data[p + 1u];
                if (m == 0x00u || (m >= 0xD0u && m <= 0xD7u)) {
                    p += 2u;
                    continue;
                }
                *out_pos = p + 2u;
                return m;
            }
            p++;
        }
    }
    *out_pos = bs->size;
    return 0xD9u;
}

SOL_PRIVATE int32_t sol__jpg_receive_extend(sol__jpg_bs_t *bs, int s) {
    uint32_t bits = 0u;
    int32_t vt;
    if (s <= 0) {
        return 0;
    }
    if (!sol__jpg_bs_bits(bs, s, &bits)) {
        return 0;
    }
    vt = (int32_t)bits;
    if (vt < (1 << (s - 1))) {
        vt -= (1 << s) - 1;
    }
    return vt;
}

SOL_PRIVATE bool sol__jpg_huff_build(sol__jpg_huff_t *h, const uint8_t counts[16],
                                     const uint8_t *syms, size_t sym_total) {
    int32_t code = 0;
    size_t si = 0u;
    int len;

    if (sym_total > 256u) {
        return false;
    }
    SOL_MEMSET(h, 0, sizeof(*h));
    SOL_MEMCPY(h->syms, syms, sym_total);

    for (len = 1; len <= 16; ++len) {
        uint8_t c = counts[len - 1];
        if (c == 0u) {
            h->maxcode[len] = -1;
        } else {
            h->valptr[len] = (uint16_t)si;
            h->mincode[len] = code;
            code += (int32_t)c;
            h->maxcode[len] = code - 1;
            si += (size_t)c;
        }
        code <<= 1;
    }
    h->valid = true;
    return true;
}

SOL_PRIVATE bool sol__jpg_huff_dec(sol__jpg_bs_t *bs, const sol__jpg_huff_t *h, uint8_t *out_sym) {
    int32_t code = 0;
    int len;

    if (!h->valid) {
        return false;
    }
    for (len = 1; len <= 16; ++len) {
        uint32_t bit = 0u;
        if (!sol__jpg_bs_bits(bs, 1, &bit)) {
            return false;
        }
        code = (code << 1) | (int32_t)bit;
        if (code <= h->maxcode[len]) {
            size_t idx = (size_t)h->valptr[len] + (size_t)(code - h->mincode[len]);
            if (idx >= 256u) {
                return false;
            }
            *out_sym = h->syms[idx];
            return true;
        }
    }
    return false;
}

SOL_PRIVATE bool sol__jpg_decode_block(sol__jpg_bs_t *bs, sol__jpg_comp_t *comp,
                                       const int32_t qt[64], const sol__jpg_huff_t *dc_h,
                                       const sol__jpg_huff_t *ac_h, uint8_t out_px[64]) {
    int32_t coef[64];
    uint8_t s = 0u;
    int k = 1;

    SOL_MEMSET(coef, 0, sizeof(coef));
    if (!sol__jpg_huff_dec(bs, dc_h, &s) || s > 11u) {
        return false;
    }
    comp->dc_pred += sol__jpg_receive_extend(bs, (int)s);
    coef[0] = comp->dc_pred * qt[0];

    while (k < 64) {
        uint8_t rs = 0u;
        uint8_t r;
        uint8_t sz;
        if (!sol__jpg_huff_dec(bs, ac_h, &rs)) {
            return false;
        }
        if (rs == 0x00u) {
            break;
        }
        if (rs == 0xF0u) {
            k += 16;
            continue;
        }
        r = (uint8_t)(rs >> 4);
        sz = (uint8_t)(rs & 0x0Fu);
        k += (int)r;
        if (k >= 64 || sz > 10u) {
            break;
        }
        coef[k_jpg_zigzag[k]] = sol__jpg_receive_extend(bs, (int)sz) * qt[k];
        k++;
    }

    sol__jpg_idct8x8(coef, out_px);
    return true;
}

SOL_PRIVATE bool sol__jpg_prog_dc_block(sol__jpg_bs_t *bs, sol__jpg_comp_t *comp,
                                        const sol__jpg_huff_t *dc_h, int16_t blk[64], int ah,
                                        int al) {
    if (ah == 0) {
        uint8_t s = 0u;
        int32_t diff;
        if (!sol__jpg_huff_dec(bs, dc_h, &s) || s > 11u) {
            return false;
        }
        diff = sol__jpg_receive_extend(bs, (int)s);
        comp->dc_pred += diff;
        blk[0] = (int16_t)(comp->dc_pred << al);
    } else {
        uint32_t bit = 0u;
        if (!sol__jpg_bs_bits(bs, 1, &bit)) {
            return false;
        }
        if (bit != 0u) {
            blk[0] = (int16_t)(blk[0] + (1 << al));
        }
    }
    return true;
}

SOL_PRIVATE bool sol__jpg_prog_ac_block(sol__jpg_bs_t *bs, const sol__jpg_huff_t *ac_h,
                                        int16_t blk[64], int ss, int se, int ah, int al,
                                        uint32_t *eobrun) {
    int32_t bit = 1 << al;
    int k = ss;

    if (ah == 0) {
        if (*eobrun > 0u) {
            (*eobrun)--;
            return true;
        }
        while (k <= se) {
            uint8_t rs = 0u;
            int r;
            int s;
            if (!sol__jpg_huff_dec(bs, ac_h, &rs)) {
                return false;
            }
            r = (int)(rs >> 4);
            s = (int)(rs & 0x0Fu);
            if (s == 0) {
                if (r == 15) {
                    k += 16;
                } else {
                    uint32_t extra = 0u;
                    *eobrun = (1u << r);
                    if (r > 0) {
                        if (!sol__jpg_bs_bits(bs, r, &extra)) {
                            return false;
                        }
                        *eobrun += extra;
                    }
                    (*eobrun)--;
                    break;
                }
            } else {
                int32_t val;
                k += r;
                if (k > se) {
                    break;
                }
                val = sol__jpg_receive_extend(bs, s);
                blk[k] = (int16_t)(val << al);
                k++;
            }
        }
        return true;
    }

    /* Successive approximation AC refinement (Annex G.1.2.3) */
    if (*eobrun == 0u) {
        while (k <= se) {
            uint8_t rs = 0u;
            int r;
            int s;
            int32_t new_val = 0;
            if (!sol__jpg_huff_dec(bs, ac_h, &rs)) {
                return false;
            }
            r = (int)(rs >> 4);
            s = (int)(rs & 0x0Fu);
            if (s == 0) {
                if (r < 15) {
                    uint32_t extra = 0u;
                    *eobrun = (1u << r);
                    if (r > 0) {
                        if (!sol__jpg_bs_bits(bs, r, &extra)) {
                            return false;
                        }
                        *eobrun += extra;
                    }
                    break;
                }
            } else {
                uint32_t sign_bit = 0u;
                if (s != 1 || !sol__jpg_bs_bits(bs, 1, &sign_bit)) {
                    return false;
                }
                new_val = (sign_bit != 0u) ? bit : -bit;
            }

            while (k <= se) {
                if (blk[k] != 0) {
                    uint32_t ref_bit = 0u;
                    int32_t mag;
                    if (!sol__jpg_bs_bits(bs, 1, &ref_bit)) {
                        return false;
                    }
                    mag = (blk[k] < 0) ? -(int32_t)blk[k] : (int32_t)blk[k];
                    if (ref_bit != 0u && (mag & bit) == 0) {
                        blk[k] = (blk[k] > 0) ? (int16_t)(blk[k] + bit) : (int16_t)(blk[k] - bit);
                    }
                } else {
                    if (r == 0) {
                        break;
                    }
                    r--;
                }
                k++;
            }

            if (s != 0 && k <= se) {
                blk[k] = (int16_t)new_val;
            }
            k++;
        }
    }

    if (*eobrun > 0u) {
        while (k <= se) {
            if (blk[k] != 0) {
                uint32_t ref_bit = 0u;
                int32_t mag;
                if (!sol__jpg_bs_bits(bs, 1, &ref_bit)) {
                    return false;
                }
                mag = (blk[k] < 0) ? -(int32_t)blk[k] : (int32_t)blk[k];
                if (ref_bit != 0u && (mag & bit) == 0) {
                    blk[k] = (blk[k] > 0) ? (int16_t)(blk[k] + bit) : (int16_t)(blk[k] - bit);
                }
            }
            k++;
        }
        (*eobrun)--;
    }
    return true;
}

SOL_PRIVATE void sol__jpg_mcu_to_argb(uint32_t *px, int32_t w, int32_t h, int32_t nf,
                                      const sol__jpg_comp_t comps[3], int32_t max_h, int32_t max_v,
                                      int32_t mcu_w, int32_t mcu_h, int32_t mx, int32_t my,
                                      uint8_t *const mcu_planes[3]) {
    int32_t py;
    for (py = 0; py < mcu_h; ++py) {
        int32_t dy = my * mcu_h + py;
        int32_t px_i;
        if (dy >= h) {
            break;
        }
        for (px_i = 0; px_i < mcu_w; ++px_i) {
            int32_t dx = mx * mcu_w + px_i;
            uint8_t yv;
            if (dx >= w) {
                break;
            }
            yv = mcu_planes[0]
                           [(size_t)(py * comps[0].v_samp / max_v) * (size_t)(comps[0].h_samp * 8) +
                            (size_t)(px_i * comps[0].h_samp / max_h)];
            if (nf == 1) {
                px[(size_t)dy * (size_t)w + (size_t)dx] = SOL_RGB(yv, yv, yv);
            } else {
                int32_t cbv = (int32_t)mcu_planes[1][(size_t)(py * comps[1].v_samp / max_v) *
                                                         (size_t)(comps[1].h_samp * 8) +
                                                     (size_t)(px_i * comps[1].h_samp / max_h)];
                int32_t crv = (int32_t)mcu_planes[2][(size_t)(py * comps[2].v_samp / max_v) *
                                                         (size_t)(comps[2].h_samp * 8) +
                                                     (size_t)(px_i * comps[2].h_samp / max_h)];
                int32_t yy = (int32_t)yv;
                int32_t cb = cbv - 128;
                int32_t cr = crv - 128;
                int32_t rr = yy + sol__jpg_div_round((int64_t)91881 * cr, 65536);
                int32_t gg =
                    yy - sol__jpg_div_round((int64_t)22554 * cb + (int64_t)46802 * cr, 65536);
                int32_t bb = yy + sol__jpg_div_round((int64_t)116130 * cb, 65536);
                px[(size_t)dy * (size_t)w + (size_t)dx] =
                    SOL_RGB(sol__jpg_clamp_u8(rr), sol__jpg_clamp_u8(gg), sol__jpg_clamp_u8(bb));
            }
        }
    }
}

SOL_PRIVATE sol_status_t sol__jpg_apply_exif(sol_image_t *img, uint16_t orient,
                                             sol_arena_t *arena) {
    int32_t w = img->surface.width;
    int32_t h = img->surface.height;
    size_t mark = (arena != NULL) ? sol_arena_mark(arena) : 0u;
    int32_t nw = (orient >= 5u) ? h : w;
    int32_t nh = (orient >= 5u) ? w : h;
    size_t bytes = (size_t)w * (size_t)h * sizeof(uint32_t);
    uint32_t *tmp;
    int32_t y;
    int32_t x;

    if (orient <= 1u || orient > 8u) {
        return SOL_OK;
    }
    if (orient == 2u) {
        sol_surface_flip_h(&img->surface);
        return SOL_OK;
    }
    if (orient == 4u) {
        sol_surface_flip_v(&img->surface);
        return SOL_OK;
    }
    if (orient == 3u) {
        sol_surface_flip_h(&img->surface);
        sol_surface_flip_v(&img->surface);
        return SOL_OK;
    }

    tmp = (uint32_t *)sol__tmp_alloc(bytes, arena);
    if (tmp == NULL) {
        return SOL_ERR_OUT_OF_BOUNDS;
    }
    for (y = 0; y < h; ++y) {
        for (x = 0; x < w; ++x) {
            int32_t dx;
            int32_t dy;
            if (orient == 5u) {
                dx = y;
                dy = x;
            } else if (orient == 6u) {
                dx = h - 1 - y;
                dy = x;
            } else if (orient == 7u) {
                dx = h - 1 - y;
                dy = w - 1 - x;
            } else { /* 8: 270 CW */
                dx = y;
                dy = w - 1 - x;
            }
            tmp[(size_t)dy * (size_t)nw + (size_t)dx] =
                img->pixels[(size_t)y * (size_t)w + (size_t)x];
        }
    }
    SOL_MEMCPY(img->pixels, tmp, bytes);
    sol_surface_init(&img->surface, img->pixels, nw, nh, nw);

    if (arena != NULL) {
        sol_arena_rewind(arena, mark);
    } else {
        sol__tmp_free(tmp, NULL);
    }
    return SOL_OK;
}

sol_status_t sol_image_load_jpeg_mem(sol_image_t *img, const uint8_t *data, size_t size,
                                     sol_arena_t *arena) {
    int32_t qtables[4][64];
    bool qvalid[4];
    sol__jpg_huff_t dc_huffs[4];
    sol__jpg_huff_t ac_huffs[4];
    sol__jpg_comp_t comps[3];
    int32_t nf = 0;
    int32_t w = 0;
    int32_t h = 0;
    int32_t max_h = 1;
    int32_t max_v = 1;
    int32_t mcu_w = 8;
    int32_t mcu_h = 8;
    int32_t mcus_x = 0;
    int32_t mcus_y = 0;
    int32_t c_bx[3] = {0, 0, 0};
    int32_t c_by[3] = {0, 0, 0};
    int16_t *prog_coefs[3] = {NULL, NULL, NULL};
    uint8_t *mcu_planes[3] = {NULL, NULL, NULL};
    uint16_t restart_interval = 0u;
    uint16_t exif_orient = 1u;
    bool has_sof = false;
    bool is_progressive = false;
    bool decoded_baseline = false;
    size_t pos = 2u;
    size_t entry_mark;
    size_t scratch_mark = 0u;
    uint32_t *px = NULL;
    bool pending_marker = false;
    uint8_t next_marker = 0u;

    if (img == NULL || data == NULL || size < 4u || data[0] != 0xFFu || data[1] != 0xD8u) {
        return SOL_ERR_INVALID_ARG;
    }
    SOL_MEMSET(img, 0, sizeof(*img));
    SOL_MEMSET(qvalid, 0, sizeof(qvalid));
    SOL_MEMSET(qtables, 0, sizeof(qtables));
    SOL_MEMSET(dc_huffs, 0, sizeof(dc_huffs));
    SOL_MEMSET(ac_huffs, 0, sizeof(ac_huffs));
    SOL_MEMSET(comps, 0, sizeof(comps));
    entry_mark = (arena != NULL) ? sol_arena_mark(arena) : 0u;

    while (pending_marker || pos < size) {
        uint8_t marker;
        uint16_t seg_len;
        const uint8_t *seg;

        if (pending_marker) {
            marker = next_marker;
            pending_marker = false;
        } else {
            while (pos < size && data[pos] != 0xFFu) {
                pos++;
            }
            while (pos < size && data[pos] == 0xFFu) {
                pos++;
            }
            if (pos >= size) {
                break;
            }
            marker = data[pos++];
        }

        if (marker == 0xD9u) {
            break;
        }
        if (marker == 0x00u || marker == 0x01u || (marker >= 0xD0u && marker <= 0xD7u)) {
            continue;
        }
        if (pos + 2u > size) {
            goto fail;
        }
        seg_len = sol__jpg_be16(data + pos);
        if (seg_len < 2u || (size_t)seg_len > size - pos) {
            goto fail;
        }
        seg = data + pos + 2u;
        seg_len = (uint16_t)(seg_len - 2u);
        pos += (size_t)seg_len + 2u;

        if (marker == 0xE1u) {
            exif_orient = sol__jpg_parse_exif_orient(seg, (size_t)seg_len);
        } else if (marker == 0xDBu) {
            size_t sp = 0u;
            while (sp < (size_t)seg_len) {
                uint8_t pq_tq = seg[sp++];
                uint8_t pq = (uint8_t)(pq_tq >> 4);
                uint8_t tq = (uint8_t)(pq_tq & 0x0Fu);
                size_t k;
                if (tq >= 4u || pq > 1u) {
                    goto fail;
                }
                if (pq == 0u) {
                    if (sp + 64u > (size_t)seg_len) {
                        goto fail;
                    }
                    for (k = 0u; k < 64u; ++k) {
                        qtables[tq][k] = (int32_t)seg[sp++];
                    }
                } else {
                    if (sp + 128u > (size_t)seg_len) {
                        goto fail;
                    }
                    for (k = 0u; k < 64u; ++k) {
                        qtables[tq][k] = (int32_t)sol__jpg_be16(seg + sp);
                        sp += 2u;
                    }
                }
                qvalid[tq] = true;
            }
        } else if (marker == 0xC4u) {
            size_t sp = 0u;
            while (sp + 17u <= (size_t)seg_len) {
                uint8_t tc_th = seg[sp++];
                uint8_t tc = (uint8_t)(tc_th >> 4);
                uint8_t th = (uint8_t)(tc_th & 0x0Fu);
                const uint8_t *counts = seg + sp;
                size_t total = 0u;
                size_t k;
                sp += 16u;
                if (tc > 1u || th >= 4u) {
                    goto fail;
                }
                for (k = 0u; k < 16u; ++k) {
                    total += (size_t)counts[k];
                }
                if (total > 256u || sp + total > (size_t)seg_len) {
                    goto fail;
                }
                sol__jpg_huff_build((tc == 0u) ? &dc_huffs[th] : &ac_huffs[th], counts, seg + sp,
                                    total);
                sp += total;
            }
        } else if (marker == 0xDDu && seg_len >= 2u) {
            restart_interval = sol__jpg_be16(seg);
        } else if (marker == 0xC0u || marker == 0xC1u || marker == 0xC2u) {
            int32_t i;
            if (has_sof || seg_len < 6u || seg[0] != 8u) {
                goto fail;
            }
            is_progressive = (marker == 0xC2u);
            h = (int32_t)sol__jpg_be16(seg + 1u);
            w = (int32_t)sol__jpg_be16(seg + 3u);
            nf = (int32_t)seg[5];
            if (w <= 0 || h <= 0 || w > SOL_IMG_MAX_DIM || h > SOL_IMG_MAX_DIM ||
                (nf != 1 && nf != 3) || seg_len < (uint16_t)(6 + nf * 3)) {
                goto fail;
            }
            max_h = 1;
            max_v = 1;
            for (i = 0; i < nf; ++i) {
                uint8_t hv = seg[6 + i * 3 + 1];
                uint8_t qid = seg[6 + i * 3 + 2];
                comps[i].id = seg[6 + i * 3];
                comps[i].h_samp = (uint8_t)(hv >> 4);
                comps[i].v_samp = (uint8_t)(hv & 0x0Fu);
                comps[i].q_id = qid;
                if (comps[i].h_samp < 1u || comps[i].h_samp > 4u || comps[i].v_samp < 1u ||
                    comps[i].v_samp > 4u || qid >= 4u) {
                    goto fail;
                }
                if ((int32_t)comps[i].h_samp > max_h) {
                    max_h = (int32_t)comps[i].h_samp;
                }
                if ((int32_t)comps[i].v_samp > max_v) {
                    max_v = (int32_t)comps[i].v_samp;
                }
            }
            mcu_w = max_h * 8;
            mcu_h = max_v * 8;
            mcus_x = (w + mcu_w - 1) / mcu_w;
            mcus_y = (h + mcu_h - 1) / mcu_h;
            for (i = 0; i < nf; ++i) {
                c_bx[i] = mcus_x * (int32_t)comps[i].h_samp;
                c_by[i] = mcus_y * (int32_t)comps[i].v_samp;
            }
            has_sof = true;
        } else if (marker == 0xDAu) {
            int32_t ns;
            int32_t scan_comp[3] = {0, 0, 0};
            int32_t ss;
            int32_t se;
            int32_t ah;
            int32_t al;
            int32_t i;
            sol__jpg_bs_t bs;

            if (!has_sof || seg_len < 1u) {
                goto fail;
            }
            ns = (int32_t)seg[0];
            if (ns < 1 || ns > nf || seg_len < (uint16_t)(1 + ns * 2 + 3)) {
                goto fail;
            }
            for (i = 0; i < ns; ++i) {
                uint8_t cid = seg[1 + i * 2];
                uint8_t td_ta = seg[1 + i * 2 + 1];
                int32_t c_idx;
                bool matched = false;
                for (c_idx = 0; c_idx < nf; ++c_idx) {
                    if (comps[c_idx].id == cid) {
                        comps[c_idx].dc_id = (uint8_t)(td_ta >> 4);
                        comps[c_idx].ac_id = (uint8_t)(td_ta & 0x0Fu);
                        if (comps[c_idx].dc_id >= 4u || comps[c_idx].ac_id >= 4u) {
                            goto fail;
                        }
                        scan_comp[i] = c_idx;
                        matched = true;
                        break;
                    }
                }
                if (!matched) {
                    goto fail;
                }
            }
            ss = (int32_t)seg[1 + ns * 2];
            se = (int32_t)seg[1 + ns * 2 + 1];
            ah = (int32_t)(seg[1 + ns * 2 + 2] >> 4);
            al = (int32_t)(seg[1 + ns * 2 + 2] & 0x0Fu);

            if (px == NULL) {
                px = sol__img_alloc_pixels(img, w, h, arena);
                if (px == NULL) {
                    goto fail_oom;
                }
                scratch_mark = (arena != NULL) ? sol_arena_mark(arena) : 0u;
                for (i = 0; i < nf; ++i) {
                    mcu_planes[i] = (uint8_t *)sol__tmp_alloc((size_t)mcu_w * (size_t)mcu_h, arena);
                    if (mcu_planes[i] == NULL) {
                        goto fail_oom;
                    }
                }
                if (is_progressive) {
                    for (i = 0; i < nf; ++i) {
                        size_t blk_cnt;
                        size_t bytes;
                        if (sol__mul_overflow_sz((size_t)c_bx[i], (size_t)c_by[i], &blk_cnt) ||
                            sol__mul_overflow_sz(blk_cnt, 64u * sizeof(int16_t), &bytes)) {
                            goto fail_oom;
                        }
                        prog_coefs[i] = (int16_t *)sol__tmp_alloc(bytes, arena);
                        if (prog_coefs[i] == NULL) {
                            goto fail_oom;
                        }
                        SOL_MEMSET(prog_coefs[i], 0, bytes);
                    }
                }
            }

            SOL_MEMSET(&bs, 0, sizeof(bs));
            bs.data = data;
            bs.size = size;
            bs.pos = pos;

            if (!is_progressive) {
                int32_t mx;
                int32_t my;
                uint32_t mcu_done = 0u;
                for (i = 0; i < nf; ++i) {
                    if (!qvalid[comps[i].q_id] || !dc_huffs[comps[i].dc_id].valid ||
                        !ac_huffs[comps[i].ac_id].valid) {
                        goto fail;
                    }
                }
                for (my = 0; my < mcus_y; ++my) {
                    for (mx = 0; mx < mcus_x; ++mx) {
                        if (restart_interval > 0u && mcu_done > 0u &&
                            (mcu_done % (uint32_t)restart_interval) == 0u) {
                            int32_t ci;
                            for (ci = 0; ci < nf; ++ci) {
                                comps[ci].dc_pred = 0;
                            }
                            sol__jpg_bs_consume_rst(&bs);
                        }
                        for (i = 0; i < nf; ++i) {
                            int32_t hs = (int32_t)comps[i].h_samp;
                            int32_t vs = (int32_t)comps[i].v_samp;
                            int32_t pw = hs * 8;
                            int32_t bv;
                            int32_t bh;
                            for (bv = 0; bv < vs; ++bv) {
                                for (bh = 0; bh < hs; ++bh) {
                                    uint8_t blk[64];
                                    int32_t by;
                                    if (!sol__jpg_decode_block(&bs, &comps[i],
                                                               qtables[comps[i].q_id],
                                                               &dc_huffs[comps[i].dc_id],
                                                               &ac_huffs[comps[i].ac_id], blk)) {
                                        SOL_MEMSET(blk, 128, sizeof(blk));
                                    }
                                    for (by = 0; by < 8; ++by) {
                                        SOL_MEMCPY(mcu_planes[i] +
                                                       (size_t)(bv * 8 + by) * (size_t)pw +
                                                       (size_t)(bh * 8),
                                                   blk + (size_t)by * 8u, 8u);
                                    }
                                }
                            }
                        }
                        sol__jpg_mcu_to_argb(px, w, h, nf, comps, max_h, max_v, mcu_w, mcu_h, mx,
                                             my, mcu_planes);
                        mcu_done++;
                    }
                }
                decoded_baseline = true;
                break;
            } else {
                uint32_t eobrun = 0u;
                uint32_t todo = 0u;
                if (ss > se || se > 63 || ah > 13 || al > 13) {
                    goto fail;
                }
                for (i = 0; i < ns; ++i) {
                    comps[scan_comp[i]].dc_pred = 0;
                }
                if (ss == 0) {
                    int32_t my;
                    int32_t mx;
                    if (se != 0) {
                        goto fail;
                    }
                    for (my = 0; my < mcus_y; ++my) {
                        for (mx = 0; mx < mcus_x; ++mx) {
                            if (restart_interval > 0u && todo > 0u &&
                                (todo % (uint32_t)restart_interval) == 0u) {
                                for (i = 0; i < ns; ++i) {
                                    comps[scan_comp[i]].dc_pred = 0;
                                }
                                sol__jpg_bs_consume_rst(&bs);
                            }
                            for (i = 0; i < ns; ++i) {
                                int32_t ci = scan_comp[i];
                                int32_t hs = (int32_t)comps[ci].h_samp;
                                int32_t vs = (int32_t)comps[ci].v_samp;
                                int32_t bv;
                                int32_t bh;
                                for (bv = 0; bv < vs; ++bv) {
                                    for (bh = 0; bh < hs; ++bh) {
                                        int32_t bx_i = mx * hs + bh;
                                        int32_t by_i = my * vs + bv;
                                        int16_t *blk =
                                            prog_coefs[ci] +
                                            ((size_t)by_i * (size_t)c_bx[ci] + (size_t)bx_i) * 64u;
                                        sol__jpg_prog_dc_block(&bs, &comps[ci],
                                                               &dc_huffs[comps[ci].dc_id], blk, ah,
                                                               al);
                                    }
                                }
                            }
                            todo++;
                        }
                    }
                } else {
                    int32_t ci = scan_comp[0];
                    int32_t comp_w = (w * (int32_t)comps[ci].h_samp + max_h - 1) / max_h;
                    int32_t comp_h = (h * (int32_t)comps[ci].v_samp + max_v - 1) / max_v;
                    int32_t nx = (comp_w + 7) / 8;
                    int32_t ny = (comp_h + 7) / 8;
                    int32_t by_i;
                    int32_t bx_i;
                    if (ns != 1) {
                        goto fail;
                    }
                    if (nx > c_bx[ci]) {
                        nx = c_bx[ci];
                    }
                    if (ny > c_by[ci]) {
                        ny = c_by[ci];
                    }
                    for (by_i = 0; by_i < ny; ++by_i) {
                        for (bx_i = 0; bx_i < nx; ++bx_i) {
                            int16_t *blk;
                            if (restart_interval > 0u && todo > 0u &&
                                (todo % (uint32_t)restart_interval) == 0u) {
                                eobrun = 0u;
                                sol__jpg_bs_consume_rst(&bs);
                            }
                            blk = prog_coefs[ci] +
                                  ((size_t)by_i * (size_t)c_bx[ci] + (size_t)bx_i) * 64u;
                            sol__jpg_prog_ac_block(&bs, &ac_huffs[comps[ci].ac_id], blk, ss, se, ah,
                                                   al, &eobrun);
                            todo++;
                        }
                    }
                }
                next_marker = sol__jpg_bs_next_marker(&bs, &pos);
                pending_marker = true;
            }
        }
    }

    if (!has_sof || px == NULL) {
        goto fail;
    }

    if (is_progressive && !decoded_baseline) {
        int32_t my;
        int32_t mx;
        int32_t ci;
        for (ci = 0; ci < nf; ++ci) {
            if (!qvalid[comps[ci].q_id]) {
                goto fail;
            }
        }
        for (my = 0; my < mcus_y; ++my) {
            for (mx = 0; mx < mcus_x; ++mx) {
                for (ci = 0; ci < nf; ++ci) {
                    int32_t hs = (int32_t)comps[ci].h_samp;
                    int32_t vs = (int32_t)comps[ci].v_samp;
                    int32_t pw = hs * 8;
                    int32_t bv;
                    int32_t bh;
                    for (bv = 0; bv < vs; ++bv) {
                        for (bh = 0; bh < hs; ++bh) {
                            int32_t bx_i = mx * hs + bh;
                            int32_t by_i = my * vs + bv;
                            const int16_t *src_b =
                                prog_coefs[ci] +
                                ((size_t)by_i * (size_t)c_bx[ci] + (size_t)bx_i) * 64u;
                            int32_t dblk[64];
                            uint8_t blk_px[64];
                            int32_t k;
                            for (k = 0; k < 64; ++k) {
                                dblk[k_jpg_zigzag[k]] =
                                    (int32_t)src_b[k] * qtables[comps[ci].q_id][k];
                            }
                            sol__jpg_idct8x8(dblk, blk_px);
                            for (k = 0; k < 8; ++k) {
                                SOL_MEMCPY(mcu_planes[ci] + (size_t)(bv * 8 + k) * (size_t)pw +
                                               (size_t)(bh * 8),
                                           blk_px + (size_t)k * 8u, 8u);
                            }
                        }
                    }
                }
                sol__jpg_mcu_to_argb(px, w, h, nf, comps, max_h, max_v, mcu_w, mcu_h, mx, my,
                                     mcu_planes);
            }
        }
    }

    if (arena != NULL) {
        sol_arena_rewind(arena, scratch_mark);
    } else {
        int32_t i;
        for (i = 0; i < 3; ++i) {
            sol__tmp_free(mcu_planes[i], NULL);
            sol__tmp_free(prog_coefs[i], NULL);
        }
    }

    if (sol__jpg_apply_exif(img, exif_orient, arena) != SOL_OK) {
        goto fail_oom;
    }
    return SOL_OK;

fail:
    if (arena != NULL) {
        sol_arena_rewind(arena, entry_mark);
        SOL_MEMSET(img, 0, sizeof(*img));
    } else {
        int32_t i;
        for (i = 0; i < 3; ++i) {
            sol__tmp_free(mcu_planes[i], NULL);
            sol__tmp_free(prog_coefs[i], NULL);
        }
        sol_image_destroy(img);
    }
    return SOL_ERR_INVALID_ARG;

fail_oom:
    if (arena != NULL) {
        sol_arena_rewind(arena, entry_mark);
        SOL_MEMSET(img, 0, sizeof(*img));
    } else {
        int32_t i;
        for (i = 0; i < 3; ++i) {
            sol__tmp_free(mcu_planes[i], NULL);
            sol__tmp_free(prog_coefs[i], NULL);
        }
        sol_image_destroy(img);
    }
    return SOL_ERR_OUT_OF_BOUNDS;
}

/* ============================================================================
 * Baseline 4:4:4 JPEG Encoder (Annex K Tables, Zero Heap, Exact Size Query)
 * ============================================================================ */

static const uint8_t k_jpg_std_qt_lum[64] = {
    16, 11, 10, 16, 24,  40,  51,  61,  12, 12, 14, 19, 26,  58,  60,  55,
    14, 13, 16, 24, 40,  57,  69,  56,  14, 17, 22, 29, 51,  87,  80,  62,
    18, 22, 37, 56, 68,  109, 103, 77,  24, 35, 55, 64, 81,  104, 113, 92,
    49, 64, 78, 87, 103, 121, 120, 101, 72, 92, 95, 98, 112, 100, 103, 99};

static const uint8_t k_jpg_std_qt_chr[64] = {
    17, 18, 24, 47, 99, 99, 99, 99, 18, 21, 26, 66, 99, 99, 99, 99, 24, 26, 56, 99, 99, 99,
    99, 99, 47, 66, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99,
    99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99};

static const uint8_t k_jpg_dc_lum_bits[16] = {0, 1, 5, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0};
static const uint8_t k_jpg_dc_lum_vals[12] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11};

static const uint8_t k_jpg_dc_chr_bits[16] = {0, 3, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0};
static const uint8_t k_jpg_dc_chr_vals[12] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11};

static const uint8_t k_jpg_ac_lum_bits[16] = {0, 2, 1, 3, 3, 2, 4, 3, 5, 5, 4, 4, 0, 0, 1, 125};
static const uint8_t k_jpg_ac_lum_vals[162] = {
    0x01, 0x02, 0x03, 0x00, 0x04, 0x11, 0x05, 0x12, 0x21, 0x31, 0x41, 0x06, 0x13, 0x51, 0x61,
    0x07, 0x22, 0x71, 0x14, 0x32, 0x81, 0x91, 0xA1, 0x08, 0x23, 0x42, 0xB1, 0xC1, 0x15, 0x52,
    0xD1, 0xF0, 0x24, 0x33, 0x62, 0x72, 0x82, 0x09, 0x0A, 0x16, 0x17, 0x18, 0x19, 0x1A, 0x25,
    0x26, 0x27, 0x28, 0x29, 0x2A, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3A, 0x43, 0x44, 0x45,
    0x46, 0x47, 0x48, 0x49, 0x4A, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5A, 0x63, 0x64,
    0x65, 0x66, 0x67, 0x68, 0x69, 0x6A, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79, 0x7A, 0x83,
    0x84, 0x85, 0x86, 0x87, 0x88, 0x89, 0x8A, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97, 0x98, 0x99,
    0x9A, 0xA2, 0xA3, 0xA4, 0xA5, 0xA6, 0xA7, 0xA8, 0xA9, 0xAA, 0xB2, 0xB3, 0xB4, 0xB5, 0xB6,
    0xB7, 0xB8, 0xB9, 0xBA, 0xC2, 0xC3, 0xC4, 0xC5, 0xC6, 0xC7, 0xC8, 0xC9, 0xCA, 0xD2, 0xD3,
    0xD4, 0xD5, 0xD6, 0xD7, 0xD8, 0xD9, 0xDA, 0xE1, 0xE2, 0xE3, 0xE4, 0xE5, 0xE6, 0xE7, 0xE8,
    0xE9, 0xEA, 0xF1, 0xF2, 0xF3, 0xF4, 0xF5, 0xF6, 0xF7, 0xF8, 0xF9, 0xFA};

typedef struct sol__jpg_ehuff {
    uint16_t code[256];
    uint8_t size[256];
} sol__jpg_ehuff_t;

SOL_PRIVATE void sol__jpg_ehuff_build(sol__jpg_ehuff_t *eh, const uint8_t bits[16],
                                      const uint8_t *vals) {
    uint16_t code = 0u;
    size_t vi = 0u;
    int len;

    SOL_MEMSET(eh, 0, sizeof(*eh));
    for (len = 1; len <= 16; ++len) {
        uint8_t k;
        for (k = 0u; k < bits[len - 1]; ++k) {
            uint8_t sym = vals[vi++];
            eh->code[sym] = code++;
            eh->size[sym] = (uint8_t)len;
        }
        code <<= 1;
    }
}

typedef struct sol__jpg_bw {
    uint8_t *out;
    size_t cap;
    size_t pos;
    uint32_t bit_buf;
    int bit_cnt;
    bool overflow;
} sol__jpg_bw_t;

SOL_PRIVATE void sol__jpg_wb(sol__jpg_bw_t *bw, uint8_t b) {
    if (bw->out != NULL) {
        if (bw->pos < bw->cap) {
            bw->out[bw->pos] = b;
        } else {
            bw->overflow = true;
        }
    }
    bw->pos++;
}

SOL_PRIVATE void sol__jpg_wbytes(sol__jpg_bw_t *bw, const uint8_t *p, size_t n) {
    size_t i;
    for (i = 0u; i < n; ++i) {
        sol__jpg_wb(bw, p[i]);
    }
}

SOL_PRIVATE void sol__jpg_wbe16(sol__jpg_bw_t *bw, uint16_t v) {
    sol__jpg_wb(bw, (uint8_t)((v >> 8) & 0xFFu));
    sol__jpg_wb(bw, (uint8_t)(v & 0xFFu));
}

SOL_PRIVATE void sol__jpg_ebits(sol__jpg_bw_t *bw, uint32_t bits, int nbits) {
    int i;
    for (i = nbits - 1; i >= 0; --i) {
        bw->bit_buf = (bw->bit_buf << 1) | ((bits >> i) & 1u);
        bw->bit_cnt++;
        if (bw->bit_cnt == 8) {
            uint8_t out_b = (uint8_t)(bw->bit_buf & 0xFFu);
            sol__jpg_wb(bw, out_b);
            if (out_b == 0xFFu) {
                sol__jpg_wb(bw, 0x00u);
            }
            bw->bit_buf = 0u;
            bw->bit_cnt = 0;
        }
    }
}

SOL_PRIVATE void sol__jpg_eflush(sol__jpg_bw_t *bw) {
    if (bw->bit_cnt > 0) {
        int pad = 8 - bw->bit_cnt;
        sol__jpg_ebits(bw, (1u << pad) - 1u, pad);
    }
}

SOL_PRIVATE int sol__jpg_mag_bits(int32_t val) {
    int32_t av = (val < 0) ? -val : val;
    int bits = 0;
    while (av > 0) {
        av >>= 1;
        bits++;
    }
    return bits;
}

SOL_PRIVATE void sol__jpg_encode_block(sol__jpg_bw_t *bw, const int32_t in_s[64],
                                       const uint8_t qt[64], int32_t *dc_pred,
                                       const sol__jpg_ehuff_t *dc_eh,
                                       const sol__jpg_ehuff_t *ac_eh) {
    int32_t coef[64];
    int32_t qcoef[64];
    int32_t dc;
    int32_t diff;
    int s;
    int last_nz = 0;
    int i;
    int run = 0;

    sol__jpg_fdct8x8(in_s, coef);
    for (i = 0; i < 64; ++i) {
        int32_t nat = k_jpg_zigzag[i];
        qcoef[i] = sol__jpg_div_round((int64_t)coef[nat], (int64_t)qt[i]);
        if (i > 0 && qcoef[i] != 0) {
            last_nz = i;
        }
    }

    dc = qcoef[0];
    diff = dc - *dc_pred;
    *dc_pred = dc;
    s = sol__jpg_mag_bits(diff);
    if (s > 11) {
        s = 11;
    }
    sol__jpg_ebits(bw, dc_eh->code[s], dc_eh->size[s]);
    if (s > 0) {
        uint32_t mag = (diff < 0) ? (uint32_t)(diff + (1 << s) - 1) : (uint32_t)diff;
        sol__jpg_ebits(bw, mag, s);
    }

    for (i = 1; i <= last_nz; ++i) {
        int32_t v = qcoef[i];
        if (v == 0) {
            run++;
            if (run == 16) {
                sol__jpg_ebits(bw, ac_eh->code[0xF0], ac_eh->size[0xF0]);
                run = 0;
            }
        } else {
            uint8_t rs;
            uint32_t mag;
            s = sol__jpg_mag_bits(v);
            if (s > 10) {
                s = 10;
            }
            rs = (uint8_t)((run << 4) | s);
            sol__jpg_ebits(bw, ac_eh->code[rs], ac_eh->size[rs]);
            mag = (v < 0) ? (uint32_t)(v + (1 << s) - 1) : (uint32_t)v;
            sol__jpg_ebits(bw, mag, s);
            run = 0;
        }
    }
    if (last_nz < 63) {
        sol__jpg_ebits(bw, ac_eh->code[0x00], ac_eh->size[0x00]);
    }
}

SOL_PRIVATE void sol__jpg_scale_qt(uint8_t dst_zz[64], const uint8_t src_nat[64], int32_t quality) {
    int32_t q = (quality < 1) ? 1 : ((quality > 100) ? 100 : quality);
    int32_t scale = (q < 50) ? (5000 / q) : (200 - q * 2);
    size_t i;

    for (i = 0u; i < 64u; ++i) {
        int32_t v = ((int32_t)src_nat[k_jpg_zigzag[i]] * scale + 50) / 100;
        if (v < 1) {
            v = 1;
        } else if (v > 255) {
            v = 255;
        }
        dst_zz[i] = (uint8_t)v;
    }
}

sol_status_t sol_image_encode_jpeg(const sol_surface_t *surf, int32_t quality, uint8_t *out_buf,
                                   size_t capacity, size_t *out_written) {
    uint8_t qt_lum[64];
    uint8_t qt_chr[64];
    sol__jpg_ehuff_t dc_lum;
    sol__jpg_ehuff_t dc_chr;
    sol__jpg_ehuff_t ac_lum;
    sol__jpg_bw_t bw;
    int32_t dc_pred[3] = {0, 0, 0};
    int32_t by;
    int32_t bx;

    if (surf == NULL || surf->pixels == NULL || surf->width <= 0 || surf->height <= 0 ||
        surf->width > 65535 || surf->height > 65535 || surf->stride < surf->width) {
        return SOL_ERR_INVALID_ARG;
    }

    sol__jpg_scale_qt(qt_lum, k_jpg_std_qt_lum, quality);
    sol__jpg_scale_qt(qt_chr, k_jpg_std_qt_chr, quality);
    sol__jpg_ehuff_build(&dc_lum, k_jpg_dc_lum_bits, k_jpg_dc_lum_vals);
    sol__jpg_ehuff_build(&dc_chr, k_jpg_dc_chr_bits, k_jpg_dc_chr_vals);
    sol__jpg_ehuff_build(&ac_lum, k_jpg_ac_lum_bits, k_jpg_ac_lum_vals);

    SOL_MEMSET(&bw, 0, sizeof(bw));
    bw.out = out_buf;
    bw.cap = capacity;

    {
        static const uint8_t k_jfif[20] = {0xFFu, 0xD8u, 0xFFu, 0xE0u, 0x00u, 0x10u, 'J',
                                           'F',   'I',   'F',   0x00u, 0x01u, 0x01u, 0x00u,
                                           0x00u, 0x01u, 0x00u, 0x01u, 0x00u, 0x00u};
        sol__jpg_wbytes(&bw, k_jfif, sizeof(k_jfif));
    }

    sol__jpg_wbe16(&bw, 0xFFDBu);
    sol__jpg_wbe16(&bw, 67u);
    sol__jpg_wb(&bw, 0u);
    sol__jpg_wbytes(&bw, qt_lum, 64u);

    sol__jpg_wbe16(&bw, 0xFFDBu);
    sol__jpg_wbe16(&bw, 67u);
    sol__jpg_wb(&bw, 1u);
    sol__jpg_wbytes(&bw, qt_chr, 64u);

    sol__jpg_wbe16(&bw, 0xFFC0u);
    sol__jpg_wbe16(&bw, 17u);
    sol__jpg_wb(&bw, 8u);
    sol__jpg_wbe16(&bw, (uint16_t)surf->height);
    sol__jpg_wbe16(&bw, (uint16_t)surf->width);
    sol__jpg_wb(&bw, 3u);
    sol__jpg_wb(&bw, 1u);
    sol__jpg_wb(&bw, 0x11u);
    sol__jpg_wb(&bw, 0u);
    sol__jpg_wb(&bw, 2u);
    sol__jpg_wb(&bw, 0x11u);
    sol__jpg_wb(&bw, 1u);
    sol__jpg_wb(&bw, 3u);
    sol__jpg_wb(&bw, 0x11u);
    sol__jpg_wb(&bw, 1u);

    sol__jpg_wbe16(&bw, 0xFFC4u);
    sol__jpg_wbe16(&bw, 31u);
    sol__jpg_wb(&bw, 0x00u);
    sol__jpg_wbytes(&bw, k_jpg_dc_lum_bits, 16u);
    sol__jpg_wbytes(&bw, k_jpg_dc_lum_vals, 12u);

    sol__jpg_wbe16(&bw, 0xFFC4u);
    sol__jpg_wbe16(&bw, 31u);
    sol__jpg_wb(&bw, 0x01u);
    sol__jpg_wbytes(&bw, k_jpg_dc_chr_bits, 16u);
    sol__jpg_wbytes(&bw, k_jpg_dc_chr_vals, 12u);

    sol__jpg_wbe16(&bw, 0xFFC4u);
    sol__jpg_wbe16(&bw, 181u);
    sol__jpg_wb(&bw, 0x10u);
    sol__jpg_wbytes(&bw, k_jpg_ac_lum_bits, 16u);
    sol__jpg_wbytes(&bw, k_jpg_ac_lum_vals, 162u);

    sol__jpg_wbe16(&bw, 0xFFDAu);
    sol__jpg_wbe16(&bw, 12u);
    sol__jpg_wb(&bw, 3u);
    sol__jpg_wb(&bw, 1u);
    sol__jpg_wb(&bw, 0x00u);
    sol__jpg_wb(&bw, 2u);
    sol__jpg_wb(&bw, 0x10u);
    sol__jpg_wb(&bw, 3u);
    sol__jpg_wb(&bw, 0x10u);
    sol__jpg_wb(&bw, 0u);
    sol__jpg_wb(&bw, 63u);
    sol__jpg_wb(&bw, 0u);

    for (by = 0; by < surf->height; by += 8) {
        for (bx = 0; bx < surf->width; bx += 8) {
            int32_t blk_y[64];
            int32_t blk_cb[64];
            int32_t blk_cr[64];
            int32_t py;
            int32_t px;

            for (py = 0; py < 8; ++py) {
                int32_t sy = (by + py < surf->height) ? (by + py) : (surf->height - 1);
                for (px = 0; px < 8; ++px) {
                    int32_t sx = (bx + px < surf->width) ? (bx + px) : (surf->width - 1);
                    uint32_t c = surf->pixels[(size_t)sy * (size_t)surf->stride + (size_t)sx];
                    int32_t rr = (int32_t)SOL_COLOR_R(c);
                    int32_t gg = (int32_t)SOL_COLOR_G(c);
                    int32_t bb = (int32_t)SOL_COLOR_B(c);
                    int32_t yy = sol__jpg_div_round(19595 * rr + 38470 * gg + 7471 * bb, 65536);
                    int32_t cb = sol__jpg_div_round(-11056 * rr - 21712 * gg + 32768 * bb, 65536);
                    int32_t cr = sol__jpg_div_round(32768 * rr - 27440 * gg - 5328 * bb, 65536);
                    blk_y[py * 8 + px] = yy - 128;
                    blk_cb[py * 8 + px] = cb;
                    blk_cr[py * 8 + px] = cr;
                }
            }

            sol__jpg_encode_block(&bw, blk_y, qt_lum, &dc_pred[0], &dc_lum, &ac_lum);
            sol__jpg_encode_block(&bw, blk_cb, qt_chr, &dc_pred[1], &dc_chr, &ac_lum);
            sol__jpg_encode_block(&bw, blk_cr, qt_chr, &dc_pred[2], &dc_chr, &ac_lum);
        }
    }

    sol__jpg_eflush(&bw);
    sol__jpg_wbe16(&bw, 0xFFD9u);

    if (out_written != NULL) {
        *out_written = bw.pos;
    }
    if (out_buf != NULL && bw.overflow) {
        return SOL_ERR_OUT_OF_BOUNDS;
    }
    return SOL_OK;
}
