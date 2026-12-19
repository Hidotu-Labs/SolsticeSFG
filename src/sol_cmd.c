#include "sol_internal.h"

sol_status_t sol_cmd_list_init_fixed(sol_cmd_list_t *list, sol_cmd_t *backing, size_t capacity) {
    if (list == NULL || backing == NULL || capacity == 0u) {
        return SOL_ERR_INVALID_ARG;
    }
    list->cmds = backing;
    list->count = 0u;
    list->capacity = capacity;
    list->owns_memory = false;
    list->oom = false;
    return SOL_OK;
}

sol_status_t sol_cmd_list_init(sol_cmd_list_t *list, size_t initial_capacity) {
    size_t cap = (initial_capacity > 0u) ? initial_capacity : 64u;
    size_t bytes;

    if (list == NULL) {
        return SOL_ERR_INVALID_ARG;
    }
    SOL_MEMSET(list, 0, sizeof(*list));
    if (sol__mul_overflow_sz(cap, sizeof(sol_cmd_t), &bytes)) {
        return SOL_ERR_OUT_OF_BOUNDS;
    }

    list->cmds = (sol_cmd_t *)SOL_MALLOC(bytes);
    if (list->cmds == NULL) {
        list->oom = true;
        return SOL_ERR_OUT_OF_BOUNDS;
    }
    list->capacity = cap;
    list->owns_memory = true;
    return SOL_OK;
}

void sol_cmd_list_destroy(sol_cmd_list_t *list) {
    if (list == NULL) {
        return;
    }
    if (list->owns_memory && list->cmds != NULL) {
        SOL_FREE(list->cmds);
    }
    SOL_MEMSET(list, 0, sizeof(*list));
}

void sol_cmd_list_reset(sol_cmd_list_t *list) {
    if (list == NULL) {
        return;
    }
    list->count = 0u;
    list->oom = false;
}

sol_status_t sol_cmd_push(sol_cmd_list_t *list, const sol_cmd_t *cmd) {
    if (list == NULL || cmd == NULL) {
        return SOL_ERR_INVALID_ARG;
    }
    if (list->oom) {
        return SOL_ERR_OUT_OF_BOUNDS;
    }

    if (list->count >= list->capacity) {
        size_t new_cap;
        size_t new_bytes;
        sol_cmd_t *new_buf;

        if (!list->owns_memory) {
            list->oom = true;
            return SOL_ERR_OUT_OF_BOUNDS;
        }
        new_cap = (list->capacity > 0u) ? (list->capacity * 2u) : 64u;
        if (sol__mul_overflow_sz(new_cap, sizeof(sol_cmd_t), &new_bytes)) {
            list->oom = true;
            return SOL_ERR_OUT_OF_BOUNDS;
        }
        new_buf = (sol_cmd_t *)SOL_REALLOC(list->cmds, new_bytes);
        if (new_buf == NULL) {
            list->oom = true;
            return SOL_ERR_OUT_OF_BOUNDS;
        }
        list->cmds = new_buf;
        list->capacity = new_cap;
    }

    list->cmds[list->count++] = *cmd;
    return SOL_OK;
}

void sol_cmd_set_clip(sol_cmd_list_t *list, sol_rect_t clip) {
    sol_cmd_t c;
    SOL_MEMSET(&c, 0, sizeof(c));
    c.kind = SOL_CMD_SET_CLIP;
    c.rect = clip;
    sol_cmd_push(list, &c);
}

void sol_cmd_clear(sol_cmd_list_t *list, sol_color_t color) {
    sol_cmd_t c;
    SOL_MEMSET(&c, 0, sizeof(c));
    c.kind = SOL_CMD_CLEAR;
    c.color = color;
    sol_cmd_push(list, &c);
}

void sol_cmd_fill_rect(sol_cmd_list_t *list, sol_rect_t rect, sol_color_t color) {
    sol_cmd_t c;
    if (rect.w <= 0 || rect.h <= 0 || SOL_COLOR_A(color) == 0u) {
        return;
    }
    SOL_MEMSET(&c, 0, sizeof(c));
    c.kind = SOL_CMD_RECT;
    c.rect = rect;
    c.color = color;
    sol_cmd_push(list, &c);
}

void sol_cmd_fill_rounded_rect_ex(sol_cmd_list_t *list, sol_rect_t rect, sol_corner_radii_t radii,
                                  sol_color_t color) {
    sol_cmd_t c;
    if (rect.w <= 0 || rect.h <= 0 || SOL_COLOR_A(color) == 0u) {
        return;
    }
    SOL_MEMSET(&c, 0, sizeof(c));
    c.kind = SOL_CMD_ROUNDED_RECT;
    c.rect = rect;
    c.radii = radii;
    c.color = color;
    sol_cmd_push(list, &c);
}

void sol_cmd_draw_rounded_rect(sol_cmd_list_t *list, sol_rect_t rect, int32_t radius,
                               int32_t thickness, sol_color_t color) {
    sol_cmd_t c;
    if (rect.w <= 0 || rect.h <= 0 || thickness <= 0 || SOL_COLOR_A(color) == 0u) {
        return;
    }
    SOL_MEMSET(&c, 0, sizeof(c));
    c.kind = SOL_CMD_ROUNDED_BORDER;
    c.rect = rect;
    c.radii = SOL_CORNERS(radius, radius, radius, radius);
    c.thickness = thickness;
    c.color = color;
    sol_cmd_push(list, &c);
}

void sol_cmd_fill_circle(sol_cmd_list_t *list, int32_t cx, int32_t cy, int32_t radius,
                         sol_color_t color) {
    sol_cmd_t c;
    if (radius < 0 || SOL_COLOR_A(color) == 0u) {
        return;
    }
    SOL_MEMSET(&c, 0, sizeof(c));
    c.kind = SOL_CMD_CIRCLE;
    c.x0 = cx;
    c.y0 = cy;
    c.spread = radius;
    c.thickness = 0;
    c.color = color;
    sol_cmd_push(list, &c);
}

void sol_cmd_draw_circle(sol_cmd_list_t *list, int32_t cx, int32_t cy, int32_t radius,
                         int32_t thickness, sol_color_t color) {
    sol_cmd_t c;
    if (radius <= 0 || thickness <= 0 || SOL_COLOR_A(color) == 0u) {
        return;
    }
    SOL_MEMSET(&c, 0, sizeof(c));
    c.kind = SOL_CMD_CIRCLE;
    c.x0 = cx;
    c.y0 = cy;
    c.spread = radius;
    c.thickness = thickness;
    c.color = color;
    sol_cmd_push(list, &c);
}

void sol_cmd_draw_line_aa(sol_cmd_list_t *list, int32_t x0, int32_t y0, int32_t x1, int32_t y1,
                          int32_t thickness, sol_color_t color) {
    sol_cmd_t c;
    if (thickness <= 0 || SOL_COLOR_A(color) == 0u) {
        return;
    }
    SOL_MEMSET(&c, 0, sizeof(c));
    c.kind = SOL_CMD_LINE_AA;
    c.x0 = x0;
    c.y0 = y0;
    c.x1 = x1;
    c.y1 = y1;
    c.thickness = thickness;
    c.color = color;
    sol_cmd_push(list, &c);
}

void sol_cmd_gradient_4(sol_cmd_list_t *list, sol_rect_t rect, sol_color_t tl, sol_color_t tr,
                        sol_color_t br, sol_color_t bl) {
    sol_cmd_t c;
    if (rect.w <= 0 || rect.h <= 0) {
        return;
    }
    SOL_MEMSET(&c, 0, sizeof(c));
    c.kind = SOL_CMD_GRADIENT_4;
    c.rect = rect;
    c.color = tl;
    c.c1 = tr;
    c.c2 = br;
    c.c3 = bl;
    sol_cmd_push(list, &c);
}

void sol_cmd_box_shadow(sol_cmd_list_t *list, sol_rect_t rect, int32_t corner_radius,
                        int32_t offset_x, int32_t offset_y, int32_t blur_radius, int32_t spread,
                        sol_color_t color) {
    sol_cmd_t c;
    if (rect.w <= 0 || rect.h <= 0 || SOL_COLOR_A(color) == 0u) {
        return;
    }
    SOL_MEMSET(&c, 0, sizeof(c));
    c.kind = SOL_CMD_BOX_SHADOW;
    c.rect = rect;
    c.radii = SOL_CORNERS(corner_radius, corner_radius, corner_radius, corner_radius);
    c.offset_x = offset_x;
    c.offset_y = offset_y;
    c.blur_radius = blur_radius;
    c.spread = spread;
    c.color = color;
    sol_cmd_push(list, &c);
}

void sol_cmd_blur_rounded(sol_cmd_list_t *list, sol_rect_t rect, int32_t corner_radius,
                          int32_t blur_radius) {
    sol_cmd_t c;
    if (rect.w <= 1 || rect.h <= 1 || blur_radius <= 0) {
        return;
    }
    SOL_MEMSET(&c, 0, sizeof(c));
    c.kind = SOL_CMD_BLUR_ROUNDED;
    c.rect = rect;
    c.radii = SOL_CORNERS(corner_radius, corner_radius, corner_radius, corner_radius);
    c.blur_radius = blur_radius;
    sol_cmd_push(list, &c);
}

void sol_cmd_blit(sol_cmd_list_t *list, sol_rect_t dst_rect, const sol_surface_t *src,
                  sol_rect_t src_rect, sol_color_t tint, bool bilinear, sol_blend_mode_t mode,
                  uint64_t gpu_tex_id) {
    sol_cmd_t c;
    if (src == NULL || dst_rect.w <= 0 || dst_rect.h <= 0 || src_rect.w <= 0 || src_rect.h <= 0) {
        return;
    }
    SOL_MEMSET(&c, 0, sizeof(c));
    c.kind = SOL_CMD_BLIT_SURFACE;
    c.rect = dst_rect;
    c.src_surf = src;
    c.src_rect = src_rect;
    c.color = (tint == 0u) ? SOL_COLOR_WHITE : tint;
    c.bilinear = bilinear;
    c.blend_mode = mode;
    c.gpu_tex_id = gpu_tex_id;
    sol_cmd_push(list, &c);
}

void sol_cmd_alpha_mask(sol_cmd_list_t *list, int32_t dx, int32_t dy, const uint8_t *mask,
                        int32_t mask_w, int32_t mask_h, int32_t mask_stride, sol_rect_t src_rect,
                        sol_color_t color, uint64_t gpu_tex_id) {
    sol_cmd_t c;
    if (mask == NULL || SOL_COLOR_A(color) == 0u || src_rect.w <= 0 || src_rect.h <= 0) {
        return;
    }
    SOL_MEMSET(&c, 0, sizeof(c));
    c.kind = SOL_CMD_BLIT_ALPHA_MASK;
    c.x0 = dx;
    c.y0 = dy;
    c.mask = mask;
    c.mask_w = mask_w;
    c.mask_h = mask_h;
    c.mask_stride = mask_stride;
    c.src_rect = src_rect;
    c.color = color;
    c.gpu_tex_id = gpu_tex_id;
    sol_cmd_push(list, &c);
}

void sol_cmd_blit_gpu_tex(sol_cmd_list_t *list, sol_rect_t dst_rect, uint64_t native_tex_handle,
                          sol_rect_t src_px_rect, int32_t tex_w, int32_t tex_h, sol_color_t tint,
                          bool bilinear, sol_blend_mode_t mode) {
    sol_cmd_t c;
    if (native_tex_handle == 0u || dst_rect.w <= 0 || dst_rect.h <= 0 || src_px_rect.w <= 0 ||
        src_px_rect.h <= 0 || tex_w <= 0 || tex_h <= 0) {
        return;
    }
    SOL_MEMSET(&c, 0, sizeof(c));
    c.kind = SOL_CMD_BLIT_GPU_TEX;
    c.rect = dst_rect;
    c.src_rect = src_px_rect;
    c.mask_w = tex_w;
    c.mask_h = tex_h;
    c.gpu_tex_id = native_tex_handle;
    c.color = (tint == 0u) ? SOL_COLOR_WHITE : tint;
    c.bilinear = bilinear;
    c.blend_mode = mode;
    sol_cmd_push(list, &c);
}

void sol_cmd_exec_software(const sol_cmd_list_t *list, sol_surface_t *dst) {
    sol_rect_t base_clip;
    size_t i;

    if (list == NULL || list->cmds == NULL || dst == NULL || dst->pixels == NULL) {
        return;
    }
    base_clip = dst->clip;

    for (i = 0u; i < list->count; ++i) {
        const sol_cmd_t *c = &list->cmds[i];
        switch (c->kind) {
        case SOL_CMD_SET_CLIP:
            dst->clip = sol_rect_intersect(base_clip, c->rect);
            break;
        case SOL_CMD_CLEAR:
            sol_clear(dst, c->color);
            break;
        case SOL_CMD_RECT:
            sol_fill_rect(dst, c->rect, c->color);
            break;
        case SOL_CMD_ROUNDED_RECT:
            sol_fill_rounded_rect_ex_aa(dst, c->rect, c->radii, c->color);
            break;
        case SOL_CMD_ROUNDED_BORDER:
            sol_draw_rounded_rect_aa(dst, c->rect, c->radii.tl, c->thickness, c->color);
            break;
        case SOL_CMD_CIRCLE:
            if (c->thickness <= 0) {
                sol_fill_circle_aa(dst, c->x0, c->y0, c->spread, c->color);
            } else {
                sol_draw_circle_aa(dst, c->x0, c->y0, c->spread, c->thickness, c->color);
            }
            break;
        case SOL_CMD_LINE_AA:
            if (c->thickness <= 1) {
                sol_draw_line_aa(dst, c->x0, c->y0, c->x1, c->y1, c->color);
            } else {
                sol_draw_line_thick_aa(dst, c->x0, c->y0, c->x1, c->y1, c->thickness, SOL_CAP_ROUND,
                                       c->color);
            }
            break;
        case SOL_CMD_GRADIENT_4:
            sol_fill_rect_gradient_4(dst, c->rect, c->color, c->c1, c->c2, c->c3);
            break;
        case SOL_CMD_BOX_SHADOW:
            sol_draw_box_shadow(dst, c->rect, c->radii.tl, c->offset_x, c->offset_y, c->blur_radius,
                                c->spread, c->color);
            break;
        case SOL_CMD_BLUR_ROUNDED:
            sol_blur_rounded_rect(dst, c->rect, c->radii.tl, c->blur_radius);
            break;
        case SOL_CMD_BLIT_SURFACE:
            if (c->color != SOL_COLOR_WHITE && c->rect.w == c->src_rect.w &&
                c->rect.h == c->src_rect.h) {
                sol_blit_tinted(dst, c->rect.x, c->rect.y, c->src_surf, c->src_rect, c->color);
            } else if (c->rect.w == c->src_rect.w && c->rect.h == c->src_rect.h) {
                sol_blit_rect(dst, c->rect.x, c->rect.y, c->src_surf, c->src_rect, c->blend_mode);
            } else {
                sol_blit_scaled(dst, c->rect, c->src_surf, c->src_rect, c->bilinear, c->blend_mode);
            }
            break;
        case SOL_CMD_BLIT_ALPHA_MASK:
            sol_blit_alpha_mask(dst, c->x0, c->y0, c->mask, c->mask_w, c->mask_h, c->mask_stride,
                                c->src_rect, c->color);
            break;
        case SOL_CMD_BLIT_GPU_TEX:
            /* Hardware-native external VRAM texture; ignored in pure CPU software replay */
            break;
        default:
            break;
        }
    }

    dst->clip = base_clip;
}
