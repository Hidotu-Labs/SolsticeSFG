#include "sol_internal.h"

sol_text_style_t sol_text_style_default(sol_color_t color) {
    sol_text_style_t st;
    SOL_MEMSET(&st, 0, sizeof(st));
    st.color = color;
    return st;
}

SOL_PRIVATE void sol__text_font_metrics(sol_font_t *font, int32_t target_px, int32_t *out_asc,
                                        int32_t *out_desc, int32_t *out_line_h,
                                        int32_t *out_space_adv) {
    int32_t px = (target_px > 0) ? target_px : ((font->pixel_height > 0) ? font->pixel_height : 16);

    if (font->kind == SOL_FONT_TTF) {
        sol_font_set_size(font, px);
        *out_asc = (font->ascent > 0) ? font->ascent : ((px * 4) / 5);
        *out_desc = (font->descent >= 0) ? font->descent : (px / 5);
        *out_line_h = *out_asc + *out_desc + ((font->line_gap > 0) ? font->line_gap : 0);
        if (*out_line_h < px) {
            *out_line_h = px;
        }
        *out_space_adv = SOL_MAX(2, px / 3);
    } else {
        int32_t base_h = (font->cell_h > 0) ? font->cell_h : 8;
        int32_t scale = (px > base_h) ? (px / base_h) : 1;
        *out_asc = ((font->ascent > 0) ? font->ascent : base_h) * scale;
        *out_desc = ((font->descent > 0) ? font->descent : 0) * scale;
        *out_line_h = base_h * scale + ((font->line_gap > 0) ? font->line_gap * scale : 2 * scale);
        *out_space_adv = ((font->cell_w > 0) ? font->cell_w : (base_h / 2)) * scale;
    }
}

SOL_PRIVATE bool sol__text_lookup_cp(sol_font_t *font, uint32_t cp, uint32_t prev_cp,
                                     int32_t target_px, int32_t space_adv,
                                     sol_glyph_bitmap_t *out_g, int32_t *out_scale,
                                     int32_t *out_kern, int32_t *out_adv, bool *out_draw) {
    const sol_font_t *owner = NULL;
    int32_t px = (target_px > 0) ? target_px : ((font->pixel_height > 0) ? font->pixel_height : 16);

    *out_scale = 1;
    *out_kern = 0;
    *out_draw = false;

    if (cp == '\t') {
        *out_adv = space_adv * 4;
        return true;
    }
    if (sol_cp_is_zero_width(cp)) {
        *out_adv = 0;
        return true;
    }

    if (!sol_font_lookup_glyph_sized(font, cp, px, out_g, &owner)) {
        if (!sol_font_lookup_glyph_sized(font, SOL_UNICODE_REPLACEMENT, px, out_g, &owner) &&
            !sol_font_lookup_glyph_sized(font, '?', px, out_g, &owner)) {
            *out_adv = (cp == ' ') ? space_adv : SOL_MAX(2, px / 2);
            return false;
        }
    }

    if (owner != NULL && owner->kind == SOL_FONT_TTF) {
        *out_scale = 1;
        if (prev_cp != 0u) {
            *out_kern = sol_font_get_kerning(owner, prev_cp, cp, px);
        }
        *out_adv = out_g->advance;
    } else {
        int32_t base_h = (owner != NULL && owner->cell_h > 0) ? owner->cell_h : 8;
        int32_t sc = (px > base_h) ? (px / base_h) : 1;
        *out_scale = sc;
        *out_adv = out_g->advance * sc;
    }

    *out_draw = (out_g->pixels != NULL && out_g->width > 0 && out_g->height > 0);
    return true;
}

typedef struct sol__text_line {
    const char *start;
    const char *end;
    const char *next;
    int32_t width;
    bool ended_by_newline;
} sol__text_line_t;

SOL_PRIVATE void sol__text_next_line(sol_font_t *font, const char *start, const char *str_end,
                                     const sol_text_style_t *style, int32_t max_width,
                                     sol_text_wrap_t wrap, int32_t target_px, int32_t space_adv,
                                     sol__text_line_t *out_line) {
    const char *cur = start;
    const char *break_end = start;
    const char *break_next = start;
    int32_t break_w = 0;
    bool has_break = false;
    int32_t cur_w = 0;
    uint32_t prev_cp = 0u;
    size_t glyphs = 0u;

    out_line->start = start;
    out_line->ended_by_newline = false;

    while (1) {
        const char *prev_p = cur;
        uint32_t cp = 0u;
        sol_glyph_bitmap_t g;
        int32_t sc = 1;
        int32_t kern = 0;
        int32_t adv = 0;
        bool has_px = false;
        int32_t step_w;

        if (!sol_utf8_next(&cur, str_end, &cp)) {
            out_line->end = prev_p;
            out_line->next = prev_p;
            out_line->width = cur_w;
            return;
        }

        if (cp == '\r') {
            if ((str_end == NULL ? (*cur == '\n') : (cur < str_end && *cur == '\n'))) {
                cur++;
            }
            out_line->end = prev_p;
            out_line->next = cur;
            out_line->width = cur_w;
            out_line->ended_by_newline = true;
            return;
        }
        if (cp == '\n') {
            out_line->end = prev_p;
            out_line->next = cur;
            out_line->width = cur_w;
            out_line->ended_by_newline = true;
            return;
        }

        sol__text_lookup_cp(font, cp, prev_cp, target_px, space_adv, &g, &sc, &kern, &adv, &has_px);
        step_w = kern + adv + ((glyphs > 0u) ? style->letter_spacing : 0);

        if (wrap != SOL_WRAP_NONE && max_width > 0 && glyphs > 0u && cur_w + step_w > max_width) {
            if (wrap == SOL_WRAP_WORD && has_break && break_end > start) {
                out_line->end = break_end;
                out_line->next = break_next;
                out_line->width = break_w;
            } else {
                out_line->end = prev_p;
                out_line->next = prev_p;
                out_line->width = cur_w;
            }
            return;
        }

        if (sol_cp_is_breakable(cp)) {
            if (sol_cp_is_space(cp)) {
                break_end = prev_p;
                break_next = cur;
                break_w = cur_w;
                has_break = true;
            } else {
                break_end = cur;
                break_next = cur;
                break_w = cur_w + step_w;
                has_break = true;
            }
        }

        cur_w += step_w;
        prev_cp = cp;
        glyphs++;
    }
}

SOL_PRIVATE int32_t sol__text_measure_span(sol_font_t *font, const char *start, const char *end,
                                           const sol_text_style_t *style, int32_t target_px,
                                           int32_t space_adv) {
    const char *cur = start;
    uint32_t cp = 0u;
    uint32_t prev_cp = 0u;
    int32_t w = 0;
    size_t glyphs = 0u;

    while (sol_utf8_next(&cur, end, &cp)) {
        sol_glyph_bitmap_t g;
        int32_t sc = 1;
        int32_t kern = 0;
        int32_t adv = 0;
        bool has_px = false;

        sol__text_lookup_cp(font, cp, prev_cp, target_px, space_adv, &g, &sc, &kern, &adv, &has_px);
        w += kern + adv + ((glyphs > 0u) ? style->letter_spacing : 0);
        prev_cp = cp;
        glyphs++;
    }
    return w;
}

SOL_PRIVATE uint8_t sol__sample_glyph_cov(const sol_glyph_bitmap_t *g, int32_t col, int32_t row,
                                          int32_t scale) {
    int32_t sx;
    int32_t sy;
    if (col < 0 || row < 0) {
        return 0u;
    }
    sx = col / scale;
    sy = row / scale;
    if (sx >= g->width || sy >= g->height) {
        return 0u;
    }
    if (g->is_1bpp) {
        const uint8_t *src_row = g->pixels + (size_t)sy * (size_t)g->pitch;
        uint8_t byte_val = src_row[sx >> 3];
        uint8_t bit =
            g->lsb_first ? ((byte_val >> (sx & 7)) & 1u) : ((byte_val >> (7 - (sx & 7))) & 1u);
        return bit ? 255u : 0u;
    }
    return g->pixels[(size_t)sy * (size_t)g->pitch + (size_t)sx];
}

SOL_PRIVATE sol_color_t sol__eval_text_color(const sol_text_style_t *style, int32_t px, int32_t py,
                                             int32_t grad_x0, int32_t grad_w, int32_t grad_y0,
                                             int32_t grad_h, sol_color_t override_color) {
    if (override_color != 0u) {
        return override_color;
    }
    if (style->gradient_stops == NULL || style->gradient_stop_count == 0u) {
        return style->color;
    }

    {
        int32_t t_raw;
        uint8_t t;
        if (!style->gradient_vertical) {
            int32_t span = (grad_w > 1) ? (grad_w - 1) : 1;
            t_raw = (int32_t)(((int64_t)(px - grad_x0) * 255) / span);
        } else {
            int32_t span = (grad_h > 1) ? (grad_h - 1) : 1;
            t_raw = (int32_t)(((int64_t)(py - grad_y0) * 255) / span);
        }

        if (t_raw < 0) {
            t_raw = 0;
        } else if (t_raw > 255) {
            t_raw = 255;
        }

        if (style->gradient_offset == 0u) {
            t = (uint8_t)t_raw;
        } else {
            t = (uint8_t)(((uint32_t)t_raw + (uint32_t)style->gradient_offset) & 255u);
        }

        return sol_gradient_eval(style->gradient_stops, style->gradient_stop_count, t,
                                 style->gradient_linear_gamma);
    }
}

SOL_PRIVATE void sol__draw_glyph_styled(sol_surface_t *surf, sol_cmd_list_t *cmds,
                                        const sol_font_t *owner, int32_t gx, int32_t gy,
                                        const sol_glyph_bitmap_t *g, int32_t scale,
                                        const sol_text_style_t *style, int32_t grad_x0,
                                        int32_t grad_w, int32_t grad_y0, int32_t grad_h,
                                        sol_color_t override_color) {
    int32_t w_sc = g->width * scale;
    int32_t h_sc = g->height * scale;
    bool is_bold = (style->flags & SOL_TEXT_BOLD) != 0u;
    bool is_italic = (style->flags & SOL_TEXT_ITALIC) != 0u;
    int32_t w_draw = w_sc + (is_bold ? 1 : 0);
    int32_t r;

    if (cmds != NULL) {
        const uint8_t *atlas_px = NULL;
        int32_t aw = 0;
        int32_t ah = 0;
        uint32_t aver = 0u;
        sol_color_t col = sol__eval_text_color(style, gx + w_sc / 2, gy + h_sc / 2, grad_x0, grad_w,
                                               grad_y0, grad_h, override_color);

        if (!g->is_1bpp && scale == 1 && !is_italic &&
            sol_font_get_atlas(owner, &atlas_px, &aw, &ah, &aver) && g->pixels >= atlas_px &&
            g->pixels < atlas_px + (size_t)aw * (size_t)ah) {
            size_t off = (size_t)(g->pixels - atlas_px);
            int32_t ax = (int32_t)(off % (size_t)aw);
            int32_t ay = (int32_t)(off / (size_t)aw);
            uint64_t tex_id = ((uint64_t)(uintptr_t)atlas_px) ^ ((uint64_t)aver << 48);
            sol_cmd_alpha_mask(cmds, gx, gy, atlas_px, aw, ah, aw,
                               SOL_RECT(ax, ay, g->width, g->height), col, tex_id);
            if (is_bold) {
                sol_cmd_alpha_mask(cmds, gx + 1, gy, atlas_px, aw, ah, aw,
                                   SOL_RECT(ax, ay, g->width, g->height), col, tex_id);
            }
            return;
        }

        if (!g->is_1bpp && scale == 1 && !is_italic) {
            sol_cmd_alpha_mask(cmds, gx, gy, g->pixels, g->width, g->height, g->pitch,
                               SOL_RECT(0, 0, g->width, g->height), col,
                               (uint64_t)(uintptr_t)g->pixels);
            return;
        }
    }

    if (cmds != NULL) {
        for (r = 0; r < h_sc; ++r) {
            int32_t py = gy + r;
            int32_t shear_x = is_italic ? ((h_sc - 1 - r) / 4) : 0;
            int32_t span_start = -1;
            uint32_t span_color = 0u;
            int32_t c;

            for (c = 0; c < w_draw; ++c) {
                uint8_t cov = sol__sample_glyph_cov(g, c, r, scale);
                uint32_t sa = 0u;
                uint32_t final_col = 0u;

                if (is_bold && c > 0) {
                    uint8_t cov_l = sol__sample_glyph_cov(g, c - 1, r, scale);
                    if (cov_l > cov) {
                        cov = cov_l;
                    }
                }
                if (cov > 0u) {
                    int32_t px = gx + c + shear_x;
                    sol_color_t col = sol__eval_text_color(style, px, py, grad_x0, grad_w, grad_y0,
                                                           grad_h, override_color);
                    sa = sol__div255((uint32_t)SOL_COLOR_A(col) * (uint32_t)cov);
                    if (sa > 0u) {
                        final_col = (col & 0x00FFFFFFu) | (sa << 24);
                    }
                }

                if (sa > 0u) {
                    int32_t cur_px = gx + c + shear_x;
                    if (span_start < 0) {
                        span_start = cur_px;
                        span_color = final_col;
                    } else if (final_col != span_color) {
                        sol_cmd_fill_rect(cmds, SOL_RECT(span_start, py, cur_px - span_start, 1),
                                          span_color);
                        span_start = cur_px;
                        span_color = final_col;
                    }
                } else if (span_start >= 0) {
                    int32_t cur_px = gx + c + shear_x;
                    sol_cmd_fill_rect(cmds, SOL_RECT(span_start, py, cur_px - span_start, 1),
                                      span_color);
                    span_start = -1;
                }
            }
            if (span_start >= 0) {
                int32_t cur_px = gx + w_draw + shear_x;
                sol_cmd_fill_rect(cmds, SOL_RECT(span_start, py, cur_px - span_start, 1),
                                  span_color);
            }
        }
        return;
    }

    for (r = 0; r < h_sc; ++r) {
        int32_t py = gy + r;
        int32_t shear_x = is_italic ? ((h_sc - 1 - r) / 4) : 0;
        int32_t c;

        if (surf != NULL && (py < surf->clip.y || py >= surf->clip.y + surf->clip.h)) {
            continue;
        }

        for (c = 0; c < w_draw; ++c) {
            uint8_t cov = sol__sample_glyph_cov(g, c, r, scale);
            int32_t px;
            sol_color_t col;

            if (is_bold && c > 0) {
                uint8_t cov_l = sol__sample_glyph_cov(g, c - 1, r, scale);
                if (cov_l > cov) {
                    cov = cov_l;
                }
            }
            if (cov == 0u) {
                continue;
            }

            px = gx + c + shear_x;
            if (px < surf->clip.x || px >= surf->clip.x + surf->clip.w) {
                continue;
            }
            col = sol__eval_text_color(style, px, py, grad_x0, grad_w, grad_y0, grad_h,
                                       override_color);
            sol__plot_cov(surf, px, py, col, cov);
        }
    }
}

typedef enum sol__text_pass {
    SOL__PASS_SELECTION = 0,
    SOL__PASS_SHADOW,
    SOL__PASS_OUTLINE,
    SOL__PASS_FILL
} sol__text_pass_t;

SOL_PRIVATE void sol__render_line_pass(sol_surface_t *surf, sol_cmd_list_t *cmds, sol_font_t *font,
                                       const char *utf8_base, const char *line_start,
                                       const char *line_end, bool append_ellipsis, int32_t x0,
                                       int32_t line_y, int32_t line_w, int32_t ascent,
                                       int32_t line_h, int32_t box_y, int32_t box_h,
                                       int32_t target_px, int32_t space_adv,
                                       const sol_text_style_t *style, sol__text_pass_t pass) {
    const char *cur = line_start;
    int32_t pen_x = x0;
    int32_t baseline_y = line_y + ascent;
    uint32_t prev_cp = 0u;
    size_t glyphs = 0u;
    bool did_ellipsis = false;

    while (1) {
        const char *char_start = cur;
        uint32_t cp = 0u;
        sol_glyph_bitmap_t g;
        const sol_font_t *owner = font;
        int32_t sc = 1;
        int32_t kern = 0;
        int32_t adv = 0;
        bool has_px = false;
        size_t byte_idx;
        int32_t gx;
        int32_t gy;

        if (!did_ellipsis && sol_utf8_next(&cur, line_end, &cp)) {
            byte_idx = (size_t)(char_start - utf8_base);
        } else if (append_ellipsis && !did_ellipsis) {
            did_ellipsis = true;
            cp = '.';
            byte_idx = (size_t)(line_end - utf8_base);
        } else {
            break;
        }

        if (did_ellipsis) {
            int dot;
            for (dot = 0; dot < 3; ++dot) {
                sol_font_lookup_glyph_sized(font, '.', target_px, &g, &owner);
                sol__text_lookup_cp(font, '.', prev_cp, target_px, space_adv, &g, &sc, &kern, &adv,
                                    &has_px);
                pen_x += kern + ((glyphs > 0u) ? style->letter_spacing : 0);
                if (has_px) {
                    gx = pen_x + g.bearing_x * sc;
                    gy = baseline_y - g.bearing_y * sc;
                    if (pass == SOL__PASS_SHADOW) {
                        sol__draw_glyph_styled(surf, cmds, owner, gx + style->shadow_x,
                                               gy + style->shadow_y, &g, sc, style, x0, line_w,
                                               box_y, box_h, style->shadow_color);
                    } else if (pass == SOL__PASS_OUTLINE) {
                        int32_t r = (style->outline_px > 3) ? 3 : style->outline_px;
                        int32_t dy;
                        int32_t dx;
                        for (dy = -r; dy <= r; ++dy) {
                            for (dx = -r; dx <= r; ++dx) {
                                if ((dx != 0 || dy != 0) && (dx * dx + dy * dy <= r * r + 1)) {
                                    sol__draw_glyph_styled(surf, cmds, owner, gx + dx, gy + dy, &g,
                                                           sc, style, x0, line_w, box_y, box_h,
                                                           style->outline_color);
                                }
                            }
                        }
                    } else if (pass == SOL__PASS_FILL) {
                        sol__draw_glyph_styled(surf, cmds, owner, gx, gy, &g, sc, style, x0, line_w,
                                               box_y, box_h, 0u);
                    }
                }
                pen_x += adv;
                prev_cp = '.';
                glyphs++;
            }
            break;
        }

        sol_font_lookup_glyph_sized(font, cp, target_px, &g, &owner);
        sol__text_lookup_cp(font, cp, prev_cp, target_px, space_adv, &g, &sc, &kern, &adv, &has_px);
        pen_x += kern + ((glyphs > 0u) ? style->letter_spacing : 0);

        if (pass == SOL__PASS_SELECTION) {
            if (SOL_COLOR_A(style->selection_bg) > 0u && style->sel_start < style->sel_end &&
                byte_idx >= style->sel_start && byte_idx < style->sel_end) {
                sol_rect_t sel_r = SOL_RECT(pen_x, line_y, adv + style->letter_spacing, line_h);
                if (cmds != NULL) {
                    sol_cmd_fill_rect(cmds, sel_r, style->selection_bg);
                } else {
                    sol_fill_rect(surf, sel_r, style->selection_bg);
                }
            }
        } else if (has_px) {
            gx = pen_x + g.bearing_x * sc;
            gy = baseline_y - g.bearing_y * sc;

            if (pass == SOL__PASS_SHADOW) {
                sol__draw_glyph_styled(surf, cmds, owner, gx + style->shadow_x,
                                       gy + style->shadow_y, &g, sc, style, x0, line_w, box_y,
                                       box_h, style->shadow_color);
            } else if (pass == SOL__PASS_OUTLINE) {
                int32_t r = (style->outline_px > 3) ? 3 : style->outline_px;
                int32_t dy;
                int32_t dx;
                for (dy = -r; dy <= r; ++dy) {
                    for (dx = -r; dx <= r; ++dx) {
                        if ((dx != 0 || dy != 0) && (dx * dx + dy * dy <= r * r + 1)) {
                            sol__draw_glyph_styled(surf, cmds, owner, gx + dx, gy + dy, &g, sc,
                                                   style, x0, line_w, box_y, box_h,
                                                   style->outline_color);
                        }
                    }
                }
            } else if (pass == SOL__PASS_FILL) {
                sol__draw_glyph_styled(surf, cmds, owner, gx, gy, &g, sc, style, x0, line_w, box_y,
                                       box_h, 0u);
            }
        }

        pen_x += adv;
        prev_cp = cp;
        glyphs++;
    }

    if (pass == SOL__PASS_FILL && line_w > 0) {
        int32_t bar_h = SOL_MAX(1, target_px / 14);
        if ((style->flags & SOL_TEXT_UNDERLINE) != 0u) {
            int32_t uy = baseline_y + SOL_MAX(1, target_px / 10);
            sol_color_t ucol =
                sol__eval_text_color(style, x0 + line_w / 2, uy, x0, line_w, box_y, box_h, 0u);
            if (cmds != NULL) {
                sol_cmd_fill_rect(cmds, SOL_RECT(x0, uy, line_w, bar_h), ucol);
            } else {
                sol_fill_rect(surf, SOL_RECT(x0, uy, line_w, bar_h), ucol);
            }
        }
        if ((style->flags & SOL_TEXT_STRIKETHROUGH) != 0u) {
            int32_t sy = baseline_y - (ascent / 3);
            sol_color_t scol =
                sol__eval_text_color(style, x0 + line_w / 2, sy, x0, line_w, box_y, box_h, 0u);
            if (cmds != NULL) {
                sol_cmd_fill_rect(cmds, SOL_RECT(x0, sy, line_w, bar_h), scol);
            } else {
                sol_fill_rect(surf, SOL_RECT(x0, sy, line_w, bar_h), scol);
            }
        }
    }
}

SOL_PRIVATE void sol__text_apply_ellipsis(sol_font_t *font, const char *start, const char *end,
                                          const sol_text_style_t *style, int32_t max_width,
                                          int32_t target_px, int32_t space_adv,
                                          const char **out_end, int32_t *out_w, bool *out_ell) {
    int32_t full_w = sol__text_measure_span(font, start, end, style, target_px, space_adv);
    int32_t dots_w;
    int32_t budget;
    const char *cur = start;
    uint32_t prev_cp = 0u;
    int32_t w = 0;
    size_t glyphs = 0u;

    if (max_width <= 0 || full_w <= max_width) {
        *out_end = end;
        *out_w = full_w;
        *out_ell = false;
        return;
    }

    dots_w = sol__text_measure_span(font, "...", NULL, style, target_px, space_adv);
    budget = max_width - dots_w;
    if (budget <= 0) {
        *out_end = start;
        *out_w = dots_w;
        *out_ell = true;
        return;
    }

    while (1) {
        const char *prev_p = cur;
        uint32_t cp = 0u;
        sol_glyph_bitmap_t g;
        int32_t sc = 1;
        int32_t kern = 0;
        int32_t adv = 0;
        bool has_px = false;
        int32_t step_w;

        if (!sol_utf8_next(&cur, end, &cp)) {
            break;
        }
        sol__text_lookup_cp(font, cp, prev_cp, target_px, space_adv, &g, &sc, &kern, &adv, &has_px);
        step_w = kern + adv + ((glyphs > 0u) ? style->letter_spacing : 0);
        if (w + step_w > budget) {
            *out_end = prev_p;
            *out_w = w + dots_w;
            *out_ell = true;
            return;
        }
        w += step_w;
        prev_cp = cp;
        glyphs++;
    }

    *out_end = end;
    *out_w = full_w;
    *out_ell = false;
}

void sol_text_measure(sol_font_t *font, const char *utf8, size_t byte_len,
                      const sol_text_style_t *style, int32_t max_width, sol_text_wrap_t wrap,
                      sol_text_metrics_t *out_metrics) {
    sol_text_style_t def_st;
    const sol_text_style_t *st;
    const char *str_end;
    const char *p;
    int32_t asc = 0;
    int32_t desc = 0;
    int32_t line_h = 0;
    int32_t space_adv = 0;
    int32_t target_px;
    int32_t max_w = 0;
    int32_t lines = 0;

    if (out_metrics == NULL) {
        return;
    }
    SOL_MEMSET(out_metrics, 0, sizeof(*out_metrics));
    if (font == NULL || utf8 == NULL) {
        return;
    }

    def_st = sol_text_style_default(SOL_COLOR_WHITE);
    st = (style != NULL) ? style : &def_st;
    target_px =
        (st->px_height > 0) ? st->px_height : ((font->pixel_height > 0) ? font->pixel_height : 16);
    sol__text_font_metrics(font, target_px, &asc, &desc, &line_h, &space_adv);

    str_end = (byte_len == (size_t)-1) ? NULL : (utf8 + byte_len);
    p = utf8;

    while (1) {
        sol__text_line_t line;
        bool at_end = (str_end != NULL) ? (p >= str_end) : (*p == '\0');
        if (at_end) {
            if (lines == 0) {
                lines = 1;
            }
            break;
        }

        sol__text_next_line(font, p, str_end, st, max_width, wrap, target_px, space_adv, &line);
        if (line.width > max_w) {
            max_w = line.width;
        }
        lines++;
        p = line.next;
        if (line.ended_by_newline && ((str_end != NULL) ? (p >= str_end) : (*p == '\0'))) {
            lines++;
            break;
        }
    }

    out_metrics->width = max_w;
    out_metrics->line_count = lines;
    out_metrics->ascent = asc;
    out_metrics->descent = desc;
    out_metrics->height = (lines > 0) ? (lines * line_h + (lines - 1) * st->line_spacing) : 0;
}

void sol_text_draw(sol_surface_t *surf, sol_font_t *font, int32_t x, int32_t y, const char *utf8,
                   size_t byte_len, const sol_text_style_t *style) {
    sol_text_metrics_t m;
    sol_text_measure(font, utf8, byte_len, style, 0, SOL_WRAP_NONE, &m);
    sol_text_draw_box(
        surf, font,
        SOL_RECT(x, y, (m.width > 0) ? (m.width + 16) : 16, (m.height > 0) ? (m.height + 16) : 32),
        utf8, byte_len, style, SOL_ALIGN_LEFT, SOL_VALIGN_TOP, SOL_WRAP_NONE);
}

SOL_PRIVATE void sol__text_emit_box(sol_surface_t *surf, sol_cmd_list_t *cmds, sol_font_t *font,
                                    sol_rect_t box, const char *utf8, size_t byte_len,
                                    const sol_text_style_t *style, sol_text_align_t align,
                                    sol_text_valign_t valign, sol_text_wrap_t wrap) {
    sol_text_style_t def_st;
    const sol_text_style_t *st;
    const char *str_end;
    const char *p;
    int32_t asc = 0;
    int32_t desc = 0;
    int32_t line_h = 0;
    int32_t space_adv = 0;
    int32_t target_px;
    sol_text_metrics_t metrics;
    int32_t step_y;
    int32_t cur_y;
    int32_t max_lines;
    int32_t line_idx = 0;

    if ((surf == NULL && cmds == NULL) || (surf != NULL && surf->pixels == NULL) || font == NULL ||
        utf8 == NULL || box.w <= 0 || box.h <= 0) {
        return;
    }

    def_st = sol_text_style_default(SOL_COLOR_WHITE);
    st = (style != NULL) ? style : &def_st;
    target_px =
        (st->px_height > 0) ? st->px_height : ((font->pixel_height > 0) ? font->pixel_height : 16);
    sol__text_font_metrics(font, target_px, &asc, &desc, &line_h, &space_adv);
    sol_text_measure(font, utf8, byte_len, st, box.w, wrap, &metrics);

    step_y = line_h + st->line_spacing;
    if (step_y <= 0) {
        step_y = 1;
    }

    if (valign == SOL_VALIGN_MIDDLE) {
        cur_y = box.y + (box.h - metrics.height) / 2;
    } else if (valign == SOL_VALIGN_BOTTOM) {
        cur_y = box.y + box.h - metrics.height;
    } else {
        cur_y = box.y;
    }

    max_lines = ((st->flags & SOL_TEXT_ELLIPSIS) != 0u && box.h >= line_h)
                    ? (1 + (box.h - line_h) / step_y)
                    : 0;
    str_end = (byte_len == (size_t)-1) ? NULL : (utf8 + byte_len);
    p = utf8;

    while (1) {
        sol__text_line_t line;
        const char *draw_end;
        int32_t draw_w;
        bool use_ell = false;
        int32_t line_x;
        bool at_end = (str_end != NULL) ? (p >= str_end) : (*p == '\0');
        bool is_last_fit;

        if (at_end || cur_y >= box.y + box.h) {
            break;
        }

        sol__text_next_line(font, p, str_end, st, box.w, wrap, target_px, space_adv, &line);
        line_idx++;
        draw_end = line.end;
        draw_w = line.width;

        is_last_fit = (max_lines > 0 && line_idx == max_lines &&
                       ((str_end != NULL) ? (line.next < str_end) : (*line.next != '\0')));

        if ((st->flags & SOL_TEXT_ELLIPSIS) != 0u && (wrap == SOL_WRAP_NONE || is_last_fit)) {
            if (is_last_fit && draw_w <= box.w) {
                sol__text_apply_ellipsis(font, line.start, line.end, st, SOL_MIN(box.w, draw_w - 1),
                                         target_px, space_adv, &draw_end, &draw_w, &use_ell);
            } else {
                sol__text_apply_ellipsis(font, line.start, line.end, st, box.w, target_px,
                                         space_adv, &draw_end, &draw_w, &use_ell);
            }
        }

        if (align == SOL_ALIGN_CENTER) {
            line_x = box.x + (box.w - draw_w) / 2;
        } else if (align == SOL_ALIGN_RIGHT) {
            line_x = box.x + box.w - draw_w;
        } else {
            line_x = box.x;
        }

        if (cur_y + line_h > box.y) {
            if (SOL_COLOR_A(st->selection_bg) > 0u && st->sel_start < st->sel_end) {
                sol__render_line_pass(surf, cmds, font, utf8, line.start, draw_end, use_ell, line_x,
                                      cur_y, draw_w, asc, line_h, box.y, box.h, target_px,
                                      space_adv, st, SOL__PASS_SELECTION);
            }
            if (SOL_COLOR_A(st->shadow_color) > 0u) {
                sol__render_line_pass(surf, cmds, font, utf8, line.start, draw_end, use_ell, line_x,
                                      cur_y, draw_w, asc, line_h, box.y, box.h, target_px,
                                      space_adv, st, SOL__PASS_SHADOW);
            }
            if (SOL_COLOR_A(st->outline_color) > 0u && st->outline_px > 0) {
                sol__render_line_pass(surf, cmds, font, utf8, line.start, draw_end, use_ell, line_x,
                                      cur_y, draw_w, asc, line_h, box.y, box.h, target_px,
                                      space_adv, st, SOL__PASS_OUTLINE);
            }
            sol__render_line_pass(surf, cmds, font, utf8, line.start, draw_end, use_ell, line_x,
                                  cur_y, draw_w, asc, line_h, box.y, box.h, target_px, space_adv,
                                  st, SOL__PASS_FILL);
        }

        if (is_last_fit) {
            break;
        }
        cur_y += step_y;
        p = line.next;
    }
}

void sol_text_draw_box(sol_surface_t *surf, sol_font_t *font, sol_rect_t box, const char *utf8,
                       size_t byte_len, const sol_text_style_t *style, sol_text_align_t align,
                       sol_text_valign_t valign, sol_text_wrap_t wrap) {
    sol__text_emit_box(surf, NULL, font, box, utf8, byte_len, style, align, valign, wrap);
}

void sol_text_record_box(sol_cmd_list_t *cmds, sol_font_t *font, sol_rect_t box, const char *utf8,
                         size_t byte_len, const sol_text_style_t *style, sol_text_align_t align,
                         sol_text_valign_t valign, sol_text_wrap_t wrap) {
    sol__text_emit_box(NULL, cmds, font, box, utf8, byte_len, style, align, valign, wrap);
}

size_t sol_text_hit_test(sol_font_t *font, const char *utf8, size_t byte_len,
                         const sol_text_style_t *style, int32_t max_width, sol_text_wrap_t wrap,
                         int32_t rel_x, int32_t rel_y) {
    sol_text_style_t def_st;
    const sol_text_style_t *st;
    const char *str_end;
    const char *p;
    int32_t asc = 0;
    int32_t desc = 0;
    int32_t line_h = 0;
    int32_t space_adv = 0;
    int32_t target_px;
    int32_t step_y;
    int32_t cur_y = 0;
    int32_t target_line_idx;
    int32_t line_idx = 0;

    if (font == NULL || utf8 == NULL) {
        return 0u;
    }

    def_st = sol_text_style_default(SOL_COLOR_WHITE);
    st = (style != NULL) ? style : &def_st;
    target_px =
        (st->px_height > 0) ? st->px_height : ((font->pixel_height > 0) ? font->pixel_height : 16);
    sol__text_font_metrics(font, target_px, &asc, &desc, &line_h, &space_adv);
    step_y = SOL_MAX(1, line_h + st->line_spacing);

    if (rel_y <= 0) {
        target_line_idx = 0;
    } else {
        target_line_idx = rel_y / step_y;
    }

    str_end = (byte_len == (size_t)-1) ? NULL : (utf8 + byte_len);
    p = utf8;

    while (1) {
        sol__text_line_t line;
        bool at_end = (str_end != NULL) ? (p >= str_end) : (*p == '\0');
        if (at_end) {
            return (size_t)(p - utf8);
        }

        sol__text_next_line(font, p, str_end, st, max_width, wrap, target_px, space_adv, &line);

        if (line_idx == target_line_idx ||
            ((str_end != NULL) ? (line.next >= str_end) : (*line.next == '\0'))) {
            const char *cur = line.start;
            int32_t pen_x = 0;
            uint32_t prev_cp = 0u;
            size_t glyphs = 0u;

            if (rel_x <= 0) {
                return (size_t)(line.start - utf8);
            }
            while (1) {
                const char *char_start = cur;
                uint32_t cp = 0u;
                sol_glyph_bitmap_t g;
                int32_t sc = 1;
                int32_t kern = 0;
                int32_t adv = 0;
                bool has_px = false;
                int32_t step_w;

                if (!sol_utf8_next(&cur, line.end, &cp)) {
                    return (size_t)(line.end - utf8);
                }
                sol__text_lookup_cp(font, cp, prev_cp, target_px, space_adv, &g, &sc, &kern, &adv,
                                    &has_px);
                step_w = kern + adv + ((glyphs > 0u) ? st->letter_spacing : 0);
                if (rel_x < pen_x + step_w / 2) {
                    return (size_t)(char_start - utf8);
                }
                pen_x += step_w;
                prev_cp = cp;
                glyphs++;
            }
        }

        cur_y += step_y;
        (void)cur_y;
        line_idx++;
        p = line.next;
    }
}

sol_rect_t sol_text_cursor_rect(sol_font_t *font, const char *utf8, size_t byte_len,
                                const sol_text_style_t *style, int32_t max_width,
                                sol_text_wrap_t wrap, size_t byte_cursor) {
    sol_text_style_t def_st;
    const sol_text_style_t *st;
    const char *str_end;
    const char *p;
    int32_t asc = 0;
    int32_t desc = 0;
    int32_t line_h = 0;
    int32_t space_adv = 0;
    int32_t target_px;
    int32_t step_y;
    int32_t cur_y = 0;

    if (font == NULL || utf8 == NULL) {
        return SOL_RECT(0, 0, 2, 16);
    }

    def_st = sol_text_style_default(SOL_COLOR_WHITE);
    st = (style != NULL) ? style : &def_st;
    target_px =
        (st->px_height > 0) ? st->px_height : ((font->pixel_height > 0) ? font->pixel_height : 16);
    sol__text_font_metrics(font, target_px, &asc, &desc, &line_h, &space_adv);
    step_y = SOL_MAX(1, line_h + st->line_spacing);

    str_end = (byte_len == (size_t)-1) ? NULL : (utf8 + byte_len);
    p = utf8;

    while (1) {
        sol__text_line_t line;
        bool at_end = (str_end != NULL) ? (p >= str_end) : (*p == '\0');
        size_t end_off;

        if (at_end) {
            return SOL_RECT(0, cur_y, 2, line_h);
        }

        sol__text_next_line(font, p, str_end, st, max_width, wrap, target_px, space_adv, &line);
        end_off = (size_t)(line.end - utf8);

        if (byte_cursor <= end_off ||
            (!line.ended_by_newline &&
             ((str_end != NULL) ? (line.next >= str_end) : (*line.next == '\0')))) {
            const char *limit = utf8 + byte_cursor;
            if (limit > line.end) {
                limit = line.end;
            }
            return SOL_RECT(
                sol__text_measure_span(font, line.start, limit, st, target_px, space_adv), cur_y, 2,
                line_h);
        }

        cur_y += step_y;
        p = line.next;
    }
}
