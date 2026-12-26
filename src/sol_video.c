/*
 * SolsticeSFG - Video Pipeline Interface & YUV->ARGB8888 (Phase 10.4)
 * Pure C99 integer fixed-point conversion with optional MT band splitting,
 * A/V clock synchronization hooks, and zero-copy GPU texture command helper.
 * SPDX-License-Identifier: Zlib OR MIT
 */

#include "sol_internal.h"

typedef struct sol__yuv_coeffs {
    int32_t y_off;
    int32_t y_scale;
    int32_t cr_r;
    int32_t cb_g;
    int32_t cr_g;
    int32_t cb_b;
} sol__yuv_coeffs_t;

SOL_PRIVATE sol__yuv_coeffs_t sol__vid_get_coeffs(sol_yuv_colorspace_t cs) {
    sol__yuv_coeffs_t c;
    switch (cs) {
    case SOL_YUV_BT601_FULL:
        c.y_off = 0;
        c.y_scale = 65536;
        c.cr_r = 91881;
        c.cb_g = 22554;
        c.cr_g = 46802;
        c.cb_b = 116130;
        return c;
    case SOL_YUV_BT709_LIMITED:
        c.y_off = 16;
        c.y_scale = 76309;
        c.cr_r = 117489;
        c.cb_g = 13975;
        c.cr_g = 34925;
        c.cb_b = 138438;
        return c;
    case SOL_YUV_BT709_FULL:
        c.y_off = 0;
        c.y_scale = 65536;
        c.cr_r = 103206;
        c.cb_g = 12276;
        c.cr_g = 30679;
        c.cb_b = 121609;
        return c;
    case SOL_YUV_BT601_LIMITED:
    default:
        c.y_off = 16;
        c.y_scale = 76309;
        c.cr_r = 104597;
        c.cb_g = 25675;
        c.cr_g = 53279;
        c.cb_b = 132201;
        return c;
    }
}

SOL_PRIVATE int32_t sol__vid_div65536_round(int64_t x) {
    if (x >= 0) {
        return (int32_t)((x + 32768) / 65536);
    }
    return (int32_t)(-(((-x) + 32768) / 65536));
}

SOL_PRIVATE uint32_t sol__vid_yuv_to_argb(uint8_t yv, uint8_t cbv, uint8_t crv,
                                          const sol__yuv_coeffs_t *c) {
    int64_t ys = (int64_t)((int32_t)yv - c->y_off) * (int64_t)c->y_scale;
    int64_t cb = (int64_t)cbv - 128;
    int64_t cr = (int64_t)crv - 128;
    int32_t r = sol__vid_div65536_round(ys + (int64_t)c->cr_r * cr);
    int32_t g = sol__vid_div65536_round(ys - (int64_t)c->cb_g * cb - (int64_t)c->cr_g * cr);
    int32_t b = sol__vid_div65536_round(ys + (int64_t)c->cb_b * cb);

    if (r < 0) {
        r = 0;
    } else if (r > 255) {
        r = 255;
    }
    if (g < 0) {
        g = 0;
    } else if (g > 255) {
        g = 255;
    }
    if (b < 0) {
        b = 0;
    } else if (b > 255) {
        b = 255;
    }
    return SOL_RGB(r, g, b);
}

typedef struct sol__vid_conv_ctx {
    const sol_video_frame_t *frame;
    sol_surface_t *dst;
    int32_t w;
    sol__yuv_coeffs_t coeffs;
} sol__vid_conv_ctx_t;

SOL_PRIVATE void sol__vid_conv_rows(int32_t y_start, int32_t y_end, void *user) {
    const sol__vid_conv_ctx_t *ctx = (const sol__vid_conv_ctx_t *)user;
    const sol_video_frame_t *f = ctx->frame;
    int32_t w = ctx->w;
    int32_t y;
    int32_t x;

    for (y = y_start; y < y_end; ++y) {
        uint32_t *d_row = ctx->dst->pixels + (size_t)y * (size_t)ctx->dst->stride;

        if (f->fmt == SOL_VFMT_ARGB8888) {
            const uint8_t *s_row = f->planes[0] + (size_t)y * (size_t)f->strides[0];
            SOL_MEMCPY(d_row, s_row, (size_t)w * sizeof(uint32_t));
        } else if (f->fmt == SOL_VFMT_I420) {
            const uint8_t *y_row = f->planes[0] + (size_t)y * (size_t)f->strides[0];
            int32_t cy = y >> 1;
            const uint8_t *u_row = f->planes[1] + (size_t)cy * (size_t)f->strides[1];
            const uint8_t *v_row = f->planes[2] + (size_t)cy * (size_t)f->strides[2];
            for (x = 0; x < w; ++x) {
                int32_t cx = x >> 1;
                d_row[x] = sol__vid_yuv_to_argb(y_row[x], u_row[cx], v_row[cx], &ctx->coeffs);
            }
        } else if (f->fmt == SOL_VFMT_NV12 || f->fmt == SOL_VFMT_NV21) {
            const uint8_t *y_row = f->planes[0] + (size_t)y * (size_t)f->strides[0];
            const uint8_t *uv_row = f->planes[1] + (size_t)(y >> 1) * (size_t)f->strides[1];
            bool is_nv12 = (f->fmt == SOL_VFMT_NV12);
            for (x = 0; x < w; ++x) {
                size_t uv_i = (size_t)(x >> 1) * 2u;
                uint8_t cb = is_nv12 ? uv_row[uv_i] : uv_row[uv_i + 1u];
                uint8_t cr = is_nv12 ? uv_row[uv_i + 1u] : uv_row[uv_i];
                d_row[x] = sol__vid_yuv_to_argb(y_row[x], cb, cr, &ctx->coeffs);
            }
        } else if (f->fmt == SOL_VFMT_YUY2) {
            const uint8_t *s_row = f->planes[0] + (size_t)y * (size_t)f->strides[0];
            for (x = 0; x + 1 < w; x += 2) {
                size_t pi = (size_t)(x >> 1) * 4u;
                uint8_t u = s_row[pi + 1u];
                uint8_t v = s_row[pi + 3u];
                d_row[x] = sol__vid_yuv_to_argb(s_row[pi], u, v, &ctx->coeffs);
                d_row[x + 1] = sol__vid_yuv_to_argb(s_row[pi + 2u], u, v, &ctx->coeffs);
            }
            if ((w & 1) != 0) {
                size_t pi = (size_t)((w - 1) >> 1) * 4u;
                d_row[w - 1] =
                    sol__vid_yuv_to_argb(s_row[pi], s_row[pi + 1u], s_row[pi + 3u], &ctx->coeffs);
            }
        }
    }
}

sol_status_t sol_video_convert_to_surface(const sol_video_frame_t *frame, sol_surface_t *dst) {
    sol__vid_conv_ctx_t ctx;
    int32_t w;
    int32_t h;

    if (frame == NULL || dst == NULL || dst->pixels == NULL || frame->width <= 0 ||
        frame->height <= 0 || dst->width <= 0 || dst->height <= 0) {
        return SOL_ERR_INVALID_ARG;
    }

    w = SOL_MIN(frame->width, dst->width);
    h = SOL_MIN(frame->height, dst->height);

    if (frame->fmt == SOL_VFMT_ARGB8888) {
        if (frame->planes[0] == NULL || frame->strides[0] < w * 4) {
            return SOL_ERR_INVALID_ARG;
        }
    } else if (frame->fmt == SOL_VFMT_I420) {
        int32_t cw = (w + 1) >> 1;
        if (frame->planes[0] == NULL || frame->planes[1] == NULL || frame->planes[2] == NULL ||
            frame->strides[0] < w || frame->strides[1] < cw || frame->strides[2] < cw) {
            return SOL_ERR_INVALID_ARG;
        }
    } else if (frame->fmt == SOL_VFMT_NV12 || frame->fmt == SOL_VFMT_NV21) {
        int32_t uv_min = ((w + 1) >> 1) * 2;
        if (frame->planes[0] == NULL || frame->planes[1] == NULL || frame->strides[0] < w ||
            frame->strides[1] < uv_min) {
            return SOL_ERR_INVALID_ARG;
        }
    } else if (frame->fmt == SOL_VFMT_YUY2) {
        int32_t row_min = ((w + 1) >> 1) * 4;
        if (frame->planes[0] == NULL || frame->strides[0] < row_min) {
            return SOL_ERR_INVALID_ARG;
        }
    } else {
        return SOL_ERR_INVALID_ARG;
    }

    ctx.frame = frame;
    ctx.dst = dst;
    ctx.w = w;
    ctx.coeffs = sol__vid_get_coeffs(frame->colorspace);

    if ((int64_t)w * (int64_t)h >= 65536 && h >= 128) {
        sol_mt_parallel_for(0, h, 16, sol__vid_conv_rows, &ctx);
    } else {
        sol__vid_conv_rows(0, h, &ctx);
    }
    return SOL_OK;
}

sol_status_t sol_video_frame_record(sol_cmd_list_t *cmds, const sol_video_frame_t *frame,
                                    sol_rect_t dst_rect, bool bilinear) {
    if (cmds == NULL || frame == NULL || frame->width <= 0 || frame->height <= 0 ||
        dst_rect.w <= 0 || dst_rect.h <= 0) {
        return SOL_ERR_INVALID_ARG;
    }
    if (frame->native_tex_handle == 0u) {
        return SOL_ERR_INVALID_ARG;
    }
    sol_cmd_blit_gpu_tex(cmds, dst_rect, frame->native_tex_handle,
                         SOL_RECT(0, 0, frame->width, frame->height), frame->width, frame->height,
                         SOL_COLOR_WHITE, bilinear, SOL_BLEND_NONE);
    return SOL_OK;
}

/* ============================================================================
 * A/V Clock Synchronization Helpers
 * ============================================================================ */

void sol_video_sync_init(sol_video_sync_t *sync) {
    if (sync == NULL) {
        return;
    }
    SOL_MEMSET(sync, 0, sizeof(*sync));
    sync->speed_fp16 = SOL_ANIM_FX16_ONE;
    sync->drop_threshold_us = 40000; /* 40 ms late -> drop */
    sync->max_lead_us = 2000;        /* 2 ms early -> wait */
}

void sol_video_sync_set_audio_clock(sol_video_sync_t *sync, int64_t audio_pts_us) {
    if (sync != NULL) {
        sync->clock_us = audio_pts_us;
    }
}

int64_t sol_video_sync_step(sol_video_sync_t *sync, int64_t dt_us) {
    if (sync == NULL) {
        return 0;
    }
    if (dt_us > 0) {
        sync->clock_us += (dt_us * (int64_t)sync->speed_fp16) / (int64_t)SOL_ANIM_FX16_ONE;
    }
    return sync->clock_us;
}

sol_video_action_t sol_video_sync_decide(sol_video_sync_t *sync, int64_t frame_pts_us) {
    int64_t diff_us;
    if (sync == NULL) {
        return SOL_VIDEO_PRESENT;
    }
    diff_us = frame_pts_us - sync->clock_us;
    if (diff_us > sync->max_lead_us) {
        return SOL_VIDEO_WAIT;
    }
    if (diff_us < -sync->drop_threshold_us) {
        sync->dropped_frames++;
        return SOL_VIDEO_DROP;
    }
    sync->presented_frames++;
    return SOL_VIDEO_PRESENT;
}
