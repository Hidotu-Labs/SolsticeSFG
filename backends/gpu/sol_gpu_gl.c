/*
 * SolsticeSFG - OpenGL 3.3 GPU command stream backend
 * SPDX-License-Identifier: Zlib OR MIT
 */

#if defined(__ANDROID__) && !defined(SOL_USE_GLES3)
    #define SOL_USE_GLES3 1
#endif

#ifdef SOL_USE_GLES3
    #include <GLES3/gl3.h>
#else
    #define GL_GLEXT_PROTOTYPES
    #include <GL/glcorearb.h>
#endif
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>

#include "sol_gpu_gl.h"
#include "sol_gpu_gl_shaders.h"

enum { SOL_GL_BATCH_SIZE = 1024, SOL_GL_TEXTURE_SLOTS = 32 };

typedef struct sol_gl_instance {
    float rect[4], shape[4], radii[4], params[4], source[4];
    uint32_t colors[4], kind;
} sol_gl_instance_t;

typedef struct sol_gl_texture {
    GLuint handle;
    const void *pixels;
    uint64_t id;
    uint32_t version;
    int32_t width, height, stride;
    bool mask;
} sol_gl_texture_t;

typedef struct sol_gl_target {
    GLuint texture, fbo;
} sol_gl_target_t;

struct sol_gpu_gl {
    GLuint program, vao, vbo, nearest, linear;
    GLint size_uniform, blend_uniform, max_texture;
    sol_gl_target_t scene, scratch;
    int32_t width, height;
    bool frame_ready;
    char adapter[160];

    sol_gl_texture_t textures[SOL_GL_TEXTURE_SLOTS];
    unsigned next_texture;
    GLuint batch_texture, batch_sampler;
    sol_blend_mode_t batch_blend;
    GLsizei batch_count;
    sol_gl_instance_t instances[SOL_GL_BATCH_SIZE];
};

static GLuint sol__gl_compile(GLenum type, GLsizei count, const char *const *source) {
    GLuint shader = glCreateShader(type);
    GLint ok = GL_FALSE;
    if (shader == 0) {
        return 0;
    }
    glShaderSource(shader, count, source, NULL);
    glCompileShader(shader);
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (ok == GL_FALSE) {
        char log[1024];
        glGetShaderInfoLog(shader, sizeof(log), NULL, log);
        fprintf(stderr, "[OpenGL] Shader compilation failed: %s\n", log);
        glDeleteShader(shader);
        return 0;
    }
    return shader;
}

static GLuint sol__gl_program(void) {
    const char *vertex_source[] = {sol__gl_shader_header, sol__gl_vertex};
    const char *fragment_source[] = {sol__gl_shader_header, sol__gl_fragment_common,
                                     sol__gl_fragment_image, sol__gl_fragment_draw};
    GLuint vert = sol__gl_compile(GL_VERTEX_SHADER, 2, vertex_source);
    GLuint frag = sol__gl_compile(GL_FRAGMENT_SHADER, 4, fragment_source);
    GLuint program = 0;
    if (vert != 0 && frag != 0) {
        program = glCreateProgram();
        if (program != 0) {
            GLint ok;
            glAttachShader(program, vert);
            glAttachShader(program, frag);
            glLinkProgram(program);
            glGetProgramiv(program, GL_LINK_STATUS, &ok);
            if (ok == GL_FALSE) {
                char log[1024];
                glGetProgramInfoLog(program, sizeof(log), NULL, log);
                fprintf(stderr, "[OpenGL] Shader link failed: %s\n", log);
                glDeleteProgram(program);
                program = 0;
            }
        }
    }
    if (vert != 0) {
        glDeleteShader(vert);
    }
    if (frag != 0) {
        glDeleteShader(frag);
    }
    return program;
}

static GLuint sol__gl_sampler(GLint filter) {
    GLuint sampler = 0;
    glGenSamplers(1, &sampler);
    glSamplerParameteri(sampler, GL_TEXTURE_MIN_FILTER, filter);
    glSamplerParameteri(sampler, GL_TEXTURE_MAG_FILTER, filter);
    glSamplerParameteri(sampler, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glSamplerParameteri(sampler, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    return sampler;
}

sol_gpu_gl_t *sol_gpu_gl_create(void) {
    static const size_t offsets[] = {
        offsetof(sol_gl_instance_t, rect),   offsetof(sol_gl_instance_t, shape),
        offsetof(sol_gl_instance_t, radii),  offsetof(sol_gl_instance_t, params),
        offsetof(sol_gl_instance_t, source), offsetof(sol_gl_instance_t, colors),
        offsetof(sol_gl_instance_t, kind)};
    GLint major = 0, minor = 0;
    const GLubyte *renderer = glGetString(GL_RENDERER);
    sol_gpu_gl_t *gl;
    GLuint i;

    if (renderer == NULL) {
        return NULL;
    }
    glGetIntegerv(GL_MAJOR_VERSION, &major);
    glGetIntegerv(GL_MINOR_VERSION, &minor);
#ifdef SOL_USE_GLES3
    if (major < 3) {
        return NULL;
    }
#else
    if (major < 3 || (major == 3 && minor < 3)) {
        return NULL;
    }
#endif
    gl = calloc(1, sizeof(*gl));
    if (gl == NULL) {
        return NULL;
    }
    gl->program = sol__gl_program();
    if (gl->program == 0) {
        sol_gpu_gl_destroy(gl);
        return NULL;
    }

    "OpenGL #ifdef SOL_USE_GLES3
        snprintf(gl->adapter, sizeof(gl->adapter), "OpenGL ES %d.%d / %s", major, minor,
                 (const char *)renderer);
#else
    snprintf(gl->adapter, sizeof(gl->adapter), "OpenGL %d.%d / %s", major, minor,
             (const char *)renderer);
#endif % d.% d / % s "
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &gl->max_texture);
    glUseProgram(gl->program);
    gl->size_uniform = glGetUniformLocation(gl->program, "u_size");
    gl->blend_uniform = glGetUniformLocation(gl->program, "u_blend");
    glUniform1i(glGetUniformLocation(gl->program, "u_image"), 0);
    glUniform1i(glGetUniformLocation(gl->program, "u_background"), 1);

    glGenVertexArrays(1, &gl->vao);
    glGenBuffers(1, &gl->vbo);
    glBindVertexArray(gl->vao);
    glBindBuffer(GL_ARRAY_BUFFER, gl->vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(gl->instances), NULL, GL_STREAM_DRAW);
    for (i = 0; i < sizeof(offsets) / sizeof(offsets[0]); ++i) {
        const void *offset = (const void *)(uintptr_t)offsets[i];
        if (i < 5) {
            glVertexAttribPointer(i, 4, GL_FLOAT, GL_FALSE, sizeof(sol_gl_instance_t), offset);
        } else {
            glVertexAttribIPointer(i, i == 5 ? 4 : 1, GL_UNSIGNED_INT, sizeof(sol_gl_instance_t),
                                   offset);
        }
        glEnableVertexAttribArray(i);
        glVertexAttribDivisor(i, 1);
    }
    gl->nearest = sol__gl_sampler(GL_NEAREST);
    gl->linear = sol__gl_sampler(GL_LINEAR);
    if (glGetError() != GL_NO_ERROR) {
        sol_gpu_gl_destroy(gl);
        return NULL;
    }
    return gl;
}

static void sol__gl_delete_target(sol_gl_target_t target) {
    glDeleteFramebuffers(1, &target.fbo);
    glDeleteTextures(1, &target.texture);
}

void sol_gpu_gl_destroy(sol_gpu_gl_t *gl) {
    unsigned i;
    if (gl == NULL) {
        return;
    }
    for (i = 0; i < SOL_GL_TEXTURE_SLOTS; ++i) {
        glDeleteTextures(1, &gl->textures[i].handle);
    }
    sol__gl_delete_target(gl->scene);
    sol__gl_delete_target(gl->scratch);
    glDeleteSamplers(1, &gl->nearest);
    glDeleteSamplers(1, &gl->linear);
    glDeleteBuffers(1, &gl->vbo);
    glDeleteVertexArrays(1, &gl->vao);
    glUseProgram(0);
    glDeleteProgram(gl->program);
    sol_gpu_gl_discard(gl);
}

void sol_gpu_gl_discard(sol_gpu_gl_t *gl) {
    free(gl);
}

const char *sol_gpu_gl_adapter_name(const sol_gpu_gl_t *gl) {
    return gl != NULL ? gl->adapter : "None";
}

static bool sol__gl_create_target(sol_gl_target_t *target, int32_t width, int32_t height) {
    glGenTextures(1, &target->texture);
    glBindTexture(GL_TEXTURE_2D, target->texture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glGenFramebuffers(1, &target->fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, target->fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, target->texture, 0);
    return target->texture != 0 && target->fbo != 0 &&
           glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
}

static bool sol__gl_resize(sol_gpu_gl_t *gl, int32_t width, int32_t height) {
    sol_gl_target_t scene = {0}, scratch = {0};
    if (!sol__gl_create_target(&scene, width, height) ||
        !sol__gl_create_target(&scratch, width, height)) {
        sol__gl_delete_target(scene);
        sol__gl_delete_target(scratch);
        return false;
    }
    glBindFramebuffer(GL_FRAMEBUFFER, scene.fbo);
    glClearColor(0.f, 0.f, 0.f, 0.f);
    glClear(GL_COLOR_BUFFER_BIT);
    sol__gl_delete_target(gl->scene);
    sol__gl_delete_target(gl->scratch);
    gl->scene = scene;
    gl->scratch = scratch;
    gl->width = width;
    gl->height = height;
    return true;
}

static void sol__gl_scissor(const sol_gpu_gl_t *gl, sol_rect_t clip) {
    glScissor(clip.x, gl->height - clip.y - clip.h, clip.w, clip.h);
}

static void sol__gl_flush(sol_gpu_gl_t *gl) {
    if (gl->batch_count == 0) {
        return;
    }
    if (gl->batch_blend == SOL_BLEND_SRC_OVER) {
        glEnable(GL_BLEND);
    } else {
        glDisable(GL_BLEND);
    }
    glUniform1i(gl->blend_uniform, gl->batch_blend);
    glBindTexture(GL_TEXTURE_2D, gl->batch_texture);
    glBindSampler(0, gl->batch_sampler);
    glBufferSubData(GL_ARRAY_BUFFER, 0, gl->batch_count * sizeof(gl->instances[0]), gl->instances);
    glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, gl->batch_count);
    gl->batch_count = 0;
}

static void sol__gl_submit(sol_gpu_gl_t *gl, sol_gl_instance_t instance, GLuint texture,
                           GLuint sampler, sol_blend_mode_t blend) {
    if (gl->batch_count == SOL_GL_BATCH_SIZE || gl->batch_texture != texture ||
        gl->batch_sampler != sampler || gl->batch_blend != blend) {
        sol__gl_flush(gl);
    }
    gl->batch_texture = texture;
    gl->batch_sampler = sampler;
    gl->batch_blend = blend;
    gl->instances[gl->batch_count++] = instance;
}

static GLuint sol__gl_upload(sol_gpu_gl_t *gl, const sol_cmd_t *cmd) {
    bool mask = cmd->kind == SOL_CMD_BLIT_ALPHA_MASK;
    const sol_surface_t *src = cmd->src_surf;
    const void *pixels = mask ? (const void *)cmd->mask : src->pixels;
    int32_t w = mask ? cmd->mask_w : src->width;
    int32_t h = mask ? cmd->mask_h : src->height;
    int32_t stride = mask ? cmd->mask_stride : src->stride;
#ifdef SOL_USE_GLES3
    GLenum format = mask ? GL_RED : GL_RGBA;
    GLenum type = GL_UNSIGNED_BYTE;
#else
    GLenum format = mask ? GL_RED : GL_BGRA;
    GLenum type = mask ? GL_UNSIGNED_BYTE : GL_UNSIGNED_INT_8_8_8_8_REV;
#endif
    sol_gl_texture_t *slot;
    unsigned i;

    /* Source pointers only live for this execution. Reupload on subsequent frames,
     * even if the caller reuses the same pixels or texture ID. */
    for (i = 0; i < SOL_GL_TEXTURE_SLOTS; ++i) {
        slot = &gl->textures[i];
        if (slot->pixels == pixels && slot->id == cmd->gpu_tex_id &&
            slot->version == cmd->tex_version && slot->mask == mask && slot->width == w &&
            slot->height == h && slot->stride == stride) {
            return slot->handle;
        }
    }

    sol__gl_flush(gl);
    slot = &gl->textures[gl->next_texture++ % SOL_GL_TEXTURE_SLOTS];
    if (slot->handle == 0) {
        glGenTextures(1, &slot->handle);
    }
    if (slot->handle == 0) {
        return 0;
    }
    glBindTexture(GL_TEXTURE_2D, slot->handle);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, stride);
    if (slot->width == w && slot->height == h && slot->mask == mask) {
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, h, format, type, pixels);
    } else {
        glTexImage2D(GL_TEXTURE_2D, 0, mask ? GL_R8 : GL_RGBA8, w, h, 0, format, type, pixels);
#ifdef SOL_USE_GLES3
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_R, mask ? GL_RED : GL_BLUE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_B, mask ? GL_BLUE : GL_RED);
#endif
    }
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    if (glGetError() != GL_NO_ERROR) {
        slot->pixels = NULL;
        slot->width = 0;
        return 0;
    }
    *slot = (sol_gl_texture_t){slot->handle, pixels, cmd->gpu_tex_id, cmd->tex_version, w, h,
                               stride,       mask};
    return slot->handle;
}

static sol_gl_instance_t sol__gl_instance(const sol_cmd_t *c) {
    sol_gl_instance_t inst = {
        .rect = {(float)c->rect.x, (float)c->rect.y, (float)c->rect.w, (float)c->rect.h},
        .shape = {(float)c->rect.x, (float)c->rect.y, (float)c->rect.w, (float)c->rect.h},
        .radii = {(float)c->radii.tl, (float)c->radii.tr, (float)c->radii.br, (float)c->radii.bl},
        .colors = {c->color, c->c1, c->c2, c->c3},
        .kind = (uint32_t)c->kind};
    float pad;

    switch (c->kind) {
    case SOL_CMD_ROUNDED_BORDER:
        inst.params[0] = (float)c->thickness;
        break;
    case SOL_CMD_CIRCLE:
        pad = (float)c->spread + fmaxf((float)c->thickness * 0.5f, 0.f) + 1.f;
        inst.rect[0] = (float)c->x0 + 0.5f - pad;
        inst.rect[1] = (float)c->y0 + 0.5f - pad;
        inst.rect[2] = inst.rect[3] = pad * 2.f;
        inst.params[0] = (float)c->spread;
        inst.params[1] = (float)c->x0 + 0.5f;
        inst.params[2] = (float)c->y0 + 0.5f;
        inst.params[3] = (float)c->thickness;
        break;
    case SOL_CMD_LINE_AA:
        pad = fmaxf((float)c->thickness * 0.5f, 0.5f) + 1.f;
        inst.source[0] = (float)c->x0 + 0.5f;
        inst.source[1] = (float)c->y0 + 0.5f;
        inst.source[2] = (float)c->x1 + 0.5f;
        inst.source[3] = (float)c->y1 + 0.5f;
        inst.rect[0] = fminf(inst.source[0], inst.source[2]) - pad;
        inst.rect[1] = fminf(inst.source[1], inst.source[3]) - pad;
        inst.rect[2] = fabsf(inst.source[0] - inst.source[2]) + pad * 2.f;
        inst.rect[3] = fabsf(inst.source[1] - inst.source[3]) + pad * 2.f;
        inst.params[0] = (float)c->thickness;
        break;
    case SOL_CMD_BOX_SHADOW:
        pad = (float)c->spread;
        inst.shape[0] += (float)c->offset_x - pad;
        inst.shape[1] += (float)c->offset_y - pad;
        inst.shape[2] += 2.f * pad;
        inst.shape[3] += 2.f * pad;
        if (inst.shape[2] <= 0.f || inst.shape[3] <= 0.f) {
            inst.rect[2] = inst.rect[3] = 0.f;
            break;
        }
        inst.radii[0] = inst.radii[1] = inst.radii[2] = inst.radii[3] =
            fmaxf((float)c->radii.tl + pad, 0.f);
        inst.params[0] = fmaxf((float)c->blur_radius, 0.f);
        pad = inst.params[0] + 1.f;
        inst.rect[0] = inst.shape[0] - pad;
        inst.rect[1] = inst.shape[1] - pad;
        inst.rect[2] = inst.shape[2] + 2.f * pad;
        inst.rect[3] = inst.shape[3] + 2.f * pad;
        break;
    case SOL_CMD_BLUR_ROUNDED:
        inst.params[0] = (float)c->blur_radius;
        break;
    case SOL_CMD_BLIT_ALPHA_MASK:
        inst.rect[0] = (float)c->x0;
        inst.rect[1] = (float)c->y0;
        inst.rect[2] = (float)c->src_rect.w;
        inst.rect[3] = (float)c->src_rect.h;
        inst.params[0] = c->bilinear ? 1.f : 0.f;
        inst.source[0] = (float)c->src_rect.x;
        inst.source[1] = (float)c->src_rect.y;
        inst.source[2] = inst.source[0] + (float)c->src_rect.w;
        inst.source[3] = inst.source[1] + (float)c->src_rect.h;
        break;
    case SOL_CMD_BLIT_GPU_TEX:
        inst.kind = (uint32_t)SOL_CMD_BLIT_SURFACE;
        /* fall through */
    case SOL_CMD_BLIT_SURFACE:
        inst.params[0] = c->bilinear ? 1.f : 0.f;
        inst.source[0] = (float)c->src_rect.x;
        inst.source[1] = (float)c->src_rect.y;
        inst.source[2] = inst.source[0] + (float)c->src_rect.w;
        inst.source[3] = inst.source[1] + (float)c->src_rect.h;
        break;
    default:
        break;
    }
    return inst;
}

static void sol__gl_blur(sol_gpu_gl_t *gl, sol_gl_instance_t instance, sol_rect_t area,
                         sol_rect_t clip, int32_t radius) {
    /* The vertical pass samples past the output's top and bottom edges. */
    int32_t top = area.y > radius ? area.y - radius : 0;
    int32_t bottom = area.y + area.h;
    sol_gl_instance_t horizontal = {.rect = {(float)area.x, (float)top, (float)area.w, 0.f},
                                    .params = {(float)radius},
                                    .kind = SOL_CMD_NOP};
    bottom += radius < gl->height - bottom ? radius : gl->height - bottom;
    horizontal.rect[3] = (float)(bottom - top);

    sol__gl_flush(gl);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, 0);
    glActiveTexture(GL_TEXTURE0);
    glBindFramebuffer(GL_FRAMEBUFFER, gl->scratch.fbo);
    glDisable(GL_SCISSOR_TEST);
    sol__gl_submit(gl, horizontal, gl->scene.texture, gl->linear, SOL_BLEND_NONE);
    sol__gl_flush(gl);

    glBindFramebuffer(GL_FRAMEBUFFER, gl->scene.fbo);
    glEnable(GL_SCISSOR_TEST);
    sol__gl_scissor(gl, clip);
    sol__gl_submit(gl, instance, gl->scratch.texture, gl->linear, SOL_BLEND_SRC_OVER);
    sol__gl_flush(gl);
}

static void sol__gl_save_background(sol_gpu_gl_t *gl, sol_rect_t area) {
    int32_t y = gl->height - area.y - area.h;
    sol__gl_flush(gl);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, gl->scratch.fbo);
    glDisable(GL_SCISSOR_TEST);
    glBlitFramebuffer(area.x, y, area.x + area.w, y + area.h, area.x, y, area.x + area.w,
                      y + area.h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, gl->scene.fbo);
    glEnable(GL_SCISSOR_TEST);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, gl->scratch.texture);
    glBindSampler(1, gl->nearest);
    glActiveTexture(GL_TEXTURE0);
}

static bool sol__gl_valid_source(const sol_gpu_gl_t *gl, const sol_cmd_t *cmd) {
    const sol_surface_t *src = cmd->src_surf;
    bool mask = cmd->kind == SOL_CMD_BLIT_ALPHA_MASK;
    int32_t w, h, stride;

    if ((mask && cmd->mask == NULL) || (!mask && (src == NULL || src->pixels == NULL))) {
        return false;
    }
    w = mask ? cmd->mask_w : src->width;
    h = mask ? cmd->mask_h : src->height;
    stride = mask ? cmd->mask_stride : src->stride;
    return w > 0 && h > 0 && stride >= w && w <= gl->max_texture && h <= gl->max_texture &&
           cmd->src_rect.w > 0 && cmd->src_rect.h > 0;
}

bool sol_gpu_gl_exec(sol_gpu_gl_t *gl, const sol_cmd_list_t *cmds, int32_t width, int32_t height) {
    sol_rect_t bounds = SOL_RECT(0, 0, width, height);
    sol_rect_t clip = bounds;
    size_t i;

    if (gl == NULL) {
        return false;
    }
    gl->frame_ready = false;
    if (cmds == NULL || cmds->oom || cmds->count > cmds->capacity ||
        (cmds->count != 0 && cmds->cmds == NULL) || width <= 0 || height <= 0 ||
        width > gl->max_texture || height > gl->max_texture) {
        return false;
    }

    glActiveTexture(GL_TEXTURE0);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_DITHER);
    if ((width != gl->width || height != gl->height) && !sol__gl_resize(gl, width, height)) {
        return false;
    }
    for (i = 0; i < SOL_GL_TEXTURE_SLOTS; ++i) {
        gl->textures[i].pixels = NULL;
    }
    gl->batch_count = 0;
    glBindFramebuffer(GL_FRAMEBUFFER, gl->scene.fbo);
    glViewport(0, 0, width, height);
    glUseProgram(gl->program);
    glUniform2f(gl->size_uniform, (float)width, (float)height);
    glBindVertexArray(gl->vao);
    glBindBuffer(GL_ARRAY_BUFFER, gl->vbo);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glEnable(GL_SCISSOR_TEST);
    sol__gl_scissor(gl, clip);

    for (i = 0; i < cmds->count; ++i) {
        const sol_cmd_t *c = &cmds->cmds[i];
        sol_gl_instance_t instance;
        GLuint texture = 0, sampler = 0;
        sol_blend_mode_t blend = SOL_BLEND_SRC_OVER;
        if (c->kind == SOL_CMD_SET_CLIP) {
            sol__gl_flush(gl);
            clip = sol_rect_intersect(bounds, c->rect);
            sol__gl_scissor(gl, clip);
            continue;
        }
        if (clip.w == 0 || c->kind < SOL_CMD_CLEAR || c->kind > SOL_CMD_BLIT_GPU_TEX) {
            continue;
        }
        if (c->kind == SOL_CMD_CLEAR) {
            sol__gl_flush(gl);
            glClearColor(SOL_COLOR_R(c->color) / 255.f, SOL_COLOR_G(c->color) / 255.f,
                         SOL_COLOR_B(c->color) / 255.f, SOL_COLOR_A(c->color) / 255.f);
            glClear(GL_COLOR_BUFFER_BIT);
            continue;
        }

        instance = sol__gl_instance(c);
        if (instance.rect[2] <= 0.f || instance.rect[3] <= 0.f) {
            continue;
        }
        if (c->kind == SOL_CMD_BLUR_ROUNDED) {
            sol_rect_t area = sol_rect_intersect(clip, c->rect);
            if (area.w > 0 && c->blur_radius > 0) {
                sol__gl_blur(gl, instance, area, clip, c->blur_radius);
            }
            continue;
        }
        if (c->kind == SOL_CMD_BLIT_SURFACE || c->kind == SOL_CMD_BLIT_ALPHA_MASK) {
            if (!sol__gl_valid_source(gl, c)) {
                continue;
            }
            texture = sol__gl_upload(gl, c);
            if (texture == 0) {
                /* The next execution starts with a fresh target after a partial frame. */
                gl->width = 0;
                return false;
            }
            sampler = gl->nearest;
        } else if (c->kind == SOL_CMD_BLIT_GPU_TEX) {
            if (c->gpu_tex_id == 0u || c->mask_w <= 0 || c->mask_h <= 0 || c->src_rect.w <= 0 ||
                c->src_rect.h <= 0) {
                continue;
            }
            texture = (GLuint)c->gpu_tex_id;
            sampler = gl->nearest;
        }

        if ((c->kind == SOL_CMD_BLIT_SURFACE || c->kind == SOL_CMD_BLIT_GPU_TEX) &&
            c->blend_mode >= SOL_BLEND_NONE && c->blend_mode <= SOL_BLEND_OVERLAY) {
            blend = c->blend_mode;
        }
        if (blend > SOL_BLEND_SRC_OVER) {
            sol_rect_t area = sol_rect_intersect(clip, c->rect);
            if (area.w == 0) {
                continue;
            }
            sol__gl_save_background(gl, area);
        }
        sol__gl_submit(gl, instance, texture, sampler, blend);
    }
    sol__gl_flush(gl);
    gl->frame_ready = glGetError() == GL_NO_ERROR;
    if (!gl->frame_ready) {
        gl->width = 0;
    }
    return gl->frame_ready;
}

bool sol_gpu_gl_copy_frame(const sol_gpu_gl_t *gl) {
    if (gl == NULL || !gl->frame_ready) {
        return false;
    }
    glBindFramebuffer(GL_READ_FRAMEBUFFER, gl->scene.fbo);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
    glDisable(GL_SCISSOR_TEST);
    glBlitFramebuffer(0, 0, gl->width, gl->height, 0, 0, gl->width, gl->height, GL_COLOR_BUFFER_BIT,
                      GL_NEAREST);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    return glGetError() == GL_NO_ERROR;
}
