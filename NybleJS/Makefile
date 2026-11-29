# NybleJS + Ant Silver (libant) build.
#
# Host detection uses `uname`. POSIX hosts build a native libant embed with
# `make ant-posix`; Windows hosts keep the mingw-w64/Zig path and consume a
# matching libant dist via ANT_DIR.

NYBLE_UNAME_S := $(shell uname -s 2>/dev/null)
NYBLE_HOST_ID := $(if $(NYBLE_UNAME_S),$(NYBLE_UNAME_S),$(OS))
ifneq (,$(filter Windows_NT MINGW% MSYS% CYGWIN%,$(NYBLE_HOST_ID)))
  HOST_WINDOWS := 1
else
  HOST_POSIX := 1
endif

BUILD ?= build
MESON ?= meson
PKG_CONFIG ?= pkg-config
ZIG ?= zig
LTO ?= 0
ifeq ($(LTO),1)
LTO_FLAG = -flto
else
LTO_FLAG =
endif

ANT_SOURCE ?= ../third_party/ant
ANT_POSIX_BUILD ?= build-embed-posix

ifdef HOST_POSIX
ifeq ($(origin CC),default)
CC = clang
endif
ifeq ($(origin CXX),default)
CXX = clang++
endif
ANT_DIR ?= $(ANT_SOURCE)/$(ANT_POSIX_BUILD)/libant
else
# Windows: keep the mingw-w64 ABI path. USE_ZIG=1 selects `zig cc`/`zig c++`
# with x86_64-windows-gnu instead of MSYS2 clang. Pair it with a libant dist
# built by the same Zig-MinGW toolchain.
USE_ZIG ?= 0
ifeq ($(USE_ZIG),1)
CC = $(ZIG) cc
CXX = $(ZIG) c++
TARGET_TRIPLE ?= x86_64-windows-gnu
else
ifeq ($(origin CC),default)
CC = clang
endif
ifeq ($(origin CXX),default)
CXX = clang++
endif
TARGET_TRIPLE ?= x86_64-w64-mingw32
endif
# MSYS2 mingw-w64 provides taskschd.dll.a; Zig's bundled mingw-w64 headers do
# not, and the GUIDs resolve from libant's own object files there.
TASKSCHD_LIB = $(if $(filter 1,$(USE_ZIG)),,-ltaskschd)
ANT_DIR ?= ../tools/ant
endif

ANT_LIB := $(ANT_DIR)/lib/libant.a
ANT_INC := $(ANT_DIR)/include
WARN = -Wall -Wextra -Wno-unused-parameter -Wno-sign-compare
INCLUDES = -I$(ANT_INC) -I$(ANT_INC)/ant -Isrc
EXAMPLE_INCLUDES = $(INCLUDES) -I.

NYBLE_BIN = nyble$(if $(HOST_WINDOWS),.exe,)
BROWSER_CHECK = examples/browser_frame_loop.js
NYBLER_ROOT ?= ../NybleR
NYBLER_BUILD ?= build
NYBLER_PREFIX ?= $(NYBLER_ROOT)/$(NYBLER_BUILD)/local
NYBLER_INC ?= $(NYBLER_PREFIX)/include
BROWSER_CFLAGS = $(CFLAGS) -I$(NYBLER_INC)

ifdef HOST_POSIX
# The embed dist pkg-config file records -pthread, -no-pie (Linux) and the
# Darwin frameworks/libs needed by the static archive.
ANT_PKG_CFLAGS = $(shell PKG_CONFIG_PATH=$(ANT_DIR)/lib/pkgconfig $(PKG_CONFIG) --cflags libant 2>/dev/null)
ANT_SYS_LIBS = $(shell PKG_CONFIG_PATH=$(ANT_DIR)/lib/pkgconfig $(PKG_CONFIG) --libs libant 2>/dev/null || printf '%s' '-pthread -lm -ldl')
CXXFLAGS = -std=c++17 -O2 $(LTO_FLAG) $(WARN) $(INCLUDES) $(ANT_PKG_CFLAGS)
CFLAGS = -std=gnu2x -O2 $(LTO_FLAG) $(WARN) $(INCLUDES) $(ANT_PKG_CFLAGS) -DNYBLE_ANT_PACKAGED
EXAMPLE_CXXFLAGS = -std=c++17 -O2 $(LTO_FLAG) $(WARN) $(EXAMPLE_INCLUDES) $(ANT_PKG_CFLAGS)
LDFLAGS = -O2 $(LTO_FLAG)
NJS = njs
EMBED_SM = $(BUILD)/embed_sm
EMBED_ENGINE = $(BUILD)/embed_engine
NYBLER_LIB ?= $(NYBLER_ROOT)/$(NYBLER_BUILD)/nybler/libnybler.a
LEXBOR_LIB ?= $(NYBLER_PREFIX)/lib/liblexbor_static.a
NYBLER_LINK_GROUP_START ?= -Wl,--start-group
NYBLER_LINK_GROUP_END ?= -Wl,--end-group
NYBLER_TINT_LIBS = $(wildcard $(NYBLER_PREFIX)/lib/libtint*.a)
NYBLER_SPIRV_TOOLS_LIBS = $(wildcard $(NYBLER_PREFIX)/lib/libSPIRV-Tools*.a)
NYBLER_ABSL_LIBS = $(wildcard $(NYBLER_PREFIX)/lib/libabsl*.a)
NYBLER_LINK_TINT = $(NYBLER_LINK_GROUP_START) $(NYBLER_TINT_LIBS) $(NYBLER_SPIRV_TOOLS_LIBS) $(NYBLER_ABSL_LIBS) $(NYBLER_LINK_GROUP_END)
NYBLER_LINK_TREX = $(NYBLER_LINK_GROUP_START) $(NYBLER_PREFIX)/lib/libtrex.a $(NYBLER_PREFIX)/lib/libfreetype.a $(NYBLER_PREFIX)/lib/libharfbuzz.a $(NYBLER_LINK_GROUP_END)
BROWSER_LDFLAGS = $(LDFLAGS)
else
TARGET_FLAG = --target=$(TARGET_TRIPLE)
CXXFLAGS = $(TARGET_FLAG) -std=c++17 -O2 $(LTO_FLAG) $(WARN) $(INCLUDES)
CFLAGS = $(TARGET_FLAG) -std=gnu2x -O2 $(LTO_FLAG) $(WARN) $(INCLUDES) -DNYBLE_ANT_PACKAGED
EXAMPLE_CXXFLAGS = $(TARGET_FLAG) -std=c++17 -O2 $(LTO_FLAG) $(WARN) $(EXAMPLE_INCLUDES)
LDFLAGS = $(TARGET_FLAG) -O2 $(LTO_FLAG) -fuse-ld=lld -s -static-libstdc++ -static-libgcc
ANT_SYS_LIBS = -lws2_32 -lcrypt32 -lsecur32 -luserenv -lntdll -liphlpapi -ldbghelp -lole32 -loleaut32 $(TASKSCHD_LIB) -luuid -lshell32 -ladvapi32 -lbcrypt -lwinmm -lnormaliz "-Wl,-Bstatic" -lwinpthread "-Wl,-Bdynamic"
WIN_SHIMS = $(BUILD)/pathcch_shim.o $(BUILD)/sync_shim.o
NJS = njs.exe
EMBED_SM = $(BUILD)/embed_sm.exe
EMBED_ENGINE = $(BUILD)/embed_engine.exe
NYBLER_LIB ?= $(NYBLER_ROOT)/$(NYBLER_BUILD)/nybler/$(if $(filter 1,$(USE_ZIG)),libnybler.a,nybler.lib)
LEXBOR_LIB ?= $(NYBLER_PREFIX)/lib/$(if $(filter 1,$(USE_ZIG)),liblexbor_static.a,lexbor_static.lib)
NYBLER_TINT_LIBS = $(wildcard $(NYBLER_PREFIX)/lib/tint*.lib) $(wildcard $(NYBLER_PREFIX)/lib/libtint*.a)
NYBLER_SPIRV_TOOLS_LIBS = $(wildcard $(NYBLER_PREFIX)/lib/SPIRV-Tools*.lib) $(wildcard $(NYBLER_PREFIX)/lib/libSPIRV-Tools*.a)
NYBLER_ABSL_LIBS = $(wildcard $(NYBLER_PREFIX)/lib/absl*.lib) $(wildcard $(NYBLER_PREFIX)/lib/libabsl*.a)
NYBLER_LINK_TINT = $(NYBLER_TINT_LIBS) $(NYBLER_SPIRV_TOOLS_LIBS) $(NYBLER_ABSL_LIBS) $(NYBLER_ABSL_LIBS)
NYBLER_LINK_TREX = $(foreach lib,trex freetype harfbuzz,$(NYBLER_PREFIX)/lib/$(if $(filter 1,$(USE_ZIG)),lib$(lib).a,$(lib).lib))
BROWSER_LDFLAGS = $(LDFLAGS)
endif

ENGINE_OBJS = $(BUILD)/engine/ant_engine.o $(BUILD)/engine/ant_engine.c.o $(BUILD)/engine/nyble_sm.c.o $(WIN_SHIMS)
CLI_OBJS = $(BUILD)/main.o $(ENGINE_OBJS)
# The main browser host speaks the SpiderMonkey-style C API; it does not need
# the string-based C++ facade.
BROWSER_ENGINE_OBJS = $(BUILD)/engine/ant_engine.c.o $(BUILD)/engine/nyble_sm.c.o $(WIN_SHIMS)
EMBED_SM_OBJ = $(BUILD)/examples/embed_sm.o
EMBED_ENGINE_OBJ = $(BUILD)/examples/embed_engine.o
BROWSER_MAIN_OBJ = $(BUILD)/browser/browser_main.o
NYBLE_BROWSER_C_OBJ = $(BUILD)/browser/nyble_browser.c.o
BROWSER_OBJS = $(BROWSER_MAIN_OBJ) $(NYBLE_BROWSER_C_OBJ) $(BROWSER_ENGINE_OBJS)

all: $(NJS)

embed: $(EMBED_SM) $(EMBED_ENGINE)

$(NJS): $(ANT_LIB) $(CLI_OBJS)
	$(CXX) $(LDFLAGS) -o $@ $(CLI_OBJS) $(ANT_LIB) $(ANT_SYS_LIBS)

$(EMBED_SM): $(ANT_LIB) $(ENGINE_OBJS) $(EMBED_SM_OBJ)
	$(CXX) $(LDFLAGS) -o $@ $(EMBED_SM_OBJ) $(ENGINE_OBJS) $(ANT_LIB) $(ANT_SYS_LIBS)

$(EMBED_ENGINE): $(ANT_LIB) $(ENGINE_OBJS) $(EMBED_ENGINE_OBJ)
	$(CXX) $(LDFLAGS) -o $@ $(EMBED_ENGINE_OBJ) $(ENGINE_OBJS) $(ANT_LIB) $(ANT_SYS_LIBS)

# Main Nyble browser binary. This is the production host; `njs` remains the
# unchanged CLI. Build NybleR first via `make -C NybleR ...` or the root
# Makefile, and override NYBLER_ROOT/NYBLER_BUILD for other layouts.
browser nyble: $(NYBLE_BIN)

browser-smoke: $(NYBLE_BIN)
	./$(NYBLE_BIN) --script $(BROWSER_CHECK) --frames 3 --width 64 --height 64

$(NYBLE_BIN): $(ANT_LIB) $(NYBLER_LIB) $(BROWSER_OBJS)
	$(CXX) $(BROWSER_LDFLAGS) -o $@ $(BROWSER_OBJS) \
		$(ANT_LIB) $(NYBLER_LIB) $(LEXBOR_LIB) $(NYBLER_LINK_TINT) $(NYBLER_LINK_TREX) $(ANT_SYS_LIBS)

$(NYBLER_LIB):
	@echo "Missing $(NYBLER_LIB). Build NybleR first: make -C $(NYBLER_ROOT) nybler (or set NYBLER_ROOT/NYBLER_BUILD)."; exit 1

$(BROWSER_MAIN_OBJ): src/browser/browser_main.cpp | $(BUILD)/browser
	$(CXX) $(EXAMPLE_CXXFLAGS) -c $< -o $@

$(NYBLE_BROWSER_C_OBJ): src/browser/nyble_browser.c | $(BUILD)/browser
	$(CC) $(BROWSER_CFLAGS) -c $< -o $@

$(BUILD)/main.o: src/main.cpp | $(BUILD)/engine
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD)/engine/%.o: src/engine/%.cpp | $(BUILD)/engine
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(BUILD)/engine/%.c.o: src/engine/%.c | $(BUILD)/engine
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/examples/%.o: examples/%.cpp | $(BUILD)/examples
	$(CXX) $(EXAMPLE_CXXFLAGS) -c $< -o $@

ifdef HOST_WINDOWS
$(BUILD)/pathcch_shim.o: src/windows/pathcch_shim.c | $(BUILD)
	$(CC) $(TARGET_FLAG) -std=gnu2x -O2 -c $< -o $@

$(BUILD)/sync_shim.o: src/windows/sync_shim.c | $(BUILD)
	$(CC) $(TARGET_FLAG) -std=gnu2x -O2 -c $< -o $@
endif

$(BUILD) $(BUILD)/engine $(BUILD)/examples $(BUILD)/browser:
	@mkdir -p $@

# POSIX Ant embed: no MSYS2, no WSL, no BoringSSL, no Rust bootstrap.
ANT_POSIX_FLAGS = -Db_lto=false -Dc_std=gnu2x -Dtls_backend=mbedtls -Dtemporal=disabled -Dencoding_rs=disabled -Dsandbox=disabled -Dpgo=disabled -Dcodesign=false
ANT_POSIX_CONFIGURED := $(wildcard $(ANT_SOURCE)/$(ANT_POSIX_BUILD)/build.ninja)
ifeq ($(ANT_POSIX_CONFIGURED),)
ANT_POSIX_SETUP = $(MESON) setup $(ANT_POSIX_BUILD) $(ANT_POSIX_FLAGS)
else
ANT_POSIX_SETUP = $(MESON) setup --reconfigure $(ANT_POSIX_BUILD) $(ANT_POSIX_FLAGS)
endif

ifdef HOST_POSIX
ant-posix:
	cd $(ANT_SOURCE) && $(ANT_POSIX_SETUP)
	cd $(ANT_SOURCE) && $(MESON) compile -C $(ANT_POSIX_BUILD) embed
else
ant-posix:
	@echo "ant-posix requires a POSIX host; on Windows use a libant embed dist"; exit 1
endif

$(ANT_LIB):
ifdef HOST_POSIX
	@echo "Missing $(ANT_LIB). Run 'make ant-posix' or set ANT_DIR to a POSIX libant embed dist."; exit 1
else
	@echo "Missing $(ANT_LIB). Download a libant-mingw64 CI artifact or set ANT_DIR to a matching local embed dist."; exit 1
endif

clean:
	rm -f $(CLI_OBJS) $(EMBED_SM_OBJ) $(EMBED_ENGINE_OBJ) $(BROWSER_OBJS) $(EMBED_SM) $(EMBED_ENGINE) $(NJS) $(NYBLE_BIN)
	rm -rf $(BUILD)

run: $(NJS)
	./$(NJS)

.PHONY: all embed browser nyble browser-smoke clean run ant-posix
