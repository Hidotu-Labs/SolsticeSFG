# ==============================================================================
#  SolsticeSFG — Master Build System
#  Equinox-Collective (ewasion137) + Hidotu-Labs (Offhito) (Zlib OR MIT)
# ==============================================================================

PROJECT      := solsticesfg
HEADER_NAME  := solsticesfg.h
VERSION      := 1.0.0
export LC_ALL   := C
export LANGUAGE := C

# ------------------------------------------------------------------------------
# 1. OS, Architecture & Shell Detection
# ------------------------------------------------------------------------------
IS_WINDOWS := 0
IS_MACOS   := 0
IS_LINUX   := 0
IS_CMD     := 0

ifeq ($(OS),Windows_NT)
    IS_WINDOWS := 1
    EXE        := .exe
    SO_EXT     := .dll
    LIB_PREFIX :=
    # Probe actual shell behavior: cmd.exe expands %OS% to Windows_NT; sh prints %OS%
    SHELL_PROBE := $(strip $(shell echo %OS%))
    ifeq ($(SHELL_PROBE),Windows_NT)
        IS_CMD := 1
    endif
else
    UNAME_S    := $(shell uname -s 2>/dev/null || echo Unknown)
    EXE        :=
    LIB_PREFIX := lib
    ifeq ($(UNAME_S),Darwin)
        IS_MACOS := 1
        SO_EXT   := .dylib
    else
        IS_LINUX := 1
        SO_EXT   := .so
    endif
endif

# Portable filesystem, execution & logging helpers (works in sh AND Windows cmd.exe)
ifeq ($(IS_CMD),1)
    WIN_PATH = $(subst /,\,$(patsubst %/,%,$(1)))
    MKDIR_P  = if not exist "$(call WIN_PATH,$(1))" mkdir "$(call WIN_PATH,$(1))"
    RM_RF    = if exist "$(call WIN_PATH,$(1))" rmdir /s /q "$(call WIN_PATH,$(1))"
    RM_F     = if exist "$(call WIN_PATH,$(1))" del /f /q "$(call WIN_PATH,$(1))"
    CP_F     = copy /y "$(call WIN_PATH,$(1))" "$(call WIN_PATH,$(2))" >nul
    RUN_PATH = $(subst /,\,$(1))
    LOG      = @echo   [$(1)] $(2)
else
    MKDIR_P  = mkdir -p $(1)
    RM_RF    = rm -rf $(1)
    RM_F     = rm -f $(1)
    CP_F     = cp -f $(1) $(2)
    RUN_PATH = $(1)
    LOG      = @printf "  %-10s %s\n" "$(1)" "$(2)"
endif

# ------------------------------------------------------------------------------
# 2. Toolchain & User-Overridable Variables
# ------------------------------------------------------------------------------
CROSS_COMPILE ?=
CC            := $(CROSS_COMPILE)gcc
AR            := $(CROSS_COMPILE)ar
CLANG_FORMAT  ?= clang-format
VALGRIND      ?= valgrind
CPPCHECK      ?= cppcheck

# Build mode: debug | release | sanitize | freestanding
MODE          ?= debug
# Verbose output: V=0 (quiet) | V=1 (full commands)
V             ?= 0
# Extra pedantic warnings: STRICT=1
STRICT        ?= 1
# Extra user flags
EXTRA_CFLAGS  ?=
EXTRA_LDFLAGS ?=

# Install paths
PREFIX        ?= /usr/local
DESTDIR       ?=

ifeq ($(V),1)
    Q :=
    SUBMAKE_FLAGS :=
else
    Q := @
    SUBMAKE_FLAGS := --no-print-directory -s
endif

# ------------------------------------------------------------------------------
# 3. Directory Layout & File Discovery
# ------------------------------------------------------------------------------
INC_DIR       := include
SRC_DIR       := src
BACKEND_DIR   := backends
TOOLS_DIR     := tools
DIST_DIR      := dist
TEST_DIR      := tests
EX_DIR        := examples
BENCH_DIR     := benchmarks
BUILD_ROOT    := build
BUILD_DIR     := $(BUILD_ROOT)/$(MODE)

OBJ_DIR       := $(BUILD_DIR)/obj
BIN_DIR       := $(BUILD_DIR)/bin
LIB_DIR       := $(BUILD_DIR)/lib
TEST_BIN_DIR  := $(BUILD_DIR)/tests
EX_BIN_DIR    := $(BUILD_DIR)/examples
BENCH_BIN_DIR := $(BUILD_DIR)/bench

# Source discovery
INC_FILES     := $(wildcard $(INC_DIR)/*.h)
SRC_FILES     := $(wildcard $(SRC_DIR)/*.c)
SRC_HEADERS   := $(wildcard $(SRC_DIR)/*.h)
BACKEND_SRCS  := $(wildcard $(BACKEND_DIR)/*.c)
TEST_SRCS     := $(wildcard $(TEST_DIR)/test_*.c)
EX_SRCS       := $(filter-out $(EX_DIR)/sandbox.c $(EX_DIR)/visual_bench.c $(EX_DIR)/media_viewer.c,$(wildcard $(EX_DIR)/*.c))
BENCH_SRCS    := $(wildcard $(BENCH_DIR)/*.c)

AMALG_SRC     := $(TOOLS_DIR)/amalgamate.c
AMALG_BIN     := $(BUILD_ROOT)/tools/amalgamate$(EXE)
DIST_HEADER   := $(DIST_DIR)/$(HEADER_NAME)

# Object & Dependency mapping
LIB_OBJS      := $(patsubst $(SRC_DIR)/%.c,$(OBJ_DIR)/src/%.o,$(SRC_FILES))
LIB_DEPS      := $(LIB_OBJS:.o=.d)

STATIC_LIB    := $(LIB_DIR)/lib$(PROJECT).a
SHARED_LIB    := $(LIB_DIR)/$(LIB_PREFIX)$(PROJECT)$(SO_EXT)

TEST_NAMES    := $(patsubst $(TEST_DIR)/%.c,%,$(TEST_SRCS))
TEST_MOD_BINS := $(addprefix $(TEST_BIN_DIR)/mod_,$(addsuffix $(EXE),$(TEST_NAMES)))
TEST_AMG_BINS := $(addprefix $(TEST_BIN_DIR)/amg_,$(addsuffix $(EXE),$(TEST_NAMES)))
TEST_MOD_RUNS := $(addprefix run-mod-,$(TEST_NAMES))
TEST_AMG_RUNS := $(addprefix run-amg-,$(TEST_NAMES))

EX_BINS       := $(patsubst $(EX_DIR)/%.c,$(EX_BIN_DIR)/%$(EXE),$(EX_SRCS))
BENCH_NAMES   := $(patsubst $(BENCH_DIR)/%.c,%,$(BENCH_SRCS))
BENCH_BINS    := $(patsubst $(BENCH_DIR)/%.c,$(BENCH_BIN_DIR)/%$(EXE),$(BENCH_SRCS))
BENCH_RUNS    := $(addprefix run-bench-,$(BENCH_NAMES))

ALL_FMT_FILES := $(wildcard $(INC_DIR)/*.h $(SRC_DIR)/*.c $(SRC_DIR)/*.h \
                 $(BACKEND_DIR)/*.c $(BACKEND_DIR)/*.h \
                 $(BACKEND_DIR)/linux/*.c $(BACKEND_DIR)/linux/*.h \
                 $(BACKEND_DIR)/macos/*.h \
                 $(BACKEND_DIR)/android/*.c $(BACKEND_DIR)/android/*.h \
                 $(BACKEND_DIR)/gpu/*.c $(BACKEND_DIR)/gpu/*.h \
                 $(TEST_DIR)/gpu/*.c $(TOOLS_DIR)/*.c $(TEST_DIR)/*.c $(TEST_DIR)/*.h \
                 $(TEST_DIR)/fuzz/*.c $(EX_DIR)/*.c $(BENCH_DIR)/*.c)

# ------------------------------------------------------------------------------
# 4. Compiler & Linker Flags
# ------------------------------------------------------------------------------
CSTD          := -std=c99
WARN_FLAGS    := -Wall -Wextra -Werror -pedantic

ifeq ($(STRICT),1)
    WARN_FLAGS += -Wstrict-prototypes -Wmissing-prototypes -Wshadow \
                  -Wwrite-strings -Wcast-qual -Wundef
endif

DEP_FLAGS     := -MMD -MP
BASE_CFLAGS   := $(CSTD) $(WARN_FLAGS) $(DEP_FLAGS)
BASE_CPPFLAGS := -I$(INC_DIR) -I$(SRC_DIR)
BASE_LDFLAGS  :=
BASE_LDLIBS   :=

# Math library on Unix
ifeq ($(IS_WINDOWS),0)
    BASE_LDLIBS += -lm -lpthread
endif

# Mode-specific flags
ifeq ($(MODE),debug)
    MODE_CFLAGS  := -g -O0 -DSOL_DEBUG
    MODE_LDFLAGS :=
else ifeq ($(MODE),release)
    MODE_CFLAGS  := -O3 -DNDEBUG
    MODE_LDFLAGS :=
else ifeq ($(MODE),sanitize)
    MODE_CFLAGS  := -g -O1 -DSOL_DEBUG -fsanitize=address,undefined -fno-omit-frame-pointer
    MODE_LDFLAGS := -fsanitize=address,undefined
else ifeq ($(MODE),freestanding)
    MODE_CFLAGS  := -O2 -ffreestanding -nostdlib -DSOL_FREESTANDING
    MODE_LDFLAGS := -nostdlib
    BASE_LDLIBS  :=
else
    $(error Unknown MODE '$(MODE)'. Valid modes: debug, release, sanitize, freestanding)
endif

CFLAGS        := $(BASE_CFLAGS) $(MODE_CFLAGS) $(EXTRA_CFLAGS)
CPPFLAGS      := $(BASE_CPPFLAGS)
LDFLAGS       := $(BASE_LDFLAGS) $(MODE_LDFLAGS) $(EXTRA_LDFLAGS)
LDLIBS        := $(BASE_LDLIBS)

# Shared library flags
PIC_FLAG      :=
ifeq ($(IS_WINDOWS),0)
    PIC_FLAG := -fPIC
endif

# Amalgamated test flags (points strictly to dist/ without include/ or src/)
AMALG_TEST_CFLAGS := $(CSTD) $(WARN_FLAGS) $(MODE_CFLAGS) $(EXTRA_CFLAGS) \
                     -I$(DIST_DIR) -I$(TEST_DIR) -DSOL_BUILD_AMALGAMATED

# ------------------------------------------------------------------------------
# 5. Default & Phony Targets
# ------------------------------------------------------------------------------
.PHONY: all lib static shared amalgamate test test-modular test-amalgamated sandbox \
        test-san test-freestanding test-no-stdio fuzz-smoke valgrind examples \
        bench format format-check lint install uninstall clean distclean info help \
        $(TEST_MOD_RUNS) $(TEST_AMG_RUNS) $(BENCH_RUNS) $(FUZZ_RUNS)

all: static amalgamate

# ------------------------------------------------------------------------------
# 6. Core Library Build (Static & Shared)
# ------------------------------------------------------------------------------
lib: static

static: $(STATIC_LIB)

ifeq ($(strip $(LIB_OBJS)),)
$(STATIC_LIB):
	$(call LOG,INFO,No source files found in $(SRC_DIR)/ yet. Skipping static lib.)
else
$(STATIC_LIB): $(LIB_OBJS)
	$(Q)$(call MKDIR_P,$(LIB_DIR))
	$(call LOG,AR,$@)
	$(Q)$(AR) rcs $@ $^
endif

$(OBJ_DIR)/src/%.o: $(SRC_DIR)/%.c
	$(Q)$(call MKDIR_P,$(dir $@))
	$(call LOG,CC,$<)
	$(Q)$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

# Shared library build (compiles objects separately with PIC)
SHARED_OBJS := $(patsubst $(SRC_DIR)/%.c,$(OBJ_DIR)/shared/%.o,$(SRC_FILES))

shared: $(SHARED_LIB)

ifeq ($(strip $(SHARED_OBJS)),)
$(SHARED_LIB):
	$(call LOG,INFO,No source files found in $(SRC_DIR)/ yet. Skipping shared lib.)
else
$(SHARED_LIB): $(SHARED_OBJS)
	$(Q)$(call MKDIR_P,$(LIB_DIR))
	$(call LOG,LD-SO,$@)
	$(Q)$(CC) -shared $(LDFLAGS) $^ $(LDLIBS) -o $@
endif

$(OBJ_DIR)/shared/%.o: $(SRC_DIR)/%.c
	$(Q)$(call MKDIR_P,$(dir $@))
	$(call LOG,CC-PIC,$<)
	$(Q)$(CC) $(CPPFLAGS) $(CFLAGS) $(PIC_FLAG) -DSOL_BUILD_SHARED -c $< -o $@

# ------------------------------------------------------------------------------
# 7. Amalgamator Tool & Single-Header Generation
# ------------------------------------------------------------------------------
amalgamate: $(DIST_HEADER)

ifeq ($(wildcard $(AMALG_SRC)),)
$(DIST_HEADER):
	$(call LOG,INFO,$(AMALG_SRC) not found yet. Skipping amalgamation.)
else
$(AMALG_BIN): $(AMALG_SRC)
	$(Q)$(call MKDIR_P,$(dir $@))
	$(call LOG,CC-TOOL,$<)
	$(Q)$(CC) $(CSTD) $(WARN_FLAGS) -O2 $< -o $@

$(DIST_HEADER): $(AMALG_BIN) $(INC_FILES) $(SRC_HEADERS) $(SRC_FILES)
	$(Q)$(call MKDIR_P,$(DIST_DIR))
	$(call LOG,AMALG,$@)
	$(Q)$(call RUN_PATH,$(AMALG_BIN)) $(INC_DIR) $(SRC_DIR) $@
endif

# ------------------------------------------------------------------------------
# 8. Testing Targets (Modular + Amalgamated + Sanitizers + Freestanding)
# ------------------------------------------------------------------------------
test: test-modular test-amalgamated

TEST_FS_OBJS := $(patsubst $(TEST_DIR)/%.c,$(BUILD_ROOT)/freestanding/tests/%.o,$(TEST_SRCS))

ifeq ($(strip $(TEST_SRCS)),)
test-modular:
	$(call LOG,INFO,No tests found in $(TEST_DIR)/test_*.c yet.)

test-amalgamated:
	$(call LOG,INFO,No tests found in $(TEST_DIR)/test_*.c yet.)
else
test-modular: $(STATIC_LIB) $(TEST_MOD_RUNS)
	$(call LOG,PASS,All modular tests passed! [MODE=$(MODE)])

test-amalgamated: $(DIST_HEADER) $(TEST_AMG_RUNS)
	$(call LOG,PASS,All amalgamated single-header tests passed! [MODE=$(MODE)])

# Static pattern rules (guaranteed to execute even for .PHONY targets)
$(TEST_MOD_BINS): $(TEST_BIN_DIR)/mod_%$(EXE): $(TEST_DIR)/%.c $(STATIC_LIB)
	$(Q)$(call MKDIR_P,$(TEST_BIN_DIR))
	$(call LOG,CC-TEST,$<)
	$(Q)$(CC) $(CPPFLAGS) -I$(TEST_DIR) $(CFLAGS) -DSOL_BUILD_MODULAR \
		$< $(STATIC_LIB) $(LDFLAGS) $(LDLIBS) -o $@

$(TEST_AMG_BINS): $(TEST_BIN_DIR)/amg_%$(EXE): $(TEST_DIR)/%.c $(DIST_HEADER)
	$(Q)$(call MKDIR_P,$(TEST_BIN_DIR))
	$(call LOG,CC-AMG,$<)
	$(Q)$(CC) $(AMALG_TEST_CFLAGS) $< $(LDFLAGS) $(LDLIBS) -o $@

$(TEST_MOD_RUNS): run-mod-%: $(TEST_BIN_DIR)/mod_%$(EXE)
	$(call LOG,RUN-MOD,$<)
	$(Q)$(call RUN_PATH,$<)

$(TEST_AMG_RUNS): run-amg-%: $(TEST_BIN_DIR)/amg_%$(EXE)
	$(call LOG,RUN-AMG,$<)
	$(Q)$(call RUN_PATH,$<)

$(TEST_FS_OBJS): $(BUILD_ROOT)/freestanding/tests/%.o: $(TEST_DIR)/%.c
	$(Q)$(call MKDIR_P,$(BUILD_ROOT)/freestanding/tests)
	$(call LOG,CC-FS,$<)
	$(Q)$(CC) $(CPPFLAGS) -I$(TEST_DIR) $(CSTD) $(WARN_FLAGS) -O2 -ffreestanding -nostdlib \
		-DSOL_FREESTANDING -DSOL_NO_STDIO -c $< -o $@
endif

# Convenience shortcuts for Sanitizer, No-Stdio, Freestanding & Fuzz Smoke checks
test-san:
	$(Q)$(MAKE) MODE=sanitize test

test-no-stdio:
	$(Q)$(MAKE) EXTRA_CFLAGS="$(EXTRA_CFLAGS) -DSOL_NO_STDIO" test
	$(call LOG,PASS,SOL_NO_STDIO test harness check passed!)

test-freestanding:
	$(Q)$(MAKE) $(SUBMAKE_FLAGS) MODE=freestanding static $(TEST_FS_OBJS)
	$(call LOG,PASS,Freestanding OS-kernel compilation check passed!)

FUZZ_SRCS  := $(wildcard $(TEST_DIR)/fuzz/fuzz_*.c)
FUZZ_NAMES := $(patsubst $(TEST_DIR)/fuzz/%.c,%,$(FUZZ_SRCS))
FUZZ_BINS  := $(addprefix $(BUILD_DIR)/fuzz/,$(addsuffix $(EXE),$(FUZZ_NAMES)))
FUZZ_RUNS  := $(addprefix run-fuzz-,$(FUZZ_NAMES))

ifeq ($(strip $(FUZZ_SRCS)),)
fuzz-smoke:
	$(call LOG,INFO,No fuzz targets found in $(TEST_DIR)/fuzz/ yet.)
else
fuzz-smoke: $(STATIC_LIB) $(FUZZ_RUNS)
	$(call LOG,PASS,All fuzz smoke targets passed!)

$(FUZZ_RUNS): run-fuzz-%: $(BUILD_DIR)/fuzz/%$(EXE)
	$(call LOG,FUZZ-SMK,$<)
	$(Q)$(call RUN_PATH,$<)

$(FUZZ_BINS): $(BUILD_DIR)/fuzz/%$(EXE): $(TEST_DIR)/fuzz/%.c $(STATIC_LIB)
	$(Q)$(call MKDIR_P,$(BUILD_DIR)/fuzz)
	$(call LOG,CC-FUZZ,$<)
	$(Q)$(CC) $(CPPFLAGS) $(CFLAGS) -DSOL_FUZZ_STANDALONE $< $(STATIC_LIB) $(LDFLAGS) $(LDLIBS) -o $@
endif

valgrind: $(TEST_MOD_BINS)
ifeq ($(strip $(TEST_MOD_BINS)),)
	$(call LOG,INFO,No modular test binaries to check with Valgrind.)
else
	$(Q)for bin in $(TEST_MOD_BINS); do \
		echo "  VALGRIND   $$bin"; \
		$(VALGRIND) --leak-check=full --show-leak-kinds=all --error-exitcode=1 $$bin; \
	done
endif

# ------------------------------------------------------------------------------
# 9. Examples & Benchmarks
# ------------------------------------------------------------------------------
ifeq ($(strip $(EX_SRCS)),)
examples:
	$(call LOG,INFO,No examples found in $(EX_DIR)/ yet.)
else
examples: $(STATIC_LIB) $(EX_BINS)

$(EX_BINS): $(EX_BIN_DIR)/%$(EXE): $(EX_DIR)/%.c $(STATIC_LIB)
	$(Q)$(call MKDIR_P,$(EX_BIN_DIR))
	$(call LOG,CC-EX,$<)
	$(Q)$(CC) $(CPPFLAGS) $(CFLAGS) $< $(STATIC_LIB) $(LDFLAGS) $(LDLIBS) -o $@
endif

ifeq ($(strip $(BENCH_SRCS)),)
bench:
	$(call LOG,INFO,No benchmarks found in $(BENCH_DIR)/ yet.)
else
bench:
	$(Q)$(MAKE) MODE=release $(BENCH_RUNS)

$(BENCH_RUNS): run-bench-%: $(BENCH_BIN_DIR)/%$(EXE)
	$(call LOG,BENCH,$<)
	$(Q)$(call RUN_PATH,$<)

$(BENCH_BINS): $(BENCH_BIN_DIR)/%$(EXE): $(BENCH_DIR)/%.c $(STATIC_LIB)
	$(Q)$(call MKDIR_P,$(BENCH_BIN_DIR))
	$(call LOG,CC-BNCH,$<)
	$(Q)$(CC) $(CPPFLAGS) $(CFLAGS) $< $(STATIC_LIB) $(LDFLAGS) $(LDLIBS) -o $@
endif

run-bench-%: $(BENCH_BIN_DIR)/%$(EXE)
	$(call LOG,BENCH,$<)
	$(Q)$(call RUN_PATH,$<)

$(BENCH_BIN_DIR)/%$(EXE): $(BENCH_DIR)/%.c $(STATIC_LIB)
	$(Q)$(call MKDIR_P,$(BENCH_BIN_DIR))
	$(call LOG,CC-BNCH,$<)
	$(Q)$(CC) $(CPPFLAGS) $(CFLAGS) $< $(STATIC_LIB) $(LDFLAGS) $(LDLIBS) -o $@

SANDBOX_BIN := $(BIN_DIR)/sandbox$(EXE)

ifeq ($(IS_WINDOWS),1)
    BACKEND_SRC  := $(BACKEND_DIR)/sol_backend_win32.c
    BACKEND_LIBS := -lgdi32 -luser32 -lshell32
else
    BACKEND_SRC  :=
    BACKEND_LIBS :=
endif

.PHONY: build-sandbox

$(SANDBOX_BIN): $(STATIC_LIB) $(EX_DIR)/sandbox.c $(BACKEND_SRC)
ifeq ($(strip $(BACKEND_SRC)),)
	$(call LOG,INFO,No window backend configured for this OS yet.)
else
	$(Q)$(call MKDIR_P,$(BIN_DIR))
	$(call LOG,CC-APP,sandbox)
	$(Q)$(CC) $(CPPFLAGS) -I$(BACKEND_DIR) $(CFLAGS) \
		$(EX_DIR)/sandbox.c $(BACKEND_SRC) $(STATIC_LIB) \
		$(LDFLAGS) $(LDLIBS) $(BACKEND_LIBS) -o $(SANDBOX_BIN)
endif

build-sandbox: $(SANDBOX_BIN)

sandbox: $(SANDBOX_BIN)
ifneq ($(strip $(BACKEND_SRC)),)
	$(call LOG,RUN,sandbox)
	$(Q)$(call RUN_PATH,$(SANDBOX_BIN))
endif

VISUAL_BENCH_BIN := $(BIN_DIR)/visual_bench$(EXE)

.PHONY: visual-bench

$(VISUAL_BENCH_BIN): $(STATIC_LIB) $(EX_DIR)/visual_bench.c $(BACKEND_SRC)
ifeq ($(strip $(BACKEND_SRC)),)
	$(call LOG,INFO,No window backend configured for this OS yet.)
else
	$(Q)$(call MKDIR_P,$(BIN_DIR))
	$(call LOG,CC-APP,visual_bench)
	$(Q)$(CC) $(CPPFLAGS) -I$(BACKEND_DIR) $(CFLAGS) \
		$(EX_DIR)/visual_bench.c $(BACKEND_SRC) $(STATIC_LIB) \
		$(LDFLAGS) $(LDLIBS) $(BACKEND_LIBS) -o $(VISUAL_BENCH_BIN)
endif

visual-bench: $(VISUAL_BENCH_BIN)
ifneq ($(strip $(BACKEND_SRC)),)
	$(call LOG,RUN,visual_bench)
	$(Q)$(call RUN_PATH,$(VISUAL_BENCH_BIN))
endif

VISUAL_BENCH_GPU_BIN := $(BIN_DIR)/visual_bench_gpu$(EXE)
GPU_DIR := $(BACKEND_DIR)/gpu

.PHONY: build-visual-bench-gpu visual-bench-gpu

MEDIA_VIEWER_BIN := $(BIN_DIR)/media_viewer$(EXE)

.PHONY: build-media-viewer media-viewer

$(MEDIA_VIEWER_BIN): $(STATIC_LIB) $(EX_DIR)/media_viewer.c $(BACKEND_SRC)
ifeq ($(strip $(BACKEND_SRC)),)
	$(call LOG,INFO,No window backend configured for this OS yet.)
else
	$(Q)$(call MKDIR_P,$(BIN_DIR))
	$(call LOG,CC-APP,media_viewer)
	$(Q)$(CC) $(CPPFLAGS) -I$(BACKEND_DIR) $(CFLAGS) \
		$(EX_DIR)/media_viewer.c $(BACKEND_SRC) $(STATIC_LIB) \
		$(LDFLAGS) $(LDLIBS) $(BACKEND_LIBS) -o $(MEDIA_VIEWER_BIN)
endif

build-media-viewer: $(MEDIA_VIEWER_BIN)

media-viewer: $(MEDIA_VIEWER_BIN)
ifneq ($(strip $(BACKEND_SRC)),)
	$(call LOG,RUN,media_viewer)
	$(Q)$(call RUN_PATH,$(MEDIA_VIEWER_BIN)) $(ARGS)
endif

ifeq ($(IS_WINDOWS),1)
$(VISUAL_BENCH_GPU_BIN): $(STATIC_LIB) $(EX_DIR)/visual_bench.c $(BACKEND_SRC) \
		$(GPU_DIR)/sol_gpu.c $(GPU_DIR)/sol_gpu_d3d11.c $(GPU_DIR)/sol_gpu_wgl.c
	$(Q)$(call MKDIR_P,$(BIN_DIR))
	$(call LOG,CC-GPU,visual_bench_gpu (D3D11 + WGL))
	$(Q)$(CC) $(CPPFLAGS) -I$(BACKEND_DIR) $(CFLAGS) -DSOL_USE_GPU \
		$(EX_DIR)/visual_bench.c $(BACKEND_SRC) $(GPU_DIR)/sol_gpu.c \
		$(GPU_DIR)/sol_gpu_d3d11.c $(GPU_DIR)/sol_gpu_wgl.c \
		$(STATIC_LIB) $(LDFLAGS) $(LDLIBS) $(BACKEND_LIBS) -ld3d11 -ldxgi -lopengl32 \
		-o $(VISUAL_BENCH_GPU_BIN)
else ifeq ($(IS_LINUX),1)
$(VISUAL_BENCH_GPU_BIN): $(STATIC_LIB) $(EX_DIR)/visual_bench.c \
		$(BACKEND_DIR)/linux/sol_backend_x11.c $(GPU_DIR)/sol_gpu.c \
		$(GPU_DIR)/sol_gpu_glx.c $(GPU_DIR)/sol_gpu_gl.c
	$(Q)$(call MKDIR_P,$(BIN_DIR))
	$(call LOG,CC-GPU,visual_bench_gpu (X11 + GLX))
	$(Q)$(CC) $(CPPFLAGS) -I$(BACKEND_DIR) $(CFLAGS) -DSOL_USE_GPU \
		$(EX_DIR)/visual_bench.c $(BACKEND_DIR)/linux/sol_backend_x11.c \
		$(GPU_DIR)/sol_gpu.c $(GPU_DIR)/sol_gpu_glx.c $(GPU_DIR)/sol_gpu_gl.c \
		$(STATIC_LIB) $(LDFLAGS) $(LDLIBS) -lX11 -lXext -lGL -o $(VISUAL_BENCH_GPU_BIN)
else ifeq ($(IS_MACOS),1)
$(VISUAL_BENCH_GPU_BIN): $(STATIC_LIB) $(EX_DIR)/visual_bench.c \
		$(BACKEND_DIR)/macos/sol_backend_cocoa.m $(GPU_DIR)/sol_gpu.c $(GPU_DIR)/sol_gpu_metal.m
	$(Q)$(call MKDIR_P,$(BIN_DIR))
	$(Q)$(call MKDIR_P,$(BUILD_ROOT)/gpu_mac)
	$(call LOG,CC-GPU,visual_bench_gpu (Cocoa + Metal))
	$(Q)$(CC) $(CPPFLAGS) -I$(BACKEND_DIR) $(CFLAGS) -DSOL_USE_GPU -c $(EX_DIR)/visual_bench.c \
		-o $(BUILD_ROOT)/gpu_mac/vb.o
	$(Q)$(CC) $(CPPFLAGS) -I$(BACKEND_DIR) $(CFLAGS) -DSOL_USE_GPU -c $(GPU_DIR)/sol_gpu.c \
		-o $(BUILD_ROOT)/gpu_mac/sol_gpu.o
	$(Q)$(CC) -Wall -Wextra -Werror -O2 -I$(INC_DIR) -I$(BACKEND_DIR) \
		-c $(BACKEND_DIR)/macos/sol_backend_cocoa.m -o $(BUILD_ROOT)/gpu_mac/cocoa.o
	$(Q)$(CC) -Wall -Wextra -Werror -O2 -I$(INC_DIR) -I$(BACKEND_DIR) \
		-c $(GPU_DIR)/sol_gpu_metal.m -o $(BUILD_ROOT)/gpu_mac/metal.o
	$(Q)$(CC) $(BUILD_ROOT)/gpu_mac/vb.o $(BUILD_ROOT)/gpu_mac/sol_gpu.o \
		$(BUILD_ROOT)/gpu_mac/cocoa.o $(BUILD_ROOT)/gpu_mac/metal.o $(STATIC_LIB) \
		$(LDFLAGS) $(LDLIBS) -framework Cocoa -framework Metal -framework QuartzCore \
		-o $(VISUAL_BENCH_GPU_BIN)
endif

build-visual-bench-gpu: $(VISUAL_BENCH_GPU_BIN)

visual-bench-gpu: build-visual-bench-gpu
	$(call LOG,RUN-GPU,visual_bench_gpu)
	$(Q)$(call RUN_PATH,$(VISUAL_BENCH_GPU_BIN))

ifeq ($(IS_LINUX),1)
OPENGL_TEST_BIN := $(TEST_BIN_DIR)/gpu_opengl
OPENGL_RENDERER := $(GPU_DIR)/sol_gpu_gl.c $(GPU_DIR)/sol_gpu_gl.h $(GPU_DIR)/sol_gpu_gl_shaders.h

.PHONY: test-opengl

$(OPENGL_TEST_BIN): $(TEST_DIR)/gpu/test_opengl.c $(OPENGL_RENDERER) $(STATIC_LIB)
	$(Q)$(call MKDIR_P,$(TEST_BIN_DIR))
	$(call LOG,CC-TEST,$<)
	$(Q)$(CC) $(CPPFLAGS) -I$(GPU_DIR) $(CFLAGS) $< $(GPU_DIR)/sol_gpu_gl.c $(STATIC_LIB) \
		$(LDFLAGS) $(LDLIBS) -lEGL -lGL -o $@

test-opengl: $(OPENGL_TEST_BIN)
	$(call LOG,RUN-GPU,$<)
	$(Q)LIBGL_ALWAYS_SOFTWARE=1 MESA_GL_VERSION_OVERRIDE=3.3 MESA_GLSL_VERSION_OVERRIDE=330 $<
endif

# ------------------------------------------------------------------------------
# 10. Code Quality, Formatting & Static Analysis
# ------------------------------------------------------------------------------
format:
ifeq ($(strip $(ALL_FMT_FILES)),)
	$(call LOG,INFO,No C/H files found to format.)
else
	$(call LOG,FORMAT,Formatting all C/H sources...)
	$(Q)$(CLANG_FORMAT) -i $(ALL_FMT_FILES)
endif

format-check:
ifeq ($(strip $(ALL_FMT_FILES)),)
	$(call LOG,INFO,No C/H files found to check.)
else
	$(call LOG,FMT-CHK,Verifying .clang-format compliance...)
	$(Q)$(CLANG_FORMAT) --dry-run --Werror $(ALL_FMT_FILES)
endif

lint:
	$(call LOG,LINT,Running cppcheck static analysis...)
	$(Q)$(CPPCHECK) --enable=warning,style,performance,portability \
		--std=c99 --error-exitcode=1 --inline-suppr \
		--suppress=variableScope \
		--suppress=constParameterCallback \
		-USOL_MALLOC -USOL_REALLOC -USOL_FREE \
		-USOL_MEMCPY -USOL_MEMSET -USOL_MEMMOVE -USOL_MEMCMP \
		-I$(INC_DIR) -I$(SRC_DIR) $(SRC_DIR) $(TOOLS_DIR)

# ------------------------------------------------------------------------------
# 11. Install / Uninstall & Cleanup
# ------------------------------------------------------------------------------
install: $(STATIC_LIB) $(DIST_HEADER)
	$(Q)$(call MKDIR_P,$(DESTDIR)$(PREFIX)/include)
	$(Q)$(call MKDIR_P,$(DESTDIR)$(PREFIX)/lib)
	$(call LOG,INSTALL,$(DESTDIR)$(PREFIX))
	$(Q)$(call CP_F,$(DIST_HEADER),$(DESTDIR)$(PREFIX)/include/$(HEADER_NAME))
	$(Q)$(call CP_F,$(STATIC_LIB),$(DESTDIR)$(PREFIX)/lib/lib$(PROJECT).a)

uninstall:
	$(call LOG,UNINSTALL,$(DESTDIR)$(PREFIX))
	$(Q)$(call RM_F,$(DESTDIR)$(PREFIX)/include/$(HEADER_NAME))
	$(Q)$(call RM_F,$(DESTDIR)$(PREFIX)/lib/lib$(PROJECT).a)

clean:
	$(call LOG,CLEAN,$(BUILD_ROOT)/)
	$(Q)$(call RM_RF,$(BUILD_ROOT))

distclean: clean
	$(call LOG,DISTCLEAN,$(DIST_HEADER))
	$(Q)$(call RM_F,$(DIST_HEADER))

# ------------------------------------------------------------------------------
# 12. Diagnostics & Help
# ------------------------------------------------------------------------------
info:
	@echo ============================================================
	@echo  Project        : $(PROJECT) v$(VERSION)
	@echo  OS / Shell     : Win=$(IS_WINDOWS) Linux=$(IS_LINUX) Mac=$(IS_MACOS) CMD=$(IS_CMD)
	@echo  Toolchain      : CC=$(CC) AR=$(AR) CROSS=$(CROSS_COMPILE)
	@echo  Mode / Strict  : MODE=$(MODE) STRICT=$(STRICT) V=$(V)
	@echo  CFLAGS         : $(CFLAGS)
	@echo  CPPFLAGS       : $(CPPFLAGS)
	@echo  LDFLAGS        : $(LDFLAGS)
	@echo  Sources        : $(words $(SRC_FILES)) file(s) in $(SRC_DIR)/
	@echo  Tests          : $(words $(TEST_SRCS)) file(s) in $(TEST_DIR)/
	@echo ============================================================

help:
	@echo SolsticeSFG Build System Targets:
	@echo   make [all]             - Build static lib + amalgamated single-header
	@echo   make static            - Build static library ($(STATIC_LIB))
	@echo   make shared            - Build shared library ($(SHARED_LIB))
	@echo   make amalgamate        - Build tool and generate $(DIST_HEADER)
	@echo   make test              - Run modular AND amalgamated test suites
	@echo   make test-modular      - Run tests linked against $(STATIC_LIB)
	@echo   make test-amalgamated  - Run tests against $(DIST_HEADER) only
	@echo   make test-san          - Run all tests with ASan + UBSan
	@echo   make test-no-stdio     - Run all tests with SOL_NO_STDIO
	@echo   make test-freestanding - Verify zero-libc compilation (-ffreestanding)
	@echo   make fuzz-smoke        - Build and run standalone fuzz smoke targets
	@echo   make valgrind          - Run modular tests under Valgrind (Unix)
	@echo   make examples          - Build programs in $(EX_DIR)/
	@echo   make bench             - Build and run benchmarks in release mode
	@echo   make build-visual-bench-gpu - Build the GPU benchmark
	@echo   make visual-bench-gpu  - Run the D3D11 or OpenGL benchmark
	@echo   make test-opengl      - Run headless OpenGL tests on Linux with Mesa EGL
	@echo   make format            - Format code using .clang-format
	@echo   make format-check      - Verify formatting (CI check)
	@echo   make lint              - Run cppcheck static analysis
	@echo   make install           - Install header and static lib to PREFIX
	@echo   make clean             - Remove $(BUILD_ROOT)/ directory
	@echo   make distclean         - Remove $(BUILD_ROOT)/ and generated $(DIST_HEADER)
	@echo   make info              - Print detected environment and active flags
	@echo.
	@echo Variables:
	@echo   MODE=debug / release / sanitize / freestanding (default: debug)
	@echo   CC=gcc / clang / ...                           (default: gcc)
	@echo   CROSS_COMPILE=x86_64-w64-mingw32-              (optional prefix)
	@echo   STRICT=1 / 0                                   (extra warnings, default: 1)
	@echo   V=0 / 1                                        (verbose commands, default: 0)

# ------------------------------------------------------------------------------
# 13. Platform Backends Build & Verification Targets
# ------------------------------------------------------------------------------
WAYLAND_PROTO_DIR := $(BUILD_ROOT)/wayland
WAYLAND_PROTO_H   := $(WAYLAND_PROTO_DIR)/xdg-shell-client-protocol.h
WAYLAND_PROTO_C   := $(WAYLAND_PROTO_DIR)/xdg-shell-client-protocol.c

.PHONY: check-rawfb check-backends-linux check-backends-freebsd check-backends-macos \
        sandbox-x11 sandbox-wayland sandbox-drm sandbox-fbdev sandbox-macos

check-rawfb:
	$(Q)$(call MKDIR_P,$(BUILD_ROOT)/backends)
	$(call LOG,CC-FS,$(BACKEND_DIR)/sol_backend_fb_raw.c)
	$(Q)$(CC) -std=c99 $(WARN_FLAGS) -O2 -ffreestanding -nostdlib -DSOL_FREESTANDING \
		-I$(INC_DIR) -I$(BACKEND_DIR) -c $(BACKEND_DIR)/sol_backend_fb_raw.c \
		-o $(BUILD_ROOT)/backends/sol_backend_fb_raw.o
	$(call LOG,PASS,Raw freestanding framebuffer backend compiled cleanly!)

$(WAYLAND_PROTO_H):
	$(Q)$(call MKDIR_P,$(WAYLAND_PROTO_DIR))
	$(call LOG,WL-SCAN,xdg-shell-client-protocol.h)
	$(Q)wayland-scanner client-header \
		/usr/share/wayland-protocols/stable/xdg-shell/xdg-shell.xml $@

$(WAYLAND_PROTO_C):
	$(Q)$(call MKDIR_P,$(WAYLAND_PROTO_DIR))
	$(call LOG,WL-SCAN,xdg-shell-client-protocol.c)
	$(Q)wayland-scanner private-code \
		/usr/share/wayland-protocols/stable/xdg-shell/xdg-shell.xml $@

check-backends-linux: $(STATIC_LIB) $(WAYLAND_PROTO_H) $(WAYLAND_PROTO_C) check-rawfb
	$(Q)$(call MKDIR_P,$(BUILD_ROOT)/backends)
	$(call LOG,CC-BE,sol_backend_fbdev.c)
	$(Q)$(CC) $(CSTD) $(WARN_FLAGS) -O2 -I$(INC_DIR) -I$(BACKEND_DIR) \
		-c $(BACKEND_DIR)/linux/sol_backend_fbdev.c -o $(BUILD_ROOT)/backends/fbdev.o
	$(call LOG,CC-BE,sol_backend_drm.c)
	$(Q)$(CC) $(CSTD) $(WARN_FLAGS) -O2 -I$(INC_DIR) -I$(BACKEND_DIR) -I/usr/include/libdrm \
		-c $(BACKEND_DIR)/linux/sol_backend_drm.c -o $(BUILD_ROOT)/backends/drm.o
	$(call LOG,CC-BE,sol_backend_x11.c)
	$(Q)$(CC) $(CSTD) $(WARN_FLAGS) -O2 -I$(INC_DIR) -I$(BACKEND_DIR) \
		-c $(BACKEND_DIR)/linux/sol_backend_x11.c -o $(BUILD_ROOT)/backends/x11.o
	$(call LOG,CC-BE,sol_backend_wayland.c)
	$(Q)$(CC) $(CSTD) $(WARN_FLAGS) -O2 -I$(INC_DIR) -I$(BACKEND_DIR) -I$(WAYLAND_PROTO_DIR) \
		-c $(BACKEND_DIR)/linux/sol_backend_wayland.c -o $(BUILD_ROOT)/backends/wayland.o
	$(Q)$(CC) $(CSTD) -O2 -I$(WAYLAND_PROTO_DIR) -c $(WAYLAND_PROTO_C) \
		-o $(BUILD_ROOT)/backends/xdg_proto.o
	$(call LOG,LD-BE,sandbox_x11 + sandbox_drm + sandbox_wayland)
	$(Q)$(CC) $(CSTD) $(WARN_FLAGS) -O2 -I$(INC_DIR) -I$(BACKEND_DIR) -c $(EX_DIR)/sandbox.c \
		-o $(BUILD_ROOT)/backends/sandbox.o
	$(Q)$(CC) $(BUILD_ROOT)/backends/sandbox.o $(BUILD_ROOT)/backends/x11.o $(STATIC_LIB) \
		-lX11 -lXext -lm -o $(BUILD_ROOT)/backends/sandbox_x11
	$(Q)$(CC) $(BUILD_ROOT)/backends/sandbox.o $(BUILD_ROOT)/backends/drm.o $(STATIC_LIB) \
		-ldrm -lm -o $(BUILD_ROOT)/backends/sandbox_drm
	$(Q)$(CC) $(BUILD_ROOT)/backends/sandbox.o $(BUILD_ROOT)/backends/wayland.o \
		$(BUILD_ROOT)/backends/xdg_proto.o $(STATIC_LIB) -lwayland-client -lm \
		-o $(BUILD_ROOT)/backends/sandbox_wayland
	$(call LOG,PASS,All Linux backends built and linked with zero warnings!)

check-backends-freebsd: $(STATIC_LIB)
	$(Q)$(call MKDIR_P,$(BUILD_ROOT)/backends)
	$(call LOG,CC-BE,FreeBSD X11 + DRM)
	$(Q)$(CC) $(CSTD) $(WARN_FLAGS) -O2 -I$(INC_DIR) -I$(BACKEND_DIR) -I/usr/local/include \
		-c $(BACKEND_DIR)/linux/sol_backend_x11.c -o $(BUILD_ROOT)/backends/x11.o
	$(Q)$(CC) $(CSTD) $(WARN_FLAGS) -O2 -I$(INC_DIR) -I$(BACKEND_DIR) \
		-I/usr/local/include -I/usr/local/include/libdrm \
		-c $(BACKEND_DIR)/linux/sol_backend_drm.c -o $(BUILD_ROOT)/backends/drm.o

check-backends-macos: $(STATIC_LIB)
	$(Q)$(call MKDIR_P,$(BUILD_ROOT)/backends)
	$(call LOG,CC-OBJC,sol_backend_cocoa.m (Cocoa + Metal))
	$(Q)$(CC) -Wall -Wextra -Werror -O2 -I$(INC_DIR) -I$(BACKEND_DIR) \
		-c $(BACKEND_DIR)/macos/sol_backend_cocoa.m -o $(BUILD_ROOT)/backends/cocoa.o
	$(Q)$(CC) $(CSTD) $(WARN_FLAGS) -O2 -I$(INC_DIR) -I$(BACKEND_DIR) -c $(EX_DIR)/sandbox.c \
		-o $(BUILD_ROOT)/backends/sandbox.o
	$(Q)$(CC) $(BUILD_ROOT)/backends/sandbox.o $(BUILD_ROOT)/backends/cocoa.o $(STATIC_LIB) \
		-framework Cocoa -framework Metal -framework QuartzCore -lm \
		-o $(BUILD_ROOT)/backends/sandbox_macos

sandbox-x11: $(STATIC_LIB)
	$(Q)$(call MKDIR_P,$(BIN_DIR))
	$(Q)$(CC) $(CSTD) $(WARN_FLAGS) -O2 -I$(INC_DIR) -I$(BACKEND_DIR) \
		$(EX_DIR)/sandbox.c $(BACKEND_DIR)/linux/sol_backend_x11.c $(STATIC_LIB) \
		-lX11 -lXext -lm -o $(BIN_DIR)/sandbox_x11
	$(Q)$(BIN_DIR)/sandbox_x11

sandbox-drm: $(STATIC_LIB)
	$(Q)$(call MKDIR_P,$(BIN_DIR))
	$(Q)$(CC) $(CSTD) $(WARN_FLAGS) -O2 -I$(INC_DIR) -I$(BACKEND_DIR) -I/usr/include/libdrm \
		$(EX_DIR)/sandbox.c $(BACKEND_DIR)/linux/sol_backend_drm.c $(STATIC_LIB) \
		-ldrm -lm -o $(BIN_DIR)/sandbox_drm
	$(Q)$(BIN_DIR)/sandbox_drm

sandbox-wayland: $(STATIC_LIB) $(WAYLAND_PROTO_H) $(WAYLAND_PROTO_C)
	$(Q)$(call MKDIR_P,$(BIN_DIR))
	$(Q)$(CC) $(CSTD) $(WARN_FLAGS) -O2 -I$(INC_DIR) -I$(BACKEND_DIR) -I$(WAYLAND_PROTO_DIR) \
		$(EX_DIR)/sandbox.c $(BACKEND_DIR)/linux/sol_backend_wayland.c $(WAYLAND_PROTO_C) \
		$(STATIC_LIB) -lwayland-client -lm -o $(BIN_DIR)/sandbox_wayland
	$(Q)$(BIN_DIR)/sandbox_wayland

sandbox-fbdev: $(STATIC_LIB)
	$(Q)$(call MKDIR_P,$(BIN_DIR))
	$(Q)$(CC) $(CSTD) $(WARN_FLAGS) -O2 -I$(INC_DIR) -I$(BACKEND_DIR) \
		$(EX_DIR)/sandbox.c $(BACKEND_DIR)/linux/sol_backend_fbdev.c $(STATIC_LIB) \
		-lm -o $(BIN_DIR)/sandbox_fbdev
	$(Q)$(BIN_DIR)/sandbox_fbdev

ANDROID_NDK   ?=
ANDROID_API   ?= 24
ANDROID_ARCH  ?= aarch64-linux-android

.PHONY: check-backends-android

check-backends-android: $(STATIC_LIB)
	$(Q)$(call MKDIR_P,$(BUILD_ROOT)/android)
	$(call LOG,CC-ANDR,sol_backend_android.c + sol_gpu_egl.c + sol_gpu_gl.c (GLES 3.0))
	$(Q)$(ANDROID_NDK)/toolchains/llvm/prebuilt/linux-x86_64/bin/$(ANDROID_ARCH)$(ANDROID_API)-clang \
		$(CSTD) $(WARN_FLAGS) -O2 -fPIC -DSOL_USE_GLES3 -I$(INC_DIR) -I$(BACKEND_DIR) -I$(GPU_DIR) \
		-isystem $(ANDROID_NDK)/sources/android/native_app_glue \
		-c $(BACKEND_DIR)/android/sol_backend_android.c -o $(BUILD_ROOT)/android/android.o
	$(Q)$(ANDROID_NDK)/toolchains/llvm/prebuilt/linux-x86_64/bin/$(ANDROID_ARCH)$(ANDROID_API)-clang \
		$(CSTD) $(WARN_FLAGS) -O2 -fPIC -DSOL_USE_GLES3 -I$(INC_DIR) -I$(BACKEND_DIR) -I$(GPU_DIR) \
		-c $(GPU_DIR)/sol_gpu.c -o $(BUILD_ROOT)/android/sol_gpu.o
	$(Q)$(ANDROID_NDK)/toolchains/llvm/prebuilt/linux-x86_64/bin/$(ANDROID_ARCH)$(ANDROID_API)-clang \
		$(CSTD) $(WARN_FLAGS) -O2 -fPIC -DSOL_USE_GLES3 -I$(INC_DIR) -I$(BACKEND_DIR) -I$(GPU_DIR) \
		-c $(GPU_DIR)/sol_gpu_gl.c -o $(BUILD_ROOT)/android/sol_gpu_gl.o
	$(Q)$(ANDROID_NDK)/toolchains/llvm/prebuilt/linux-x86_64/bin/$(ANDROID_ARCH)$(ANDROID_API)-clang \
		$(CSTD) $(WARN_FLAGS) -O2 -fPIC -DSOL_USE_GLES3 -I$(INC_DIR) -I$(BACKEND_DIR) -I$(GPU_DIR) \
		-c $(GPU_DIR)/sol_gpu_egl.c -o $(BUILD_ROOT)/android/sol_gpu_egl.o
	$(call LOG,LD-ANDR,libsolsticesfg_android.so)
	$(Q)$(ANDROID_NDK)/toolchains/llvm/prebuilt/linux-x86_64/bin/$(ANDROID_ARCH)$(ANDROID_API)-clang \
		-shared -Wl,--no-undefined $(BUILD_ROOT)/android/android.o \
		$(BUILD_ROOT)/android/sol_gpu.o $(BUILD_ROOT)/android/sol_gpu_gl.o \
		$(BUILD_ROOT)/android/sol_gpu_egl.o $(STATIC_LIB) \
		-landroid -lEGL -lGLESv3 -llog -lm -o $(BUILD_ROOT)/android/libsolsticesfg_android.so
	$(call LOG,PASS,Android NDK backend + EGL + GLES 3.0 built and linked!)

# Include auto-generated header dependency files
-include $(LIB_DEPS)
