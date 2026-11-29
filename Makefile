# Nyble top-level build driver.
#
# There is no component build inside this file. This Makefile drives the two
# subprojects in the right order and produces the main `nyble` browser binary:
#
#   1. NybleR: native renderer and its vendored dependencies.
#   2. NybleJS: SpiderMonkey-style JS embedding + browser host.
#   3. Final link: NybleJS `nyble` target links the installed NybleR SDK.
#
# On Windows the whole chain uses Zig's MinGW target so the JS host, libant,
# renderer, and static dependencies share one ABI. No MSVC runtime flags.

NYBLE_ROOT_DIR := $(CURDIR)
NYBLEJS_DIR := $(NYBLE_ROOT_DIR)/NybleJS
NYBLER_DIR := $(NYBLE_ROOT_DIR)/NybleR

ifeq ($(OS),Windows_NT)
  HOST_WINDOWS := 1
  USE_ZIG ?= 1
  NYBLE_ZIG_TARGET ?= x86_64-windows-gnu
  EXE_SUFFIX := .exe
  ZIG_ANT_DIR ?= ../third_party/ant/build-embed-zig/libant
else
  HOST_POSIX := 1
  USE_ZIG ?= 0
  NYBLE_ZIG_TARGET ?=
  EXE_SUFFIX :=
endif

ZIG ?= zig
BUILD ?= build-zig
NYBLEJS_BUILD ?= $(BUILD)
NYBLER_BUILD ?= $(BUILD)
NYBLER_JOBS ?= 2
NYBLER_DEPOT_TOOLS ?= $(NYBLER_DIR)/build/depot_tools

ZIG_ENV = ZIG=$(ZIG) NYBLE_ZIG_TARGET=$(NYBLE_ZIG_TARGET)

# The Windows Zig libant dist is built from the same submodule the packaged
# dist comes from. POSIX keeps NybleJS's native Meson embed dist.
ifdef HOST_WINDOWS
  ANT_DIR_ARG = ANT_DIR=$(if $(filter 1,$(USE_ZIG)),$(ZIG_ANT_DIR),../tools/ant)
else
  ANT_DIR_ARG =
endif

NYBLE_OUTPUT := $(NYBLEJS_DIR)/nyble$(EXE_SUFFIX)
NYBLE_BROWSER_SMOKE := examples/browser_frame_loop.js

.PHONY: all nyble nybler nyble-js check smoke browser-smoke clean help

all: nyble

nyble: nybler nyble-js
	@echo "Nyble browser binary: $(NYBLE_OUTPUT)"

nybler:
	$(ZIG_ENV) $(MAKE) -C $(NYBLER_DIR) deps nybler \
		BUILD=$(NYBLER_BUILD) NYBLER_JOBS=$(NYBLER_JOBS) USE_ZIG=$(USE_ZIG) \
		DEPOT_TOOLS=$(NYBLER_DEPOT_TOOLS)

nyble-js:
	$(ZIG_ENV) $(MAKE) -C $(NYBLEJS_DIR) nyble \
		BUILD=$(NYBLEJS_BUILD) USE_ZIG=$(USE_ZIG) $(ANT_DIR_ARG) \
		NYBLER_BUILD=$(NYBLER_BUILD) NYBLER_JOBS=$(NYBLER_JOBS)

check: nyble
	$(MAKE) browser-smoke

smoke browser-smoke: nyble
	$(ZIG_ENV) $(MAKE) -C $(NYBLEJS_DIR) browser-smoke \
		BUILD=$(NYBLEJS_BUILD) USE_ZIG=$(USE_ZIG) $(ANT_DIR_ARG) \
		NYBLER_BUILD=$(NYBLER_BUILD) NYBLER_JOBS=$(NYBLER_JOBS)

clean:
	$(MAKE) -C $(NYBLEJS_DIR) clean BUILD=$(NYBLEJS_BUILD) USE_ZIG=$(USE_ZIG)
	$(MAKE) -C $(NYBLER_DIR) clean BUILD=$(NYBLER_BUILD) USE_ZIG=$(USE_ZIG)

help:
	@echo "Targets:"
	@echo "  all / nyble       Build NybleR, then link the main nyble browser binary"
	@echo "  nybler            Build only the native renderer + vendored deps"
	@echo "  nyble-js          Build only the main JS/browser host (requires NybleR)"
	@echo "  smoke             Run the browser frame-loop smoke"
	@echo "  check             Alias for smoke"
	@echo "  clean             Clean both component build trees"
	@echo ""
	@echo "Overrides: BUILD, NYBLEJS_BUILD, NYBLER_BUILD, USE_ZIG, NYBLER_JOBS, ZIG"
