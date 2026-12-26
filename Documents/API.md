# SolsticeSFG API Reference (v1.1.0)

## 1. Conventions & Core Types

### Status Codes
```c
typedef enum sol_status {
    SOL_OK = 0,
    SOL_ERR_INVALID_ARG = -1,
    SOL_ERR_OUT_OF_BOUNDS = -2
} sol_status_t;
```

### Color Representation
Colors use 32-bit packed `ARGB8888` (`0xAARRGGBB`). In memory on little-endian architectures (x86_64, AArch64), byte order is `B, G, R, A`.
```c
typedef uint32_t sol_color_t;

#define SOL_ARGB(a, r, g, b)
#define SOL_RGB(r, g, b)
#define SOL_COLOR_A(c)
#define SOL_COLOR_R(c)
#define SOL_COLOR_G(c)
#define SOL_COLOR_B(c)
```

### Geometry Primitives
```c
typedef struct sol_point { int32_t x; int32_t y; } sol_point_t;
typedef struct sol_size  { int32_t w; int32_t h; } sol_size_t;
typedef struct sol_rect  { int32_t x; int32_t y; int32_t w; int32_t h; } sol_rect_t;

#define SOL_POINT(x, y)
#define SOL_SIZE(w, h)
#define SOL_RECT(x, y, w, h)
#define SOL_SQUARE(x, y, s)

sol_rect_t sol_rect_intersect(sol_rect_t a, sol_rect_t b);
sol_rect_t sol_rect_union(sol_rect_t a, sol_rect_t b);
sol_rect_t sol_rect_inset(sol_rect_t rect, int32_t dx, int32_t dy);
bool       sol_rect_contains_point(sol_rect_t rect, int32_t x, int32_t y);
bool       sol_rect_equals(sol_rect_t a, sol_rect_t b);
```

### Surfaces & Clipping
```c
typedef struct sol_surface {
    uint32_t *pixels;
    int32_t width;
    int32_t height;
    int32_t stride; /* Row stride in pixels (stride >= width) */
    sol_rect_t clip;
} sol_surface_t;

const char  *sol_version_string(void);
sol_status_t sol_surface_init(sol_surface_t *surf, uint32_t *pixels, int32_t width, int32_t height, int32_t stride);
void         sol_surface_set_clip(sol_surface_t *surf, sol_rect_t clip);
void         sol_surface_reset_clip(sol_surface_t *surf);
sol_status_t sol_surface_subview(sol_surface_t *dst, const sol_surface_t *src, sol_rect_t region);
void         sol_clip_intersect(sol_surface_t *surf, sol_rect_t rect);

/* Fixed-depth (32) clip stack (zero dynamic allocation) */
void         sol_clip_stack_init(sol_clip_stack_t *stack);
sol_status_t sol_push_clip(sol_surface_t *surf, sol_clip_stack_t *stack, sol_rect_t rect);
sol_status_t sol_pop_clip(sol_surface_t *surf, sol_clip_stack_t *stack);
```

### Dirty Rectangle Tracker
```c
sol_status_t sol_dirty_init(sol_dirty_tracker_t *dt, int32_t width, int32_t height);
void         sol_dirty_reset(sol_dirty_tracker_t *dt);
void         sol_dirty_mark_all(sol_dirty_tracker_t *dt);
void         sol_dirty_add(sol_dirty_tracker_t *dt, sol_rect_t rect);
bool         sol_dirty_is_empty(const sol_dirty_tracker_t *dt);
sol_rect_t   sol_dirty_bounding_box(const sol_dirty_tracker_t *dt);
```

---

## 2. Memory & Allocators (`sol_alloc.c`)

### Freestanding Memory Primitives
Available under `SOL_FREESTANDING` or default configuration without dependencies on `string.h`:
```c
void *sol__memcpy(void *dst, const void *src, size_t n);
void *sol__memset(void *dst, int val, size_t n);
void *sol__memmove(void *dst, const void *src, size_t n);
int   sol__memcmp(const void *a, const void *b, size_t n);
```

### Arena Allocator
Linear bump allocator with alignment and mark/rewind functionality:
```c
typedef struct sol_arena {
    uint8_t *base;
    size_t capacity;
    size_t offset;
} sol_arena_t;

sol_status_t sol_arena_init(sol_arena_t *arena, void *buffer, size_t capacity);
void        *sol_arena_alloc(sol_arena_t *arena, size_t size);
void        *sol_arena_alloc_aligned(sol_arena_t *arena, size_t size, size_t align);
void        *sol_arena_calloc(sol_arena_t *arena, size_t count, size_t size);
void         sol_arena_reset(sol_arena_t *arena);
size_t       sol_arena_remaining(const sol_arena_t *arena);
size_t       sol_arena_mark(const sol_arena_t *arena);
void         sol_arena_rewind(sol_arena_t *arena, size_t mark);
```

---

## 3. Pixel Formats & Framebuffer Conversion (`sol_format.c`)

Supported layouts: `SOL_FMT_ARGB8888`, `SOL_FMT_XRGB8888`, `SOL_FMT_RGBA8888`, `SOL_FMT_BGRA8888`, `SOL_FMT_ABGR8888`, `SOL_FMT_RGB888`, `SOL_FMT_BGR888`, `SOL_FMT_RGB565`, `SOL_FMT_BGR565`, `SOL_FMT_A8`, `SOL_FMT_GRAY8`.

```c
int32_t      sol_format_bpp(sol_pixel_format_t fmt);
sol_status_t sol_convert_row(void *dst, sol_pixel_format_t dst_fmt, const uint32_t *src_argb, int32_t width);
sol_status_t sol_convert_row_dithered(void *dst, sol_pixel_format_t dst_fmt, const uint32_t *src_argb, int32_t width, int32_t y);
sol_status_t sol_present_to_buffer(void *dst_pixels, int32_t dst_stride_bytes, sol_pixel_format_t dst_fmt, const sol_surface_t *src, bool dither);
```

---

## 4. Color Spaces, Gamma & Compositing (`sol_blend.c`)

### Compositing Modes
```c
typedef enum sol_blend_mode {
    SOL_BLEND_NONE = 0,
    SOL_BLEND_SRC_OVER,
    SOL_BLEND_SRC_IN,
    SOL_BLEND_SRC_OUT,
    SOL_BLEND_SRC_ATOP,
    SOL_BLEND_DST_OVER,
    SOL_BLEND_ADD,
    SOL_BLEND_MULTIPLY,
    SOL_BLEND_SCREEN,
    SOL_BLEND_OVERLAY
} sol_blend_mode_t;

sol_color_t sol_color_blend(sol_color_t dst, sol_color_t src);
sol_color_t sol_color_blend_mode(sol_color_t dst, sol_color_t src, sol_blend_mode_t mode);
sol_color_t sol_color_premul(sol_color_t color);
sol_color_t sol_color_unpremul(sol_color_t premul_color);
sol_color_t sol_color_blend_premul(sol_color_t dst_pm, sol_color_t src_pm);
```

### Color Conversion & Analysis
```c
uint16_t     sol_srgb_to_linear(uint8_t srgb);
uint8_t      sol_linear_to_srgb(uint16_t linear);
sol_color_t  sol_color_with_alpha(sol_color_t color, uint8_t alpha);
sol_color_t  sol_color_lerp(sol_color_t a, sol_color_t b, uint8_t t);
sol_color_t  sol_color_lerp_linear(sol_color_t a, sol_color_t b, uint8_t t);
sol_color_t  sol_color_from_hsv(uint16_t hue_deg, uint8_t sat, uint8_t val, uint8_t alpha);
void         sol_color_to_hsv(sol_color_t color, uint16_t *out_hue, uint8_t *out_sat, uint8_t *out_val);
sol_color_t  sol_color_from_hsl(uint16_t hue_deg, uint8_t sat, uint8_t light, uint8_t alpha);
void         sol_color_to_hsl(sol_color_t color, uint16_t *out_hue, uint8_t *out_sat, uint8_t *out_light);
sol_status_t sol_color_from_hex(const char *hex, sol_color_t *out_color);
sol_status_t sol_color_to_hex(sol_color_t color, char *out_buf, size_t buf_size, bool include_alpha);
uint8_t      sol_color_luminance(sol_color_t color);
uint32_t     sol_color_contrast_x100(sol_color_t a, sol_color_t b); /* 100..2100 (1.0x .. 21.0x) */
```

### Gradients
```c
sol_color_t sol_gradient_eval(const sol_gradient_stop_t *stops, size_t count, uint8_t t, bool linear_gamma);
void sol_fill_rect_gradient_linear(sol_surface_t *surf, sol_rect_t rect, int32_t x0, int32_t y0, int32_t x1, int32_t y1, const sol_gradient_stop_t *stops, size_t stop_count, bool linear_gamma);
void sol_fill_rect_gradient_radial(sol_surface_t *surf, sol_rect_t rect, int32_t cx, int32_t cy, int32_t radius, const sol_gradient_stop_t *stops, size_t stop_count, bool linear_gamma);
void sol_fill_rect_gradient_4(sol_surface_t *surf, sol_rect_t rect, sol_color_t tl, sol_color_t tr, sol_color_t br, sol_color_t bl);
```

---

## 5. 2D Rasterization (`sol_draw.c`, `sol_aa.c`, `sol_fx.c`)

### Basic Primitives
```c
void sol_clear(sol_surface_t *surf, sol_color_t color);
void sol_put_pixel(sol_surface_t *surf, int32_t x, int32_t y, sol_color_t color);
void sol_blend_pixel(sol_surface_t *surf, int32_t x, int32_t y, sol_color_t color);
void sol_blend_pixel_mode(sol_surface_t *surf, int32_t x, int32_t y, sol_color_t color, sol_blend_mode_t mode);
sol_color_t sol_get_pixel(const sol_surface_t *surf, int32_t x, int32_t y);

void sol_draw_hline(sol_surface_t *surf, int32_t x, int32_t y, int32_t len, sol_color_t color);
void sol_draw_vline(sol_surface_t *surf, int32_t x, int32_t y, int32_t len, sol_color_t color);
void sol_draw_line(sol_surface_t *surf, int32_t x0, int32_t y0, int32_t x1, int32_t y1, sol_color_t color);
void sol_draw_line_dashed(sol_surface_t *surf, int32_t x0, int32_t y0, int32_t x1, int32_t y1, int32_t dash_len, int32_t gap_len, sol_color_t color);

void sol_fill_rect(sol_surface_t *surf, sol_rect_t rect, sol_color_t color);
void sol_fill_rect_blend(sol_surface_t *surf, sol_rect_t rect, sol_color_t color, sol_blend_mode_t mode);
void sol_draw_rect(sol_surface_t *surf, sol_rect_t rect, sol_color_t color);
void sol_draw_rect_thick(sol_surface_t *surf, sol_rect_t rect, int32_t thickness, sol_color_t color);

void sol_fill_circle(sol_surface_t *surf, int32_t cx, int32_t cy, int32_t radius, sol_color_t color);
void sol_draw_circle(sol_surface_t *surf, int32_t cx, int32_t cy, int32_t radius, sol_color_t color);
void sol_fill_ellipse(sol_surface_t *surf, int32_t cx, int32_t cy, int32_t rx, int32_t ry, sol_color_t color);
void sol_draw_ellipse(sol_surface_t *surf, int32_t cx, int32_t cy, int32_t rx, int32_t ry, sol_color_t color);

void sol_fill_rounded_rect(sol_surface_t *surf, sol_rect_t rect, int32_t radius, sol_color_t color);
void sol_draw_rounded_rect(sol_surface_t *surf, sol_rect_t rect, int32_t radius, sol_color_t color);
void sol_fill_rounded_rect_ex(sol_surface_t *surf, sol_rect_t rect, sol_corner_radii_t radii, sol_color_t color);

void sol_fill_triangle(sol_surface_t *surf, int32_t x0, int32_t y0, int32_t x1, int32_t y1, int32_t x2, int32_t y2, sol_color_t color);
void sol_draw_triangle(sol_surface_t *surf, int32_t x0, int32_t y0, int32_t x1, int32_t y1, int32_t x2, int32_t y2, sol_color_t color);

void sol_draw_arc(sol_surface_t *surf, int32_t cx, int32_t cy, int32_t radius, int32_t start_deg, int32_t end_deg, sol_color_t color);
void sol_fill_pie(sol_surface_t *surf, int32_t cx, int32_t cy, int32_t radius, int32_t start_deg, int32_t end_deg, sol_color_t color);
void sol_fill_ring(sol_surface_t *surf, int32_t cx, int32_t cy, int32_t inner_radius, int32_t outer_radius, sol_color_t color);
```

### Anti-Aliased Primitives (SDF & Xiaolin Wu)
```c
void sol_draw_line_aa(sol_surface_t *surf, int32_t x0, int32_t y0, int32_t x1, int32_t y1, sol_color_t color);
void sol_draw_line_thick_aa(sol_surface_t *surf, int32_t x0, int32_t y0, int32_t x1, int32_t y1, int32_t thickness, sol_line_cap_t cap, sol_color_t color);
void sol_fill_circle_aa(sol_surface_t *surf, int32_t cx, int32_t cy, int32_t radius, sol_color_t color);
void sol_draw_circle_aa(sol_surface_t *surf, int32_t cx, int32_t cy, int32_t radius, int32_t thickness, sol_color_t color);
void sol_fill_ellipse_aa(sol_surface_t *surf, int32_t cx, int32_t cy, int32_t rx, int32_t ry, sol_color_t color);
void sol_fill_rounded_rect_aa(sol_surface_t *surf, sol_rect_t rect, int32_t radius, sol_color_t color);
void sol_fill_rounded_rect_ex_aa(sol_surface_t *surf, sol_rect_t rect, sol_corner_radii_t radii, sol_color_t color);
void sol_draw_rounded_rect_aa(sol_surface_t *surf, sol_rect_t rect, int32_t radius, int32_t thickness, sol_color_t color);
void sol_fill_triangle_aa(sol_surface_t *surf, int32_t x0, int32_t y0, int32_t x1, int32_t y1, int32_t x2, int32_t y2, sol_color_t color);
```

### Effects
```c
void sol_blur_rect(sol_surface_t *surf, sol_rect_t rect, int32_t radius);
void sol_blur_rounded_rect(sol_surface_t *surf, sol_rect_t rect, int32_t corner_radius, int32_t blur_radius);
void sol_draw_box_shadow(sol_surface_t *surf, sol_rect_t rect, int32_t corner_radius, int32_t offset_x, int32_t offset_y, int32_t blur_radius, int32_t spread, sol_color_t color);
void sol_apply_noise(sol_surface_t *surf, sol_rect_t rect, uint8_t amount, uint32_t seed);
```

---

## 6. Vector Paths & Polygons (`sol_path.c`)

```c
/* Bezier Curves */
void sol_draw_quad_bezier(sol_surface_t *surf, int32_t x0, int32_t y0, int32_t cx, int32_t cy, int32_t x1, int32_t y1, sol_color_t color, bool aa);
void sol_draw_cubic_bezier(sol_surface_t *surf, int32_t x0, int32_t y0, int32_t c1x, int32_t c1y, int32_t c2x, int32_t c2y, int32_t x1, int32_t y1, sol_color_t color, bool aa);

/* Path Construction */
sol_status_t sol_path_init(sol_path_t *path, sol_arena_t *arena);
void         sol_path_reset(sol_path_t *path);
sol_status_t sol_path_move_to(sol_path_t *path, int32_t x, int32_t y);
sol_status_t sol_path_line_to(sol_path_t *path, int32_t x, int32_t y);
sol_status_t sol_path_quad_to(sol_path_t *path, int32_t cx, int32_t cy, int32_t x, int32_t y);
sol_status_t sol_path_cubic_to(sol_path_t *path, int32_t c1x, int32_t c1y, int32_t c2x, int32_t c2y, int32_t x, int32_t y);
sol_status_t sol_path_arc_to(sol_path_t *path, int32_t cx, int32_t cy, int32_t rx, int32_t ry, int32_t start_deg, int32_t end_deg);
sol_status_t sol_path_close(sol_path_t *path);

/* Polygon & Path Rendering */
void sol_fill_polygon(sol_surface_t *surf, const sol_point_t *pts, size_t count, sol_fill_rule_t rule, sol_color_t color, sol_arena_t *scratch, bool aa);
void sol_fill_path(sol_surface_t *surf, const sol_path_t *path, sol_fill_rule_t rule, sol_color_t color, sol_arena_t *scratch, bool aa);
void sol_stroke_path(sol_surface_t *surf, const sol_path_t *path, int32_t thickness, sol_line_cap_t cap, sol_line_join_t join, sol_color_t color, sol_arena_t *scratch);
```

---

## 7. Blitting, Image Codecs & Transforms (`sol_blit.c`, `sol_image.c`, `sol_png.c`, `sol_gif.c`, `sol_jpeg.c`)

### Blitting & Transforms
```c
void sol_blit(sol_surface_t *dst, int32_t dx, int32_t dy, const sol_surface_t *src);
void sol_blit_rect(sol_surface_t *dst, int32_t dx, int32_t dy, const sol_surface_t *src, sol_rect_t src_rect, sol_blend_mode_t mode);
void sol_blit_tinted(sol_surface_t *dst, int32_t dx, int32_t dy, const sol_surface_t *src, sol_rect_t src_rect, sol_color_t tint);
void sol_blit_alpha_mask(sol_surface_t *dst, int32_t dx, int32_t dy, const uint8_t *mask, int32_t mask_w, int32_t mask_h, int32_t mask_stride, sol_rect_t src_rect, sol_color_t color);
void sol_blit_scaled(sol_surface_t *dst, sol_rect_t dst_rect, const sol_surface_t *src, sol_rect_t src_rect, bool bilinear, sol_blend_mode_t mode);
void sol_blit_9slice(sol_surface_t *dst, sol_rect_t dst_rect, const sol_surface_t *src, sol_rect_t src_rect, sol_9slice_t margins, bool bilinear, sol_blend_mode_t mode);
void sol_blit_transformed(sol_surface_t *dst, const sol_surface_t *src, sol_rect_t src_rect, sol_mat2x3_t transform, bool bilinear, sol_blend_mode_t mode);

/* Affine 2x3 Matrices (16.16 fixed-point) */
sol_mat2x3_t sol_mat2x3_identity(void);
sol_mat2x3_t sol_mat2x3_translate(int32_t tx, int32_t ty);
sol_mat2x3_t sol_mat2x3_scale_fp16(int32_t sx_fp16, int32_t sy_fp16);
sol_mat2x3_t sol_mat2x3_rotate_deg(int32_t deg);
sol_mat2x3_t sol_mat2x3_mul(sol_mat2x3_t a, sol_mat2x3_t b);

/* Surface Orientation */
void sol_surface_flip_h(sol_surface_t *surf);
void sol_surface_flip_v(sol_surface_t *surf);
sol_status_t sol_surface_rotate_90(sol_surface_t *dst, const sol_surface_t *src, int32_t cw_turns);
```

### Image Codecs & Probe (PNG, QOI, BMP, TGA, PPM, ICO/CUR, GIF, JPEG)
Supported formats in `sol_image_format_t`: `SOL_IMG_UNKNOWN`, `SOL_IMG_PPM`, `SOL_IMG_BMP`, `SOL_IMG_TGA`, `SOL_IMG_QOI`, `SOL_IMG_PNG`, `SOL_IMG_ICO`, `SOL_IMG_GIF`, `SOL_IMG_JPEG`.

PNG encoder uses a compile-time 256-entry CRC32 table and LZ77 + fixed-Huffman DEFLATE with automatic stored-block fallback. JPEG decoder supports `SOF0`/`SOF1`/`SOF2` (progressive), `DRI`/`RSTn`, 8/16-bit `DQT`, and `APP1` EXIF Orientation (`1..8`).

```c
typedef struct sol_image_info {
    sol_image_format_t format;
    int32_t width;
    int32_t height;
    int32_t bits_per_pixel;
    bool has_alpha;
    uint32_t frame_count;
} sol_image_info_t;

void sol_image_destroy(sol_image_t *img);
sol_image_format_t sol_image_detect(const uint8_t *data, size_t size);
sol_status_t sol_image_probe_mem(sol_image_info_t *out_info, const uint8_t *data, size_t size);

/* In-memory decoders (pass arena != NULL for zero-heap/freestanding) */
sol_status_t sol_image_load_mem(sol_image_t *img, const uint8_t *data, size_t size, sol_arena_t *arena);
sol_status_t sol_image_load_ppm_mem(sol_image_t *img, const uint8_t *data, size_t size, sol_arena_t *arena);
sol_status_t sol_image_load_bmp_mem(sol_image_t *img, const uint8_t *data, size_t size, sol_arena_t *arena);
sol_status_t sol_image_load_tga_mem(sol_image_t *img, const uint8_t *data, size_t size, sol_arena_t *arena);
sol_status_t sol_image_load_qoi_mem(sol_image_t *img, const uint8_t *data, size_t size, sol_arena_t *arena);
sol_status_t sol_image_load_png_mem(sol_image_t *img, const uint8_t *data, size_t size, sol_arena_t *arena);
sol_status_t sol_image_load_ico_mem(sol_image_t *img, const uint8_t *data, size_t size, int32_t preferred_size, sol_arena_t *arena);
sol_status_t sol_image_load_gif_mem(sol_image_t *img, const uint8_t *data, size_t size, sol_arena_t *arena);
sol_status_t sol_image_load_jpeg_mem(sol_image_t *img, const uint8_t *data, size_t size, sol_arena_t *arena);

/* In-memory encoders (pass out_buf == NULL to query exact byte size) */
sol_status_t sol_image_encode_ppm(const sol_surface_t *surf, uint8_t *out_buf, size_t capacity, size_t *out_written);
sol_status_t sol_image_encode_bmp(const sol_surface_t *surf, uint8_t *out_buf, size_t capacity, size_t *out_written);
sol_status_t sol_image_encode_tga(const sol_surface_t *surf, uint8_t *out_buf, size_t capacity, size_t *out_written);
sol_status_t sol_image_encode_qoi(const sol_surface_t *surf, uint8_t *out_buf, size_t capacity, size_t *out_written);
sol_status_t sol_image_encode_png(const sol_surface_t *surf, uint8_t *out_buf, size_t capacity, size_t *out_written);
sol_status_t sol_image_encode_gif(const sol_surface_t *surf, uint8_t *out_buf, size_t capacity, size_t *out_written);
sol_status_t sol_image_encode_jpeg(const sol_surface_t *surf, int32_t quality, uint8_t *out_buf, size_t capacity, size_t *out_written);

/* Animated GIF (multi-frame, LZW 9..12-bit, disposal modes 0..3, median-cut) */
typedef struct sol_gif_frame {
    uint32_t *pixels;
    uint32_t delay_ms;
} sol_gif_frame_t;

typedef struct sol_gif_anim {
    int32_t width;
    int32_t height;
    uint32_t loop_count; /* 0 = infinite */
    sol_gif_frame_t *frames;
    size_t frame_count;
    bool owns_memory;
} sol_gif_anim_t;

void         sol_gif_destroy(sol_gif_anim_t *anim);
sol_status_t sol_gif_load_mem(sol_gif_anim_t *anim, const uint8_t *data, size_t size, sol_arena_t *arena);
sol_status_t sol_gif_encode_mem(const sol_gif_frame_t *frames, size_t frame_count, int32_t width, int32_t height, uint32_t loop_count, uint8_t *out_buf, size_t capacity, size_t *out_written);

#if !defined(SOL_FREESTANDING) && !defined(SOL_NO_STDIO)
sol_status_t sol_image_probe_file(sol_image_info_t *out_info, const char *path);
sol_status_t sol_image_load_file(sol_image_t *img, const char *path, sol_arena_t *arena);
sol_status_t sol_image_save_file(const sol_surface_t *surf, const char *path, sol_image_format_t fmt);
#endif
```

---

## 8. Unicode, Fonts & Text Layout (`sol_utf8.c`, `sol_font.c`, `sol_ttf.c`, `sol_text.c`)

### Unicode Helpers
```c
bool   sol_utf8_next(const char **cursor, const char *end, uint32_t *out_cp);
size_t sol_utf8_encode(uint32_t cp, char out_buf[4]);
size_t sol_utf8_strlen(const char *str, size_t byte_len);
size_t sol_utf16_to_utf8(const uint16_t *src, size_t src_len, char *dst, size_t dst_cap);
size_t sol_utf8_to_utf16(const char *src, size_t src_bytes, uint16_t *dst, size_t dst_cap);

bool sol_cp_is_ascii(uint32_t cp);
bool sol_cp_is_space(uint32_t cp);
bool sol_cp_is_breakable(uint32_t cp);
bool sol_cp_is_zero_width(uint32_t cp);
bool sol_cp_is_wide(uint32_t cp);
```

### Font Engines
The TTF/OTF glyph atlas size and LRU slot count are compile-time configurable via `SOL_TTF_ATLAS_W`, `SOL_TTF_ATLAS_H`, and `SOL_TTF_CACHE_SLOTS` (defaults: `512`, `512`, `256`).
```c
void sol_font_destroy(sol_font_t *font);
void sol_font_set_fallback(sol_font_t *font, sol_font_t *fallback);

/* Raw Bitmap, PSF1/PSF2, HEX, BDF */
sol_status_t sol_font_init_bitmap(sol_font_t *font, const uint8_t *glyph_table, int32_t width, int32_t height, uint32_t first_cp, uint32_t glyph_count, bool lsb_first);
sol_status_t sol_font_load_psf_mem(sol_font_t *font, const uint8_t *data, size_t size, sol_arena_t *arena);
sol_status_t sol_font_load_hex_mem(sol_font_t *font, const uint8_t *data, size_t size, sol_arena_t *arena);
sol_status_t sol_font_load_bdf_mem(sol_font_t *font, const uint8_t *data, size_t size, sol_arena_t *arena);

/* Vector TTF/OTF/TTC */
sol_status_t sol_font_load_ttf_mem(sol_font_t *font, const uint8_t *data, size_t size, int32_t default_px_height, sol_arena_t *arena);
sol_status_t sol_font_set_size(sol_font_t *font, int32_t px_height);
int32_t      sol_font_get_kerning(const sol_font_t *font, uint32_t cp_left, uint32_t cp_right, int32_t px_height);
bool         sol_font_get_atlas(const sol_font_t *font, const uint8_t **out_pixels, int32_t *out_w, int32_t *out_h, uint32_t *out_version);
```

### Text Measurement, Styling, Command Recording & Hit-Testing
```c
sol_text_style_t sol_text_style_default(sol_color_t color);

void       sol_text_measure(sol_font_t *font, const char *utf8, size_t byte_len, const sol_text_style_t *style, int32_t max_width, sol_text_wrap_t wrap, sol_text_metrics_t *out_metrics);
void       sol_text_draw(sol_surface_t *surf, sol_font_t *font, int32_t x, int32_t y, const char *utf8, size_t byte_len, const sol_text_style_t *style);
void       sol_text_draw_box(sol_surface_t *surf, sol_font_t *font, sol_rect_t box, const char *utf8, size_t byte_len, const sol_text_style_t *style, sol_text_align_t align, sol_text_valign_t valign, sol_text_wrap_t wrap);
void       sol_text_record_box(sol_cmd_list_t *cmds, sol_font_t *font, sol_rect_t box, const char *utf8, size_t byte_len, const sol_text_style_t *style, sol_text_align_t align, sol_text_valign_t valign, sol_text_wrap_t wrap);
size_t     sol_text_hit_test(sol_font_t *font, const char *utf8, size_t byte_len, const sol_text_style_t *style, int32_t max_width, sol_text_wrap_t wrap, int32_t rel_x, int32_t rel_y);
sol_rect_t sol_text_cursor_rect(sol_font_t *font, const char *utf8, size_t byte_len, const sol_text_style_t *style, int32_t max_width, sol_text_wrap_t wrap, size_t byte_cursor);
```

---

## 9. Layout Engine & UI Widgets (`sol_layout.c`, `sol_ui.c`)

### Flexbox Layout Tree (`sol_node_t`)
```c
sol_layout_style_t sol_layout_style_default(void);
void        sol_node_init(sol_node_t *node);
void        sol_node_add_child(sol_node_t *parent, sol_node_t *child);
void        sol_node_remove(sol_node_t *node);
void        sol_layout_compute(sol_node_t *root, sol_rect_t bounds);
sol_node_t *sol_node_hit_test(sol_node_t *root, int32_t x, int32_t y);
```

### UI Context & Dual-Path Execution (Software + GPU Command List)
`SOL_WIDGET_SCROLL` supports mouse wheel scrolling and draggable scrollbar thumb interaction. `SOL_WIDGET_TEXT_INPUT` tracks horizontal scroll (`input_scroll_x`) automatically. `SOL_WIDGET_CANVAS` supports both `on_draw` (software) and `on_record` (GPU command stream). Widget toggle/checkbox/radio transitions use frame-rate independent `dt_ms` from `sol_input_t.now_ms`.
```c
typedef void (*sol_widget_draw_fn)(const sol_widget_t *w, sol_surface_t *surf, sol_rect_t rect, void *user_data);
typedef void (*sol_widget_record_fn)(const sol_widget_t *w, sol_cmd_list_t *cmds, sol_rect_t rect, void *user_data);

sol_theme_t sol_theme_dark(void);
sol_theme_t sol_theme_light(void);
sol_theme_t sol_theme_equinox(void);

void sol_ui_init(sol_ui_ctx_t *ctx, sol_font_t *font, const sol_theme_t *theme);
void sol_ui_set_clipboard(sol_ui_ctx_t *ctx, sol_clipboard_get_fn get_fn, sol_clipboard_set_fn set_fn, void *user_data);
void sol_ui_step(sol_ui_ctx_t *ctx, sol_widget_t *root, sol_rect_t bounds, const sol_input_t *input);
void sol_ui_render(const sol_ui_ctx_t *ctx, const sol_widget_t *root, sol_surface_t *surf);
void sol_ui_record(const sol_ui_ctx_t *ctx, const sol_widget_t *root, sol_cmd_list_t *cmds);
```

### Declarative Widget Initializers
```c
void sol_ui_box(sol_ui_ctx_t *ctx, sol_widget_t *w, sol_widget_t *parent);
void sol_ui_label(sol_ui_ctx_t *ctx, sol_widget_t *w, sol_widget_t *parent, const char *text);
void sol_ui_button(sol_ui_ctx_t *ctx, sol_widget_t *w, sol_widget_t *parent, const char *label);
void sol_ui_checkbox(sol_ui_ctx_t *ctx, sol_widget_t *w, sol_widget_t *parent, const char *label, bool checked);
void sol_ui_toggle(sol_ui_ctx_t *ctx, sol_widget_t *w, sol_widget_t *parent, const char *label, bool checked);
void sol_ui_radio(sol_ui_ctx_t *ctx, sol_widget_t *w, sol_widget_t *parent, const char *label, int32_t group_id, bool checked);
void sol_ui_tabs(sol_ui_ctx_t *ctx, sol_widget_t *w, sol_widget_t *parent, const char *const *labels, int32_t count, int32_t active_tab);
void sol_ui_slider(sol_ui_ctx_t *ctx, sol_widget_t *w, sol_widget_t *parent, int32_t min_val, int32_t max_val, int32_t value);
void sol_ui_progress(sol_ui_ctx_t *ctx, sol_widget_t *w, sol_widget_t *parent, int32_t min_val, int32_t max_val, int32_t value);
void sol_ui_input(sol_ui_ctx_t *ctx, sol_widget_t *w, sol_widget_t *parent, char *buf, size_t cap, const char *placeholder);
void sol_ui_scroll(sol_ui_ctx_t *ctx, sol_widget_t *w, sol_widget_t *parent);
void sol_ui_separator(sol_ui_ctx_t *ctx, sol_widget_t *w, sol_widget_t *parent);
void sol_ui_window(sol_ui_ctx_t *ctx, sol_widget_t *w, sol_widget_t *parent, const char *title, sol_rect_t initial_rect);
void sol_ui_modal(sol_ui_ctx_t *ctx, sol_widget_t *w, sol_widget_t *parent, const char *title, int32_t width, int32_t height);
void sol_ui_menu(sol_ui_ctx_t *ctx, sol_widget_t *w, sol_widget_t *parent, int32_t x, int32_t y, int32_t width);
void sol_ui_dock(sol_ui_ctx_t *ctx, sol_widget_t *w, sol_widget_t *parent, sol_layout_dir_t dir);
void sol_ui_workspaces(sol_ui_ctx_t *ctx, sol_widget_t *w, sol_widget_t *parent, int32_t count, int32_t active_ws);
void sol_ui_tray_icon(sol_ui_ctx_t *ctx, sol_widget_t *w, sol_widget_t *parent, const sol_surface_t *icon, const char *tooltip);
void sol_ui_canvas(sol_ui_ctx_t *ctx, sol_widget_t *w, sol_widget_t *parent, sol_widget_draw_fn on_draw, void *user_data);
```

---

## 10. Platform Backends (`backends/sol_backend.h`)

### Window Lifecycle & Presentation
```c
sol_window_t *sol_window_create(const char *title, int32_t width, int32_t height);
sol_window_t *sol_window_create_ex(const sol_window_desc_t *desc);
void          sol_window_destroy(sol_window_t *win);
void          sol_window_set_title(sol_window_t *win, const char *title);
void          sol_window_set_paint_cb(sol_window_t *win, sol_paint_fn cb, void *user_data);

bool           sol_window_poll_event(sol_window_t *win, sol_event_t *out_ev);
sol_surface_t *sol_window_surface(sol_window_t *win);
void           sol_window_present(sol_window_t *win);
void           sol_window_present_rect(sol_window_t *win, sol_rect_t dirty);
```

### High-Resolution Timers
```c
uint64_t sol_time_ms(void);
uint64_t sol_time_ns(void);
void     sol_sleep_ms(uint32_t ms);
```

### Native Backend Accessors
```c
/* Windows (sol_backend_win32.c) */
void *sol_win32_get_hwnd(const sol_window_t *win);

/* Linux / FreeBSD X11 (backends/linux/sol_backend_x11.h) */
bool sol_x11_get_window(const sol_window_t *win, Display **display, Window *window);

/* macOS Cocoa / Metal (backends/macos/sol_backend_cocoa.h) */
void *sol_cocoa_get_metal_device(const sol_window_t *win);
void *sol_cocoa_get_metal_queue(const sol_window_t *win);
void *sol_cocoa_get_metal_layer(const sol_window_t *win);

/* Android NDK (backends/android/sol_backend_android.h) */
void           sol_android_set_app(struct android_app *app);
ANativeWindow *sol_android_get_native_window(const sol_window_t *win);

/* Bare-Metal Raw Framebuffer (backends/sol_backend_fb_raw.c) */
size_t        sol_raw_fb_storage_size(void);
sol_window_t *sol_raw_fb_attach(void *storage, size_t storage_size, void *hw_fb, int32_t width, int32_t height, int32_t hw_pitch_bytes, sol_pixel_format_t hw_fmt, uint32_t *back_pixels, bool dither);
void          sol_raw_fb_push_event(sol_window_t *win, const sol_event_t *ev);
void          sol_raw_fb_set_timers(uint64_t (*time_ns_fn)(void), void (*sleep_ms_fn)(uint32_t));
```

---

## 11. SIMD & CPU Features (`sol_simd.c`)

```c
enum sol_cpu_flags {
    SOL_CPU_SSE2 = 1u << 0,
    SOL_CPU_AVX2 = 1u << 1,
    SOL_CPU_NEON = 1u << 2
};

uint32_t    sol_cpu_features(void);
const char *sol_simd_backend_name(void);
void        sol_simd_set_enabled(bool enabled);
bool        sol_simd_is_enabled(void);
```

---

## 12. Multithreading & Parallel Dispatch (`sol_mt.c`)

Thread pool over Win32 `CreateThread` or POSIX `pthread` (compiles to a single-threaded no-op under `SOL_FREESTANDING` or `SOL_NO_THREADS`). Pass `num_threads == 0` to auto-detect CPU cores (capped at 16).
```c
typedef void (*sol_mt_range_fn)(int32_t start, int32_t end, void *user_data);

sol_status_t sol_mt_init(int32_t num_threads);
void         sol_mt_shutdown(void);
int32_t      sol_mt_thread_count(void);
void         sol_mt_parallel_for(int32_t start, int32_t end, int32_t min_grain, sol_mt_range_fn fn, void *user_data);
```

---

## 13. 2D Render Command Stream & GPU Backends (`sol_cmd.c`, `backends/gpu/sol_gpu.h`)

### Command List Lifecycle & Recorders
```c
sol_status_t sol_cmd_list_init_fixed(sol_cmd_list_t *list, sol_cmd_t *backing, size_t capacity);
sol_status_t sol_cmd_list_init(sol_cmd_list_t *list, size_t initial_capacity);
void         sol_cmd_list_destroy(sol_cmd_list_t *list);
void         sol_cmd_list_reset(sol_cmd_list_t *list);
sol_status_t sol_cmd_push(sol_cmd_list_t *list, const sol_cmd_t *cmd);

void sol_cmd_set_clip(sol_cmd_list_t *list, sol_rect_t clip);
void sol_cmd_clear(sol_cmd_list_t *list, sol_color_t color);
void sol_cmd_fill_rect(sol_cmd_list_t *list, sol_rect_t rect, sol_color_t color);
void sol_cmd_fill_rounded_rect_ex(sol_cmd_list_t *list, sol_rect_t rect, sol_corner_radii_t radii, sol_color_t color);
void sol_cmd_draw_rounded_rect(sol_cmd_list_t *list, sol_rect_t rect, int32_t radius, int32_t thickness, sol_color_t color);
void sol_cmd_fill_circle(sol_cmd_list_t *list, int32_t cx, int32_t cy, int32_t radius, sol_color_t color);
void sol_cmd_draw_circle(sol_cmd_list_t *list, int32_t cx, int32_t cy, int32_t radius, int32_t thickness, sol_color_t color);
void sol_cmd_draw_line_aa(sol_cmd_list_t *list, int32_t x0, int32_t y0, int32_t x1, int32_t y1, int32_t thickness, sol_color_t color);
void sol_cmd_gradient_4(sol_cmd_list_t *list, sol_rect_t rect, sol_color_t tl, sol_color_t tr, sol_color_t br, sol_color_t bl);
void sol_cmd_box_shadow(sol_cmd_list_t *list, sol_rect_t rect, int32_t corner_radius, int32_t offset_x, int32_t offset_y, int32_t blur_radius, int32_t spread, sol_color_t color);
void sol_cmd_blur_rounded(sol_cmd_list_t *list, sol_rect_t rect, int32_t corner_radius, int32_t blur_radius);
void sol_cmd_blit(sol_cmd_list_t *list, sol_rect_t dst_rect, const sol_surface_t *src, sol_rect_t src_rect, sol_color_t tint, bool bilinear, sol_blend_mode_t mode, uint64_t gpu_tex_id);
void sol_cmd_alpha_mask(sol_cmd_list_t *list, int32_t dx, int32_t dy, const uint8_t *mask, int32_t mask_w, int32_t mask_h, int32_t mask_stride, sol_rect_t src_rect, sol_color_t color, uint64_t gpu_tex_id);

/* Zero-copy external GPU texture import (ID3D11ShaderResourceView*, GLuint, or MTLTexture*) */
void sol_cmd_blit_gpu_tex(sol_cmd_list_t *list, sol_rect_t dst_rect, uint64_t native_tex_handle, sol_rect_t src_px_rect, int32_t tex_w, int32_t tex_h, sol_color_t tint, bool bilinear, sol_blend_mode_t mode);

/* Software SIMD/MT replay */
void sol_cmd_exec_software(const sol_cmd_list_t *list, sol_surface_t *dst);
```

### Hardware GPU Executor (`backends/gpu/sol_gpu.h`)
Supports D3D11 (`sol_gpu_d3d11.c`), OpenGL 3.3 Core (`sol_gpu_wgl.c`, `sol_gpu_glx.c`, `sol_gpu_gl.c`), OpenGL ES 3.0 / EGL (`sol_gpu_egl.c` + `sol_gpu_gl.c`), and Metal (`sol_gpu_metal.m`).
```c
typedef enum sol_gpu_api {
    SOL_GPU_AUTO = 0,
    SOL_GPU_D3D11,
    SOL_GPU_OPENGL,
    SOL_GPU_METAL
} sol_gpu_api_t;

sol_gpu_t    *sol_gpu_create(sol_window_t *win);
sol_gpu_t    *sol_gpu_create_api(sol_window_t *win, sol_gpu_api_t api);
void          sol_gpu_destroy(sol_gpu_t *gpu);
bool          sol_gpu_exec(sol_gpu_t *gpu, const sol_cmd_list_t *cmds, int32_t width, int32_t height);
void          sol_gpu_present(sol_gpu_t *gpu, bool vsync);
const char   *sol_gpu_adapter_name(const sol_gpu_t *gpu);
sol_gpu_api_t sol_gpu_get_api(const sol_gpu_t *gpu);
```

---

## 14. Animation Engine (`sol_anim.c`)

Pure integer and 16.16 fixed-point (`SOL_ANIM_FX16_ONE = 65536`), zero `float`, zero `libm`, freestanding-safe.

### Easing, Cubic Bezier & Custom Callbacks
```c
int32_t sol_ease_eval(sol_ease_kind_t kind, int32_t t_fp16);
int32_t sol_bezier_eval(sol_bezier_t bezier, int32_t t_fp16);
int32_t sol_ease_eval_ex(sol_ease_kind_t kind, sol_bezier_t bezier, sol_ease_fn custom, void *user_data, int32_t t_fp16);

int32_t     sol_anim_lerp_i32(int32_t a, int32_t b, int32_t t_fp16);
sol_color_t sol_anim_lerp_color(sol_color_t a, sol_color_t b, int32_t t_fp16, bool linear_gamma);
sol_point_t sol_anim_lerp_point(sol_point_t a, sol_point_t b, int32_t t_fp16);
sol_rect_t  sol_anim_lerp_rect(sol_rect_t a, sol_rect_t b, int32_t t_fp16);
```

### Keyframes, Seekable Tracks & Timelines
```c
sol_keyframe_t sol_kf_i32(int64_t time, int32_t val, sol_ease_kind_t ease);
sol_keyframe_t sol_kf_color(int64_t time, sol_color_t color, sol_ease_kind_t ease);
sol_keyframe_t sol_kf_point(int64_t time, sol_point_t pt, sol_ease_kind_t ease);
sol_keyframe_t sol_kf_rect(int64_t time, sol_rect_t rect, sol_ease_kind_t ease);
sol_keyframe_t sol_kf_bezier(int64_t time, int32_t val, sol_bezier_t bezier);
sol_keyframe_t sol_kf_custom(int64_t time, int32_t val, sol_ease_fn fn, void *user_data);

sol_status_t sol_track_init(sol_anim_track_t *track, const sol_keyframe_t *frames, size_t count, sol_anim_val_kind_t val_kind, sol_anim_loop_t loop);
int32_t      sol_track_eval_i32(const sol_anim_track_t *track, int64_t time);
sol_color_t  sol_track_eval_color(const sol_anim_track_t *track, int64_t time);
sol_point_t  sol_track_eval_point(const sol_anim_track_t *track, int64_t time);
sol_rect_t   sol_track_eval_rect(const sol_anim_track_t *track, int64_t time);

void    sol_timeline_init(sol_timeline_t *tl, int64_t duration, sol_anim_loop_t loop);
void    sol_timeline_play(sol_timeline_t *tl);
void    sol_timeline_pause(sol_timeline_t *tl);
void    sol_timeline_reset(sol_timeline_t *tl);
void    sol_timeline_seek(sol_timeline_t *tl, int64_t time);
int64_t sol_timeline_step(sol_timeline_t *tl, int64_t dt);
```

### Damped Springs & Stagger Tweens
```c
void    sol_spring_init(sol_spring_t *s, int32_t initial_fp16, int32_t stiffness, int32_t damping);
void    sol_spring_retarget(sol_spring_t *s, int32_t target_fp16);
void    sol_spring_snap(sol_spring_t *s, int32_t value_fp16);
int32_t sol_spring_step(sol_spring_t *s, uint32_t dt_ms);
bool    sol_spring_is_settled(const sol_spring_t *s);

void        sol_tween_init(sol_tween_t *tw, int64_t delay, int64_t duration, sol_ease_kind_t ease, sol_anim_loop_t loop);
void        sol_tween_restart(sol_tween_t *tw);
int32_t     sol_tween_eval(const sol_tween_t *tw);
int32_t     sol_tween_step(sol_tween_t *tw, int64_t dt);
int32_t     sol_tween_lerp_i32(const sol_tween_t *tw, int32_t from, int32_t to);
sol_color_t sol_tween_lerp_color(const sol_tween_t *tw, sol_color_t from, sol_color_t to, bool linear_gamma);
```

---

## 15. Video Pipeline Interface (`sol_video.c`)

Converts external decoder output (`SOL_VFMT_ARGB8888`, `SOL_VFMT_I420`, `SOL_VFMT_NV12`, `SOL_VFMT_NV21`, `SOL_VFMT_YUY2`) using integer fixed-point BT.601 or BT.709 matrices (limited or full range) with optional multithreaded row splitting. Also provides A/V clock sync hooks and zero-copy GPU texture recording.

```c
sol_status_t sol_video_convert_to_surface(const sol_video_frame_t *frame, sol_surface_t *dst);
sol_status_t sol_video_frame_record(sol_cmd_list_t *cmds, const sol_video_frame_t *frame, sol_rect_t dst_rect, bool bilinear);

void               sol_video_sync_init(sol_video_sync_t *sync);
void               sol_video_sync_set_audio_clock(sol_video_sync_t *sync, int64_t audio_pts_us);
int64_t            sol_video_sync_step(sol_video_sync_t *sync, int64_t dt_us);
sol_video_action_t sol_video_sync_decide(sol_video_sync_t *sync, int64_t frame_pts_us);
```
