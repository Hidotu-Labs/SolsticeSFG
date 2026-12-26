/*
 * SolsticeSFG - macOS Metal Hardware GPU Backend (Phase 10.2)
 * Compiles MSL Uber-Shader via Apple driver, zero external dependencies.
 * Link with: -framework Cocoa -framework Metal -framework QuartzCore
 * SPDX-License-Identifier: Zlib OR MIT
 */

#ifdef __APPLE__

#import <Cocoa/Cocoa.h>
#import <Metal/Metal.h>
#import <QuartzCore/QuartzCore.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../macos/sol_backend_cocoa.h"
#include "sol_gpu.h"

#define SOL__MTL_MAX_INST 16384u
#define SOL__MTL_TEX_SLOTS 64u

#if __has_feature(objc_arc)
    #define SOL_MTL_BRIDGE(T, p) ((__bridge T)(p))
#else
    #define SOL_MTL_BRIDGE(T, p) ((T)(p))
#endif

typedef struct sol_mtl_inst {
    float x, y, w, h;
    float bx, by, bw, bh;
    float r_tl, r_tr, r_br, r_bl;
    float p0, p1, p2, p3;
    float uv0x, uv0y, uv1x, uv1y;
    uint32_t col0, col1, col2, col3;
    uint32_t kind, pad0, pad1, pad2;
} sol_mtl_inst_t;

typedef struct sol_mtl_cb {
    float screen_w;
    float screen_h;
    float dir_x;
    float dir_y;
} sol_mtl_cb_t;

typedef struct sol_mtl_tex_slot {
    bool used;
    const void *key_ptr;
    uint64_t last_ver;
    int32_t w;
    int32_t h;
    bool is_r8;
    id<MTLTexture> tex;
    uint32_t last_used;
} sol_mtl_tex_slot_t;

typedef struct sol_gpu_metal {
    sol_gpu_t base;
    int32_t w;
    int32_t h;
    char adapter_name[128];

    id<MTLDevice> dev;
    id<MTLCommandQueue> queue;
    CAMetalLayer *layer;

    id<MTLRenderPipelineState> pso_uber;
    id<MTLRenderPipelineState> pso_blur_h;
    id<MTLSamplerState> samp_point;
    id<MTLSamplerState> samp_linear;
    id<MTLBuffer> inst_buf;
    id<MTLTexture> dummy_tex;

    id<MTLTexture> scene_tex;
    id<MTLTexture> blur_tex_a;
    id<MTLTexture> blur_tex_b;

    sol_mtl_tex_slot_t tex_cache[SOL__MTL_TEX_SLOTS];
    uint32_t tex_clock;
    sol_mtl_inst_t *inst_cpu;
    void *batches;
    bool frame_ready;
} sol_gpu_metal_t;

static const char *const k_sol_mtl_shader =
    "#include <metal_stdlib>\n"
    "using namespace metal;\n"
    "struct SolMtlInst {\n"
    "    float4 rect;\n"
    "    float4 box;\n"
    "    float4 rad;\n"
    "    float4 parm;\n"
    "    float4 uvr;\n"
    "    uint4  cols;\n"
    "    uint   kind;\n"
    "    uint   pad0;\n"
    "    uint   pad1;\n"
    "    uint   pad2;\n"
    "};\n"
    "struct SolMtlCB {\n"
    "    float2 u_screen;\n"
    "    float2 u_dir;\n"
    "};\n"
    "struct PSIn {\n"
    "    float4 pos  [[position]];\n"
    "    float2 px;\n"
    "    float2 luv;\n"
    "    float4 rect [[flat]];\n"
    "    float4 box  [[flat]];\n"
    "    float4 rad  [[flat]];\n"
    "    float4 parm [[flat]];\n"
    "    float4 uvr  [[flat]];\n"
    "    uint4  cols [[flat]];\n"
    "    uint   kind [[flat]];\n"
    "};\n"
    "vertex PSIn vs_main(uint vid [[vertex_id]], uint iid [[instance_id]],\n"
    "                   device const SolMtlInst *insts [[buffer(0)]],\n"
    "                   constant SolMtlCB &cb [[buffer(1)]]) {\n"
    "    constant float2 corners[6] = {\n"
    "        float2(0.0, 0.0), float2(1.0, 0.0), float2(0.0, 1.0),\n"
    "        float2(0.0, 1.0), float2(1.0, 0.0), float2(1.0, 1.0)\n"
    "    };\n"
    "    SolMtlInst inst = insts[iid];\n"
    "    float2 c = corners[vid];\n"
    "    float2 px = inst.rect.xy + c * inst.rect.zw;\n"
    "    float2 ndc = float2((px.x / cb.u_screen.x) * 2.0 - 1.0, 1.0 - (px.y / cb.u_screen.y) * 2.0);\n"
    "    PSIn o;\n"
    "    o.pos = float4(ndc, 0.0, 1.0);\n"
    "    o.px = px;\n"
    "    o.luv = c;\n"
    "    o.rect = inst.rect;\n"
    "    o.box = inst.box;\n"
    "    o.rad = inst.rad;\n"
    "    o.parm = inst.parm;\n"
    "    o.uvr = inst.uvr;\n"
    "    o.cols = inst.cols;\n"
    "    o.kind = inst.kind;\n"
    "    return o;\n"
    "}\n"
    "static float4 unpack_argb(uint c) {\n"
    "    return float4(float((c >> 16) & 0xFFu), float((c >> 8) & 0xFFu),\n"
    "                  float(c & 0xFFu), float((c >> 24) & 0xFFu)) / 255.0;\n"
    "}\n"
    "static float sd_rbox(float2 p, float2 b, float4 rad) {\n"
    "    float2 r2 = (p.x > 0.0) ? float2(rad.y, rad.z) : float2(rad.x, rad.w);\n"
    "    float r = (p.y > 0.0) ? r2.y : r2.x;\n"
    "    r = min(r, min(b.x, b.y));\n"
    "    float2 q = abs(p) - b + r;\n"
    "    return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - r;\n"
    "}\n"
    "fragment float4 ps_main(PSIn i [[stage_in]],\n"
    "                        constant SolMtlCB &cb [[buffer(1)]],\n"
    "                        texture2d<float> g_tex [[texture(0)]],\n"
    "                        sampler g_samp [[sampler(0)]]) {\n"
    "    float4 c0 = unpack_argb(i.cols.x);\n"
    "    if (i.kind == 0u) return c0;\n"
    "    if (i.kind == 1u) {\n"
    "        float d = sd_rbox(i.px - (i.rect.xy + i.rect.zw * 0.5), i.rect.zw * 0.5, i.rad);\n"
    "        return float4(c0.rgb, c0.a * saturate(0.5 - d));\n"
    "    }\n"
    "    if (i.kind == 2u) {\n"
    "        float d = sd_rbox(i.px - (i.box.xy + i.box.zw * 0.5), i.box.zw * 0.5, i.rad);\n"
    "        float cov = saturate(0.5 - d) * saturate(0.5 + d + i.parm.x);\n"
    "        return float4(c0.rgb, c0.a * cov);\n"
    "    }\n"
    "    if (i.kind == 3u) {\n"
    "        float d = length(i.px - i.parm.yz) - i.parm.x;\n"
    "        return float4(c0.rgb, c0.a * saturate(0.5 - d));\n"
    "    }\n"
    "    if (i.kind == 4u) {\n"
    "        float d = abs(length(i.px - i.parm.yz) - i.parm.x) - i.parm.w * 0.5;\n"
    "        return float4(c0.rgb, c0.a * saturate(0.5 - d));\n"
    "    }\n"
    "    if (i.kind == 5u) {\n"
    "        float2 a = i.uvr.xy;\n"
    "        float2 b = i.uvr.zw;\n"
    "        float2 ba = b - a;\n"
    "        float h = clamp(dot(i.px - a, ba) / max(dot(ba, ba), 1e-6), 0.0, 1.0);\n"
    "        float d = length((i.px - a) - ba * h) - max(i.parm.x * 0.5, 0.5);\n"
    "        return float4(c0.rgb, c0.a * saturate(0.5 - d));\n"
    "    }\n"
    "    if (i.kind == 6u) {\n"
    "        float4 c1 = unpack_argb(i.cols.y);\n"
    "        float4 c2 = unpack_argb(i.cols.z);\n"
    "        float4 c3 = unpack_argb(i.cols.w);\n"
    "        return mix(mix(c0, c1, i.luv.x), mix(c3, c2, i.luv.x), i.luv.y);\n"
    "    }\n"
    "    if (i.kind == 7u) {\n"
    "        float d = sd_rbox(i.px - (i.box.xy + i.box.zw * 0.5), i.box.zw * 0.5, i.rad);\n"
    "        float blur = max(i.parm.x, 1.0);\n"
    "        float t = saturate((blur - d) / (2.0 * blur));\n"
    "        return float4(c0.rgb, c0.a * (t * t * (3.0 - 2.0 * t)));\n"
    "    }\n"
    "    if (i.kind == 8u) {\n"
    "        float2 uv = mix(i.uvr.xy, i.uvr.zw, i.luv);\n"
    "        return g_tex.sample(g_samp, uv, level(0.0)) * c0;\n"
    "    }\n"
    "    if (i.kind == 9u) {\n"
    "        float2 uv = mix(i.uvr.xy, i.uvr.zw, i.luv);\n"
    "        return float4(c0.rgb, c0.a * g_tex.sample(g_samp, uv, level(0.0)).r);\n"
    "    }\n"
    "    float d = sd_rbox(i.px - (i.rect.xy + i.rect.zw * 0.5), i.rect.zw * 0.5, i.rad);\n"
    "    float cov = saturate(0.5 - d);\n"
    "    if (cov <= 0.001) discard_fragment();\n"
    "    float2 suv = i.px / cb.u_screen;\n"
    "    float2 step_v = float2(0.0, i.parm.x / (4.0 * cb.u_screen.y));\n"
    "    float4 acc = g_tex.sample(g_samp, suv, level(0.0)) * 0.22;\n"
    "    acc += g_tex.sample(g_samp, suv + step_v * 1.0, level(0.0)) * 0.19;\n"
    "    acc += g_tex.sample(g_samp, suv - step_v * 1.0, level(0.0)) * 0.19;\n"
    "    acc += g_tex.sample(g_samp, suv + step_v * 2.5, level(0.0)) * 0.13;\n"
    "    acc += g_tex.sample(g_samp, suv - step_v * 2.5, level(0.0)) * 0.13;\n"
    "    acc += g_tex.sample(g_samp, suv + step_v * 4.0, level(0.0)) * 0.07;\n"
    "    acc += g_tex.sample(g_samp, suv - step_v * 4.0, level(0.0)) * 0.07;\n"
    "    return float4(acc.rgb, cov);\n"
    "}\n"
    "fragment float4 ps_blur_h(PSIn i [[stage_in]],\n"
    "                          constant SolMtlCB &cb [[buffer(1)]],\n"
    "                          texture2d<float> g_tex [[texture(0)]],\n"
    "                          sampler g_samp [[sampler(0)]]) {\n"
    "    float2 suv = i.px / cb.u_screen;\n"
    "    float2 step_h = float2(i.parm.x / (4.0 * cb.u_screen.x), 0.0);\n"
    "    float4 acc = g_tex.sample(g_samp, suv, level(0.0)) * 0.22;\n"
    "    acc += g_tex.sample(g_samp, suv + step_h * 1.0, level(0.0)) * 0.19;\n"
    "    acc += g_tex.sample(g_samp, suv - step_h * 1.0, level(0.0)) * 0.19;\n"
    "    acc += g_tex.sample(g_samp, suv + step_h * 2.5, level(0.0)) * 0.13;\n"
    "    acc += g_tex.sample(g_samp, suv - step_h * 2.5, level(0.0)) * 0.13;\n"
    "    acc += g_tex.sample(g_samp, suv + step_h * 4.0, level(0.0)) * 0.07;\n"
    "    acc += g_tex.sample(g_samp, suv - step_h * 4.0, level(0.0)) * 0.07;\n"
    "    return float4(acc.rgb, 1.0);\n"
    "}\n";

static void sol__mtl_release_targets(sol_gpu_metal_t *gpu) {
#if !__has_feature(objc_arc)
    [gpu->scene_tex release];
    [gpu->blur_tex_a release];
    [gpu->blur_tex_b release];
#endif
    gpu->scene_tex = nil;
    gpu->blur_tex_a = nil;
    gpu->blur_tex_b = nil;
}

static bool sol__mtl_create_targets(sol_gpu_metal_t *gpu, int32_t w, int32_t h) {
    MTLTextureDescriptor *td;
    sol__mtl_release_targets(gpu);
    if (w <= 0 || h <= 0) {
        return false;
    }

    td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                                            width:(NSUInteger)w
                                                           height:(NSUInteger)h
                                                        mipmapped:NO];
    td.storageMode = MTLStorageModePrivate;
    td.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
    gpu->scene_tex = [gpu->dev newTextureWithDescriptor:td];
    gpu->blur_tex_b = [gpu->dev newTextureWithDescriptor:td];

    td.usage = MTLTextureUsageShaderRead;
    gpu->blur_tex_a = [gpu->dev newTextureWithDescriptor:td];

    if (gpu->scene_tex == nil || gpu->blur_tex_a == nil || gpu->blur_tex_b == nil) {
        sol__mtl_release_targets(gpu);
        return false;
    }

    gpu->layer.drawableSize = CGSizeMake((CGFloat)w, (CGFloat)h);
    gpu->w = w;
    gpu->h = h;
    return true;
}

static id<MTLTexture> sol__mtl_acquire_tex(sol_gpu_metal_t *gpu, const void *pixels, int32_t w,
                                           int32_t h, int32_t stride_px, bool is_r8, uint64_t ver) {
    size_t i;
    size_t free_idx = (size_t)-1;
    size_t lru_idx = 0u;
    uint32_t oldest = 0xFFFFFFFFu;
    sol_mtl_tex_slot_t *slot;
    NSUInteger row_bytes = (NSUInteger)stride_px * (is_r8 ? 1u : 4u);

    gpu->tex_clock++;

    for (i = 0u; i < SOL__MTL_TEX_SLOTS; ++i) {
        sol_mtl_tex_slot_t *s = &gpu->tex_cache[i];
        if (s->used && s->key_ptr == pixels && s->w == w && s->h == h && s->is_r8 == is_r8) {
            s->last_used = gpu->tex_clock;
            if (s->last_ver != ver) {
                [s->tex replaceRegion:MTLRegionMake2D(0u, 0u, (NSUInteger)w, (NSUInteger)h)
                           mipmapLevel:0u
                             withBytes:pixels
                           bytesPerRow:row_bytes];
                s->last_ver = ver;
            }
            return s->tex;
        }
        if (!s->used && free_idx == (size_t)-1) {
            free_idx = i;
        } else if (s->used && s->last_used < oldest) {
            oldest = s->last_used;
            lru_idx = i;
        }
    }

    slot = &gpu->tex_cache[(free_idx != (size_t)-1) ? free_idx : lru_idx];
#if !__has_feature(objc_arc)
    [slot->tex release];
#endif
    slot->tex = nil;

    {
        MTLTextureDescriptor *td = [MTLTextureDescriptor
            texture2DDescriptorWithPixelFormat:(is_r8 ? MTLPixelFormatR8Unorm
                                                      : MTLPixelFormatBGRA8Unorm)
                                         width:(NSUInteger)w
                                        height:(NSUInteger)h
                                     mipmapped:NO];
        td.usage = MTLTextureUsageShaderRead;
        slot->tex = [gpu->dev newTextureWithDescriptor:td];
        if (slot->tex == nil) {
            slot->used = false;
            return gpu->dummy_tex;
        }
        [slot->tex replaceRegion:MTLRegionMake2D(0u, 0u, (NSUInteger)w, (NSUInteger)h)
                     mipmapLevel:0u
                       withBytes:pixels
                     bytesPerRow:row_bytes];
    }

    slot->used = true;
    slot->key_ptr = pixels;
    slot->last_ver = ver;
    slot->w = w;
    slot->h = h;
    slot->is_r8 = is_r8;
    slot->last_used = gpu->tex_clock;
    return slot->tex;
}

static void sol__mtl_destroy(sol_gpu_t *base) {
    sol_gpu_metal_t *gpu = (sol_gpu_metal_t *)base;
    size_t i;
    if (gpu == NULL) {
        return;
    }
    @autoreleasepool {
        for (i = 0u; i < SOL__MTL_TEX_SLOTS; ++i) {
#if !__has_feature(objc_arc)
            [gpu->tex_cache[i].tex release];
#endif
            gpu->tex_cache[i].tex = nil;
        }
        sol__mtl_release_targets(gpu);
        gpu->dummy_tex = nil;
        #if !__has_feature(objc_arc)
                [gpu->inst_buf release];
                [gpu->samp_linear release];
                [gpu->samp_point release];
                [gpu->pso_blur_h release];
                [gpu->pso_uber release];
        #endif
    }
    free(gpu->batches);
    free(gpu->inst_cpu);
    free(gpu);
}

typedef enum sol__mtl_op { SOL__MTL_DRAW = 0, SOL__MTL_CLIP, SOL__MTL_BLUR } sol__mtl_op_t;

typedef struct sol__mtl_batch {
    sol__mtl_op_t op;
    NSUInteger start_inst;
    NSUInteger count;
    sol_rect_t rect;
    id<MTLTexture> tex;
    bool linear;
} sol__mtl_batch_t;

static void sol__mtl_set_scissor(id<MTLRenderCommandEncoder> enc, const sol_gpu_metal_t *gpu,
                                 sol_rect_t clip) {
    sol_rect_t r = sol_rect_intersect(SOL_RECT(0, 0, gpu->w, gpu->h), clip);
    MTLScissorRect sr;
    sr.x = (NSUInteger)r.x;
    sr.y = (NSUInteger)r.y;
    sr.width = (NSUInteger)((r.w > 0) ? r.w : 0);
    sr.height = (NSUInteger)((r.h > 0) ? r.h : 0);
    [enc setScissorRect:sr];
}

static bool sol__mtl_exec(sol_gpu_t *base, const sol_cmd_list_t *cmds, int32_t width,
                          int32_t height) {
    sol_gpu_metal_t *gpu = (sol_gpu_metal_t *)base;
    sol__mtl_batch_t *batches = (sol__mtl_batch_t *)gpu->batches;
    size_t n_batches = 0u;
    size_t n_inst = 0u;
    size_t i;
    MTLClearColor clear_col = MTLClearColorMake(0.0, 0.0, 0.0, 1.0);
    bool has_clear = false;
    sol_rect_t active_clip;

    if (gpu == NULL || cmds == NULL || cmds->cmds == NULL || width <= 0 || height <= 0) {
        return false;
    }

    @autoreleasepool {
        if (width != gpu->w || height != gpu->h) {
            if (!sol__mtl_create_targets(gpu, width, height)) {
                return false;
            }
        }

        active_clip = SOL_RECT(0, 0, gpu->w, gpu->h);

        for (i = 0u; i < cmds->count && n_inst < SOL__MTL_MAX_INST && n_batches < 2048u; ++i) {
            const sol_cmd_t *c = &cmds->cmds[i];
            sol_mtl_inst_t inst;
            id<MTLTexture> tex = gpu->dummy_tex;
            bool use_linear = false;

            if (c->kind == SOL_CMD_CLEAR && i == 0u) {
                clear_col = MTLClearColorMake((double)SOL_COLOR_R(c->color) / 255.0,
                                              (double)SOL_COLOR_G(c->color) / 255.0,
                                              (double)SOL_COLOR_B(c->color) / 255.0,
                                              (double)SOL_COLOR_A(c->color) / 255.0);
                has_clear = true;
                continue;
            }
            if (c->kind == SOL_CMD_SET_CLIP) {
                active_clip = sol_rect_intersect(SOL_RECT(0, 0, gpu->w, gpu->h), c->rect);
                batches[n_batches].op = SOL__MTL_CLIP;
                batches[n_batches].rect = active_clip;
                n_batches++;
                continue;
            }

            memset(&inst, 0, sizeof(inst));

            if (c->kind == SOL_CMD_CLEAR) {
                inst.kind = 0u;
                inst.x = (float)active_clip.x;
                inst.y = (float)active_clip.y;
                inst.w = (float)active_clip.w;
                inst.h = (float)active_clip.h;
                inst.col0 = c->color;
            } else if (c->kind == SOL_CMD_RECT) {
                inst.kind = 0u;
                inst.x = (float)c->rect.x;
                inst.y = (float)c->rect.y;
                inst.w = (float)c->rect.w;
                inst.h = (float)c->rect.h;
                inst.col0 = c->color;
            } else if (c->kind == SOL_CMD_ROUNDED_RECT) {
                inst.kind = 1u;
                inst.x = (float)c->rect.x;
                inst.y = (float)c->rect.y;
                inst.w = (float)c->rect.w;
                inst.h = (float)c->rect.h;
                inst.r_tl = (float)c->radii.tl;
                inst.r_tr = (float)c->radii.tr;
                inst.r_br = (float)c->radii.br;
                inst.r_bl = (float)c->radii.bl;
                inst.col0 = c->color;
            } else if (c->kind == SOL_CMD_ROUNDED_BORDER) {
                inst.kind = 2u;
                inst.x = (float)c->rect.x - 1.0f;
                inst.y = (float)c->rect.y - 1.0f;
                inst.w = (float)c->rect.w + 2.0f;
                inst.h = (float)c->rect.h + 2.0f;
                inst.bx = (float)c->rect.x;
                inst.by = (float)c->rect.y;
                inst.bw = (float)c->rect.w;
                inst.bh = (float)c->rect.h;
                inst.r_tl = (float)c->radii.tl;
                inst.r_tr = (float)c->radii.tl;
                inst.r_br = (float)c->radii.tl;
                inst.r_bl = (float)c->radii.tl;
                inst.p0 = (float)c->thickness;
                inst.col0 = c->color;
            } else if (c->kind == SOL_CMD_CIRCLE) {
                float rad = (float)c->spread;
                float pad = rad + (float)c->thickness * 0.5f + 2.0f;
                inst.kind = (c->thickness <= 0) ? 3u : 4u;
                inst.x = (float)c->x0 - pad;
                inst.y = (float)c->y0 - pad;
                inst.w = pad * 2.0f;
                inst.h = pad * 2.0f;
                inst.p0 = rad;
                inst.p1 = (float)c->x0;
                inst.p2 = (float)c->y0;
                inst.p3 = (float)c->thickness;
                inst.col0 = c->color;
            } else if (c->kind == SOL_CMD_LINE_AA) {
                float pad = (float)c->thickness * 0.5f + 2.0f;
                float min_x = (float)((c->x0 < c->x1) ? c->x0 : c->x1) - pad;
                float min_y = (float)((c->y0 < c->y1) ? c->y0 : c->y1) - pad;
                float max_x = (float)((c->x0 > c->x1) ? c->x0 : c->x1) + pad;
                float max_y = (float)((c->y0 > c->y1) ? c->y0 : c->y1) + pad;
                inst.kind = 5u;
                inst.x = min_x;
                inst.y = min_y;
                inst.w = max_x - min_x;
                inst.h = max_y - min_y;
                inst.p0 = (float)c->thickness;
                inst.uv0x = (float)c->x0;
                inst.uv0y = (float)c->y0;
                inst.uv1x = (float)c->x1;
                inst.uv1y = (float)c->y1;
                inst.col0 = c->color;
            } else if (c->kind == SOL_CMD_GRADIENT_4) {
                inst.kind = 6u;
                inst.x = (float)c->rect.x;
                inst.y = (float)c->rect.y;
                inst.w = (float)c->rect.w;
                inst.h = (float)c->rect.h;
                inst.col0 = c->color;
                inst.col1 = c->c1;
                inst.col2 = c->c2;
                inst.col3 = c->c3;
            } else if (c->kind == SOL_CMD_BOX_SHADOW) {
                float blur = (float)((c->blur_radius < 0) ? 0 : c->blur_radius);
                float sp = (float)c->spread;
                float bx = (float)(c->rect.x + c->offset_x) - sp;
                float by = (float)(c->rect.y + c->offset_y) - sp;
                float bw = (float)c->rect.w + sp * 2.0f;
                float bh = (float)c->rect.h + sp * 2.0f;
                float rad = (float)(c->radii.tl + c->spread);
                if (rad < 0.0f) {
                    rad = 0.0f;
                }
                inst.kind = 7u;
                inst.x = bx - blur;
                inst.y = by - blur;
                inst.w = bw + blur * 2.0f;
                inst.h = bh + blur * 2.0f;
                inst.bx = bx;
                inst.by = by;
                inst.bw = bw;
                inst.bh = bh;
                inst.r_tl = rad;
                inst.r_tr = rad;
                inst.r_br = rad;
                inst.r_bl = rad;
                inst.p0 = blur;
                inst.col0 = c->color;
            } else if (c->kind == SOL_CMD_BLUR_ROUNDED) {
                inst.kind = 10u;
                inst.x = (float)c->rect.x;
                inst.y = (float)c->rect.y;
                inst.w = (float)c->rect.w;
                inst.h = (float)c->rect.h;
                inst.r_tl = (float)c->radii.tl;
                inst.r_tr = (float)c->radii.tl;
                inst.r_br = (float)c->radii.tl;
                inst.r_bl = (float)c->radii.tl;
                inst.p0 = (float)c->blur_radius;
                gpu->inst_cpu[n_inst] = inst;
                batches[n_batches].op = SOL__MTL_BLUR;
                batches[n_batches].start_inst = (NSUInteger)n_inst;
                batches[n_batches].count = 1u;
                batches[n_batches].rect = sol_rect_intersect(active_clip, c->rect);
                n_inst++;
                n_batches++;
                continue;
            } else if (c->kind == SOL_CMD_BLIT_SURFACE && c->src_surf != NULL &&
                       c->src_surf->pixels != NULL && c->src_surf->width > 0 &&
                       c->src_surf->height > 0) {
                tex = sol__mtl_acquire_tex(gpu, c->src_surf->pixels, c->src_surf->width,
                                           c->src_surf->height, c->src_surf->stride, false,
                                           ((uint64_t)c->tex_version << 32) ^ c->gpu_tex_id);
                use_linear = c->bilinear;
                inst.kind = 8u;
                inst.x = (float)c->rect.x;
                inst.y = (float)c->rect.y;
                inst.w = (float)c->rect.w;
                inst.h = (float)c->rect.h;
                inst.uv0x = (float)c->src_rect.x / (float)c->src_surf->width;
                inst.uv0y = (float)c->src_rect.y / (float)c->src_surf->height;
                inst.uv1x = (float)(c->src_rect.x + c->src_rect.w) / (float)c->src_surf->width;
                inst.uv1y = (float)(c->src_rect.y + c->src_rect.h) / (float)c->src_surf->height;
                inst.col0 = c->color;
            } else if (c->kind == SOL_CMD_BLIT_ALPHA_MASK && c->mask != NULL && c->mask_w > 0 &&
                       c->mask_h > 0) {
                tex = sol__mtl_acquire_tex(gpu, c->mask, c->mask_w, c->mask_h, c->mask_stride,
                                           true,
                                           ((uint64_t)c->tex_version << 32) ^ c->gpu_tex_id);
                inst.kind = 9u;
                inst.x = (float)c->x0;
                inst.y = (float)c->y0;
                inst.w = (float)c->src_rect.w;
                inst.h = (float)c->src_rect.h;
                inst.uv0x = (float)c->src_rect.x / (float)c->mask_w;
                inst.uv0y = (float)c->src_rect.y / (float)c->mask_h;
                inst.uv1x = (float)(c->src_rect.x + c->src_rect.w) / (float)c->mask_w;
                inst.uv1y = (float)(c->src_rect.y + c->src_rect.h) / (float)c->mask_h;
                inst.col0 = c->color;
            } else if (c->kind == SOL_CMD_BLIT_GPU_TEX && c->gpu_tex_id != 0u && c->mask_w > 0 &&
                       c->mask_h > 0) {
                tex = SOL_MTL_BRIDGE(id<MTLTexture>, (void *)(uintptr_t)c->gpu_tex_id);
                use_linear = c->bilinear;
                inst.kind = 8u;
                inst.x = (float)c->rect.x;
                inst.y = (float)c->rect.y;
                inst.w = (float)c->rect.w;
                inst.h = (float)c->rect.h;
                inst.uv0x = (float)c->src_rect.x / (float)c->mask_w;
                inst.uv0y = (float)c->src_rect.y / (float)c->mask_h;
                inst.uv1x = (float)(c->src_rect.x + c->src_rect.w) / (float)c->mask_w;
                inst.uv1y = (float)(c->src_rect.y + c->src_rect.h) / (float)c->mask_h;
                inst.col0 = c->color;
            } else {
                continue;
            }

            gpu->inst_cpu[n_inst] = inst;
            if (n_batches > 0u && batches[n_batches - 1u].op == SOL__MTL_DRAW &&
                batches[n_batches - 1u].tex == tex &&
                batches[n_batches - 1u].linear == use_linear) {
                batches[n_batches - 1u].count++;
            } else {
                batches[n_batches].op = SOL__MTL_DRAW;
                batches[n_batches].start_inst = (NSUInteger)n_inst;
                batches[n_batches].count = 1u;
                batches[n_batches].tex = tex;
                batches[n_batches].linear = use_linear;
                n_batches++;
            }
            n_inst++;
        }

        if (n_inst > 0u) {
            memcpy([gpu->inst_buf contents], gpu->inst_cpu, n_inst * sizeof(sol_mtl_inst_t));
        }

        {
            id<MTLCommandBuffer> cmd_buf = [gpu->queue commandBuffer];
            id<MTLRenderCommandEncoder> enc = nil;
            sol_mtl_cb_t cb_data;
            bool first_pass = true;

            cb_data.screen_w = (float)gpu->w;
            cb_data.screen_h = (float)gpu->h;
            cb_data.dir_x = 0.0f;
            cb_data.dir_y = 0.0f;
            active_clip = SOL_RECT(0, 0, gpu->w, gpu->h);

            if (n_batches == 0u && has_clear) {
                MTLRenderPassDescriptor *rpd = [MTLRenderPassDescriptor renderPassDescriptor];
                rpd.colorAttachments[0].texture = gpu->scene_tex;
                rpd.colorAttachments[0].loadAction = MTLLoadActionClear;
                rpd.colorAttachments[0].clearColor = clear_col;
                rpd.colorAttachments[0].storeAction = MTLStoreActionStore;
                enc = [cmd_buf renderCommandEncoderWithDescriptor:rpd];
                [enc endEncoding];
                enc = nil;
            }

            for (i = 0u; i < n_batches; ++i) {
                const sol__mtl_batch_t *b = &batches[i];

                if (b->op == SOL__MTL_CLIP) {
                    active_clip = b->rect;
                    if (enc != nil) {
                        sol__mtl_set_scissor(enc, gpu, active_clip);
                    }
                    continue;
                }

                if (b->op == SOL__MTL_DRAW) {
                    if (enc == nil) {
                        MTLRenderPassDescriptor *rpd = [MTLRenderPassDescriptor renderPassDescriptor];
                        rpd.colorAttachments[0].texture = gpu->scene_tex;
                        rpd.colorAttachments[0].loadAction =
                            (first_pass && has_clear) ? MTLLoadActionClear : MTLLoadActionLoad;
                        rpd.colorAttachments[0].clearColor = clear_col;
                        rpd.colorAttachments[0].storeAction = MTLStoreActionStore;
                        first_pass = false;
                        enc = [cmd_buf renderCommandEncoderWithDescriptor:rpd];
                        [enc setRenderPipelineState:gpu->pso_uber];
                        [enc setVertexBytes:&cb_data length:sizeof(cb_data) atIndex:1u];
                        [enc setFragmentBytes:&cb_data length:sizeof(cb_data) atIndex:1u];
                        sol__mtl_set_scissor(enc, gpu, active_clip);
                    }
                    [enc setVertexBuffer:gpu->inst_buf
                                  offset:b->start_inst * sizeof(sol_mtl_inst_t)
                                 atIndex:0u];
                    [enc setFragmentTexture:b->tex atIndex:0u];
                    [enc setFragmentSamplerState:(b->linear ? gpu->samp_linear : gpu->samp_point)
                                         atIndex:0u];
                    [enc drawPrimitives:MTLPrimitiveTypeTriangle
                            vertexStart:0u
                            vertexCount:6u
                          instanceCount:b->count];
                } else if (b->op == SOL__MTL_BLUR && b->rect.w > 1 && b->rect.h > 1) {
                    id<MTLBlitCommandEncoder> blit;
                    MTLRenderPassDescriptor *rpd;
                    id<MTLRenderCommandEncoder> benc;
                    sol_rect_t pad_r = sol_rect_intersect(SOL_RECT(0, 0, gpu->w, gpu->h),
                                                          sol_rect_inset(b->rect, -24, -24));

                    if (enc != nil) {
                        [enc endEncoding];
                        enc = nil;
                    }

                    blit = [cmd_buf blitCommandEncoder];
                    [blit copyFromTexture:gpu->scene_tex
                              sourceSlice:0u
                              sourceLevel:0u
                             sourceOrigin:MTLOriginMake((NSUInteger)pad_r.x, (NSUInteger)pad_r.y, 0u)
                               sourceSize:MTLSizeMake((NSUInteger)pad_r.w, (NSUInteger)pad_r.h, 1u)
                                toTexture:gpu->blur_tex_a
                         destinationSlice:0u
                         destinationLevel:0u
                        destinationOrigin:MTLOriginMake((NSUInteger)pad_r.x, (NSUInteger)pad_r.y,
                                                        0u)];
                    [blit endEncoding];

                    rpd = [MTLRenderPassDescriptor renderPassDescriptor];
                    rpd.colorAttachments[0].texture = gpu->blur_tex_b;
                    rpd.colorAttachments[0].loadAction = MTLLoadActionDontCare;
                    rpd.colorAttachments[0].storeAction = MTLStoreActionStore;
                    benc = [cmd_buf renderCommandEncoderWithDescriptor:rpd];
                    [benc setRenderPipelineState:gpu->pso_blur_h];
                    [benc setVertexBytes:&cb_data length:sizeof(cb_data) atIndex:1u];
                    [benc setFragmentBytes:&cb_data length:sizeof(cb_data) atIndex:1u];
                    [benc setVertexBuffer:gpu->inst_buf
                                   offset:b->start_inst * sizeof(sol_mtl_inst_t)
                                  atIndex:0u];
                    [benc setFragmentTexture:gpu->blur_tex_a atIndex:0u];
                    [benc setFragmentSamplerState:gpu->samp_linear atIndex:0u];
                    sol__mtl_set_scissor(benc, gpu, pad_r);
                    [benc drawPrimitives:MTLPrimitiveTypeTriangle
                             vertexStart:0u
                             vertexCount:6u
                           instanceCount:1u];
                    [benc endEncoding];

                    rpd = [MTLRenderPassDescriptor renderPassDescriptor];
                    rpd.colorAttachments[0].texture = gpu->scene_tex;
                    rpd.colorAttachments[0].loadAction = MTLLoadActionLoad;
                    rpd.colorAttachments[0].storeAction = MTLStoreActionStore;
                    first_pass = false;
                    enc = [cmd_buf renderCommandEncoderWithDescriptor:rpd];
                    [enc setRenderPipelineState:gpu->pso_uber];
                    [enc setVertexBytes:&cb_data length:sizeof(cb_data) atIndex:1u];
                    [enc setFragmentBytes:&cb_data length:sizeof(cb_data) atIndex:1u];
                    [enc setVertexBuffer:gpu->inst_buf
                                  offset:b->start_inst * sizeof(sol_mtl_inst_t)
                                 atIndex:0u];
                    [enc setFragmentTexture:gpu->blur_tex_b atIndex:0u];
                    [enc setFragmentSamplerState:gpu->samp_linear atIndex:0u];
                    sol__mtl_set_scissor(enc, gpu, b->rect);
                    [enc drawPrimitives:MTLPrimitiveTypeTriangle
                            vertexStart:0u
                            vertexCount:6u
                          instanceCount:1u];
                    sol__mtl_set_scissor(enc, gpu, active_clip);
                }
            }

            if (enc != nil) {
                [enc endEncoding];
            }
            [cmd_buf commit];
        }

        gpu->frame_ready = true;
    }

    return true;
}

static void sol__mtl_present(sol_gpu_t *base, bool vsync) {
    sol_gpu_metal_t *gpu = (sol_gpu_metal_t *)base;
    if (gpu == NULL || !gpu->frame_ready || gpu->layer == nil || gpu->scene_tex == nil) {
        return;
    }
    @autoreleasepool {
        id<CAMetalDrawable> drawable;
        if ([gpu->layer respondsToSelector:@selector(setDisplaySyncEnabled:)]) {
            [gpu->layer setDisplaySyncEnabled:(vsync ? YES : NO)];
        }
        drawable = [gpu->layer nextDrawable];
        if (drawable != nil) {
            id<MTLCommandBuffer> cb = [gpu->queue commandBuffer];
            id<MTLBlitCommandEncoder> blit = [cb blitCommandEncoder];
            NSUInteger cw = (drawable.texture.width < (NSUInteger)gpu->w) ? drawable.texture.width
                                                                         : (NSUInteger)gpu->w;
            NSUInteger ch = (drawable.texture.height < (NSUInteger)gpu->h) ? drawable.texture.height
                                                                           : (NSUInteger)gpu->h;
            [blit copyFromTexture:gpu->scene_tex
                      sourceSlice:0u
                      sourceLevel:0u
                     sourceOrigin:MTLOriginMake(0u, 0u, 0u)
                       sourceSize:MTLSizeMake(cw, ch, 1u)
                        toTexture:drawable.texture
                 destinationSlice:0u
                 destinationLevel:0u
                destinationOrigin:MTLOriginMake(0u, 0u, 0u)];
            [blit endEncoding];
            [cb presentDrawable:drawable];
            [cb commit];
        }
    }
}

static const char *sol__mtl_adapter_name(const sol_gpu_t *base) {
    const sol_gpu_metal_t *gpu = (const sol_gpu_metal_t *)base;
    return (gpu != NULL) ? gpu->adapter_name : "None";
}

static const sol_gpu_vtbl_t k_mtl_vtbl = {
    SOL_GPU_METAL,
    sol__mtl_destroy,
    sol__mtl_exec,
    sol__mtl_present,
    sol__mtl_adapter_name,
};

sol_gpu_t *sol_gpu_create_metal(sol_window_t *win) {
    id<MTLDevice> dev;
    id<MTLCommandQueue> queue;
    CAMetalLayer *layer;
    sol_surface_t *surf;
    sol_gpu_metal_t *gpu;
    NSError *err = nil;
    id<MTLLibrary> lib;
    id<MTLFunction> vs_fn;
    id<MTLFunction> ps_uber_fn;
    id<MTLFunction> ps_blur_fn;
    MTLRenderPipelineDescriptor *pdesc;

    if (win == NULL) {
        return NULL;
    }
    surf = sol_window_surface(win);
    dev = SOL_MTL_BRIDGE(id<MTLDevice>, sol_cocoa_get_metal_device(win));
    queue = SOL_MTL_BRIDGE(id<MTLCommandQueue>, sol_cocoa_get_metal_queue(win));
    layer = SOL_MTL_BRIDGE(CAMetalLayer *, sol_cocoa_get_metal_layer(win));
    if (surf == NULL || dev == nil || queue == nil || layer == nil) {
        return NULL;
    }

    gpu = (sol_gpu_metal_t *)calloc(1u, sizeof(sol_gpu_metal_t));
    if (gpu == NULL) {
        return NULL;
    }
    gpu->base.vtbl = &k_mtl_vtbl;
    gpu->dev = dev;
    gpu->queue = queue;
    gpu->layer = layer;
    gpu->inst_cpu = (sol_mtl_inst_t *)calloc(SOL__MTL_MAX_INST, sizeof(sol_mtl_inst_t));
        gpu->batches = calloc(2048u, sizeof(sol__mtl_batch_t));
        if (gpu->inst_cpu == NULL || gpu->batches == NULL) {
            free(gpu->inst_cpu);
            free(gpu);
            return NULL;
        }

    @autoreleasepool {
        const char *dname = [[dev name] UTF8String];
        snprintf(gpu->adapter_name, sizeof(gpu->adapter_name), "Metal (%s)",
                 (dname != NULL) ? dname : "Apple GPU");

        lib = [dev newLibraryWithSource:[NSString stringWithUTF8String:k_sol_mtl_shader]
                                options:nil
                                  error:&err];
        if (lib == nil) {
            if (err != nil) {
                fprintf(stderr, "[Metal Shader] %s\n", [[err localizedDescription] UTF8String]);
            }
            sol__mtl_destroy(&gpu->base);
            return NULL;
        }

        vs_fn = [lib newFunctionWithName:@"vs_main"];
        ps_uber_fn = [lib newFunctionWithName:@"ps_main"];
        ps_blur_fn = [lib newFunctionWithName:@"ps_blur_h"];

        pdesc = [[MTLRenderPipelineDescriptor alloc] init];
        pdesc.vertexFunction = vs_fn;
        pdesc.fragmentFunction = ps_uber_fn;
        pdesc.colorAttachments[0].pixelFormat = MTLPixelFormatBGRA8Unorm;
        pdesc.colorAttachments[0].blendingEnabled = YES;
        pdesc.colorAttachments[0].rgbBlendOperation = MTLBlendOperationAdd;
        pdesc.colorAttachments[0].alphaBlendOperation = MTLBlendOperationAdd;
        pdesc.colorAttachments[0].sourceRGBBlendFactor = MTLBlendFactorSourceAlpha;
        pdesc.colorAttachments[0].destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
        pdesc.colorAttachments[0].sourceAlphaBlendFactor = MTLBlendFactorOne;
        pdesc.colorAttachments[0].destinationAlphaBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
        gpu->pso_uber = [dev newRenderPipelineStateWithDescriptor:pdesc error:&err];

        pdesc.fragmentFunction = ps_blur_fn;
        pdesc.colorAttachments[0].blendingEnabled = NO;
        gpu->pso_blur_h = [dev newRenderPipelineStateWithDescriptor:pdesc error:&err];

#if !__has_feature(objc_arc)
        [pdesc release];
        [vs_fn release];
        [ps_uber_fn release];
        [ps_blur_fn release];
        [lib release];
#endif

        if (gpu->pso_uber == nil || gpu->pso_blur_h == nil) {
            sol__mtl_destroy(&gpu->base);
            return NULL;
        }

        gpu->inst_buf = [dev newBufferWithLength:SOL__MTL_MAX_INST * sizeof(sol_mtl_inst_t)
                                         options:MTLResourceStorageModeShared];

        {
            MTLSamplerDescriptor *sd = [[MTLSamplerDescriptor alloc] init];
            sd.sAddressMode = MTLSamplerAddressModeClampToEdge;
            sd.tAddressMode = MTLSamplerAddressModeClampToEdge;
            sd.minFilter = MTLSamplerMinMagFilterNearest;
            sd.magFilter = MTLSamplerMinMagFilterNearest;
            gpu->samp_point = [dev newSamplerStateWithDescriptor:sd];

            sd.minFilter = MTLSamplerMinMagFilterLinear;
            sd.magFilter = MTLSamplerMinMagFilterLinear;
            gpu->samp_linear = [dev newSamplerStateWithDescriptor:sd];
#if !__has_feature(objc_arc)
            [sd release];
#endif
        }

        {
            uint32_t white_px = 0xFFFFFFFFu;
            gpu->dummy_tex = sol__mtl_acquire_tex(gpu, &white_px, 1, 1, 1, false, 1u);
        }

        if (!sol__mtl_create_targets(gpu, surf->width, surf->height)) {
            sol__mtl_destroy(&gpu->base);
            return NULL;
        }
    }

    return &gpu->base;
}

#endif /* __APPLE__ */
