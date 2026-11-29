# NybleR architecture

NybleR is split into a browser-facing front half and a GPU-facing back half.

```text
HTML/CSS bytes
    ↓
Lexbor: DOM + CSSOM + selectors
    ↓
NybleR style resolution
    ↓
NybleR layout box tree
    ↓
NybleR display list
    ↓
NybleR painter: colored quads + Trex glyph atlas
    ↓
NybleR WebGPU-style native API
    ↓
Tint: WGSL → SPIR-V / GLSL / MSL
    ↓
private backend dispatch
    ↓
Vulkan | Metal | Mesa EGL/OpenGL | CPU software
    ↓
windowed surface (private GLFW) | offscreen readback
```

## Public API

The stable public surface is a C ABI in `include/nybler/nybler.h`, with a small
C++ wrapper in `include/nybler/nybler.hpp`.

The API is WebGPU-shaped for rendering and DOM-shaped for platform work:

- parsed documents and borrowed node handles from HTML bytes
- node traversal, local names, attributes, and text content
- style/layout objects, node rectangles, and display-list items
- programmatic display lists with rect and text items
- instance/adapter/device
- buffers, textures, samplers
- shader modules with transactional WGSL reload
- bind group layouts and bind groups
- render/compute pipelines with explicit vertex attributes
- NybleR NyCanvas over NyPicture display lists
- Trex-backed NyFont (glyph atlas, sampler, bind group, text pipeline)
- command encoders and pass encoders
- texture-to-buffer copy views and buffer readback
- windowed surfaces and presentation through a private GLFW bridge
- native surface events and monotonic frame-loop callbacks
- queue submission, texture readback, and surface present
- debug overlays built from ordinary display-list items
- versioned frame capture and replay for deterministic display-list playback

`nybler.hpp` stays a thin, header-only layer over that C ABI. GPU objects keep
WebGPU names (`Buffer`, `Texture`, `Surface`, `CommandEncoder`, `CommandBuffer`); painting
uses NybleR's Ny-prefixed names (`NyCanvas`, `NyPicture`, `NyFont`, `NyPaint`)
rather than verbatim Skia names, plus `NyColor`, `NyRect`, `NyViewport`,
`NyExtent3D`, `NyOrigin3D`, and `NyPictureItem` value aliases. Owned wrappers
delete copy, support move, and release through the matching `nybler_*_release()`
function.
`RenderPassEncoder` and `Queue` are borrowed handles; the former ends an open
pass on destruction. The copy/readback helpers build
`NyblerImageCopyTexture`/`NyblerImageCopyBuffer` views from wrapper handles,
and `Queue::submit()` transfers `CommandBuffer` ownership to the C API because
`nybler_queue_submit()` consumes command buffers. `NyPicture::append_rect()`
and `append_text()` build a list through additive `nybler_display_list_*`
entry points; `NyCanvas::draw_picture()` plays it through
`nybler_painter_record()`, and `draw_rect()`/`draw_text()` are one-shot
conveniences over that path. `NyCanvas::set_font()` attaches a Trex-backed
`NyFont`. Existing C API names and behavior are unchanged.

Lexbor stays private behind `src/document.c`; callers never see Lexbor types or
headers in `nybler.h`. Document parsing initializes Lexbor's CSSOM before HTML
parsing, so `<style>` text and `style` attributes are parsed and cascaded by
Lexbor. `src/document.c` exposes only serialized computed values to
`src/layout.c`, which consumes the public DOM API, computes block boxes and text
runs, and produces borrowed display-list items. Display lists own copies of
their text so they can outlive a layout object; layouts borrow their source
document.

`src/paint.c` is the display-list paint bridge. `NyblerPainter` owns the
full-WGSL shaders, pipeline, and vertex buffers used to draw `BOX` items as
clip-space quads with per-vertex colors. With an attached `NyblerTextRenderer`,
`TEXT` items are shaped by `src/text.cpp` into textured glyph quads instead.
The bridge computes NDC from the layout viewport and item rectangles, skips
transparent or empty items, then records colored and textured draws in one
normal render pass through the public WebGPU-shaped API. Callers keep the
painter and its borrowed text renderer alive until submitted command buffers
are done.

`src/paint.c` also implements the optional retained vertex arena. By default
each paint call allocates host arrays and two GPU buffers. With an attached
`NyblerVertexArena`, those allocations are replaced by persistent host staging
and reused vertex buffers; frames write updated vertex data through
`nybler_buffer_write()`. Capacity grows geometrically, and retired buffers stay
owned by the arena so earlier command buffers remain valid. The arena is owned
by the caller and borrowed by the painter, and its versioned descriptor caps
capacity when requested. Deterministic counters make reuse testable without
backend-specific timing.

`src/text.cpp` is the only file that includes Trex headers. It wraps Trex's
`Atlas` and `TextShaper` (backed by FreeType and HarfBuzz), uploads the RGBA
atlas through `NyblerTextureDescriptor.initial_data`, and creates the sampler,
bind group layout, bind group, WGSL shader modules, and textured render pipeline
used by the painter. Glyph positions and UVs are emitted as 32-byte vertices
(position.xy, uv.xy, color.rgba); codepoints are shaped through HarfBuzz rather
than approximated as colored boxes.

`src/resources.c` implements the WebGPU-style object graph. Devices borrow
adapters, resources and queues borrow devices, render and compute pass encoders
borrow their command encoder, and command buffers are consumed by
`nybler_queue_submit()`. Command buffers record validated render-pass,
compute-pass, texture-copy, and buffer-copy commands; submission executes them
through the selected backend before consuming them. Passes cannot be nested, and
copies are rejected while a pass is active.

`src/backend_dispatch.c` is the private backend boundary. `src/resources.c` and
`src/instance.c` call it instead of depending on Mesa, Vulkan, Metal, or GLFW.
Headless devices use the offscreen Mesa path; with `AUTO`, a headless device
falls back to the CPU software path when Mesa cannot initialize, while an
explicit Mesa GL request reports `NYBLER_ERROR_BACKEND_UNAVAILABLE`.

`src/surface.c` implements the additive windowed surface API. `AUTO`
non-headless devices defer selection to `nybler_device_create_surface()`: Apple
prefers Metal, then Vulkan through MoltenVK; other platforms prefer Vulkan.
Mesa EGL/OpenGL is the compatibility fallback and the CPU texture path is the
last resort. Explicit backend requests are honored without silent substitution.
The same file owns the additive event/frame-loop layer: it drains private GLFW
events, translates them to browser-like `NyblerEvent` values, hit-tests pointer
events against the bound document's layout display list, and drives monotonic
frame pacing from `nybler_surface_run_loop()`.

`src/glfw_window.c` is a private, runtime-loaded GLFW 3.5.1 bridge (pinned to
`d9d6f0f1f967807ffade6598ea9a631ebaf37a56`). It supplies windows, native handles,
EGL surfaces for Mesa, `VkSurfaceKHR` for Vulkan, and a small queued input bridge
for close, focus, key, character, pointer, and scroll events. No GLFW type or
symbol is exposed by `include/nybler`, and the stable `nybler_*` ABI does not
link GLFW.

`src/vulkan_backend.c` is a real Vulkan backend. It dynamically loads the
Vulkan loader, creates an instance/device, uses GLFW for the surface, builds a
swapchain, allocates backend resources, translates WebGPU-style commands, and
presents with `vkQueuePresentKHR`. It prefers a graphics+compute queue family,
creates real compute pipelines, inserts host/transfer/compute barriers around
dispatches, and stages buffer copies and readback through transient command
buffers. Timestamp queries use a resettable `VkQueryPool`, staged
`vkCmdCopyQueryPoolResults` with availability bits, and CPU-side compaction to
eight-byte ticks; the capability is advertised only when the selected queue
reports `timestampValidBits` and the device reports a positive timestamp period.
`src/metal_backend.mm` is a real Apple Metal backend that renders to a
`CAMetalLayer`, generates MSL through Tint, creates compute pipeline states from
the original WGSL's `@workgroup_size`, and presents drawables. Both compile only
behind the private dispatch; non-Apple builds use `src/metal_backend_stub.c`.

`src/mesa_backend.c` is the EGL/GLES compatibility fallback. It resolves EGL and
GLES entry points through `src/backend_loader.c`, creates an offscreen
pbuffer/surfaceless context or borrows GLFW's EGL surface, backs WebGPU-style
textures with GLES textures and framebuffer objects, and executes clear, draw,
and copy commands. Keeping the loader in its own source lets POSIX CI compile
the exact `dlopen`/`dlsym` path against a mock shared library.

When no graphics API is available, `src/backend_dispatch.c` uses a CPU texture
path so texture creation, clear/copy recording, readback, and surface present
still work. This is a fallback, not a replacement for the native backends.
Neither the CPU path nor GLES 3.0 has a compute stage: both reject compute
pipeline creation and dispatch with `NYBLER_ERROR_UNSUPPORTED`. Buffer copies on
those paths use `memmove()` into the CPU shadow buffer.

The Mesa draw path honors bind groups generically. It discovers uniform blocks in
the pipeline's generated GLSL, assigns each block to the WebGPU binding number
recorded by the shader bridge, and uploads the matching bound buffer to that
binding point. Tint names combined texture/sampler uniforms deterministically as
`nybler_sampler_<texture-binding>_<sampler-binding>`, so the backend resolves the
sampled texture by binding number rather than bind-group entry order. No sampler
name is hardcoded in the backend. The colored, textured, and bind-group smoke
programs are translations of their own WGSL modules and entry points, not fixed
validation shaders. GLES 3.0 has no shader storage blocks, so WGSL storage
buffers remain a normal backend capability rejection on this backend.

Dawn, SDL3 GPU, and raylib are not the public API. They are possible future
implementation details behind this surface.

## Shader strategy

NybleR accepts full WGSL source through Tint. The preferred binary IR is SPIR-V.
`src/shader_bridge.cpp` is the only C++ file that includes Tint headers; it
exposes small `extern "C"` entry points used by `src/instance.c` and
`src/resources.c`.

```text
WGSL → Tint → SPIR-V → SPIRV-Tools validation → Vulkan
WGSL → Tint → SPIR-V validation + Tint AST → GLSL ES 300 → Mesa GL
WGSL → Tint → MSL with deterministic slots → Apple Metal
SPIR-V input → Tint/SPIRV-Tools validation → Vulkan
```

`nybler_shader_compile()` exposes standalone compilation for tooling and tests.
Shader modules always store SPIR-V; failures carry Tint diagnostics through the
optional `out_error` parameter. Every WGSL module is still parsed, validated,
and compiled to SPIR-V at creation time, including modules used by Mesa GL.
Backend pipelines validate stored SPIR-V with the locally built SPIRV-Tools
before a backend consumes it. Vulkan consumes that SPIR-V directly; Metal
receives MSL generated by Tint from each module's original WGSL with stable
resource slots assigned by the pipeline layout. MSL translation validates the
requested entry point against the parsed WGSL AST, so comments or unrelated
identifiers cannot satisfy a pipeline entry-point check.

The Mesa GL path generates pipeline-specific GLSL from the original WGSL source
retained on each module. `nybler_device_create_render_pipeline()` asks Tint to
generate GLSL for that pipeline's exact vertex and fragment entry points and
remaps WGSL bindings to the flat bindings assigned by the pipeline layout.
`nybler_tint_translate_glsl()` uses Tint's AST-based `Generate()` path: this
Tint snapshot's IR GLSL printer is a stub that raises an ICE on `core::ir::Var`,
while the AST path is complete and is what the Tint CLI uses.

Before handing GLSL to Mesa, the bridge runs Tint's `Renamer` transform for GLSL
keywords, canonicalizes inter-stage variable names by `@location`, and drops
explicit locations that GLSL ES 300 does not allow on fragment inputs or vertex
outputs. Vertex input and fragment output locations are preserved. GLES 3.0 also
rejects `layout(binding = N)` on buffers and samplers, so the bridge removes that
qualifier and records the number as a trailing `// nybler_binding N` annotation;
binding is then set through GL binding points. The Mesa backend compiles those
exact strings and discovers blocks and combined samplers from the generated
source. A raw SPIR-V module has no WGSL to translate and is rejected by the Mesa
GL backend as a backend capability error.

Backend capability checks are not a WGSL subset parser. A shader may compile as
full WGSL and still be rejected by a specific backend when it uses features that
the backend cannot express.

## Developer tools

`src/shader_reload.c` adds transactional WGSL hot reload to existing shader
modules. Reload accepts version 1 descriptors and full WGSL only; validation
errors return Tint diagnostics and leave the module, its generation, and every
dependent pipeline untouched. Successful candidates compile to SPIR-V, rebuild
the original WGSL source and backend-specific pipeline state, then swap all of
that state into the stable module handle before retiring old backend objects.
`NYBLER_SHADER_RELOAD_FLAG_VALIDATE_ONLY` diagnoses source without committing it.
Callers must not reload while commands are recording or in flight.

`src/debug_overlay.c` builds retained overlay statistics and custom lines as
ordinary `NyblerDisplayItem` rect/text items. The overlay never opens its own
render pass: `build()` appends to a caller-owned display list and `record()`
uses a temporary list through `nybler_painter_record()`. That keeps overlays
on the same painter path as application content and out of the frame loop.

`src/frame_capture.c` stores a versioned, pointer-free `NYBLFRM1` snapshot of
frame timing, viewport, dirty rects, and copied display-list text. Capture data
is borrowed from the capture object; replay display lists are borrowed from the
replay object. `nybler_frame_replay_record_frame()` applies captured dirty rects
and plays the snapshot through the normal painter, so replay never resubmits raw
command structs or object pointers. File I/O is local to this source and uses a
portable `fopen` wrapper on MSVC.

## Local dependency builds

All renderer dependencies are built locally from source:

- Lexbor via CMake
- Tint and SPIRV-Tools via CMake after pinned `gclient sync`
- GLFW 3.5.1 via CMake, built as a private runtime-loaded library
- glslang from Tint's vendored source via CMake, for `glslangValidator`
- Mesa via Meson/Ninja
- Trex/FreeType/HarfBuzz via CMake with vendored FetchContent sources
- winflexbison on Windows, downloaded into the local prefix for Meson

No system Mesa, system Tint, system GLFW, or system Lexbor is used by the
NybleR build. The current Windows local Mesa build uses `softpipe` with Vulkan
disabled because local LLVM tools are not available, but the real Vulkan and
software backends are still compiled; concrete backend selection is a runtime
choice behind the stable public API.
