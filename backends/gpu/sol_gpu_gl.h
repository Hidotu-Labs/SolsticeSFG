/*
 * SolsticeSFG - OpenGL command stream renderer
 * SPDX-License-Identifier: Zlib OR MIT
 */

#ifndef SOL_GPU_GL_H
#define SOL_GPU_GL_H

#include "solsticesfg.h"

typedef struct sol_gpu_gl sol_gpu_gl_t;

/* Use a dedicated current desktop OpenGL 3.3+ context for all calls. The renderer
 * owns its GL state and keeps the rendered contents between calls at the same size. */
sol_gpu_gl_t *sol_gpu_gl_create(void);
void sol_gpu_gl_destroy(sol_gpu_gl_t *gl);
/* Release the host allocation after the owning context has been lost. */
void sol_gpu_gl_discard(sol_gpu_gl_t *gl);
bool sol_gpu_gl_exec(sol_gpu_gl_t *gl, const sol_cmd_list_t *cmds, int32_t width, int32_t height);
/* Copy the most recent frame to the current context's default framebuffer. */
bool sol_gpu_gl_copy_frame(const sol_gpu_gl_t *gl);
const char *sol_gpu_gl_adapter_name(const sol_gpu_gl_t *gl);

#endif
