# NybleR quick start

This guide is for consumers of the native NybleR SDK. NybleR is C11/C++17 at
the public header boundary; the implementation may use C++20 internally. The
stable ABI is the `nybler_*` C API, with `nybler::` C++17 conveniences in
`nybler/nybler.hpp`.

## 1. Build and install locally

NybleR builds its renderer dependencies from the vendored submodules; it does
not consume a system Mesa or Tint install.

```sh
make -C NybleR deps
make -C NybleR nybler
```

`make -C NybleR help` lists the build targets and the variables that can be
overridden (`NYBLER_JOBS`, `NYBLER_CC`, `NYBLER_CXX`, `PREFIX`, `BUILD`,
`BUILD_TYPE`, `CMAKE_GENERATOR`, and `MESA_ARGS`).

The default install prefix is `NybleR/build/local`. After `nybler` finishes it
contains:

```text
include/nybler/nybler.h
include/nybler/nybler.hpp
lib/nybler.lib              # Windows
lib/libnybler.a             # POSIX
lib/cmake/nybler/nybler-config.cmake
lib/cmake/nybler/nybler-config-version.cmake
lib/pkgconfig/nybler.pc
```

The same prefix also holds the locally built Lexbor, Tint, SPIRV-Tools, Trex,
FreeType, and HarfBuzz static libraries. Keep it intact when linking NybleR.

## 2. Consume from CMake

Point `CMAKE_PREFIX_PATH` at the install prefix:

```sh
cmake -S app -B app/build -DCMAKE_PREFIX_PATH=/path/to/NybleR/build/local
cmake --build app/build
```

```cmake
cmake_minimum_required(VERSION 3.20)
# C source is supported, but the static library contains C++ dependencies, so
# the project must enable CXX for the final link step.
project(app LANGUAGES C CXX)

find_package(nybler CONFIG REQUIRED)

add_executable(app main.c)
target_link_libraries(app PRIVATE nybler::nybler)
```

The imported `nybler::nybler` target carries the include directory, the
locally built dependency archives, and the C++ link-language requirement. The
install tree may be moved or copied; dependency paths are rebuilt relative to
the package prefix.

## 3. Consume with pkg-config

```sh
export PKG_CONFIG_PATH=/path/to/NybleR/build/local/lib/pkgconfig

c++ -std=c++17 -x c main.c \
  $(pkg-config --cflags nybler) \
  $(pkg-config --static --libs nybler) \
  -o app
```

Use a C++ driver for the link step even when the source is C: the static
library includes Tint and other C++ archives. NybleR is installed as a static
library, so use `pkg-config --static`; the private dependency libraries and
platform system libraries are recorded in `Libs.private`. The generated
`nybler.pc` resolves its prefix from its own location, so it stays valid when
the install tree is relocated.

## 4. Build the examples

```sh
make -C NybleR examples
```

- `examples/offscreen_clear.c` is a minimal C program: initialize a headless
  device, clear an RGBA8 texture, copy it to a buffer, and read a pixel back.
- `examples/paint_rect.cpp` is a C++17 program: build a `nybler::NyPicture`,
  play it with `nybler::NyCanvas`, attach a `nybler::NyVertexArena`, and read
  back a green rectangle.

The C example selects `NYBLER_BACKEND_SOFTWARE` so its clear/readback path runs
anywhere. The C++ example requests `NYBLER_BACKEND_MESA_GL` because the software
fallback clears textures but does not rasterize draw commands; it prints a clean
skip when Mesa GL is unavailable. Replace either choice with
`NYBLER_BACKEND_AUTO`, Vulkan, or Metal in a real application.

## 5. Runtime library discovery

The Mesa EGL/GLES entry points are loaded privately at runtime. Consumers must
make the locally built runtime libraries discoverable:

- Windows: add `NybleR/build/local/bin` to `PATH`.
- Linux: add `NybleR/build/local/lib` to `LD_LIBRARY_PATH`.
- macOS: add `NybleR/build/local/lib` to `DYLD_LIBRARY_PATH` if needed.

The stable headers contain no GLFW types or symbols; GLFW 3.5.1 is pinned and
loaded privately by the windowed surface bridge. Consumers never link GLFW
directly.

## 6. Version and diagnostics

The public header exposes compile-time version macros, and the library exposes
runtime accessors:

```c
#include <nybler/nybler.h>
#include <stdio.h>

int main(void) {
  printf("NybleR %s (0x%08x)\n",
         NYBLER_VERSION_STRING, NYBLER_VERSION_NUMBER);
  printf("runtime: %s (0x%08x)\n",
         nybler_version_string(), nybler_version_number());
  printf("last result: %s\n", nybler_result_string(NYBLER_OK));
  printf("backend: %s\n", nybler_backend_string(NYBLER_BACKEND_AUTO));
  return 0;
}
```

`nybler_result_string()` and `nybler_backend_string()` return stable lowercase
strings and `"unknown"` for values outside the published enums. The C++ wrapper
also provides `nybler::version()`, `nybler::result_string()`, and
`nybler::backend_string()`.

Run `make -C NybleR version-smoke` to verify that compile-time and runtime
version information agree.

## 7. Ownership and lifetime rules

- Instance: `nybler_init()` / `nybler_shutdown()` bracket the process.
- Adapter and device: release a device before its adapter.
- Queue: borrowed from the device; do not release it.
- Textures, buffers, shaders, pipelines, samplers, and bind groups: owned;
  release them before the device they came from.
- Command buffer: `nybler_queue_submit()` consumes it; set the local pointer to
  `NULL` after a successful submission rather than releasing it again.
- Command encoder: release after finishing and submitting its command buffers.
- Painter (`NyCanvas`): release only after submitted command buffers that use
  its shaders and vertex buffers are no longer in use.
- Vertex arena: borrowed by a painter. Call
  `nybler_painter_set_vertex_arena(painter, NULL)` before
  `nybler_vertex_arena_release()`; growth retires old GPU buffers until arena
  release so previously recorded command buffers stay valid.
- Display list (`NyPicture`) produced from a layout: borrowed from that layout;
  release the picture first.

Versioned descriptors must set `version = 1` and leave `flags` at zero. An
unknown version or flag is `NYBLER_ERROR_UNSUPPORTED`, not a silent partial
initialization.

## 8. Backend expectations

- Prefer Vulkan on non-Apple platforms.
- On Apple, prefer native Metal, then Vulkan through MoltenVK when available.
- Mesa EGL/OpenGL is the compatibility fallback.
- The CPU software path is the last resort and is deterministic for offscreen
  readback and examples.

`NYBLER_BACKEND_AUTO` lets surface creation choose the concrete backend. An
explicit request is not silently replaced. Unsupported features such as
compute on Mesa GL or the software fallback are normal WebGPU-style
`NYBLER_ERROR_UNSUPPORTED` capability rejections rather than shader parsing
errors. WGSL is fully compiled and SPIR-V is validated internally; callers do
not need to link Tint or SPIRV-Tools themselves.
