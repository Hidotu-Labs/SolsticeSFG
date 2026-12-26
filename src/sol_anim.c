/*
 * SolsticeSFG - Animation Engine (Phase 10.3)
 * Pure C99 integer / 16.16 fixed-point easing, Bezier curves, seekable
 * keyframe tracks, timelines, damped springs, and stagger tweens.
 * SPDX-License-Identifier: Zlib OR MIT
 */

#include "sol_internal.h"

#define SOL__ANIM_ONE SOL_ANIM_FX16_ONE

SOL_PRIVATE int32_t sol__anim_clamp_t(int32_t t) {
    if (t <= 0) {
        return 0;
    }
    if (t >= SOL__ANIM_ONE) {
        return SOL__ANIM_ONE;
    }
    return t;
}

SOL_PRIVATE int32_t sol__anim_mul_fp16(int64_t a, int64_t b) {
    int64_t prod = a * b;
    if (prod >= 0) {
        return (int32_t)((prod + 32768) / SOL__ANIM_ONE);
    }
    return (int32_t)(-(((-prod) + 32768) / SOL__ANIM_ONE));
}

/* Smooth sin(pi/2 * u) for u in [0, 65536], max error < 13 / 65536, exact at 0 and 1 */
SOL_PRIVATE int32_t sol__anim_sin01_fp16(int32_t u) {
    int64_t x;
    int64_t x2;
    int64_t x3;
    int64_t x5;
    int64_t x7;
    int64_t res;

    if (u <= 0) {
        return 0;
    }
    if (u >= SOL__ANIM_ONE) {
        return SOL__ANIM_ONE;
    }

    x = (int64_t)u;
    x2 = (x * x) / SOL__ANIM_ONE;
    x3 = (x2 * x) / SOL__ANIM_ONE;
    x5 = (x3 * x2) / SOL__ANIM_ONE;
    x7 = (x5 * x2) / SOL__ANIM_ONE;
    res = (102944 * x - 42334 * x3 + 5223 * x5 - 297 * x7 + 32768) / SOL__ANIM_ONE;

    if (res < 0) {
        return 0;
    }
    if (res > SOL__ANIM_ONE) {
        return SOL__ANIM_ONE;
    }
    return (int32_t)res;
}

/* sin(2*pi * phase) where phase_fp16 is in 16.16 full cycles */
SOL_PRIVATE int32_t sol__anim_sin_tau_fp16(int32_t phase_fp16) {
    int32_t q = phase_fp16 % SOL__ANIM_ONE;
    if (q < 0) {
        q += SOL__ANIM_ONE;
    }
    if (q <= 16384) {
        return sol__anim_sin01_fp16(q * 4);
    }
    if (q <= 32768) {
        return sol__anim_sin01_fp16((32768 - q) * 4);
    }
    if (q <= 49152) {
        return -sol__anim_sin01_fp16((q - 32768) * 4);
    }
    return -sol__anim_sin01_fp16((SOL__ANIM_ONE - q) * 4);
}

/* 2^exp_fp16 for exp_fp16 <= 0 (returns 16.16 fixed-point in [0, 65536]) */
SOL_PRIVATE int32_t sol__anim_pow2_neg_fp16(int32_t exp_fp16) {
    int32_t mag;
    int32_t k;
    int32_t rem;
    int32_t f;
    int32_t shift;
    int64_t x;
    int64_t x2;
    int64_t x3;
    int64_t x4;
    int64_t x5;
    int64_t p;

    if (exp_fp16 >= 0) {
        return SOL__ANIM_ONE;
    }
    if (exp_fp16 <= -16 * SOL__ANIM_ONE) {
        return 0;
    }

    mag = -exp_fp16;
    k = mag >> 16;
    rem = mag & 0xFFFF;
    f = (rem == 0) ? 0 : (SOL__ANIM_ONE - rem);
    shift = (rem == 0) ? k : (k + 1);
    if (shift >= 18) {
        return 0;
    }

    x = (int64_t)f;
    x2 = (x * x) / SOL__ANIM_ONE;
    x3 = (x2 * x) / SOL__ANIM_ONE;
    x4 = (x3 * x) / SOL__ANIM_ONE;
    x5 = (x4 * x) / SOL__ANIM_ONE;
    p = (int64_t)SOL__ANIM_ONE +
        ((45426 * x + 15743 * x2 + 3638 * x3 + 630 * x4 + 99 * x5 + 32768) / SOL__ANIM_ONE);

    return (int32_t)(p >> shift);
}

SOL_PRIVATE int32_t sol__anim_in_quad(int32_t t) {
    return sol__anim_mul_fp16(t, t);
}

SOL_PRIVATE int32_t sol__anim_in_cubic(int32_t t) {
    return sol__anim_mul_fp16(sol__anim_mul_fp16(t, t), t);
}

SOL_PRIVATE int32_t sol__anim_in_quart(int32_t t) {
    int32_t q = sol__anim_mul_fp16(t, t);
    return sol__anim_mul_fp16(q, q);
}

SOL_PRIVATE int32_t sol__anim_in_sine(int32_t t) {
    return SOL__ANIM_ONE - sol__anim_sin01_fp16(SOL__ANIM_ONE - t);
}

SOL_PRIVATE int32_t sol__anim_in_expo(int32_t t) {
    if (t <= 0) {
        return 0;
    }
    if (t >= SOL__ANIM_ONE) {
        return SOL__ANIM_ONE;
    }
    return sol__anim_pow2_neg_fp16(10 * (t - SOL__ANIM_ONE));
}

SOL_PRIVATE int32_t sol__anim_in_back(int32_t t) {
    /* c1 = 1.70158 (111515), c3 = c1 + 1 (177051) */
    int64_t t2 = sol__anim_mul_fp16(t, t);
    int64_t t3 = sol__anim_mul_fp16(t2, t);
    return sol__anim_mul_fp16(177051, t3) - sol__anim_mul_fp16(111515, t2);
}

SOL_PRIVATE int32_t sol__anim_out_elastic(int32_t t) {
    int32_t decay;
    int32_t wave;
    int32_t phase;

    if (t <= 0) {
        return 0;
    }
    if (t >= SOL__ANIM_ONE) {
        return SOL__ANIM_ONE;
    }
    decay = sol__anim_pow2_neg_fp16(-10 * t);
    phase = (int32_t)(((int64_t)t * 10 - 49152) / 3);
    wave = sol__anim_sin_tau_fp16(phase);
    return SOL__ANIM_ONE + sol__anim_mul_fp16(decay, wave);
}

SOL_PRIVATE int32_t sol__anim_out_bounce(int32_t t) {
    /* n1 = 7.5625 (495616), d1 = 2.75 */
    int64_t u;
    if (t <= 0) {
        return 0;
    }
    if (t >= SOL__ANIM_ONE) {
        return SOL__ANIM_ONE;
    }
    if (t < 23831) {
        return sol__anim_mul_fp16(495616, sol__anim_mul_fp16(t, t));
    }
    if (t < 47662) {
        u = (int64_t)t - 35747;
        return sol__anim_mul_fp16(495616, sol__anim_mul_fp16(u, u)) + 49152;
    }
    if (t < 59578) {
        u = (int64_t)t - 53620;
        return sol__anim_mul_fp16(495616, sol__anim_mul_fp16(u, u)) + 61440;
    }
    u = (int64_t)t - 62557;
    return sol__anim_mul_fp16(495616, sol__anim_mul_fp16(u, u)) + 64512;
}

SOL_PRIVATE int32_t sol__anim_bezier_sample(int32_t p1, int32_t p2, int32_t u) {
    int64_t c = 3 * (int64_t)p1;
    int64_t b = 3 * ((int64_t)p2 - (int64_t)p1) - c;
    int64_t a = (int64_t)SOL__ANIM_ONE - c - b;
    int64_t tmp = sol__anim_mul_fp16(a, u) + b;
    tmp = sol__anim_mul_fp16(tmp, u) + c;
    return sol__anim_mul_fp16(tmp, u);
}

int32_t sol_bezier_eval(sol_bezier_t bezier, int32_t t_fp16) {
    int32_t t = sol__anim_clamp_t(t_fp16);
    int32_t x1 = sol__anim_clamp_t(bezier.x1_fp16);
    int32_t x2 = sol__anim_clamp_t(bezier.x2_fp16);
    int32_t lo = 0;
    int32_t hi = SOL__ANIM_ONE;
    int i;

    if (t <= 0) {
        return 0;
    }
    if (t >= SOL__ANIM_ONE) {
        return SOL__ANIM_ONE;
    }

    for (i = 0; i < 16; ++i) {
        int32_t mid = lo + ((hi - lo) >> 1);
        int32_t x = sol__anim_bezier_sample(x1, x2, mid);
        if (x < t) {
            lo = mid;
        } else {
            hi = mid;
        }
    }
    return sol__anim_bezier_sample(bezier.y1_fp16, bezier.y2_fp16, lo + ((hi - lo) >> 1));
}

int32_t sol_ease_eval(sol_ease_kind_t kind, int32_t t_fp16) {
    int32_t t = sol__anim_clamp_t(t_fp16);

    switch (kind) {
    case SOL_EASE_LINEAR:
        return t;
    case SOL_EASE_HOLD:
        return (t >= SOL__ANIM_ONE) ? SOL__ANIM_ONE : 0;

    case SOL_EASE_IN_QUAD:
        return sol__anim_in_quad(t);
    case SOL_EASE_OUT_QUAD:
        return SOL__ANIM_ONE - sol__anim_in_quad(SOL__ANIM_ONE - t);
    case SOL_EASE_IN_OUT_QUAD:
        if (t < 32768) {
            return sol__anim_in_quad(t * 2) / 2;
        }
        return SOL__ANIM_ONE - sol__anim_in_quad((SOL__ANIM_ONE - t) * 2) / 2;

    case SOL_EASE_IN_CUBIC:
        return sol__anim_in_cubic(t);
    case SOL_EASE_OUT_CUBIC:
        return SOL__ANIM_ONE - sol__anim_in_cubic(SOL__ANIM_ONE - t);
    case SOL_EASE_IN_OUT_CUBIC:
        if (t < 32768) {
            return sol__anim_in_cubic(t * 2) / 2;
        }
        return SOL__ANIM_ONE - sol__anim_in_cubic((SOL__ANIM_ONE - t) * 2) / 2;

    case SOL_EASE_IN_QUART:
        return sol__anim_in_quart(t);
    case SOL_EASE_OUT_QUART:
        return SOL__ANIM_ONE - sol__anim_in_quart(SOL__ANIM_ONE - t);
    case SOL_EASE_IN_OUT_QUART:
        if (t < 32768) {
            return sol__anim_in_quart(t * 2) / 2;
        }
        return SOL__ANIM_ONE - sol__anim_in_quart((SOL__ANIM_ONE - t) * 2) / 2;

    case SOL_EASE_IN_SINE:
        return sol__anim_in_sine(t);
    case SOL_EASE_OUT_SINE:
        return sol__anim_sin01_fp16(t);
    case SOL_EASE_IN_OUT_SINE:
        if (t < 32768) {
            return (SOL__ANIM_ONE - sol__anim_sin01_fp16(SOL__ANIM_ONE - t * 2)) / 2;
        }
        return (SOL__ANIM_ONE + sol__anim_sin01_fp16(t * 2 - SOL__ANIM_ONE)) / 2;

    case SOL_EASE_IN_EXPO:
        return sol__anim_in_expo(t);
    case SOL_EASE_OUT_EXPO:
        return SOL__ANIM_ONE - sol__anim_in_expo(SOL__ANIM_ONE - t);
    case SOL_EASE_IN_OUT_EXPO:
        if (t <= 0) {
            return 0;
        }
        if (t >= SOL__ANIM_ONE) {
            return SOL__ANIM_ONE;
        }
        if (t < 32768) {
            return sol__anim_in_expo(t * 2) / 2;
        }
        return SOL__ANIM_ONE - sol__anim_in_expo((SOL__ANIM_ONE - t) * 2) / 2;

    case SOL_EASE_IN_BACK:
        return sol__anim_in_back(t);
    case SOL_EASE_OUT_BACK:
        return SOL__ANIM_ONE - sol__anim_in_back(SOL__ANIM_ONE - t);
    case SOL_EASE_IN_OUT_BACK: {
        /* c2 = 1.70158 * 1.525 (170060), c2 + 1 (235596) */
        int64_t u;
        int64_t u2;
        if (t < 32768) {
            u = (int64_t)t * 2;
            u2 = sol__anim_mul_fp16(u, u);
            return sol__anim_mul_fp16(u2, sol__anim_mul_fp16(235596, u) - 170060) / 2;
        }
        u = (int64_t)(SOL__ANIM_ONE - t) * 2;
        u2 = sol__anim_mul_fp16(u, u);
        return SOL__ANIM_ONE - sol__anim_mul_fp16(u2, sol__anim_mul_fp16(235596, u) - 170060) / 2;
    }

    case SOL_EASE_IN_ELASTIC:
        return SOL__ANIM_ONE - sol__anim_out_elastic(SOL__ANIM_ONE - t);
    case SOL_EASE_OUT_ELASTIC:
        return sol__anim_out_elastic(t);
    case SOL_EASE_IN_OUT_ELASTIC:
        if (t <= 0) {
            return 0;
        }
        if (t >= SOL__ANIM_ONE) {
            return SOL__ANIM_ONE;
        }
        if (t < 32768) {
            return (SOL__ANIM_ONE - sol__anim_out_elastic(SOL__ANIM_ONE - t * 2)) / 2;
        }
        return (SOL__ANIM_ONE + sol__anim_out_elastic(t * 2 - SOL__ANIM_ONE)) / 2;

    case SOL_EASE_IN_BOUNCE:
        return SOL__ANIM_ONE - sol__anim_out_bounce(SOL__ANIM_ONE - t);
    case SOL_EASE_OUT_BOUNCE:
        return sol__anim_out_bounce(t);
    case SOL_EASE_IN_OUT_BOUNCE:
        if (t < 32768) {
            return (SOL__ANIM_ONE - sol__anim_out_bounce(SOL__ANIM_ONE - t * 2)) / 2;
        }
        return (SOL__ANIM_ONE + sol__anim_out_bounce(t * 2 - SOL__ANIM_ONE)) / 2;

    default:
        return t;
    }
}

int32_t sol_ease_eval_ex(sol_ease_kind_t kind, sol_bezier_t bezier, sol_ease_fn custom,
                         void *user_data, int32_t t_fp16) {
    int32_t t = sol__anim_clamp_t(t_fp16);
    if (kind == SOL_EASE_CUBIC_BEZIER) {
        return sol_bezier_eval(bezier, t);
    }
    if (kind == SOL_EASE_CUSTOM && custom != NULL) {
        return custom(t, user_data);
    }
    return sol_ease_eval(kind, t);
}

/* ============================================================================
 * Value Interpolation Helpers
 * ============================================================================ */

int32_t sol_anim_lerp_i32(int32_t a, int32_t b, int32_t t_fp16) {
    int64_t diff = (int64_t)b - (int64_t)a;
    int64_t delta = diff * (int64_t)t_fp16;
    if (delta >= 0) {
        return (int32_t)((int64_t)a + ((delta + 32768) / SOL__ANIM_ONE));
    }
    return (int32_t)((int64_t)a - (((-delta) + 32768) / SOL__ANIM_ONE));
}

sol_color_t sol_anim_lerp_color(sol_color_t a, sol_color_t b, int32_t t_fp16, bool linear_gamma) {
    int32_t t = sol__anim_clamp_t(t_fp16);
    uint8_t t8 = (uint8_t)(((int64_t)t * 255 + 32768) / SOL__ANIM_ONE);
    return linear_gamma ? sol_color_lerp_linear(a, b, t8) : sol_color_lerp(a, b, t8);
}

sol_point_t sol_anim_lerp_point(sol_point_t a, sol_point_t b, int32_t t_fp16) {
    return SOL_POINT(sol_anim_lerp_i32(a.x, b.x, t_fp16), sol_anim_lerp_i32(a.y, b.y, t_fp16));
}

sol_rect_t sol_anim_lerp_rect(sol_rect_t a, sol_rect_t b, int32_t t_fp16) {
    return SOL_RECT(sol_anim_lerp_i32(a.x, b.x, t_fp16), sol_anim_lerp_i32(a.y, b.y, t_fp16),
                    sol_anim_lerp_i32(a.w, b.w, t_fp16), sol_anim_lerp_i32(a.h, b.h, t_fp16));
}

/* ============================================================================
 * Keyframe Constructors & Stateless Seekable Tracks
 * ============================================================================ */

sol_keyframe_t sol_kf_i32(int64_t time, int32_t val, sol_ease_kind_t ease) {
    sol_keyframe_t kf;
    SOL_MEMSET(&kf, 0, sizeof(kf));
    kf.time = time;
    kf.v0 = val;
    kf.ease = ease;
    return kf;
}

sol_keyframe_t sol_kf_color(int64_t time, sol_color_t color, sol_ease_kind_t ease) {
    sol_keyframe_t kf;
    SOL_MEMSET(&kf, 0, sizeof(kf));
    kf.time = time;
    kf.v0 = (int32_t)color;
    kf.ease = ease;
    return kf;
}

sol_keyframe_t sol_kf_point(int64_t time, sol_point_t pt, sol_ease_kind_t ease) {
    sol_keyframe_t kf;
    SOL_MEMSET(&kf, 0, sizeof(kf));
    kf.time = time;
    kf.v0 = pt.x;
    kf.v1 = pt.y;
    kf.ease = ease;
    return kf;
}

sol_keyframe_t sol_kf_rect(int64_t time, sol_rect_t rect, sol_ease_kind_t ease) {
    sol_keyframe_t kf;
    SOL_MEMSET(&kf, 0, sizeof(kf));
    kf.time = time;
    kf.v0 = rect.x;
    kf.v1 = rect.y;
    kf.v2 = rect.w;
    kf.v3 = rect.h;
    kf.ease = ease;
    return kf;
}

sol_keyframe_t sol_kf_bezier(int64_t time, int32_t val, sol_bezier_t bezier) {
    sol_keyframe_t kf = sol_kf_i32(time, val, SOL_EASE_CUBIC_BEZIER);
    kf.bezier = bezier;
    return kf;
}

sol_keyframe_t sol_kf_custom(int64_t time, int32_t val, sol_ease_fn fn, void *user_data) {
    sol_keyframe_t kf = sol_kf_i32(time, val, SOL_EASE_CUSTOM);
    kf.custom_ease = fn;
    kf.custom_user = user_data;
    return kf;
}

/* Caller guarantees end > start */
SOL_PRIVATE int64_t sol__anim_map_time(int64_t time, int64_t start, int64_t end,
                                       sol_anim_loop_t loop) {
    int64_t dur = end - start;

    if (loop == SOL_ANIM_CLAMP) {
        if (time <= start) {
            return start;
        }
        if (time >= end) {
            return end;
        }
        return time;
    }

    if (loop == SOL_ANIM_WRAP) {
        int64_t rel = (time - start) % dur;
        if (rel < 0) {
            rel += dur;
        }
        return start + rel;
    }

    /* SOL_ANIM_PING_PONG */
    {
        int64_t period = dur * 2;
        int64_t rel = (time - start) % period;
        if (rel < 0) {
            rel += period;
        }
        if (rel > dur) {
            rel = period - rel;
        }
        return start + rel;
    }
}

SOL_PRIVATE int32_t sol__anim_ratio_fp16(int64_t num, int64_t den) {
    if (num <= 0 || den <= 0) {
        return 0;
    }
    if (num >= den) {
        return SOL__ANIM_ONE;
    }
    if (num < (INT64_MAX / SOL__ANIM_ONE)) {
        return (int32_t)((num * SOL__ANIM_ONE) / den);
    }
    return (int32_t)(num / (den / SOL__ANIM_ONE));
}

SOL_PRIVATE bool sol__track_sample_pair(const sol_anim_track_t *track, int64_t time,
                                        const sol_keyframe_t **out_a, const sol_keyframe_t **out_b,
                                        int32_t *out_t_fp16) {
    int64_t start;
    int64_t end;
    int64_t mt;
    size_t lo;
    size_t hi;
    const sol_keyframe_t *a;
    const sol_keyframe_t *b;
    int64_t seg_dur;

    if (track == NULL || track->frames == NULL || track->count == 0u) {
        return false;
    }
    if (track->count == 1u) {
        *out_a = &track->frames[0];
        *out_b = &track->frames[0];
        *out_t_fp16 = 0;
        return true;
    }

    start = track->frames[0].time;
    end = track->frames[track->count - 1u].time;
    if (end <= start) {
        *out_a = &track->frames[0];
        *out_b = &track->frames[0];
        *out_t_fp16 = 0;
        return true;
    }
    mt = sol__anim_map_time(time, start, end, track->loop);

    if (mt <= start) {
        *out_a = &track->frames[0];
        *out_b = &track->frames[0];
        *out_t_fp16 = 0;
        return true;
    }
    if (mt >= end) {
        *out_a = &track->frames[track->count - 1u];
        *out_b = &track->frames[track->count - 1u];
        *out_t_fp16 = 0;
        return true;
    }

    lo = 0u;
    hi = track->count - 1u;
    while (lo + 1u < hi) {
        size_t mid = lo + ((hi - lo) >> 1);
        if (track->frames[mid].time <= mt) {
            lo = mid;
        } else {
            hi = mid;
        }
    }

    a = &track->frames[lo];
    b = &track->frames[lo + 1u];
    seg_dur = b->time - a->time;
    *out_a = a;
    *out_b = b;

    if (seg_dur <= 0 || a->ease == SOL_EASE_HOLD) {
        *out_t_fp16 = 0;
    } else {
        int32_t local_t = sol__anim_ratio_fp16(mt - a->time, seg_dur);
        *out_t_fp16 = sol_ease_eval_ex(a->ease, a->bezier, a->custom_ease, a->custom_user, local_t);
    }
    return true;
}

sol_status_t sol_track_init(sol_anim_track_t *track, const sol_keyframe_t *frames, size_t count,
                            sol_anim_val_kind_t val_kind, sol_anim_loop_t loop) {
    size_t i;
    if (track == NULL || frames == NULL || count == 0u) {
        return SOL_ERR_INVALID_ARG;
    }
    for (i = 1u; i < count; ++i) {
        if (frames[i].time < frames[i - 1u].time) {
            return SOL_ERR_INVALID_ARG;
        }
    }
    track->frames = frames;
    track->count = count;
    track->val_kind = val_kind;
    track->loop = loop;
    track->linear_gamma = false;
    return SOL_OK;
}

int32_t sol_track_eval_i32(const sol_anim_track_t *track, int64_t time) {
    const sol_keyframe_t *a;
    const sol_keyframe_t *b;
    int32_t t = 0;
    if (!sol__track_sample_pair(track, time, &a, &b, &t)) {
        return 0;
    }
    return sol_anim_lerp_i32(a->v0, b->v0, t);
}

sol_color_t sol_track_eval_color(const sol_anim_track_t *track, int64_t time) {
    const sol_keyframe_t *a;
    const sol_keyframe_t *b;
    int32_t t = 0;
    if (!sol__track_sample_pair(track, time, &a, &b, &t)) {
        return SOL_COLOR_TRANSPARENT;
    }
    return sol_anim_lerp_color((sol_color_t)a->v0, (sol_color_t)b->v0, t, track->linear_gamma);
}

sol_point_t sol_track_eval_point(const sol_anim_track_t *track, int64_t time) {
    const sol_keyframe_t *a;
    const sol_keyframe_t *b;
    int32_t t = 0;
    if (!sol__track_sample_pair(track, time, &a, &b, &t)) {
        return SOL_POINT(0, 0);
    }
    return sol_anim_lerp_point(SOL_POINT(a->v0, a->v1), SOL_POINT(b->v0, b->v1), t);
}

sol_rect_t sol_track_eval_rect(const sol_anim_track_t *track, int64_t time) {
    const sol_keyframe_t *a;
    const sol_keyframe_t *b;
    int32_t t = 0;
    if (!sol__track_sample_pair(track, time, &a, &b, &t)) {
        return SOL_RECT(0, 0, 0, 0);
    }
    return sol_anim_lerp_rect(SOL_RECT(a->v0, a->v1, a->v2, a->v3),
                              SOL_RECT(b->v0, b->v1, b->v2, b->v3), t);
}

/* ============================================================================
 * Multi-Track Timeline Playback Head
 * ============================================================================ */

void sol_timeline_init(sol_timeline_t *tl, int64_t duration, sol_anim_loop_t loop) {
    if (tl == NULL) {
        return;
    }
    tl->time = 0;
    tl->duration = (duration > 0) ? duration : 0;
    tl->speed_fp16 = SOL__ANIM_ONE;
    tl->loop = loop;
    tl->playing = false;
}

void sol_timeline_play(sol_timeline_t *tl) {
    if (tl != NULL) {
        tl->playing = true;
    }
}

void sol_timeline_pause(sol_timeline_t *tl) {
    if (tl != NULL) {
        tl->playing = false;
    }
}

void sol_timeline_reset(sol_timeline_t *tl) {
    if (tl != NULL) {
        tl->time = 0;
    }
}

void sol_timeline_seek(sol_timeline_t *tl, int64_t time) {
    if (tl == NULL) {
        return;
    }
    tl->time = (tl->duration > 0) ? sol__anim_map_time(time, 0, tl->duration, tl->loop) : 0;
}

int64_t sol_timeline_step(sol_timeline_t *tl, int64_t dt) {
    int64_t scaled;
    int64_t next_t;

    if (tl == NULL) {
        return 0;
    }
    if (!tl->playing || tl->duration <= 0 || dt <= 0) {
        return tl->time;
    }

    scaled = (dt * (int64_t)tl->speed_fp16) / SOL__ANIM_ONE;
    next_t = tl->time + scaled;

    if (tl->loop == SOL_ANIM_CLAMP) {
        if (next_t >= tl->duration) {
            tl->time = tl->duration;
            tl->playing = false;
        } else if (next_t <= 0) {
            tl->time = 0;
            tl->playing = false;
        } else {
            tl->time = next_t;
        }
    } else if (tl->loop == SOL_ANIM_PING_PONG) {
        int64_t period = tl->duration * 2;
        int64_t rel = next_t % period;
        if (rel < 0) {
            rel += period;
        }
        if (rel > tl->duration) {
            tl->time = period - rel;
            tl->speed_fp16 = -tl->speed_fp16;
        } else {
            tl->time = rel;
            if (rel == tl->duration && tl->speed_fp16 > 0) {
                tl->speed_fp16 = -tl->speed_fp16;
            } else if (rel == 0 && tl->speed_fp16 < 0) {
                tl->speed_fp16 = -tl->speed_fp16;
            }
        }
    } else {
        tl->time = sol__anim_map_time(next_t, 0, tl->duration, tl->loop);
    }
    return tl->time;
}

/* ============================================================================
 * Damped Harmonic Spring Physics (Velocity-Preserving Retargeting)
 * ============================================================================ */

void sol_spring_init(sol_spring_t *s, int32_t initial_fp16, int32_t stiffness, int32_t damping) {
    if (s == NULL) {
        return;
    }
    s->value_fp16 = initial_fp16;
    s->velocity_fp16 = 0;
    s->target_fp16 = initial_fp16;
    s->stiffness_fp16 = (stiffness > 0) ? (stiffness * SOL__ANIM_ONE) : (180 * SOL__ANIM_ONE);
    s->damping_fp16 = (damping >= 0) ? (damping * SOL__ANIM_ONE) : (22 * SOL__ANIM_ONE);
    s->precision_fp16 = 64;
    s->settled = true;
}

void sol_spring_retarget(sol_spring_t *s, int32_t target_fp16) {
    if (s == NULL) {
        return;
    }
    if (s->target_fp16 != target_fp16) {
        s->target_fp16 = target_fp16;
        s->settled = false;
    }
}

void sol_spring_snap(sol_spring_t *s, int32_t value_fp16) {
    if (s == NULL) {
        return;
    }
    s->value_fp16 = value_fp16;
    s->target_fp16 = value_fp16;
    s->velocity_fp16 = 0;
    s->settled = true;
}

int32_t sol_spring_step(sol_spring_t *s, uint32_t dt_ms) {
    uint32_t rem;

    if (s == NULL) {
        return 0;
    }
    if (s->settled || dt_ms == 0u) {
        return s->value_fp16;
    }

    rem = (dt_ms > 200u) ? 200u : dt_ms;
    while (rem > 0u) {
        uint32_t step = (rem > 4u) ? 4u : rem;
        int64_t diff = (int64_t)s->value_fp16 - (int64_t)s->target_fp16;
        int64_t f_spring = -((int64_t)s->stiffness_fp16 * diff);
        int64_t f_damp = -((int64_t)s->damping_fp16 * (int64_t)s->velocity_fp16);
        int64_t accel = (f_spring + f_damp) / SOL__ANIM_ONE;
        int64_t dv = (accel * (int64_t)step) / 1000;
        int64_t next_v = (int64_t)s->velocity_fp16 + dv;
        int64_t dp = (next_v * (int64_t)step) / 1000;
        int64_t next_p = (int64_t)s->value_fp16 + dp;

        s->velocity_fp16 = (int32_t)next_v;
        s->value_fp16 = (int32_t)next_p;
        rem -= step;

        {
            int64_t adiff = (int64_t)s->value_fp16 - (int64_t)s->target_fp16;
            int64_t avel = (int64_t)s->velocity_fp16;
            if (adiff < 0) {
                adiff = -adiff;
            }
            if (avel < 0) {
                avel = -avel;
            }
            if (adiff <= (int64_t)s->precision_fp16 && avel <= (int64_t)s->precision_fp16) {
                s->value_fp16 = s->target_fp16;
                s->velocity_fp16 = 0;
                s->settled = true;
                break;
            }
        }
    }
    return s->value_fp16;
}

bool sol_spring_is_settled(const sol_spring_t *s) {
    return (s != NULL) ? s->settled : true;
}

/* ============================================================================
 * One-Shot / Stagger Tween
 * ============================================================================ */

void sol_tween_init(sol_tween_t *tw, int64_t delay, int64_t duration, sol_ease_kind_t ease,
                    sol_anim_loop_t loop) {
    if (tw == NULL) {
        return;
    }
    SOL_MEMSET(tw, 0, sizeof(*tw));
    tw->delay = (delay > 0) ? delay : 0;
    tw->duration = (duration > 0) ? duration : 1;
    tw->ease = ease;
    tw->loop = loop;
    tw->playing = true;
}

void sol_tween_restart(sol_tween_t *tw) {
    if (tw == NULL) {
        return;
    }
    tw->elapsed = 0;
    tw->finished = false;
    tw->playing = true;
}

int32_t sol_tween_eval(const sol_tween_t *tw) {
    int64_t active;
    int64_t mapped;
    int32_t norm_t;

    if (tw == NULL) {
        return 0;
    }
    if (tw->elapsed <= tw->delay) {
        return 0;
    }
    active = tw->elapsed - tw->delay;
    if (tw->loop == SOL_ANIM_CLAMP && active >= tw->duration) {
        return sol_ease_eval_ex(tw->ease, tw->bezier, tw->custom_ease, tw->custom_user,
                                SOL__ANIM_ONE);
    }
    mapped = sol__anim_map_time(active, 0, tw->duration, tw->loop);
    norm_t = sol__anim_ratio_fp16(mapped, tw->duration);
    return sol_ease_eval_ex(tw->ease, tw->bezier, tw->custom_ease, tw->custom_user, norm_t);
}

int32_t sol_tween_step(sol_tween_t *tw, int64_t dt) {
    if (tw == NULL) {
        return 0;
    }
    if (tw->playing && !tw->finished && dt > 0) {
        tw->elapsed += dt;
        if (tw->loop == SOL_ANIM_CLAMP && tw->elapsed >= tw->delay + tw->duration) {
            tw->elapsed = tw->delay + tw->duration;
            tw->finished = true;
            tw->playing = false;
        }
    }
    return sol_tween_eval(tw);
}

int32_t sol_tween_lerp_i32(const sol_tween_t *tw, int32_t from, int32_t to) {
    return sol_anim_lerp_i32(from, to, sol_tween_eval(tw));
}

sol_color_t sol_tween_lerp_color(const sol_tween_t *tw, sol_color_t from, sol_color_t to,
                                 bool linear_gamma) {
    return sol_anim_lerp_color(from, to, sol_tween_eval(tw), linear_gamma);
}
