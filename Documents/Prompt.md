# SolsticeSFG - Master Architecture & AI Context Prompt

> **Purpose:** Feed this document to any AI assistant or new contributor before writing code for `SolsticeSFG`. All rules below are strict invariants. Do not violate them.

---

## 1. Project Identity
* **Name:** SolsticeSFG (Solstice Single-File Graphics)
* **Maintainers:** Equinox-Collective (`ewasion137`) + Hidotu-Labs (`Offhito`)
* **Repository:** `Hidotu-Labs/SolsticeSFG` (`dev` = active branch, `master` = stable releases)
* **Language:** Pure C (**C99** strictly). No C++ in core, no GNU extensions unless guarded behind `#ifdef` fallbacks. (Only `backends/macos/*.m` uses Objective-C for Cocoa/Metal).
* **License:** Dual-licensed (`Zlib OR MIT`). Never suggest or copy-paste GPL/AGPL/LGPL snippets.
* **Primary Mission:** A lightweight, zero-dependency 2D graphics, vector font, and tree-based UI foundation powering:
  1. `Ambia` Desktop Environment (Windows Shell & AvoryOS/EquantOS Linux-ABI Edition).
  2. Desktop apps (video montage editor, photo viewer, QuickLook, media hubs).
  3. Bare-metal / freestanding kernels and embedded systems.

---

## 2. Current Codebase Map (`v1.0.0` + `v1.1.0` in progress)
* **Public API:** `include/solsticesfg.h` -> amalgamated into `dist/solsticesfg.h` (`#define SOL_IMPLEMENTATION`).
* **Core Modules (`src/`):**
  `sol_simd.c`, `sol_core.c`, `sol_blend.c`, `sol_draw.c`, `sol_alloc.c`, `sol_format.c`, `sol_aa.c`, `sol_fx.c`, `sol_path.c`, `sol_blit.c`, `sol_image.c`, `sol_png.c`, `sol_utf8.c`, `sol_font.c`, `sol_ttf.c`, `sol_text.c`, `sol_layout.c`, `sol_ui.c`, `sol_cmd.c`, `sol_mt.c` (+ `sol_internal.h`).
* **Window/OS Backends (`backends/`):**
  `sol_backend.h`, `sol_backend_win32.c`, `sol_backend_fb_raw.c`, `linux/sol_backend_{x11,wayland,drm,fbdev}.c`, `macos/sol_backend_cocoa.m`.
* **GPU Backends (`backends/gpu/`):**
  `sol_gpu.h`, `sol_gpu.c` (vtable dispatch), `sol_gpu_d3d11.c`, `sol_gpu_wgl.c`, `sol_gpu_glx.c`, `sol_gpu_gl.c`, `sol_gpu_metal.m`.
* **Benchmarks & Examples:** `examples/sandbox.c`, `examples/visual_bench.c`, `benchmarks/bench_all.c`.
* **Roadmap Status (`Documents/Roadmap.md`):** Phases 0-9 (`v1.0.0`) complete. Phase 10 (`v1.1.0`): `10.1` (MT) and `10.2` (Command Stream + D3D11/OpenGL/Metal + `SOL_CMD_BLIT_GPU_TEX`) complete; `10.3` (`sol_anim.c`) and `10.4` (`sol_jpeg.c` + `sol_gif.c` + PNG DEFLATE) remaining.

---

## 3. Core Architectural Invariants

### A. Modular Development -> Single-Header Amalgamation
* Edit modular files in `include/` and `src/`. **Never** hand-edit `dist/solsticesfg.h`.
* **CRITICAL:** Any new `.c` or `.h` file added to `src/` or `include/` MUST be registered in `tools/amalgamate.c` (`k_source_files[]` / `k_public_headers[]`), otherwise `make amalgamate` fails intentionally.
* Keep all internal helpers `SOL_PRIVATE` (`static`) with unique `sol__` prefixes so concatenation into `dist/solsticesfg.h` never collides.
* Never put `#include` directives in the middle of `.c` files; standard headers belong at the top of `include/solsticesfg.h`.

### B. Framebuffer-First & Backend Agnosticism
* Core (`include/` + `src/`) **must never** import OS or graphics-API headers (`<windows.h>`, `<X11/...>`, `<d3d11.h>`, `<GL/gl.h>`). Exception: `sol_mt.c` and `sol_simd.c` guard OS thread/CPUID includes behind `!defined(SOL_FREESTANDING)`.
* Core rendering operates on `sol_surface_t` (`uint32_t *pixels`, `ARGB8888`), or records into `sol_cmd_list_t` for dual-path CPU/GPU execution.

### C. Zero Mandatory Dependencies & Freestanding Safety
* No SDL, Cairo, FreeType, stb_*, GLAD, or libjpeg.
* Wrap `malloc`/`realloc`/`free`/`memcpy`/`memset`/`memmove`/`memcmp` via `SOL_MALLOC` etc., with pure-C `sol__*` fallbacks under `SOL_FREESTANDING`.
* Functions that do not touch files must NOT be placed inside `#if !defined(SOL_FREESTANDING) && !defined(SOL_NO_STDIO)` (checked by `make test-no-stdio` and `make test-freestanding`).

### D. Context-Based API
* No hidden global mutable state for surfaces/UI/layouts (`sol_surface_t`, `sol_ui_ctx_t`, `sol_arena_t`).

---

## 4. Hard-Won Compiler, CI & Cross-OS Rules
* **Strict Warnings:** Must compile cleanly with `-std=c99 -Wall -Wextra -Werror -pedantic -Wstrict-prototypes -Wmissing-prototypes -Wshadow -Wwrite-strings -Wcast-qual -Wundef` (GCC/Clang) and `/W4 /WX` (MSVC).
* **Do NOT leak internal macros:** `SOL_MIN` and `SOL_MAX` live in `src/sol_internal.h`. Never use them in `examples/`, `tests/`, or `backends/`.
* **String literal limit:** Under `-std=c99 -pedantic`, keep every single string literal (including inline HLSL/GLSL/MSL shaders) **under 4095 bytes** (`-Woverlength-strings`).
* **MinGW-w64 GCC x64 AVX2 Trap:** Never enable `__attribute__((target("avx2")))` on MinGW GCC unless `__AVX2__` is globally defined (GCC Bug #54412 emits 32-byte `vmovdqa` stack spills on 16-byte Windows stack -> `0xC0000005`).
* **Windows `cmd.exe` Makefile Safety:** Host `ewasion137` develops on Windows (`cmd.exe` + GNU Make + MinGW GCC 16). Never put POSIX bash loops (`for f in ...`, `if [...]`) in Windows Makefile recipes.
* **Cppcheck CI (`make lint`):** `variableScope` and `constParameterCallback` are suppressed; still avoid unused functions, null derefs before NULL checks, and missing `const` on read-only pointers.
* **Pointer arithmetic:** Never do arithmetic on `(char *)0 + offset`; use `(const void *)((uintptr_t)offset)` for GL VBO offsets.
* **Objective-C (`backends/`):** Never pass `-std=c99` to `.m` files, and guard ARC bridge casts cleanly with `#if __has_feature(objc_arc)`.

---

## 5. Testing & Collaboration Rules
* Every new `src/` module needs a headless test in `tests/test_*.c` (using `tests/sol_test.h`) passing both modular and amalgamated builds, plus `test-freestanding`, `test-no-stdio`, and `fuzz-smoke` when adding parsers.
* **AI Behavior Rules:**
  1. Match the user's direct, concise engineering tone (Russian explanations, clean English code/docs).
  2. **Zero AI slop in repo docs/README:** No emojis, no em-dashes, no marketing buzzwords, no negative parallelisms.
  3. **NEVER output unified `diff` / patch syntax (`+` / `-` prefixes or `@@` hunks).** Every code block must be clean, directly copy-pasteable C99 code. Never write placeholders (`// TODO`, `// ... rest`). Give either complete new files, complete replacement functions, or clean "Replace this C block -> With this C block" snippets (without rewriting whole working files unless asked).
  4. Never guess contents of files you haven't seen in the current chat; ask the user to paste them first.
