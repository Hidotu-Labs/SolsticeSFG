/*
 * SolsticeSFG - Windows WGL OpenGL 3.3 Core Hardware GPU Backend (Phase 10.2)
 * Zero external loaders (no GLAD/GLEW). Loads GL 3.3 dynamically via wglGetProcAddress.
 * Link with: -lopengl32 -lgdi32
 * SPDX-License-Identifier: Zlib OR MIT
 */

#ifdef _WIN32

    #ifndef WIN32_LEAN_AND_MEAN
        #define WIN32_LEAN_AND_MEAN
    #endif
    #include <windows.h>
    #include <GL/gl.h>

    #include <stddef.h>
    #include <stdint.h>
    #include <stdio.h>
    #include <stdlib.h>
    #include <string.h>

    #include "sol_gpu.h"

    #define SOL__WGL_MAX_INST 16384u
    #define SOL__WGL_TEX_SLOTS 64u

    #ifndef GL_ARRAY_BUFFER
        #define GL_ARRAY_BUFFER 0x8892u
    #endif
    #ifndef GL_STREAM_DRAW
        #define GL_STREAM_DRAW 0x88E0u
    #endif
    #ifndef GL_MAP_WRITE_BIT
        #define GL_MAP_WRITE_BIT 0x0002u
    #endif
    #ifndef GL_MAP_INVALIDATE_BUFFER_BIT
        #define GL_MAP_INVALIDATE_BUFFER_BIT 0x0008u
    #endif
    #ifndef GL_FRAGMENT_SHADER
        #define GL_FRAGMENT_SHADER 0x8B30u
    #endif
    #ifndef GL_VERTEX_SHADER
        #define GL_VERTEX_SHADER 0x8B31u
    #endif
    #ifndef GL_COMPILE_STATUS
        #define GL_COMPILE_STATUS 0x8B81u
    #endif
    #ifndef GL_LINK_STATUS
        #define GL_LINK_STATUS 0x8B82u
    #endif
    #ifndef GL_TEXTURE0
        #define GL_TEXTURE0 0x84C0u
    #endif
    #ifndef GL_CLAMP_TO_EDGE
        #define GL_CLAMP_TO_EDGE 0x812Fu
    #endif
    #ifndef GL_BGRA
        #define GL_BGRA 0x80E1u
    #endif
    #ifndef GL_R8
        #define GL_R8 0x8229u
    #endif
    #ifndef GL_RED
        #define GL_RED 0x1903u
    #endif
    #ifndef GL_FRAMEBUFFER
        #define GL_FRAMEBUFFER 0x8D40u
    #endif
    #ifndef GL_COLOR_ATTACHMENT0
        #define GL_COLOR_ATTACHMENT0 0x8CE0u
    #endif
    #ifndef GL_UNPACK_ROW_LENGTH
        #define GL_UNPACK_ROW_LENGTH 0x0CF2u
    #endif

    #ifndef APIENTRY
        #define APIENTRY WINAPI
    #endif
    #define WGL_CONTEXT_MAJOR_VERSION_ARB 0x2091
    #define WGL_CONTEXT_MINOR_VERSION_ARB 0x2092
    #define WGL_CONTEXT_PROFILE_MASK_ARB 0x9126
    #define WGL_CONTEXT_CORE_PROFILE_BIT_ARB 0x00000001

typedef char sol_glchar_t;
typedef ptrdiff_t sol_glsizeiptr_t;
typedef void (*sol_gl_proc_t)(void);

typedef GLuint(APIENTRY *sol_pfn_glCreateShader)(GLenum);
typedef void(APIENTRY *sol_pfn_glShaderSource)(GLuint, GLsizei, const sol_glchar_t *const *,
                                               const GLint *);
typedef void(APIENTRY *sol_pfn_glCompileShader)(GLuint);
typedef void(APIENTRY *sol_pfn_glGetShaderiv)(GLuint, GLenum, GLint *);
typedef void(APIENTRY *sol_pfn_glGetShaderInfoLog)(GLuint, GLsizei, GLsizei *, sol_glchar_t *);
typedef void(APIENTRY *sol_pfn_glDeleteShader)(GLuint);
typedef GLuint(APIENTRY *sol_pfn_glCreateProgram)(void);
typedef void(APIENTRY *sol_pfn_glAttachShader)(GLuint, GLuint);
typedef void(APIENTRY *sol_pfn_glLinkProgram)(GLuint);
typedef void(APIENTRY *sol_pfn_glGetProgramiv)(GLuint, GLenum, GLint *);
typedef void(APIENTRY *sol_pfn_glGetProgramInfoLog)(GLuint, GLsizei, GLsizei *, sol_glchar_t *);
typedef void(APIENTRY *sol_pfn_glUseProgram)(GLuint);
typedef void(APIENTRY *sol_pfn_glDeleteProgram)(GLuint);
typedef GLint(APIENTRY *sol_pfn_glGetUniformLocation)(GLuint, const sol_glchar_t *);
typedef void(APIENTRY *sol_pfn_glUniform4f)(GLint, GLfloat, GLfloat, GLfloat, GLfloat);
typedef void(APIENTRY *sol_pfn_glUniform1i)(GLint, GLint);
typedef void(APIENTRY *sol_pfn_glGenVertexArrays)(GLsizei, GLuint *);
typedef void(APIENTRY *sol_pfn_glBindVertexArray)(GLuint);
typedef void(APIENTRY *sol_pfn_glDeleteVertexArrays)(GLsizei, const GLuint *);
typedef void(APIENTRY *sol_pfn_glGenBuffers)(GLsizei, GLuint *);
typedef void(APIENTRY *sol_pfn_glBindBuffer)(GLenum, GLuint);
typedef void(APIENTRY *sol_pfn_glBufferData)(GLenum, sol_glsizeiptr_t, const void *, GLenum);
typedef void *(APIENTRY *sol_pfn_glMapBufferRange)(GLenum, sol_glsizeiptr_t, sol_glsizeiptr_t,
                                                   GLbitfield);
typedef GLboolean(APIENTRY *sol_pfn_glUnmapBuffer)(GLenum);
typedef void(APIENTRY *sol_pfn_glDeleteBuffers)(GLsizei, const GLuint *);
typedef void(APIENTRY *sol_pfn_glEnableVertexAttribArray)(GLuint);
typedef void(APIENTRY *sol_pfn_glVertexAttribPointer)(GLuint, GLint, GLenum, GLboolean, GLsizei,
                                                      const void *);
typedef void(APIENTRY *sol_pfn_glVertexAttribIPointer)(GLuint, GLint, GLenum, GLsizei,
                                                       const void *);
typedef void(APIENTRY *sol_pfn_glVertexAttribDivisor)(GLuint, GLuint);
typedef void(APIENTRY *sol_pfn_glDrawArraysInstanced)(GLenum, GLint, GLsizei, GLsizei);
typedef void(APIENTRY *sol_pfn_glGenFramebuffers)(GLsizei, GLuint *);
typedef void(APIENTRY *sol_pfn_glBindFramebuffer)(GLenum, GLuint);
typedef void(APIENTRY *sol_pfn_glFramebufferTexture2D)(GLenum, GLenum, GLenum, GLuint, GLint);
typedef void(APIENTRY *sol_pfn_glDeleteFramebuffers)(GLsizei, const GLuint *);
typedef void(APIENTRY *sol_pfn_glActiveTexture)(GLenum);
typedef void(APIENTRY *sol_pfn_glBlendFuncSeparate)(GLenum, GLenum, GLenum, GLenum);
typedef HGLRC(WINAPI *sol_pfn_wglCreateContextAttribsARB)(HDC, HGLRC, const int *);
typedef BOOL(WINAPI *sol_pfn_wglSwapIntervalEXT)(int);

typedef struct sol_wgl_inst {
    float x, y, w, h;
    float bx, by, bw, bh;
    float r_tl, r_tr, r_br, r_bl;
    float p0, p1, p2, p3;
    float uv0x, uv0y, uv1x, uv1y;
    uint32_t col0, col1, col2, col3;
    uint32_t kind, pad0;
} sol_wgl_inst_t;

typedef struct sol_wgl_tex_slot {
    bool used;
    const void *key_ptr;
    uint64_t last_ver;
    int32_t w;
    int32_t h;
    bool is_r8;
    GLuint tex;
    uint32_t last_used;
} sol_wgl_tex_slot_t;

typedef struct sol_gpu_wgl {
    sol_gpu_t base;
    int32_t w;
    int32_t h;
    char adapter_name[128];

    HWND hwnd;
    HDC hdc;
    HGLRC hglrc;
    sol_pfn_wglSwapIntervalEXT wglSwapIntervalEXT;
    bool last_vsync;

    sol_pfn_glCreateShader glCreateShader;
    sol_pfn_glShaderSource glShaderSource;
    sol_pfn_glCompileShader glCompileShader;
    sol_pfn_glGetShaderiv glGetShaderiv;
    sol_pfn_glGetShaderInfoLog glGetShaderInfoLog;
    sol_pfn_glDeleteShader glDeleteShader;
    sol_pfn_glCreateProgram glCreateProgram;
    sol_pfn_glAttachShader glAttachShader;
    sol_pfn_glLinkProgram glLinkProgram;
    sol_pfn_glGetProgramiv glGetProgramiv;
    sol_pfn_glGetProgramInfoLog glGetProgramInfoLog;
    sol_pfn_glUseProgram glUseProgram;
    sol_pfn_glDeleteProgram glDeleteProgram;
    sol_pfn_glGetUniformLocation glGetUniformLocation;
    sol_pfn_glUniform4f glUniform4f;
    sol_pfn_glUniform1i glUniform1i;
    sol_pfn_glGenVertexArrays glGenVertexArrays;
    sol_pfn_glBindVertexArray glBindVertexArray;
    sol_pfn_glDeleteVertexArrays glDeleteVertexArrays;
    sol_pfn_glGenBuffers glGenBuffers;
    sol_pfn_glBindBuffer glBindBuffer;
    sol_pfn_glBufferData glBufferData;
    sol_pfn_glMapBufferRange glMapBufferRange;
    sol_pfn_glUnmapBuffer glUnmapBuffer;
    sol_pfn_glDeleteBuffers glDeleteBuffers;
    sol_pfn_glEnableVertexAttribArray glEnableVertexAttribArray;
    sol_pfn_glVertexAttribPointer glVertexAttribPointer;
    sol_pfn_glVertexAttribIPointer glVertexAttribIPointer;
    sol_pfn_glVertexAttribDivisor glVertexAttribDivisor;
    sol_pfn_glDrawArraysInstanced glDrawArraysInstanced;
    sol_pfn_glGenFramebuffers glGenFramebuffers;
    sol_pfn_glBindFramebuffer glBindFramebuffer;
    sol_pfn_glFramebufferTexture2D glFramebufferTexture2D;
    sol_pfn_glDeleteFramebuffers glDeleteFramebuffers;
    sol_pfn_glActiveTexture glActiveTexture;
    sol_pfn_glBlendFuncSeparate glBlendFuncSeparate;

    GLuint prog_uber;
    GLuint prog_blur;
    GLint loc_uber_cb;
    GLint loc_uber_tex;
    GLint loc_blur_cb;
    GLint loc_blur_tex;

    GLuint vao;
    GLuint inst_vbo;
    GLuint dummy_tex;

    GLuint blur_tex_a;
    GLuint blur_tex_b;
    GLuint blur_fbo_b;

    sol_wgl_tex_slot_t tex_cache[SOL__WGL_TEX_SLOTS];
    uint32_t tex_clock;
    sol_wgl_inst_t *inst_cpu;
    void *batches;
} sol_gpu_wgl_t;

static const char *const k_wgl_vs =
    "#version 330 core\n"
    "uniform vec4 u_cb;\n"
    "layout(location = 0) in vec4 a_rect;\n"
    "layout(location = 1) in vec4 a_box;\n"
    "layout(location = 2) in vec4 a_rad;\n"
    "layout(location = 3) in vec4 a_parm;\n"
    "layout(location = 4) in vec4 a_uvr;\n"
    "layout(location = 5) in uvec4 a_cols;\n"
    "layout(location = 6) in uvec2 a_meta;\n"
    "out vec2 v_px;\n"
    "out vec2 v_luv;\n"
    "flat out vec4 v_rect;\n"
    "flat out vec4 v_box;\n"
    "flat out vec4 v_rad;\n"
    "flat out vec4 v_parm;\n"
    "flat out vec4 v_uvr;\n"
    "flat out uvec4 v_cols;\n"
    "flat out uint v_kind;\n"
    "void main() {\n"
    "    const vec2 corners[6] = vec2[6](\n"
    "        vec2(0.0, 0.0), vec2(1.0, 0.0), vec2(0.0, 1.0),\n"
    "        vec2(0.0, 1.0), vec2(1.0, 0.0), vec2(1.0, 1.0)\n"
    "    );\n"
    "    vec2 c = corners[gl_VertexID];\n"
    "    vec2 px = a_rect.xy + c * a_rect.zw;\n"
    "    vec2 ndc = vec2((px.x / u_cb.x) * 2.0 - 1.0, 1.0 - (px.y / u_cb.y) * 2.0);\n"
    "    gl_Position = vec4(ndc, 0.0, 1.0);\n"
    "    v_px = px;\n"
    "    v_luv = c;\n"
    "    v_rect = a_rect;\n"
    "    v_box = a_box;\n"
    "    v_rad = a_rad;\n"
    "    v_parm = a_parm;\n"
    "    v_uvr = a_uvr;\n"
    "    v_cols = a_cols;\n"
    "    v_kind = a_meta.x;\n"
    "}\n";

static const char *const k_wgl_ps_uber =
    "#version 330 core\n"
    "uniform sampler2D g_tex;\n"
    "uniform vec4 u_cb;\n"
    "in vec2 v_px;\n"
    "in vec2 v_luv;\n"
    "flat in vec4 v_rect;\n"
    "flat in vec4 v_box;\n"
    "flat in vec4 v_rad;\n"
    "flat in vec4 v_parm;\n"
    "flat in vec4 v_uvr;\n"
    "flat in uvec4 v_cols;\n"
    "flat in uint v_kind;\n"
    "out vec4 o_color;\n"
    "vec4 unpack_argb(uint c) {\n"
    "    return vec4(float((c >> 16u) & 0xFFu), float((c >> 8u) & 0xFFu),\n"
    "                float(c & 0xFFu), float((c >> 24u) & 0xFFu)) / 255.0;\n"
    "}\n"
    "float sd_rbox(vec2 p, vec2 b, vec4 rad) {\n"
    "    vec2 r2 = (p.x > 0.0) ? vec2(rad.y, rad.z) : vec2(rad.x, rad.w);\n"
    "    float r = (p.y > 0.0) ? r2.y : r2.x;\n"
    "    r = min(r, min(b.x, b.y));\n"
    "    vec2 q = abs(p) - b + r;\n"
    "    return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - r;\n"
    "}\n"
    "void main() {\n"
    "    vec4 c0 = unpack_argb(v_cols.x);\n"
    "    if (v_kind == 0u) { o_color = c0; return; }\n"
    "    if (v_kind == 1u) {\n"
    "        float d = sd_rbox(v_px - (v_rect.xy + v_rect.zw * 0.5), v_rect.zw * 0.5, v_rad);\n"
    "        o_color = vec4(c0.rgb, c0.a * clamp(0.5 - d, 0.0, 1.0));\n"
    "        return;\n"
    "    }\n"
    "    if (v_kind == 2u) {\n"
    "        float d = sd_rbox(v_px - (v_box.xy + v_box.zw * 0.5), v_box.zw * 0.5, v_rad);\n"
    "        float cov = clamp(0.5 - d, 0.0, 1.0) * clamp(0.5 + d + v_parm.x, 0.0, 1.0);\n"
    "        o_color = vec4(c0.rgb, c0.a * cov);\n"
    "        return;\n"
    "    }\n"
    "    if (v_kind == 3u) {\n"
    "        float d = length(v_px - v_parm.yz) - v_parm.x;\n"
    "        o_color = vec4(c0.rgb, c0.a * clamp(0.5 - d, 0.0, 1.0));\n"
    "        return;\n"
    "    }\n"
    "    if (v_kind == 4u) {\n"
    "        float d = abs(length(v_px - v_parm.yz) - v_parm.x) - v_parm.w * 0.5;\n"
    "        o_color = vec4(c0.rgb, c0.a * clamp(0.5 - d, 0.0, 1.0));\n"
    "        return;\n"
    "    }\n"
    "    if (v_kind == 5u) {\n"
    "        vec2 a = v_uvr.xy; vec2 b = v_uvr.zw; vec2 ba = b - a;\n"
    "        float h = clamp(dot(v_px - a, ba) / max(dot(ba, ba), 1e-6), 0.0, 1.0);\n"
    "        float d = length((v_px - a) - ba * h) - max(v_parm.x * 0.5, 0.5);\n"
    "        o_color = vec4(c0.rgb, c0.a * clamp(0.5 - d, 0.0, 1.0));\n"
    "        return;\n"
    "    }\n"
    "    if (v_kind == 6u) {\n"
    "        vec4 c1 = unpack_argb(v_cols.y);\n"
    "        vec4 c2 = unpack_argb(v_cols.z);\n"
    "        vec4 c3 = unpack_argb(v_cols.w);\n"
    "        o_color = mix(mix(c0, c1, v_luv.x), mix(c3, c2, v_luv.x), v_luv.y);\n"
    "        return;\n"
    "    }\n"
    "    if (v_kind == 7u) {\n"
    "        float d = sd_rbox(v_px - (v_box.xy + v_box.zw * 0.5), v_box.zw * 0.5, v_rad);\n"
    "        float blur = max(v_parm.x, 1.0);\n"
    "        float t = clamp((blur - d) / (2.0 * blur), 0.0, 1.0);\n"
    "        o_color = vec4(c0.rgb, c0.a * (t * t * (3.0 - 2.0 * t)));\n"
    "        return;\n"
    "    }\n"
    "    if (v_kind == 8u) {\n"
    "        vec2 uv = mix(v_uvr.xy, v_uvr.zw, v_luv);\n"
    "        o_color = textureLod(g_tex, uv, 0.0) * c0;\n"
    "        return;\n"
    "    }\n"
    "    if (v_kind == 9u) {\n"
    "        vec2 uv = mix(v_uvr.xy, v_uvr.zw, v_luv);\n"
    "        o_color = vec4(c0.rgb, c0.a * textureLod(g_tex, uv, 0.0).r);\n"
    "        return;\n"
    "    }\n"
    "    float d = sd_rbox(v_px - (v_rect.xy + v_rect.zw * 0.5), v_rect.zw * 0.5, v_rad);\n"
    "    float cov = clamp(0.5 - d, 0.0, 1.0);\n"
    "    if (cov <= 0.001) discard;\n"
    "    vec2 suv = vec2(v_px.x / u_cb.x, 1.0 - (v_px.y / u_cb.y));\n"
    "    vec2 sv = vec2(0.0, v_parm.x / (4.0 * u_cb.y));\n"
    "    vec4 acc = textureLod(g_tex, suv, 0.0) * 0.22;\n"
    "    acc += textureLod(g_tex, suv + sv * 1.0, 0.0) * 0.19;\n"
    "    acc += textureLod(g_tex, suv - sv * 1.0, 0.0) * 0.19;\n"
    "    acc += textureLod(g_tex, suv + sv * 2.5, 0.0) * 0.13;\n"
    "    acc += textureLod(g_tex, suv - sv * 2.5, 0.0) * 0.13;\n"
    "    acc += textureLod(g_tex, suv + sv * 4.0, 0.0) * 0.07;\n"
    "    acc += textureLod(g_tex, suv - sv * 4.0, 0.0) * 0.07;\n"
    "    o_color = vec4(acc.rgb, cov);\n"
    "}\n";

static const char *const k_wgl_ps_blur_h =
    "#version 330 core\n"
    "uniform sampler2D g_tex;\n"
    "uniform vec4 u_cb;\n"
    "in vec2 v_px;\n"
    "flat in vec4 v_parm;\n"
    "out vec4 o_color;\n"
    "void main() {\n"
    "    vec2 suv = vec2(v_px.x / u_cb.x, 1.0 - (v_px.y / u_cb.y));\n"
    "    vec2 sh = vec2(v_parm.x / (4.0 * u_cb.x), 0.0);\n"
    "    vec4 acc = textureLod(g_tex, suv, 0.0) * 0.22;\n"
    "    acc += textureLod(g_tex, suv + sh * 1.0, 0.0) * 0.19;\n"
    "    acc += textureLod(g_tex, suv - sh * 1.0, 0.0) * 0.19;\n"
    "    acc += textureLod(g_tex, suv + sh * 2.5, 0.0) * 0.13;\n"
    "    acc += textureLod(g_tex, suv - sh * 2.5, 0.0) * 0.13;\n"
    "    acc += textureLod(g_tex, suv + sh * 4.0, 0.0) * 0.07;\n"
    "    acc += textureLod(g_tex, suv - sh * 4.0, 0.0) * 0.07;\n"
    "    o_color = vec4(acc.rgb, 1.0);\n"
    "}\n";

static sol_gl_proc_t sol__wgl_get_proc(const char *name) {
    return (sol_gl_proc_t)wglGetProcAddress(name);
}

static bool sol__wgl_load_procs(sol_gpu_wgl_t *gpu) {
    #define SOL_WGL_REQ(fn)                                                                        \
        do {                                                                                       \
            gpu->fn = (sol_pfn_##fn)sol__wgl_get_proc(#fn);                                        \
            if (gpu->fn == NULL) {                                                                 \
                fprintf(stderr, "[WGL] Missing proc: %s\n", #fn);                                  \
                return false;                                                                      \
            }                                                                                      \
        } while (0)

    SOL_WGL_REQ(glCreateShader);
    SOL_WGL_REQ(glShaderSource);
    SOL_WGL_REQ(glCompileShader);
    SOL_WGL_REQ(glGetShaderiv);
    SOL_WGL_REQ(glGetShaderInfoLog);
    SOL_WGL_REQ(glDeleteShader);
    SOL_WGL_REQ(glCreateProgram);
    SOL_WGL_REQ(glAttachShader);
    SOL_WGL_REQ(glLinkProgram);
    SOL_WGL_REQ(glGetProgramiv);
    SOL_WGL_REQ(glGetProgramInfoLog);
    SOL_WGL_REQ(glUseProgram);
    SOL_WGL_REQ(glDeleteProgram);
    SOL_WGL_REQ(glGetUniformLocation);
    SOL_WGL_REQ(glUniform4f);
    SOL_WGL_REQ(glUniform1i);
    SOL_WGL_REQ(glGenVertexArrays);
    SOL_WGL_REQ(glBindVertexArray);
    SOL_WGL_REQ(glDeleteVertexArrays);
    SOL_WGL_REQ(glGenBuffers);
    SOL_WGL_REQ(glBindBuffer);
    SOL_WGL_REQ(glBufferData);
    SOL_WGL_REQ(glMapBufferRange);
    SOL_WGL_REQ(glUnmapBuffer);
    SOL_WGL_REQ(glDeleteBuffers);
    SOL_WGL_REQ(glEnableVertexAttribArray);
    SOL_WGL_REQ(glVertexAttribPointer);
    SOL_WGL_REQ(glVertexAttribIPointer);
    SOL_WGL_REQ(glVertexAttribDivisor);
    SOL_WGL_REQ(glDrawArraysInstanced);
    SOL_WGL_REQ(glGenFramebuffers);
    SOL_WGL_REQ(glBindFramebuffer);
    SOL_WGL_REQ(glFramebufferTexture2D);
    SOL_WGL_REQ(glDeleteFramebuffers);
    SOL_WGL_REQ(glActiveTexture);
    SOL_WGL_REQ(glBlendFuncSeparate);
    #undef SOL_WGL_REQ

    gpu->wglSwapIntervalEXT = (sol_pfn_wglSwapIntervalEXT)sol__wgl_get_proc("wglSwapIntervalEXT");
    return true;
}

static GLuint sol__wgl_compile_shader(sol_gpu_wgl_t *gpu, GLenum type, const char *src) {
    GLuint sh = gpu->glCreateShader(type);
    GLint ok = 0;
    gpu->glShaderSource(sh, 1, &src, NULL);
    gpu->glCompileShader(sh);
    gpu->glGetShaderiv(sh, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[1024];
        GLsizei len = 0;
        gpu->glGetShaderInfoLog(sh, (GLsizei)sizeof(log) - 1, &len, log);
        log[len] = '\0';
        fprintf(stderr, "[WGL Shader] %s\n", log);
        gpu->glDeleteShader(sh);
        return 0u;
    }
    return sh;
}

static GLuint sol__wgl_link_program(sol_gpu_wgl_t *gpu, const char *vs_src, const char *fs_src) {
    GLuint vs = sol__wgl_compile_shader(gpu, GL_VERTEX_SHADER, vs_src);
    GLuint fs = sol__wgl_compile_shader(gpu, GL_FRAGMENT_SHADER, fs_src);
    GLuint prog;
    GLint ok = 0;

    if (vs == 0u || fs == 0u) {
        if (vs != 0u) {
            gpu->glDeleteShader(vs);
        }
        if (fs != 0u) {
            gpu->glDeleteShader(fs);
        }
        return 0u;
    }

    prog = gpu->glCreateProgram();
    gpu->glAttachShader(prog, vs);
    gpu->glAttachShader(prog, fs);
    gpu->glLinkProgram(prog);
    gpu->glDeleteShader(vs);
    gpu->glDeleteShader(fs);

    gpu->glGetProgramiv(prog, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[1024];
        GLsizei len = 0;
        gpu->glGetProgramInfoLog(prog, (GLsizei)sizeof(log) - 1, &len, log);
        log[len] = '\0';
        fprintf(stderr, "[WGL Link] %s\n", log);
        gpu->glDeleteProgram(prog);
        return 0u;
    }
    return prog;
}

static void sol__wgl_release_blur(sol_gpu_wgl_t *gpu) {
    if (gpu->blur_fbo_b != 0u) {
        gpu->glDeleteFramebuffers(1, &gpu->blur_fbo_b);
        gpu->blur_fbo_b = 0u;
    }
    if (gpu->blur_tex_b != 0u) {
        glDeleteTextures(1, &gpu->blur_tex_b);
        gpu->blur_tex_b = 0u;
    }
    if (gpu->blur_tex_a != 0u) {
        glDeleteTextures(1, &gpu->blur_tex_a);
        gpu->blur_tex_a = 0u;
    }
}

static void sol__wgl_create_blur(sol_gpu_wgl_t *gpu, int32_t w, int32_t h) {
    sol__wgl_release_blur(gpu);
    glGenTextures(1, &gpu->blur_tex_a);
    glBindTexture(GL_TEXTURE_2D, gpu->blur_tex_a);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_BGRA, GL_UNSIGNED_BYTE, NULL);

    glGenTextures(1, &gpu->blur_tex_b);
    glBindTexture(GL_TEXTURE_2D, gpu->blur_tex_b);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_BGRA, GL_UNSIGNED_BYTE, NULL);

    gpu->glGenFramebuffers(1, &gpu->blur_fbo_b);
    gpu->glBindFramebuffer(GL_FRAMEBUFFER, gpu->blur_fbo_b);
    gpu->glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                                gpu->blur_tex_b, 0);
    gpu->glBindFramebuffer(GL_FRAMEBUFFER, 0u);

    gpu->w = w;
    gpu->h = h;
}

static GLuint sol__wgl_acquire_tex(sol_gpu_wgl_t *gpu, const void *pixels, int32_t w, int32_t h,
                                   int32_t stride_px, bool is_r8, uint64_t ver) {
    size_t i;
    size_t free_idx = (size_t)-1;
    size_t lru_idx = 0u;
    uint32_t oldest = 0xFFFFFFFFu;
    sol_wgl_tex_slot_t *slot;
    GLint int_fmt = is_r8 ? GL_R8 : GL_RGBA8;
    GLenum src_fmt = is_r8 ? GL_RED : GL_BGRA;

    gpu->tex_clock++;

    for (i = 0u; i < SOL__WGL_TEX_SLOTS; ++i) {
        sol_wgl_tex_slot_t *s = &gpu->tex_cache[i];
        if (s->used && s->key_ptr == pixels && s->w == w && s->h == h && s->is_r8 == is_r8) {
            s->last_used = gpu->tex_clock;
            if (s->last_ver != ver) {
                glBindTexture(GL_TEXTURE_2D, s->tex);
                glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
                glPixelStorei(GL_UNPACK_ROW_LENGTH, stride_px);
                glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, h, src_fmt, GL_UNSIGNED_BYTE, pixels);
                glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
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
    if (slot->tex != 0u) {
        glDeleteTextures(1, &slot->tex);
        slot->tex = 0u;
    }

    glGenTextures(1, &slot->tex);
    glBindTexture(GL_TEXTURE_2D, slot->tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, stride_px);
    glTexImage2D(GL_TEXTURE_2D, 0, int_fmt, w, h, 0, src_fmt, GL_UNSIGNED_BYTE, pixels);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);

    slot->used = true;
    slot->key_ptr = pixels;
    slot->last_ver = ver;
    slot->w = w;
    slot->h = h;
    slot->is_r8 = is_r8;
    slot->last_used = gpu->tex_clock;
    return slot->tex;
}

static void sol__wgl_bind_attribs(const sol_gpu_wgl_t *gpu, GLsizei start_inst) {
    uintptr_t base_off = (uintptr_t)start_inst * sizeof(sol_wgl_inst_t);
    gpu->glVertexAttribPointer(0u, 4, GL_FLOAT, GL_FALSE, sizeof(sol_wgl_inst_t),
                               (const void *)(base_off + 0u));
    gpu->glVertexAttribPointer(1u, 4, GL_FLOAT, GL_FALSE, sizeof(sol_wgl_inst_t),
                               (const void *)(base_off + 16u));
    gpu->glVertexAttribPointer(2u, 4, GL_FLOAT, GL_FALSE, sizeof(sol_wgl_inst_t),
                               (const void *)(base_off + 32u));
    gpu->glVertexAttribPointer(3u, 4, GL_FLOAT, GL_FALSE, sizeof(sol_wgl_inst_t),
                               (const void *)(base_off + 48u));
    gpu->glVertexAttribPointer(4u, 4, GL_FLOAT, GL_FALSE, sizeof(sol_wgl_inst_t),
                               (const void *)(base_off + 64u));
    gpu->glVertexAttribIPointer(5u, 4, GL_UNSIGNED_INT, sizeof(sol_wgl_inst_t),
                                (const void *)(base_off + 80u));
    gpu->glVertexAttribIPointer(6u, 2, GL_UNSIGNED_INT, sizeof(sol_wgl_inst_t),
                                (const void *)(base_off + 96u));
}

static void sol__wgl_set_scissor(const sol_gpu_wgl_t *gpu, sol_rect_t clip) {
    sol_rect_t r = sol_rect_intersect(SOL_RECT(0, 0, gpu->w, gpu->h), clip);
    int32_t gl_y = gpu->h - (r.y + r.h);
    glScissor(r.x, (gl_y < 0) ? 0 : gl_y, r.w, r.h);
}

static void sol__wgl_destroy(sol_gpu_t *base) {
    sol_gpu_wgl_t *gpu = (sol_gpu_wgl_t *)base;
    size_t i;
    if (gpu == NULL) {
        return;
    }
    if (gpu->hdc != NULL && gpu->hglrc != NULL) {
        wglMakeCurrent(gpu->hdc, gpu->hglrc);
    }
    for (i = 0u; i < SOL__WGL_TEX_SLOTS; ++i) {
        if (gpu->tex_cache[i].tex != 0u) {
            glDeleteTextures(1, &gpu->tex_cache[i].tex);
        }
    }
    if (gpu->glDeleteFramebuffers != NULL) {
        sol__wgl_release_blur(gpu);
    }
    if (gpu->inst_vbo != 0u && gpu->glDeleteBuffers != NULL) {
        gpu->glDeleteBuffers(1, &gpu->inst_vbo);
    }
    if (gpu->vao != 0u && gpu->glDeleteVertexArrays != NULL) {
        gpu->glDeleteVertexArrays(1, &gpu->vao);
    }
    if (gpu->prog_uber != 0u && gpu->glDeleteProgram != NULL) {
        gpu->glDeleteProgram(gpu->prog_uber);
    }
    if (gpu->prog_blur != 0u && gpu->glDeleteProgram != NULL) {
        gpu->glDeleteProgram(gpu->prog_blur);
    }
    if (gpu->hglrc != NULL) {
        wglMakeCurrent(NULL, NULL);
        wglDeleteContext(gpu->hglrc);
    }
    if (gpu->hdc != NULL && gpu->hwnd != NULL) {
        ReleaseDC(gpu->hwnd, gpu->hdc);
    }
    free(gpu->batches);
    free(gpu->inst_cpu);
    free(gpu);
}

typedef enum sol__wgl_op { SOL__WGL_DRAW = 0, SOL__WGL_CLIP, SOL__WGL_BLUR } sol__wgl_op_t;

typedef struct sol__wgl_batch {
    sol__wgl_op_t op;
    GLsizei start_inst;
    GLsizei count;
    sol_rect_t rect;
    GLuint tex;
    bool linear;
} sol__wgl_batch_t;

static bool sol__wgl_exec(sol_gpu_t *base, const sol_cmd_list_t *cmds, int32_t width,
                          int32_t height) {
    sol_gpu_wgl_t *gpu = (sol_gpu_wgl_t *)base;
    sol__wgl_batch_t *batches = (sol__wgl_batch_t *)gpu->batches;
    size_t n_batches = 0u;
    size_t n_inst = 0u;
    size_t i;
    float clear_rgba[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    bool has_clear = false;
    sol_rect_t active_clip;

    if (gpu == NULL || cmds == NULL || cmds->cmds == NULL || width <= 0 || height <= 0) {
        return false;
    }

    wglMakeCurrent(gpu->hdc, gpu->hglrc);
    if (width != gpu->w || height != gpu->h) {
        sol__wgl_create_blur(gpu, width, height);
    }

    active_clip = SOL_RECT(0, 0, gpu->w, gpu->h);

    for (i = 0u; i < cmds->count && n_inst < SOL__WGL_MAX_INST && n_batches < 2048u; ++i) {
        const sol_cmd_t *c = &cmds->cmds[i];
        sol_wgl_inst_t inst;
        GLuint tex = gpu->dummy_tex;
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
            batches[n_batches].op = SOL__WGL_CLIP;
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
            batches[n_batches].op = SOL__WGL_BLUR;
            batches[n_batches].start_inst = (GLsizei)n_inst;
            batches[n_batches].count = 1;
            batches[n_batches].rect = sol_rect_intersect(active_clip, c->rect);
            n_inst++;
            n_batches++;
            continue;
        } else if (c->kind == SOL_CMD_BLIT_SURFACE && c->src_surf != NULL &&
                   c->src_surf->pixels != NULL && c->src_surf->width > 0 &&
                   c->src_surf->height > 0) {
            tex = sol__wgl_acquire_tex(gpu, c->src_surf->pixels, c->src_surf->width,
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
            tex = sol__wgl_acquire_tex(gpu, c->mask, c->mask_w, c->mask_h, c->mask_stride, true,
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
            tex = (GLuint)c->gpu_tex_id;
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
        if (n_batches > 0u && batches[n_batches - 1u].op == SOL__WGL_DRAW &&
            batches[n_batches - 1u].tex == tex && batches[n_batches - 1u].linear == use_linear) {
            batches[n_batches - 1u].count++;
        } else {
            batches[n_batches].op = SOL__WGL_DRAW;
            batches[n_batches].start_inst = (GLsizei)n_inst;
            batches[n_batches].count = 1;
            batches[n_batches].tex = tex;
            batches[n_batches].linear = use_linear;
            n_batches++;
        }
        n_inst++;
    }

    gpu->glBindVertexArray(gpu->vao);
    gpu->glBindBuffer(GL_ARRAY_BUFFER, gpu->inst_vbo);
    if (n_inst > 0u) {
        void *mapped = gpu->glMapBufferRange(GL_ARRAY_BUFFER, 0,
                                             (sol_glsizeiptr_t)(n_inst * sizeof(sol_wgl_inst_t)),
                                             GL_MAP_WRITE_BIT | GL_MAP_INVALIDATE_BUFFER_BIT);
        if (mapped != NULL) {
            memcpy(mapped, gpu->inst_cpu, n_inst * sizeof(sol_wgl_inst_t));
            gpu->glUnmapBuffer(GL_ARRAY_BUFFER);
        }
    }

    gpu->glBindFramebuffer(GL_FRAMEBUFFER, 0u);
    glViewport(0, 0, gpu->w, gpu->h);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glEnable(GL_SCISSOR_TEST);
    glEnable(GL_BLEND);
    gpu->glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);

    sol__wgl_set_scissor(gpu, SOL_RECT(0, 0, gpu->w, gpu->h));
    if (has_clear) {
        glClearColor(clear_rgba[0], clear_rgba[1], clear_rgba[2], clear_rgba[3]);
        glClear(GL_COLOR_BUFFER_BIT);
    }

    gpu->glUseProgram(gpu->prog_uber);
    gpu->glUniform4f(gpu->loc_uber_cb, (float)gpu->w, (float)gpu->h, 0.0f, 0.0f);
    gpu->glUniform1i(gpu->loc_uber_tex, 0);
    gpu->glActiveTexture(GL_TEXTURE0);

    active_clip = SOL_RECT(0, 0, gpu->w, gpu->h);

    for (i = 0u; i < n_batches; ++i) {
        const sol__wgl_batch_t *b = &batches[i];
        if (b->op == SOL__WGL_CLIP) {
            active_clip = b->rect;
            sol__wgl_set_scissor(gpu, active_clip);
        } else if (b->op == SOL__WGL_DRAW) {
            glBindTexture(GL_TEXTURE_2D, b->tex);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER,
                            b->linear ? GL_LINEAR : GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER,
                            b->linear ? GL_LINEAR : GL_NEAREST);
            sol__wgl_bind_attribs(gpu, b->start_inst);
            gpu->glDrawArraysInstanced(GL_TRIANGLES, 0, 6, b->count);
        } else if (b->op == SOL__WGL_BLUR && b->rect.w > 1 && b->rect.h > 1) {
            sol_rect_t pad_r = sol_rect_intersect(SOL_RECT(0, 0, gpu->w, gpu->h),
                                                  sol_rect_inset(b->rect, -24, -24));
            int32_t gl_y = gpu->h - (pad_r.y + pad_r.h);

            glBindTexture(GL_TEXTURE_2D, gpu->blur_tex_a);
            glCopyTexSubImage2D(GL_TEXTURE_2D, 0, pad_r.x, gl_y, pad_r.x, gl_y, pad_r.w, pad_r.h);

            gpu->glBindFramebuffer(GL_FRAMEBUFFER, gpu->blur_fbo_b);
            sol__wgl_set_scissor(gpu, pad_r);
            glDisable(GL_BLEND);
            gpu->glUseProgram(gpu->prog_blur);
            gpu->glUniform4f(gpu->loc_blur_cb, (float)gpu->w, (float)gpu->h, 0.0f, 0.0f);
            gpu->glUniform1i(gpu->loc_blur_tex, 0);
            sol__wgl_bind_attribs(gpu, b->start_inst);
            gpu->glDrawArraysInstanced(GL_TRIANGLES, 0, 6, 1);

            gpu->glBindFramebuffer(GL_FRAMEBUFFER, 0u);
            glEnable(GL_BLEND);
            sol__wgl_set_scissor(gpu, b->rect);
            gpu->glUseProgram(gpu->prog_uber);
            glBindTexture(GL_TEXTURE_2D, gpu->blur_tex_b);
            sol__wgl_bind_attribs(gpu, b->start_inst);
            gpu->glDrawArraysInstanced(GL_TRIANGLES, 0, 6, 1);
            sol__wgl_set_scissor(gpu, active_clip);
        }
    }

    return true;
}

static void sol__wgl_present(sol_gpu_t *base, bool vsync) {
    sol_gpu_wgl_t *gpu = (sol_gpu_wgl_t *)base;
    if (gpu == NULL) {
        return;
    }
    if (gpu->last_vsync != vsync) {
        gpu->last_vsync = vsync;
        if (gpu->wglSwapIntervalEXT != NULL) {
            gpu->wglSwapIntervalEXT(vsync ? 1 : 0);
        }
    }
    SwapBuffers(gpu->hdc);
}

static const char *sol__wgl_adapter_name(const sol_gpu_t *base) {
    const sol_gpu_wgl_t *gpu = (const sol_gpu_wgl_t *)base;
    return (gpu != NULL) ? gpu->adapter_name : "None";
}

static const sol_gpu_vtbl_t k_wgl_vtbl = {
    SOL_GPU_OPENGL, sol__wgl_destroy, sol__wgl_exec, sol__wgl_present, sol__wgl_adapter_name,
};

sol_gpu_t *sol_gpu_create_gl(sol_window_t *win) {
    sol_gpu_wgl_t *gpu;
    sol_surface_t *surf;
    PIXELFORMATDESCRIPTOR pfd;
    int pf;
    HGLRC temp_rc;
    int i;

    if (win == NULL) {
        return NULL;
    }
    surf = sol_window_surface(win);
    if (surf == NULL) {
        return NULL;
    }

    gpu = (sol_gpu_wgl_t *)calloc(1u, sizeof(sol_gpu_wgl_t));
    if (gpu == NULL) {
        return NULL;
    }
    gpu->base.vtbl = &k_wgl_vtbl;
    gpu->last_vsync = true;
    gpu->inst_cpu = (sol_wgl_inst_t *)calloc(SOL__WGL_MAX_INST, sizeof(sol_wgl_inst_t));
    gpu->batches = calloc(2048u, sizeof(sol__wgl_batch_t));
    if (gpu->inst_cpu == NULL || gpu->batches == NULL) {
        sol__wgl_destroy(&gpu->base);
        return NULL;
    }

    gpu->hwnd = (HWND)sol_win32_get_hwnd(win);
    if (gpu->hwnd == NULL) {
        sol__wgl_destroy(&gpu->base);
        return NULL;
    }
    gpu->hdc = GetDC(gpu->hwnd);
    if (gpu->hdc == NULL) {
        sol__wgl_destroy(&gpu->base);
        return NULL;
    }

    memset(&pfd, 0, sizeof(pfd));
    pfd.nSize = sizeof(pfd);
    pfd.nVersion = 1;
    pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    pfd.iPixelType = PFD_TYPE_RGBA;
    pfd.cColorBits = 32;
    pfd.cAlphaBits = 8;
    pfd.iLayerType = PFD_MAIN_PLANE;

    pf = ChoosePixelFormat(gpu->hdc, &pfd);
    if (pf == 0 || !SetPixelFormat(gpu->hdc, pf, &pfd)) {
        sol__wgl_destroy(&gpu->base);
        return NULL;
    }
    temp_rc = wglCreateContext(gpu->hdc);
    if (temp_rc == NULL || !wglMakeCurrent(gpu->hdc, temp_rc)) {
        if (temp_rc != NULL) {
            wglDeleteContext(temp_rc);
        }
        sol__wgl_destroy(&gpu->base);
        return NULL;
    }

    {
        sol_pfn_wglCreateContextAttribsARB create_attribs =
            (sol_pfn_wglCreateContextAttribsARB)sol__wgl_get_proc("wglCreateContextAttribsARB");
        if (create_attribs != NULL) {
            static const int attribs[] = {WGL_CONTEXT_MAJOR_VERSION_ARB,
                                          3,
                                          WGL_CONTEXT_MINOR_VERSION_ARB,
                                          3,
                                          WGL_CONTEXT_PROFILE_MASK_ARB,
                                          WGL_CONTEXT_CORE_PROFILE_BIT_ARB,
                                          0};
            HGLRC core_rc = create_attribs(gpu->hdc, NULL, attribs);
            if (core_rc != NULL) {
                wglMakeCurrent(NULL, NULL);
                wglDeleteContext(temp_rc);
                wglMakeCurrent(gpu->hdc, core_rc);
                gpu->hglrc = core_rc;
            } else {
                gpu->hglrc = temp_rc;
            }
        } else {
            gpu->hglrc = temp_rc;
        }
    }

    if (!sol__wgl_load_procs(gpu)) {
        sol__wgl_destroy(&gpu->base);
        return NULL;
    }

    {
        const char *rend = (const char *)glGetString(GL_RENDERER);
        snprintf(gpu->adapter_name, sizeof(gpu->adapter_name), "GL 3.3 (%s)",
                 (rend != NULL) ? rend : "Hardware");
    }

    gpu->prog_uber = sol__wgl_link_program(gpu, k_wgl_vs, k_wgl_ps_uber);
    gpu->prog_blur = sol__wgl_link_program(gpu, k_wgl_vs, k_wgl_ps_blur_h);
    if (gpu->prog_uber == 0u || gpu->prog_blur == 0u) {
        sol__wgl_destroy(&gpu->base);
        return NULL;
    }

    gpu->loc_uber_cb = gpu->glGetUniformLocation(gpu->prog_uber, "u_cb");
    gpu->loc_uber_tex = gpu->glGetUniformLocation(gpu->prog_uber, "g_tex");
    gpu->loc_blur_cb = gpu->glGetUniformLocation(gpu->prog_blur, "u_cb");
    gpu->loc_blur_tex = gpu->glGetUniformLocation(gpu->prog_blur, "g_tex");

    gpu->glGenVertexArrays(1, &gpu->vao);
    gpu->glBindVertexArray(gpu->vao);
    gpu->glGenBuffers(1, &gpu->inst_vbo);
    gpu->glBindBuffer(GL_ARRAY_BUFFER, gpu->inst_vbo);
    gpu->glBufferData(GL_ARRAY_BUFFER,
                      (sol_glsizeiptr_t)(SOL__WGL_MAX_INST * sizeof(sol_wgl_inst_t)), NULL,
                      GL_STREAM_DRAW);

    for (i = 0; i < 7; ++i) {
        gpu->glEnableVertexAttribArray((GLuint)i);
        gpu->glVertexAttribDivisor((GLuint)i, 1u);
    }

    {
        uint32_t white_px = 0xFFFFFFFFu;
        gpu->dummy_tex = sol__wgl_acquire_tex(gpu, &white_px, 1, 1, 1, false, 1u);
    }

    sol__wgl_create_blur(gpu, surf->width, surf->height);
    sol__wgl_present(&gpu->base, false);
    return &gpu->base;
}

#endif /* _WIN32 */
