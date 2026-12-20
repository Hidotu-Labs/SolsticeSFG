#include "sol_gpu.h"

sol_gpu_t *sol_gpu_create_api(sol_window_t *win, sol_gpu_api_t api) {
    if (win == NULL) {
        return NULL;
    }
#ifdef _WIN32
    if (api == SOL_GPU_AUTO || api == SOL_GPU_D3D11) {
        sol_gpu_t *g = sol_gpu_create_d3d11(win);
        if (g != NULL || api == SOL_GPU_D3D11) {
            return g;
        }
    }
#endif
    if (api == SOL_GPU_AUTO || api == SOL_GPU_OPENGL) {
        return sol_gpu_create_gl(win);
    }
#ifdef __APPLE__
    if (api == SOL_GPU_AUTO || api == SOL_GPU_METAL) {
        return sol_gpu_create_metal(win);
    }
#else
    if (api == SOL_GPU_AUTO || api == SOL_GPU_OPENGL) {
        return sol_gpu_create_gl(win);
    }
#endif
    return NULL;
}

sol_gpu_t *sol_gpu_create(sol_window_t *win) {
    return sol_gpu_create_api(win, SOL_GPU_AUTO);
}

void sol_gpu_destroy(sol_gpu_t *gpu) {
    if (gpu != NULL && gpu->vtbl != NULL && gpu->vtbl->destroy != NULL) {
        gpu->vtbl->destroy(gpu);
    }
}

bool sol_gpu_exec(sol_gpu_t *gpu, const sol_cmd_list_t *cmds, int32_t width, int32_t height) {
    if (gpu != NULL && gpu->vtbl != NULL && gpu->vtbl->exec != NULL) {
        return gpu->vtbl->exec(gpu, cmds, width, height);
    }
    return false;
}

void sol_gpu_present(sol_gpu_t *gpu, bool vsync) {
    if (gpu != NULL && gpu->vtbl != NULL && gpu->vtbl->present != NULL) {
        gpu->vtbl->present(gpu, vsync);
    }
}

const char *sol_gpu_adapter_name(const sol_gpu_t *gpu) {
    if (gpu != NULL && gpu->vtbl != NULL && gpu->vtbl->adapter_name != NULL) {
        return gpu->vtbl->adapter_name(gpu);
    }
    return "None";
}

sol_gpu_api_t sol_gpu_get_api(const sol_gpu_t *gpu) {
    return (gpu != NULL && gpu->vtbl != NULL) ? gpu->vtbl->api : SOL_GPU_AUTO;
}
