#include "sol_internal.h"

/* ============================================================================
 * Constants & Internal Structures
 * ============================================================================ */

#ifndef SOL_TTF_ATLAS_W
    #define SOL_TTF_ATLAS_W 1024
#endif
#ifndef SOL_TTF_ATLAS_H
    #define SOL_TTF_ATLAS_H 1024
#endif
#ifndef SOL_TTF_CACHE_SLOTS
    #define SOL_TTF_CACHE_SLOTS 1024
#endif
#define SOL__TTF_ATLAS_W SOL_TTF_ATLAS_W
#define SOL__TTF_ATLAS_H SOL_TTF_ATLAS_H
#define SOL__TTF_CACHE_SLOTS SOL_TTF_CACHE_SLOTS
#define SOL__TTF_MAX_EDGES 4096
#define SOL__TTF_MAX_GLYPH_DIM 640
#define SOL__TTF_MAX_COMPOUND 8
#define SOL__TTF_MAX_SUBR 10

typedef struct sol__ttf_edge {
    int32_t x0_fp8;
    int32_t y0_fp8;
    int32_t x1_fp8;
    int32_t y1_fp8;
} sol__ttf_edge_t;

typedef struct sol__ttf_cache_slot {
    bool valid;
    uint32_t codepoint;
    int32_t px_height;
    int32_t width;
    int32_t height;
    int32_t bearing_x;
    int32_t bearing_y;
    int32_t advance;
    int32_t atlas_x;
    int32_t atlas_y;
    uint32_t last_used;
    bool standalone;
} sol__ttf_cache_slot_t;

typedef struct sol__ttf_cff_index {
    size_t count;
    uint8_t off_size;
    size_t off_array;
    size_t data_start;
    size_t end;
} sol__ttf_cff_index_t;

typedef struct sol__ttf_state {
    const uint8_t *data;
    uint8_t *owned_data;
    size_t size;
    sol_arena_t *arena;
    bool owns_memory;

    /* Parsed sfnt table bounds */
    size_t cmap_sub_off;
    uint16_t cmap_fmt;
    size_t loca_off;
    size_t loca_len;
    size_t glyf_off;
    size_t glyf_len;
    size_t hmtx_off;
    size_t hmtx_len;
    size_t kern_off;
    size_t kern_len;

    uint16_t units_per_em;
    int16_t loca_fmt;
    uint16_t num_glyphs;
    uint16_t num_hmetrics;
    int16_t ascent;
    int16_t descent;
    int16_t line_gap;

    /* OpenType CFF state */
    bool is_cff;
    size_t cff_off;
    size_t cff_end;
    sol__ttf_cff_index_t cff_charstrings;
    sol__ttf_cff_index_t cff_gsubrs;
    sol__ttf_cff_index_t cff_lsubrs;
    int32_t cff_default_w;
    int32_t cff_nominal_w;

    /* Atlas + Scratch Rasterization Buffers */
    uint8_t *atlas;
    int32_t shelf_x;
    int32_t shelf_y;
    int32_t shelf_h;
    sol__ttf_cache_slot_t slots[SOL__TTF_CACHE_SLOTS];
    uint32_t use_clock;

    uint8_t *fallback_bmp;
    size_t fallback_cap;

    sol__ttf_edge_t *edges;
    size_t edge_count;
    int32_t *area_row;
    int32_t *cover_row;
    size_t row_cap;
    uint32_t atlas_version;
} sol__ttf_state_t;

/* ============================================================================
 * Big-Endian Bounds-Checked Readers
 * ============================================================================ */

SOL_PRIVATE uint16_t sol__ttf_u16(const uint8_t *p) {
    return ((uint16_t)p[0] << 8) | (uint16_t)p[1];
}

SOL_PRIVATE int16_t sol__ttf_i16(const uint8_t *p) {
    return (int16_t)sol__ttf_u16(p);
}

SOL_PRIVATE uint32_t sol__ttf_u32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

SOL_PRIVATE uint32_t sol__ttf_read_off(const uint8_t *p, uint8_t off_size) {
    uint32_t v = 0u;
    uint8_t i;
    for (i = 0u; i < off_size; ++i) {
        v = (v << 8) | (uint32_t)p[i];
    }
    return v;
}

/* ============================================================================
 * CFF (Compact Font Format) Helpers
 * ============================================================================ */

SOL_PRIVATE bool sol__cff_parse_index(const uint8_t *data, size_t size, size_t off,
                                      sol__ttf_cff_index_t *out) {
    uint16_t count;
    uint8_t off_size;
    size_t off_arr;
    size_t data_start;
    uint32_t last_off;

    if (off + 2u > size) {
        return false;
    }
    count = sol__ttf_u16(data + off);
    if (count == 0u) {
        out->count = 0u;
        out->off_size = 0u;
        out->off_array = off + 2u;
        out->data_start = off + 2u;
        out->end = off + 2u;
        return true;
    }
    if (off + 3u > size) {
        return false;
    }
    off_size = data[off + 2u];
    if (off_size < 1u || off_size > 4u) {
        return false;
    }
    off_arr = off + 3u;
    if ((size_t)(count + 1u) * (size_t)off_size > size - off_arr) {
        return false;
    }
    data_start = off_arr + (size_t)(count + 1u) * (size_t)off_size - 1u;
    last_off = sol__ttf_read_off(data + off_arr + (size_t)count * (size_t)off_size, off_size);
    if (last_off < 1u || (size_t)last_off > size - data_start) {
        return false;
    }

    out->count = (size_t)count;
    out->off_size = off_size;
    out->off_array = off_arr;
    out->data_start = data_start;
    out->end = data_start + (size_t)last_off;
    return true;
}

SOL_PRIVATE bool sol__cff_index_get(const uint8_t *data, const sol__ttf_cff_index_t *idx, size_t i,
                                    size_t *out_off, size_t *out_len) {
    uint32_t a;
    uint32_t b;

    if (idx == NULL || i >= idx->count) {
        return false;
    }
    a = sol__ttf_read_off(data + idx->off_array + i * (size_t)idx->off_size, idx->off_size);
    b = sol__ttf_read_off(data + idx->off_array + (i + 1u) * (size_t)idx->off_size, idx->off_size);
    if (a < 1u || b < a || idx->data_start + (size_t)b > idx->end) {
        return false;
    }
    *out_off = idx->data_start + (size_t)a;
    *out_len = (size_t)(b - a);
    return true;
}

SOL_PRIVATE bool sol__cff_read_dict_int(const uint8_t *data, size_t end, size_t *pos,
                                        int32_t *out_val) {
    uint8_t b0;
    if (*pos >= end) {
        return false;
    }
    b0 = data[*pos];
    if (b0 >= 32u && b0 <= 246u) {
        *pos += 1u;
        *out_val = (int32_t)b0 - 139;
        return true;
    }
    if (b0 >= 247u && b0 <= 250u && *pos + 1u < end) {
        uint8_t b1 = data[*pos + 1u];
        *pos += 2u;
        *out_val = ((int32_t)(b0 - 247u) * 256) + (int32_t)b1 + 108;
        return true;
    }
    if (b0 >= 251u && b0 <= 254u && *pos + 1u < end) {
        uint8_t b1 = data[*pos + 1u];
        *pos += 2u;
        *out_val = -((int32_t)(b0 - 251u) * 256) - (int32_t)b1 - 108;
        return true;
    }
    if (b0 == 28u && *pos + 2u < end) {
        *out_val = (int32_t)sol__ttf_i16(data + *pos + 1u);
        *pos += 3u;
        return true;
    }
    if (b0 == 29u && *pos + 4u < end) {
        *out_val = (int32_t)sol__ttf_u32(data + *pos + 1u);
        *pos += 5u;
        return true;
    }
    if (b0 == 30u) {
        /* Skip BCD real number cleanly */
        *pos += 1u;
        while (*pos < end) {
            uint8_t nib = data[(*pos)++];
            if ((nib & 0x0Fu) == 0x0Fu || (nib >> 4) == 0x0Fu) {
                break;
            }
        }
        *out_val = 0;
        return true;
    }
    return false;
}

SOL_PRIVATE bool sol__cff_parse_dict_ops(const uint8_t *data, size_t off, size_t len,
                                         size_t cff_base, size_t *charstrings_off,
                                         size_t *priv_size, size_t *priv_off, size_t *lsubr_rel_off,
                                         int32_t *def_w, int32_t *nom_w) {
    size_t pos = off;
    size_t end = off + len;
    int32_t stack[48];
    int sp = 0;

    while (pos < end) {
        uint8_t b = data[pos];
        if (b >= 28u) {
            int32_t val = 0;
            if (!sol__cff_read_dict_int(data, end, &pos, &val)) {
                return false;
            }
            if (sp < 48) {
                stack[sp++] = val;
            }
        } else {
            uint16_t op = (uint16_t)b;
            pos++;
            if (b == 12u) {
                if (pos >= end) {
                    return false;
                }
                op = (uint16_t)(0x0C00u | (uint16_t)data[pos++]);
            }
            if (op == 17u && sp >= 1 && charstrings_off != NULL && stack[sp - 1] > 0) {
                *charstrings_off = cff_base + (size_t)stack[sp - 1];
            } else if (op == 18u && sp >= 2 && priv_size != NULL && priv_off != NULL &&
                       stack[sp - 2] >= 0 && stack[sp - 1] > 0) {
                *priv_size = (size_t)stack[sp - 2];
                *priv_off = cff_base + (size_t)stack[sp - 1];
            } else if (op == 19u && sp >= 1 && lsubr_rel_off != NULL && stack[sp - 1] > 0) {
                *lsubr_rel_off = (size_t)stack[sp - 1];
            } else if (op == 20u && sp >= 1 && def_w != NULL) {
                *def_w = stack[sp - 1];
            } else if (op == 21u && sp >= 1 && nom_w != NULL) {
                *nom_w = stack[sp - 1];
            }
            sp = 0;
        }
    }
    return true;
}

SOL_PRIVATE bool sol__ttf_init_cff(sol__ttf_state_t *st, size_t off, size_t len) {
    uint8_t hdr_size;
    sol__ttf_cff_index_t name_idx;
    sol__ttf_cff_index_t top_idx;
    sol__ttf_cff_index_t str_idx;
    size_t top_off = 0u;
    size_t top_len = 0u;
    size_t cs_off = 0u;
    size_t priv_sz = 0u;
    size_t priv_off = 0u;
    size_t lsubr_rel = 0u;

    if (len < 4u || off + len > st->size) {
        return false;
    }
    hdr_size = st->data[off + 2u];
    if (hdr_size < 4u || (size_t)hdr_size > len) {
        return false;
    }

    st->cff_off = off;
    st->cff_end = off + len;

    if (!sol__cff_parse_index(st->data, st->cff_end, off + (size_t)hdr_size, &name_idx) ||
        !sol__cff_parse_index(st->data, st->cff_end, name_idx.end, &top_idx) ||
        top_idx.count == 0u ||
        !sol__cff_parse_index(st->data, st->cff_end, top_idx.end, &str_idx) ||
        !sol__cff_parse_index(st->data, st->cff_end, str_idx.end, &st->cff_gsubrs)) {
        return false;
    }

    if (!sol__cff_index_get(st->data, &top_idx, 0u, &top_off, &top_len)) {
        return false;
    }

    if (!sol__cff_parse_dict_ops(st->data, top_off, top_len, off, &cs_off, &priv_sz, &priv_off,
                                 NULL, NULL, NULL)) {
        return false;
    }
    if (cs_off == 0u || cs_off >= st->cff_end) {
        return false;
    }
    if (!sol__cff_parse_index(st->data, st->cff_end, cs_off, &st->cff_charstrings)) {
        return false;
    }

    if (priv_off > 0u && priv_sz > 0u && priv_off + priv_sz <= st->cff_end) {
        sol__cff_parse_dict_ops(st->data, priv_off, priv_sz, off, NULL, NULL, NULL, &lsubr_rel,
                                &st->cff_default_w, &st->cff_nominal_w);
        if (lsubr_rel > 0u && priv_off + lsubr_rel < st->cff_end) {
            sol__cff_parse_index(st->data, st->cff_end, priv_off + lsubr_rel, &st->cff_lsubrs);
        }
    }

    st->is_cff = true;
    return true;
}

/* ============================================================================
 * cmap & kern Lookup
 * ============================================================================ */

SOL_PRIVATE uint16_t sol__ttf_cmap_lookup(const sol__ttf_state_t *st, uint32_t cp) {
    const uint8_t *sub = st->data + st->cmap_sub_off;
    size_t avail = st->size - st->cmap_sub_off;

    if (st->cmap_fmt == 0u) {
        if (cp < 256u && 6u + cp < avail) {
            return (uint16_t)sub[6u + cp];
        }
        return 0u;
    }

    if (st->cmap_fmt == 6u) {
        uint16_t first;
        uint16_t count;
        if (avail < 10u) {
            return 0u;
        }
        first = sol__ttf_u16(sub + 6u);
        count = sol__ttf_u16(sub + 8u);
        if (cp >= first && cp - first < count && 10u + (size_t)(cp - first) * 2u + 2u <= avail) {
            return sol__ttf_u16(sub + 10u + (size_t)(cp - first) * 2u);
        }
        return 0u;
    }

    if (st->cmap_fmt == 4u) {
        uint16_t seg_count_x2;
        uint16_t seg_count;
        size_t end_off;
        size_t start_off;
        size_t delta_off;
        size_t range_off;
        uint16_t i;

        if (cp > 0xFFFFu || avail < 16u) {
            return 0u;
        }
        seg_count_x2 = sol__ttf_u16(sub + 6u);
        seg_count = seg_count_x2 / 2u;
        end_off = 14u;
        start_off = end_off + (size_t)seg_count_x2 + 2u;
        delta_off = start_off + (size_t)seg_count_x2;
        range_off = delta_off + (size_t)seg_count_x2;
        if (range_off + (size_t)seg_count_x2 > avail) {
            return 0u;
        }

        for (i = 0u; i < seg_count; ++i) {
            uint16_t end_c = sol__ttf_u16(sub + end_off + (size_t)i * 2u);
            if (cp <= end_c) {
                uint16_t start_c = sol__ttf_u16(sub + start_off + (size_t)i * 2u);
                if (cp < start_c) {
                    return 0u;
                }
                {
                    int16_t delta = sol__ttf_i16(sub + delta_off + (size_t)i * 2u);
                    uint16_t roff = sol__ttf_u16(sub + range_off + (size_t)i * 2u);
                    if (roff == 0u) {
                        return (uint16_t)((int32_t)cp + (int32_t)delta);
                    }
                    {
                        size_t g_pos =
                            range_off + (size_t)i * 2u + (size_t)roff + (size_t)(cp - start_c) * 2u;
                        uint16_t gid;
                        if (g_pos + 2u > avail) {
                            return 0u;
                        }
                        gid = sol__ttf_u16(sub + g_pos);
                        if (gid == 0u) {
                            return 0u;
                        }
                        return (uint16_t)((int32_t)gid + (int32_t)delta);
                    }
                }
            }
        }
        return 0u;
    }

    if (st->cmap_fmt == 12u) {
        uint32_t n_groups;
        uint32_t lo = 0u;
        uint32_t hi;

        if (avail < 16u) {
            return 0u;
        }
        n_groups = sol__ttf_u32(sub + 12u);
        if ((size_t)n_groups > (avail - 16u) / 12u) {
            return 0u;
        }
        hi = n_groups;
        while (lo < hi) {
            uint32_t mid = lo + ((hi - lo) >> 1);
            const uint8_t *grp = sub + 16u + (size_t)mid * 12u;
            uint32_t sc = sol__ttf_u32(grp);
            uint32_t ec = sol__ttf_u32(grp + 4u);
            if (cp < sc) {
                hi = mid;
            } else if (cp > ec) {
                lo = mid + 1u;
            } else {
                uint32_t sg = sol__ttf_u32(grp + 8u);
                return (uint16_t)(sg + (cp - sc));
            }
        }
    }

    return 0u;
}

SOL_PRIVATE void sol__ttf_get_hmetrics(const sol__ttf_state_t *st, uint16_t gid, uint16_t *out_adv,
                                       int16_t *out_lsb) {
    const uint8_t *hm = st->data + st->hmtx_off;

    if (st->num_hmetrics == 0u || st->hmtx_len < 4u) {
        *out_adv = st->units_per_em / 2u;
        *out_lsb = 0;
        return;
    }

    if (gid < st->num_hmetrics && ((size_t)gid * 4u + 4u <= st->hmtx_len)) {
        *out_adv = sol__ttf_u16(hm + (size_t)gid * 4u);
        *out_lsb = sol__ttf_i16(hm + (size_t)gid * 4u + 2u);
        return;
    }

    *out_adv = sol__ttf_u16(hm + (size_t)(st->num_hmetrics - 1u) * 4u);
    {
        size_t lsb_off = (size_t)st->num_hmetrics * 4u + (size_t)(gid - st->num_hmetrics) * 2u;
        *out_lsb = (lsb_off + 2u <= st->hmtx_len) ? sol__ttf_i16(hm + lsb_off) : 0;
    }
}

int32_t sol__ttf_get_kerning(const sol_font_t *font, uint32_t cp_left, uint32_t cp_right,
                             int32_t px_height) {
    const sol__ttf_state_t *st;
    uint16_t ntables;
    size_t pos;
    uint16_t t;
    uint16_t g1;
    uint16_t g2;
    uint32_t key;

    if (font == NULL || font->ttf_state == NULL || px_height <= 0) {
        return 0;
    }
    st = (const sol__ttf_state_t *)font->ttf_state;
    if (st->kern_off == 0u || st->kern_len < 4u) {
        return 0;
    }

    g1 = sol__ttf_cmap_lookup(st, cp_left);
    g2 = sol__ttf_cmap_lookup(st, cp_right);
    if (g1 == 0u || g2 == 0u) {
        return 0;
    }
    key = ((uint32_t)g1 << 16) | (uint32_t)g2;

    ntables = sol__ttf_u16(st->data + st->kern_off + 2u);
    pos = st->kern_off + 4u;

    for (t = 0u; t < ntables && pos + 6u <= st->kern_off + st->kern_len; ++t) {
        uint16_t length = sol__ttf_u16(st->data + pos + 2u);
        uint16_t cov = sol__ttf_u16(st->data + pos + 4u);
        if (length < 6u || pos + (size_t)length > st->kern_off + st->kern_len) {
            break;
        }
        /* Format 0 horizontal kerning table (cov >> 8 == 0 && (cov & 1) != 0) */
        if ((cov >> 8) == 0u && (cov & 1u) != 0u && length >= 14u) {
            uint16_t n_pairs = sol__ttf_u16(st->data + pos + 6u);
            size_t pairs_off = pos + 14u;
            uint32_t lo = 0u;
            uint32_t hi = (uint32_t)n_pairs;

            if ((size_t)n_pairs * 6u <= (size_t)length - 14u) {
                while (lo < hi) {
                    uint32_t mid = lo + ((hi - lo) >> 1);
                    const uint8_t *pr = st->data + pairs_off + (size_t)mid * 6u;
                    uint32_t pkey = sol__ttf_u32(pr);
                    if (pkey == key) {
                        int16_t val = sol__ttf_i16(pr + 4u);
                        int64_t scaled = ((int64_t)val * (int64_t)px_height);
                        return (scaled >= 0)
                                   ? (int32_t)((scaled + st->units_per_em / 2) / st->units_per_em)
                                   : (int32_t)(-(((-scaled) + st->units_per_em / 2) /
                                                 st->units_per_em));
                    }
                    if (pkey < key) {
                        lo = mid + 1u;
                    } else {
                        hi = mid;
                    }
                }
            }
        }
        pos += (size_t)length;
    }
    return 0;
}

/* ============================================================================
 * Outline Flattening (Quadratic & Cubic Beziers -> Edge List in 24.8 Fixed)
 * ============================================================================ */

SOL_PRIVATE void sol__ttf_push_edge(sol__ttf_state_t *st, int32_t x0, int32_t y0, int32_t x1,
                                    int32_t y1) {
    if (y0 == y1 || st->edge_count >= SOL__TTF_MAX_EDGES) {
        return;
    }
    st->edges[st->edge_count].x0_fp8 = x0;
    st->edges[st->edge_count].y0_fp8 = y0;
    st->edges[st->edge_count].x1_fp8 = x1;
    st->edges[st->edge_count].y1_fp8 = y1;
    st->edge_count++;
}

SOL_PRIVATE void sol__ttf_quad_edge(sol__ttf_state_t *st, int32_t x0, int32_t y0, int32_t cx,
                                    int32_t cy, int32_t x1, int32_t y1) {
    typedef struct {
        int64_t x0, y0, cx, cy, x1, y1;
        int depth;
    } qseg_t;
    qseg_t stack[12];
    int sp = 0;

    stack[0].x0 = x0;
    stack[0].y0 = y0;
    stack[0].cx = cx;
    stack[0].cy = cy;
    stack[0].x1 = x1;
    stack[0].y1 = y1;
    stack[0].depth = 0;
    sp = 1;

    while (sp > 0) {
        qseg_t s = stack[--sp];
        int64_t dx = s.x0 - 2 * s.cx + s.x1;
        int64_t dy = s.y0 - 2 * s.cy + s.y1;
        if (dx < 0) {
            dx = -dx;
        }
        if (dy < 0) {
            dy = -dy;
        }

        if ((dx + dy) <= 128 || s.depth >= 8 || sp >= 10) {
            sol__ttf_push_edge(st, (int32_t)s.x0, (int32_t)s.y0, (int32_t)s.x1, (int32_t)s.y1);
        } else {
            int64_t q0x = (s.x0 + s.cx) >> 1;
            int64_t q0y = (s.y0 + s.cy) >> 1;
            int64_t q1x = (s.cx + s.x1) >> 1;
            int64_t q1y = (s.cy + s.y1) >> 1;
            int64_t mx = (q0x + q1x) >> 1;
            int64_t my = (q0y + q1y) >> 1;

            stack[sp].x0 = mx;
            stack[sp].y0 = my;
            stack[sp].cx = q1x;
            stack[sp].cy = q1y;
            stack[sp].x1 = s.x1;
            stack[sp].y1 = s.y1;
            stack[sp].depth = s.depth + 1;
            sp++;

            stack[sp].x0 = s.x0;
            stack[sp].y0 = s.y0;
            stack[sp].cx = q0x;
            stack[sp].cy = q0y;
            stack[sp].x1 = mx;
            stack[sp].y1 = my;
            stack[sp].depth = s.depth + 1;
            sp++;
        }
    }
}

SOL_PRIVATE void sol__ttf_cubic_edge(sol__ttf_state_t *st, int32_t x0, int32_t y0, int32_t c1x,
                                     int32_t c1y, int32_t c2x, int32_t c2y, int32_t x1,
                                     int32_t y1) {
    typedef struct {
        int64_t x0, y0, c1x, c1y, c2x, c2y, x1, y1;
        int depth;
    } cseg_t;
    cseg_t stack[12];
    int sp = 0;

    stack[0].x0 = x0;
    stack[0].y0 = y0;
    stack[0].c1x = c1x;
    stack[0].c1y = c1y;
    stack[0].c2x = c2x;
    stack[0].c2y = c2y;
    stack[0].x1 = x1;
    stack[0].y1 = y1;
    stack[0].depth = 0;
    sp = 1;

    while (sp > 0) {
        cseg_t s = stack[--sp];
        int64_t d1x = 3 * s.c1x - 2 * s.x0 - s.x1;
        int64_t d1y = 3 * s.c1y - 2 * s.y0 - s.y1;
        int64_t d2x = 3 * s.c2x - s.x0 - 2 * s.x1;
        int64_t d2y = 3 * s.c2y - s.y0 - 2 * s.y1;
        int64_t e1;
        int64_t e2;

        if (d1x < 0) {
            d1x = -d1x;
        }
        if (d1y < 0) {
            d1y = -d1y;
        }
        if (d2x < 0) {
            d2x = -d2x;
        }
        if (d2y < 0) {
            d2y = -d2y;
        }
        e1 = d1x + d1y;
        e2 = d2x + d2y;

        if (SOL_MAX(e1, e2) <= 192 || s.depth >= 8 || sp >= 10) {
            sol__ttf_push_edge(st, (int32_t)s.x0, (int32_t)s.y0, (int32_t)s.x1, (int32_t)s.y1);
        } else {
            int64_t x01 = (s.x0 + s.c1x) >> 1;
            int64_t y01 = (s.y0 + s.c1y) >> 1;
            int64_t x12 = (s.c1x + s.c2x) >> 1;
            int64_t y12 = (s.c1y + s.c2y) >> 1;
            int64_t x23 = (s.c2x + s.x1) >> 1;
            int64_t y23 = (s.c2y + s.y1) >> 1;
            int64_t x012 = (x01 + x12) >> 1;
            int64_t y012 = (y01 + y12) >> 1;
            int64_t x123 = (x12 + x23) >> 1;
            int64_t y123 = (y12 + y23) >> 1;
            int64_t mx = (x012 + x123) >> 1;
            int64_t my = (y012 + y123) >> 1;

            stack[sp].x0 = mx;
            stack[sp].y0 = my;
            stack[sp].c1x = x123;
            stack[sp].c1y = y123;
            stack[sp].c2x = x23;
            stack[sp].c2y = y23;
            stack[sp].x1 = s.x1;
            stack[sp].y1 = s.y1;
            stack[sp].depth = s.depth + 1;
            sp++;

            stack[sp].x0 = s.x0;
            stack[sp].y0 = s.y0;
            stack[sp].c1x = x01;
            stack[sp].c1y = y01;
            stack[sp].c2x = x012;
            stack[sp].c2y = y012;
            stack[sp].x1 = mx;
            stack[sp].y1 = my;
            stack[sp].depth = s.depth + 1;
            sp++;
        }
    }
}

/* ============================================================================
 * TrueType glyf Loader (Simple & Recursive Compound Glyphs)
 * ============================================================================ */

SOL_PRIVATE int32_t sol__ttf_scale_x(const sol__ttf_state_t *st, int32_t px_height,
                                     const int32_t xform[6], int32_t fx, int32_t fy) {
    /* xform in 16.16 fixed-point, font units -> screen 24.8 fp8 */
    int64_t tx = ((int64_t)xform[0] * (int64_t)fx + (int64_t)xform[1] * (int64_t)fy +
                  ((int64_t)xform[2] << 16)) >>
                 16;
    return (int32_t)((tx * (int64_t)px_height * 256) / (int64_t)st->units_per_em);
}

SOL_PRIVATE int32_t sol__ttf_scale_y(const sol__ttf_state_t *st, int32_t px_height,
                                     const int32_t xform[6], int32_t fx, int32_t fy) {
    int64_t ty = ((int64_t)xform[3] * (int64_t)fx + (int64_t)xform[4] * (int64_t)fy +
                  ((int64_t)xform[5] << 16)) >>
                 16;
    /* Negate Y for screen coordinates (Y grows down) */
    return (int32_t)((-ty * (int64_t)px_height * 256) / (int64_t)st->units_per_em);
}

SOL_PRIVATE bool sol__ttf_load_glyf(sol__ttf_state_t *st, uint16_t gid, int32_t px_height,
                                    const int32_t xform[6], int depth) {
    uint32_t off0;
    uint32_t off1;
    const uint8_t *g;
    size_t glen;
    int16_t n_contours;

    if (depth >= SOL__TTF_MAX_COMPOUND || gid >= st->num_glyphs) {
        return false;
    }

    if (st->loca_fmt == 0) {
        size_t lpos = (size_t)gid * 2u;
        if (lpos + 4u > st->loca_len) {
            return false;
        }
        off0 = (uint32_t)sol__ttf_u16(st->data + st->loca_off + lpos) * 2u;
        off1 = (uint32_t)sol__ttf_u16(st->data + st->loca_off + lpos + 2u) * 2u;
    } else {
        size_t lpos = (size_t)gid * 4u;
        if (lpos + 8u > st->loca_len) {
            return false;
        }
        off0 = sol__ttf_u32(st->data + st->loca_off + lpos);
        off1 = sol__ttf_u32(st->data + st->loca_off + lpos + 4u);
    }

    if (off0 == off1) {
        return true; /* Empty glyph (e.g., space) */
    }
    if (off0 > off1 || off1 > st->glyf_len || off1 - off0 < 10u) {
        return false;
    }

    g = st->data + st->glyf_off + off0;
    glen = (size_t)(off1 - off0);
    n_contours = sol__ttf_i16(g);

    if (n_contours > 0) {
        uint16_t nc = (uint16_t)n_contours;
        size_t pos = 10u;
        uint16_t last_pt;
        uint16_t n_pts;
        uint16_t instr_len;
        uint8_t flags_buf[2048];
        int16_t xs_buf[2048];
        int16_t ys_buf[2048];
        uint16_t i;

        if (pos + (size_t)nc * 2u + 2u > glen) {
            return false;
        }
        last_pt = sol__ttf_u16(g + pos + (size_t)(nc - 1u) * 2u);
        if (last_pt >= 2048u) {
            return false;
        }
        n_pts = (uint16_t)(last_pt + 1u);
        pos += (size_t)nc * 2u;
        instr_len = sol__ttf_u16(g + pos);
        pos += 2u;
        if (pos + (size_t)instr_len > glen) {
            return false;
        }
        pos += (size_t)instr_len;

        /* Unpack flags */
        i = 0u;
        while (i < n_pts) {
            uint8_t fl;
            if (pos >= glen) {
                return false;
            }
            fl = g[pos++];
            flags_buf[i++] = fl;
            if ((fl & 0x08u) != 0u) {
                uint8_t rep;
                uint8_t k;
                if (pos >= glen) {
                    return false;
                }
                rep = g[pos++];
                for (k = 0u; k < rep && i < n_pts; ++k) {
                    flags_buf[i++] = fl;
                }
            }
        }

        /* Unpack X coordinates */
        {
            int32_t cx = 0;
            for (i = 0u; i < n_pts; ++i) {
                uint8_t fl = flags_buf[i];
                if ((fl & 0x02u) != 0u) {
                    uint8_t dx;
                    if (pos >= glen) {
                        return false;
                    }
                    dx = g[pos++];
                    cx += ((fl & 0x10u) != 0u) ? (int32_t)dx : -(int32_t)dx;
                } else if ((fl & 0x10u) == 0u) {
                    if (pos + 2u > glen) {
                        return false;
                    }
                    cx += (int32_t)sol__ttf_i16(g + pos);
                    pos += 2u;
                }
                xs_buf[i] = (int16_t)cx;
            }
        }

        /* Unpack Y coordinates */
        {
            int32_t cy = 0;
            for (i = 0u; i < n_pts; ++i) {
                uint8_t fl = flags_buf[i];
                if ((fl & 0x04u) != 0u) {
                    uint8_t dy;
                    if (pos >= glen) {
                        return false;
                    }
                    dy = g[pos++];
                    cy += ((fl & 0x20u) != 0u) ? (int32_t)dy : -(int32_t)dy;
                } else if ((fl & 0x20u) == 0u) {
                    if (pos + 2u > glen) {
                        return false;
                    }
                    cy += (int32_t)sol__ttf_i16(g + pos);
                    pos += 2u;
                }
                ys_buf[i] = (int16_t)cy;
            }
        }

        /* Convert contours into quadratic / linear edges */
        {
            uint16_t start_pt = 0u;
            uint16_t c;

            for (c = 0u; c < nc; ++c) {
                uint16_t end_pt = sol__ttf_u16(g + 10u + (size_t)c * 2u);
                uint16_t count;
                int32_t sx;
                int32_t sy;
                int32_t cx = 0;
                int32_t cy = 0;
                bool has_off = false;
                uint16_t k;

                if (end_pt < start_pt || end_pt >= n_pts) {
                    return false;
                }
                count = (uint16_t)(end_pt - start_pt + 1u);
                if (count < 2u) {
                    start_pt = (uint16_t)(end_pt + 1u);
                    continue;
                }

                /* Determine initial on-curve point */
                {
                    uint16_t p0 = start_pt;
                    uint16_t plast = end_pt;
                    bool on0 = (flags_buf[p0] & 1u) != 0u;
                    bool on_last = (flags_buf[plast] & 1u) != 0u;
                    uint16_t start_k;

                    if (on0) {
                        sx = sol__ttf_scale_x(st, px_height, xform, xs_buf[p0], ys_buf[p0]);
                        sy = sol__ttf_scale_y(st, px_height, xform, xs_buf[p0], ys_buf[p0]);
                        start_k = 1u;
                    } else if (on_last) {
                        sx = sol__ttf_scale_x(st, px_height, xform, xs_buf[plast], ys_buf[plast]);
                        sy = sol__ttf_scale_y(st, px_height, xform, xs_buf[plast], ys_buf[plast]);
                        start_k = 0u;
                    } else {
                        int32_t mx = ((int32_t)xs_buf[p0] + (int32_t)xs_buf[plast]) >> 1;
                        int32_t my = ((int32_t)ys_buf[p0] + (int32_t)ys_buf[plast]) >> 1;
                        sx = sol__ttf_scale_x(st, px_height, xform, mx, my);
                        sy = sol__ttf_scale_y(st, px_height, xform, mx, my);
                        start_k = 0u;
                    }

                    {
                        int32_t cur_x = sx;
                        int32_t cur_y = sy;

                        for (k = start_k; k < count; ++k) {
                            uint16_t idx = (uint16_t)(start_pt + k);
                            int32_t px =
                                sol__ttf_scale_x(st, px_height, xform, xs_buf[idx], ys_buf[idx]);
                            int32_t py =
                                sol__ttf_scale_y(st, px_height, xform, xs_buf[idx], ys_buf[idx]);
                            bool on_c = (flags_buf[idx] & 1u) != 0u;

                            if (on_c) {
                                if (has_off) {
                                    sol__ttf_quad_edge(st, cur_x, cur_y, cx, cy, px, py);
                                    has_off = false;
                                } else {
                                    sol__ttf_push_edge(st, cur_x, cur_y, px, py);
                                }
                                cur_x = px;
                                cur_y = py;
                            } else {
                                if (has_off) {
                                    int32_t mx = (cx + px) >> 1;
                                    int32_t my = (cy + py) >> 1;
                                    sol__ttf_quad_edge(st, cur_x, cur_y, cx, cy, mx, my);
                                    cur_x = mx;
                                    cur_y = my;
                                }
                                cx = px;
                                cy = py;
                                has_off = true;
                            }
                        }

                        /* Close contour back to (sx, sy) */
                        if (has_off) {
                            sol__ttf_quad_edge(st, cur_x, cur_y, cx, cy, sx, sy);
                        } else {
                            sol__ttf_push_edge(st, cur_x, cur_y, sx, sy);
                        }
                    }
                }
                start_pt = (uint16_t)(end_pt + 1u);
            }
        }
        return true;
    }

    if (n_contours < 0) {
        size_t pos = 10u;
        uint16_t cflags;
        do {
            uint16_t comp_gid;
            int32_t arg1;
            int32_t arg2;
            int32_t cxform[6] = {SOL_FX16_ONE, 0, 0, 0, SOL_FX16_ONE, 0};

            if (pos + 4u > glen) {
                return false;
            }
            cflags = sol__ttf_u16(g + pos);
            comp_gid = sol__ttf_u16(g + pos + 2u);
            pos += 4u;

            if ((cflags & 0x0001u) != 0u) {
                if (pos + 4u > glen) {
                    return false;
                }
                arg1 = (int32_t)sol__ttf_i16(g + pos);
                arg2 = (int32_t)sol__ttf_i16(g + pos + 2u);
                pos += 4u;
            } else {
                if (pos + 2u > glen) {
                    return false;
                }
                arg1 = (int32_t)(int8_t)g[pos];
                arg2 = (int32_t)(int8_t)g[pos + 1u];
                pos += 2u;
            }

            if ((cflags & 0x0002u) != 0u) {
                cxform[2] = arg1;
                cxform[5] = arg2;
            }

            if ((cflags & 0x0008u) != 0u) {
                if (pos + 2u > glen) {
                    return false;
                }
                cxform[0] = (int32_t)sol__ttf_i16(g + pos) * 4;
                cxform[4] = cxform[0];
                pos += 2u;
            } else if ((cflags & 0x0040u) != 0u) {
                if (pos + 4u > glen) {
                    return false;
                }
                cxform[0] = (int32_t)sol__ttf_i16(g + pos) * 4;
                cxform[4] = (int32_t)sol__ttf_i16(g + pos + 2u) * 4;
                pos += 4u;
            } else if ((cflags & 0x0080u) != 0u) {
                if (pos + 8u > glen) {
                    return false;
                }
                cxform[0] = (int32_t)sol__ttf_i16(g + pos) * 4;
                cxform[3] = (int32_t)sol__ttf_i16(g + pos + 2u) * 4;
                cxform[1] = (int32_t)sol__ttf_i16(g + pos + 4u) * 4;
                cxform[4] = (int32_t)sol__ttf_i16(g + pos + 6u) * 4;
                pos += 8u;
            }

            /* Compose parent xform * cxform */
            {
                int32_t combined[6];
                combined[0] =
                    sol__fx16_mul(xform[0], cxform[0]) + sol__fx16_mul(xform[1], cxform[3]);
                combined[1] =
                    sol__fx16_mul(xform[0], cxform[1]) + sol__fx16_mul(xform[1], cxform[4]);
                combined[2] =
                    (int32_t)(((int64_t)xform[0] * cxform[2] + (int64_t)xform[1] * cxform[5]) >>
                              16) +
                    xform[2];
                combined[3] =
                    sol__fx16_mul(xform[3], cxform[0]) + sol__fx16_mul(xform[4], cxform[3]);
                combined[4] =
                    sol__fx16_mul(xform[3], cxform[1]) + sol__fx16_mul(xform[4], cxform[4]);
                combined[5] =
                    (int32_t)(((int64_t)xform[3] * cxform[2] + (int64_t)xform[4] * cxform[5]) >>
                              16) +
                    xform[5];

                if (!sol__ttf_load_glyf(st, comp_gid, px_height, combined, depth + 1)) {
                    return false;
                }
            }
        } while ((cflags & 0x0020u) != 0u);
    }

    return true;
}

/* ============================================================================
 * OpenType CFF Type 2 Charstring VM (Cubic Beziers -> Edge List)
 * ============================================================================ */

typedef struct sol__cff_vm {
    sol__ttf_state_t *st;
    int32_t px_height;
    int32_t stack[48];
    int sp;
    int32_t x;
    int32_t y;
    int32_t start_x;
    int32_t start_y;
    bool open_path;
    bool has_width;
    int n_stems;
    int32_t adv_units;
} sol__cff_vm_t;

SOL_PRIVATE int32_t sol__cff_sx(const sol__cff_vm_t *vm, int32_t fx) {
    return (int32_t)(((int64_t)fx * (int64_t)vm->px_height * 256) / (int64_t)vm->st->units_per_em);
}

SOL_PRIVATE int32_t sol__cff_sy(const sol__cff_vm_t *vm, int32_t fy) {
    return (int32_t)((-(int64_t)fy * (int64_t)vm->px_height * 256) / (int64_t)vm->st->units_per_em);
}

SOL_PRIVATE void sol__cff_close_contour(sol__cff_vm_t *vm) {
    if (vm->open_path) {
        sol__ttf_push_edge(vm->st, sol__cff_sx(vm, vm->x), sol__cff_sy(vm, vm->y),
                           sol__cff_sx(vm, vm->start_x), sol__cff_sy(vm, vm->start_y));
        vm->open_path = false;
    }
}

SOL_PRIVATE void sol__cff_line(sol__cff_vm_t *vm, int32_t dx, int32_t dy) {
    int32_t nx = vm->x + dx;
    int32_t ny = vm->y + dy;
    sol__ttf_push_edge(vm->st, sol__cff_sx(vm, vm->x), sol__cff_sy(vm, vm->y), sol__cff_sx(vm, nx),
                       sol__cff_sy(vm, ny));
    vm->x = nx;
    vm->y = ny;
}

SOL_PRIVATE void sol__cff_curve(sol__cff_vm_t *vm, int32_t dx1, int32_t dy1, int32_t dx2,
                                int32_t dy2, int32_t dx3, int32_t dy3) {
    int32_t c1x = vm->x + dx1;
    int32_t c1y = vm->y + dy1;
    int32_t c2x = c1x + dx2;
    int32_t c2y = c1y + dy2;
    int32_t nx = c2x + dx3;
    int32_t ny = c2y + dy3;

    sol__ttf_cubic_edge(vm->st, sol__cff_sx(vm, vm->x), sol__cff_sy(vm, vm->y),
                        sol__cff_sx(vm, c1x), sol__cff_sy(vm, c1y), sol__cff_sx(vm, c2x),
                        sol__cff_sy(vm, c2y), sol__cff_sx(vm, nx), sol__cff_sy(vm, ny));
    vm->x = nx;
    vm->y = ny;
}

SOL_PRIVATE int sol__cff_clear_width(sol__cff_vm_t *vm, int expected_odd) {
    if (!vm->has_width && (vm->sp & 1) == expected_odd) {
        vm->adv_units = vm->st->cff_nominal_w + vm->stack[0];
        vm->has_width = true;
        return 1;
    }
    vm->has_width = true;
    return 0;
}

SOL_PRIVATE bool sol__cff_exec(sol__cff_vm_t *vm, size_t off, size_t len, int depth) {
    const uint8_t *cs = vm->st->data;
    size_t pos = off;
    size_t end = off + len;

    if (depth >= SOL__TTF_MAX_SUBR || end > vm->st->cff_end) {
        return false;
    }

    while (pos < end) {
        uint8_t b0 = cs[pos++];
        if (b0 >= 32u && b0 <= 246u) {
            if (vm->sp < 48) {
                vm->stack[vm->sp++] = (int32_t)b0 - 139;
            }
            continue;
        }
        if (b0 >= 247u && b0 <= 250u) {
            if (pos >= end) {
                return false;
            }
            if (vm->sp < 48) {
                vm->stack[vm->sp++] = ((int32_t)(b0 - 247u) * 256) + (int32_t)cs[pos] + 108;
            }
            pos++;
            continue;
        }
        if (b0 >= 251u && b0 <= 254u) {
            if (pos >= end) {
                return false;
            }
            if (vm->sp < 48) {
                vm->stack[vm->sp++] = -((int32_t)(b0 - 251u) * 256) - (int32_t)cs[pos] - 108;
            }
            pos++;
            continue;
        }
        if (b0 == 28u) {
            if (pos + 2u > end) {
                return false;
            }
            if (vm->sp < 48) {
                vm->stack[vm->sp++] = (int32_t)sol__ttf_i16(cs + pos);
            }
            pos += 2u;
            continue;
        }
        if (b0 == 255u) {
            if (pos + 4u > end) {
                return false;
            }
            if (vm->sp < 48) {
                /* 16.16 fixed -> rounded integer font units */
                vm->stack[vm->sp++] = (int32_t)sol__ttf_u32(cs + pos) >> 16;
            }
            pos += 4u;
            continue;
        }

        /* Operators */
        switch (b0) {
        case 1u:  /* hstem */
        case 3u:  /* vstem */
        case 18u: /* hstemhm */
        case 23u: /* vstemhm */ {
            int s_idx = sol__cff_clear_width(vm, 1);
            vm->n_stems += (vm->sp - s_idx) / 2;
            vm->sp = 0;
            break;
        }
        case 19u: /* hintmask */
        case 20u: /* cntrmask */ {
            int s_idx = sol__cff_clear_width(vm, 1);
            int mask_bytes;
            vm->n_stems += (vm->sp - s_idx) / 2;
            vm->sp = 0;
            mask_bytes = (vm->n_stems + 7) / 8;
            if (pos + (size_t)mask_bytes > end) {
                return false;
            }
            pos += (size_t)mask_bytes;
            break;
        }
        case 21u: /* rmoveto */ {
            int s = sol__cff_clear_width(vm, 1);
            if (vm->sp - s < 2) {
                return false;
            }
            sol__cff_close_contour(vm);
            vm->x += vm->stack[s];
            vm->y += vm->stack[s + 1];
            vm->start_x = vm->x;
            vm->start_y = vm->y;
            vm->open_path = true;
            vm->sp = 0;
            break;
        }
        case 22u: /* hmoveto */ {
            int s = sol__cff_clear_width(vm, 0);
            if (vm->sp - s < 1) {
                return false;
            }
            sol__cff_close_contour(vm);
            vm->x += vm->stack[s];
            vm->start_x = vm->x;
            vm->start_y = vm->y;
            vm->open_path = true;
            vm->sp = 0;
            break;
        }
        case 4u: /* vmoveto */ {
            int s = sol__cff_clear_width(vm, 0);
            if (vm->sp - s < 1) {
                return false;
            }
            sol__cff_close_contour(vm);
            vm->y += vm->stack[s];
            vm->start_x = vm->x;
            vm->start_y = vm->y;
            vm->open_path = true;
            vm->sp = 0;
            break;
        }
        case 5u: /* rlineto */ {
            int i;
            for (i = 0; i + 1 < vm->sp; i += 2) {
                sol__cff_line(vm, vm->stack[i], vm->stack[i + 1]);
            }
            vm->sp = 0;
            break;
        }
        case 6u: /* hlineto */ {
            int i;
            for (i = 0; i < vm->sp; ++i) {
                if ((i & 1) == 0) {
                    sol__cff_line(vm, vm->stack[i], 0);
                } else {
                    sol__cff_line(vm, 0, vm->stack[i]);
                }
            }
            vm->sp = 0;
            break;
        }
        case 7u: /* vlineto */ {
            int i;
            for (i = 0; i < vm->sp; ++i) {
                if ((i & 1) == 0) {
                    sol__cff_line(vm, 0, vm->stack[i]);
                } else {
                    sol__cff_line(vm, vm->stack[i], 0);
                }
            }
            vm->sp = 0;
            break;
        }
        case 8u: /* rrcurveto */ {
            int i;
            for (i = 0; i + 5 < vm->sp; i += 6) {
                sol__cff_curve(vm, vm->stack[i], vm->stack[i + 1], vm->stack[i + 2],
                               vm->stack[i + 3], vm->stack[i + 4], vm->stack[i + 5]);
            }
            vm->sp = 0;
            break;
        }
        case 27u: /* hhcurveto */ {
            int i = 0;
            int32_t dy1 = 0;
            if ((vm->sp & 1) != 0 && vm->sp >= 5) {
                dy1 = vm->stack[i++];
            }
            for (; i + 3 < vm->sp; i += 4) {
                sol__cff_curve(vm, vm->stack[i], dy1, vm->stack[i + 1], vm->stack[i + 2],
                               vm->stack[i + 3], 0);
                dy1 = 0;
            }
            vm->sp = 0;
            break;
        }
        case 26u: /* vvcurveto */ {
            int i = 0;
            int32_t dx1 = 0;
            if ((vm->sp & 1) != 0 && vm->sp >= 5) {
                dx1 = vm->stack[i++];
            }
            for (; i + 3 < vm->sp; i += 4) {
                sol__cff_curve(vm, dx1, vm->stack[i], vm->stack[i + 1], vm->stack[i + 2], 0,
                               vm->stack[i + 3]);
                dx1 = 0;
            }
            vm->sp = 0;
            break;
        }
        case 30u: /* vhcurveto */ {
            int i = 0;
            bool vert = true;
            while (i + 3 < vm->sp) {
                int32_t last = (i + 5 == vm->sp) ? vm->stack[i + 4] : 0;
                if (vert) {
                    sol__cff_curve(vm, 0, vm->stack[i], vm->stack[i + 1], vm->stack[i + 2],
                                   vm->stack[i + 3], last);
                } else {
                    sol__cff_curve(vm, vm->stack[i], 0, vm->stack[i + 1], vm->stack[i + 2], last,
                                   vm->stack[i + 3]);
                }
                i += 4 + ((i + 5 == vm->sp) ? 1 : 0);
                vert = !vert;
            }
            vm->sp = 0;
            break;
        }
        case 31u: /* hvcurveto */ {
            int i = 0;
            bool horiz = true;
            while (i + 3 < vm->sp) {
                int32_t last = (i + 5 == vm->sp) ? vm->stack[i + 4] : 0;
                if (horiz) {
                    sol__cff_curve(vm, vm->stack[i], 0, vm->stack[i + 1], vm->stack[i + 2], last,
                                   vm->stack[i + 3]);
                } else {
                    sol__cff_curve(vm, 0, vm->stack[i], vm->stack[i + 1], vm->stack[i + 2],
                                   vm->stack[i + 3], last);
                }
                i += 4 + ((i + 5 == vm->sp) ? 1 : 0);
                horiz = !horiz;
            }
            vm->sp = 0;
            break;
        }
        case 24u: /* rcurveline */ {
            int i;
            for (i = 0; i + 7 < vm->sp; i += 6) {
                sol__cff_curve(vm, vm->stack[i], vm->stack[i + 1], vm->stack[i + 2],
                               vm->stack[i + 3], vm->stack[i + 4], vm->stack[i + 5]);
            }
            if (i + 1 < vm->sp) {
                sol__cff_line(vm, vm->stack[i], vm->stack[i + 1]);
            }
            vm->sp = 0;
            break;
        }
        case 25u: /* rlinecurve */ {
            int i;
            for (i = 0; i + 7 < vm->sp; i += 2) {
                sol__cff_line(vm, vm->stack[i], vm->stack[i + 1]);
            }
            if (i + 5 < vm->sp) {
                sol__cff_curve(vm, vm->stack[i], vm->stack[i + 1], vm->stack[i + 2],
                               vm->stack[i + 3], vm->stack[i + 4], vm->stack[i + 5]);
            }
            vm->sp = 0;
            break;
        }
        case 10u: /* callsubr */
        case 29u: /* callgsubr */ {
            const sol__ttf_cff_index_t *sub_idx =
                (b0 == 10u) ? &vm->st->cff_lsubrs : &vm->st->cff_gsubrs;
            int32_t bias;
            int32_t sub_num;
            size_t sub_off = 0u;
            size_t sub_len = 0u;

            if (vm->sp < 1 || sub_idx->count == 0u) {
                return false;
            }
            bias = (sub_idx->count < 1240u) ? 107 : ((sub_idx->count < 33900u) ? 1131 : 32768);
            sub_num = vm->stack[--vm->sp] + bias;
            if (sub_num < 0 ||
                !sol__cff_index_get(cs, sub_idx, (size_t)sub_num, &sub_off, &sub_len)) {
                return false;
            }
            if (!sol__cff_exec(vm, sub_off, sub_len, depth + 1)) {
                return false;
            }
            break;
        }
        case 11u: /* return */
            return true;
        case 14u: /* endchar */
            if (!vm->has_width && vm->sp >= 1) {
                vm->adv_units = vm->st->cff_nominal_w + vm->stack[0];
                vm->has_width = true;
            }
            sol__cff_close_contour(vm);
            return true;
        case 12u: /* Escape 2-byte op */ {
            uint8_t esc;
            if (pos >= end) {
                return false;
            }
            esc = cs[pos++];
            if (esc == 35u && vm->sp >= 12) { /* flex */
                sol__cff_curve(vm, vm->stack[0], vm->stack[1], vm->stack[2], vm->stack[3],
                               vm->stack[4], vm->stack[5]);
                sol__cff_curve(vm, vm->stack[6], vm->stack[7], vm->stack[8], vm->stack[9],
                               vm->stack[10], vm->stack[11]);
            } else if (esc == 34u && vm->sp >= 7) { /* hflex */
                sol__cff_curve(vm, vm->stack[0], 0, vm->stack[1], vm->stack[2], vm->stack[3], 0);
                sol__cff_curve(vm, vm->stack[4], 0, vm->stack[5], -vm->stack[2], vm->stack[6], 0);
            }
            vm->sp = 0;
            break;
        }
        default:
            vm->sp = 0;
            break;
        }
    }
    sol__cff_close_contour(vm);
    return true;
}

/* ============================================================================
 * Pure-Integer Analytical Scanline Rasterizer (256-Level Grayscale AA)
 * ============================================================================ */

SOL_PRIVATE void sol__ttf_rasterize(sol__ttf_state_t *st, uint8_t *dst, int32_t bmp_x,
                                    int32_t bmp_y, int32_t bmp_w, int32_t bmp_h) {
    int32_t y;

    SOL_MEMSET(dst, 0, (size_t)bmp_w * (size_t)bmp_h);

    for (y = 0; y < bmp_h; ++y) {
        int32_t y_top = (bmp_y + y) * 256;
        int32_t y_bot = y_top + 256;
        size_t e;
        int32_t cur_cover = 0;
        int32_t px;

        SOL_MEMSET(st->area_row, 0, (size_t)(bmp_w + 1) * sizeof(int32_t));
        SOL_MEMSET(st->cover_row, 0, (size_t)(bmp_w + 1) * sizeof(int32_t));

        for (e = 0u; e < st->edge_count; ++e) {
            int64_t x0 = st->edges[e].x0_fp8;
            int64_t y0 = st->edges[e].y0_fp8;
            int64_t x1 = st->edges[e].x1_fp8;
            int64_t y1 = st->edges[e].y1_fp8;
            int32_t dir = 1;
            int64_t sy0;
            int64_t sy1;
            int64_t sx0;
            int64_t sx1;

            if (y0 == y1) {
                continue;
            }
            if (y0 > y1) {
                int64_t tx = x0;
                int64_t ty = y0;
                x0 = x1;
                y0 = y1;
                x1 = tx;
                y1 = ty;
                dir = -1;
            }
            if (y1 <= y_top || y0 >= y_bot) {
                continue;
            }

            /* Clip edge vertically to [y_top, y_bot] */
            sy0 = y0;
            sy1 = y1;
            sx0 = x0;
            sx1 = x1;
            if (sy0 < y_top) {
                sx0 = x0 + ((x1 - x0) * (y_top - y0)) / (y1 - y0);
                sy0 = y_top;
            }
            if (sy1 > y_bot) {
                sx1 = x0 + ((x1 - x0) * (y_bot - y0)) / (y1 - y0);
                sy1 = y_bot;
            }
            if (sy0 == sy1) {
                continue;
            }

            /* Convert X relative to bitmap left edge */
            sx0 -= (int64_t)bmp_x * 256;
            sx1 -= (int64_t)bmp_x * 256;

            {
                int32_t col0 = (sx0 >= 0) ? (int32_t)(sx0 >> 8) : -1;
                int32_t col1 = (sx1 >= 0) ? (int32_t)(sx1 >> 8) : -1;
                int64_t total_dy = (sy1 - sy0) * dir;

                if (col0 == col1) {
                    int32_t col = (col0 < 0) ? 0 : ((col0 >= bmp_w) ? (bmp_w - 1) : col0);
                    int64_t xl0 = sx0 - (int64_t)col * 256;
                    int64_t xl1 = sx1 - (int64_t)col * 256;
                    if (col0 < 0) {
                        xl0 = 0;
                        xl1 = 0;
                    } else if (col0 >= bmp_w) {
                        xl0 = 256;
                        xl1 = 256;
                    }
                    st->cover_row[col] += (int32_t)total_dy;
                    st->area_row[col] += (int32_t)(total_dy * (xl0 + xl1));
                } else {
                    int64_t dx_total = sx1 - sx0;
                    int64_t dy_total = sy1 - sy0;
                    int32_t step = (sx1 > sx0) ? 1 : -1;
                    int64_t cur_x = sx0;
                    int64_t cur_y = sy0;
                    int32_t col = col0;

                    for (;;) {
                        int32_t next_col = col;
                        int64_t next_x;
                        int64_t next_y;
                        bool done = (col == col1);

                        if (done) {
                            next_x = sx1;
                            next_y = sy1;
                        } else {
                            next_col = col + step;
                            next_x = (step > 0) ? ((int64_t)(col + 1) * 256) : ((int64_t)col * 256);
                            next_y = (dx_total != 0)
                                         ? (sy0 + (dy_total * (next_x - sx0)) / dx_total)
                                         : sy1;
                        }

                        {
                            int32_t cc = (col < 0) ? 0 : ((col >= bmp_w) ? (bmp_w - 1) : col);
                            int64_t dy_seg = (next_y - cur_y) * dir;
                            int64_t xl0 = cur_x - (int64_t)cc * 256;
                            int64_t xl1 = next_x - (int64_t)cc * 256;
                            if (col < 0) {
                                xl0 = 0;
                                xl1 = 0;
                            } else if (col >= bmp_w) {
                                xl0 = 256;
                                xl1 = 256;
                            }
                            st->cover_row[cc] += (int32_t)dy_seg;
                            st->area_row[cc] += (int32_t)(dy_seg * (xl0 + xl1));
                        }

                        if (done) {
                            break;
                        }
                        cur_x = next_x;
                        cur_y = next_y;
                        col = next_col;
                    }
                }
            }
        }

        for (px = 0; px < bmp_w; ++px) {
            int32_t val;
            int32_t aval;
            uint32_t cov;

            cur_cover += st->cover_row[px];
            val = cur_cover * 512 - st->area_row[px];
            aval = (val < 0) ? -val : val;
            cov = (uint32_t)(((int64_t)aval * 255 + 65536) >> 17);
            dst[(size_t)y * (size_t)bmp_w + (size_t)px] = (cov > 255u) ? 255u : (uint8_t)cov;
        }
    }
}

/* ============================================================================
 * Public / Internal TTF API & Atlas Cache
 * ============================================================================ */

SOL_PRIVATE void sol__ttf_free_state(sol__ttf_state_t *st) {
    if (st == NULL) {
        return;
    }
    if (st->owns_memory) {
        SOL_FREE(st->owned_data);
        SOL_FREE(st->atlas);
        SOL_FREE(st->fallback_bmp);
        SOL_FREE(st->edges);
        SOL_FREE(st->area_row);
        SOL_FREE(st->cover_row);
        SOL_FREE(st);
    }
}

void sol__ttf_destroy(sol_font_t *font) {
    if (font == NULL || font->ttf_state == NULL) {
        return;
    }
    sol__ttf_free_state((sol__ttf_state_t *)font->ttf_state);
    font->ttf_state = NULL;
}

sol_status_t sol__ttf_set_size(sol_font_t *font, int32_t px_height) {
    const sol__ttf_state_t *st;
    if (font == NULL || font->ttf_state == NULL || px_height <= 0 ||
        px_height > SOL__TTF_MAX_GLYPH_DIM) {
        return SOL_ERR_INVALID_ARG;
    }
    st = (const sol__ttf_state_t *)font->ttf_state;
    font->pixel_height = px_height;
    font->ascent = (int32_t)(((int64_t)st->ascent * (int64_t)px_height + st->units_per_em / 2) /
                             (int64_t)st->units_per_em);
    font->descent =
        (int32_t)(((int64_t)(-st->descent) * (int64_t)px_height + st->units_per_em / 2) /
                  (int64_t)st->units_per_em);
    font->line_gap =
        (int32_t)(((int64_t)st->line_gap * (int64_t)px_height) / (int64_t)st->units_per_em);
    font->cell_h = px_height;
    return SOL_OK;
}

sol_status_t sol_font_set_size(sol_font_t *font, int32_t px_height) {
    if (font == NULL || px_height <= 0) {
        return SOL_ERR_INVALID_ARG;
    }
    if (font->kind == SOL_FONT_TTF) {
        return sol__ttf_set_size(font, px_height);
    }
    font->pixel_height = px_height;
    return SOL_OK;
}

int32_t sol_font_get_kerning(const sol_font_t *font, uint32_t cp_left, uint32_t cp_right,
                             int32_t px_height) {
    if (font == NULL || font->kind != SOL_FONT_TTF) {
        return 0;
    }
    return sol__ttf_get_kerning(font, cp_left, cp_right,
                                (px_height > 0) ? px_height : font->pixel_height);
}

SOL_PRIVATE bool sol__ttf_alloc_in_atlas(sol__ttf_state_t *st, int32_t w, int32_t h, int32_t *ax,
                                         int32_t *ay) {
    int32_t pw = w + 1;
    int32_t ph = h + 1;

    if (pw > SOL__TTF_ATLAS_W || ph > SOL__TTF_ATLAS_H) {
        return false;
    }

    if (st->shelf_x + pw > SOL__TTF_ATLAS_W) {
        st->shelf_x = 0;
        st->shelf_y += st->shelf_h;
        st->shelf_h = 0;
    }
    if (st->shelf_y + ph > SOL__TTF_ATLAS_H) {
        /* Evict atlas cleanly (generational reset) */
        size_t i;
        st->shelf_x = 0;
        st->shelf_y = 0;
        st->shelf_h = 0;
        for (i = 0u; i < SOL__TTF_CACHE_SLOTS; ++i) {
            if (!st->slots[i].standalone) {
                st->slots[i].valid = false;
            }
        }
    }

    *ax = st->shelf_x;
    *ay = st->shelf_y;
    st->shelf_x += pw;
    if (ph > st->shelf_h) {
        st->shelf_h = ph;
    }
    st->atlas_version++;
    return true;
}

SOL_PRIVATE bool sol__ttf_lookup_glyph_unlocked(void *ttf_state, uint32_t codepoint,
                                                int32_t px_height, sol_glyph_bitmap_t *out_glyph) {
    sol__ttf_state_t *st = (sol__ttf_state_t *)ttf_state;
    uint16_t gid;
    size_t i;
    size_t lru_idx = 0u;
    uint32_t oldest_clk = UINT32_MAX;

    if (st == NULL || out_glyph == NULL || px_height <= 0 || px_height > SOL__TTF_MAX_GLYPH_DIM) {
        return false;
    }

    st->use_clock++;

    /* 1. Check LRU atlas cache */
    for (i = 0u; i < SOL__TTF_CACHE_SLOTS; ++i) {
        sol__ttf_cache_slot_t *s = &st->slots[i];
        if (s->valid && s->codepoint == codepoint && s->px_height == px_height) {
            s->last_used = st->use_clock;
            out_glyph->width = s->width;
            out_glyph->height = s->height;
            out_glyph->bearing_x = s->bearing_x;
            out_glyph->bearing_y = s->bearing_y;
            out_glyph->advance = s->advance;
            out_glyph->is_1bpp = false;
            out_glyph->lsb_first = false;
            if (s->width == 0 || s->height == 0) {
                out_glyph->pitch = 0;
                out_glyph->pixels = NULL;
            } else if (s->standalone) {
                out_glyph->pitch = s->width;
                out_glyph->pixels = st->fallback_bmp;
            } else {
                out_glyph->pitch = SOL__TTF_ATLAS_W;
                out_glyph->pixels =
                    st->atlas + (size_t)s->atlas_y * (size_t)SOL__TTF_ATLAS_W + (size_t)s->atlas_x;
            }
            return true;
        }
        if (!s->valid) {
            lru_idx = i;
            oldest_clk = 0u;
        } else if (s->last_used < oldest_clk) {
            oldest_clk = s->last_used;
            lru_idx = i;
        }
    }

    /* 2. Lookup glyph ID in cmap */
    gid = sol__ttf_cmap_lookup(st, codepoint);
    if (gid == 0u && codepoint != 0u) {
        return false; /* Let fallback chain handle missing codepoints! */
    }
    if (gid >= st->num_glyphs) {
        return false;
    }

    /* 3. Flatten vector outline into edge list */
    st->edge_count = 0u;
    {
        uint16_t raw_adv = 0u;
        int16_t raw_lsb = 0;
        int32_t adv_px;

        sol__ttf_get_hmetrics(st, gid, &raw_adv, &raw_lsb);
        adv_px = (int32_t)(((int64_t)raw_adv * (int64_t)px_height + st->units_per_em / 2) /
                           (int64_t)st->units_per_em);

        if (st->is_cff) {
            size_t cs_off = 0u;
            size_t cs_len = 0u;
            sol__cff_vm_t vm;

            if (!sol__cff_index_get(st->data, &st->cff_charstrings, (size_t)gid, &cs_off,
                                    &cs_len)) {

                return false;
            }
            SOL_MEMSET(&vm, 0, sizeof(vm));
            vm.st = st;
            vm.px_height = px_height;
            vm.adv_units = st->cff_default_w;
            if (!sol__cff_exec(&vm, cs_off, cs_len, 0)) {

                return false;
            }
            if (st->hmtx_off == 0u && vm.adv_units > 0) {
                adv_px =
                    (int32_t)(((int64_t)vm.adv_units * (int64_t)px_height + st->units_per_em / 2) /
                              (int64_t)st->units_per_em);
            }
        } else {
            static const int32_t k_ident[6] = {SOL_FX16_ONE, 0, 0, 0, SOL_FX16_ONE, 0};
            if (!sol__ttf_load_glyf(st, gid, px_height, k_ident, 0)) {

                return false;
            }
        }

        /* Empty glyph (whitespace) */
        if (st->edge_count == 0u) {
            sol__ttf_cache_slot_t *s = &st->slots[lru_idx];
            s->valid = true;
            s->codepoint = codepoint;
            s->px_height = px_height;
            s->width = 0;
            s->height = 0;
            s->bearing_x = 0;
            s->bearing_y = 0;
            s->advance = adv_px;
            s->standalone = false;
            s->last_used = st->use_clock;

            out_glyph->width = 0;
            out_glyph->height = 0;
            out_glyph->bearing_x = 0;
            out_glyph->bearing_y = 0;
            out_glyph->advance = adv_px;
            out_glyph->pitch = 0;
            out_glyph->pixels = NULL;
            out_glyph->is_1bpp = false;
            out_glyph->lsb_first = false;

            return true;
        }

        /* 4. Compute exact pixel bounding box */
        {
            int64_t min_x = st->edges[0].x0_fp8;
            int64_t min_y = st->edges[0].y0_fp8;
            int64_t max_x = min_x;
            int64_t max_y = min_y;
            size_t e;
            int32_t bx;
            int32_t by;
            int32_t bw;
            int32_t bh;

            for (e = 0u; e < st->edge_count; ++e) {
                int64_t x0 = st->edges[e].x0_fp8;
                int64_t y0 = st->edges[e].y0_fp8;
                int64_t x1 = st->edges[e].x1_fp8;
                int64_t y1 = st->edges[e].y1_fp8;
                min_x = SOL_MIN(min_x, SOL_MIN(x0, x1));
                min_y = SOL_MIN(min_y, SOL_MIN(y0, y1));
                max_x = SOL_MAX(max_x, SOL_MAX(x0, x1));
                max_y = SOL_MAX(max_y, SOL_MAX(y0, y1));
            }

            bx = (int32_t)(((min_x >= 0) ? (min_x >> 8) : -(((-min_x) + 255) >> 8)) - 1);
            by = (int32_t)(((min_y >= 0) ? (min_y >> 8) : -(((-min_y) + 255) >> 8)) - 1);
            bw =
                (int32_t)((((max_x + 255) >= 0) ? ((max_x + 255) >> 8) : -(((-max_x) + 255) >> 8)) -
                          bx + 1);
            bh =
                (int32_t)((((max_y + 255) >= 0) ? ((max_y + 255) >> 8) : -(((-max_y) + 255) >> 8)) -
                          by + 1);

            if (bw <= 0 || bh <= 0 || bw > SOL__TTF_MAX_GLYPH_DIM || bh > SOL__TTF_MAX_GLYPH_DIM) {

                return false;
            }
            if ((size_t)(bw + 1) > st->row_cap) {

                return false;
            }

            {
                int32_t ax = 0;
                int32_t ay = 0;
                bool in_atlas = sol__ttf_alloc_in_atlas(st, bw, bh, &ax, &ay);
                sol__ttf_cache_slot_t *s = &st->slots[lru_idx];

                /* Rasterize into scratch fallback_bmp first, then copy to atlas if fits */
                if ((size_t)bw * (size_t)bh > st->fallback_cap) {

                    return false;
                }
                sol__ttf_rasterize(st, st->fallback_bmp, bx, by, bw, bh);

                s->valid = true;
                s->codepoint = codepoint;
                s->px_height = px_height;
                s->width = bw;
                s->height = bh;
                s->bearing_x = bx;
                s->bearing_y = -by;
                s->advance = adv_px;
                s->last_used = st->use_clock;

                if (in_atlas) {
                    int32_t row;
                    for (row = 0; row < bh; ++row) {
                        SOL_MEMCPY(st->atlas + (size_t)(ay + row) * (size_t)SOL__TTF_ATLAS_W +
                                       (size_t)ax,
                                   st->fallback_bmp + (size_t)row * (size_t)bw, (size_t)bw);
                    }
                    st->atlas_version++;
                    s->atlas_x = ax;
                    s->atlas_y = ay;
                    s->standalone = false;
                    out_glyph->pitch = SOL__TTF_ATLAS_W;
                    out_glyph->pixels =
                        st->atlas + (size_t)ay * (size_t)SOL__TTF_ATLAS_W + (size_t)ax;
                } else {
                    /* Huge glyph (> atlas): invalidate other standalone slots and serve directly */
                    for (i = 0u; i < SOL__TTF_CACHE_SLOTS; ++i) {
                        if (st->slots[i].standalone && i != lru_idx) {
                            st->slots[i].valid = false;
                        }
                    }
                    s->standalone = true;
                    out_glyph->pitch = bw;
                    out_glyph->pixels = st->fallback_bmp;
                }
                out_glyph->width = bw;
                out_glyph->height = bh;
                out_glyph->bearing_x = bx;
                out_glyph->bearing_y = -by;
                out_glyph->advance = adv_px;
                out_glyph->is_1bpp = false;
                out_glyph->lsb_first = false;

                return true;
            }
        }
    }
}

bool sol__ttf_lookup_glyph(void *ttf_state, uint32_t codepoint, int32_t px_height,
                           sol_glyph_bitmap_t *out_glyph) {
    bool ok;
    sol__ttf_lock();
    ok = sol__ttf_lookup_glyph_unlocked(ttf_state, codepoint, px_height, out_glyph);
    sol__ttf_unlock();
    return ok;
}

sol_status_t sol_font_load_ttf_mem(sol_font_t *font, const uint8_t *data, size_t size,
                                   int32_t default_px_height, sol_arena_t *arena) {
    size_t entry_mark;
    size_t sfnt_off = 0u;
    uint32_t ver;
    uint16_t n_tables;
    uint16_t t;
    size_t head_off = 0u;
    size_t head_len = 0u;
    size_t hhea_off = 0u;
    size_t hhea_len = 0u;
    size_t maxp_off = 0u;
    size_t maxp_len = 0u;
    size_t cmap_off = 0u;
    size_t cmap_len = 0u;
    size_t cff_off = 0u;
    size_t cff_len = 0u;
    sol__ttf_state_t *st;

    if (font == NULL || data == NULL || size < 12u || default_px_height <= 0 ||
        default_px_height > SOL__TTF_MAX_GLYPH_DIM) {
        return SOL_ERR_INVALID_ARG;
    }
    SOL_MEMSET(font, 0, sizeof(*font));
    entry_mark = (arena != NULL) ? sol_arena_mark(arena) : 0u;

    /* Support TrueType Collection (.ttc) index 0 cleanly */
    ver = sol__ttf_u32(data);
    if (ver == 0x74746366u) { /* 'ttcf' */
        if (size < 16u || sol__ttf_u32(data + 8u) == 0u) {
            return SOL_ERR_INVALID_ARG;
        }
        sfnt_off = (size_t)sol__ttf_u32(data + 12u);
        if (sfnt_off + 12u > size) {
            return SOL_ERR_INVALID_ARG;
        }
        ver = sol__ttf_u32(data + sfnt_off);
    }

    if (ver != 0x00010000u && ver != 0x74727565u && ver != 0x4F54544Fu) {
        return SOL_ERR_INVALID_ARG;
    }

    n_tables = sol__ttf_u16(data + sfnt_off + 4u);
    if (n_tables == 0u || (size_t)n_tables * 16u > size - sfnt_off - 12u) {
        return SOL_ERR_INVALID_ARG;
    }

    st = (sol__ttf_state_t *)sol__tmp_alloc(sizeof(sol__ttf_state_t), arena);
    if (st == NULL) {
        return SOL_ERR_OUT_OF_BOUNDS;
    }
    SOL_MEMSET(st, 0, sizeof(*st));
    st->arena = arena;
    st->owns_memory = (arena == NULL);
    st->size = size;

    st->owned_data = (uint8_t *)sol__tmp_alloc(size, arena);
    st->atlas =
        (uint8_t *)sol__tmp_alloc((size_t)SOL__TTF_ATLAS_W * (size_t)SOL__TTF_ATLAS_H, arena);
    st->fallback_cap = (size_t)SOL__TTF_MAX_GLYPH_DIM * (size_t)SOL__TTF_MAX_GLYPH_DIM;
    st->fallback_bmp = (uint8_t *)sol__tmp_alloc(st->fallback_cap, arena);
    st->edges =
        (sol__ttf_edge_t *)sol__tmp_alloc(SOL__TTF_MAX_EDGES * sizeof(sol__ttf_edge_t), arena);
    st->row_cap = (size_t)SOL__TTF_MAX_GLYPH_DIM + 2u;
    st->area_row = (int32_t *)sol__tmp_alloc(st->row_cap * sizeof(int32_t), arena);
    st->cover_row = (int32_t *)sol__tmp_alloc(st->row_cap * sizeof(int32_t), arena);

    if (st->owned_data == NULL || st->atlas == NULL || st->fallback_bmp == NULL ||
        st->edges == NULL || st->area_row == NULL || st->cover_row == NULL) {
        goto fail;
    }
    SOL_MEMCPY(st->owned_data, data, size);
    st->data = st->owned_data;
    SOL_MEMSET(st->atlas, 0, (size_t)SOL__TTF_ATLAS_W * (size_t)SOL__TTF_ATLAS_H);
    st->atlas_version = 1u;
    for (t = 0u; t < n_tables; ++t) {
        const uint8_t *rec = st->data + sfnt_off + 12u + (size_t)t * 16u;
        uint32_t off = sol__ttf_u32(rec + 8u);
        uint32_t len = sol__ttf_u32(rec + 12u);

        if ((size_t)off > size || (size_t)len > size - (size_t)off) {
            goto fail;
        }
        if (SOL_MEMCMP(rec, "head", 4u) == 0) {
            head_off = off;
            head_len = len;
        } else if (SOL_MEMCMP(rec, "hhea", 4u) == 0) {
            hhea_off = off;
            hhea_len = len;
        } else if (SOL_MEMCMP(rec, "maxp", 4u) == 0) {
            maxp_off = off;
            maxp_len = len;
        } else if (SOL_MEMCMP(rec, "hmtx", 4u) == 0) {
            st->hmtx_off = off;
            st->hmtx_len = len;
        } else if (SOL_MEMCMP(rec, "loca", 4u) == 0) {
            st->loca_off = off;
            st->loca_len = len;
        } else if (SOL_MEMCMP(rec, "glyf", 4u) == 0) {
            st->glyf_off = off;
            st->glyf_len = len;
        } else if (SOL_MEMCMP(rec, "cmap", 4u) == 0) {
            cmap_off = off;
            cmap_len = len;
        } else if (SOL_MEMCMP(rec, "kern", 4u) == 0) {
            st->kern_off = off;
            st->kern_len = len;
        } else if (SOL_MEMCMP(rec, "CFF ", 4u) == 0) {
            cff_off = off;
            cff_len = len;
        }
    }

    if (head_len < 54u || hhea_len < 36u || maxp_len < 6u || cmap_len < 4u) {
        goto fail;
    }

    st->units_per_em = sol__ttf_u16(st->data + head_off + 18u);
    st->loca_fmt = sol__ttf_i16(st->data + head_off + 50u);
    st->ascent = sol__ttf_i16(st->data + hhea_off + 4u);
    st->descent = sol__ttf_i16(st->data + hhea_off + 6u);
    st->line_gap = sol__ttf_i16(st->data + hhea_off + 8u);
    st->num_hmetrics = sol__ttf_u16(st->data + hhea_off + 34u);
    st->num_glyphs = sol__ttf_u16(st->data + maxp_off + 4u);

    if (st->units_per_em < 16u || st->units_per_em > 16384u || st->num_glyphs == 0u) {
        goto fail;
    }

    /* Pick best cmap subtable (priority: Format 12 > Format 4 > Format 6 > Format 0) */
    {
        uint16_t n_sub = sol__ttf_u16(st->data + cmap_off + 2u);
        int best_score = -1;
        uint16_t i;

        if ((size_t)n_sub * 8u > cmap_len - 4u) {
            goto fail;
        }
        for (i = 0u; i < n_sub; ++i) {
            const uint8_t *enc = st->data + cmap_off + 4u + (size_t)i * 8u;
            uint16_t pid = sol__ttf_u16(enc);
            uint16_t eid = sol__ttf_u16(enc + 2u);
            uint32_t sub_rel = sol__ttf_u32(enc + 4u);
            size_t sub_abs = cmap_off + (size_t)sub_rel;
            uint16_t fmt;
            int score = -1;

            if ((size_t)sub_rel + 4u > cmap_len || sub_abs + 4u > size) {
                continue;
            }
            fmt = sol__ttf_u16(st->data + sub_abs);
            if (fmt == 12u && (pid == 3u || pid == 0u)) {
                score = 100;
            } else if (fmt == 4u && (pid == 3u || pid == 0u)) {
                score = (eid == 1u || eid == 3u || eid == 4u) ? 80 : 60;
            } else if (fmt == 6u) {
                score = 40;
            } else if (fmt == 0u) {
                score = 20;
            }

            if (score > best_score) {
                best_score = score;
                st->cmap_sub_off = sub_abs;
                st->cmap_fmt = fmt;
            }
        }
        if (best_score < 0) {
            goto fail;
        }
    }

    if (cff_len > 0u) {
        if (!sol__ttf_init_cff(st, cff_off, cff_len)) {
            goto fail;
        }
    } else if (st->loca_len == 0u || st->glyf_len == 0u ||
               (st->loca_fmt != 0 && st->loca_fmt != 1)) {
        goto fail;
    }

    font->kind = SOL_FONT_TTF;
    font->ttf_state = st;
    font->glyph_count = st->num_glyphs;
    font->owns_memory = st->owns_memory;
    sol__ttf_set_size(font, default_px_height);
    return SOL_OK;

fail:
    if (arena != NULL) {
        sol_arena_rewind(arena, entry_mark);
        SOL_MEMSET(font, 0, sizeof(*font));
    } else {
        sol__ttf_free_state(st);
        SOL_MEMSET(font, 0, sizeof(*font));
    }
    return SOL_ERR_INVALID_ARG;
}

bool sol_font_get_atlas(const sol_font_t *font, const uint8_t **out_pixels, int32_t *out_w,
                        int32_t *out_h, uint32_t *out_version) {
    const sol__ttf_state_t *st;
    bool ok = false;
    if (font == NULL || font->kind != SOL_FONT_TTF || font->ttf_state == NULL) {
        return false;
    }
    sol__ttf_lock();
    st = (const sol__ttf_state_t *)font->ttf_state;
    if (st->atlas != NULL) {
        if (out_pixels != NULL) {
            *out_pixels = st->atlas;
        }
        if (out_w != NULL) {
            *out_w = SOL__TTF_ATLAS_W;
        }
        if (out_h != NULL) {
            *out_h = SOL__TTF_ATLAS_H;
        }
        if (out_version != NULL) {
            *out_version = st->atlas_version;
        }
        ok = true;
    }
    sol__ttf_unlock();
    return ok;
}
