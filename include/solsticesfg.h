/*
 * SolsticeSFG - Solstice Single-File Graphics Library
 * Copyright (c) 2026 Equinox-Collective (ewasion137) + Hidotu-Labs (Offhito)
 * SPDX-License-Identifier: Zlib OR MIT
 */

#ifndef SOLSTICESFG_H
#define SOLSTICESFG_H

#if defined(_MSC_VER) && !defined(_CRT_SECURE_NO_WARNINGS)
    #define _CRT_SECURE_NO_WARNINGS
#endif

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifndef SOL_FREESTANDING
    #if !defined(SOL_MALLOC) || !defined(SOL_REALLOC) || !defined(SOL_FREE)
        #include <stdlib.h>
    #endif
    #if !defined(SOL_MEMCPY) || !defined(SOL_MEMSET) || !defined(SOL_MEMMOVE) ||                   \
        !defined(SOL_MEMCMP)
        #include <string.h>
    #endif
#endif

#ifdef __cplusplus
extern "C" {
#endif

#define SOL_VERSION_MAJOR 1
#define SOL_VERSION_MINOR 1
#define SOL_VERSION_PATCH 1

/* Symbol visibility for shared library builds */
#ifndef SOL_API
    #ifdef SOL_BUILD_SHARED
        #if defined(_WIN32) || defined(__CYGWIN__)
            #define SOL_API __declspec(dllexport)
        #elif defined(__GNUC__) && __GNUC__ >= 4
            #define SOL_API __attribute__((visibility("default")))
        #else
            #define SOL_API extern
        #endif
    #else
        #define SOL_API extern
    #endif
#endif

/* ARGB8888 Color Helpers (0xAARRGGBB) */
typedef uint32_t sol_color_t;

#define SOL_ARGB(a, r, g, b)                                                                       \
    ((((sol_color_t)(uint8_t)(a)) << 24) | (((sol_color_t)(uint8_t)(r)) << 16) |                   \
     (((sol_color_t)(uint8_t)(g)) << 8) | ((sol_color_t)(uint8_t)(b)))

#define SOL_RGB(r, g, b) SOL_ARGB(0xFFu, (r), (g), (b))

#define SOL_COLOR_A(c) ((uint8_t)(((c) >> 24) & 0xFFu))
#define SOL_COLOR_R(c) ((uint8_t)(((c) >> 16) & 0xFFu))
#define SOL_COLOR_G(c) ((uint8_t)(((c) >> 8) & 0xFFu))
#define SOL_COLOR_B(c) ((uint8_t)((c) & 0xFFu))

/* Built-in Color Constants */
#define SOL_COLOR_TRANSPARENT ((sol_color_t)0x00000000u)
#define SOL_COLOR_BLACK ((sol_color_t)0xFF000000u)
#define SOL_COLOR_WHITE ((sol_color_t)0xFFFFFFFFu)
#define SOL_COLOR_RED ((sol_color_t)0xFFFF0000u)
#define SOL_COLOR_GREEN ((sol_color_t)0xFF00FF00u)
#define SOL_COLOR_BLUE ((sol_color_t)0xFF0000FFu)
#define SOL_COLOR_YELLOW ((sol_color_t)0xFFFFFF00u)
#define SOL_COLOR_CYAN ((sol_color_t)0xFF00FFFFu)
#define SOL_COLOR_MAGENTA ((sol_color_t)0xFFFF00FFu)
#define SOL_COLOR_ORANGE ((sol_color_t)0xFFFF8800u)
#define SOL_COLOR_GRAY ((sol_color_t)0xFF808080u)
#define SOL_COLOR_DARK_GRAY ((sol_color_t)0xFF303030u)
#define SOL_COLOR_LIGHT_GRAY ((sol_color_t)0xFFC0C0C0u)

typedef enum sol_blend_mode {
    SOL_BLEND_NONE = 0, /* Direct overwrite (ignores dst, copies src as-is) */
    SOL_BLEND_SRC_OVER, /* Standard Porter-Duff alpha compositing */
    SOL_BLEND_SRC_IN,
    SOL_BLEND_SRC_OUT,
    SOL_BLEND_SRC_ATOP,
    SOL_BLEND_DST_OVER,
    SOL_BLEND_ADD,      /* Additive glow */
    SOL_BLEND_MULTIPLY, /* Darkening multiply blended by src alpha */
    SOL_BLEND_SCREEN,   /* Lightening screen blended by src alpha */
    SOL_BLEND_OVERLAY   /* Contrast overlay blended by src alpha */
} sol_blend_mode_t;

typedef struct sol_gradient_stop {
    uint8_t pos; /* 0..255 */
    sol_color_t color;
} sol_gradient_stop_t;

typedef enum sol_status {
    SOL_OK = 0,
    SOL_ERR_INVALID_ARG = -1,
    SOL_ERR_OUT_OF_BOUNDS = -2
} sol_status_t;

typedef struct sol_rect {
    int32_t x;
    int32_t y;
    int32_t w;
    int32_t h;
} sol_rect_t;

#define SOL_RECT(x, y, w, h) ((sol_rect_t){(x), (y), (w), (h)})
#define SOL_SQUARE(x, y, s) ((sol_rect_t){(x), (y), (s), (s)})

typedef struct sol_surface {
    uint32_t *pixels;
    int32_t width;
    int32_t height;
    int32_t stride; /* Row stride in pixels (>= width) */
    sol_rect_t clip;
} sol_surface_t;

typedef struct sol_point {
    int32_t x;
    int32_t y;
} sol_point_t;

typedef struct sol_size {
    int32_t w;
    int32_t h;
} sol_size_t;

#define SOL_POINT(x, y) ((sol_point_t){(x), (y)})
#define SOL_SIZE(w, h) ((sol_size_t){(w), (h)})

#define SOL_CLIP_STACK_MAX 32
#define SOL_DIRTY_MAX_RECTS 32

typedef struct sol_clip_stack {
    sol_rect_t rects[SOL_CLIP_STACK_MAX];
    int32_t depth;
} sol_clip_stack_t;

typedef struct sol_dirty_tracker {
    sol_rect_t rects[SOL_DIRTY_MAX_RECTS];
    int32_t count;
    sol_rect_t bounds;
    bool full_redraw;
} sol_dirty_tracker_t;

typedef struct sol_corner_radii {
    int32_t tl;
    int32_t tr;
    int32_t br;
    int32_t bl;
} sol_corner_radii_t;

#define SOL_CORNERS(tl, tr, br, bl) ((sol_corner_radii_t){(tl), (tr), (br), (bl)})

typedef enum sol_line_cap { SOL_CAP_BUTT = 0, SOL_CAP_ROUND, SOL_CAP_SQUARE } sol_line_cap_t;

/* Core & Surface Management */
SOL_API const char *sol_version_string(void);

SOL_API sol_status_t sol_surface_init(sol_surface_t *surf, uint32_t *pixels, int32_t width,
                                      int32_t height, int32_t stride);
SOL_API void sol_surface_set_clip(sol_surface_t *surf, sol_rect_t clip);
SOL_API void sol_surface_reset_clip(sol_surface_t *surf);
SOL_API sol_status_t sol_surface_subview(sol_surface_t *dst, const sol_surface_t *src,
                                         sol_rect_t region);
SOL_API void sol_clip_intersect(sol_surface_t *surf, sol_rect_t rect);
SOL_API void sol_clip_stack_init(sol_clip_stack_t *stack);
SOL_API sol_status_t sol_push_clip(sol_surface_t *surf, sol_clip_stack_t *stack, sol_rect_t rect);
SOL_API sol_status_t sol_pop_clip(sol_surface_t *surf, sol_clip_stack_t *stack);

/* Dirty Rectangle Tracker */
SOL_API sol_status_t sol_dirty_init(sol_dirty_tracker_t *dt, int32_t width, int32_t height);
SOL_API void sol_dirty_reset(sol_dirty_tracker_t *dt);
SOL_API void sol_dirty_mark_all(sol_dirty_tracker_t *dt);
SOL_API void sol_dirty_add(sol_dirty_tracker_t *dt, sol_rect_t rect);
SOL_API bool sol_dirty_is_empty(const sol_dirty_tracker_t *dt);
SOL_API sol_rect_t sol_dirty_bounding_box(const sol_dirty_tracker_t *dt);

/* Geometry Helpers */
SOL_API sol_rect_t sol_rect_intersect(sol_rect_t a, sol_rect_t b);
SOL_API sol_rect_t sol_rect_union(sol_rect_t a, sol_rect_t b);
SOL_API sol_rect_t sol_rect_inset(sol_rect_t rect, int32_t dx, int32_t dy);
SOL_API bool sol_rect_contains_point(sol_rect_t rect, int32_t x, int32_t y);
SOL_API bool sol_rect_equals(sol_rect_t a, sol_rect_t b);

/* Color & Blending */
SOL_API sol_color_t sol_color_with_alpha(sol_color_t color, uint8_t alpha);
SOL_API sol_color_t sol_color_lerp(sol_color_t a, sol_color_t b, uint8_t t);
SOL_API sol_color_t sol_color_lerp_linear(sol_color_t a, sol_color_t b, uint8_t t);
SOL_API sol_color_t sol_color_blend(sol_color_t dst, sol_color_t src);
SOL_API sol_color_t sol_color_blend_mode(sol_color_t dst, sol_color_t src, sol_blend_mode_t mode);

/* Core Pixel Operations */
SOL_API void sol_clear(sol_surface_t *surf, sol_color_t color);
SOL_API void sol_put_pixel(sol_surface_t *surf, int32_t x, int32_t y, sol_color_t color);
SOL_API void sol_blend_pixel(sol_surface_t *surf, int32_t x, int32_t y, sol_color_t color);
SOL_API sol_color_t sol_get_pixel(const sol_surface_t *surf, int32_t x, int32_t y);

/* Premultiplied Alpha */
SOL_API sol_color_t sol_color_premul(sol_color_t color);
SOL_API sol_color_t sol_color_unpremul(sol_color_t premul_color);
SOL_API sol_color_t sol_color_blend_premul(sol_color_t dst_pm, sol_color_t src_pm);

/* Lines */
SOL_API void sol_draw_hline(sol_surface_t *surf, int32_t x, int32_t y, int32_t len,
                            sol_color_t color);
SOL_API void sol_draw_vline(sol_surface_t *surf, int32_t x, int32_t y, int32_t len,
                            sol_color_t color);
SOL_API void sol_draw_line(sol_surface_t *surf, int32_t x0, int32_t y0, int32_t x1, int32_t y1,
                           sol_color_t color);

/* Gamma & Color Spaces */
SOL_API uint16_t sol_srgb_to_linear(uint8_t srgb);
SOL_API uint8_t sol_linear_to_srgb(uint16_t linear);

SOL_API sol_color_t sol_color_from_hsv(uint16_t hue_deg, uint8_t sat, uint8_t val, uint8_t alpha);
SOL_API void sol_color_to_hsv(sol_color_t color, uint16_t *out_hue, uint8_t *out_sat,
                              uint8_t *out_val);
SOL_API sol_color_t sol_color_from_hsl(uint16_t hue_deg, uint8_t sat, uint8_t light, uint8_t alpha);
SOL_API void sol_color_to_hsl(sol_color_t color, uint16_t *out_hue, uint8_t *out_sat,
                              uint8_t *out_light);

SOL_API sol_status_t sol_color_from_hex(const char *hex, sol_color_t *out_color);
SOL_API sol_status_t sol_color_to_hex(sol_color_t color, char *out_buf, size_t buf_size,
                                      bool include_alpha);

SOL_API uint8_t sol_color_luminance(sol_color_t color);
SOL_API uint32_t sol_color_contrast_x100(sol_color_t a, sol_color_t b);

/* Advanced Pixel & Gradient Blending */
SOL_API void sol_blend_pixel_mode(sol_surface_t *surf, int32_t x, int32_t y, sol_color_t color,
                                  sol_blend_mode_t mode);
SOL_API void sol_fill_rect_blend(sol_surface_t *surf, sol_rect_t rect, sol_color_t color,
                                 sol_blend_mode_t mode);

SOL_API sol_color_t sol_gradient_eval(const sol_gradient_stop_t *stops, size_t count, uint8_t t,
                                      bool linear_gamma);
SOL_API void sol_fill_rect_gradient_linear(sol_surface_t *surf, sol_rect_t rect, int32_t x0,
                                           int32_t y0, int32_t x1, int32_t y1,
                                           const sol_gradient_stop_t *stops, size_t stop_count,
                                           bool linear_gamma);
SOL_API void sol_fill_rect_gradient_radial(sol_surface_t *surf, sol_rect_t rect, int32_t cx,
                                           int32_t cy, int32_t radius,
                                           const sol_gradient_stop_t *stops, size_t stop_count,
                                           bool linear_gamma);
SOL_API void sol_fill_rect_gradient_4(sol_surface_t *surf, sol_rect_t rect, sol_color_t tl,
                                      sol_color_t tr, sol_color_t br, sol_color_t bl);

/* Rectangles, Squares & Gradients */
SOL_API void sol_fill_rect(sol_surface_t *surf, sol_rect_t rect, sol_color_t color);
SOL_API void sol_draw_rect(sol_surface_t *surf, sol_rect_t rect, sol_color_t color);
SOL_API void sol_draw_rect_thick(sol_surface_t *surf, sol_rect_t rect, int32_t thickness,
                                 sol_color_t color);
SOL_API void sol_fill_rect_gradient_v(sol_surface_t *surf, sol_rect_t rect, sol_color_t top,
                                      sol_color_t bottom);
SOL_API void sol_fill_rect_gradient_h(sol_surface_t *surf, sol_rect_t rect, sol_color_t left,
                                      sol_color_t right);

/* Rounded Rectangles */
SOL_API void sol_fill_rounded_rect(sol_surface_t *surf, sol_rect_t rect, int32_t radius,
                                   sol_color_t color);
SOL_API void sol_draw_rounded_rect(sol_surface_t *surf, sol_rect_t rect, int32_t radius,
                                   sol_color_t color);

/* Circles & Ellipses */
SOL_API void sol_fill_circle(sol_surface_t *surf, int32_t cx, int32_t cy, int32_t radius,
                             sol_color_t color);
SOL_API void sol_draw_circle(sol_surface_t *surf, int32_t cx, int32_t cy, int32_t radius,
                             sol_color_t color);
SOL_API void sol_fill_ellipse(sol_surface_t *surf, int32_t cx, int32_t cy, int32_t rx, int32_t ry,
                              sol_color_t color);
SOL_API void sol_draw_ellipse(sol_surface_t *surf, int32_t cx, int32_t cy, int32_t rx, int32_t ry,
                              sol_color_t color);

/* Triangles */
SOL_API void sol_draw_triangle(sol_surface_t *surf, int32_t x0, int32_t y0, int32_t x1, int32_t y1,
                               int32_t x2, int32_t y2, sol_color_t color);
SOL_API void sol_fill_triangle(sol_surface_t *surf, int32_t x0, int32_t y0, int32_t x1, int32_t y1,
                               int32_t x2, int32_t y2, sol_color_t color);

/* Extended Hard-Edged Primitives */
SOL_API void sol_fill_rounded_rect_ex(sol_surface_t *surf, sol_rect_t rect,
                                      sol_corner_radii_t radii, sol_color_t color);
SOL_API void sol_draw_line_dashed(sol_surface_t *surf, int32_t x0, int32_t y0, int32_t x1,
                                  int32_t y1, int32_t dash_len, int32_t gap_len, sol_color_t color);
SOL_API void sol_draw_arc(sol_surface_t *surf, int32_t cx, int32_t cy, int32_t radius,
                          int32_t start_deg, int32_t end_deg, sol_color_t color);
SOL_API void sol_fill_pie(sol_surface_t *surf, int32_t cx, int32_t cy, int32_t radius,
                          int32_t start_deg, int32_t end_deg, sol_color_t color);
SOL_API void sol_fill_ring(sol_surface_t *surf, int32_t cx, int32_t cy, int32_t inner_radius,
                           int32_t outer_radius, sol_color_t color);

/* Anti-Aliased Primitives (sol_aa.c) */
SOL_API void sol_draw_line_aa(sol_surface_t *surf, int32_t x0, int32_t y0, int32_t x1, int32_t y1,
                              sol_color_t color);
SOL_API void sol_draw_line_thick_aa(sol_surface_t *surf, int32_t x0, int32_t y0, int32_t x1,
                                    int32_t y1, int32_t thickness, sol_line_cap_t cap,
                                    sol_color_t color);
SOL_API void sol_fill_circle_aa(sol_surface_t *surf, int32_t cx, int32_t cy, int32_t radius,
                                sol_color_t color);
SOL_API void sol_draw_circle_aa(sol_surface_t *surf, int32_t cx, int32_t cy, int32_t radius,
                                int32_t thickness, sol_color_t color);
SOL_API void sol_fill_ellipse_aa(sol_surface_t *surf, int32_t cx, int32_t cy, int32_t rx,
                                 int32_t ry, sol_color_t color);
SOL_API void sol_fill_rounded_rect_aa(sol_surface_t *surf, sol_rect_t rect, int32_t radius,
                                      sol_color_t color);
SOL_API void sol_fill_rounded_rect_ex_aa(sol_surface_t *surf, sol_rect_t rect,
                                         sol_corner_radii_t radii, sol_color_t color);
SOL_API void sol_draw_rounded_rect_aa(sol_surface_t *surf, sol_rect_t rect, int32_t radius,
                                      int32_t thickness, sol_color_t color);
SOL_API void sol_fill_triangle_aa(sol_surface_t *surf, int32_t x0, int32_t y0, int32_t x1,
                                  int32_t y1, int32_t x2, int32_t y2, sol_color_t color);

/* Visual Effects (sol_fx.c) */
SOL_API void sol_blur_rect(sol_surface_t *surf, sol_rect_t rect, int32_t radius);
SOL_API void sol_blur_rounded_rect(sol_surface_t *surf, sol_rect_t rect, int32_t corner_radius,
                                   int32_t blur_radius);
SOL_API void sol_draw_box_shadow(sol_surface_t *surf, sol_rect_t rect, int32_t corner_radius,
                                 int32_t offset_x, int32_t offset_y, int32_t blur_radius,
                                 int32_t spread, sol_color_t color);
SOL_API void sol_apply_noise(sol_surface_t *surf, sol_rect_t rect, uint8_t amount, uint32_t seed);

/* ============================================================================
 * Phase 1.2: Freestanding Memory & Arena Allocator
 * ============================================================================ */

/* Pure C99 zero-libc memory fallbacks (used automatically under SOL_FREESTANDING) */
SOL_API void *sol__memcpy(void *dst, const void *src, size_t n);
SOL_API void *sol__memset(void *dst, int val, size_t n);
SOL_API void *sol__memmove(void *dst, const void *src, size_t n);
SOL_API int sol__memcmp(const void *a, const void *b, size_t n);

#ifdef SOL_FREESTANDING
    #ifndef SOL_MALLOC
        #define SOL_MALLOC(sz) ((void)(sz), (void *)0)
    #endif
    #ifndef SOL_REALLOC
        #define SOL_REALLOC(ptr, sz) ((void)(ptr), (void)(sz), (void *)0)
    #endif
    #ifndef SOL_FREE
        #define SOL_FREE(ptr) ((void)(ptr))
    #endif
    #ifndef SOL_MEMCPY
        #define SOL_MEMCPY(dst, src, n) sol__memcpy((dst), (src), (n))
    #endif
    #ifndef SOL_MEMSET
        #define SOL_MEMSET(dst, val, n) sol__memset((dst), (val), (n))
    #endif
    #ifndef SOL_MEMMOVE
        #define SOL_MEMMOVE(dst, src, n) sol__memmove((dst), (src), (n))
    #endif
    #ifndef SOL_MEMCMP
        #define SOL_MEMCMP(a, b, n) sol__memcmp((a), (b), (n))
    #endif
#else
    #ifndef SOL_MALLOC
        #define SOL_MALLOC(sz) malloc(sz)
    #endif
    #ifndef SOL_REALLOC
        #define SOL_REALLOC(ptr, sz) realloc((ptr), (sz))
    #endif
    #ifndef SOL_FREE
        #define SOL_FREE(ptr) free(ptr)
    #endif
    #ifndef SOL_MEMCPY
        #define SOL_MEMCPY(dst, src, n) memcpy((dst), (src), (n))
    #endif
    #ifndef SOL_MEMSET
        #define SOL_MEMSET(dst, val, n) memset((dst), (val), (n))
    #endif
    #ifndef SOL_MEMMOVE
        #define SOL_MEMMOVE(dst, src, n) memmove((dst), (src), (n))
    #endif
    #ifndef SOL_MEMCMP
        #define SOL_MEMCMP(a, b, n) memcmp((a), (b), (n))
    #endif
#endif

/* Caller-backed Arena / Bump Allocator (zero fragmentation, instant reset) */
typedef struct sol_arena {
    uint8_t *base;
    size_t capacity;
    size_t offset;
} sol_arena_t;

SOL_API sol_status_t sol_arena_init(sol_arena_t *arena, void *buffer, size_t capacity);
SOL_API void *sol_arena_alloc(sol_arena_t *arena, size_t size);
SOL_API void *sol_arena_alloc_aligned(sol_arena_t *arena, size_t size, size_t align);
SOL_API void *sol_arena_calloc(sol_arena_t *arena, size_t count, size_t size);
SOL_API void sol_arena_reset(sol_arena_t *arena);
SOL_API size_t sol_arena_remaining(const sol_arena_t *arena);
SOL_API size_t sol_arena_mark(const sol_arena_t *arena);
SOL_API void sol_arena_rewind(sol_arena_t *arena, size_t mark);

/* ============================================================================
 * Phase 1.3: Multi-Format Framebuffer Conversion
 * ============================================================================ */

typedef enum sol_pixel_format {
    SOL_FMT_ARGB8888 = 0, /* Canonical internal format: 0xAARRGGBB */
    SOL_FMT_XRGB8888,     /* Linux DRM/KMS, X11, Windows DIB */
    SOL_FMT_RGBA8888,     /* OpenGL / Wayland / macOS */
    SOL_FMT_BGRA8888,     /* Little-endian byte order on DRM/Wayland/Win32 */
    SOL_FMT_ABGR8888,     /* 0xAABBGGRR */
    SOL_FMT_RGB888,       /* 24-bit packed: R, G, B */
    SOL_FMT_BGR888,       /* 24-bit packed: B, G, R */
    SOL_FMT_RGB565,       /* 16-bit embedded / VESA BIOS */
    SOL_FMT_BGR565,       /* 16-bit BGR565 */
    SOL_FMT_A8,           /* 8-bit alpha mask (extracts A) */
    SOL_FMT_GRAY8         /* 8-bit grayscale luminance (BT.601) */
} sol_pixel_format_t;

SOL_API int32_t sol_format_bpp(sol_pixel_format_t fmt);
SOL_API sol_status_t sol_convert_row(void *dst, sol_pixel_format_t dst_fmt,
                                     const uint32_t *src_argb, int32_t width);
SOL_API sol_status_t sol_convert_row_dithered(void *dst, sol_pixel_format_t dst_fmt,
                                              const uint32_t *src_argb, int32_t width, int32_t y);
SOL_API sol_status_t sol_present_to_buffer(void *dst_pixels, int32_t dst_stride_bytes,
                                           sol_pixel_format_t dst_fmt, const sol_surface_t *src,
                                           bool dither);

/* ============================================================================
 * Phase 3.3: Vector Paths, Bezier Curves, Polygons & Stroke Expander
 * ============================================================================ */

typedef enum sol_fill_rule { SOL_FILL_EVEN_ODD = 0, SOL_FILL_NON_ZERO } sol_fill_rule_t;

typedef enum sol_line_join { SOL_JOIN_MITER = 0, SOL_JOIN_BEVEL, SOL_JOIN_ROUND } sol_line_join_t;

#define SOL_PATH_CHUNK_CAP 32

typedef struct sol_path_chunk {
    sol_point_t pts[SOL_PATH_CHUNK_CAP];
    size_t count;
    struct sol_path_chunk *next;
} sol_path_chunk_t;

typedef struct sol_path_subpath {
    sol_path_chunk_t *head;
    sol_path_chunk_t *tail;
    size_t point_count;
    bool closed;
    struct sol_path_subpath *next;
} sol_path_subpath_t;

typedef struct sol_path {
    sol_arena_t *arena;
    sol_path_subpath_t *subpaths;
    sol_path_subpath_t *curr;
    sol_point_t curr_pt;
    bool has_curr;
    bool oom;
} sol_path_t;

/* Standalone Bezier Curves */
SOL_API void sol_draw_quad_bezier(sol_surface_t *surf, int32_t x0, int32_t y0, int32_t cx,
                                  int32_t cy, int32_t x1, int32_t y1, sol_color_t color, bool aa);
SOL_API void sol_draw_cubic_bezier(sol_surface_t *surf, int32_t x0, int32_t y0, int32_t c1x,
                                   int32_t c1y, int32_t c2x, int32_t c2y, int32_t x1, int32_t y1,
                                   sol_color_t color, bool aa);

/* Path Builder (Arena-backed, zero heap malloc) */
SOL_API sol_status_t sol_path_init(sol_path_t *path, sol_arena_t *arena);
SOL_API void sol_path_reset(sol_path_t *path);
SOL_API sol_status_t sol_path_move_to(sol_path_t *path, int32_t x, int32_t y);
SOL_API sol_status_t sol_path_line_to(sol_path_t *path, int32_t x, int32_t y);
SOL_API sol_status_t sol_path_quad_to(sol_path_t *path, int32_t cx, int32_t cy, int32_t x,
                                      int32_t y);
SOL_API sol_status_t sol_path_cubic_to(sol_path_t *path, int32_t c1x, int32_t c1y, int32_t c2x,
                                       int32_t c2y, int32_t x, int32_t y);
SOL_API sol_status_t sol_path_arc_to(sol_path_t *path, int32_t cx, int32_t cy, int32_t rx,
                                     int32_t ry, int32_t start_deg, int32_t end_deg);
SOL_API sol_status_t sol_path_close(sol_path_t *path);

/* Polygon & Path Rasterization */
SOL_API void sol_fill_polygon(sol_surface_t *surf, const sol_point_t *pts, size_t count,
                              sol_fill_rule_t rule, sol_color_t color, sol_arena_t *scratch,
                              bool aa);
SOL_API void sol_fill_path(sol_surface_t *surf, const sol_path_t *path, sol_fill_rule_t rule,
                           sol_color_t color, sol_arena_t *scratch, bool aa);
SOL_API void sol_stroke_path(sol_surface_t *surf, const sol_path_t *path, int32_t thickness,
                             sol_line_cap_t cap, sol_line_join_t join, sol_color_t color,
                             sol_arena_t *scratch);

/* ============================================================================
 * Phase 4.1: Surface Blitting, 9-Slice, Scaling & 2x3 Affine Transforms
 * ============================================================================ */

typedef struct sol_9slice {
    int32_t left;
    int32_t top;
    int32_t right;
    int32_t bottom;
} sol_9slice_t;

#define SOL_9SLICE(l, t, r, b) ((sol_9slice_t){(l), (t), (r), (b)})

/* 2x3 Affine matrix in 16.16 fixed-point: [a, b, tx, c, d, ty] */
typedef struct sol_mat2x3 {
    int32_t m[6];
} sol_mat2x3_t;

SOL_API sol_mat2x3_t sol_mat2x3_identity(void);
SOL_API sol_mat2x3_t sol_mat2x3_translate(int32_t tx, int32_t ty);
SOL_API sol_mat2x3_t sol_mat2x3_scale_fp16(int32_t sx_fp16, int32_t sy_fp16);
SOL_API sol_mat2x3_t sol_mat2x3_rotate_deg(int32_t deg);
SOL_API sol_mat2x3_t sol_mat2x3_mul(sol_mat2x3_t a, sol_mat2x3_t b);

/* Core Blitting */
SOL_API void sol_blit(sol_surface_t *dst, int32_t dx, int32_t dy, const sol_surface_t *src);
SOL_API void sol_blit_rect(sol_surface_t *dst, int32_t dx, int32_t dy, const sol_surface_t *src,
                           sol_rect_t src_rect, sol_blend_mode_t mode);
SOL_API void sol_blit_tinted(sol_surface_t *dst, int32_t dx, int32_t dy, const sol_surface_t *src,
                             sol_rect_t src_rect, sol_color_t tint);
SOL_API void sol_blit_alpha_mask(sol_surface_t *dst, int32_t dx, int32_t dy, const uint8_t *mask,
                                 int32_t mask_w, int32_t mask_h, int32_t mask_stride,
                                 sol_rect_t src_rect, sol_color_t color);

/* Scaling, 9-Slice & Affine Blit */
SOL_API void sol_blit_scaled(sol_surface_t *dst, sol_rect_t dst_rect, const sol_surface_t *src,
                             sol_rect_t src_rect, bool bilinear, sol_blend_mode_t mode);
SOL_API void sol_blit_9slice(sol_surface_t *dst, sol_rect_t dst_rect, const sol_surface_t *src,
                             sol_rect_t src_rect, sol_9slice_t margins, bool bilinear,
                             sol_blend_mode_t mode);
SOL_API void sol_blit_transformed(sol_surface_t *dst, const sol_surface_t *src, sol_rect_t src_rect,
                                  sol_mat2x3_t transform, bool bilinear, sol_blend_mode_t mode);

/* Orientation Helpers */
SOL_API void sol_surface_flip_h(sol_surface_t *surf);
SOL_API void sol_surface_flip_v(sol_surface_t *surf);
SOL_API sol_status_t sol_surface_rotate_90(sol_surface_t *dst, const sol_surface_t *src,
                                           int32_t cw_turns);

/* ============================================================================
 * Phase 4.2: Zero-Dependency Image Decoders & Encoders
 * ============================================================================ */

typedef enum sol_image_format {
    SOL_IMG_UNKNOWN = 0,
    SOL_IMG_PPM,
    SOL_IMG_BMP,
    SOL_IMG_TGA,
    SOL_IMG_QOI,
    SOL_IMG_PNG,
    SOL_IMG_ICO,
    SOL_IMG_GIF,
    SOL_IMG_JPEG
} sol_image_format_t;

typedef struct sol_image_info {
    sol_image_format_t format;
    int32_t width;
    int32_t height;
    int32_t bits_per_pixel;
    bool has_alpha;
    uint32_t frame_count;
} sol_image_info_t;

typedef struct sol_image {
    sol_surface_t surface;
    uint32_t *pixels;
    bool owns_memory;
} sol_image_t;

SOL_API void sol_image_destroy(sol_image_t *img);
SOL_API sol_image_format_t sol_image_detect(const uint8_t *data, size_t size);
SOL_API sol_status_t sol_image_probe_mem(sol_image_info_t *out_info, const uint8_t *data,
                                         size_t size);

/* In-Memory Decoders (pass arena != NULL for freestanding/zero-heap, or NULL for SOL_MALLOC) */
SOL_API sol_status_t sol_image_load_mem(sol_image_t *img, const uint8_t *data, size_t size,
                                        sol_arena_t *arena);
SOL_API sol_status_t sol_image_load_ppm_mem(sol_image_t *img, const uint8_t *data, size_t size,
                                            sol_arena_t *arena);
SOL_API sol_status_t sol_image_load_bmp_mem(sol_image_t *img, const uint8_t *data, size_t size,
                                            sol_arena_t *arena);
SOL_API sol_status_t sol_image_load_tga_mem(sol_image_t *img, const uint8_t *data, size_t size,
                                            sol_arena_t *arena);
SOL_API sol_status_t sol_image_load_qoi_mem(sol_image_t *img, const uint8_t *data, size_t size,
                                            sol_arena_t *arena);
SOL_API sol_status_t sol_image_load_png_mem(sol_image_t *img, const uint8_t *data, size_t size,
                                            sol_arena_t *arena);
SOL_API sol_status_t sol_image_load_ico_mem(sol_image_t *img, const uint8_t *data, size_t size,
                                            int32_t preferred_size, sol_arena_t *arena);

/* In-Memory Encoders (pass out_buf == NULL to query required buffer size) */
SOL_API sol_status_t sol_image_encode_ppm(const sol_surface_t *surf, uint8_t *out_buf,
                                          size_t capacity, size_t *out_written);
SOL_API sol_status_t sol_image_encode_bmp(const sol_surface_t *surf, uint8_t *out_buf,
                                          size_t capacity, size_t *out_written);
SOL_API sol_status_t sol_image_encode_tga(const sol_surface_t *surf, uint8_t *out_buf,
                                          size_t capacity, size_t *out_written);
SOL_API sol_status_t sol_image_encode_qoi(const sol_surface_t *surf, uint8_t *out_buf,
                                          size_t capacity, size_t *out_written);
SOL_API sol_status_t sol_image_encode_png(const sol_surface_t *surf, uint8_t *out_buf,
                                          size_t capacity, size_t *out_written);
/* Animated GIF (sol_gif.c) */
typedef struct sol_gif_frame {
    uint32_t *pixels;  /* Full canvas width x height ARGB8888 */
    uint32_t delay_ms; /* Frame delay in milliseconds */
} sol_gif_frame_t;

typedef struct sol_gif_anim {
    int32_t width;
    int32_t height;
    uint32_t loop_count; /* 0 = infinite */
    sol_gif_frame_t *frames;
    size_t frame_count;
    bool owns_memory;
} sol_gif_anim_t;

SOL_API void sol_gif_destroy(sol_gif_anim_t *anim);
SOL_API sol_status_t sol_image_load_gif_mem(sol_image_t *img, const uint8_t *data, size_t size,
                                            sol_arena_t *arena);
SOL_API sol_status_t sol_gif_load_mem(sol_gif_anim_t *anim, const uint8_t *data, size_t size,
                                      sol_arena_t *arena);
SOL_API sol_status_t sol_gif_encode_mem(const sol_gif_frame_t *frames, size_t frame_count,
                                        int32_t width, int32_t height, uint32_t loop_count,
                                        uint8_t *out_buf, size_t capacity, size_t *out_written);
SOL_API sol_status_t sol_image_encode_gif(const sol_surface_t *surf, uint8_t *out_buf,
                                          size_t capacity, size_t *out_written);

/* Baseline JPEG (sol_jpeg.c) */
SOL_API sol_status_t sol_image_load_jpeg_mem(sol_image_t *img, const uint8_t *data, size_t size,
                                             sol_arena_t *arena);
SOL_API sol_status_t sol_image_encode_jpeg(const sol_surface_t *surf, int32_t quality,
                                           uint8_t *out_buf, size_t capacity, size_t *out_written);

#if !defined(SOL_FREESTANDING) && !defined(SOL_NO_STDIO)
SOL_API sol_status_t sol_image_load_file(sol_image_t *img, const char *path, sol_arena_t *arena);
SOL_API sol_status_t sol_image_save_file(const sol_surface_t *surf, const char *path,
                                         sol_image_format_t fmt);
SOL_API sol_status_t sol_image_probe_file(sol_image_info_t *out_info, const char *path);
#endif

/* ============================================================================
 * Phase 5.1 & 5.2: Unicode, UTF-8 / UTF-16 & Bitmap / Console Fonts
 * ============================================================================ */

#define SOL_UNICODE_REPLACEMENT 0xFFFDu

/* UTF-8 / UTF-16 / Codepoint Helpers (sol_utf8.c) */
SOL_API bool sol_utf8_next(const char **cursor, const char *end, uint32_t *out_cp);
SOL_API size_t sol_utf8_encode(uint32_t cp, char out_buf[4]);
SOL_API size_t sol_utf8_strlen(const char *str, size_t byte_len);

SOL_API size_t sol_utf16_to_utf8(const uint16_t *src, size_t src_len, char *dst, size_t dst_cap);
SOL_API size_t sol_utf8_to_utf16(const char *src, size_t src_bytes, uint16_t *dst, size_t dst_cap);

SOL_API bool sol_cp_is_ascii(uint32_t cp);
SOL_API bool sol_cp_is_space(uint32_t cp);
SOL_API bool sol_cp_is_breakable(uint32_t cp);
SOL_API bool sol_cp_is_zero_width(uint32_t cp);
SOL_API bool sol_cp_is_wide(uint32_t cp);

/* Unified Font & Bitmap/Console Font Loaders (sol_font.c) */
typedef enum sol_font_kind {
    SOL_FONT_NONE = 0,
    SOL_FONT_BITMAP,
    SOL_FONT_PSF,
    SOL_FONT_HEX,
    SOL_FONT_BDF,
    SOL_FONT_TTF
} sol_font_kind_t;

typedef struct sol_font_map_entry {
    uint32_t codepoint;
    uint32_t glyph_index;
} sol_font_map_entry_t;

typedef struct sol_glyph_bitmap {
    int32_t width;
    int32_t height;
    int32_t bearing_x;
    int32_t bearing_y;
    int32_t advance;
    int32_t pitch;
    const uint8_t *pixels; /* 8-bit alpha coverage or 1bpp packed depending on is_1bpp */
    bool is_1bpp;
    bool lsb_first;
} sol_glyph_bitmap_t;

typedef struct sol_font {
    sol_font_kind_t kind;
    int32_t pixel_height;
    int32_t ascent;
    int32_t descent;
    int32_t line_gap;

    /* Fixed/Bitmap/PSF/HEX/BDF backing data */
    int32_t cell_w;
    int32_t cell_h;
    int32_t bytes_per_row;
    int32_t glyph_bytes;
    uint32_t first_cp;
    uint32_t glyph_count;
    bool lsb_first;

    const uint8_t *glyph_data;
    uint8_t *owned_glyph_data;
    sol_font_map_entry_t *unicode_map;
    size_t unicode_map_count;

    /* Optional per-glyph metrics for variable-width BDF/HEX fonts */
    int16_t *glyph_advances;
    int16_t *glyph_widths;
    int16_t *glyph_heights;
    int16_t *glyph_xoff;
    int16_t *glyph_yoff;
    uint32_t *glyph_offsets;

    /* Opaque TTF/OTF engine handle (Phase 5.3) */
    void *ttf_state;

    bool owns_memory;
    struct sol_font *fallback;
} sol_font_t;

SOL_API void sol_font_destroy(sol_font_t *font);
SOL_API void sol_font_set_fallback(sol_font_t *font, sol_font_t *fallback);

/* Register caller-owned raw 8x8 / 8x16 / WxH 1bpp font table (zero allocations) */
SOL_API sol_status_t sol_font_init_bitmap(sol_font_t *font, const uint8_t *glyph_table,
                                          int32_t width, int32_t height, uint32_t first_cp,
                                          uint32_t glyph_count, bool lsb_first);

/* Loaders from memory (arena != NULL for freestanding/zero-heap, or NULL for SOL_MALLOC) */
SOL_API sol_status_t sol_font_load_psf_mem(sol_font_t *font, const uint8_t *data, size_t size,
                                           sol_arena_t *arena);
SOL_API sol_status_t sol_font_load_hex_mem(sol_font_t *font, const uint8_t *data, size_t size,
                                           sol_arena_t *arena);
SOL_API sol_status_t sol_font_load_bdf_mem(sol_font_t *font, const uint8_t *data, size_t size,
                                           sol_arena_t *arena);

/* Low-level glyph lookup & scaled bitmap stamp */
SOL_API bool sol_font_lookup_glyph(const sol_font_t *font, uint32_t codepoint,
                                   sol_glyph_bitmap_t *out_glyph, const sol_font_t **out_font);
SOL_API void sol_draw_glyph_bitmap(sol_surface_t *surf, int32_t x, int32_t y,
                                   const sol_glyph_bitmap_t *glyph, int32_t scale,
                                   sol_color_t color);

#if !defined(SOL_FREESTANDING) && !defined(SOL_NO_STDIO)
SOL_API sol_status_t sol_font_load_psf_file(sol_font_t *font, const char *path, sol_arena_t *arena);
SOL_API sol_status_t sol_font_load_hex_file(sol_font_t *font, const char *path, sol_arena_t *arena);
SOL_API sol_status_t sol_font_load_bdf_file(sol_font_t *font, const char *path, sol_arena_t *arena);
#endif

/* Vector Font Engine (.ttf / .otf — pure C99, zero FreeType) */
SOL_API sol_status_t sol_font_load_ttf_mem(sol_font_t *font, const uint8_t *data, size_t size,
                                           int32_t default_px_height, sol_arena_t *arena);
SOL_API sol_status_t sol_font_set_size(sol_font_t *font, int32_t px_height);
SOL_API int32_t sol_font_get_kerning(const sol_font_t *font, uint32_t cp_left, uint32_t cp_right,
                                     int32_t px_height);
SOL_API bool sol_font_lookup_glyph_sized(sol_font_t *font, uint32_t codepoint, int32_t px_height,
                                         sol_glyph_bitmap_t *out_glyph,
                                         const sol_font_t **out_font);
SOL_API bool sol_font_get_atlas(const sol_font_t *font, const uint8_t **out_pixels, int32_t *out_w,
                                int32_t *out_h, uint32_t *out_version);

#if !defined(SOL_FREESTANDING) && !defined(SOL_NO_STDIO)
SOL_API sol_status_t sol_font_load_ttf_file(sol_font_t *font, const char *path,
                                            int32_t default_px_height, sol_arena_t *arena);
#endif

/* ============================================================================
 * Phase 10.2: 2D Render Command Stream (sol_cmd.c)
 * ============================================================================ */

typedef enum sol_cmd_kind {
    SOL_CMD_NOP = 0,
    SOL_CMD_SET_CLIP,
    SOL_CMD_CLEAR,
    SOL_CMD_RECT,
    SOL_CMD_ROUNDED_RECT,
    SOL_CMD_ROUNDED_BORDER,
    SOL_CMD_CIRCLE,
    SOL_CMD_LINE_AA,
    SOL_CMD_GRADIENT_4,
    SOL_CMD_BOX_SHADOW,
    SOL_CMD_BLUR_ROUNDED,
    SOL_CMD_BLIT_SURFACE,
    SOL_CMD_BLIT_ALPHA_MASK,
    SOL_CMD_BLIT_GPU_TEX
} sol_cmd_kind_t;

typedef struct sol_cmd {
    sol_cmd_kind_t kind;
    sol_rect_t rect;
    sol_color_t color;
    sol_color_t c1;
    sol_color_t c2;
    sol_color_t c3;
    sol_corner_radii_t radii;
    int32_t thickness;
    int32_t blur_radius;
    int32_t offset_x;
    int32_t offset_y;
    int32_t spread;
    int32_t x0;
    int32_t y0;
    int32_t x1;
    int32_t y1;
    const sol_surface_t *src_surf;
    sol_rect_t src_rect;
    const uint8_t *mask;
    int32_t mask_w;
    int32_t mask_h;
    int32_t mask_stride;
    uint64_t gpu_tex_id; /* Optional cache key for GPU texture / font atlas */
    uint32_t tex_version;
    bool bilinear;
    sol_blend_mode_t blend_mode;
} sol_cmd_t;

typedef struct sol_cmd_list {
    sol_cmd_t *cmds;
    size_t count;
    size_t capacity;
    bool owns_memory;
    bool oom;
} sol_cmd_list_t;

/* Lifecycle */
SOL_API sol_status_t sol_cmd_list_init_fixed(sol_cmd_list_t *list, sol_cmd_t *backing,
                                             size_t capacity);
SOL_API sol_status_t sol_cmd_list_init(sol_cmd_list_t *list, size_t initial_capacity);
SOL_API void sol_cmd_list_destroy(sol_cmd_list_t *list);
SOL_API void sol_cmd_list_reset(sol_cmd_list_t *list);
SOL_API sol_status_t sol_cmd_push(sol_cmd_list_t *list, const sol_cmd_t *cmd);

/* Command Recorders */
SOL_API void sol_cmd_set_clip(sol_cmd_list_t *list, sol_rect_t clip);
SOL_API void sol_cmd_clear(sol_cmd_list_t *list, sol_color_t color);
SOL_API void sol_cmd_fill_rect(sol_cmd_list_t *list, sol_rect_t rect, sol_color_t color);
SOL_API void sol_cmd_fill_rounded_rect_ex(sol_cmd_list_t *list, sol_rect_t rect,
                                          sol_corner_radii_t radii, sol_color_t color);
SOL_API void sol_cmd_draw_rounded_rect(sol_cmd_list_t *list, sol_rect_t rect, int32_t radius,
                                       int32_t thickness, sol_color_t color);
SOL_API void sol_cmd_fill_circle(sol_cmd_list_t *list, int32_t cx, int32_t cy, int32_t radius,
                                 sol_color_t color);
SOL_API void sol_cmd_draw_circle(sol_cmd_list_t *list, int32_t cx, int32_t cy, int32_t radius,
                                 int32_t thickness, sol_color_t color);
SOL_API void sol_cmd_draw_line_aa(sol_cmd_list_t *list, int32_t x0, int32_t y0, int32_t x1,
                                  int32_t y1, int32_t thickness, sol_color_t color);
SOL_API void sol_cmd_gradient_4(sol_cmd_list_t *list, sol_rect_t rect, sol_color_t tl,
                                sol_color_t tr, sol_color_t br, sol_color_t bl);
SOL_API void sol_cmd_box_shadow(sol_cmd_list_t *list, sol_rect_t rect, int32_t corner_radius,
                                int32_t offset_x, int32_t offset_y, int32_t blur_radius,
                                int32_t spread, sol_color_t color);
SOL_API void sol_cmd_blur_rounded(sol_cmd_list_t *list, sol_rect_t rect, int32_t corner_radius,
                                  int32_t blur_radius);
SOL_API void sol_cmd_blit(sol_cmd_list_t *list, sol_rect_t dst_rect, const sol_surface_t *src,
                          sol_rect_t src_rect, sol_color_t tint, bool bilinear,
                          sol_blend_mode_t mode, uint64_t gpu_tex_id);
SOL_API void sol_cmd_alpha_mask(sol_cmd_list_t *list, int32_t dx, int32_t dy, const uint8_t *mask,
                                int32_t mask_w, int32_t mask_h, int32_t mask_stride,
                                sol_rect_t src_rect, sol_color_t color, uint64_t gpu_tex_id);
/* Direct external GPU texture import (zero-copy video playback / decoder frames).
 * native_tex_handle: ID3D11ShaderResourceView* (D3D11), GLuint (OpenGL), or MTLTexture* (Metal).
 */
SOL_API void sol_cmd_blit_gpu_tex(sol_cmd_list_t *list, sol_rect_t dst_rect,
                                  uint64_t native_tex_handle, sol_rect_t src_px_rect, int32_t tex_w,
                                  int32_t tex_h, sol_color_t tint, bool bilinear,
                                  sol_blend_mode_t mode);
/* Software SIMD/MT Executor */
SOL_API void sol_cmd_exec_software(const sol_cmd_list_t *list, sol_surface_t *dst);

/* ============================================================================
 * Phase 5.4: Text Measurement, Layout & Rich Rendering (sol_text.c)
 * ============================================================================ */

typedef enum sol_text_align {
    SOL_ALIGN_LEFT = 0,
    SOL_ALIGN_CENTER,
    SOL_ALIGN_RIGHT
} sol_text_align_t;

typedef enum sol_text_valign {
    SOL_VALIGN_TOP = 0,
    SOL_VALIGN_MIDDLE,
    SOL_VALIGN_BOTTOM
} sol_text_valign_t;

typedef enum sol_text_wrap { SOL_WRAP_NONE = 0, SOL_WRAP_WORD, SOL_WRAP_CHAR } sol_text_wrap_t;

enum sol_text_flags {
    SOL_TEXT_BOLD = 1u << 0,
    SOL_TEXT_ITALIC = 1u << 1,
    SOL_TEXT_UNDERLINE = 1u << 2,
    SOL_TEXT_STRIKETHROUGH = 1u << 3,
    SOL_TEXT_ELLIPSIS = 1u << 4
};

typedef struct sol_text_style {
    int32_t px_height; /* 0 = use font->pixel_height */
    int32_t letter_spacing;
    int32_t line_spacing;
    uint32_t flags;
    sol_color_t color;

    /* Optional gradient fill across text (NULL = solid color) */
    const sol_gradient_stop_t *gradient_stops;
    size_t gradient_stop_count;
    bool gradient_vertical;
    bool gradient_linear_gamma;
    uint8_t gradient_offset; /* 0..255 phase shift for animated shimmering */

    /* Drop shadow & crisp outline (alpha == 0 disables) */
    sol_color_t shadow_color;
    int32_t shadow_x;
    int32_t shadow_y;
    sol_color_t outline_color;
    int32_t outline_px;

    /* Byte-range selection highlight (sel_start < sel_end && alpha > 0) */
    sol_color_t selection_bg;
    size_t sel_start;
    size_t sel_end;
} sol_text_style_t;

typedef struct sol_text_metrics {
    int32_t width;
    int32_t height;
    int32_t line_count;
    int32_t ascent;
    int32_t descent;
} sol_text_metrics_t;

SOL_API sol_text_style_t sol_text_style_default(sol_color_t color);

SOL_API void sol_text_measure(sol_font_t *font, const char *utf8, size_t byte_len,
                              const sol_text_style_t *style, int32_t max_width,
                              sol_text_wrap_t wrap, sol_text_metrics_t *out_metrics);

SOL_API void sol_text_draw(sol_surface_t *surf, sol_font_t *font, int32_t x, int32_t y,
                           const char *utf8, size_t byte_len, const sol_text_style_t *style);

SOL_API void sol_text_draw_box(sol_surface_t *surf, sol_font_t *font, sol_rect_t box,
                               const char *utf8, size_t byte_len, const sol_text_style_t *style,
                               sol_text_align_t align, sol_text_valign_t valign,
                               sol_text_wrap_t wrap);

SOL_API void sol_text_record_box(sol_cmd_list_t *cmds, sol_font_t *font, sol_rect_t box,
                                 const char *utf8, size_t byte_len, const sol_text_style_t *style,
                                 sol_text_align_t align, sol_text_valign_t valign,
                                 sol_text_wrap_t wrap);

SOL_API size_t sol_text_hit_test(sol_font_t *font, const char *utf8, size_t byte_len,
                                 const sol_text_style_t *style, int32_t max_width,
                                 sol_text_wrap_t wrap, int32_t rel_x, int32_t rel_y);

SOL_API sol_rect_t sol_text_cursor_rect(sol_font_t *font, const char *utf8, size_t byte_len,
                                        const sol_text_style_t *style, int32_t max_width,
                                        sol_text_wrap_t wrap, size_t byte_cursor);

/* ============================================================================
 * Phase 6.1: Tree-Based Flexbox Layout Engine (sol_layout.c)
 * ============================================================================ */

typedef enum sol_layout_dir { SOL_DIR_ROW = 0, SOL_DIR_COL } sol_layout_dir_t;

typedef enum sol_dim_kind {
    SOL_DIM_AUTO = 0, /* Fit content / intrinsic size */
    SOL_DIM_PX,       /* Fixed pixels */
    SOL_DIM_GROW,     /* Expand proportionally to share remaining space */
    SOL_DIM_PCT       /* Percentage (0..100) of parent content box */
} sol_dim_kind_t;

typedef struct sol_dim {
    sol_dim_kind_t kind;
    int32_t val;
} sol_dim_t;

#define SOL_AUTO() ((sol_dim_t){SOL_DIM_AUTO, 0})
#define SOL_PX(v) ((sol_dim_t){SOL_DIM_PX, (v)})
#define SOL_GROW(w) ((sol_dim_t){SOL_DIM_GROW, (w) > 0 ? (w) : 1})
#define SOL_PCT(p) ((sol_dim_t){SOL_DIM_PCT, (p)})

typedef enum sol_main_align {
    SOL_MAIN_START = 0,
    SOL_MAIN_CENTER,
    SOL_MAIN_END,
    SOL_MAIN_SPACE_BETWEEN,
    SOL_MAIN_SPACE_AROUND
} sol_main_align_t;

typedef enum sol_cross_align {
    SOL_CROSS_START = 0,
    SOL_CROSS_CENTER,
    SOL_CROSS_END,
    SOL_CROSS_STRETCH
} sol_cross_align_t;

typedef struct sol_padding {
    int32_t top;
    int32_t right;
    int32_t bottom;
    int32_t left;
} sol_padding_t;

#define SOL_PAD(t, r, b, l) ((sol_padding_t){(t), (r), (b), (l)})
#define SOL_PAD_ALL(v) ((sol_padding_t){(v), (v), (v), (v)})

typedef struct sol_layout_style {
    sol_layout_dir_t dir;
    sol_dim_t width;
    sol_dim_t height;
    int32_t min_w;
    int32_t min_h;
    int32_t max_w; /* 0 = unlimited */
    int32_t max_h; /* 0 = unlimited */
    sol_padding_t pad;
    int32_t gap;
    sol_main_align_t main_align;
    sol_cross_align_t cross_align;

    bool floating; /* Positioned relative to parent via float_x / float_y */
    int32_t float_x;
    int32_t float_y;
    bool hidden; /* Excluded from layout & hit-testing */
} sol_layout_style_t;

typedef struct sol_node sol_node_t;

typedef void (*sol_node_measure_fn)(sol_node_t *node, int32_t avail_w, int32_t avail_h,
                                    int32_t *out_w, int32_t *out_h);

struct sol_node {
    sol_node_t *parent;
    sol_node_t *first_child;
    sol_node_t *last_child;
    sol_node_t *next_sibling;
    sol_node_t *prev_sibling;

    sol_layout_style_t style;
    int32_t intrinsic_w;
    int32_t intrinsic_h;
    sol_node_measure_fn measure;
    void *user_data;

    /* Computed output coordinates in surface space */
    sol_rect_t rect;
    sol_rect_t content_rect;
    int32_t resolved_w;
    int32_t resolved_h;
};

SOL_API sol_layout_style_t sol_layout_style_default(void);
SOL_API void sol_node_init(sol_node_t *node);
SOL_API void sol_node_add_child(sol_node_t *parent, sol_node_t *child);
SOL_API void sol_node_remove(sol_node_t *node);

SOL_API void sol_layout_compute(sol_node_t *root, sol_rect_t bounds);
SOL_API sol_node_t *sol_node_hit_test(sol_node_t *root, int32_t x, int32_t y);

/* ============================================================================
 * Phase 6.2: Tree-Based UI Toolkit & Widgets (sol_ui.c)
 * ============================================================================ */

typedef enum sol_key {
    SOL_KEY_NONE = 0,
    SOL_KEY_SPACE = 32,

    SOL_KEY_0 = '0',
    SOL_KEY_1 = '1',
    SOL_KEY_2 = '2',
    SOL_KEY_3 = '3',
    SOL_KEY_4 = '4',
    SOL_KEY_5 = '5',
    SOL_KEY_6 = '6',
    SOL_KEY_7 = '7',
    SOL_KEY_8 = '8',
    SOL_KEY_9 = '9',

    SOL_KEY_A = 'A',
    SOL_KEY_B = 'B',
    SOL_KEY_C = 'C',
    SOL_KEY_D = 'D',
    SOL_KEY_E = 'E',
    SOL_KEY_F = 'F',
    SOL_KEY_G = 'G',
    SOL_KEY_H = 'H',
    SOL_KEY_I = 'I',
    SOL_KEY_J = 'J',
    SOL_KEY_K = 'K',
    SOL_KEY_L = 'L',
    SOL_KEY_M = 'M',
    SOL_KEY_N = 'N',
    SOL_KEY_O = 'O',
    SOL_KEY_P = 'P',
    SOL_KEY_Q = 'Q',
    SOL_KEY_R = 'R',
    SOL_KEY_S = 'S',
    SOL_KEY_T = 'T',
    SOL_KEY_U = 'U',
    SOL_KEY_V = 'V',
    SOL_KEY_W = 'W',
    SOL_KEY_X = 'X',
    SOL_KEY_Y = 'Y',
    SOL_KEY_Z = 'Z',

    SOL_KEY_BACKSPACE = 256,
    SOL_KEY_DELETE,
    SOL_KEY_ENTER,
    SOL_KEY_TAB,
    SOL_KEY_ESCAPE,
    SOL_KEY_LEFT,
    SOL_KEY_RIGHT,
    SOL_KEY_UP,
    SOL_KEY_DOWN,
    SOL_KEY_HOME,
    SOL_KEY_END,
    SOL_KEY_PAGE_UP,
    SOL_KEY_PAGE_DOWN,
    SOL_KEY_MINUS,
    SOL_KEY_EQUAL,
    SOL_KEY_LBRACKET,
    SOL_KEY_RBRACKET,
    SOL_KEY_COMMA,
    SOL_KEY_PERIOD,
    SOL_KEY_SLASH,
    SOL_KEY_F1,
    SOL_KEY_F2,
    SOL_KEY_F3,
    SOL_KEY_F4,
    SOL_KEY_F5,
    SOL_KEY_F6,
    SOL_KEY_F7,
    SOL_KEY_F8,
    SOL_KEY_F9,
    SOL_KEY_F10,
    SOL_KEY_F11,
    SOL_KEY_F12
} sol_key_t;

enum sol_key_mods { SOL_MOD_SHIFT = 1u << 0, SOL_MOD_CTRL = 1u << 1, SOL_MOD_ALT = 1u << 2 };

enum sol_mouse_mask { SOL_BTN_LEFT = 1u << 0, SOL_BTN_RIGHT = 1u << 1, SOL_BTN_MIDDLE = 1u << 2 };

typedef struct sol_input {
    int32_t mouse_x;
    int32_t mouse_y;
    int32_t wheel_y; /* +1 up, -1 down */
    uint32_t mouse_down;
    uint32_t mouse_pressed;
    uint32_t mouse_released;

    sol_key_t key_pressed;
    uint32_t key_mods;

    char text_utf8[32];
    uint8_t text_len;
    uint64_t now_ms;
} sol_input_t;

typedef struct sol_theme {
    sol_color_t bg;
    sol_color_t panel_bg;
    sol_color_t panel_border;
    sol_color_t widget_bg;
    sol_color_t widget_hover;
    sol_color_t widget_press;
    sol_color_t accent;
    sol_color_t accent_hover;
    sol_color_t accent_press;
    sol_color_t text;
    sol_color_t text_muted;
    sol_color_t input_bg;
    sol_color_t selection_bg;
    sol_color_t shadow;
    int32_t radius;
    int32_t font_size;
} sol_theme_t;

typedef enum sol_widget_kind {
    SOL_WIDGET_BOX = 0,
    SOL_WIDGET_LABEL,
    SOL_WIDGET_BUTTON,
    SOL_WIDGET_CHECKBOX,
    SOL_WIDGET_TOGGLE,
    SOL_WIDGET_SLIDER,
    SOL_WIDGET_PROGRESS,
    SOL_WIDGET_TEXT_INPUT,
    SOL_WIDGET_SCROLL,
    SOL_WIDGET_WINDOW,
    SOL_WIDGET_SEPARATOR,
    SOL_WIDGET_MENU,
    SOL_WIDGET_DOCK,
    SOL_WIDGET_WORKSPACES,
    SOL_WIDGET_TRAY_ICON,
    SOL_WIDGET_RADIO,
    SOL_WIDGET_TABS,
    SOL_WIDGET_MODAL,
    SOL_WIDGET_CANVAS
} sol_widget_kind_t;

typedef struct sol_widget sol_widget_t;
typedef void (*sol_widget_draw_fn)(const sol_widget_t *w, sol_surface_t *surf, sol_rect_t rect,
                                   void *user_data);
typedef void (*sol_widget_record_fn)(const sol_widget_t *w, sol_cmd_list_t *cmds, sol_rect_t rect,
                                     void *user_data);

struct sol_widget {
    sol_node_t node; /* Must remain first member (embedded intrusive tree node) */
    sol_widget_kind_t kind;
    sol_font_t *font;

    /* Common visual overrides (0 = inherit from theme) */
    sol_color_t bg_color;
    sol_color_t border_color;
    sol_color_t text_color;
    int32_t border_px;
    int32_t radius; /* -1 = use theme->radius */
    int32_t blur_radius;
    bool has_shadow;

    /* Text / Label / Button / Window title */
    const char *text;
    const char *placeholder;
    int32_t font_size; /* 0 = use theme->font_size */
    sol_text_align_t text_align;
    sol_text_wrap_t text_wrap;
    uint32_t text_flags;

    /* Interactive states (updated each sol_ui_step) */
    bool disabled;
    bool hovered;
    bool pressed;
    bool focused;
    bool clicked;   /* 1-frame edge on button/checkbox/toggle/window-close */
    bool changed;   /* 1-frame edge when value/text/checked changes */
    bool submitted; /* 1-frame edge on Enter inside TextInput */

    /* Checkbox / Toggle */
    bool checked;
    uint8_t anim_t; /* 0..255 smooth transition */

    /* Slider / ProgressBar */
    int32_t min_val;
    int32_t max_val;
    int32_t value;

    /* TextInput (caller-owned UTF-8 buffer, zero heap malloc) */
    char *input_buf;
    size_t input_cap;
    size_t input_len;
    size_t cursor_byte;
    size_t sel_anchor;
    size_t sel_active;
    int32_t input_scroll_x;

    /* Scroll container */
    int32_t scroll_y;
    int32_t content_h;
    bool sb_dragging;
    int32_t sb_drag_off_y;

    /* Draggable floating Window */
    bool closed;
    bool dragging;
    int32_t drag_off_x;
    int32_t drag_off_y;

    /* Button accent style */
    bool primary;
    /* Tooltip & DE-specific fields (Resize, Workspaces, Tray Icon) */
    const char *tooltip;
    bool resizable;
    bool resizing;
    uint8_t resize_mask; /* bit 0 = right edge, bit 1 = bottom edge */
    int32_t ws_count;
    int32_t active_ws;
    uint32_t occupied_mask;
    const sol_surface_t *icon;
    sol_color_t badge_color;
    /* Radio, Tabs & Modal */
    int32_t group_id;
    const char *const *tab_labels;
    int32_t tab_count;
    int32_t active_tab;
    bool close_on_backdrop;
    /* Custom Canvas Draw Callback */
    sol_widget_draw_fn on_draw;
    sol_widget_record_fn on_record;
    void *draw_user;
};

typedef size_t (*sol_clipboard_get_fn)(void *user_data, char *dst, size_t dst_cap);
typedef void (*sol_clipboard_set_fn)(void *user_data, const char *utf8, size_t byte_len);

typedef struct sol_ui_ctx {
    sol_font_t *font;
    sol_theme_t theme;
    sol_widget_t *hot;
    sol_widget_t *active;
    sol_widget_t *focused;
    int32_t prev_mouse_x;
    int32_t prev_mouse_y;
    uint64_t now_ms;
    sol_widget_t *prev_hot;
    uint64_t hover_since_ms;
    int32_t snap_zone; /* 0=none, 1=left half, 2=right half, 3=maximize */
    sol_rect_t snap_preview_rect;
    sol_rect_t root_bounds;
    uint64_t last_click_ms;
    int32_t last_click_x;
    int32_t last_click_y;
    uint8_t click_streak;

    sol_clipboard_get_fn clipboard_get;
    sol_clipboard_set_fn clipboard_set;
    void *clipboard_user;
} sol_ui_ctx_t;

/* Built-in Themes */
SOL_API sol_theme_t sol_theme_dark(void);
SOL_API sol_theme_t sol_theme_light(void);
SOL_API sol_theme_t sol_theme_equinox(void);

/* UI Lifecycle */
SOL_API void sol_ui_init(sol_ui_ctx_t *ctx, sol_font_t *font, const sol_theme_t *theme);
SOL_API void sol_ui_step(sol_ui_ctx_t *ctx, sol_widget_t *root, sol_rect_t bounds,
                         const sol_input_t *input);
SOL_API void sol_ui_render(const sol_ui_ctx_t *ctx, const sol_widget_t *root, sol_surface_t *surf);

SOL_API void sol_ui_record(const sol_ui_ctx_t *ctx, const sol_widget_t *root, sol_cmd_list_t *cmds);
/* Declarative Tree Widget Initializers */
SOL_API void sol_ui_box(sol_ui_ctx_t *ctx, sol_widget_t *w, sol_widget_t *parent);
SOL_API void sol_ui_label(sol_ui_ctx_t *ctx, sol_widget_t *w, sol_widget_t *parent,
                          const char *text);
SOL_API void sol_ui_button(sol_ui_ctx_t *ctx, sol_widget_t *w, sol_widget_t *parent,
                           const char *label);
SOL_API void sol_ui_checkbox(sol_ui_ctx_t *ctx, sol_widget_t *w, sol_widget_t *parent,
                             const char *label, bool checked);
SOL_API void sol_ui_toggle(sol_ui_ctx_t *ctx, sol_widget_t *w, sol_widget_t *parent,
                           const char *label, bool checked);
SOL_API void sol_ui_slider(sol_ui_ctx_t *ctx, sol_widget_t *w, sol_widget_t *parent,
                           int32_t min_val, int32_t max_val, int32_t value);
SOL_API void sol_ui_progress(sol_ui_ctx_t *ctx, sol_widget_t *w, sol_widget_t *parent,
                             int32_t min_val, int32_t max_val, int32_t value);
SOL_API void sol_ui_input(sol_ui_ctx_t *ctx, sol_widget_t *w, sol_widget_t *parent, char *buf,
                          size_t cap, const char *placeholder);
SOL_API void sol_ui_scroll(sol_ui_ctx_t *ctx, sol_widget_t *w, sol_widget_t *parent);
SOL_API void sol_ui_window(sol_ui_ctx_t *ctx, sol_widget_t *w, sol_widget_t *parent,
                           const char *title, sol_rect_t initial_rect);
SOL_API void sol_ui_separator(sol_ui_ctx_t *ctx, sol_widget_t *w, sol_widget_t *parent);

SOL_API void sol_ui_menu(sol_ui_ctx_t *ctx, sol_widget_t *w, sol_widget_t *parent, int32_t x,
                         int32_t y, int32_t width);
SOL_API void sol_ui_dock(sol_ui_ctx_t *ctx, sol_widget_t *w, sol_widget_t *parent,
                         sol_layout_dir_t dir);
SOL_API void sol_ui_workspaces(sol_ui_ctx_t *ctx, sol_widget_t *w, sol_widget_t *parent,
                               int32_t count, int32_t active_ws);
SOL_API void sol_ui_tray_icon(sol_ui_ctx_t *ctx, sol_widget_t *w, sol_widget_t *parent,
                              const sol_surface_t *icon, const char *tooltip);

SOL_API void sol_ui_set_clipboard(sol_ui_ctx_t *ctx, sol_clipboard_get_fn get_fn,
                                  sol_clipboard_set_fn set_fn, void *user_data);

SOL_API void sol_ui_radio(sol_ui_ctx_t *ctx, sol_widget_t *w, sol_widget_t *parent,
                          const char *label, int32_t group_id, bool checked);
SOL_API void sol_ui_tabs(sol_ui_ctx_t *ctx, sol_widget_t *w, sol_widget_t *parent,
                         const char *const *labels, int32_t count, int32_t active_tab);
SOL_API void sol_ui_modal(sol_ui_ctx_t *ctx, sol_widget_t *w, sol_widget_t *parent,
                          const char *title, int32_t width, int32_t height);

SOL_API void sol_ui_canvas(sol_ui_ctx_t *ctx, sol_widget_t *w, sol_widget_t *parent,
                           sol_widget_draw_fn on_draw, void *user_data);

/* ============================================================================
 * Phase 8: SIMD Acceleration & Runtime CPU Features (sol_simd.c)
 * ============================================================================ */

enum sol_cpu_flags { SOL_CPU_SSE2 = 1u << 0, SOL_CPU_AVX2 = 1u << 1, SOL_CPU_NEON = 1u << 2 };

SOL_API uint32_t sol_cpu_features(void);
SOL_API const char *sol_simd_backend_name(void);
SOL_API void sol_simd_set_enabled(bool enabled);
SOL_API bool sol_simd_is_enabled(void);

/* ============================================================================
 * Phase 10.1: Multithreading & Parallel Work Partitioning (sol_mt.c)
 * ============================================================================ */

typedef void (*sol_mt_range_fn)(int32_t start, int32_t end, void *user_data);

/* Initialize worker pool (num_threads == 0 auto-detects CPU cores, capped at 16).
 * Safe no-op under SOL_FREESTANDING or SOL_NO_THREADS (runs single-threaded). */
SOL_API sol_status_t sol_mt_init(int32_t num_threads);
SOL_API void sol_mt_shutdown(void);
SOL_API int32_t sol_mt_thread_count(void);
SOL_API void sol_mt_parallel_for(int32_t start, int32_t end, int32_t min_grain, sol_mt_range_fn fn,
                                 void *user_data);

/* ============================================================================
 * Phase 10.3: Animation Engine, Easing, Curves, Keyframes & Springs (sol_anim.c)
 * ============================================================================ */

#define SOL_ANIM_FX16_ONE 65536

typedef enum sol_ease_kind {
    SOL_EASE_LINEAR = 0,
    SOL_EASE_HOLD,
    SOL_EASE_IN_QUAD,
    SOL_EASE_OUT_QUAD,
    SOL_EASE_IN_OUT_QUAD,
    SOL_EASE_IN_CUBIC,
    SOL_EASE_OUT_CUBIC,
    SOL_EASE_IN_OUT_CUBIC,
    SOL_EASE_IN_QUART,
    SOL_EASE_OUT_QUART,
    SOL_EASE_IN_OUT_QUART,
    SOL_EASE_IN_SINE,
    SOL_EASE_OUT_SINE,
    SOL_EASE_IN_OUT_SINE,
    SOL_EASE_IN_EXPO,
    SOL_EASE_OUT_EXPO,
    SOL_EASE_IN_OUT_EXPO,
    SOL_EASE_IN_BACK,
    SOL_EASE_OUT_BACK,
    SOL_EASE_IN_OUT_BACK,
    SOL_EASE_IN_ELASTIC,
    SOL_EASE_OUT_ELASTIC,
    SOL_EASE_IN_OUT_ELASTIC,
    SOL_EASE_IN_BOUNCE,
    SOL_EASE_OUT_BOUNCE,
    SOL_EASE_IN_OUT_BOUNCE,
    SOL_EASE_CUBIC_BEZIER,
    SOL_EASE_CUSTOM
} sol_ease_kind_t;

typedef enum sol_anim_loop {
    SOL_ANIM_CLAMP = 0,
    SOL_ANIM_WRAP,
    SOL_ANIM_PING_PONG
} sol_anim_loop_t;

typedef enum sol_anim_val_kind {
    SOL_ANIM_VAL_I32 = 0,
    SOL_ANIM_VAL_COLOR,
    SOL_ANIM_VAL_POINT,
    SOL_ANIM_VAL_RECT
} sol_anim_val_kind_t;

typedef struct sol_bezier {
    int32_t x1_fp16;
    int32_t y1_fp16;
    int32_t x2_fp16;
    int32_t y2_fp16;
} sol_bezier_t;

#define SOL_BEZIER(x1, y1, x2, y2) ((sol_bezier_t){(x1), (y1), (x2), (y2)})

typedef int32_t (*sol_ease_fn)(int32_t t_fp16, void *user_data);

typedef struct sol_keyframe {
    int64_t time;
    int32_t v0; /* i32 / fx16 / color / point.x / rect.x */
    int32_t v1; /* point.y / rect.y */
    int32_t v2; /* rect.w */
    int32_t v3; /* rect.h */
    sol_ease_kind_t ease;
    sol_bezier_t bezier;
    sol_ease_fn custom_ease;
    void *custom_user;
} sol_keyframe_t;

typedef struct sol_anim_track {
    const sol_keyframe_t *frames;
    size_t count;
    sol_anim_val_kind_t val_kind;
    sol_anim_loop_t loop;
    bool linear_gamma;
} sol_anim_track_t;

typedef struct sol_timeline {
    int64_t time;
    int64_t duration;
    int32_t speed_fp16; /* SOL_ANIM_FX16_ONE = 1.0x, negative = reverse */
    sol_anim_loop_t loop;
    bool playing;
} sol_timeline_t;

typedef struct sol_spring {
    int32_t value_fp16;
    int32_t velocity_fp16;
    int32_t target_fp16;
    int32_t stiffness_fp16;
    int32_t damping_fp16;
    int32_t precision_fp16;
    bool settled;
} sol_spring_t;

typedef struct sol_tween {
    int64_t elapsed;
    int64_t delay;
    int64_t duration;
    sol_ease_kind_t ease;
    sol_bezier_t bezier;
    sol_ease_fn custom_ease;
    void *custom_user;
    sol_anim_loop_t loop;
    bool playing;
    bool finished;
} sol_tween_t;

/* Easing & Cubic Bezier */
SOL_API int32_t sol_ease_eval(sol_ease_kind_t kind, int32_t t_fp16);
SOL_API int32_t sol_bezier_eval(sol_bezier_t bezier, int32_t t_fp16);
SOL_API int32_t sol_ease_eval_ex(sol_ease_kind_t kind, sol_bezier_t bezier, sol_ease_fn custom,
                                 void *user_data, int32_t t_fp16);

/* Value Interpolation */
SOL_API int32_t sol_anim_lerp_i32(int32_t a, int32_t b, int32_t t_fp16);
SOL_API sol_color_t sol_anim_lerp_color(sol_color_t a, sol_color_t b, int32_t t_fp16,
                                        bool linear_gamma);
SOL_API sol_point_t sol_anim_lerp_point(sol_point_t a, sol_point_t b, int32_t t_fp16);
SOL_API sol_rect_t sol_anim_lerp_rect(sol_rect_t a, sol_rect_t b, int32_t t_fp16);

/* Keyframe Helpers */
SOL_API sol_keyframe_t sol_kf_i32(int64_t time, int32_t val, sol_ease_kind_t ease);
SOL_API sol_keyframe_t sol_kf_color(int64_t time, sol_color_t color, sol_ease_kind_t ease);
SOL_API sol_keyframe_t sol_kf_point(int64_t time, sol_point_t pt, sol_ease_kind_t ease);
SOL_API sol_keyframe_t sol_kf_rect(int64_t time, sol_rect_t rect, sol_ease_kind_t ease);
SOL_API sol_keyframe_t sol_kf_bezier(int64_t time, int32_t val, sol_bezier_t bezier);
SOL_API sol_keyframe_t sol_kf_custom(int64_t time, int32_t val, sol_ease_fn fn, void *user_data);

/* Stateless / Seekable Keyframe Tracks */
SOL_API sol_status_t sol_track_init(sol_anim_track_t *track, const sol_keyframe_t *frames,
                                    size_t count, sol_anim_val_kind_t val_kind,
                                    sol_anim_loop_t loop);
SOL_API int32_t sol_track_eval_i32(const sol_anim_track_t *track, int64_t time);
SOL_API sol_color_t sol_track_eval_color(const sol_anim_track_t *track, int64_t time);
SOL_API sol_point_t sol_track_eval_point(const sol_anim_track_t *track, int64_t time);
SOL_API sol_rect_t sol_track_eval_rect(const sol_anim_track_t *track, int64_t time);

/* Multi-Track Timeline Playback Head */
SOL_API void sol_timeline_init(sol_timeline_t *tl, int64_t duration, sol_anim_loop_t loop);
SOL_API void sol_timeline_play(sol_timeline_t *tl);
SOL_API void sol_timeline_pause(sol_timeline_t *tl);
SOL_API void sol_timeline_reset(sol_timeline_t *tl);
SOL_API void sol_timeline_seek(sol_timeline_t *tl, int64_t time);
SOL_API int64_t sol_timeline_step(sol_timeline_t *tl, int64_t dt);

/* Damped Harmonic Spring (Velocity-Preserving Retargeting) */
SOL_API void sol_spring_init(sol_spring_t *s, int32_t initial_fp16, int32_t stiffness,
                             int32_t damping);
SOL_API void sol_spring_retarget(sol_spring_t *s, int32_t target_fp16);
SOL_API void sol_spring_snap(sol_spring_t *s, int32_t value_fp16);
SOL_API int32_t sol_spring_step(sol_spring_t *s, uint32_t dt_ms);
SOL_API bool sol_spring_is_settled(const sol_spring_t *s);

/* One-Shot / Stagger Tween */
SOL_API void sol_tween_init(sol_tween_t *tw, int64_t delay, int64_t duration, sol_ease_kind_t ease,
                            sol_anim_loop_t loop);
SOL_API void sol_tween_restart(sol_tween_t *tw);
SOL_API int32_t sol_tween_eval(const sol_tween_t *tw);
SOL_API int32_t sol_tween_step(sol_tween_t *tw, int64_t dt);
SOL_API int32_t sol_tween_lerp_i32(const sol_tween_t *tw, int32_t from, int32_t to);
SOL_API sol_color_t sol_tween_lerp_color(const sol_tween_t *tw, sol_color_t from, sol_color_t to,
                                         bool linear_gamma);
/* ============================================================================
 * Phase 10.4: Video Pipeline Interface & YUV->ARGB8888 (sol_video.c)
 * ============================================================================ */

typedef enum sol_video_fmt {
    SOL_VFMT_ARGB8888 = 0,
    SOL_VFMT_I420, /* Planar YUV 4:2:0 (planes: Y, U, V) */
    SOL_VFMT_NV12, /* Semi-planar Y + interleaved UV (DXVA/NVDEC/VAAPI/VideoToolbox) */
    SOL_VFMT_NV21, /* Semi-planar Y + interleaved VU */
    SOL_VFMT_YUY2  /* Packed YUV 4:2:2 (Y0 U Y1 V) */
} sol_video_fmt_t;

typedef enum sol_yuv_colorspace {
    SOL_YUV_BT601_LIMITED = 0, /* SD video TV range (Y 16..235, UV 16..240) */
    SOL_YUV_BT601_FULL,        /* Full range (0..255) */
    SOL_YUV_BT709_LIMITED,     /* HD/4K video TV range (Y 16..235, UV 16..240) */
    SOL_YUV_BT709_FULL         /* Full range HD/4K (0..255) */
} sol_yuv_colorspace_t;

typedef enum sol_video_action {
    SOL_VIDEO_WAIT = 0, /* Frame is ahead of master clock: keep previous frame */
    SOL_VIDEO_PRESENT,  /* Render frame now */
    SOL_VIDEO_DROP      /* Frame is too late: skip to catch up to audio */
} sol_video_action_t;

typedef struct sol_video_frame {
    const uint8_t *planes[3];
    int32_t strides[3];
    int32_t width;
    int32_t height;
    sol_video_fmt_t fmt;
    sol_yuv_colorspace_t colorspace;
    int64_t pts_us;
    int64_t duration_us;
    uint64_t native_tex_handle; /* Optional zero-copy GPU VRAM texture handle */
    bool is_keyframe;
} sol_video_frame_t;

typedef struct sol_video_decoder_vtbl {
    bool (*next_frame)(void *ctx, sol_video_frame_t *out_frame);
    bool (*seek)(void *ctx, int64_t target_us, bool exact);
    int64_t (*duration_us)(void *ctx);
} sol_video_decoder_vtbl_t;

typedef struct sol_video_sync {
    int64_t clock_us;
    int32_t speed_fp16; /* SOL_ANIM_FX16_ONE = 1.0x */
    int64_t drop_threshold_us;
    int64_t max_lead_us;
    uint64_t presented_frames;
    uint64_t dropped_frames;
} sol_video_sync_t;

SOL_API sol_status_t sol_video_convert_to_surface(const sol_video_frame_t *frame,
                                                  sol_surface_t *dst);
SOL_API sol_status_t sol_video_frame_record(sol_cmd_list_t *cmds, const sol_video_frame_t *frame,
                                            sol_rect_t dst_rect, bool bilinear);

SOL_API void sol_video_sync_init(sol_video_sync_t *sync);
SOL_API void sol_video_sync_set_audio_clock(sol_video_sync_t *sync, int64_t audio_pts_us);
SOL_API int64_t sol_video_sync_step(sol_video_sync_t *sync, int64_t dt_us);
SOL_API sol_video_action_t sol_video_sync_decide(sol_video_sync_t *sync, int64_t frame_pts_us);

#ifdef __cplusplus
}
#endif

#endif /* SOLSTICESFG_H */
