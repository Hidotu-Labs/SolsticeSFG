/*
 * SolsticeSFG - Hardware GPU Command Stream Executor Interface (Phase 10.2)
 * SPDX-License-Identifier: Zlib OR MIT
 */

#ifndef SOL_GPU_H
#define SOL_GPU_H

#include "../sol_backend.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum sol_gpu_api {
    SOL_GPU_AUTO = 0,
    SOL_GPU_D3D11,
    SOL_GPU_OPENGL,
    SOL_GPU_METAL
} sol_gpu_api_t;

typedef struct sol_gpu sol_gpu_t;

typedef struct sol_gpu_vtbl {
    sol_gpu_api_t api;
    void (*destroy)(sol_gpu_t *gpu);
    bool (*exec)(sol_gpu_t *gpu, const sol_cmd_list_t *cmds, int32_t width, int32_t height);
    void (*present)(sol_gpu_t *gpu, bool vsync);
    const char *(*adapter_name)(const sol_gpu_t *gpu);
} sol_gpu_vtbl_t;

struct sol_gpu {
    const sol_gpu_vtbl_t *vtbl;
};

sol_gpu_t *sol_gpu_create(sol_window_t *win);
sol_gpu_t *sol_gpu_create_api(sol_window_t *win, sol_gpu_api_t api);
void sol_gpu_destroy(sol_gpu_t *gpu);

bool sol_gpu_exec(sol_gpu_t *gpu, const sol_cmd_list_t *cmds, int32_t width, int32_t height);
void sol_gpu_present(sol_gpu_t *gpu, bool vsync);
const char *sol_gpu_adapter_name(const sol_gpu_t *gpu);
sol_gpu_api_t sol_gpu_get_api(const sol_gpu_t *gpu);

sol_gpu_t *sol_gpu_create_d3d11(sol_window_t *win);
sol_gpu_t *sol_gpu_create_gl(sol_window_t *win);
sol_gpu_t *sol_gpu_create_metal(sol_window_t *win);

#ifdef __cplusplus
}
#endif

#endif /* SOL_GPU_H */
