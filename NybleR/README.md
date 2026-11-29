# NybleR

NybleR is the native C/C++ renderer component of Nyble. The `R` means
**Renderer**, not [Rust](# "A compile-time subscription service for LLVM, Cargo, and whatever patience you had left after lunch.").

NybleR exposes a WebGPU-style API to NybleJS while keeping the actual graphics
implementation private. The implementation path is:

```text
Lexbor DOM/CSSOM
    ↓
NybleR style + layout + display list
    ↓
NybleR painter + Trex glyph atlas (FreeType + HarfBuzz)
    ↓
NybleR WebGPU-style native API
    ↓
Tint: full WGSL → SPIR-V / GLSL / MSL
    ↓
Vulkan | Metal | Mesa EGL/OpenGL | CPU software
    ↓
windowed surface (private GLFW) | offscreen readback
```

Windowed presentation and concrete backend selection happen at surface creation,
so the public API stays stable while the native implementation can choose the
best available graphics API.

## Local source policy

NybleR does **not** assume a system Mesa install. Rendering dependencies are
built locally from source submodules:

| Path | Project | Role |
| --- | --- | --- |
| `third_party/lexbor` | Lexbor | HTML5, DOM, CSS, selectors, URL, encoding |
| `third_party/tint` | Tint | Full WGSL parsing/validation and SPIR-V/GLSL/MSL output |
| `third_party/tint/.../spirv-tools` | SPIRV-Tools | SPIR-V validation before a backend consumes a module |
| `third_party/tint/.../glslang` | glslang | Local `glslangValidator` required by Mesa's GLSL build |
| `third_party/glfw` | GLFW 3.5.1 | Private window/surface integration, pinned to `d9d6f0f1f967807ffade6598ea9a631ebaf37a56` |
| `third_party/mesa` | Mesa | OpenGL/EGL compatibility fallback |
| `third_party/trex` | Trex | Glyph atlas and HarfBuzz text shaping |
| `third_party/freetype` | FreeType | Font rasterization for Trex |
| `third_party/harfbuzz` | HarfBuzz | Text shaping for Trex |
| `third_party/stb` | stb | Trex image utilities |

On Windows, Meson also needs Flex and Bison. NybleR downloads pinned
`winflexbison` tools into `NybleR/build/local/bin`, including the `data/` M4
macros next to `win_bison.exe`; no system MSYS2 installation is used.
`tools/meson_clock.py` wraps Meson locally so Windows file timestamps that are a
fraction of a second in the future do not abort configuration.

The Tint checkout is the pinned, read-only Tint mirror. That upstream repository
states that Tint development now happens in Dawn, so this source is treated as a
pinned vendor snapshot; future refreshes can be taken from `dawn/src/tint`.

## Build

Each component SHOULD have a Makefile. From the repository root:

```sh
make -C NybleR deps
make -C NybleR
```

For consuming the installed SDK with CMake or pkg-config, see
[`docs/QUICKSTART.md`](docs/QUICKSTART.md). The install prefix includes
`nybler::nybler` CMake package metadata and `lib/pkgconfig/nybler.pc` alongside
the C/C++ headers and static library.

Targets:

- `lexbor` — build and install local Lexbor into `NybleR/build/local`
- `tint` — fetch Tint's pinned build dependencies with `gclient`, then build Tint and SPIRV-Tools
- `glfw` — build and install the pinned private GLFW into `NybleR/build/local`
- `glslang` — build Tint's vendored glslang and install `glslangValidator`
- `mesa` — build local Mesa with EGL, GLES2, and software GL drivers
- `trex` — build and install Trex, FreeType, and HarfBuzz from local vendored sources
- `deps` — all six local dependency builds
- `nybler` — build the NybleR static library, C/C++ headers, CMake package config, and pkg-config metadata
- `help` — list build targets and overridable variables
- `version-smoke` — verify compile-time version macros, runtime accessors, and result/backend diagnostics
- `dom-smoke` — public `nybler_*` DOM API smoke test: `<h1> hello world </h1>` → `hello world`
- `layout-smoke` — inline style, block boxes, text runs, and display-list smoke test
- `shader-smoke` — instance/adapter/device lifecycle and full WGSL → SPIR-V/GLSL compile smoke test
- `shader-reload-smoke` — transactional WGSL hot reload: descriptor validation, generation counters, diagnostic propagation, and dependent pipeline rebuild
- `debug-overlay-smoke` — retained overlay lines, frame/arena/text/shader stats, and normal painter display-list emission
- `frame-capture-smoke` — versioned binary capture/replay round trip in memory and from disk, including dirty rects and copied text
- `bind-group-smoke` — uniform-buffer, deterministic sampler, and sampled-texture binding with pixel readback across two submissions
- `resources-smoke` — buffers, textures, views, mipmaps, samplers, bind groups, caches, pools, EX pipelines/passes, command buffers, and queue submission smoke test
- `compute-smoke` — buffer-to-buffer copies, compute pass encoding, compute layout validation, and software capability rejection smoke test
- `compute-red-smoke` — WGSL compute shader writes RGBA red into a storage buffer; verifies Vulkan GPU readback and skips cleanly when no windowed Vulkan surface is available
- `vertex-arena-smoke` — retained vertex staging: reuse, geometric growth, capacity limits, deterministic stats, and descriptor validation
- `mesa-smoke` — local Mesa clear, triangle draw, texture-to-buffer copy, and pixel readback smoke test
- `present-smoke` — windowed surface clear, readback, present, and present-mode selection; skips cleanly when no windowed backend is available
- `timestamp-smoke` — windowed Vulkan timestamp queries: descriptor validation, period, write/resolve, ordered readback; skips cleanly when unavailable
- `frame-loop-smoke` — additive surface loop, frame pacing metadata, callback stop, and close-request smoke test
- `paint-smoke` — DOM → layout → display list → colored quads → GPU readback smoke test
- `text-smoke` — DOM → layout → display list → Trex glyph atlas → GPU readback smoke test
- `cpp-api-smoke` — header-only C++ wrapper smoke: buffer write/read, render pass, texture copy, queue submit, readback, programmatic NyPicture rect/text drawing, NyCanvas/NyFont playback, retained vertex arena attachment, advanced GPU resource wrappers, and timestamp-query wrappers
- `offscreen-clear-example` — buildable C quick start: headless clear, texture copy, and pixel readback
- `paint-rect-example` — buildable C++17 quick start: `NyPicture`, `NyCanvas`, and retained vertex arena
- `examples` — build and run both quick-start examples
- `check` — run all eighteen smoke tests and both quick-start examples
- `all` — `deps` plus `nybler`
- `clean` — remove local build outputs

The Tint sync uses `config/tint.gclient`, a minimal checkout that skips Chromium
test infrastructure, CTS, DXC, libc++, protobuf, googletest, benchmark, and
Vulkan validation layers. CIPD dependencies are ignored because CMake uses the
local Ninja/CMake installation. `NYBLER_JOBS` defaults to `2`; raise or lower it
with, for example, `make -C NybleR tint NYBLER_JOBS=1`.

The default Windows Mesa configuration uses `softpipe` with Vulkan disabled
until a local `llvm-config` is available; llvmpipe and lavapipe remain the
intended performance paths. Mesa is compiled with MinGW GCC on Windows because
clang 22 exhausts the paging file while parsing Mesa's generated `api_trace.c`,
even at `-O0`. NybleR and Tint still use clang. `MESA_CC`, `MESA_CXX`,
`MESA_TARGET_FLAGS`, `MESA_BUILDTYPE`, and `MESA_ARGS` can be overridden to
enable LLVM drivers or a different toolchain when available.

## Backend behavior and windowed surfaces

`nybler_init()` accepts `NYBLER_BACKEND_AUTO`, `NYBLER_BACKEND_VULKAN`,
`NYBLER_BACKEND_MESA_VULKAN` (retained as a source-compatible Vulkan selector),
`NYBLER_BACKEND_METAL`, `NYBLER_BACKEND_MESA_GL`, `NYBLER_BACKEND_NULL`, and
`NYBLER_BACKEND_SOFTWARE`. `NULL` keeps its original offscreen meaning;
`SOFTWARE` and `NULL` both select the CPU texture path for a windowed surface.

Headless devices keep the existing offscreen Mesa path. With `AUTO`, a headless
device uses Mesa GL when EGL/GLES initialization succeeds and otherwise falls
back to the software texture path; an explicit `NYBLER_BACKEND_MESA_GL` request
that cannot initialize still reports `NYBLER_ERROR_BACKEND_UNAVAILABLE`.

Windowed presentation is additive. Call `nybler_device_create_surface()` before
recording commands against the surface texture, then
`nybler_surface_current_texture()`, `nybler_surface_present()`, and
`nybler_surface_poll_events()` as needed. `AUTO` non-headless devices defer
concrete backend selection to surface creation: on Apple the order is Metal,
then Vulkan through MoltenVK when available; elsewhere Vulkan is preferred. Mesa
EGL/OpenGL is the compatibility fallback, and the CPU software path is the last
resort. An explicit backend request is not silently replaced.

The frame loop is also additive native API; NybleJS, the CLI, and the REPL are
unchanged. `nybler_surface_set_event_callback()` receives keyboard, character,
pointer, scroll, focus, resize, and close events. Binding a document with
`nybler_surface_bind_event_document()` makes pointer events target the DOM node
under the cursor; pass an explicit layout to reuse one the caller owns, or pass
`NULL` to let the surface compute one on demand. Setting `event->handled` on a
close event cancels the close. `nybler_surface_run_loop()` supplies monotonic
frame timing and optional event polling and presenting; the frame callback
returns `NYBLER_FRAME_STOP` to exit, and `nybler_surface_set_should_close()`
requests a normal close from the application side. All event values are NybleR
enums; no GLFW type crosses the installed headers.

Frame pacing is additive too. `nybler_device_create_surface_ex()` selects a
`NyblerPresentMode` from a versioned descriptor; omitting it keeps the original
FIFO default. `nybler_surface_get_supported_present_modes()` returns a bit mask,
and `nybler_surface_set_present_mode()` rejects modes the surface does not
support instead of silently substituting FIFO. Vulkan maps FIFO, FIFO relaxed,
immediate, and mailbox to the matching `VkPresentModeKHR` values and recreates
the swapchain when the mode changes. Mesa, Metal, and software surfaces report
FIFO only. `target_fps` in `nybler_surface_run_loop()` remains the CPU-side cap
and composes with the presentation mode. C++ callers use `create_surface_ex()`,
`Surface::present_mode()`, `Surface::supported_present_modes()`, and
`Surface::set_present_mode()`.

GPU timestamp queries are additive and Vulkan-only. When the selected queue
reports valid timestamp bits and the device reports a positive timestamp period,
`nybler_device_get_capabilities()` includes
`NYBLER_CAPABILITY_TIMESTAMP_QUERIES` and
`nybler_device_get_timestamp_period()` returns nanoseconds per tick.
`nybler_device_create_query_set()` creates a timestamp-only query set from a
versioned descriptor; `nybler_command_encoder_write_timestamp()` and
`nybler_command_encoder_resolve_query_set()` must be recorded outside passes.
Resolve destinations need `NYBLER_BUFFER_USAGE_QUERY_RESOLVE | COPY_DST`, an
8-byte aligned offset, and room for eight bytes per query. Vulkan copies query
results with availability bits into a transient staging buffer, compacts
available ticks on the CPU, and uploads them to the destination shadow so
`nybler_buffer_read()` exposes raw ticks without waiting on unwritten queries.
Mesa GL, Metal, software, and Vulkan devices without the feature reject queries
with `NYBLER_ERROR_UNSUPPORTED`. C++ callers use `QuerySet`,
`Device::create_query_set()`, `Device::timestamp_period()`,
`CommandEncoder::write_timestamp()`, and `CommandEncoder::resolve_query_set()`.

Windows are created through a private GLFW 3.5.1 runtime bridge. GLFW, Vulkan,
Metal, Mesa, and all backend headers stay inside `NybleR/src`; no GLFW types or
symbols appear in the installed `nybler.h`/`nybler.hpp` or in the stable
`nybler_*` ABI. GLFW is pinned to commit
`d9d6f0f1f967807ffade6598ea9a631ebaf37a56` and loaded dynamically, so consumers
do not link against it directly.

`src/vulkan_backend.c` is a real Vulkan backend: it loads the Vulkan loader at
runtime, creates an instance/device, uses GLFW for `VkSurfaceKHR`, builds a
swapchain, translates WebGPU-style resources and commands, and presents through
`vkQueuePresentKHR`. `src/metal_backend.mm` is a real Apple backend: it draws
through `CAMetalLayer`/`MTLCommandQueue`, generates MSL with Tint, and presents
drawables. `src/mesa_backend.c` remains the EGL/GLES compatibility fallback.
When no graphics API is usable, `src/backend_dispatch.c` provides a CPU texture
fallback so readback and presentation still work.

The Mesa backend resolves `libEGL`/`libGLESv2` entry points at runtime through
the small internal loader in `src/backend_loader.c`, so the stable `nybler_*`
ABI does not link against a Mesa build. Consumers must make the locally built
DLLs in `NybleR/build/local/bin` discoverable (for example via `PATH` on
Windows). `make -C NybleR check` sets this path for every smoke test. The POSIX
CI job compiles that same loader into a mock-library smoke test, so CI exercises
the real `dlopen`/`dlsym` path without needing a GPU driver. The macOS CI job
compiles the real Objective-C++ Metal backend and runs `present-smoke` against
an AppKit window shim.

Shader modules always store SPIR-V. WGSL is compiled and validated by Tint, and
SPIR-V is validated with the locally built SPIRV-Tools before any backend
consumes it. Vulkan uses the validated SPIR-V directly; Metal receives MSL
generated from the original WGSL with deterministic resource slots; Mesa GL
receives pipeline-specific GLSL ES 300. Features a backend cannot express are
reported as normal WebGPU capability rejections, not as a WGSL subset parser.

Bind groups work beyond the text renderer: the Mesa backend reads uniform blocks
from each pipeline's generated GLSL, assigns them to WebGPU binding numbers with
`glUniformBlockBinding`, and uploads the matching bound buffers to those binding
points. Tint names combined texture/sampler uniforms as
`nybler_sampler_<texture-binding>_<sampler-binding>`, so the backend resolves the
right sampled texture by binding number instead of entry order. GLSL ES 300 does
not allow `layout(binding = N)` on buffers or samplers, so the shader bridge
strips it and keeps the number in a generated `// nybler_binding N` annotation.
Storage buffers need GLES 3.1 shader storage blocks; on the local GLES 3.0
backend they are reported as a normal backend capability rejection.

`nybler_command_encoder_copy_texture_to_buffer()` records a WebGPU-shaped
texture readback into a `NYBLER_BUFFER_USAGE_COPY_DST` buffer. `bytes_per_row`
must be at least the packed row size; rows are packed into the destination
without a 256-byte alignment requirement. `nybler_buffer_read()` then exposes
the result. Backend-specific format or usage rejections are normal WebGPU
capability behavior.

Compute is additive native API. `nybler_device_create_compute_pipeline()` accepts
a validated SPIR-V module, an entry point, and an optional bind group layout whose
entries expose `NYBLER_SHADER_STAGE_COMPUTE`. A command encoder can open a compute
pass, set its pipeline and bind group 0, dispatch workgroups, and end the pass.
Additional compute bind group indices are rejected because the pipeline
descriptor exposes a single layout. Buffer copies must not overlap when source
and destination are the same buffer.
`nybler_command_encoder_copy_buffer_to_buffer()` records copies outside passes;
`nybler_buffer_read()` sees the destination after the command buffer is
submitted. Vulkan creates real `VkComputePipeline` objects and dispatches through
a graphics+compute queue family; Metal creates `MTLComputePipelineState` objects
and reads `@workgroup_size` from the original WGSL. Mesa GL and the CPU software
fallback have no compute stage, so they return `NYBLER_ERROR_UNSUPPORTED` as a
normal WebGPU capability rejection rather than pretending to execute shaders.

Advanced GPU resources are additive and capability-gated.
`nybler_device_get_capabilities()` reports texture views, mipmap generation,
MSAA, depth/stencil, texture arrays, comparison samplers, pipeline caches, and
descriptor pooling. Texture views borrow their texture and let EX bind groups and
EX render passes select a mip level, array layer, resolve target, or depth plane.
`nybler_device_create_texture_ex()` uploads packed mip levels, and
`nybler_command_encoder_generate_mipmaps()` records GPU mipmap generation.
`nybler_device_create_render_pipeline_ex()` adds sample count, depth/stencil
state, and an optional pipeline cache; cache data is opaque and backend-specific.
`nybler_descriptor_pool_create_bind_group()` allocates groups from a bounded
pool, and groups must be released before their pool. EX render passes use view
attachments; multisample color attachments require a single-sample resolve view,
and depth/stencil attachments must match the color sample count. Vulkan and
MesaVulkan advertise the advanced render-pass, cache, and pooling capabilities;
Metal currently advertises views, mipmaps, arrays, and comparison samplers but
rejects the advanced pass/cache/pool APIs honestly. Mesa GL and the CPU fallback
reject unsupported combinations with `NYBLER_ERROR_UNSUPPORTED`.

Programmatic display lists use `nybler_display_list_create()`,
`nybler_display_list_append_rect()`, and `nybler_display_list_append_text()`.
Text is copied into the list, and `nybler_display_list_release()` frees it.
Retained frames can call `nybler_display_list_clear()` to keep the item
allocation, `nybler_display_list_reserve()` to pre-size it, and
`nybler_layout_display_list_into()` to refill an existing list instead of
allocating a new one. The original `nybler_layout_display_list()` still returns
a fresh list.

Diagnostics are part of the public surface. `nybler.h` defines
`NYBLER_VERSION_MAJOR`, `NYBLER_VERSION_MINOR`, `NYBLER_VERSION_PATCH`,
`NYBLER_VERSION_STRING`, and `NYBLER_VERSION_NUMBER`; `nybler_version_string()`
and `nybler_version_number()` report the linked library version.
`nybler_result_string()` and `nybler_backend_string()` provide stable lowercase
names for logs and errors, including `"unknown"` for out-of-range values.

The header-only `nybler.hpp` uses WebGPU names for GPU objects (`Buffer`,
`Texture`, `TextureView`, `BindGroup`, `PipelineCache`, `DescriptorPool`,
`QuerySet`, `RenderPipeline`, `ComputePipeline`, `Surface`, `CommandEncoder`,
`RenderPassEncoder`, `ComputePassEncoder`, `CommandBuffer`, `Queue`) and NybleR's own Ny-prefixed
names for painting (`NyCanvas`, `NyPicture`, `NyFont`, `NyVertexArena`, `NyPaint`), with `NyColor`,
`NyRect`, `NyViewport`, `NyExtent3D`, `NyOrigin3D`, and `NyPictureItem` value
aliases. These are NybleR names, not verbatim Skia names. Owned types expose
`native_handle()`, `valid()`, `reset()`, and move semantics; pass encoders and
queues borrow their parent. `Buffer` adds typed and byte-vector write/read
helpers, and `CommandEncoder` builds WebGPU-shaped copy views from wrapper
handles for both texture and buffer copies. `Queue::submit()` detaches submitted
command buffers because the C API consumes them, preventing double release.
`Backend` exposes `Auto`, `MesaVulkan`, `MesaGL`, `Null`, `Metal`, `Vulkan`, and
`Software`; `Surface` borrows its device and its current texture. `BufferUsage`,
`TextureUsage`, `ShaderStage`, `Modifier`, and `FrameLoopFlag` are typed bit
masks with `|`, `&`, `^`, and `~` operators; `nybler::flags()` combines them into
the `uint32_t` bit fields used by the C ABI.

`NyPicture` wraps a display list, either produced by layout or built
programmatically with `append_rect()` and `append_text()`.
`NyCanvas::draw_picture()` plays it through the existing painter bridge, while
`draw_rect()` and `draw_text()` are one-shot conveniences that build and submit
a single-item picture. `NyCanvas::set_font()` attaches a Trex-backed `NyFont`;
`clear_font()` detaches it. All of this goes through the stable `nybler_*` C
ABI; the new display-list entry points are additive.

`nybler_painter_create()` and `nybler_painter_record()` bridge layout to GPU
commands. A painter owns full-WGSL shaders, a render pipeline, and vertex
buffers; recording walks a display list and turns visible `BOX` rects into
clip-space quads with per-vertex colors. Transparent items are skipped. The
painter begins and ends the render pass, so callers finish and submit the
encoder themselves. Release the painter only after submitted commands are no
longer in use.

Painting can opt into a retained vertex arena. Without one, each
`nybler_painter_record()` call allocates fresh host arrays and GPU vertex
buffers and appends them to a painter-owned list. With
`nybler_painter_set_vertex_arena()`, an arena reuses host staging and its two
GPU vertex buffers across frames, writes updated vertex data with
`nybler_buffer_write()`, and grows capacity geometrically only when needed.
Growth retires the old GPU buffer without freeing it, so command buffers
recorded earlier stay valid until `nybler_vertex_arena_release()`. Retired
buffers are retained until release, so an unbounded arena trades GPU memory for
fewer allocations as it grows. Clear the arena from a painter before releasing
it because the painter only borrows the pointer. The versioned descriptor sets
an initial and optional maximum vertex capacity; exceeding the maximum is a
normal `NYBLER_ERROR_INVALID_ARGUMENT`, and
`nybler_vertex_arena_get_stats()` exposes deterministic counters for reuse,
growth, and allocation. The C++ wrapper exposes this as `NyVertexArena` and
`NyCanvas::set_vertex_arena()`. Painters without an attached arena keep their
original behavior, so the feature is additive.

Damage-aware painting is also additive. `nybler_surface_add_dirty_rect()`
records CPU-side damage in surface pixels; resize clears the accumulated rects.
The rects are hints and are never applied automatically. Pass them to
`nybler_painter_record_dirty()` to draw only whole display items whose bounds
intersect damage. A NULL list, zero count, or empty rect keeps the original
full-frame painter behavior. The C++ wrappers expose these as
`Surface::add_dirty_rect()`/`clear_dirty_rects()` and
`NyCanvas::draw_picture_dirty()`.

`nybler_text_renderer_create()` builds a real glyph pipeline from a font file
using Trex (FreeType rasterization and HarfBuzz shaping). It owns an RGBA glyph
atlas texture, a nearest-filter sampler, a bind group, full-WGSL text shaders,
and a textured render pipeline. Attach it to a painter with
`nybler_painter_set_text_renderer()`; the painter borrows the renderer, which
must stay alive while commands are in use. After attachment, visible `TEXT`
display items are shaped into glyph quads with UVs and drawn in the same render
pass as colored boxes. `NyblerTextureDescriptor.initial_data` supplies the
atlas upload. The Mesa backend discovers the combined sampler uniform Tint emits
for that bind group and samples coverage from the atlas; both the colored and
textured shader modules are fully validated as WGSL and compiled to SPIR-V by
Tint. Render-pipeline creation translates each module's own WGSL entry point to
GLSL ES 300, so these are pipeline-specific programs rather than fixed variants.

The original create function still seeds an ASCII charset.
`nybler_text_renderer_create_ex()` seeds a custom charset from versioned
descriptors, optionally including ASCII; `nybler_text_renderer_ensure_codepoints()`
and `nybler_text_renderer_ensure_glyphs()` add codepoints and UTF-8 text later.
A new codepoint rebuilds the atlas texture and bind group, while retired
generations stay alive until renderer release so already recorded command
buffers remain valid. `nybler_text_renderer_get_stats()` reports atlas size,
glyph count, repacks, and retired generations; the C++ wrapper exposes these as
`create_font_ex()`, `NyFont::ensure_codepoints()`, `NyFont::ensure_glyphs()`, and
`NyFont::stats()`.

`depot_tools`, CMake, Ninja, Meson, Python, and an LLVM-capable toolchain are
build tools. No [Rust](# "The ancient ritual of convincing five build systems to agree on a toolchain, then paying for the disagreement in disk space and existential dread.") bootstrap, MSVC, BoringSSL, or WSL is required. NybleR uses
clang with C++20 for its own sources and Trex bridge; Mesa on Windows uses MinGW
GCC as described above.
