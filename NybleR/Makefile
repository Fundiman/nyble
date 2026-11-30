# NybleR build driver.
#
# Renderer dependencies are built locally from source submodules. No system
# Mesa, Tint, or Lexbor is consumed.

SHELL := /bin/sh

ifeq ($(OS),Windows_NT)
PYTHON ?= python
TINT_GCLIENT = cmd.exe /c "set DEPOT_TOOLS_UPDATE=0&& set PATH=$(DEPOT_TOOLS);%PATH%&& $(PYTHON) $(DEPOT_TOOLS)/gclient.py sync --nohooks --ignore-dep-type=cipd"
else
PYTHON ?= python3
TINT_GCLIENT = DEPOT_TOOLS_UPDATE=0 PATH="$(DEPOT_TOOLS):$$PATH" $(PYTHON) $(DEPOT_TOOLS)/gclient.py sync --nohooks --ignore-dep-type=cipd
endif

NYBLER_MESON ?= $(PYTHON) $(CURDIR)/tools/meson_clock.py

# Keep this in a variable: commas inside $(if ...) would be parsed as argument
# separators. Meson looks for versioned python3.X shims on Windows.
ifeq ($(OS),Windows_NT)
PY_WRAPPERS = $(PYTHON) -c "import os,sys; d=r'$(PREFIX)/bin'; v='python%d.%d.bat' % (sys.version_info[0], sys.version_info[1]); data='@' + sys.executable + ' %*\n'; open(os.path.join(d, 'python3.bat'), 'w').write(data); open(os.path.join(d, v), 'w').write(data)"
else
PY_WRAPPERS =
endif

BUILD ?= build
BUILD_TYPE ?= Release
PREFIX ?= $(CURDIR)/$(BUILD)/local

CMAKE ?= cmake
MESON ?= meson
NINJA ?= ninja
CMAKE_GENERATOR ?= Ninja
NYBLER_JOBS ?= 2

# Zig-MinGW keeps the renderer and its static dependencies on the same GNU ABI
# as the main Nyble browser host on Windows. Wrappers exist because CMake does
# not accept a compiler driver plus arguments in CMAKE_<LANG>_COMPILER.
USE_ZIG ?= 0
ZIG ?= zig
NYBLE_ZIG_WRAPPERS ?= $(abspath $(CURDIR)/../tools/zig)
ifeq ($(USE_ZIG),1)
export ZIG
export NYBLE_ZIG_TARGET
endif
ifeq ($(USE_ZIG),1)
ifeq ($(OS),Windows_NT)
NYBLER_CC ?= $(NYBLE_ZIG_WRAPPERS)/zig-cc.cmd
NYBLER_CXX ?= $(NYBLE_ZIG_WRAPPERS)/zig-cxx.cmd
else
NYBLER_CC ?= $(NYBLE_ZIG_WRAPPERS)/zig-cc
NYBLER_CXX ?= $(NYBLE_ZIG_WRAPPERS)/zig-cxx
endif
else
NYBLER_CC ?= clang
NYBLER_CXX ?= clang++
endif
# Zig/MinGW CMake emits GNU-style archive names even on Windows; the
# clang/MSVC path uses bare names with a .lib suffix.
ifeq ($(OS),Windows_NT)
ifeq ($(USE_ZIG),1)
NYBLER_LIB_PREFIX ?= lib
NYBLER_LIB_EXT ?= a
else
NYBLER_LIB_PREFIX ?=
NYBLER_LIB_EXT ?= lib
endif
endif

ifneq ($(OS),Windows_NT)
UNAME_S ?= $(shell uname -s)
# Apple ld has no GNU --start-group/--end-group. Keep the static-library
# grouping on ELF platforms while allowing the full Makefile flow to parse on
# macOS (the focused Metal CI job links its own harness).
ifeq ($(UNAME_S),Darwin)
NYBLER_LINK_GROUP_START ?=
NYBLER_LINK_GROUP_END ?=
else
NYBLER_LINK_GROUP_START ?= -Wl,--start-group
NYBLER_LINK_GROUP_END ?= -Wl,--end-group
endif
endif
# Mesa's generated api_trace.c makes clang 22 exhaust the Windows paging file
# even at -O0. MinGW GCC handles that file, so use it for the local Mesa build.
MESA_CC ?= $(if $(filter Windows_NT,$(OS)),gcc,$(NYBLER_CC))
MESA_CXX ?= $(if $(filter Windows_NT,$(OS)),g++,$(NYBLER_CXX))
NYBLER_TMP := $(CURDIR)/$(BUILD)/tmp
ifeq ($(OS),Windows_NT)
POWERSHELL ?= C:/Windows/System32/WindowsPowerShell/v1.0/powershell.exe
endif

ifeq ($(OS),Windows_NT)
NYBLER_TARGET ?= x86_64-w64-mingw32
NYBLER_MINGW_BIN ?= C:/ProgramData/mingw64/mingw64/bin
NYBLER_MINGW_LIB ?= C:/ProgramData/mingw64/mingw64/lib
ifeq ($(USE_ZIG),1)
NYBLER_TARGET_FLAGS ?=
else
NYBLER_TARGET_FLAGS ?= --target=$(NYBLER_TARGET) -L$(NYBLER_MINGW_LIB) -fuse-ld=bfd
endif
NYBLER_PATH_ENV = PATH="$(NYBLER_MINGW_BIN):$(PREFIX)/bin:$$PATH"
ifeq ($(USE_ZIG),1)
GLSLANG_CC ?= $(NYBLER_CC)
GLSLANG_CXX ?= $(NYBLER_CXX)
# Zig's MinGW sysroot has Win10 SDK version macros but not the WinRT headers
# Abseil's cctz tries to include. Lower NTDDI_VERSION so cctz takes its portable
# time-zone path; clang already predefines _WIN32_WINNT, so do not redefine it.
# Tint's Windows temp-file code also names MSVC CRT constants that live in
# share.h/sys/stat.h, which it does not include; define the ABI-safe values.
TINT_CXX_FLAGS ?= -DNTDDI_VERSION=0x06030000 -D_SH_DENYNO=0x40 -D_S_IREAD=0x0100 -D_S_IWRITE=0x0080
else
GLSLANG_CC ?= gcc
GLSLANG_CXX ?= g++
TINT_CXX_FLAGS ?=
endif
MESA_TARGET_FLAGS ?= $(if $(filter Windows_NT,$(OS)),-L$(NYBLER_MINGW_LIB) -fuse-ld=bfd,)
MESON_ENV = CC="$(MESA_CC)" CXX="$(MESA_CXX)" \
	CFLAGS="$(MESA_TARGET_FLAGS)" CXXFLAGS="$(MESA_TARGET_FLAGS)" \
	$(NYBLER_PATH_ENV)
else
NYBLER_TARGET_FLAGS ?=
NYBLER_PATH_ENV = PATH="$(PREFIX)/bin:$$PATH" \
	LD_LIBRARY_PATH="$(PREFIX)/lib:$$LD_LIBRARY_PATH" \
	DYLD_LIBRARY_PATH="$(PREFIX)/lib:$$DYLD_LIBRARY_PATH"
GLSLANG_CC ?= $(NYBLER_CC)
GLSLANG_CXX ?= $(NYBLER_CXX)
MESON_ENV = $(NYBLER_PATH_ENV)
endif

# Apple builds compile the real Metal backend as Objective-C++.
NYBLER_OBJCXX_ARG ?= $(if $(filter Windows_NT,$(OS)),,-DCMAKE_OBJCXX_COMPILER=$(NYBLER_CXX))

ROOT := $(abspath ..)
LEXBOR_SRC := $(ROOT)/third_party/lexbor
TINT_SRC := $(ROOT)/third_party/tint
GLFW_SRC := $(ROOT)/third_party/glfw
MESA_SRC := $(ROOT)/third_party/mesa
GLSLANG_SRC := $(TINT_SRC)/third_party/vulkan-deps/glslang/src
TREX_SRC := $(ROOT)/third_party/trex
FREETYPE_SRC := $(ROOT)/third_party/freetype
HARFBUZZ_SRC := $(ROOT)/third_party/harfbuzz
STB_SRC := $(ROOT)/third_party/stb

LEXBOR_BUILD := $(CURDIR)/$(BUILD)/lexbor
TINT_BUILD := $(CURDIR)/$(BUILD)/tint
TINT_ABSL_BUILD := $(TINT_BUILD)/third_party/abseil
GLFW_BUILD := $(CURDIR)/$(BUILD)/glfw
MESA_BUILD := $(CURDIR)/$(BUILD)/mesa
GLSLANG_BUILD := $(CURDIR)/$(BUILD)/glslang
TREX_BUILD := $(CURDIR)/$(BUILD)/trex
ifeq ($(OS),Windows_NT)
GLSLANG_VALIDATOR := $(GLSLANG_BUILD)/StandAlone/glslangValidator.exe
ifeq ($(USE_ZIG),1)
SPIRV_TOOLS_LIB := libSPIRV-Tools.a
SPIRV_TOOLS_OPT_LIB := libSPIRV-Tools-opt.a
else
SPIRV_TOOLS_LIB := SPIRV-Tools.lib
SPIRV_TOOLS_OPT_LIB := SPIRV-Tools-opt.lib
endif
else
GLSLANG_VALIDATOR := $(GLSLANG_BUILD)/StandAlone/glslangValidator
SPIRV_TOOLS_LIB := libSPIRV-Tools.a
SPIRV_TOOLS_OPT_LIB := libSPIRV-Tools-opt.a
endif
NYBLER_BUILD := $(CURDIR)/$(BUILD)/nybler
DEPOT_TOOLS ?= $(CURDIR)/$(BUILD)/depot_tools
STAMP_DIR := $(CURDIR)/$(BUILD)/stamps

LEXBOR_STAMP := $(STAMP_DIR)/lexbor.stamp
TINT_STAMP := $(STAMP_DIR)/tint.stamp
GLFW_STAMP := $(STAMP_DIR)/glfw.stamp
GLSLANG_STAMP := $(STAMP_DIR)/glslang.stamp
WINFLEXBISON_STAMP := $(STAMP_DIR)/winflexbison.stamp
MESA_STAMP := $(STAMP_DIR)/mesa.stamp
TREX_STAMP := $(STAMP_DIR)/trex.stamp
NYBLER_STAMP := $(STAMP_DIR)/nybler.stamp
NYBLER_SOURCES := $(wildcard $(CURDIR)/src/*.c $(CURDIR)/src/*.cpp \
	$(CURDIR)/src/*.mm $(CURDIR)/src/*.h $(CURDIR)/include/nybler/*.h \
	$(CURDIR)/include/nybler/*.hpp $(CURDIR)/cmake/*.in \
	$(CURDIR)/CMakeLists.txt)

WINFLEXBISON_VERSION ?= 2.5.25
WINFLEXBISON_URL ?= https://github.com/lexxmark/winflexbison/releases/download/v$(WINFLEXBISON_VERSION)/win_flex_bison-$(WINFLEXBISON_VERSION).zip

# Meson's release preset overwrites -Doptimization with -O3 even when the
# option is passed on the command line. Use the plain preset so MESA_ARGS can
# actually choose the optimization level for this local software build.
MESA_BUILDTYPE ?= plain
MESA_ARGS ?= -Dllvm=disabled -Dgallium-drivers=softpipe -Dvulkan-drivers=[] -Degl=enabled -Dgles1=disabled -Dgles2=enabled -Doptimization=0

DOM_SMOKE_BIN := $(CURDIR)/$(BUILD)/dom-smoke$(if $(filter Windows_NT,$(OS)),.exe,)
LAYOUT_SMOKE_BIN := $(CURDIR)/$(BUILD)/layout-smoke$(if $(filter Windows_NT,$(OS)),.exe,)
SHADER_SMOKE_BIN := $(CURDIR)/$(BUILD)/shader-smoke$(if $(filter Windows_NT,$(OS)),.exe,)
SHADER_RELOAD_SMOKE_BIN := $(CURDIR)/$(BUILD)/shader-reload-smoke$(if $(filter Windows_NT,$(OS)),.exe,)
DEBUG_OVERLAY_SMOKE_BIN := $(CURDIR)/$(BUILD)/debug-overlay-smoke$(if $(filter Windows_NT,$(OS)),.exe,)
FRAME_CAPTURE_SMOKE_BIN := $(CURDIR)/$(BUILD)/frame-capture-smoke$(if $(filter Windows_NT,$(OS)),.exe,)
VERSION_SMOKE_BIN := $(CURDIR)/$(BUILD)/version-smoke$(if $(filter Windows_NT,$(OS)),.exe,)
BIND_GROUP_SMOKE_BIN := $(CURDIR)/$(BUILD)/bind-group-smoke$(if $(filter Windows_NT,$(OS)),.exe,)
RESOURCES_SMOKE_BIN := $(CURDIR)/$(BUILD)/resources-smoke$(if $(filter Windows_NT,$(OS)),.exe,)
COMPUTE_SMOKE_BIN := $(CURDIR)/$(BUILD)/compute-smoke$(if $(filter Windows_NT,$(OS)),.exe,)
COMPUTE_RED_SMOKE_BIN := $(CURDIR)/$(BUILD)/compute-red-smoke$(if $(filter Windows_NT,$(OS)),.exe,)
VERTEX_ARENA_SMOKE_BIN := $(CURDIR)/$(BUILD)/vertex-arena-smoke$(if $(filter Windows_NT,$(OS)),.exe,)
MESA_SMOKE_BIN := $(CURDIR)/$(BUILD)/mesa-smoke$(if $(filter Windows_NT,$(OS)),.exe,)
PRESENT_SMOKE_BIN := $(CURDIR)/$(BUILD)/present-smoke$(if $(filter Windows_NT,$(OS)),.exe,)
TIMESTAMP_SMOKE_BIN := $(CURDIR)/$(BUILD)/timestamp-smoke$(if $(filter Windows_NT,$(OS)),.exe,)
FRAME_LOOP_SMOKE_BIN := $(CURDIR)/$(BUILD)/frame-loop-smoke$(if $(filter Windows_NT,$(OS)),.exe,)
PAINT_SMOKE_BIN := $(CURDIR)/$(BUILD)/paint-smoke$(if $(filter Windows_NT,$(OS)),.exe,)
TEXT_SMOKE_BIN := $(CURDIR)/$(BUILD)/text-smoke$(if $(filter Windows_NT,$(OS)),.exe,)
CPP_API_SMOKE_BIN := $(CURDIR)/$(BUILD)/cpp-api-smoke$(if $(filter Windows_NT,$(OS)),.exe,)
OFFSCREEN_EXAMPLE_BIN := $(CURDIR)/$(BUILD)/offscreen-clear-example$(if $(filter Windows_NT,$(OS)),.exe,)
PAINT_RECT_EXAMPLE_BIN := $(CURDIR)/$(BUILD)/paint-rect-example$(if $(filter Windows_NT,$(OS)),.exe,)
ifeq ($(OS),Windows_NT)
DOM_SMOKE_OBJ := $(CURDIR)/$(BUILD)/dom-smoke.obj
LAYOUT_SMOKE_OBJ := $(CURDIR)/$(BUILD)/layout-smoke.obj
SHADER_SMOKE_OBJ := $(CURDIR)/$(BUILD)/shader-smoke.obj
SHADER_RELOAD_SMOKE_OBJ := $(CURDIR)/$(BUILD)/shader-reload-smoke.obj
DEBUG_OVERLAY_SMOKE_OBJ := $(CURDIR)/$(BUILD)/debug-overlay-smoke.obj
FRAME_CAPTURE_SMOKE_OBJ := $(CURDIR)/$(BUILD)/frame-capture-smoke.obj
VERSION_SMOKE_OBJ := $(CURDIR)/$(BUILD)/version-smoke.obj
BIND_GROUP_SMOKE_OBJ := $(CURDIR)/$(BUILD)/bind-group-smoke.obj
RESOURCES_SMOKE_OBJ := $(CURDIR)/$(BUILD)/resources-smoke.obj
COMPUTE_SMOKE_OBJ := $(CURDIR)/$(BUILD)/compute-smoke.obj
COMPUTE_RED_SMOKE_OBJ := $(CURDIR)/$(BUILD)/compute-red-smoke.obj
VERTEX_ARENA_SMOKE_OBJ := $(CURDIR)/$(BUILD)/vertex-arena-smoke.obj
MESA_SMOKE_OBJ := $(CURDIR)/$(BUILD)/mesa-smoke.obj
PRESENT_SMOKE_OBJ := $(CURDIR)/$(BUILD)/present-smoke.obj
TIMESTAMP_SMOKE_OBJ := $(CURDIR)/$(BUILD)/timestamp-smoke.obj
FRAME_LOOP_SMOKE_OBJ := $(CURDIR)/$(BUILD)/frame-loop-smoke.obj
PAINT_SMOKE_OBJ := $(CURDIR)/$(BUILD)/paint-smoke.obj
TEXT_SMOKE_OBJ := $(CURDIR)/$(BUILD)/text-smoke.obj
CPP_API_SMOKE_OBJ := $(CURDIR)/$(BUILD)/cpp-api-smoke.obj
OFFSCREEN_EXAMPLE_OBJ := $(CURDIR)/$(BUILD)/offscreen-clear-example.obj
PAINT_RECT_EXAMPLE_OBJ := $(CURDIR)/$(BUILD)/paint-rect-example.obj
LEXBOR_LIB ?= $(PREFIX)/lib/$(NYBLER_LIB_PREFIX)lexbor_static.$(NYBLER_LIB_EXT)
NYBLER_LIB ?= $(NYBLER_BUILD)/$(NYBLER_LIB_PREFIX)nybler.$(NYBLER_LIB_EXT)
NYBLER_TINT_LIBS = $(wildcard $(PREFIX)/lib/$(NYBLER_LIB_PREFIX)tint*.$(NYBLER_LIB_EXT))
NYBLER_SPIRV_TOOLS_LIBS = $(wildcard $(PREFIX)/lib/libSPIRV-Tools*.a) $(wildcard $(PREFIX)/lib/SPIRV-Tools*.lib)
NYBLER_ABSL_LIBS = $(wildcard $(PREFIX)/lib/$(NYBLER_LIB_PREFIX)absl*.$(NYBLER_LIB_EXT))
# clang++ on Windows uses the MSVC ABI and lld-link by default, so GNU linker
# flags such as -static-libstdc++ and --start-group are ignored there.
NYBLER_CXX_LINK_FLAGS ?=
# Only the clang/MSVC-ABI path needs these flags. Zig's MinGW target has no
# MSVC runtime dependency, and adding these flags breaks the GNU link.
NYBLER_CXX_RUNTIME_FLAGS ?= $(if $(and $(filter Windows_NT,$(OS)),$(filter-out 1,$(USE_ZIG))),-D_DLL -D_MT -Xclang --dependent-lib=msvcrt,)
NYBLER_LINK_TINT = $(NYBLER_TINT_LIBS) $(NYBLER_SPIRV_TOOLS_LIBS) \
	$(NYBLER_ABSL_LIBS) $(NYBLER_ABSL_LIBS)
NYBLER_LINK_TREX = $(PREFIX)/lib/$(NYBLER_LIB_PREFIX)trex.$(NYBLER_LIB_EXT) \
	$(PREFIX)/lib/$(NYBLER_LIB_PREFIX)freetype.$(NYBLER_LIB_EXT) \
	$(PREFIX)/lib/$(NYBLER_LIB_PREFIX)harfbuzz.$(NYBLER_LIB_EXT)
else
DOM_SMOKE_OBJ := $(CURDIR)/$(BUILD)/dom-smoke.o
LAYOUT_SMOKE_OBJ := $(CURDIR)/$(BUILD)/layout-smoke.o
SHADER_SMOKE_OBJ := $(CURDIR)/$(BUILD)/shader-smoke.o
SHADER_RELOAD_SMOKE_OBJ := $(CURDIR)/$(BUILD)/shader-reload-smoke.o
DEBUG_OVERLAY_SMOKE_OBJ := $(CURDIR)/$(BUILD)/debug-overlay-smoke.o
FRAME_CAPTURE_SMOKE_OBJ := $(CURDIR)/$(BUILD)/frame-capture-smoke.o
VERSION_SMOKE_OBJ := $(CURDIR)/$(BUILD)/version-smoke.o
BIND_GROUP_SMOKE_OBJ := $(CURDIR)/$(BUILD)/bind-group-smoke.o
RESOURCES_SMOKE_OBJ := $(CURDIR)/$(BUILD)/resources-smoke.o
COMPUTE_SMOKE_OBJ := $(CURDIR)/$(BUILD)/compute-smoke.o
COMPUTE_RED_SMOKE_OBJ := $(CURDIR)/$(BUILD)/compute-red-smoke.o
VERTEX_ARENA_SMOKE_OBJ := $(CURDIR)/$(BUILD)/vertex-arena-smoke.o
MESA_SMOKE_OBJ := $(CURDIR)/$(BUILD)/mesa-smoke.o
PRESENT_SMOKE_OBJ := $(CURDIR)/$(BUILD)/present-smoke.o
TIMESTAMP_SMOKE_OBJ := $(CURDIR)/$(BUILD)/timestamp-smoke.o
FRAME_LOOP_SMOKE_OBJ := $(CURDIR)/$(BUILD)/frame-loop-smoke.o
PAINT_SMOKE_OBJ := $(CURDIR)/$(BUILD)/paint-smoke.o
TEXT_SMOKE_OBJ := $(CURDIR)/$(BUILD)/text-smoke.o
CPP_API_SMOKE_OBJ := $(CURDIR)/$(BUILD)/cpp-api-smoke.o
OFFSCREEN_EXAMPLE_OBJ := $(CURDIR)/$(BUILD)/offscreen-clear-example.o
PAINT_RECT_EXAMPLE_OBJ := $(CURDIR)/$(BUILD)/paint-rect-example.o
LEXBOR_LIB ?= $(PREFIX)/lib/liblexbor_static.a
NYBLER_LIB ?= $(NYBLER_BUILD)/libnybler.a
NYBLER_TINT_LIBS = $(wildcard $(PREFIX)/lib/libtint*.a)
NYBLER_SPIRV_TOOLS_LIBS = $(wildcard $(PREFIX)/lib/libSPIRV-Tools*.a)
NYBLER_ABSL_LIBS = $(wildcard $(PREFIX)/lib/libabsl*.a)
NYBLER_CXX_LINK_FLAGS ?=
NYBLER_LINK_TINT = $(NYBLER_LINK_GROUP_START) $(NYBLER_TINT_LIBS) \
	$(NYBLER_SPIRV_TOOLS_LIBS) $(NYBLER_ABSL_LIBS) $(NYBLER_LINK_GROUP_END)
NYBLER_LINK_TREX = $(NYBLER_LINK_GROUP_START) $(PREFIX)/lib/libtrex.a $(PREFIX)/lib/libfreetype.a $(PREFIX)/lib/libharfbuzz.a $(NYBLER_LINK_GROUP_END)
endif

.PHONY: all help deps lexbor tint glfw glslang mesa trex nybler version-smoke dom-smoke layout-smoke shader-smoke shader-reload-smoke debug-overlay-smoke frame-capture-smoke bind-group-smoke resources-smoke compute-smoke compute-red-smoke vertex-arena-smoke mesa-smoke present-smoke timestamp-smoke frame-loop-smoke paint-smoke text-smoke cpp-api-smoke offscreen-clear-example paint-rect-example examples check clean

all: deps nybler

deps: lexbor tint glfw glslang mesa trex

lexbor: $(LEXBOR_STAMP)
tint: $(TINT_STAMP)
glfw: $(GLFW_STAMP)
glslang: $(GLSLANG_STAMP)
mesa: $(MESA_STAMP)
trex: $(TREX_STAMP)
nybler: $(NYBLER_STAMP)

$(LEXBOR_STAMP):
	$(CMAKE) -E make_directory $(STAMP_DIR)
	$(CMAKE) -S $(LEXBOR_SRC) -B $(LEXBOR_BUILD) -G $(CMAKE_GENERATOR) \
		-DCMAKE_C_COMPILER=$(NYBLER_CC) \
		-DCMAKE_CXX_COMPILER=$(NYBLER_CXX) \
		-DCMAKE_BUILD_TYPE=$(BUILD_TYPE) \
		-DCMAKE_INSTALL_PREFIX=$(PREFIX) \
		-DLEXBOR_BUILD_SHARED=OFF \
		-DLEXBOR_BUILD_STATIC=ON \
		-DLEXBOR_BUILD_TESTS=OFF \
		-DLEXBOR_BUILD_EXAMPLES=OFF
	$(CMAKE) --build $(LEXBOR_BUILD) --config $(BUILD_TYPE) --parallel $(NYBLER_JOBS)
	$(CMAKE) --install $(LEXBOR_BUILD) --config $(BUILD_TYPE)
	$(CMAKE) -E touch $@

$(DEPOT_TOOLS):
	$(CMAKE) -E make_directory $(CURDIR)/$(BUILD)
	git clone --depth 1 https://chromium.googlesource.com/chromium/tools/depot_tools.git $(DEPOT_TOOLS)

$(TINT_STAMP): $(DEPOT_TOOLS)
	$(CMAKE) -E make_directory $(STAMP_DIR)
	$(CMAKE) -E make_directory $(NYBLER_TMP)
	$(CMAKE) -E copy $(CURDIR)/config/tint.gclient $(TINT_SRC)/.gclient
	$(CMAKE) -E rm -f $(TINT_SRC)/.gclient_entries
	cd $(TINT_SRC) && $(TINT_GCLIENT)
	$(CMAKE) -S $(TINT_SRC) -B $(TINT_BUILD) -G $(CMAKE_GENERATOR) \
		-DCMAKE_C_COMPILER=$(NYBLER_CC) \
		-DCMAKE_CXX_COMPILER=$(NYBLER_CXX) \
		-DCMAKE_BUILD_TYPE=$(BUILD_TYPE) \
		-DCMAKE_CXX_FLAGS="$(TINT_CXX_FLAGS)" \
		-DCMAKE_INSTALL_PREFIX=$(PREFIX) \
		-DTINT_BUILD_TESTS=OFF \
		-DTINT_BUILD_CMD_TOOLS=ON \
		-DTINT_BUILD_FUZZERS=OFF \
		-DTINT_BUILD_BENCHMARKS=OFF \
		-DTINT_BUILD_REMOTE_COMPILE=OFF \
		-DTINT_BUILD_SPV_READER=ON \
		-DTINT_BUILD_SPV_WRITER=ON \
		-DTINT_BUILD_WGSL_READER=ON \
		-DTINT_BUILD_WGSL_WRITER=ON \
		-DTINT_BUILD_GLSL_WRITER=ON \
		-DTINT_BUILD_HLSL_WRITER=OFF \
		-DTINT_BUILD_MSL_WRITER=ON \
		-DTINT_ENABLE_INSTALL=ON
	TMPDIR=$(NYBLER_TMP) TMP=$(NYBLER_TMP) TEMP=$(NYBLER_TMP) $(CMAKE) --build $(TINT_BUILD) --parallel $(NYBLER_JOBS)
	TMPDIR=$(NYBLER_TMP) TMP=$(NYBLER_TMP) TEMP=$(NYBLER_TMP) $(CMAKE) --build $(TINT_BUILD) --target tint_utils_bytes --parallel $(NYBLER_JOBS)
	TMPDIR=$(NYBLER_TMP) TMP=$(NYBLER_TMP) TEMP=$(NYBLER_TMP) $(CMAKE) --install $(TINT_BUILD)
	$(CMAKE) -E copy_if_different \
		$(TINT_BUILD)/third_party/spirv-tools/source/$(SPIRV_TOOLS_LIB) \
		$(PREFIX)/lib/
	$(CMAKE) -E copy_if_different \
		$(TINT_BUILD)/third_party/spirv-tools/source/opt/$(SPIRV_TOOLS_OPT_LIB) \
		$(PREFIX)/lib/
	$(PYTHON) $(CURDIR)/tools/copy_abseil_libs.py $(TINT_ABSL_BUILD) $(PREFIX)/lib
	$(CMAKE) -E touch $@

$(GLFW_STAMP):
	$(CMAKE) -E make_directory $(STAMP_DIR)
	$(CMAKE) -S $(GLFW_SRC) -B $(GLFW_BUILD) -G $(CMAKE_GENERATOR) \
		-DCMAKE_C_COMPILER=$(NYBLER_CC) \
		-DCMAKE_CXX_COMPILER=$(NYBLER_CXX) \
		-DCMAKE_BUILD_TYPE=$(BUILD_TYPE) \
		-DCMAKE_INSTALL_PREFIX=$(PREFIX) \
		-DBUILD_SHARED_LIBS=ON \
		-DGLFW_BUILD_EXAMPLES=OFF \
		-DGLFW_BUILD_TESTS=OFF \
		-DGLFW_BUILD_DOCS=OFF \
		-DGLFW_INSTALL=ON
	$(CMAKE) --build $(GLFW_BUILD) --config $(BUILD_TYPE) --parallel $(NYBLER_JOBS)
	$(CMAKE) --install $(GLFW_BUILD) --config $(BUILD_TYPE)
	$(CMAKE) -E touch $@

$(GLSLANG_STAMP):
	$(CMAKE) -E make_directory $(STAMP_DIR)
	$(NYBLER_PATH_ENV) $(CMAKE) -S $(GLSLANG_SRC) -B $(GLSLANG_BUILD) -G $(CMAKE_GENERATOR) \
		-DCMAKE_C_COMPILER=$(GLSLANG_CC) \
		-DCMAKE_CXX_COMPILER=$(GLSLANG_CXX) \
		-DCMAKE_BUILD_TYPE=$(BUILD_TYPE) \
		-DCMAKE_INSTALL_PREFIX=$(PREFIX) \
		-DBUILD_EXTERNAL=OFF \
		-DBUILD_SHARED_LIBS=OFF \
		-DENABLE_OPT=OFF \
		-DENABLE_CTEST=OFF \
		-DENABLE_GLSLANG_JS=OFF \
		-DENABLE_HLSL=OFF \
		-DENABLE_SPVREMAPPER=OFF \
		-DSKIP_GLSLANG_INSTALL=OFF
	$(NYBLER_PATH_ENV) $(CMAKE) --build $(GLSLANG_BUILD) --target glslang-standalone --parallel $(NYBLER_JOBS)
	$(NYBLER_PATH_ENV) $(CMAKE) --install $(GLSLANG_BUILD)
	$(CMAKE) -E make_directory $(PREFIX)/bin
	$(CMAKE) -E copy_if_different $(GLSLANG_VALIDATOR) $(PREFIX)/bin/
	$(CMAKE) -E touch $@

$(WINFLEXBISON_STAMP):
	$(CMAKE) -E make_directory $(STAMP_DIR)
	$(CMAKE) -E make_directory $(NYBLER_TMP)
	$(POWERSHELL) -NoProfile -Command "Invoke-WebRequest -Uri '$(WINFLEXBISON_URL)' -OutFile '$(NYBLER_TMP)/win_flex_bison-$(WINFLEXBISON_VERSION).zip'"
	$(CMAKE) -E remove_directory $(NYBLER_TMP)/winflexbison
	$(POWERSHELL) -NoProfile -Command "Add-Type -AssemblyName System.IO.Compression.FileSystem; [System.IO.Compression.ZipFile]::ExtractToDirectory('$(NYBLER_TMP)/win_flex_bison-$(WINFLEXBISON_VERSION).zip', '$(NYBLER_TMP)/winflexbison')"
	$(CMAKE) -E make_directory $(PREFIX)/bin
	$(CMAKE) -E copy_if_different $(NYBLER_TMP)/winflexbison/win_flex.exe $(PREFIX)/bin/
	$(CMAKE) -E copy_if_different $(NYBLER_TMP)/winflexbison/win_bison.exe $(PREFIX)/bin/
	$(CMAKE) -E copy_if_different $(NYBLER_TMP)/winflexbison/FlexLexer.h $(PREFIX)/bin/
	$(CMAKE) -E copy_directory_if_different $(NYBLER_TMP)/winflexbison/data $(PREFIX)/bin/data
	$(CMAKE) -E touch $@

$(MESA_STAMP): $(GLSLANG_STAMP) $(if $(filter Windows_NT,$(OS)),$(WINFLEXBISON_STAMP),)
	$(CMAKE) -E make_directory $(STAMP_DIR)
	$(CMAKE) -E make_directory $(NYBLER_TMP)
	$(CMAKE) -E make_directory $(PREFIX)/bin
	$(PY_WRAPPERS)
	$(MESON_ENV) TMPDIR=$(NYBLER_TMP) TMP=$(NYBLER_TMP) TEMP=$(NYBLER_TMP) $(NYBLER_MESON) setup $(MESA_BUILD) $(MESA_SRC) \
		--prefix=$(PREFIX) \
		--buildtype=$(MESA_BUILDTYPE) \
		$(MESA_ARGS)
	$(if $(filter Windows_NT,$(OS)),$(POWERSHELL) -NoProfile -Command '(Get-Item "$(MESA_BUILD)/meson-private/coredata.dat").LastWriteTime = (Get-Date).AddSeconds(-2)',)
	$(MESON_ENV) TMPDIR=$(NYBLER_TMP) TMP=$(NYBLER_TMP) TEMP=$(NYBLER_TMP) $(NYBLER_MESON) compile -C $(MESA_BUILD) -j $(NYBLER_JOBS)
	$(MESON_ENV) TMPDIR=$(NYBLER_TMP) TMP=$(NYBLER_TMP) TEMP=$(NYBLER_TMP) $(NYBLER_MESON) install -C $(MESA_BUILD)
	$(CMAKE) -E touch $@

$(TREX_STAMP):
	$(CMAKE) -E make_directory $(STAMP_DIR)
	$(CMAKE) -S $(CURDIR)/config/trex-build -B $(TREX_BUILD) -G $(CMAKE_GENERATOR) \
		-DCMAKE_C_COMPILER=$(NYBLER_CC) \
		-DCMAKE_CXX_COMPILER=$(NYBLER_CXX) \
		-DCMAKE_BUILD_TYPE=$(BUILD_TYPE) \
		-DCMAKE_INSTALL_PREFIX=$(PREFIX) \
		-DTREX_SOURCE_DIR=$(TREX_SRC) \
		-DFETCHCONTENT_SOURCE_DIR_FREETYPE=$(FREETYPE_SRC) \
		-DFETCHCONTENT_SOURCE_DIR_HARFBUZZ=$(HARFBUZZ_SRC) \
		-DFETCHCONTENT_SOURCE_DIR_STB=$(STB_SRC) \
		-DFETCHCONTENT_FULLY_DISCONNECTED=ON \
		-DHB_BUILD_SUBSET=OFF \
		-DHB_HAVE_FREETYPE=ON
	$(CMAKE) --build $(TREX_BUILD) --target trex freetype harfbuzz --parallel $(NYBLER_JOBS)
	$(CMAKE) --install $(TREX_BUILD)
	$(CMAKE) -E touch $@

$(NYBLER_STAMP): $(LEXBOR_STAMP) $(TINT_STAMP) $(GLFW_STAMP) $(TREX_STAMP) $(NYBLER_SOURCES)
	$(CMAKE) -E make_directory $(STAMP_DIR)
	$(CMAKE) -S $(CURDIR) -B $(NYBLER_BUILD) -G $(CMAKE_GENERATOR) \
		-DCMAKE_C_COMPILER=$(NYBLER_CC) \
		-DCMAKE_CXX_COMPILER=$(NYBLER_CXX) \
		-DCMAKE_BUILD_TYPE=$(BUILD_TYPE) \
		-DCMAKE_PREFIX_PATH=$(PREFIX) \
		-DLEXBOR_ROOT=$(PREFIX) \
		-DTINT_ROOT=$(PREFIX) \
		-DTREX_ROOT=$(PREFIX) \
		$(NYBLER_OBJCXX_ARG) \
		-DCMAKE_INSTALL_PREFIX=$(PREFIX)
	$(CMAKE) --build $(NYBLER_BUILD) --config $(BUILD_TYPE) --parallel $(NYBLER_JOBS)
	$(CMAKE) --install $(NYBLER_BUILD) --config $(BUILD_TYPE)
	$(CMAKE) -E touch $@

dom-smoke: nybler lexbor
	$(CMAKE) -E make_directory $(CURDIR)/$(BUILD)
	$(NYBLER_CC) -std=c11 -DLEXBOR_STATIC \
		-I$(CURDIR)/include -I$(PREFIX)/include \
		-c -o $(DOM_SMOKE_OBJ) $(CURDIR)/tests/dom_smoke.c
	$(NYBLER_CXX) $(NYBLER_CXX_LINK_FLAGS) \
		-o $(DOM_SMOKE_BIN) $(DOM_SMOKE_OBJ) \
		$(NYBLER_LIB) $(LEXBOR_LIB) $(NYBLER_LINK_TINT) $(NYBLER_LINK_TREX)
	$(NYBLER_PATH_ENV) $(DOM_SMOKE_BIN)

layout-smoke: nybler lexbor
	$(CMAKE) -E make_directory $(CURDIR)/$(BUILD)
	$(NYBLER_CC) -std=c11 -DLEXBOR_STATIC \
		-I$(CURDIR)/include -I$(PREFIX)/include \
		-c -o $(LAYOUT_SMOKE_OBJ) $(CURDIR)/tests/layout_smoke.c
	$(NYBLER_CXX) $(NYBLER_CXX_LINK_FLAGS) \
		-o $(LAYOUT_SMOKE_BIN) $(LAYOUT_SMOKE_OBJ) \
		$(NYBLER_LIB) $(LEXBOR_LIB) $(NYBLER_LINK_TINT) $(NYBLER_LINK_TREX)
	$(NYBLER_PATH_ENV) $(LAYOUT_SMOKE_BIN)

shader-smoke: nybler lexbor
	$(CMAKE) -E make_directory $(CURDIR)/$(BUILD)
	$(NYBLER_CC) -std=c11 \
		-I$(CURDIR)/include \
		-c -o $(SHADER_SMOKE_OBJ) $(CURDIR)/tests/shader_smoke.c
	$(NYBLER_CXX) $(NYBLER_CXX_LINK_FLAGS) \
		-o $(SHADER_SMOKE_BIN) $(SHADER_SMOKE_OBJ) \
		$(NYBLER_LIB) $(LEXBOR_LIB) $(NYBLER_LINK_TINT) $(NYBLER_LINK_TREX)
	$(NYBLER_PATH_ENV) $(SHADER_SMOKE_BIN)

shader-reload-smoke: nybler lexbor
	$(CMAKE) -E make_directory $(CURDIR)/$(BUILD)
	$(NYBLER_CC) -std=c11 \
		-I$(CURDIR)/include \
		-c -o $(SHADER_RELOAD_SMOKE_OBJ) $(CURDIR)/tests/shader_reload_smoke.c
	$(NYBLER_CXX) $(NYBLER_CXX_LINK_FLAGS) \
		-o $(SHADER_RELOAD_SMOKE_BIN) $(SHADER_RELOAD_SMOKE_OBJ) \
		$(NYBLER_LIB) $(LEXBOR_LIB) $(NYBLER_LINK_TINT) $(NYBLER_LINK_TREX)
	$(NYBLER_PATH_ENV) $(SHADER_RELOAD_SMOKE_BIN)

debug-overlay-smoke: nybler lexbor
	$(CMAKE) -E make_directory $(CURDIR)/$(BUILD)
	$(NYBLER_CC) -std=c11 \
		-I$(CURDIR)/include \
		-c -o $(DEBUG_OVERLAY_SMOKE_OBJ) $(CURDIR)/tests/debug_overlay_smoke.c
	$(NYBLER_CXX) $(NYBLER_CXX_LINK_FLAGS) \
		-o $(DEBUG_OVERLAY_SMOKE_BIN) $(DEBUG_OVERLAY_SMOKE_OBJ) \
		$(NYBLER_LIB) $(LEXBOR_LIB) $(NYBLER_LINK_TINT) $(NYBLER_LINK_TREX)
	$(NYBLER_PATH_ENV) $(DEBUG_OVERLAY_SMOKE_BIN)

frame-capture-smoke: nybler lexbor
	$(CMAKE) -E make_directory $(CURDIR)/$(BUILD)
	$(NYBLER_CC) -std=c11 \
		-I$(CURDIR)/include \
		-c -o $(FRAME_CAPTURE_SMOKE_OBJ) $(CURDIR)/tests/frame_capture_smoke.c
	$(NYBLER_CXX) $(NYBLER_CXX_LINK_FLAGS) \
		-o $(FRAME_CAPTURE_SMOKE_BIN) $(FRAME_CAPTURE_SMOKE_OBJ) \
		$(NYBLER_LIB) $(LEXBOR_LIB) $(NYBLER_LINK_TINT) $(NYBLER_LINK_TREX)
	$(NYBLER_PATH_ENV) $(FRAME_CAPTURE_SMOKE_BIN)

bind-group-smoke: nybler lexbor
	$(CMAKE) -E make_directory $(CURDIR)/$(BUILD)
	$(NYBLER_CC) -std=c11 \
		-I$(CURDIR)/include \
		-c -o $(BIND_GROUP_SMOKE_OBJ) $(CURDIR)/tests/bind_group_smoke.c
	$(NYBLER_CXX) $(NYBLER_CXX_LINK_FLAGS) \
		-o $(BIND_GROUP_SMOKE_BIN) $(BIND_GROUP_SMOKE_OBJ) \
		$(NYBLER_LIB) $(LEXBOR_LIB) $(NYBLER_LINK_TINT) $(NYBLER_LINK_TREX)
	$(NYBLER_PATH_ENV) $(BIND_GROUP_SMOKE_BIN)

resources-smoke: nybler lexbor
	$(CMAKE) -E make_directory $(CURDIR)/$(BUILD)
	$(NYBLER_CC) -std=c11 \
		-I$(CURDIR)/include \
		-c -o $(RESOURCES_SMOKE_OBJ) $(CURDIR)/tests/resources_smoke.c
	$(NYBLER_CXX) $(NYBLER_CXX_LINK_FLAGS) \
		-o $(RESOURCES_SMOKE_BIN) $(RESOURCES_SMOKE_OBJ) \
		$(NYBLER_LIB) $(LEXBOR_LIB) $(NYBLER_LINK_TINT) $(NYBLER_LINK_TREX)
	$(NYBLER_PATH_ENV) $(RESOURCES_SMOKE_BIN)

compute-smoke: nybler lexbor
	$(CMAKE) -E make_directory $(CURDIR)/$(BUILD)
	$(NYBLER_CC) -std=c11 \
		-I$(CURDIR)/include \
		-c -o $(COMPUTE_SMOKE_OBJ) $(CURDIR)/tests/compute_smoke.c
	$(NYBLER_CXX) $(NYBLER_CXX_LINK_FLAGS) \
		-o $(COMPUTE_SMOKE_BIN) $(COMPUTE_SMOKE_OBJ) \
		$(NYBLER_LIB) $(LEXBOR_LIB) $(NYBLER_LINK_TINT) $(NYBLER_LINK_TREX)
	$(NYBLER_PATH_ENV) $(COMPUTE_SMOKE_BIN)

compute-red-smoke: nybler lexbor
	$(CMAKE) -E make_directory $(CURDIR)/$(BUILD)
	$(NYBLER_CC) -std=c11 \
		-I$(CURDIR)/include \
		-c -o $(COMPUTE_RED_SMOKE_OBJ) $(CURDIR)/tests/compute_red_smoke.c
	$(NYBLER_CXX) $(NYBLER_CXX_LINK_FLAGS) \
		-o $(COMPUTE_RED_SMOKE_BIN) $(COMPUTE_RED_SMOKE_OBJ) \
		$(NYBLER_LIB) $(LEXBOR_LIB) $(NYBLER_LINK_TINT) $(NYBLER_LINK_TREX)
	$(NYBLER_PATH_ENV) $(COMPUTE_RED_SMOKE_BIN)

vertex-arena-smoke: nybler lexbor
	$(CMAKE) -E make_directory $(CURDIR)/$(BUILD)
	$(NYBLER_CC) -std=c11 \
		-I$(CURDIR)/include \
		-c -o $(VERTEX_ARENA_SMOKE_OBJ) $(CURDIR)/tests/vertex_arena_smoke.c
	$(NYBLER_CXX) $(NYBLER_CXX_LINK_FLAGS) \
		-o $(VERTEX_ARENA_SMOKE_BIN) $(VERTEX_ARENA_SMOKE_OBJ) \
		$(NYBLER_LIB) $(LEXBOR_LIB) $(NYBLER_LINK_TINT) $(NYBLER_LINK_TREX)
	$(NYBLER_PATH_ENV) $(VERTEX_ARENA_SMOKE_BIN)

mesa-smoke: nybler lexbor
	$(CMAKE) -E make_directory $(CURDIR)/$(BUILD)
	$(NYBLER_CC) -std=c11 \
		-I$(CURDIR)/include \
		-c -o $(MESA_SMOKE_OBJ) $(CURDIR)/tests/mesa_smoke.c
	$(NYBLER_CXX) $(NYBLER_CXX_LINK_FLAGS) \
		-o $(MESA_SMOKE_BIN) $(MESA_SMOKE_OBJ) \
		$(NYBLER_LIB) $(LEXBOR_LIB) $(NYBLER_LINK_TINT) $(NYBLER_LINK_TREX)
	$(NYBLER_PATH_ENV) $(MESA_SMOKE_BIN)

present-smoke: nybler lexbor glfw
	$(CMAKE) -E make_directory $(CURDIR)/$(BUILD)
	$(NYBLER_CC) -std=c11 \
		-I$(CURDIR)/include \
		-c -o $(PRESENT_SMOKE_OBJ) $(CURDIR)/tests/present_smoke.c
	$(NYBLER_CXX) $(NYBLER_CXX_LINK_FLAGS) \
		-o $(PRESENT_SMOKE_BIN) $(PRESENT_SMOKE_OBJ) \
		$(NYBLER_LIB) $(LEXBOR_LIB) $(NYBLER_LINK_TINT) $(NYBLER_LINK_TREX)
	$(NYBLER_PATH_ENV) $(PRESENT_SMOKE_BIN)

timestamp-smoke: nybler lexbor glfw
	$(CMAKE) -E make_directory $(CURDIR)/$(BUILD)
	$(NYBLER_CC) -std=c11 \
		-I$(CURDIR)/include \
		-c -o $(TIMESTAMP_SMOKE_OBJ) $(CURDIR)/tests/timestamp_smoke.c
	$(NYBLER_CXX) $(NYBLER_CXX_LINK_FLAGS) \
		-o $(TIMESTAMP_SMOKE_BIN) $(TIMESTAMP_SMOKE_OBJ) \
		$(NYBLER_LIB) $(LEXBOR_LIB) $(NYBLER_LINK_TINT) $(NYBLER_LINK_TREX)
	$(NYBLER_PATH_ENV) $(TIMESTAMP_SMOKE_BIN)

frame-loop-smoke: nybler lexbor glfw
	$(CMAKE) -E make_directory $(CURDIR)/$(BUILD)
	$(NYBLER_CC) -std=c11 \
		-I$(CURDIR)/include \
		-c -o $(FRAME_LOOP_SMOKE_OBJ) $(CURDIR)/tests/frame_loop_smoke.c
	$(NYBLER_CXX) $(NYBLER_CXX_LINK_FLAGS) \
		-o $(FRAME_LOOP_SMOKE_BIN) $(FRAME_LOOP_SMOKE_OBJ) \
		$(NYBLER_LIB) $(LEXBOR_LIB) $(NYBLER_LINK_TINT) $(NYBLER_LINK_TREX)
	$(NYBLER_PATH_ENV) $(FRAME_LOOP_SMOKE_BIN)

paint-smoke: nybler lexbor
	$(CMAKE) -E make_directory $(CURDIR)/$(BUILD)
	$(NYBLER_CC) -std=c11 -DLEXBOR_STATIC \
		-I$(CURDIR)/include -I$(PREFIX)/include \
		-c -o $(PAINT_SMOKE_OBJ) $(CURDIR)/tests/paint_smoke.c
	$(NYBLER_CXX) $(NYBLER_CXX_LINK_FLAGS) \
		-o $(PAINT_SMOKE_BIN) $(PAINT_SMOKE_OBJ) \
		$(NYBLER_LIB) $(LEXBOR_LIB) $(NYBLER_LINK_TINT) $(NYBLER_LINK_TREX)
	$(NYBLER_PATH_ENV) $(PAINT_SMOKE_BIN)

text-smoke: nybler lexbor trex
	$(CMAKE) -E make_directory $(CURDIR)/$(BUILD)
	$(NYBLER_CC) -std=c11 -DLEXBOR_STATIC \
		-I$(CURDIR)/include -I$(PREFIX)/include \
		-c -o $(TEXT_SMOKE_OBJ) $(CURDIR)/tests/text_smoke.c
	$(NYBLER_CXX) $(NYBLER_CXX_LINK_FLAGS) \
		-o $(TEXT_SMOKE_BIN) $(TEXT_SMOKE_OBJ) \
		$(NYBLER_LIB) $(LEXBOR_LIB) $(NYBLER_LINK_TINT) $(NYBLER_LINK_TREX)
	$(NYBLER_PATH_ENV) $(TEXT_SMOKE_BIN) "$(TREX_SRC)/examples/fonts/Roboto-Regular.ttf"

cpp-api-smoke: nybler lexbor trex
	$(CMAKE) -E make_directory $(CURDIR)/$(BUILD)
	$(NYBLER_CXX) -std=c++17 $(NYBLER_CXX_RUNTIME_FLAGS) -I$(CURDIR)/include \
		-c -o $(CPP_API_SMOKE_OBJ) $(CURDIR)/tests/cpp_api_smoke.cpp
	$(NYBLER_CXX) $(NYBLER_CXX_RUNTIME_FLAGS) $(NYBLER_CXX_LINK_FLAGS) \
		-o $(CPP_API_SMOKE_BIN) $(CPP_API_SMOKE_OBJ) \
		$(NYBLER_LIB) $(LEXBOR_LIB) $(NYBLER_LINK_TINT) $(NYBLER_LINK_TREX)
	$(NYBLER_PATH_ENV) $(CPP_API_SMOKE_BIN) "$(TREX_SRC)/examples/fonts/Roboto-Regular.ttf"

version-smoke: nybler lexbor
	$(CMAKE) -E make_directory $(CURDIR)/$(BUILD)
	$(NYBLER_CC) -std=c11 \
		-I$(CURDIR)/include \
		-c -o $(VERSION_SMOKE_OBJ) $(CURDIR)/tests/version_smoke.c
	$(NYBLER_CXX) $(NYBLER_CXX_LINK_FLAGS) \
		-o $(VERSION_SMOKE_BIN) $(VERSION_SMOKE_OBJ) \
		$(NYBLER_LIB) $(LEXBOR_LIB) $(NYBLER_LINK_TINT) $(NYBLER_LINK_TREX)
	$(NYBLER_PATH_ENV) $(VERSION_SMOKE_BIN)

offscreen-clear-example: nybler lexbor
	$(CMAKE) -E make_directory $(CURDIR)/$(BUILD)
	$(NYBLER_CC) -std=c11 \
		-I$(CURDIR)/include \
		-c -o $(OFFSCREEN_EXAMPLE_OBJ) $(CURDIR)/examples/offscreen_clear.c
	$(NYBLER_CXX) $(NYBLER_CXX_LINK_FLAGS) \
		-o $(OFFSCREEN_EXAMPLE_BIN) $(OFFSCREEN_EXAMPLE_OBJ) \
		$(NYBLER_LIB) $(LEXBOR_LIB) $(NYBLER_LINK_TINT) $(NYBLER_LINK_TREX)
	$(NYBLER_PATH_ENV) $(OFFSCREEN_EXAMPLE_BIN)

paint-rect-example: nybler lexbor trex
	$(CMAKE) -E make_directory $(CURDIR)/$(BUILD)
	$(NYBLER_CXX) -std=c++17 $(NYBLER_CXX_RUNTIME_FLAGS) -I$(CURDIR)/include \
		-c -o $(PAINT_RECT_EXAMPLE_OBJ) $(CURDIR)/examples/paint_rect.cpp
	$(NYBLER_CXX) $(NYBLER_CXX_RUNTIME_FLAGS) $(NYBLER_CXX_LINK_FLAGS) \
		-o $(PAINT_RECT_EXAMPLE_BIN) $(PAINT_RECT_EXAMPLE_OBJ) \
		$(NYBLER_LIB) $(LEXBOR_LIB) $(NYBLER_LINK_TINT) $(NYBLER_LINK_TREX)
	$(NYBLER_PATH_ENV) $(PAINT_RECT_EXAMPLE_BIN)

examples: offscreen-clear-example paint-rect-example

check: nybler dom-smoke layout-smoke shader-smoke shader-reload-smoke debug-overlay-smoke frame-capture-smoke bind-group-smoke resources-smoke compute-smoke compute-red-smoke vertex-arena-smoke mesa-smoke present-smoke timestamp-smoke frame-loop-smoke paint-smoke text-smoke cpp-api-smoke version-smoke examples
	@echo "NybleR C API version: $$($(CMAKE) -P $(CURDIR)/cmake/print-version.cmake 2>/dev/null || echo unversioned)"

help:
	@echo "NybleR targets:"
	@echo "  deps                  build all local dependencies"
	@echo "  nybler                build/install the native C/C++ library and package metadata"
	@echo "  examples              build and run the C and C++ quick-start examples"
	@echo "  check                 build library, run smokes, and run examples"
	@echo "  clean                 remove local build outputs"
	@echo "Variables: NYBLER_JOBS, NYBLER_CC, NYBLER_CXX, PREFIX, BUILD,"
	@echo "           BUILD_TYPE, CMAKE_GENERATOR, MESA_ARGS, USE_ZIG, ZIG"

clean:
	$(CMAKE) -E remove_directory $(CURDIR)/$(BUILD)
