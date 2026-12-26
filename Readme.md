
# SolsticeSFG

[![CI](https://github.com/Hidotu-Labs/SolsticeSFG/actions/workflows/ci.yml/badge.svg)](https://github.com/Hidotu-Labs/SolsticeSFG/actions/workflows/ci.yml)

SolsticeSFG (Solstice Single-File Graphics) is a pure C99 2D graphics library, vector font engine, animation system, and tree-based UI toolkit. It compiles with zero mandatory external dependencies and renders into caller-provided `ARGB8888` (`uint32_t *`) pixel buffers or records into a command stream (`sol_cmd_list_t`) for hardware GPU execution.

The repository is structured for modular development (`include/`, `src/`, `backends/`, `tests/`) and distributed as an automatically generated single-header file (`dist/solsticesfg.h`).

## Design Constraints

- **Standard:** Strict C99 (`-std=c99 -Wall -Wextra -Werror -pedantic`). Tested on GCC, Clang, Android NDK Clang, and MSVC (`/std:c11 /W4 /WX`).
- **Freestanding support:** Core rendering, codecs, animation, and layout compile under `-ffreestanding -nostdlib` (`SOL_FREESTANDING`, `SOL_NO_STDIO`) with overridable allocator/memory macros and pure-C fallbacks.
- **No hidden global state:** Drawing, animation, and UI state operate on explicit context and surface structs (`sol_surface_t`, `sol_ui_ctx_t`, `sol_arena_t`, `sol_timeline_t`, `sol_spring_t`).
- **Deterministic pixel output:** Fixed-point geometry and integer SDF/scanline coverage. Scalar C99 paths act as the reference baseline for SIMD kernels and multithreaded dispatch.
- **OS isolation:** Core code never includes OS or graphics-API headers. Platform and GPU layers live strictly in `backends/`.

## Quickstart

### Option 1: Single-Header (`dist/solsticesfg.h`)

Copy `dist/solsticesfg.h` into your project. Define `SOL_IMPLEMENTATION` in one `.c` translation unit before including it:

```c
#define SOL_IMPLEMENTATION
#include "solsticesfg.h"

#include <stdint.h>

int main(void) {
    static uint32_t pixels[320 * 240];
    sol_surface_t surf;

    if (sol_surface_init(&surf, pixels, 320, 240, 320) != SOL_OK) {
        return 1;
    }

    sol_clear(&surf, SOL_RGB(18, 20, 32));
    sol_fill_rounded_rect_aa(&surf, SOL_RECT(24, 24, 272, 192), 14, SOL_RGB(40, 50, 82));
    sol_fill_circle_aa(&surf, 160, 120, 48, SOL_ARGB(220, 145, 95, 255));

    sol_image_save_file(&surf, "out.png", SOL_IMG_PNG);
    return 0;
}
```

### Option 2: Modular Build

Compile the files in `src/` directly into your target or build the static/shared library via Make:

```sh
make            # builds libsolsticesfg.a and regenerates dist/solsticesfg.h
make shared     # builds libsolsticesfg.so / .dylib / solsticesfg.dll
```

## Subsystems

| Module | Purpose |
| --- | --- |
| `sol_core.c` | Surface initialization, scissor clip stack, zero-copy subviews, dirty-rectangle tracker, integer geometry |
| `sol_alloc.c` | Bump/arena allocator (`sol_arena_t`), freestanding `memcpy`/`memset`/`memmove`/`memcmp` fallbacks |
| `sol_format.c` | Row/buffer conversion across 11 pixel formats (`XRGB8888`, `RGBA8888`, `BGRA8888`, `RGB888`, `RGB565`, `GRAY8`, `A8`, etc.) + 8x8 Bayer dithering |
| `sol_blend.c` | Porter-Duff compositing modes, premultiplied alpha, HSV/HSL/Hex, WCAG contrast, sRGB/Linear gamma, multi-stop linear/radial/4-corner gradients |
| `sol_draw.c` | Clipped spans, Bresenham/dashed lines, hard-edged rects, circles, ellipses, arcs, pies, rings, scanline triangles |
| `sol_aa.c` | Xiaolin Wu AA lines, thick capped AA lines, SDF AA rounded rects (per-corner radii), AA circles/ellipses/triangles |
| `sol_path.c` | Arena-backed vector paths (`move_to`, `line_to`, `quad_to`, `cubic_to`, `arc_to`), even-odd and non-zero polygon fill, miter/bevel/round strokes |
| `sol_fx.c` | StackBlur (rectangular and rounded), analytic rounded-box drop shadows, deterministic noise grain |
| `sol_blit.c` | Clipped blit (overlap-safe self-blit), tinting, alpha mask blit, 9-slice, nearest and premultiplied bilinear scaling, 2x3 affine transforms |
| `sol_image.c`, `sol_png.c` | Header-only probe (`sol_image_probe_mem/file`), PNG (RFC 1950/1951 INFLATE, 256-entry CRC32, LZ77/fixed-Huffman DEFLATE encoder), ICO/CUR, QOI, BMP, TGA, PPM/PGM/PBM |
| `sol_gif.c` | Animated GIF87a/GIF89a decoder and encoder (LZW 9..12-bit, interlacing, disposal modes 0..3, transparency, `NETSCAPE2.0` looping, exact palette + median-cut) |
| `sol_jpeg.c` | Baseline and progressive (`SOF0`/`SOF1`/`SOF2`) JPEG decoder (integer DCT/IDCT, `DRI`/`RSTn`, 8/16-bit DQT, `APP1` EXIF Orientation 1..8) + baseline 4:4:4 encoder |
| `sol_video.c` | Video pipeline interface: integer BT.601/BT.709 `I420`/`NV12`/`NV21`/`YUY2` to `ARGB8888` conversion, A/V clock sync (`WAIT`/`PRESENT`/`DROP`), zero-copy GPU texture record |
| `sol_utf8.c` | Strict UTF-8 decoder/encoder, UTF-16 conversion, codepoint space/break/CJK-width classification |
| `sol_font.c` | 1bpp raw bitmap tables, PSF1/PSF2 console fonts with Unicode maps, Unifont `.hex`, BDF, fallback chains |
| `sol_ttf.c` | Pure-C99 TrueType (`.ttf`, `.ttc`) and OpenType CFF (`.otf`) vector rasterizer (`cmap` 0/4/6/12, compound glyphs, `kern`, configurable LRU glyph atlas) |
| `sol_text.c` | Text measurement, word/char wrapping, alignment, ellipsis truncation, gradients, shadows, outlines, bold/italic/underline/strike, command recording, hit-testing |
| `sol_layout.c` | Tree-based Flexbox layout solver (`sol_node_t`), `px`/`%`/`auto`/`grow` sizing, height-for-width measurement, floating nodes |
| `sol_ui.c` | Retained/hybrid widget tree (`Box`, `Label`, `Button`, `Checkbox`, `Toggle`, `Radio`, `Slider`, `Progress`, `TextInput` with horizontal scroll, `Scroll` with draggable thumb, `Tabs`, `Window`, `Modal`, `Menu`, `Dock`, `Workspaces`, `TrayIcon`, `Canvas` with `on_draw`/`on_record`), `sol_ui_record` GPU path |
| `sol_anim.c` | 16.16 fixed-point animation engine: standard easings, CSS cubic Bezier, custom callbacks, seekable keyframe tracks (`CLAMP`/`WRAP`/`PING_PONG`, `HOLD`), timelines, damped springs, stagger tweens |
| `sol_cmd.c` | Intermediate 2D render command stream (`sol_cmd_list_t`), software SIMD/MT replay, zero-copy `SOL_CMD_BLIT_GPU_TEX` import |
| `sol_mt.c` | Thread pool over Win32 `CreateThread` and POSIX `pthread` with band/tile parallel dispatch (no-op under `SOL_FREESTANDING` / `SOL_NO_THREADS`) |
| `sol_simd.c` | Runtime CPUID dispatch (`AVX2`, `SSE2`, `NEON`) with scalar fallback for fills, spans, blitting, and 32-bit swizzles |

## Platform Backends (`backends/`)

Optional windowing, input, clipboard, and presentation drivers share a single interface (`backends/sol_backend.h`).

| Platform | File | Notes | Link Flags |
| --- | --- | --- | --- |
| Windows | `backends/sol_backend_win32.c` | DIB `BitBlt`, `WS_EX_LAYERED` per-pixel alpha (`UpdateLayeredWindow`), AppBar docking, hotkeys, window enum, DPI, drop files, UTF-16 clipboard, fractional wheel accumulator | `-lgdi32 -luser32 -lshell32` |
| Linux / FreeBSD (X11) | `backends/linux/sol_backend_x11.c` | MIT-SHM with `XPutImage` fallback, EWMH/Motif hints, XIM UTF-8 input, X11 clipboard | `-lX11 -lXext` |
| Linux (Wayland) | `backends/linux/sol_backend_wayland.c` | `wl_shm` + `xdg-shell` double-buffered pools, `wl_seat` input, output scale | `-lwayland-client` |
| Linux / FreeBSD (KMS/DRM) | `backends/linux/sol_backend_drm.c` | Direct dumb buffers + `drmModePageFlip` with `SetCrtc` fallback + `evdev` mouse/tablet/keyboard | `-ldrm` |
| Linux (`/dev/fb0`) | `backends/linux/sol_backend_fbdev.c` | Auto-detected pixel layout via `fb_var_screeninfo` + `evdev` input | `-lm` |
| macOS | `backends/macos/sol_backend_cocoa.m` | Cocoa + Metal (`CAMetalLayer` / `MTLTexture`) with `CGImage` fallback, Retina DPI, drag-and-drop | `-framework Cocoa -framework Metal -framework QuartzCore` |
| Android NDK | `backends/android/sol_backend_android.c` | `android_native_app_glue` lifecycle, touch-to-mouse, key events, DPI scaling, `ANativeWindow` software fallback | `-landroid -llog` |
| Bare-Metal / Freestanding | `backends/sol_backend_fb_raw.c` | Attaches to Limine/UEFI GOP/VESA linear framebuffers, SPSC event ringbuffer, zero libc | none |

### GPU Backends (`backends/gpu/`)

All hardware backends execute the same `sol_cmd_list_t` through `sol_gpu_create(win)` / `sol_gpu_exec` / `sol_gpu_present` (`backends/gpu/sol_gpu.h`), including analytic SDF rounded rects, borders, shadows, rounded blur, gradients, image blits, glyph masks, and zero-copy external texture import (`sol_cmd_blit_gpu_tex`).

| API | Files | Platform | Link Flags |
| --- | --- | --- | --- |
| Direct3D 11 | `sol_gpu_d3d11.c` | Windows | `-ld3d11 -ldxgi` |
| OpenGL 3.3 Core (WGL) | `sol_gpu_wgl.c` | Windows | `-lopengl32 -lgdi32` |
| OpenGL 3.3 Core (GLX) | `sol_gpu_glx.c`, `sol_gpu_gl.c` | Linux / FreeBSD (X11) | `-lX11 -lXext -lGL` |
| OpenGL ES 3.0 (EGL) | `sol_gpu_egl.c`, `sol_gpu_gl.c` | Android NDK | `-lEGL -lGLESv3 -landroid` |
| Metal | `sol_gpu_metal.m` | macOS | `-framework Cocoa -framework Metal -framework QuartzCore` |

```sh
make MODE=release visual-bench-gpu
make test-opengl  # headless Linux test using EGL and Mesa software rendering
```

Press **G** in `visual-bench-gpu` to toggle between GPU and CPU rendering.

## Compile-Time Configuration

Define these before including `solsticesfg.h` (or pass via `-D`):

- `SOL_FREESTANDING`: Disables `stdlib.h` / `string.h` / `stdio.h` and enables internal pure-C99 memory fallbacks (`sol__memcpy`, `sol__memset`, `sol__memmove`, `sol__memcmp`). Allocator macros (`SOL_MALLOC`, `SOL_REALLOC`, `SOL_FREE`) can be overridden independently.
- `SOL_NO_STDIO`: Compiles out file-path helpers (`sol_image_*_file`, `sol_font_load_*_file`) while keeping all in-memory APIs enabled.
- `SOL_NO_SIMD`: Forces the scalar C99 code paths and omits SIMD intrinsics headers.
- `SOL_NO_THREADS`: Disables Win32/POSIX thread pool creation in `sol_mt.c` (executes `sol_mt_parallel_for` inline on the calling thread).
- `SOL_BUILD_SHARED`: Exports `SOL_API` symbols for `.dll` / `.so` / `.dylib` builds.
- `SOL_TTF_ATLAS_W`, `SOL_TTF_ATLAS_H`, `SOL_TTF_CACHE_SLOTS`: Override the TTF/OTF LRU glyph atlas dimensions and cache capacity (defaults: `512`, `512`, `256`).
- `SOL_USE_GLES3`: Selects OpenGL ES 3.0 (`#version 300 es`, `GL_TEXTURE_SWIZZLE_R/B`) in `sol_gpu_gl.c` (enabled automatically under `__ANDROID__`).

## Benchmarks

Live visual benchmark (`examples/visual_bench.c`, `make MODE=release visual-bench-gpu`) measured in borderless fullscreen `1920x1080` on Windows (MinGW-w64 GCC `-O3`, AMD Ryzen 5 3600, NVIDIA GeForce RTX 3050). Frame times include full presentation (`BitBlt`, `SwapBuffers`, or `IDXGISwapChain::Present`).

### Fullscreen 1920x1080 Summary (FPS / ms)

| Scene | CPU 1T (SSE2) | CPU 12T (SSE2) | GPU OpenGL 3.3 | GPU Direct3D 11 |
| --- | --- | --- | --- | --- |
| 1: DE Frame (Grad4 + Shadows + Blur) | 73.9 FPS (13.53 ms) | 191.9 FPS (5.21 ms) | 2204.3 FPS (0.45 ms) | 3132.7 FPS (0.32 ms) |
| 2: 48x AA Cards + Shadows | 67.1 FPS (14.91 ms) | 67.8 FPS (14.75 ms) | 2326.3 FPS (0.43 ms) | 4184.3 FPS (0.24 ms) |
| 3: Linear Gamma + Radial Glow | 49.5 FPS (20.20 ms) | 190.8 FPS (5.24 ms) | 2535.4 FPS (0.39 ms) | 4297.3 FPS (0.23 ms) |
| 4: 4x StackBlur Frosted Glass | 27.5 FPS (36.34 ms) | 97.6 FPS (10.25 ms) | 1500.0 FPS (0.67 ms) | 1754.5 FPS (0.57 ms) |
| 5: 24x Bilinear Sprites | 113.3 FPS (8.83 ms) | 112.9 FPS (8.86 ms) | 2601.1 FPS (0.38 ms) | 4247.0 FPS (0.24 ms) |
| 6: 16x Fullscreen Alpha Overdraw | 83.4 FPS (11.99 ms) | 84.9 FPS (11.78 ms) | 1281.7 FPS (0.78 ms) | 1942.3 FPS (0.51 ms) |
| **Overall Average** | **69.1 FPS** | **124.3 FPS** | **2074.8 FPS** | **3259.7 FPS** |

### Peak Throughput (1920x1080)

- **CPU 12T (SSE2):** `398 MPix/s` (DE Frame), `396 MPix/s` (Radial Glow), `202 MPix/s` (4x StackBlur).
- **GPU OpenGL 3.3 (WGL):** `5394 MPix/s` (Sprites), `5257 MPix/s` (Radial Glow), `4571 MPix/s` (DE Frame).
- **GPU Direct3D 11:** `8911 MPix/s` (Radial Glow), `8807 MPix/s` (Sprites), `8677 MPix/s` (48x AA Cards + Shadows), `6496 MPix/s` (DE Frame).

Notes:
- CPU scene 3 uses `sol_fill_rect_gradient_linear` and `sol_fill_rect_gradient_radial` with `linear_gamma = true`; GPU mode uses `SOL_CMD_GRADIENT_4` plus two layered analytic `SOL_CMD_BOX_SHADOW` glow passes.
- CPU scene 5 uses `sol_blit_scaled` with premultiplied bilinear filtering; GPU mode samples hardware bilinear `BGRA8` textures.
- On MinGW-w64 GCC without `-mavx2`, the CPU path uses SSE2 (128-bit) to avoid GCC Windows x64 stack-alignment issues with `target("avx2")`.

## Building, Testing & Tooling

```sh
make all                                   # static library + dist/solsticesfg.h amalgamation
make test                                  # runs 18 test suites both modularly and via dist/solsticesfg.h
make test-san                              # runs tests with ASan + UBSan
make test-freestanding                     # compiles core and tests with -ffreestanding -nostdlib
make test-no-stdio                         # runs tests with -DSOL_NO_STDIO
make fuzz-smoke                            # builds and runs standalone parser fuzz targets (tests/fuzz/)
make bench                                 # runs benchmarks/bench_all.c in release mode
make check-rawfb                           # verifies freestanding raw framebuffer backend compilation
make check-backends-linux
make check-backends-freebsd
make check-backends-macos
make check-backends-android ANDROID_NDK=... # builds Android NDK backend + EGL/GLES 3.0 .so
make lint                                  # runs cppcheck static analysis
make format-check                          # verifies .clang-format compliance
make MODE=release sandbox                  # interactive 9-tab demo (including Animation Lab)
make MODE=release media-viewer             # drag-and-drop image, GIF, and video viewer (ffmpeg in PATH)
```

## Contributing

Read `Documents/Contributing.md` before opening a pull request:

- Target `dev` (direct PRs to `master` are rejected).
- Sign off commits with `git commit -s`.
- New behavior requires tests in `tests/` passing both modular and amalgamated builds with zero warnings.

## License

SolsticeSFG is dual-licensed under either the **zlib License** or the **MIT License** (`SPDX-License-Identifier: Zlib OR MIT`). See `LICENSE` for full texts.
