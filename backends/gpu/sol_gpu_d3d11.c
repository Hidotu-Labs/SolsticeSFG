/*
 * SolsticeSFG - Direct3D 11 Hardware GPU Backend (Phase 10.2)
 * Pure C99 COM (COBJMACROS). Link with: -ld3d11 -ldxgi
 * SPDX-License-Identifier: Zlib OR MIT
 */

#ifndef WIN32_LEAN_AND_MEAN
    #define WIN32_LEAN_AND_MEAN
#endif
#ifndef COBJMACROS
    #define COBJMACROS
#endif

#include <windows.h>
#include <d3d11.h>
#include <dxgi.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sol_gpu.h"

#define SOL__GPU_MAX_INST 16384u
#define SOL__GPU_TEX_SLOTS 64u

static const GUID SOL_IID_ID3D11Texture2D = {
    0x6f15aaf2u, 0xd208u, 0x4e89u, {0x9au, 0xb4u, 0x48u, 0x95u, 0x35u, 0xd3u, 0x4fu, 0x9cu}};

typedef HRESULT(WINAPI *sol_pfn_d3dcompile)(LPCVOID, SIZE_T, LPCSTR, const void *, void *, LPCSTR,
                                            LPCSTR, UINT, UINT, ID3DBlob **, ID3DBlob **);

typedef struct sol_gpu_inst {
    float x, y, w, h;
    float bx, by, bw, bh;
    float r_tl, r_tr, r_br, r_bl;
    float p0, p1, p2, p3;
    float uv0x, uv0y, uv1x, uv1y;
    uint32_t col0, col1, col2, col3;
    uint32_t kind, pad0, pad1, pad2;
} sol_gpu_inst_t;

typedef struct sol_gpu_cb {
    float screen_w;
    float screen_h;
    float dir_x;
    float dir_y;
} sol_gpu_cb_t;

typedef struct sol_gpu_tex_slot {
    bool used;
    const void *key_ptr;
    uint64_t last_ver;
    int32_t w;
    int32_t h;
    bool is_r8;
    ID3D11Texture2D *tex;
    ID3D11ShaderResourceView *srv;
    uint32_t last_used;
} sol_gpu_tex_slot_t;

typedef struct sol_gpu_d3d11 {
    sol_gpu_t base;
    HWND hwnd;
    int32_t w;
    int32_t h;
    char adapter_name[128];

    ID3D11Device *dev;
    ID3D11DeviceContext *ctx;
    IDXGISwapChain *swap;
    ID3D11Texture2D *backbuf_tex;
    ID3D11RenderTargetView *rtv;

    /* Offscreen ping-pong textures for GPU frosted-glass blur */
    ID3D11Texture2D *blur_tex_a;
    ID3D11ShaderResourceView *blur_srv_a;
    ID3D11Texture2D *blur_tex_b;
    ID3D11ShaderResourceView *blur_srv_b;
    ID3D11RenderTargetView *blur_rtv_b;

    ID3D11VertexShader *vs;
    ID3D11PixelShader *ps_uber;
    ID3D11PixelShader *ps_blur_h;
    ID3D11InputLayout *layout;
    ID3D11Buffer *inst_vb;
    ID3D11Buffer *cb;
    ID3D11BlendState *blend_state;
    ID3D11RasterizerState *rast_state;
    ID3D11SamplerState *samp_point;
    ID3D11SamplerState *samp_linear;
    ID3D11ShaderResourceView *dummy_srv;

    sol_gpu_tex_slot_t tex_cache[SOL__GPU_TEX_SLOTS];
    uint32_t tex_clock;

    sol_gpu_inst_t *inst_cpu;
    void *batches;
} sol_gpu_d3d11_t;

/* Forward declarations for vtable */
static void sol__d3d11_destroy(sol_gpu_t *base);
static bool sol__d3d11_exec(sol_gpu_t *base, const sol_cmd_list_t *cmds, int32_t width,
                            int32_t height);
static void sol__d3d11_present(sol_gpu_t *base, bool vsync);
static const char *sol__d3d11_adapter_name(const sol_gpu_t *base);

static const sol_gpu_vtbl_t k_d3d11_vtbl = {
    SOL_GPU_D3D11, sol__d3d11_destroy, sol__d3d11_exec, sol__d3d11_present, sol__d3d11_adapter_name,
};

/* ============================================================================
 * HLSL Shaders (split cleanly < 4095 bytes for ISO C99 -pedantic)
 * ============================================================================ */

static const char *const k_hlsl_vs =
    "cbuffer CB : register(b0) {\n"
    "    float2 u_screen;\n"
    "    float2 u_dir;\n"
    "};\n"
    "struct VSIn {\n"
    "    uint vid : SV_VertexID;\n"
    "    float4 rect : INST0;\n"
    "    float4 box  : INST1;\n"
    "    float4 rad  : INST2;\n"
    "    float4 parm : INST3;\n"
    "    float4 uvr  : INST4;\n"
    "    uint4  cols : INST5;\n"
    "    uint2  meta : INST6;\n"
    "};\n"
    "struct PSIn {\n"
    "    float4 pos  : SV_Position;\n"
    "    float2 px   : TEXCOORD0;\n"
    "    float2 luv  : TEXCOORD1;\n"
    "    nointerpolation float4 rect : TEXCOORD2;\n"
    "    nointerpolation float4 box  : TEXCOORD3;\n"
    "    nointerpolation float4 rad  : TEXCOORD4;\n"
    "    nointerpolation float4 parm : TEXCOORD5;\n"
    "    nointerpolation float4 uvr  : TEXCOORD6;\n"
    "    nointerpolation uint4  cols : TEXCOORD7;\n"
    "    nointerpolation uint   kind : TEXCOORD8;\n"
    "};\n"
    "PSIn vs_main(VSIn v) {\n"
    "    float2 corners[6] = {\n"
    "        float2(0.0, 0.0), float2(1.0, 0.0), float2(0.0, 1.0),\n"
    "        float2(0.0, 1.0), float2(1.0, 0.0), float2(1.0, 1.0)\n"
    "    };\n"
    "    float2 c = corners[v.vid];\n"
    "    float2 px = v.rect.xy + c * v.rect.zw;\n"
    "    float2 ndc = float2((px.x / u_screen.x) * 2.0 - 1.0, 1.0 - (px.y / u_screen.y) * 2.0);\n"
    "    PSIn o;\n"
    "    o.pos = float4(ndc, 0.0, 1.0);\n"
    "    o.px = px;\n"
    "    o.luv = c;\n"
    "    o.rect = v.rect;\n"
    "    o.box = v.box;\n"
    "    o.rad = v.rad;\n"
    "    o.parm = v.parm;\n"
    "    o.uvr = v.uvr;\n"
    "    o.cols = v.cols;\n"
    "    o.kind = v.meta.x;\n"
    "    return o;\n"
    "}\n";

static const char *const k_hlsl_ps_uber =
    "Texture2D g_tex : register(t0);\n"
    "SamplerState g_samp : register(s0);\n"
    "cbuffer CB : register(b0) {\n"
    "    float2 u_screen;\n"
    "    float2 u_dir;\n"
    "};\n"
    "struct PSIn {\n"
    "    float4 pos  : SV_Position;\n"
    "    float2 px   : TEXCOORD0;\n"
    "    float2 luv  : TEXCOORD1;\n"
    "    nointerpolation float4 rect : TEXCOORD2;\n"
    "    nointerpolation float4 box  : TEXCOORD3;\n"
    "    nointerpolation float4 rad  : TEXCOORD4;\n"
    "    nointerpolation float4 parm : TEXCOORD5;\n"
    "    nointerpolation float4 uvr  : TEXCOORD6;\n"
    "    nointerpolation uint4  cols : TEXCOORD7;\n"
    "    nointerpolation uint   kind : TEXCOORD8;\n"
    "};\n"
    "float4 unpack_argb(uint c) {\n"
    "    return float4(float((c >> 16) & 0xFFu), float((c >> 8) & 0xFFu),\n"
    "                  float(c & 0xFFu), float((c >> 24) & 0xFFu)) / 255.0;\n"
    "}\n"
    "float sd_rbox(float2 p, float2 b, float4 rad) {\n"
    "    float2 r2 = (p.x > 0.0) ? float2(rad.y, rad.z) : float2(rad.x, rad.w);\n"
    "    float r = (p.y > 0.0) ? r2.y : r2.x;\n"
    "    r = min(r, min(b.x, b.y));\n"
    "    float2 q = abs(p) - b + r;\n"
    "    return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - r;\n"
    "}\n"
    "float4 ps_main(PSIn i) : SV_Target {\n"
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
    "        float4 top = lerp(c0, c1, i.luv.x);\n"
    "        float4 bot = lerp(c3, c2, i.luv.x);\n"
    "        return lerp(top, bot, i.luv.y);\n"
    "    }\n"
    "    if (i.kind == 7u) {\n"
    "        float d = sd_rbox(i.px - (i.box.xy + i.box.zw * 0.5), i.box.zw * 0.5, i.rad);\n"
    "        float blur = max(i.parm.x, 1.0);\n"
    "        float t = saturate((blur - d) / (2.0 * blur));\n"
    "        float cov = t * t * (3.0 - 2.0 * t);\n"
    "        return float4(c0.rgb, c0.a * cov);\n"
    "    }\n"
    "    if (i.kind == 8u) {\n"
    "        float2 uv = lerp(i.uvr.xy, i.uvr.zw, i.luv);\n"
    "        return g_tex.SampleLevel(g_samp, uv, 0.0) * c0;\n"
    "    }\n"
    "    if (i.kind == 9u) {\n"
    "        float2 uv = lerp(i.uvr.xy, i.uvr.zw, i.luv);\n"
    "        float cov = g_tex.SampleLevel(g_samp, uv, 0.0).r;\n"
    "        return float4(c0.rgb, c0.a * cov);\n"
    "    }\n"
    "    float d = sd_rbox(i.px - (i.rect.xy + i.rect.zw * 0.5), i.rect.zw * 0.5, i.rad);\n"
    "    float cov = saturate(0.5 - d);\n"
    "    if (cov <= 0.001) discard;\n"
    "    float2 suv = i.px / u_screen;\n"
    "    float2 step_v = float2(0.0, i.parm.x / (4.0 * u_screen.y));\n"
    "    float4 acc = g_tex.SampleLevel(g_samp, suv, 0.0) * 0.22;\n"
    "    acc += g_tex.SampleLevel(g_samp, suv + step_v * 1.0, 0.0) * 0.19;\n"
    "    acc += g_tex.SampleLevel(g_samp, suv - step_v * 1.0, 0.0) * 0.19;\n"
    "    acc += g_tex.SampleLevel(g_samp, suv + step_v * 2.5, 0.0) * 0.13;\n"
    "    acc += g_tex.SampleLevel(g_samp, suv - step_v * 2.5, 0.0) * 0.13;\n"
    "    acc += g_tex.SampleLevel(g_samp, suv + step_v * 4.0, 0.0) * 0.07;\n"
    "    acc += g_tex.SampleLevel(g_samp, suv - step_v * 4.0, 0.0) * 0.07;\n"
    "    return float4(acc.rgb, cov);\n"
    "}\n";

static const char *const k_hlsl_ps_blur_h =
    "Texture2D g_tex : register(t0);\n"
    "SamplerState g_samp : register(s0);\n"
    "cbuffer CB : register(b0) {\n"
    "    float2 u_screen;\n"
    "    float2 u_dir;\n"
    "};\n"
    "struct PSIn {\n"
    "    float4 pos  : SV_Position;\n"
    "    float2 px   : TEXCOORD0;\n"
    "    float2 luv  : TEXCOORD1;\n"
    "    nointerpolation float4 rect : TEXCOORD2;\n"
    "    nointerpolation float4 box  : TEXCOORD3;\n"
    "    nointerpolation float4 rad  : TEXCOORD4;\n"
    "    nointerpolation float4 parm : TEXCOORD5;\n"
    "    nointerpolation float4 uvr  : TEXCOORD6;\n"
    "    nointerpolation uint4  cols : TEXCOORD7;\n"
    "    nointerpolation uint   kind : TEXCOORD8;\n"
    "};\n"
    "float4 ps_blur(PSIn i) : SV_Target {\n"
    "    float2 suv = i.px / u_screen;\n"
    "    float2 step_h = float2(i.parm.x / (4.0 * u_screen.x), 0.0);\n"
    "    float4 acc = g_tex.SampleLevel(g_samp, suv, 0.0) * 0.22;\n"
    "    acc += g_tex.SampleLevel(g_samp, suv + step_h * 1.0, 0.0) * 0.19;\n"
    "    acc += g_tex.SampleLevel(g_samp, suv - step_h * 1.0, 0.0) * 0.19;\n"
    "    acc += g_tex.SampleLevel(g_samp, suv + step_h * 2.5, 0.0) * 0.13;\n"
    "    acc += g_tex.SampleLevel(g_samp, suv - step_h * 2.5, 0.0) * 0.13;\n"
    "    acc += g_tex.SampleLevel(g_samp, suv + step_h * 4.0, 0.0) * 0.07;\n"
    "    acc += g_tex.SampleLevel(g_samp, suv - step_h * 4.0, 0.0) * 0.07;\n"
    "    return float4(acc.rgb, 1.0);\n"
    "}\n";

/* ============================================================================
 * Swapchain & Offscreen Target Management
 * ============================================================================ */

static void sol__gpu_release_targets(sol_gpu_d3d11_t *gpu) {
    if (gpu->blur_rtv_b != NULL) {
        ID3D11RenderTargetView_Release(gpu->blur_rtv_b);
        gpu->blur_rtv_b = NULL;
    }
    if (gpu->blur_srv_b != NULL) {
        ID3D11ShaderResourceView_Release(gpu->blur_srv_b);
        gpu->blur_srv_b = NULL;
    }
    if (gpu->blur_tex_b != NULL) {
        ID3D11Texture2D_Release(gpu->blur_tex_b);
        gpu->blur_tex_b = NULL;
    }
    if (gpu->blur_srv_a != NULL) {
        ID3D11ShaderResourceView_Release(gpu->blur_srv_a);
        gpu->blur_srv_a = NULL;
    }
    if (gpu->blur_tex_a != NULL) {
        ID3D11Texture2D_Release(gpu->blur_tex_a);
        gpu->blur_tex_a = NULL;
    }
    if (gpu->rtv != NULL) {
        ID3D11RenderTargetView_Release(gpu->rtv);
        gpu->rtv = NULL;
    }
    if (gpu->backbuf_tex != NULL) {
        ID3D11Texture2D_Release(gpu->backbuf_tex);
        gpu->backbuf_tex = NULL;
    }
}

static bool sol__gpu_create_targets(sol_gpu_d3d11_t *gpu, int32_t w, int32_t h) {
    D3D11_TEXTURE2D_DESC td;
    HRESULT hr;

    hr = IDXGISwapChain_GetBuffer(gpu->swap, 0u, &SOL_IID_ID3D11Texture2D,
                                  (void **)&gpu->backbuf_tex);
    if (FAILED(hr) || gpu->backbuf_tex == NULL) {
        return false;
    }

    hr = ID3D11Device_CreateRenderTargetView(gpu->dev, (ID3D11Resource *)gpu->backbuf_tex, NULL,
                                             &gpu->rtv);
    if (FAILED(hr) || gpu->rtv == NULL) {
        return false;
    }

    memset(&td, 0, sizeof(td));
    td.Width = (UINT)w;
    td.Height = (UINT)h;
    td.MipLevels = 1u;
    td.ArraySize = 1u;
    td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    td.SampleDesc.Count = 1u;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;

    if (FAILED(ID3D11Device_CreateTexture2D(gpu->dev, &td, NULL, &gpu->blur_tex_a)) ||
        FAILED(ID3D11Device_CreateShaderResourceView(gpu->dev, (ID3D11Resource *)gpu->blur_tex_a,
                                                     NULL, &gpu->blur_srv_a)) ||
        FAILED(ID3D11Device_CreateTexture2D(gpu->dev, &td, NULL, &gpu->blur_tex_b)) ||
        FAILED(ID3D11Device_CreateShaderResourceView(gpu->dev, (ID3D11Resource *)gpu->blur_tex_b,
                                                     NULL, &gpu->blur_srv_b)) ||
        FAILED(ID3D11Device_CreateRenderTargetView(gpu->dev, (ID3D11Resource *)gpu->blur_tex_b,
                                                   NULL, &gpu->blur_rtv_b))) {
        return false;
    }

    gpu->w = w;
    gpu->h = h;
    return true;
}

static ID3D11ShaderResourceView *sol__gpu_acquire_tex(sol_gpu_d3d11_t *gpu, const void *pixels,
                                                      int32_t w, int32_t h, int32_t stride_px,
                                                      bool is_r8, uint64_t ver) {
    size_t i;
    size_t free_idx = (size_t)-1;
    size_t lru_idx = 0u;
    uint32_t oldest = 0xFFFFFFFFu;
    sol_gpu_tex_slot_t *slot;
    UINT row_bytes = (UINT)stride_px * (is_r8 ? 1u : 4u);

    gpu->tex_clock++;

    for (i = 0u; i < SOL__GPU_TEX_SLOTS; ++i) {
        sol_gpu_tex_slot_t *s = &gpu->tex_cache[i];
        if (s->used && s->key_ptr == pixels && s->w == w && s->h == h && s->is_r8 == is_r8) {
            s->last_used = gpu->tex_clock;
            if (s->last_ver != ver) {
                ID3D11DeviceContext_UpdateSubresource(gpu->ctx, (ID3D11Resource *)s->tex, 0u, NULL,
                                                      pixels, row_bytes, 0u);
                s->last_ver = ver;
            }
            return s->srv;
        }
        if (!s->used && free_idx == (size_t)-1) {
            free_idx = i;
        } else if (s->used && s->last_used < oldest) {
            oldest = s->last_used;
            lru_idx = i;
        }
    }

    slot = &gpu->tex_cache[(free_idx != (size_t)-1) ? free_idx : lru_idx];
    if (slot->srv != NULL) {
        ID3D11ShaderResourceView_Release(slot->srv);
        slot->srv = NULL;
    }
    if (slot->tex != NULL) {
        ID3D11Texture2D_Release(slot->tex);
        slot->tex = NULL;
    }

    {
        D3D11_TEXTURE2D_DESC td;
        D3D11_SUBRESOURCE_DATA sd;
        memset(&td, 0, sizeof(td));
        td.Width = (UINT)w;
        td.Height = (UINT)h;
        td.MipLevels = 1u;
        td.ArraySize = 1u;
        td.Format = is_r8 ? DXGI_FORMAT_R8_UNORM : DXGI_FORMAT_B8G8R8A8_UNORM;
        td.SampleDesc.Count = 1u;
        td.Usage = D3D11_USAGE_DEFAULT;
        td.BindFlags = D3D11_BIND_SHADER_RESOURCE;

        memset(&sd, 0, sizeof(sd));
        sd.pSysMem = pixels;
        sd.SysMemPitch = row_bytes;

        if (FAILED(ID3D11Device_CreateTexture2D(gpu->dev, &td, &sd, &slot->tex)) ||
            FAILED(ID3D11Device_CreateShaderResourceView(gpu->dev, (ID3D11Resource *)slot->tex,
                                                         NULL, &slot->srv))) {
            slot->used = false;
            return gpu->dummy_srv;
        }
    }

    slot->used = true;
    slot->key_ptr = pixels;
    slot->last_ver = ver;
    slot->w = w;
    slot->h = h;
    slot->is_r8 = is_r8;
    slot->last_used = gpu->tex_clock;
    return slot->srv;
}

sol_gpu_t *sol_gpu_create_d3d11(sol_window_t *win) {
    HWND hwnd;
    sol_surface_t *surf;
    HMODULE d3dcomp;
    union {
        FARPROC fp;
        sol_pfn_d3dcompile fn;
    } u_comp;
    sol_gpu_d3d11_t *gpu;
    DXGI_SWAP_CHAIN_DESC scd;
    D3D_FEATURE_LEVEL fl;
    ID3DBlob *vs_blob = NULL;
    ID3DBlob *ps_blob = NULL;
    ID3DBlob *blur_blob = NULL;
    ID3DBlob *err_blob = NULL;

    if (win == NULL) {
        return NULL;
    }
    hwnd = (HWND)sol_win32_get_hwnd(win);
    surf = sol_window_surface(win);
    if (hwnd == NULL || surf == NULL) {
        return NULL;
    }

    d3dcomp = LoadLibraryA("d3dcompiler_47.dll");
    if (d3dcomp == NULL) {
        d3dcomp = LoadLibraryA("d3dcompiler_43.dll");
    }
    if (d3dcomp == NULL) {
        return NULL;
    }
    u_comp.fp = GetProcAddress(d3dcomp, "D3DCompile");
    if (u_comp.fn == NULL) {
        FreeLibrary(d3dcomp);
        return NULL;
    }

    gpu = (sol_gpu_d3d11_t *)calloc(1u, sizeof(sol_gpu_d3d11_t));
    if (gpu == NULL) {
        FreeLibrary(d3dcomp);
        return NULL;
    }
    gpu->base.vtbl = &k_d3d11_vtbl;
    gpu->hwnd = hwnd;
    gpu->inst_cpu = (sol_gpu_inst_t *)calloc(SOL__GPU_MAX_INST, sizeof(sol_gpu_inst_t));
    gpu->batches = calloc(2048u, sizeof(sol__gpu_batch_t));
    if (gpu->inst_cpu == NULL || gpu->batches == NULL) {
        sol__d3d11_destroy(&gpu->base);
        FreeLibrary(d3dcomp);
        return NULL;
    }

    memset(&scd, 0, sizeof(scd));
    scd.BufferCount = 2u;
    scd.BufferDesc.Width = (UINT)surf->width;
    scd.BufferDesc.Height = (UINT)surf->height;
    scd.BufferDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    scd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    scd.OutputWindow = hwnd;
    scd.SampleDesc.Count = 1u;
    scd.Windowed = TRUE;
    scd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;

    if (FAILED(D3D11CreateDeviceAndSwapChain(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0u, NULL, 0u,
                                             D3D11_SDK_VERSION, &scd, &gpu->swap, &gpu->dev, &fl,
                                             &gpu->ctx))) {
        sol__d3d11_destroy(&gpu->base);
        FreeLibrary(d3dcomp);
        return NULL;
    }

    snprintf(gpu->adapter_name, sizeof(gpu->adapter_name), "D3D11 Hardware");
    {
        IDXGIDevice *dxdev = NULL;
        IDXGIAdapter *adp = NULL;
        static const GUID k_iid_dxdev = {0x54ec77fau,
                                         0x1377u,
                                         0x44e6u,
                                         {0x8cu, 0x32u, 0x88u, 0xfdu, 0x5fu, 0x44u, 0xc8u, 0x4cu}};
        if (SUCCEEDED(ID3D11Device_QueryInterface(gpu->dev, &k_iid_dxdev, (void **)&dxdev)) &&
            dxdev != NULL) {
            if (SUCCEEDED(IDXGIDevice_GetAdapter(dxdev, &adp)) && adp != NULL) {
                DXGI_ADAPTER_DESC ad;
                if (SUCCEEDED(IDXGIAdapter_GetDesc(adp, &ad))) {
                    sol_utf16_to_utf8((const uint16_t *)ad.Description, 128u, gpu->adapter_name,
                                      sizeof(gpu->adapter_name));
                }
                IDXGIAdapter_Release(adp);
            }
            IDXGIDevice_Release(dxdev);
        }
    }

    if (!sol__gpu_create_targets(gpu, surf->width, surf->height)) {
        sol__d3d11_destroy(&gpu->base);
        FreeLibrary(d3dcomp);
        return NULL;
    }

    if (FAILED(u_comp.fn(k_hlsl_vs, strlen(k_hlsl_vs), "sol_vs", NULL, NULL, "vs_main", "vs_4_0",
                         1u << 15, 0u, &vs_blob, &err_blob))) {
        if (err_blob != NULL) {
            fprintf(stderr, "[D3D11 VS] %s\n", (const char *)ID3D10Blob_GetBufferPointer(err_blob));
            ID3D10Blob_Release(err_blob);
        }
        sol__d3d11_destroy(&gpu->base);
        FreeLibrary(d3dcomp);
        return NULL;
    }
    if (FAILED(u_comp.fn(k_hlsl_ps_uber, strlen(k_hlsl_ps_uber), "sol_ps", NULL, NULL, "ps_main",
                         "ps_4_0", 1u << 15, 0u, &ps_blob, &err_blob))) {
        if (err_blob != NULL) {
            fprintf(stderr, "[D3D11 PS] %s\n", (const char *)ID3D10Blob_GetBufferPointer(err_blob));
            ID3D10Blob_Release(err_blob);
        }
        ID3D10Blob_Release(vs_blob);
        sol__d3d11_destroy(&gpu->base);
        FreeLibrary(d3dcomp);
        return NULL;
    }
    if (FAILED(u_comp.fn(k_hlsl_ps_blur_h, strlen(k_hlsl_ps_blur_h), "sol_blur", NULL, NULL,
                         "ps_blur", "ps_4_0", 1u << 15, 0u, &blur_blob, &err_blob))) {
        if (err_blob != NULL) {
            fprintf(stderr, "[D3D11 BLUR] %s\n",
                    (const char *)ID3D10Blob_GetBufferPointer(err_blob));
            ID3D10Blob_Release(err_blob);
        }
        ID3D10Blob_Release(vs_blob);
        ID3D10Blob_Release(ps_blob);
        sol__d3d11_destroy(&gpu->base);
        FreeLibrary(d3dcomp);
        return NULL;
    }

    ID3D11Device_CreateVertexShader(gpu->dev, ID3D10Blob_GetBufferPointer(vs_blob),
                                    ID3D10Blob_GetBufferSize(vs_blob), NULL, &gpu->vs);
    ID3D11Device_CreatePixelShader(gpu->dev, ID3D10Blob_GetBufferPointer(ps_blob),
                                   ID3D10Blob_GetBufferSize(ps_blob), NULL, &gpu->ps_uber);
    ID3D11Device_CreatePixelShader(gpu->dev, ID3D10Blob_GetBufferPointer(blur_blob),
                                   ID3D10Blob_GetBufferSize(blur_blob), NULL, &gpu->ps_blur_h);

    {
        D3D11_INPUT_ELEMENT_DESC ied[7] = {
            {"INST", 0u, DXGI_FORMAT_R32G32B32A32_FLOAT, 0u, 0u, D3D11_INPUT_PER_INSTANCE_DATA, 1u},
            {"INST", 1u, DXGI_FORMAT_R32G32B32A32_FLOAT, 0u, 16u, D3D11_INPUT_PER_INSTANCE_DATA,
             1u},
            {"INST", 2u, DXGI_FORMAT_R32G32B32A32_FLOAT, 0u, 32u, D3D11_INPUT_PER_INSTANCE_DATA,
             1u},
            {"INST", 3u, DXGI_FORMAT_R32G32B32A32_FLOAT, 0u, 48u, D3D11_INPUT_PER_INSTANCE_DATA,
             1u},
            {"INST", 4u, DXGI_FORMAT_R32G32B32A32_FLOAT, 0u, 64u, D3D11_INPUT_PER_INSTANCE_DATA,
             1u},
            {"INST", 5u, DXGI_FORMAT_R32G32B32A32_UINT, 0u, 80u, D3D11_INPUT_PER_INSTANCE_DATA, 1u},
            {"INST", 6u, DXGI_FORMAT_R32G32_UINT, 0u, 96u, D3D11_INPUT_PER_INSTANCE_DATA, 1u}};
        ID3D11Device_CreateInputLayout(gpu->dev, ied, 7u, ID3D10Blob_GetBufferPointer(vs_blob),
                                       ID3D10Blob_GetBufferSize(vs_blob), &gpu->layout);
    }

    ID3D10Blob_Release(vs_blob);
    ID3D10Blob_Release(ps_blob);
    ID3D10Blob_Release(blur_blob);
    FreeLibrary(d3dcomp);

    /* Dynamic Instance Buffer + Constant Buffer */
    {
        D3D11_BUFFER_DESC bd;
        memset(&bd, 0, sizeof(bd));
        bd.ByteWidth = (UINT)(SOL__GPU_MAX_INST * sizeof(sol_gpu_inst_t));
        bd.Usage = D3D11_USAGE_DYNAMIC;
        bd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
        bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        ID3D11Device_CreateBuffer(gpu->dev, &bd, NULL, &gpu->inst_vb);

        memset(&bd, 0, sizeof(bd));
        bd.ByteWidth = sizeof(sol_gpu_cb_t);
        bd.Usage = D3D11_USAGE_DYNAMIC;
        bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        ID3D11Device_CreateBuffer(gpu->dev, &bd, NULL, &gpu->cb);
    }

    /* Alpha Blend State + Scissor Rasterizer + Samplers */
    {
        D3D11_BLEND_DESC bld;
        D3D11_RASTERIZER_DESC rd;
        D3D11_SAMPLER_DESC sd;
        uint32_t white_px = 0xFFFFFFFFu;

        memset(&bld, 0, sizeof(bld));
        bld.RenderTarget[0].BlendEnable = TRUE;
        bld.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
        bld.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
        bld.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
        bld.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
        bld.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
        bld.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
        bld.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
        ID3D11Device_CreateBlendState(gpu->dev, &bld, &gpu->blend_state);

        memset(&rd, 0, sizeof(rd));
        rd.FillMode = D3D11_FILL_SOLID;
        rd.CullMode = D3D11_CULL_NONE;
        rd.ScissorEnable = TRUE;
        rd.DepthClipEnable = TRUE;
        ID3D11Device_CreateRasterizerState(gpu->dev, &rd, &gpu->rast_state);

        memset(&sd, 0, sizeof(sd));
        sd.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT;
        sd.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
        sd.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
        sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        ID3D11Device_CreateSamplerState(gpu->dev, &sd, &gpu->samp_point);

        sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        ID3D11Device_CreateSamplerState(gpu->dev, &sd, &gpu->samp_linear);

        gpu->dummy_srv = sol__gpu_acquire_tex(gpu, &white_px, 1, 1, 1, false, 1u);
    }

    return &gpu->base;
}

static void sol__d3d11_destroy(sol_gpu_t *base) {
    sol_gpu_d3d11_t *gpu = (sol_gpu_d3d11_t *)base;
    size_t i;
    if (gpu == NULL) {
        return;
    }
    for (i = 0u; i < SOL__GPU_TEX_SLOTS; ++i) {
        if (gpu->tex_cache[i].srv != NULL) {
            ID3D11ShaderResourceView_Release(gpu->tex_cache[i].srv);
        }
        if (gpu->tex_cache[i].tex != NULL) {
            ID3D11Texture2D_Release(gpu->tex_cache[i].tex);
        }
    }
    sol__gpu_release_targets(gpu);
    if (gpu->samp_linear != NULL) {
        ID3D11SamplerState_Release(gpu->samp_linear);
    }
    if (gpu->samp_point != NULL) {
        ID3D11SamplerState_Release(gpu->samp_point);
    }
    if (gpu->rast_state != NULL) {
        ID3D11RasterizerState_Release(gpu->rast_state);
    }
    if (gpu->blend_state != NULL) {
        ID3D11BlendState_Release(gpu->blend_state);
    }
    if (gpu->cb != NULL) {
        ID3D11Buffer_Release(gpu->cb);
    }
    if (gpu->inst_vb != NULL) {
        ID3D11Buffer_Release(gpu->inst_vb);
    }
    if (gpu->layout != NULL) {
        ID3D11InputLayout_Release(gpu->layout);
    }
    if (gpu->ps_blur_h != NULL) {
        ID3D11PixelShader_Release(gpu->ps_blur_h);
    }
    if (gpu->ps_uber != NULL) {
        ID3D11PixelShader_Release(gpu->ps_uber);
    }
    if (gpu->vs != NULL) {
        ID3D11VertexShader_Release(gpu->vs);
    }
    if (gpu->ctx != NULL) {
        ID3D11DeviceContext_Release(gpu->ctx);
    }
    if (gpu->swap != NULL) {
        IDXGISwapChain_Release(gpu->swap);
    }
    if (gpu->dev != NULL) {
        ID3D11Device_Release(gpu->dev);
    }
    free(gpu->batches);
    free(gpu->inst_cpu);
    free(gpu);
}

static const char *sol__d3d11_adapter_name(const sol_gpu_t *base) {
    const sol_gpu_d3d11_t *gpu = (const sol_gpu_d3d11_t *)base;
    return (gpu != NULL) ? gpu->adapter_name : "None";
}

/* ============================================================================
 * Command Stream Batch Compiler & Hardware Executor
 * ============================================================================ */

typedef enum sol__gpu_op { SOL__OP_DRAW = 0, SOL__OP_CLIP, SOL__OP_BLUR } sol__gpu_op_t;

typedef struct sol__gpu_batch {
    sol__gpu_op_t op;
    UINT start_inst;
    UINT count;
    sol_rect_t rect;
    ID3D11ShaderResourceView *srv;
    bool linear;
} sol__gpu_batch_t;

static void sol__gpu_set_scissor(sol_gpu_d3d11_t *gpu, sol_rect_t clip) {
    D3D11_RECT sr;
    sol_rect_t r = sol_rect_intersect(SOL_RECT(0, 0, gpu->w, gpu->h), clip);
    sr.left = (LONG)r.x;
    sr.top = (LONG)r.y;
    sr.right = (LONG)(r.x + r.w);
    sr.bottom = (LONG)(r.y + r.h);
    ID3D11DeviceContext_RSSetScissorRects(gpu->ctx, 1u, &sr);
}

static bool sol__d3d11_exec(sol_gpu_t *base, const sol_cmd_list_t *cmds, int32_t width,
                            int32_t height) {
    sol_gpu_d3d11_t *gpu = (sol_gpu_d3d11_t *)base;
    sol__gpu_batch_t *batches = (sol__gpu_batch_t *)gpu->batches;
    size_t n_batches = 0u;
    size_t n_inst = 0u;
    size_t i;
    float clear_rgba[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    bool has_clear = false;
    sol_rect_t active_clip;

    if (gpu == NULL || cmds == NULL || cmds->cmds == NULL || width <= 0 || height <= 0) {
        return false;
    }

    if (width != gpu->w || height != gpu->h) {
        sol__gpu_release_targets(gpu);
        if (FAILED(IDXGISwapChain_ResizeBuffers(gpu->swap, 0u, (UINT)width, (UINT)height,
                                                DXGI_FORMAT_UNKNOWN, 0u)) ||
            !sol__gpu_create_targets(gpu, width, height)) {
            return false;
        }
    }

    active_clip = SOL_RECT(0, 0, gpu->w, gpu->h);

    for (i = 0u; i < cmds->count && n_inst < SOL__GPU_MAX_INST && n_batches < 2048u; ++i) {
        const sol_cmd_t *c = &cmds->cmds[i];
        sol_gpu_inst_t inst;
        ID3D11ShaderResourceView *srv = gpu->dummy_srv;
        bool use_linear = false;

        if (c->kind == SOL_CMD_CLEAR && i == 0u) {
            clear_rgba[0] = (float)SOL_COLOR_R(c->color) / 255.0f;
            clear_rgba[1] = (float)SOL_COLOR_G(c->color) / 255.0f;
            clear_rgba[2] = (float)SOL_COLOR_B(c->color) / 255.0f;
            clear_rgba[3] = (float)SOL_COLOR_A(c->color) / 255.0f;
            has_clear = true;
            continue;
        }

        if (c->kind == SOL_CMD_SET_CLIP) {
            active_clip = sol_rect_intersect(SOL_RECT(0, 0, gpu->w, gpu->h), c->rect);
            batches[n_batches].op = SOL__OP_CLIP;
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
            batches[n_batches].op = SOL__OP_BLUR;
            batches[n_batches].start_inst = (UINT)n_inst;
            batches[n_batches].count = 1u;
            batches[n_batches].rect = sol_rect_intersect(active_clip, c->rect);
            n_inst++;
            n_batches++;
            continue;
        } else if (c->kind == SOL_CMD_BLIT_SURFACE && c->src_surf != NULL &&
                   c->src_surf->pixels != NULL && c->src_surf->width > 0 &&
                   c->src_surf->height > 0) {
            srv = sol__gpu_acquire_tex(gpu, c->src_surf->pixels, c->src_surf->width,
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
            srv = sol__gpu_acquire_tex(gpu, c->mask, c->mask_w, c->mask_h, c->mask_stride, true,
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
            srv = (ID3D11ShaderResourceView *)(uintptr_t)c->gpu_tex_id;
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
        if (n_batches > 0u && batches[n_batches - 1u].op == SOL__OP_DRAW &&
            batches[n_batches - 1u].srv == srv && batches[n_batches - 1u].linear == use_linear) {
            batches[n_batches - 1u].count++;
        } else {
            batches[n_batches].op = SOL__OP_DRAW;
            batches[n_batches].start_inst = (UINT)n_inst;
            batches[n_batches].count = 1u;
            batches[n_batches].srv = srv;
            batches[n_batches].linear = use_linear;
            n_batches++;
        }
        n_inst++;
    }

    if (n_inst > 0u) {
        D3D11_MAPPED_SUBRESOURCE ms;
        if (SUCCEEDED(ID3D11DeviceContext_Map(gpu->ctx, (ID3D11Resource *)gpu->inst_vb, 0u,
                                              D3D11_MAP_WRITE_DISCARD, 0u, &ms))) {
            memcpy(ms.pData, gpu->inst_cpu, n_inst * sizeof(sol_gpu_inst_t));
            ID3D11DeviceContext_Unmap(gpu->ctx, (ID3D11Resource *)gpu->inst_vb, 0u);
        }
    }

    {
        D3D11_MAPPED_SUBRESOURCE ms;
        if (SUCCEEDED(ID3D11DeviceContext_Map(gpu->ctx, (ID3D11Resource *)gpu->cb, 0u,
                                              D3D11_MAP_WRITE_DISCARD, 0u, &ms))) {
            sol_gpu_cb_t *cb_p = (sol_gpu_cb_t *)ms.pData;
            cb_p->screen_w = (float)gpu->w;
            cb_p->screen_h = (float)gpu->h;
            cb_p->dir_x = 0.0f;
            cb_p->dir_y = 0.0f;
            ID3D11DeviceContext_Unmap(gpu->ctx, (ID3D11Resource *)gpu->cb, 0u);
        }
    }

    {
        D3D11_VIEWPORT vp;
        UINT stride = sizeof(sol_gpu_inst_t);
        UINT offset = 0u;
        float blend_f[4] = {0.0f, 0.0f, 0.0f, 0.0f};

        vp.TopLeftX = 0.0f;
        vp.TopLeftY = 0.0f;
        vp.Width = (float)gpu->w;
        vp.Height = (float)gpu->h;
        vp.MinDepth = 0.0f;
        vp.MaxDepth = 1.0f;

        if (has_clear) {
            ID3D11DeviceContext_ClearRenderTargetView(gpu->ctx, gpu->rtv, clear_rgba);
        }
        ID3D11DeviceContext_OMSetRenderTargets(gpu->ctx, 1u, &gpu->rtv, NULL);
        ID3D11DeviceContext_OMSetBlendState(gpu->ctx, gpu->blend_state, blend_f, 0xFFFFFFFFu);
        ID3D11DeviceContext_RSSetViewports(gpu->ctx, 1u, &vp);
        ID3D11DeviceContext_RSSetState(gpu->ctx, gpu->rast_state);
        sol__gpu_set_scissor(gpu, SOL_RECT(0, 0, gpu->w, gpu->h));

        ID3D11DeviceContext_IASetInputLayout(gpu->ctx, gpu->layout);
        ID3D11DeviceContext_IASetVertexBuffers(gpu->ctx, 0u, 1u, &gpu->inst_vb, &stride, &offset);
        ID3D11DeviceContext_IASetPrimitiveTopology(gpu->ctx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

        ID3D11DeviceContext_VSSetShader(gpu->ctx, gpu->vs, NULL, 0u);
        ID3D11DeviceContext_VSSetConstantBuffers(gpu->ctx, 0u, 1u, &gpu->cb);
        ID3D11DeviceContext_PSSetShader(gpu->ctx, gpu->ps_uber, NULL, 0u);
        ID3D11DeviceContext_PSSetConstantBuffers(gpu->ctx, 0u, 1u, &gpu->cb);
    }

    active_clip = SOL_RECT(0, 0, gpu->w, gpu->h);

    for (i = 0u; i < n_batches; ++i) {
        const sol__gpu_batch_t *b = &batches[i];
        if (b->op == SOL__OP_CLIP) {
            active_clip = b->rect;
            sol__gpu_set_scissor(gpu, active_clip);
        } else if (b->op == SOL__OP_DRAW) {
            ID3D11SamplerState *samp = b->linear ? gpu->samp_linear : gpu->samp_point;
            ID3D11DeviceContext_PSSetShaderResources(gpu->ctx, 0u, 1u, &b->srv);
            ID3D11DeviceContext_PSSetSamplers(gpu->ctx, 0u, 1u, &samp);
            ID3D11DeviceContext_DrawInstanced(gpu->ctx, 6u, b->count, 0u, b->start_inst);
        } else if (b->op == SOL__OP_BLUR) {
            ID3D11ShaderResourceView *null_srv = NULL;
            if (b->rect.w > 1 && b->rect.h > 1) {
                ID3D11DeviceContext_CopyResource(gpu->ctx, (ID3D11Resource *)gpu->blur_tex_a,
                                                 (ID3D11Resource *)gpu->backbuf_tex);
                sol__gpu_set_scissor(gpu, b->rect);
                ID3D11DeviceContext_OMSetRenderTargets(gpu->ctx, 1u, &gpu->blur_rtv_b, NULL);
                ID3D11DeviceContext_PSSetShader(gpu->ctx, gpu->ps_blur_h, NULL, 0u);
                ID3D11DeviceContext_PSSetShaderResources(gpu->ctx, 0u, 1u, &gpu->blur_srv_a);
                ID3D11DeviceContext_PSSetSamplers(gpu->ctx, 0u, 1u, &gpu->samp_linear);
                ID3D11DeviceContext_DrawInstanced(gpu->ctx, 6u, 1u, 0u, b->start_inst);

                ID3D11DeviceContext_PSSetShaderResources(gpu->ctx, 0u, 1u, &null_srv);
                ID3D11DeviceContext_OMSetRenderTargets(gpu->ctx, 1u, &gpu->rtv, NULL);
                ID3D11DeviceContext_PSSetShader(gpu->ctx, gpu->ps_uber, NULL, 0u);
                ID3D11DeviceContext_PSSetShaderResources(gpu->ctx, 0u, 1u, &gpu->blur_srv_b);
                ID3D11DeviceContext_DrawInstanced(gpu->ctx, 6u, 1u, 0u, b->start_inst);
                ID3D11DeviceContext_PSSetShaderResources(gpu->ctx, 0u, 1u, &null_srv);
                sol__gpu_set_scissor(gpu, active_clip);
            }
        }
    }

    return true;
}

static void sol__d3d11_present(sol_gpu_t *base, bool vsync) {
    sol_gpu_d3d11_t *gpu = (sol_gpu_d3d11_t *)base;
    if (gpu != NULL && gpu->swap != NULL) {
        IDXGISwapChain_Present(gpu->swap, vsync ? 1u : 0u, 0u);
    }
}
