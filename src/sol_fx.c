#include "sol_internal.h"

#define SOL__MAX_BLUR_RADIUS 64

SOL_PRIVATE void sol__stackblur_span(uint32_t *base, int32_t len, int32_t step, int32_t rad) {
    uint32_t stack[SOL__MAX_BLUR_RADIUS * 2 + 1];
    int32_t div = rad * 2 + 1;
    uint32_t divsum = (uint32_t)(rad + 1) * (uint32_t)(rad + 1);
    uint32_t sum_a = 0u;
    uint32_t sum_r = 0u;
    uint32_t sum_g = 0u;
    uint32_t sum_b = 0u;
    uint32_t in_a = 0u;
    uint32_t in_r = 0u;
    uint32_t in_g = 0u;
    uint32_t in_b = 0u;
    uint32_t out_a = 0u;
    uint32_t out_r = 0u;
    uint32_t out_g = 0u;
    uint32_t out_b = 0u;
    int32_t stack_ptr = rad;
    int32_t i;
    int32_t pos;

    if (len <= 1) {
        return;
    }

    for (i = -rad; i <= rad; ++i) {
        int32_t s = (i < 0) ? 0 : ((i >= len) ? (len - 1) : i);
        uint32_t p = base[(size_t)s * (size_t)step];
        uint32_t w = (uint32_t)(rad + 1 - (i < 0 ? -i : i));
        uint32_t pa = SOL_COLOR_A(p);
        uint32_t pr = SOL_COLOR_R(p);
        uint32_t pg = SOL_COLOR_G(p);
        uint32_t pb = SOL_COLOR_B(p);

        stack[i + rad] = p;
        sum_a += pa * w;
        sum_r += pr * w;
        sum_g += pg * w;
        sum_b += pb * w;

        if (i > 0) {
            in_a += pa;
            in_r += pr;
            in_g += pg;
            in_b += pb;
        } else {
            out_a += pa;
            out_r += pr;
            out_g += pg;
            out_b += pb;
        }
    }

    {
        uint64_t inv32 = ((1ull << 32) + (uint64_t)divsum - 1ull) / (uint64_t)divsum;

        for (pos = 0; pos < len; ++pos) {
            uint32_t nxt_c;
            uint32_t old_c;
            int32_t next_pos;
            int32_t stack_start;
            uint32_t oa = (uint32_t)(((uint64_t)sum_a * inv32) >> 32);
            uint32_t or_ = (uint32_t)(((uint64_t)sum_r * inv32) >> 32);
            uint32_t og = (uint32_t)(((uint64_t)sum_g * inv32) >> 32);
            uint32_t ob = (uint32_t)(((uint64_t)sum_b * inv32) >> 32);

            base[(size_t)pos * (size_t)step] = SOL_ARGB(oa, or_, og, ob);

            sum_a -= out_a;
            sum_r -= out_r;
            sum_g -= out_g;
            sum_b -= out_b;

            stack_start = stack_ptr - rad + div;
            if (stack_start >= div) {
                stack_start -= div;
            }

            old_c = stack[stack_start];
            out_a -= SOL_COLOR_A(old_c);
            out_r -= SOL_COLOR_R(old_c);
            out_g -= SOL_COLOR_G(old_c);
            out_b -= SOL_COLOR_B(old_c);

            next_pos = pos + rad + 1;
            if (next_pos >= len) {
                next_pos = len - 1;
            }
            nxt_c = base[(size_t)next_pos * (size_t)step];
            stack[stack_start] = nxt_c;

            in_a += SOL_COLOR_A(nxt_c);
            in_r += SOL_COLOR_R(nxt_c);
            in_g += SOL_COLOR_G(nxt_c);
            in_b += SOL_COLOR_B(nxt_c);

            sum_a += in_a;
            sum_r += in_r;
            sum_g += in_g;
            sum_b += in_b;

            stack_ptr++;
            if (stack_ptr >= div) {
                stack_ptr = 0;
            }
            {
                uint32_t mid_c = stack[stack_ptr];
                out_a += SOL_COLOR_A(mid_c);
                out_r += SOL_COLOR_R(mid_c);
                out_g += SOL_COLOR_G(mid_c);
                out_b += SOL_COLOR_B(mid_c);
                in_a -= SOL_COLOR_A(mid_c);
                in_r -= SOL_COLOR_R(mid_c);
                in_g -= SOL_COLOR_G(mid_c);
                in_b -= SOL_COLOR_B(mid_c);
            }
        }
    }
}

typedef struct sol__blur_ctx {
    sol_surface_t *surf;
    sol_rect_t rect;
    sol_rect_t r;
    int32_t cr;
    uint64_t cr2;
    int32_t rad;
} sol__blur_ctx_t;

SOL_PRIVATE void sol__blur_rect_h_worker(int32_t y0, int32_t y1, void *user) {
    const sol__blur_ctx_t *ctx = (const sol__blur_ctx_t *)user;
    int32_t y;
    for (y = y0; y < y1; ++y) {
        sol__stackblur_span(ctx->surf->pixels + (size_t)(ctx->r.y + y) * (size_t)ctx->surf->stride +
                                (size_t)ctx->r.x,
                            ctx->r.w, 1, ctx->rad);
    }
}

SOL_PRIVATE void sol__blur_rect_v_worker(int32_t x0, int32_t x1, void *user) {
    const sol__blur_ctx_t *ctx = (const sol__blur_ctx_t *)user;
    int32_t x;
    for (x = x0; x < x1; ++x) {
        sol__stackblur_span(ctx->surf->pixels + (size_t)ctx->r.y * (size_t)ctx->surf->stride +
                                (size_t)(ctx->r.x + x),
                            ctx->r.h, ctx->surf->stride, ctx->rad);
    }
}

void sol_blur_rect(sol_surface_t *surf, sol_rect_t rect, int32_t radius) {
    sol_rect_t r;
    sol__blur_ctx_t ctx;

    if (surf == NULL || surf->pixels == NULL || radius <= 0) {
        return;
    }

    r = sol_rect_intersect(rect, surf->clip);
    if (r.w <= 1 || r.h <= 1) {
        return;
    }

    ctx.surf = surf;
    ctx.rect = rect;
    ctx.r = r;
    ctx.cr = 0;
    ctx.cr2 = 0u;
    ctx.rad = (radius > SOL__MAX_BLUR_RADIUS) ? SOL__MAX_BLUR_RADIUS : radius;

    if ((int64_t)r.w * (int64_t)r.h >= 98304) {
        sol_mt_parallel_for(0, r.h, 16, sol__blur_rect_h_worker, &ctx);
        sol_mt_parallel_for(0, r.w, 16, sol__blur_rect_v_worker, &ctx);
    } else {
        sol__blur_rect_h_worker(0, r.h, &ctx);
        sol__blur_rect_v_worker(0, r.w, &ctx);
    }
}

SOL_PRIVATE void sol__blur_rrect_h_worker(int32_t y0, int32_t y1, void *user) {
    const sol__blur_ctx_t *ctx = (const sol__blur_ctx_t *)user;
    int32_t row;

    for (row = y0; row < y1; ++row) {
        int32_t ly = row - ctx->rect.y;
        int32_t inset = 0;

        if (ly < ctx->cr) {
            int64_t dy = (int64_t)ctx->cr - (int64_t)ly;
            inset = ctx->cr - (int32_t)sol__isqrt64(ctx->cr2 - (uint64_t)(dy * dy));
        } else if (ly >= ctx->rect.h - ctx->cr) {
            int64_t dy = (int64_t)ly - (int64_t)(ctx->rect.h - 1 - ctx->cr);
            inset = ctx->cr - (int32_t)sol__isqrt64(ctx->cr2 - (uint64_t)(dy * dy));
        }

        {
            int32_t x0 = (int32_t)SOL_MAX((int64_t)ctx->rect.x + inset, (int64_t)ctx->r.x);
            int32_t x1 = (int32_t)SOL_MIN((int64_t)ctx->rect.x + ctx->rect.w - 1 - inset,
                                          (int64_t)ctx->r.x + ctx->r.w - 1);
            if (x1 > x0) {
                sol__stackblur_span(ctx->surf->pixels + (size_t)row * (size_t)ctx->surf->stride +
                                        (size_t)x0,
                                    x1 - x0 + 1, 1, ctx->rad);
            }
        }
    }
}

SOL_PRIVATE void sol__blur_rrect_v_worker(int32_t x0, int32_t x1, void *user) {
    const sol__blur_ctx_t *ctx = (const sol__blur_ctx_t *)user;
    int32_t col;

    for (col = x0; col < x1; ++col) {
        int32_t lx = col - ctx->rect.x;
        int32_t inset = 0;

        if (lx < ctx->cr) {
            int64_t dx = (int64_t)ctx->cr - (int64_t)lx;
            inset = ctx->cr - (int32_t)sol__isqrt64(ctx->cr2 - (uint64_t)(dx * dx));
        } else if (lx >= ctx->rect.w - ctx->cr) {
            int64_t dx = (int64_t)lx - (int64_t)(ctx->rect.w - 1 - ctx->cr);
            inset = ctx->cr - (int32_t)sol__isqrt64(ctx->cr2 - (uint64_t)(dx * dx));
        }

        {
            int32_t y0 = (int32_t)SOL_MAX((int64_t)ctx->rect.y + inset, (int64_t)ctx->r.y);
            int32_t y1 = (int32_t)SOL_MIN((int64_t)ctx->rect.y + ctx->rect.h - 1 - inset,
                                          (int64_t)ctx->r.y + ctx->r.h - 1);
            if (y1 > y0) {
                sol__stackblur_span(ctx->surf->pixels + (size_t)y0 * (size_t)ctx->surf->stride +
                                        (size_t)col,
                                    y1 - y0 + 1, ctx->surf->stride, ctx->rad);
            }
        }
    }
}

void sol_blur_rounded_rect(sol_surface_t *surf, sol_rect_t rect, int32_t corner_radius,
                           int32_t blur_radius) {
    sol_rect_t r;
    int32_t cr;
    sol__blur_ctx_t ctx;

    if (surf == NULL || surf->pixels == NULL || rect.w <= 1 || rect.h <= 1 || blur_radius <= 0) {
        return;
    }
    if (corner_radius <= 0) {
        sol_blur_rect(surf, rect, blur_radius);
        return;
    }

    cr = SOL_MIN(corner_radius, SOL_MIN(rect.w, rect.h) / 2);
    if (cr <= 0) {
        sol_blur_rect(surf, rect, blur_radius);
        return;
    }

    r = sol_rect_intersect(rect, surf->clip);
    if (r.w <= 1 || r.h <= 1) {
        return;
    }

    ctx.surf = surf;
    ctx.rect = rect;
    ctx.r = r;
    ctx.cr = cr;
    ctx.cr2 = (uint64_t)cr * (uint64_t)cr;
    ctx.rad = (blur_radius > SOL__MAX_BLUR_RADIUS) ? SOL__MAX_BLUR_RADIUS : blur_radius;

    if ((int64_t)r.w * (int64_t)r.h >= 98304) {
        sol_mt_parallel_for(r.y, r.y + r.h, 16, sol__blur_rrect_h_worker, &ctx);
        sol_mt_parallel_for(r.x, r.x + r.w, 16, sol__blur_rrect_v_worker, &ctx);
    } else {
        sol__blur_rrect_h_worker(r.y, r.y + r.h, &ctx);
        sol__blur_rrect_v_worker(r.x, r.x + r.w, &ctx);
    }
}

typedef struct sol__shadow_ctx {
    sol_surface_t *surf;
    sol_rect_t box;
    sol_rect_t clip_r;
    int32_t rad;
    int64_t blur_fp8;
    int32_t core_x0;
    int32_t core_x1;
    int32_t core_y0;
    int32_t core_y1;
    uint32_t base_a;
    uint32_t rgb;
    sol_color_t color;
} sol__shadow_ctx_t;

SOL_PRIVATE void sol__shadow_rows(int32_t y_start, int32_t y_end, void *user) {
    const sol__shadow_ctx_t *ctx = (const sol__shadow_ctx_t *)user;
    int32_t mid_span_x0 = SOL_MAX(ctx->core_x0, ctx->clip_r.x);
    int32_t mid_span_x1 = SOL_MIN(ctx->core_x1, ctx->clip_r.x + ctx->clip_r.w - 1);
    int32_t row;
    int32_t col;

    for (row = y_start; row < y_end; ++row) {
        bool in_core_y =
            (ctx->core_x0 <= ctx->core_x1) && (row >= ctx->core_y0 && row <= ctx->core_y1);

        for (col = ctx->clip_r.x; col < ctx->clip_r.x + ctx->clip_r.w; ++col) {
            if (ctx->core_x0 <= ctx->core_x1 && col == mid_span_x0 && mid_span_x0 <= mid_span_x1) {
                if (in_core_y) {
                    sol__hline_solid_clipped(ctx->surf, mid_span_x0, mid_span_x1, row, ctx->color);
                } else {
                    int32_t sd = sol__sdf_rounded_box_fp8(col, row, ctx->box.x, ctx->box.y,
                                                          ctx->box.x + ctx->box.w,
                                                          ctx->box.y + ctx->box.h, ctx->rad);
                    if (sd <= -ctx->blur_fp8) {
                        sol__hline_solid_clipped(ctx->surf, mid_span_x0, mid_span_x1, row,
                                                 ctx->color);
                    } else if (sd < ctx->blur_fp8) {
                        uint64_t t256 =
                            (uint64_t)((ctx->blur_fp8 - sd) * 256) / (uint64_t)(2 * ctx->blur_fp8);
                        uint64_t smooth;
                        uint8_t cov;
                        uint32_t sa;
                        if (t256 > 256u) {
                            t256 = 256u;
                        }
                        smooth = (t256 * t256 * (768u - 2u * t256)) >> 16;
                        cov = (smooth >= 255u) ? 255u : (uint8_t)smooth;
                        sa = sol__div255(ctx->base_a * (uint32_t)cov);
                        if (sa > 0u) {
                            sol__hline_solid_clipped(ctx->surf, mid_span_x0, mid_span_x1, row,
                                                     ctx->rgb | (sa << 24));
                        }
                    }
                }
                col = mid_span_x1;
                continue;
            }

            {
                int32_t sd = sol__sdf_rounded_box_fp8(col, row, ctx->box.x, ctx->box.y,
                                                      ctx->box.x + ctx->box.w,
                                                      ctx->box.y + ctx->box.h, ctx->rad);
                if (sd <= -ctx->blur_fp8) {
                    sol__plot_cov(ctx->surf, col, row, ctx->color, 255u);
                } else if (sd < ctx->blur_fp8) {
                    uint64_t t256 =
                        (uint64_t)((ctx->blur_fp8 - sd) * 256) / (uint64_t)(2 * ctx->blur_fp8);
                    uint64_t smooth;
                    if (t256 > 256u) {
                        t256 = 256u;
                    }
                    smooth = (t256 * t256 * (768u - 2u * t256)) >> 16;
                    sol__plot_cov(ctx->surf, col, row, ctx->color,
                                  (smooth >= 255u) ? 255u : (uint8_t)smooth);
                }
            }
        }
    }
}

void sol_draw_box_shadow(sol_surface_t *surf, sol_rect_t rect, int32_t corner_radius,
                         int32_t offset_x, int32_t offset_y, int32_t blur_radius, int32_t spread,
                         sol_color_t color) {
    sol_rect_t box;
    sol_rect_t outer;
    sol_rect_t clip_r;
    int32_t rad;
    int32_t blur;
    sol__shadow_ctx_t ctx;

    if (surf == NULL || surf->pixels == NULL || rect.w <= 0 || rect.h <= 0 ||
        SOL_COLOR_A(color) == 0u) {
        return;
    }

    box = sol_rect_inset(SOL_RECT(rect.x + offset_x, rect.y + offset_y, rect.w, rect.h), -spread,
                         -spread);
    if (box.w <= 0 || box.h <= 0) {
        return;
    }

    blur = (blur_radius < 0) ? 0 : blur_radius;
    rad = SOL_MIN(SOL_MAX(corner_radius + spread, 0), SOL_MIN(box.w, box.h) / 2);
    if (blur == 0) {
        sol_fill_rounded_rect_aa(surf, box, rad, color);
        return;
    }

    outer = SOL_RECT(box.x - blur, box.y - blur, box.w + blur * 2, box.h + blur * 2);
    clip_r = sol_rect_intersect(outer, surf->clip);
    if (clip_r.w <= 0 || clip_r.h <= 0) {
        return;
    }

    {
        int32_t edge_pad = SOL_MAX(rad, blur);
        ctx.surf = surf;
        ctx.box = box;
        ctx.clip_r = clip_r;
        ctx.rad = rad;
        ctx.blur_fp8 = (int64_t)blur * 256;
        ctx.core_x0 = box.x + edge_pad;
        ctx.core_x1 = box.x + box.w - 1 - edge_pad;
        ctx.core_y0 = box.y + edge_pad;
        ctx.core_y1 = box.y + box.h - 1 - edge_pad;
        ctx.base_a = SOL_COLOR_A(color);
        ctx.rgb = color & 0x00FFFFFFu;
        ctx.color = color;
    }

    if ((int64_t)clip_r.w * (int64_t)clip_r.h >= 98304) {
        sol_mt_parallel_for(clip_r.y, clip_r.y + clip_r.h, 8, sol__shadow_rows, &ctx);
    } else {
        sol__shadow_rows(clip_r.y, clip_r.y + clip_r.h, &ctx);
    }
}

void sol_apply_noise(sol_surface_t *surf, sol_rect_t rect, uint8_t amount, uint32_t seed) {
    sol_rect_t r;
    int32_t row;
    int32_t col;
    uint32_t state = (seed == 0u) ? 0x9E3779B9u : seed;

    if (surf == NULL || surf->pixels == NULL || amount == 0u) {
        return;
    }

    r = sol_rect_intersect(rect, surf->clip);
    if (r.w <= 0 || r.h <= 0) {
        return;
    }

    for (row = 0; row < r.h; ++row) {
        uint32_t *dst = surf->pixels + (size_t)(r.y + row) * (size_t)surf->stride + (size_t)r.x;
        for (col = 0; col < r.w; ++col) {
            int32_t jitter;
            uint32_t c = dst[col];
            int32_t cr;
            int32_t cg;
            int32_t cb;

            state ^= state << 13;
            state ^= state >> 17;
            state ^= state << 5;

            jitter = (int32_t)(state % (uint32_t)(amount * 2u + 1u)) - (int32_t)amount;
            cr = (int32_t)SOL_COLOR_R(c) + jitter;
            cg = (int32_t)SOL_COLOR_G(c) + jitter;
            cb = (int32_t)SOL_COLOR_B(c) + jitter;

            cr = (cr < 0) ? 0 : ((cr > 255) ? 255 : cr);
            cg = (cg < 0) ? 0 : ((cg > 255) ? 255 : cg);
            cb = (cb < 0) ? 0 : ((cb > 255) ? 255 : cb);

            dst[col] = SOL_ARGB(SOL_COLOR_A(c), cr, cg, cb);
        }
    }
}
