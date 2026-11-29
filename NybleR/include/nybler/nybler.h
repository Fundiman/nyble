#ifndef NYBLER_NYBLER_H
#define NYBLER_NYBLER_H

#include <stddef.h>
#include <stdint.h>

#if defined(_WIN32) && defined(NYBLER_BUILD_SHARED)
#define NYBLER_API __declspec(dllexport)
#elif defined(_WIN32) && defined(NYBLER_USE_SHARED)
#define NYBLER_API __declspec(dllimport)
#elif defined(__GNUC__) || defined(__clang__)
#define NYBLER_API __attribute__((visibility("default")))
#else
#define NYBLER_API
#endif

/* Compile-time version information. Keep these in sync with project() in
 * CMakeLists.txt. Consumers can check the headers without linking or calling
 * the runtime accessors below. The guards allow a build system to define a
 * version macro without a redefinition diagnostic. */
#ifndef NYBLER_VERSION_MAJOR
#define NYBLER_VERSION_MAJOR 0
#endif
#ifndef NYBLER_VERSION_MINOR
#define NYBLER_VERSION_MINOR 1
#endif
#ifndef NYBLER_VERSION_PATCH
#define NYBLER_VERSION_PATCH 0
#endif
#ifndef NYBLER_VERSION_STRING
#define NYBLER_VERSION_STRING "0.1.0"
#endif
#ifndef NYBLER_VERSION_NUMBER
#define NYBLER_VERSION_NUMBER 0x00010000u
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef enum NyblerResult {
  NYBLER_OK = 0,
  NYBLER_ERROR_INVALID_ARGUMENT = -1,
  NYBLER_ERROR_UNSUPPORTED = -2,
  NYBLER_ERROR_OUT_OF_MEMORY = -3,
  NYBLER_ERROR_BACKEND_UNAVAILABLE = -4
} NyblerResult;

/* Stable, human-readable names for diagnostic messages and logs. Unknown
 * values return "unknown" rather than an empty string. */
NYBLER_API const char *nybler_result_string(NyblerResult result);

typedef enum NyblerBackend {
  NYBLER_BACKEND_AUTO = 0,
  /* Retained for source compatibility. It selects the real Vulkan backend. */
  NYBLER_BACKEND_MESA_VULKAN,
  NYBLER_BACKEND_MESA_GL,
  NYBLER_BACKEND_NULL,
  NYBLER_BACKEND_METAL,
  NYBLER_BACKEND_VULKAN,
  NYBLER_BACKEND_SOFTWARE
} NyblerBackend;

NYBLER_API const char *nybler_backend_string(NyblerBackend backend);

typedef enum NyblerShaderFormat {
  NYBLER_SHADER_FORMAT_UNKNOWN = 0,
  NYBLER_SHADER_FORMAT_WGSL,
  NYBLER_SHADER_FORMAT_SPIRV,
  NYBLER_SHADER_FORMAT_GLSL,
  NYBLER_SHADER_FORMAT_MSL,
  NYBLER_SHADER_FORMAT_HLSL
} NyblerShaderFormat;

/* WebGPU-style resource flags and enums. Flags are bit masks. */
typedef enum NyblerBufferUsage {
  NYBLER_BUFFER_USAGE_MAP_READ = 0x0001,
  NYBLER_BUFFER_USAGE_MAP_WRITE = 0x0002,
  NYBLER_BUFFER_USAGE_COPY_SRC = 0x0004,
  NYBLER_BUFFER_USAGE_COPY_DST = 0x0008,
  NYBLER_BUFFER_USAGE_INDEX = 0x0010,
  NYBLER_BUFFER_USAGE_VERTEX = 0x0020,
  NYBLER_BUFFER_USAGE_UNIFORM = 0x0040,
  NYBLER_BUFFER_USAGE_STORAGE = 0x0080,
  NYBLER_BUFFER_USAGE_INDIRECT = 0x0100,
  NYBLER_BUFFER_USAGE_QUERY_RESOLVE = 0x0200
} NyblerBufferUsage;

typedef enum NyblerTextureUsage {
  NYBLER_TEXTURE_USAGE_COPY_SRC = 0x0001,
  NYBLER_TEXTURE_USAGE_COPY_DST = 0x0002,
  NYBLER_TEXTURE_USAGE_TEXTURE_BINDING = 0x0004,
  NYBLER_TEXTURE_USAGE_STORAGE_BINDING = 0x0008,
  NYBLER_TEXTURE_USAGE_RENDER_ATTACHMENT = 0x0010
} NyblerTextureUsage;

/* Additive advanced-resource capabilities. Query them per device; backend
 * rejections for unsupported bits are normal, portable behavior. */
typedef enum NyblerCapability {
  NYBLER_CAPABILITY_TEXTURE_VIEWS = 0x0001,
  NYBLER_CAPABILITY_MIPMAP_GENERATION = 0x0002,
  NYBLER_CAPABILITY_MSAA = 0x0004,
  NYBLER_CAPABILITY_DEPTH_STENCIL = 0x0008,
  NYBLER_CAPABILITY_TEXTURE_ARRAYS = 0x0010,
  NYBLER_CAPABILITY_COMPARISON_SAMPLERS = 0x0020,
  NYBLER_CAPABILITY_PIPELINE_CACHE = 0x0040,
  NYBLER_CAPABILITY_DESCRIPTOR_POOLING = 0x0080,
  /* The backend can select presentation modes other than the FIFO default.
   * Query the actual modes per surface; FIFO is always available. */
  NYBLER_CAPABILITY_PRESENT_MODE_SELECTION = 0x0100,
  /* Timestamp queries are exposed only when the selected device and queue
   * support them. MesaVulkan and Vulkan report this per device; Metal, Mesa GL,
   * and the software fallback do not. */
  NYBLER_CAPABILITY_TIMESTAMP_QUERIES = 0x0200
} NyblerCapability;

typedef enum NyblerTextureFormat {
  NYBLER_TEXTURE_FORMAT_UNDEFINED = 0,
  NYBLER_TEXTURE_FORMAT_R8_UNORM,
  NYBLER_TEXTURE_FORMAT_RG8_UNORM,
  NYBLER_TEXTURE_FORMAT_RGBA8_UNORM,
  NYBLER_TEXTURE_FORMAT_BGRA8_UNORM,
  NYBLER_TEXTURE_FORMAT_R16_FLOAT,
  NYBLER_TEXTURE_FORMAT_R32_FLOAT,
  NYBLER_TEXTURE_FORMAT_RG32_FLOAT,
  NYBLER_TEXTURE_FORMAT_RGBA32_FLOAT,
  NYBLER_TEXTURE_FORMAT_DEPTH24_PLUS,
  NYBLER_TEXTURE_FORMAT_DEPTH32_FLOAT
} NyblerTextureFormat;

typedef enum NyblerAddressMode {
  NYBLER_ADDRESS_MODE_CLAMP_TO_EDGE = 0,
  NYBLER_ADDRESS_MODE_REPEAT,
  NYBLER_ADDRESS_MODE_MIRROR_REPEAT
} NyblerAddressMode;

typedef enum NyblerFilterMode {
  NYBLER_FILTER_MODE_NEAREST = 0,
  NYBLER_FILTER_MODE_LINEAR
} NyblerFilterMode;

typedef enum NyblerCompareFunction {
  NYBLER_COMPARE_FUNCTION_NONE = 0,
  NYBLER_COMPARE_FUNCTION_NEVER,
  NYBLER_COMPARE_FUNCTION_LESS,
  NYBLER_COMPARE_FUNCTION_EQUAL,
  NYBLER_COMPARE_FUNCTION_LESS_EQUAL,
  NYBLER_COMPARE_FUNCTION_GREATER,
  NYBLER_COMPARE_FUNCTION_NOT_EQUAL,
  NYBLER_COMPARE_FUNCTION_GREATER_EQUAL,
  NYBLER_COMPARE_FUNCTION_ALWAYS
} NyblerCompareFunction;

typedef enum NyblerShaderStage {
  NYBLER_SHADER_STAGE_VERTEX = 0x0001,
  NYBLER_SHADER_STAGE_FRAGMENT = 0x0002,
  NYBLER_SHADER_STAGE_COMPUTE = 0x0004
} NyblerShaderStage;

typedef enum NyblerBindingType {
  NYBLER_BINDING_TYPE_UNIFORM_BUFFER = 0,
  NYBLER_BINDING_TYPE_STORAGE_BUFFER,
  NYBLER_BINDING_TYPE_READ_ONLY_STORAGE_BUFFER,
  NYBLER_BINDING_TYPE_SAMPLER,
  NYBLER_BINDING_TYPE_COMPARISON_SAMPLER,
  NYBLER_BINDING_TYPE_TEXTURE,
  NYBLER_BINDING_TYPE_STORAGE_TEXTURE
} NyblerBindingType;

typedef enum NyblerPrimitiveTopology {
  NYBLER_PRIMITIVE_TOPOLOGY_POINT_LIST = 0,
  NYBLER_PRIMITIVE_TOPOLOGY_LINE_LIST,
  NYBLER_PRIMITIVE_TOPOLOGY_LINE_STRIP,
  NYBLER_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,
  NYBLER_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP
} NyblerPrimitiveTopology;

typedef enum NyblerVertexFormat {
  NYBLER_VERTEX_FORMAT_FLOAT32 = 0,
  NYBLER_VERTEX_FORMAT_FLOAT32X2,
  NYBLER_VERTEX_FORMAT_FLOAT32X3,
  NYBLER_VERTEX_FORMAT_FLOAT32X4
} NyblerVertexFormat;

typedef struct NyblerVertexAttribute {
  uint32_t shader_location;
  uint32_t offset;
  NyblerVertexFormat format;
} NyblerVertexAttribute;

typedef enum NyblerLoadOp {
  NYBLER_LOAD_OP_LOAD = 0,
  NYBLER_LOAD_OP_CLEAR,
  NYBLER_LOAD_OP_DONT_CARE
} NyblerLoadOp;

typedef enum NyblerStoreOp {
  NYBLER_STORE_OP_STORE = 0,
  NYBLER_STORE_OP_DISCARD
} NyblerStoreOp;

/* Advanced render state. These enums and structs are appended only; the
 * original render-pass and pipeline descriptors keep their layouts. */
typedef enum NyblerStencilOp {
  NYBLER_STENCIL_OP_KEEP = 0,
  NYBLER_STENCIL_OP_ZERO,
  NYBLER_STENCIL_OP_REPLACE,
  NYBLER_STENCIL_OP_INCREMENT_CLAMP,
  NYBLER_STENCIL_OP_DECREMENT_CLAMP,
  NYBLER_STENCIL_OP_INVERT,
  NYBLER_STENCIL_OP_INCREMENT_WRAP,
  NYBLER_STENCIL_OP_DECREMENT_WRAP
} NyblerStencilOp;

typedef struct NyblerStencilFaceState {
  NyblerCompareFunction compare;
  NyblerStencilOp fail_op;
  NyblerStencilOp depth_fail_op;
  NyblerStencilOp pass_op;
} NyblerStencilFaceState;

typedef struct NyblerDepthStencilState {
  NyblerTextureFormat format;
  int depth_write_enabled;
  NyblerCompareFunction depth_compare;
  int stencil_enabled;
  NyblerStencilFaceState front;
  NyblerStencilFaceState back;
  uint32_t stencil_read_mask;
  uint32_t stencil_write_mask;
} NyblerDepthStencilState;

/* WHATWG DOM Node.nodeType values that NybleR exposes. */
typedef enum NyblerNodeType {
  NYBLER_NODE_TYPE_OTHER = 0,
  NYBLER_NODE_TYPE_ELEMENT = 1,
  NYBLER_NODE_TYPE_ATTRIBUTE = 2,
  NYBLER_NODE_TYPE_TEXT = 3,
  NYBLER_NODE_TYPE_COMMENT = 8,
  NYBLER_NODE_TYPE_DOCUMENT = 9,
  NYBLER_NODE_TYPE_DOCUMENT_TYPE = 10,
  NYBLER_NODE_TYPE_DOCUMENT_FRAGMENT = 11
} NyblerNodeType;

typedef struct NyblerInstance NyblerInstance;
typedef struct NyblerDocument NyblerDocument;
typedef struct NyblerNode NyblerNode;
typedef struct NyblerAdapter NyblerAdapter;
typedef struct NyblerDevice NyblerDevice;
typedef struct NyblerShaderModule NyblerShaderModule;
typedef struct NyblerBuffer NyblerBuffer;
typedef struct NyblerQuerySet NyblerQuerySet;
typedef struct NyblerTexture NyblerTexture;
typedef struct NyblerTextureView NyblerTextureView;
typedef struct NyblerSampler NyblerSampler;
typedef struct NyblerBindGroupLayout NyblerBindGroupLayout;
typedef struct NyblerBindGroup NyblerBindGroup;
typedef struct NyblerPipelineCache NyblerPipelineCache;
typedef struct NyblerDescriptorPool NyblerDescriptorPool;
typedef struct NyblerRenderPipeline NyblerRenderPipeline;
typedef struct NyblerComputePipeline NyblerComputePipeline;
typedef struct NyblerCommandEncoder NyblerCommandEncoder;
typedef struct NyblerCommandBuffer NyblerCommandBuffer;
typedef struct NyblerRenderPassEncoder NyblerRenderPassEncoder;
typedef struct NyblerComputePassEncoder NyblerComputePassEncoder;
typedef struct NyblerVertexArena NyblerVertexArena;
typedef struct NyblerQueue NyblerQueue;
typedef struct NyblerSurface NyblerSurface;
typedef struct NyblerLayout NyblerLayout;
typedef struct NyblerDisplayList NyblerDisplayList;
typedef struct NyblerPainter NyblerPainter;
typedef struct NyblerTextRenderer NyblerTextRenderer;
typedef struct NyblerDebugOverlay NyblerDebugOverlay;
typedef struct NyblerFrameCapture NyblerFrameCapture;
typedef struct NyblerFrameReplay NyblerFrameReplay;

typedef struct NyblerRect {
  float x;
  float y;
  float width;
  float height;
} NyblerRect;

typedef struct NyblerColor {
  float r;
  float g;
  float b;
  float a;
} NyblerColor;

typedef struct NyblerViewport {
  float width;
  float height;
} NyblerViewport;

typedef enum NyblerDisplayItemKind {
  NYBLER_DISPLAY_ITEM_NONE = 0,
  NYBLER_DISPLAY_ITEM_BOX = 1,
  NYBLER_DISPLAY_ITEM_TEXT = 2
} NyblerDisplayItemKind;

typedef struct NyblerDisplayItem {
  NyblerDisplayItemKind kind;
  NyblerRect rect;
  NyblerColor color;
  NyblerNode *node;
  const char *text;
  size_t text_length;
} NyblerDisplayItem;

typedef struct NyblerExtent3D {
  uint32_t width;
  uint32_t height;
  uint32_t depth_or_array_layers;
} NyblerExtent3D;

typedef struct NyblerOrigin3D {
  uint32_t x;
  uint32_t y;
  uint32_t z;
} NyblerOrigin3D;

typedef struct NyblerBufferDescriptor {
  uint64_t size;
  uint32_t usage;
  const void *initial_data;
  const char *label;
} NyblerBufferDescriptor;

typedef enum NyblerQueryType {
  NYBLER_QUERY_TYPE_TIMESTAMP = 0x0001
} NyblerQueryType;

/* Versioned additive query-set creation. `version` must be 1, `flags` must be
 * zero, and `type` must currently be NYBLER_QUERY_TYPE_TIMESTAMP. Query sets
 * borrow their device; release them before the device. */
typedef struct NyblerQuerySetDescriptor {
  uint32_t version;
  uint32_t flags;
  NyblerQueryType type;
  uint32_t count;
  const char *label;
} NyblerQuerySetDescriptor;

typedef struct NyblerTextureDescriptor {
  NyblerTextureFormat format;
  NyblerExtent3D size;
  uint32_t mip_level_count;
  uint32_t sample_count;
  uint32_t usage;
  const void *initial_data;
  const char *label;
} NyblerTextureDescriptor;

typedef enum NyblerTextureViewDimension {
  NYBLER_TEXTURE_VIEW_DIMENSION_2D = 0,
  NYBLER_TEXTURE_VIEW_DIMENSION_2D_ARRAY,
  NYBLER_TEXTURE_VIEW_DIMENSION_DEPTH_2D,
  NYBLER_TEXTURE_VIEW_DIMENSION_DEPTH_2D_ARRAY
} NyblerTextureViewDimension;

/* A texture view borrows its texture; keep the texture alive until the view
 * and every command buffer using it are no longer in flight. A zero
 * mip_level_count or array_layer_count means "all remaining levels/layers". */
typedef struct NyblerTextureViewDescriptor {
  NyblerTexture *texture;
  NyblerTextureFormat format;
  NyblerTextureViewDimension dimension;
  uint32_t base_mip_level;
  uint32_t mip_level_count;
  uint32_t base_array_layer;
  uint32_t array_layer_count;
  const char *label;
} NyblerTextureViewDescriptor;

/* Additive texture creation. `version` must be 1 and `flags` must be zero.
 * `mip_data`, when present, points to `mip_level_count` packed image pointers;
 * each entry supplies that mip's first array layer. Its pointers only need to
 * remain valid for the duration of the create call. When it is absent, the
 * base descriptor's `initial_data` fills mip level 0 only. */
typedef struct NyblerTextureDescriptorEx {
  uint32_t version;
  NyblerTextureDescriptor base;
  const void *const *mip_data;
  uint32_t mip_data_count;
  uint32_t flags;
} NyblerTextureDescriptorEx;

typedef struct NyblerSamplerDescriptor {
  NyblerAddressMode address_mode_u;
  NyblerAddressMode address_mode_v;
  NyblerAddressMode address_mode_w;
  NyblerFilterMode min_filter;
  NyblerFilterMode mag_filter;
  NyblerFilterMode mipmap_filter;
  NyblerCompareFunction compare;
  float lod_min_clamp;
  float lod_max_clamp;
  const char *label;
} NyblerSamplerDescriptor;

typedef struct NyblerBindGroupLayoutEntry {
  uint32_t binding;
  uint32_t visibility;
  NyblerBindingType binding_type;
  int has_dynamic_offset;
} NyblerBindGroupLayoutEntry;

typedef struct NyblerBindGroupLayoutDescriptor {
  const NyblerBindGroupLayoutEntry *entries;
  size_t entry_count;
  const char *label;
} NyblerBindGroupLayoutDescriptor;

typedef struct NyblerBindGroupEntry {
  uint32_t binding;
  NyblerBuffer *buffer;
  uint64_t offset;
  uint64_t size;
  NyblerTexture *texture;
  NyblerSampler *sampler;
} NyblerBindGroupEntry;

typedef struct NyblerBindGroupDescriptor {
  const NyblerBindGroupLayout *layout;
  const NyblerBindGroupEntry *entries;
  size_t entry_count;
  const char *label;
} NyblerBindGroupDescriptor;

/* Additive bind group creation for texture views. `version` must be 1 and
 * `flags` must be zero. Entries with a texture binding use `texture_view`
 * instead of the original `texture` field, which lets a group bind a single
 * mip level, a single array layer, or an array slice. */
typedef struct NyblerBindGroupEntryEx {
  uint32_t binding;
  NyblerBuffer *buffer;
  uint64_t offset;
  uint64_t size;
  NyblerTextureView *texture_view;
  NyblerSampler *sampler;
} NyblerBindGroupEntryEx;

typedef struct NyblerBindGroupDescriptorEx {
  uint32_t version;
  uint32_t flags;
  const NyblerBindGroupLayout *layout;
  const NyblerBindGroupEntryEx *entries;
  size_t entry_count;
  const char *label;
} NyblerBindGroupDescriptorEx;

typedef struct NyblerColorTargetState {
  NyblerTextureFormat format;
  int blend_enabled;
} NyblerColorTargetState;

typedef struct NyblerRenderPipelineDescriptor {
  NyblerShaderModule *vertex_module;
  NyblerShaderModule *fragment_module;
  const char *vertex_entry_point;
  const char *fragment_entry_point;
  const NyblerColorTargetState *targets;
  size_t target_count;
  NyblerPrimitiveTopology topology;
  const NyblerBindGroupLayout *layout;
  const NyblerVertexAttribute *vertex_attributes;
  size_t vertex_attribute_count;
  uint32_t vertex_stride;
  const char *label;
} NyblerRenderPipelineDescriptor;

/* Compute pipelines consume a validated SPIR-V module. The bind group layout
 * is optional; when present, its entries must expose NYBLER_SHADER_STAGE_COMPUTE
 * for bindings used by the shader. */
typedef struct NyblerComputePipelineDescriptor {
  NyblerShaderModule *module;
  const char *entry_point;
  const NyblerBindGroupLayout *layout;
  const char *label;
} NyblerComputePipelineDescriptor;

typedef struct NyblerRenderPassColorAttachment {
  NyblerTexture *texture;
  NyblerColor clear_value;
  NyblerLoadOp load_op;
  NyblerStoreOp store_op;
} NyblerRenderPassColorAttachment;

typedef struct NyblerRenderPassDescriptor {
  const NyblerRenderPassColorAttachment *color_attachments;
  size_t color_attachment_count;
  const char *label;
} NyblerRenderPassDescriptor;

/* View-based attachments select a mip level and/or array layer through the
 * view. A resolve view, when present, must be single-sampled and match the
 * color view's format. A depth/stencil attachment uses the same sample count
 * as the color attachments. */
typedef struct NyblerRenderPassColorAttachmentEx {
  NyblerTextureView *view;
  NyblerTextureView *resolve_view;
  NyblerColor clear_value;
  NyblerLoadOp load_op;
  NyblerStoreOp store_op;
} NyblerRenderPassColorAttachmentEx;

typedef struct NyblerRenderPassDepthStencilAttachment {
  NyblerTextureView *view;
  float depth_clear_value;
  uint32_t stencil_clear_value;
  NyblerLoadOp depth_load_op;
  NyblerStoreOp depth_store_op;
  NyblerLoadOp stencil_load_op;
  NyblerStoreOp stencil_store_op;
} NyblerRenderPassDepthStencilAttachment;

/* Additive render-pass creation. `version` must be 1 and `flags` must be zero.
 * Advanced combinations are rejected with NYBLER_ERROR_UNSUPPORTED when the
 * selected backend does not advertise the matching capability. */
typedef struct NyblerRenderPassDescriptorEx {
  uint32_t version;
  uint32_t flags;
  const NyblerRenderPassColorAttachmentEx *color_attachments;
  size_t color_attachment_count;
  const NyblerRenderPassDepthStencilAttachment *depth_stencil_attachment;
  const char *label;
} NyblerRenderPassDescriptorEx;

/* Additive render-pipeline creation. `base` supplies all original fields and
 * is copied; `sample_count` must be 1 or 4; `depth_stencil`, when present, is
 * copied. A cache, when present, must come from the same device. `version`
 * must be 1 and `flags` must be zero. */
typedef struct NyblerRenderPipelineDescriptorEx {
  uint32_t version;
  uint32_t flags;
  const NyblerRenderPipelineDescriptor *base;
  uint32_t sample_count;
  const NyblerDepthStencilState *depth_stencil;
  const NyblerPipelineCache *cache;
} NyblerRenderPipelineDescriptorEx;

typedef struct NyblerPipelineCacheDescriptor {
  uint32_t version;
  uint32_t flags;
  const void *initial_data;
  size_t initial_data_size;
  const char *label;
} NyblerPipelineCacheDescriptor;

typedef struct NyblerDescriptorPoolDescriptor {
  uint32_t version;
  uint32_t flags;
  uint32_t max_bind_groups;
  const char *label;
} NyblerDescriptorPoolDescriptor;

typedef struct NyblerComputePassDescriptor {
  const char *label;
} NyblerComputePassDescriptor;

/* Readback uses WebGPU-shaped copy views. bytes_per_row must be at least the
 * packed row size; the backend packs each row into the destination buffer. */
typedef struct NyblerImageCopyTexture {
  NyblerTexture *texture;
  uint32_t mip_level;
  NyblerOrigin3D origin;
} NyblerImageCopyTexture;

typedef struct NyblerImageCopyBuffer {
  NyblerBuffer *buffer;
  uint64_t offset;
  uint32_t bytes_per_row;
  uint32_t rows_per_image;
} NyblerImageCopyBuffer;

typedef struct NyblerBufferCopyDescriptor {
  NyblerBuffer *source;
  uint64_t source_offset;
  NyblerBuffer *destination;
  uint64_t destination_offset;
  uint64_t size;
} NyblerBufferCopyDescriptor;

/* Retained vertex staging for the display-list painter. An arena reuses host
 * staging memory and two GPU vertex buffers across nybler_painter_record()
 * calls instead of allocating fresh ones every frame. Capacities are measured
 * in vertices. A zero initial capacity selects 256; a zero maximum means the
 * arena may grow without a fixed limit. `version` must be 1 and `flags` must
 * be zero. The arena borrows its device and is borrowed by a painter; release
 * it only after command buffers recorded with it are no longer in use. */
typedef struct NyblerVertexArenaDescriptor {
  uint32_t version;
  uint32_t initial_vertex_capacity;
  uint32_t max_vertex_capacity;
  uint32_t flags;
} NyblerVertexArenaDescriptor;

/* Deterministic counters for verifying reuse. `frames_recorded` increments
 * once per arena-backed paint call; `buffer_reuses` counts frames that needed
 * no new GPU buffer; `host_allocations`, `buffer_creations`, and
 * `buffer_growths` count one-time setup or capacity changes only. */
typedef struct NyblerVertexArenaStats {
  uint64_t frames_recorded;
  uint64_t host_allocations;
  uint64_t buffer_creations;
  uint64_t buffer_reuses;
  uint64_t buffer_growths;
  uint32_t color_capacity;
  uint32_t text_capacity;
  uint32_t stream_count;
} NyblerVertexArenaStats;

/* Additive glyph-atlas configuration. `version` must be 1 and unknown flags
 * are rejected. ASCII is the default for the original create function; this
 * descriptor can seed a charset and grow it later with ensure_glyphs(). */
typedef enum NyblerTextRendererFlag {
  NYBLER_TEXT_RENDERER_FLAG_NONE = 0,
  NYBLER_TEXT_RENDERER_FLAG_INCLUDE_ASCII = 0x0001
} NyblerTextRendererFlag;

typedef struct NyblerTextRendererDescriptorEx {
  uint32_t version;
  uint32_t flags;
  const char *font_path;
  float font_size;
  const uint32_t *codepoints;
  size_t codepoint_count;
  const char *label;
} NyblerTextRendererDescriptorEx;

typedef struct NyblerTextRendererStats {
  uint32_t atlas_width;
  uint32_t atlas_height;
  uint32_t glyph_count;
  uint32_t codepoint_count;
  uint32_t repack_count;
  uint32_t retired_generations;
} NyblerTextRendererStats;

/* Additive developer-experience descriptors. All use `version == 1` and reject
 * unknown flags rather than silently ignoring them. */
typedef enum NyblerShaderReloadFlag {
  NYBLER_SHADER_RELOAD_FLAG_NONE = 0,
  NYBLER_SHADER_RELOAD_FLAG_VALIDATE_ONLY = 0x0001
} NyblerShaderReloadFlag;

/* Reload accepts WGSL so the same source can be rebuilt as SPIR-V, GLSL, and
 * MSL. A successful reload compiles and validates the new source, rebuilds every
 * dependent render/compute pipeline, then commits the new module generation.
 * Failures leave the module and its pipelines unchanged. Diagnostics, when
 * requested, are released with nybler_string_release(). */
typedef struct NyblerShaderReloadDescriptor {
  uint32_t version;
  uint32_t flags;
  NyblerShaderFormat format;
  const void *source;
  size_t source_size;
  const char *label;
} NyblerShaderReloadDescriptor;

typedef enum NyblerDebugOverlayFlag {
  NYBLER_DEBUG_OVERLAY_FLAG_NONE = 0,
  NYBLER_DEBUG_OVERLAY_FLAG_FRAME = 0x0001,
  NYBLER_DEBUG_OVERLAY_FLAG_ARENA = 0x0002,
  NYBLER_DEBUG_OVERLAY_FLAG_TEXT = 0x0004,
  NYBLER_DEBUG_OVERLAY_FLAG_SHADER = 0x0008
} NyblerDebugOverlayFlag;

/* A retained, painter-driven overlay. It builds ordinary rect/text display
 * items, so it needs no separate GPU path and does not alter the frame loop.
 * A zero width or line height selects 240 and 14 pixels; max_lines is capped at
 * 256. */
typedef struct NyblerDebugOverlayDescriptor {
  uint32_t version;
  uint32_t flags;
  const char *label;
  float x;
  float y;
  float width;
  float line_height;
  uint32_t max_lines;
  NyblerColor background;
  NyblerColor text_color;
} NyblerDebugOverlayDescriptor;

/* Frame capture stores a versioned, pointer-free snapshot of display-list
 * frames: frame timing, viewport, dirty rects, and copied rect/text items.
 * Replay materializes those snapshots as display lists that can be played by
 * the normal painter. */
typedef struct NyblerFrameCaptureDescriptor {
  uint32_t version;
  uint32_t flags;
  const char *label;
} NyblerFrameCaptureDescriptor;

typedef struct NyblerFrameReplayDescriptor {
  uint32_t version;
  uint32_t flags;
  const char *label;
} NyblerFrameReplayDescriptor;

typedef struct NyblerInitOptions {
  uint32_t version;
  NyblerBackend backend;
  int headless;
  const char *preferred_adapter;
} NyblerInitOptions;

/* A windowed surface. NybleR selects the presentation backend from the init
 * options and available graphics APIs; GLFW and the concrete backend are
 * private implementation details. */
typedef struct NyblerSurfaceDescriptor {
  uint32_t width;
  uint32_t height;
  const char *title;
} NyblerSurfaceDescriptor;

/* Presentation modes use one bit each so the same values form a supported-mode
 * mask. FIFO is the default and is always available; the other modes require
 * backend and surface support. `target_fps` in NyblerFrameLoopOptions remains
 * the CPU-side frame cap and composes with these modes. */
typedef enum NyblerPresentMode {
  NYBLER_PRESENT_MODE_FIFO = 0x0001,
  NYBLER_PRESENT_MODE_FIFO_RELAXED = 0x0002,
  NYBLER_PRESENT_MODE_IMMEDIATE = 0x0004,
  NYBLER_PRESENT_MODE_MAILBOX = 0x0008
} NyblerPresentMode;

/* Additive surface creation. `version` must be 1 and `flags` must be zero.
 * `present_mode` must be exactly one NyblerPresentMode bit; requesting an
 * unsupported mode fails instead of silently using the FIFO default. */
typedef struct NyblerSurfaceDescriptorEx {
  uint32_t version;
  uint32_t flags;
  NyblerSurfaceDescriptor base;
  NyblerPresentMode present_mode;
} NyblerSurfaceDescriptorEx;

/* Window events and frame pacing. These types deliberately contain no GLFW or
 * other platform types; input codes use browser-like NybleR values. */
typedef enum NyblerEventType {
  NYBLER_EVENT_NONE = 0,
  NYBLER_EVENT_CLOSE,
  NYBLER_EVENT_RESIZE,
  NYBLER_EVENT_FOCUS,
  NYBLER_EVENT_BLUR,
  NYBLER_EVENT_KEY_DOWN,
  NYBLER_EVENT_KEY_UP,
  NYBLER_EVENT_CHAR,
  NYBLER_EVENT_POINTER_DOWN,
  NYBLER_EVENT_POINTER_UP,
  NYBLER_EVENT_POINTER_MOVE,
  NYBLER_EVENT_POINTER_ENTER,
  NYBLER_EVENT_POINTER_LEAVE,
  NYBLER_EVENT_SCROLL
} NyblerEventType;

typedef enum NyblerAction {
  NYBLER_ACTION_UNKNOWN = 0,
  NYBLER_ACTION_PRESS,
  NYBLER_ACTION_RELEASE,
  NYBLER_ACTION_REPEAT
} NyblerAction;

/* Modifier bit masks. */
typedef enum NyblerModifier {
  NYBLER_MODIFIER_SHIFT = 0x0001,
  NYBLER_MODIFIER_CONTROL = 0x0002,
  NYBLER_MODIFIER_ALT = 0x0004,
  NYBLER_MODIFIER_META = 0x0008,
  NYBLER_MODIFIER_CAPS_LOCK = 0x0010,
  NYBLER_MODIFIER_NUM_LOCK = 0x0020
} NyblerModifier;

typedef enum NyblerMouseButton {
  NYBLER_MOUSE_BUTTON_NONE = -1,
  NYBLER_MOUSE_BUTTON_LEFT = 0,
  NYBLER_MOUSE_BUTTON_MIDDLE = 1,
  NYBLER_MOUSE_BUTTON_RIGHT = 2,
  NYBLER_MOUSE_BUTTON_X1 = 3,
  NYBLER_MOUSE_BUTTON_X2 = 4
} NyblerMouseButton;

/* Browser-like key codes. Printable keys use their Unicode code point value,
 * so ASCII letters and digits match their byte values. */
typedef enum NyblerKey {
  NYBLER_KEY_UNKNOWN = 0,
  NYBLER_KEY_BACKSPACE = 8,
  NYBLER_KEY_TAB = 9,
  NYBLER_KEY_ENTER = 13,
  NYBLER_KEY_SHIFT = 16,
  NYBLER_KEY_CONTROL = 17,
  NYBLER_KEY_ALT = 18,
  NYBLER_KEY_PAUSE = 19,
  NYBLER_KEY_CAPS_LOCK = 20,
  NYBLER_KEY_ESCAPE = 27,
  NYBLER_KEY_SPACE = 32,
  NYBLER_KEY_PAGE_UP = 33,
  NYBLER_KEY_PAGE_DOWN = 34,
  NYBLER_KEY_END = 35,
  NYBLER_KEY_HOME = 36,
  NYBLER_KEY_LEFT = 37,
  NYBLER_KEY_UP = 38,
  NYBLER_KEY_RIGHT = 39,
  NYBLER_KEY_DOWN = 40,
  NYBLER_KEY_INSERT = 45,
  NYBLER_KEY_DELETE = 46,
  NYBLER_KEY_0 = 48,
  NYBLER_KEY_1 = 49,
  NYBLER_KEY_2 = 50,
  NYBLER_KEY_3 = 51,
  NYBLER_KEY_4 = 52,
  NYBLER_KEY_5 = 53,
  NYBLER_KEY_6 = 54,
  NYBLER_KEY_7 = 55,
  NYBLER_KEY_8 = 56,
  NYBLER_KEY_9 = 57,
  NYBLER_KEY_A = 65,
  NYBLER_KEY_B = 66,
  NYBLER_KEY_C = 67,
  NYBLER_KEY_D = 68,
  NYBLER_KEY_E = 69,
  NYBLER_KEY_F = 70,
  NYBLER_KEY_G = 71,
  NYBLER_KEY_H = 72,
  NYBLER_KEY_I = 73,
  NYBLER_KEY_J = 74,
  NYBLER_KEY_K = 75,
  NYBLER_KEY_L = 76,
  NYBLER_KEY_M = 77,
  NYBLER_KEY_N = 78,
  NYBLER_KEY_O = 79,
  NYBLER_KEY_P = 80,
  NYBLER_KEY_Q = 81,
  NYBLER_KEY_R = 82,
  NYBLER_KEY_S = 83,
  NYBLER_KEY_T = 84,
  NYBLER_KEY_U = 85,
  NYBLER_KEY_V = 86,
  NYBLER_KEY_W = 87,
  NYBLER_KEY_X = 88,
  NYBLER_KEY_Y = 89,
  NYBLER_KEY_Z = 90,
  NYBLER_KEY_META = 91,
  NYBLER_KEY_CONTEXT_MENU = 93,
  NYBLER_KEY_NUMPAD_0 = 96,
  NYBLER_KEY_NUMPAD_1 = 97,
  NYBLER_KEY_NUMPAD_2 = 98,
  NYBLER_KEY_NUMPAD_3 = 99,
  NYBLER_KEY_NUMPAD_4 = 100,
  NYBLER_KEY_NUMPAD_5 = 101,
  NYBLER_KEY_NUMPAD_6 = 102,
  NYBLER_KEY_NUMPAD_7 = 103,
  NYBLER_KEY_NUMPAD_8 = 104,
  NYBLER_KEY_NUMPAD_9 = 105,
  NYBLER_KEY_NUMPAD_MULTIPLY = 106,
  NYBLER_KEY_NUMPAD_ADD = 107,
  NYBLER_KEY_NUMPAD_SEPARATOR = 108,
  NYBLER_KEY_NUMPAD_SUBTRACT = 109,
  NYBLER_KEY_NUMPAD_DECIMAL = 110,
  NYBLER_KEY_NUMPAD_DIVIDE = 111,
  NYBLER_KEY_F1 = 112,
  NYBLER_KEY_F2 = 113,
  NYBLER_KEY_F3 = 114,
  NYBLER_KEY_F4 = 115,
  NYBLER_KEY_F5 = 116,
  NYBLER_KEY_F6 = 117,
  NYBLER_KEY_F7 = 118,
  NYBLER_KEY_F8 = 119,
  NYBLER_KEY_F9 = 120,
  NYBLER_KEY_F10 = 121,
  NYBLER_KEY_F11 = 122,
  NYBLER_KEY_F12 = 123,
  NYBLER_KEY_F13 = 124,
  NYBLER_KEY_F14 = 125,
  NYBLER_KEY_F15 = 126,
  NYBLER_KEY_F16 = 127,
  NYBLER_KEY_F17 = 128,
  NYBLER_KEY_F18 = 129,
  NYBLER_KEY_F19 = 130,
  NYBLER_KEY_F20 = 131,
  NYBLER_KEY_F21 = 132,
  NYBLER_KEY_F22 = 133,
  NYBLER_KEY_F23 = 134,
  NYBLER_KEY_F24 = 135,
  NYBLER_KEY_NUM_LOCK = 144,
  NYBLER_KEY_SCROLL_LOCK = 145,
  NYBLER_KEY_SEMICOLON = 186,
  NYBLER_KEY_EQUAL = 187,
  NYBLER_KEY_COMMA = 188,
  NYBLER_KEY_MINUS = 189,
  NYBLER_KEY_PERIOD = 190,
  NYBLER_KEY_SLASH = 191,
  NYBLER_KEY_GRAVE_ACCENT = 192,
  NYBLER_KEY_LEFT_BRACKET = 219,
  NYBLER_KEY_BACKSLASH = 220,
  NYBLER_KEY_RIGHT_BRACKET = 221,
  NYBLER_KEY_APOSTROPHE = 222
} NyblerKey;

/* Event fields not relevant to a particular type are zero. `target` is the
 * DOM node under the pointer, or the bound document body for window events.
 * Set `handled` to 1 to prevent the default action (currently window close). */
typedef struct NyblerEvent {
  NyblerEventType type;
  NyblerNode *target;
  double timestamp;
  uint32_t modifiers;
  NyblerAction action;
  int32_t key;
  int32_t scancode;
  uint32_t char_code;
  NyblerMouseButton button;
  double x;
  double y;
  double delta_x;
  double delta_y;
  uint32_t width;
  uint32_t height;
  int handled;
} NyblerEvent;

typedef void (*NyblerEventCallback)(
  NyblerSurface *surface,
  NyblerEvent *event,
  void *userdata
);

typedef enum NyblerFrameAction {
  NYBLER_FRAME_CONTINUE = 0,
  NYBLER_FRAME_STOP = 1
} NyblerFrameAction;

typedef struct NyblerFrameInfo {
  uint64_t frame_index;
  uint64_t time_ns;
  double elapsed_seconds;
  double delta_seconds;
  uint32_t width;
  uint32_t height;
  int should_close;
} NyblerFrameInfo;

/* Bit masks for NyblerFrameLoopOptions.flags. */
typedef enum NyblerFrameLoopFlag {
  NYBLER_FRAME_LOOP_FLAG_NONE = 0,
  NYBLER_FRAME_LOOP_FLAG_POLL_EVENTS = 0x0001,
  NYBLER_FRAME_LOOP_FLAG_PRESENT = 0x0002
} NyblerFrameLoopFlag;

typedef struct NyblerFrameLoopOptions {
  uint32_t version;
  uint32_t target_fps;
  uint32_t flags;
} NyblerFrameLoopOptions;

typedef NyblerFrameAction (*NyblerFrameCallback)(
  NyblerSurface *surface,
  const NyblerFrameInfo *frame,
  void *userdata
);

NYBLER_API const char *nybler_version_string(void);
NYBLER_API uint32_t nybler_version_number(void);

NYBLER_API NyblerResult nybler_init(
  const NyblerInitOptions *options,
  NyblerInstance **out_instance
);
NYBLER_API void nybler_shutdown(NyblerInstance *instance);

/* Adapters borrow their instance. Devices borrow their adapter and must be
 * released before the adapter or instance. */
NYBLER_API NyblerResult nybler_instance_request_adapter(
  NyblerInstance *instance,
  NyblerAdapter **out_adapter
);
NYBLER_API void nybler_adapter_release(NyblerAdapter *adapter);
NYBLER_API NyblerResult nybler_adapter_request_device(
  NyblerAdapter *adapter,
  NyblerDevice **out_device
);
NYBLER_API void nybler_device_release(NyblerDevice *device);

/* DOM: parsed documents own their nodes. Node handles are borrowed and stay
 * valid until nybler_document_release(). */
NYBLER_API NyblerResult nybler_document_parse(
  const char *html,
  size_t length,
  NyblerDocument **out_document
);
NYBLER_API void nybler_document_release(NyblerDocument *document);

NYBLER_API NyblerNode *nybler_document_document_element(
  NyblerDocument *document
);
NYBLER_API NyblerNode *nybler_document_body(NyblerDocument *document);
NYBLER_API NyblerResult nybler_document_elements_by_tag_name(
  NyblerDocument *document,
  const char *tag_name,
  size_t tag_length,
  NyblerNode ***out_elements,
  size_t *out_count
);
NYBLER_API void nybler_node_list_release(NyblerNode **elements, size_t count);

NYBLER_API NyblerNodeType nybler_node_get_node_type(NyblerNode *node);
NYBLER_API NyblerNode *nybler_node_get_first_child(NyblerNode *node);
NYBLER_API NyblerNode *nybler_node_get_next_sibling(NyblerNode *node);
NYBLER_API const char *nybler_node_get_local_name(
  NyblerNode *node,
  size_t *out_length
);
NYBLER_API const char *nybler_node_get_attribute(
  NyblerNode *node,
  const char *name,
  size_t name_length,
  size_t *out_length
);
NYBLER_API NyblerResult nybler_node_get_text_content(
  NyblerNode *node,
  char **out_text,
  size_t *out_length
);
NYBLER_API void nybler_string_release(char *value);

/* Style/layout/display-list skeleton. Layout objects borrow the source
 * document; release the layout before the document. */
NYBLER_API NyblerResult nybler_layout_compute(
  NyblerDocument *document,
  const NyblerViewport *viewport,
  NyblerLayout **out_layout
);
NYBLER_API void nybler_layout_release(NyblerLayout *layout);
NYBLER_API int nybler_layout_get_rect(
  const NyblerLayout *layout,
  NyblerNode *node,
  NyblerRect *out_rect
);

NYBLER_API NyblerResult nybler_layout_display_list(
  const NyblerLayout *layout,
  NyblerDisplayList **out_list
);
NYBLER_API size_t nybler_display_list_length(const NyblerDisplayList *list);
NYBLER_API const NyblerDisplayItem *nybler_display_list_item(
  const NyblerDisplayList *list,
  size_t index
);
/* Programmatic display lists for immediate drawing. Text is copied into the
 * list; call nybler_display_list_release() when finished with it. */
NYBLER_API NyblerResult nybler_display_list_create(NyblerDisplayList **out_list);
NYBLER_API NyblerResult nybler_display_list_append_rect(
  NyblerDisplayList *list,
  const NyblerRect *rect,
  const NyblerColor *color
);
NYBLER_API NyblerResult nybler_display_list_append_text(
  NyblerDisplayList *list,
  const NyblerRect *rect,
  const NyblerColor *color,
  const char *text,
  size_t text_length
);
NYBLER_API void nybler_display_list_release(NyblerDisplayList *list);

/* Retained display-list reuse. clear() keeps the item allocation so later
 * frames can refill the same list; reserve() grows it without changing the
 * visible item count. layout_display_list_into() clears and refills an existing
 * list instead of allocating a new one. The original layout_display_list()
 * keeps its allocate-and-return behavior. */
NYBLER_API void nybler_display_list_clear(NyblerDisplayList *list);
NYBLER_API NyblerResult nybler_display_list_reserve(
  NyblerDisplayList *list,
  size_t item_capacity
);
NYBLER_API NyblerResult nybler_layout_display_list_into(
  const NyblerLayout *layout,
  NyblerDisplayList *list
);

NYBLER_API NyblerResult nybler_shader_module_create(
  NyblerDevice *device,
  NyblerShaderFormat format,
  const void *code,
  size_t code_size,
  const char *label,
  NyblerShaderModule **out_module
);
NYBLER_API void nybler_shader_module_release(NyblerShaderModule *module);

/* Standalone full-WGSL compilation through Tint. `source_format` accepts WGSL
 * or SPIR-V; `target_format` accepts WGSL (identity), SPIR-V, or GLSL. Codes
 * returned here are owned by the caller and must be released with
 * nybler_shader_code_release(). When `out_error` is non-NULL, compile failures
 * write a diagnostic string that must be released with nybler_string_release(). */
NYBLER_API NyblerResult nybler_shader_compile(
  NyblerShaderFormat source_format,
  const void *source,
  size_t source_size,
  NyblerShaderFormat target_format,
  uint8_t **out_code,
  size_t *out_code_size,
  char **out_error
);
NYBLER_API void nybler_shader_code_release(uint8_t *code);

/* Advanced-resource capability mask; see NyblerCapability. The per-bit helper
 * is equivalent to testing the returned mask. */
NYBLER_API uint32_t nybler_device_get_capabilities(const NyblerDevice *device);
NYBLER_API int nybler_device_supports_capability(
  const NyblerDevice *device,
  NyblerCapability capability
);

/* Resource objects borrow their device. Release resources before the device. */
NYBLER_API NyblerResult nybler_device_create_buffer(
  NyblerDevice *device,
  const NyblerBufferDescriptor *descriptor,
  NyblerBuffer **out_buffer
);
NYBLER_API NyblerResult nybler_buffer_write(
  NyblerBuffer *buffer,
  uint64_t offset,
  const void *data,
  size_t size
);
NYBLER_API NyblerResult nybler_buffer_read(
  const NyblerBuffer *buffer,
  uint64_t offset,
  void *data,
  size_t size
);
NYBLER_API void nybler_buffer_release(NyblerBuffer *buffer);

/* Timestamp queries are Vulkan-only and capability-gated. The period is in
 * nanoseconds per timestamp tick; it is zero when the capability is absent.
 * Resolve results into a buffer with QUERY_RESOLVE | COPY_DST usage and an
 * 8-byte aligned offset; nybler_buffer_read() then returns eight-byte ticks. */
NYBLER_API NyblerResult nybler_device_get_timestamp_period(
  const NyblerDevice *device,
  double *out_period
);
NYBLER_API NyblerResult nybler_device_create_query_set(
  NyblerDevice *device,
  const NyblerQuerySetDescriptor *descriptor,
  NyblerQuerySet **out_query_set
);
NYBLER_API uint32_t nybler_query_set_get_count(
  const NyblerQuerySet *query_set
);
NYBLER_API void nybler_query_set_release(NyblerQuerySet *query_set);

NYBLER_API NyblerResult nybler_device_create_texture(
  NyblerDevice *device,
  const NyblerTextureDescriptor *descriptor,
  NyblerTexture **out_texture
);
NYBLER_API NyblerResult nybler_device_create_texture_ex(
  NyblerDevice *device,
  const NyblerTextureDescriptorEx *descriptor,
  NyblerTexture **out_texture
);
NYBLER_API void nybler_texture_release(NyblerTexture *texture);

/* Texture views borrow their texture. The view is required for bind groups
 * that select a mip level or array layer. */
NYBLER_API NyblerResult nybler_device_create_texture_view(
  NyblerDevice *device,
  const NyblerTextureViewDescriptor *descriptor,
  NyblerTextureView **out_view
);
NYBLER_API void nybler_texture_view_release(NyblerTextureView *view);

NYBLER_API NyblerResult nybler_device_create_sampler(
  NyblerDevice *device,
  const NyblerSamplerDescriptor *descriptor,
  NyblerSampler **out_sampler
);
NYBLER_API void nybler_sampler_release(NyblerSampler *sampler);

NYBLER_API NyblerResult nybler_device_create_bind_group_layout(
  NyblerDevice *device,
  const NyblerBindGroupLayoutDescriptor *descriptor,
  NyblerBindGroupLayout **out_layout
);
NYBLER_API void nybler_bind_group_layout_release(NyblerBindGroupLayout *layout);

NYBLER_API NyblerResult nybler_device_create_bind_group(
  NyblerDevice *device,
  const NyblerBindGroupDescriptor *descriptor,
  NyblerBindGroup **out_group
);
NYBLER_API NyblerResult nybler_device_create_bind_group_ex(
  NyblerDevice *device,
  const NyblerBindGroupDescriptorEx *descriptor,
  NyblerBindGroup **out_group
);
NYBLER_API void nybler_bind_group_release(NyblerBindGroup *group);

/* Pipeline caches borrow their device. Cache data is caller-owned and must be
 * released with nybler_pipeline_cache_data_release(). */
NYBLER_API NyblerResult nybler_device_create_pipeline_cache(
  NyblerDevice *device,
  const NyblerPipelineCacheDescriptor *descriptor,
  NyblerPipelineCache **out_cache
);
NYBLER_API NyblerResult nybler_pipeline_cache_get_data(
  const NyblerPipelineCache *cache,
  uint8_t **out_data,
  size_t *out_size
);
NYBLER_API void nybler_pipeline_cache_data_release(uint8_t *data);
NYBLER_API void nybler_pipeline_cache_release(NyblerPipelineCache *cache);

/* Descriptor pools borrow their device. Groups created from a pool borrow it,
 * so release the groups before the pool. */
NYBLER_API NyblerResult nybler_device_create_descriptor_pool(
  NyblerDevice *device,
  const NyblerDescriptorPoolDescriptor *descriptor,
  NyblerDescriptorPool **out_pool
);
NYBLER_API NyblerResult nybler_descriptor_pool_create_bind_group(
  NyblerDescriptorPool *pool,
  const NyblerBindGroupDescriptorEx *descriptor,
  NyblerBindGroup **out_group
);
NYBLER_API void nybler_descriptor_pool_release(NyblerDescriptorPool *pool);

NYBLER_API NyblerResult nybler_device_create_render_pipeline(
  NyblerDevice *device,
  const NyblerRenderPipelineDescriptor *descriptor,
  NyblerRenderPipeline **out_pipeline
);
NYBLER_API NyblerResult nybler_device_create_render_pipeline_ex(
  NyblerDevice *device,
  const NyblerRenderPipelineDescriptorEx *descriptor,
  NyblerRenderPipeline **out_pipeline
);
NYBLER_API void nybler_render_pipeline_release(NyblerRenderPipeline *pipeline);

NYBLER_API NyblerResult nybler_device_create_compute_pipeline(
  NyblerDevice *device,
  const NyblerComputePipelineDescriptor *descriptor,
  NyblerComputePipeline **out_pipeline
);
NYBLER_API void nybler_compute_pipeline_release(NyblerComputePipeline *pipeline);

/* A pass encoder borrows its command encoder; call nybler_render_pass_end() or
 * nybler_compute_pass_end() before finishing or releasing the command encoder.
 * The queue borrows the device and is returned by nybler_device_get_queue(). */
NYBLER_API NyblerResult nybler_device_create_command_encoder(
  NyblerDevice *device,
  NyblerCommandEncoder **out_encoder
);
NYBLER_API NyblerResult nybler_command_encoder_begin_render_pass(
  NyblerCommandEncoder *encoder,
  const NyblerRenderPassDescriptor *descriptor,
  NyblerRenderPassEncoder **out_pass
);
NYBLER_API NyblerResult nybler_command_encoder_begin_render_pass_ex(
  NyblerCommandEncoder *encoder,
  const NyblerRenderPassDescriptorEx *descriptor,
  NyblerRenderPassEncoder **out_pass
);
NYBLER_API void nybler_render_pass_set_pipeline(
  NyblerRenderPassEncoder *pass,
  NyblerRenderPipeline *pipeline
);
NYBLER_API void nybler_render_pass_set_bind_group(
  NyblerRenderPassEncoder *pass,
  uint32_t index,
  NyblerBindGroup *group
);
NYBLER_API void nybler_render_pass_set_vertex_buffer(
  NyblerRenderPassEncoder *pass,
  uint32_t slot,
  NyblerBuffer *buffer,
  uint64_t offset
);
NYBLER_API void nybler_render_pass_draw(
  NyblerRenderPassEncoder *pass,
  uint32_t vertex_count,
  uint32_t instance_count,
  uint32_t first_vertex,
  uint32_t first_instance
);

NYBLER_API NyblerResult nybler_command_encoder_begin_compute_pass(
  NyblerCommandEncoder *encoder,
  const NyblerComputePassDescriptor *descriptor,
  NyblerComputePassEncoder **out_pass
);
NYBLER_API void nybler_compute_pass_set_pipeline(
  NyblerComputePassEncoder *pass,
  NyblerComputePipeline *pipeline
);
NYBLER_API void nybler_compute_pass_set_bind_group(
  NyblerComputePassEncoder *pass,
  uint32_t index,
  NyblerBindGroup *group
);
NYBLER_API void nybler_compute_pass_dispatch(
  NyblerComputePassEncoder *pass,
  uint32_t workgroup_count_x,
  uint32_t workgroup_count_y,
  uint32_t workgroup_count_z
);
NYBLER_API void nybler_compute_pass_end(NyblerComputePassEncoder *pass);

/* Buffer copies are encoded outside passes and are visible to subsequent
 * nybler_buffer_read() calls after the command buffer is submitted. */
NYBLER_API NyblerResult nybler_command_encoder_copy_buffer_to_buffer(
  NyblerCommandEncoder *encoder,
  const NyblerBufferCopyDescriptor *copy
);
NYBLER_API NyblerResult nybler_command_encoder_copy_texture_to_buffer(
  NyblerCommandEncoder *encoder,
  const NyblerImageCopyTexture *source,
  const NyblerImageCopyBuffer *destination,
  const NyblerExtent3D *copy_size
);

/* Generates successive mip levels by filtering level 0 into levels 1..N-1.
 * The texture needs at least two levels and both COPY_SRC and COPY_DST usage.
 * The command must be encoded outside a render or compute pass. */
NYBLER_API NyblerResult nybler_command_encoder_generate_mipmaps(
  NyblerCommandEncoder *encoder,
  NyblerTexture *texture
);

/* Timestamp commands must be recorded outside render and compute passes.
 * write_timestamp() samples into one query; resolve_query_set() copies the
 * first `count` results into `destination` at `destination_offset`. */
NYBLER_API NyblerResult nybler_command_encoder_write_timestamp(
  NyblerCommandEncoder *encoder,
  NyblerQuerySet *query_set,
  uint32_t query_index
);
NYBLER_API NyblerResult nybler_command_encoder_resolve_query_set(
  NyblerCommandEncoder *encoder,
  NyblerQuerySet *query_set,
  uint32_t first_query,
  uint32_t count,
  NyblerBuffer *destination,
  uint64_t destination_offset
);

NYBLER_API void nybler_render_pass_end(NyblerRenderPassEncoder *pass);
NYBLER_API NyblerResult nybler_command_encoder_finish(
  NyblerCommandEncoder *encoder,
  NyblerCommandBuffer **out_commands
);
NYBLER_API void nybler_command_encoder_release(NyblerCommandEncoder *encoder);
NYBLER_API void nybler_command_buffer_release(NyblerCommandBuffer *commands);

NYBLER_API NyblerQueue *nybler_device_get_queue(NyblerDevice *device);
NYBLER_API NyblerResult nybler_queue_submit(
  NyblerQueue *queue,
  size_t command_count,
  NyblerCommandBuffer *const *commands
);

/* Windowed presentation. Create the surface before recording commands against
 * it. The current texture is borrowed and stays valid until the next present
 * or resize. poll_events() dispatches queued input and resize events; the frame
 * loop can do that automatically. */
NYBLER_API NyblerResult nybler_device_create_surface(
  NyblerDevice *device,
  const NyblerSurfaceDescriptor *descriptor,
  NyblerSurface **out_surface
);
NYBLER_API NyblerResult nybler_device_create_surface_ex(
  NyblerDevice *device,
  const NyblerSurfaceDescriptorEx *descriptor,
  NyblerSurface **out_surface
);
NYBLER_API NyblerBackend nybler_surface_backend(const NyblerSurface *surface);
/* Present-mode control is capability-gated. set_present_mode() recreates the
 * backend swapchain when needed and returns NYBLER_ERROR_UNSUPPORTED unless the
 * mode appears in the surface's supported mask. */
NYBLER_API NyblerResult nybler_surface_set_present_mode(
  NyblerSurface *surface,
  NyblerPresentMode mode
);
NYBLER_API NyblerPresentMode nybler_surface_get_present_mode(
  const NyblerSurface *surface
);
NYBLER_API uint32_t nybler_surface_get_supported_present_modes(
  const NyblerSurface *surface
);
NYBLER_API NyblerTexture *nybler_surface_current_texture(NyblerSurface *surface);
NYBLER_API NyblerResult nybler_surface_present(NyblerSurface *surface);
/* Optional CPU-side damage tracking. Rects are in surface pixels and are
 * never applied automatically; pass them to nybler_painter_record_dirty() to
 * cull retained display-list items to the damaged region. */
NYBLER_API NyblerResult nybler_surface_add_dirty_rect(
  NyblerSurface *surface,
  const NyblerRect *rect
);
NYBLER_API void nybler_surface_clear_dirty_rects(NyblerSurface *surface);
NYBLER_API size_t nybler_surface_dirty_rect_count(
  const NyblerSurface *surface
);
NYBLER_API NyblerResult nybler_surface_get_dirty_rect(
  const NyblerSurface *surface,
  size_t index,
  NyblerRect *out_rect
);
NYBLER_API void nybler_surface_poll_events(NyblerSurface *surface);
NYBLER_API int nybler_surface_should_close(NyblerSurface *surface);
NYBLER_API NyblerResult nybler_surface_get_size(
  NyblerSurface *surface,
  uint32_t *width,
  uint32_t *height
);
NYBLER_API void nybler_surface_release(NyblerSurface *surface);

/* Native event and frame-loop API. Listeners and bound documents are borrowed:
 * keep them alive for as long as the surface uses them. Binding an explicit
 * layout lets pointer events target nodes from that layout; passing NULL makes
 * the surface compute and own a layout from the bound document on demand. */
NYBLER_API void nybler_surface_set_event_callback(
  NyblerSurface *surface,
  NyblerEventCallback callback,
  void *userdata
);
NYBLER_API void nybler_surface_bind_event_document(
  NyblerSurface *surface,
  NyblerDocument *document,
  NyblerLayout *layout
);
NYBLER_API void nybler_surface_set_should_close(NyblerSurface *surface, int value);
NYBLER_API NyblerResult nybler_surface_run_loop(
  NyblerSurface *surface,
  const NyblerFrameLoopOptions *options,
  NyblerFrameCallback callback,
  void *userdata
);

/* Display-list paint bridge. A painter owns the shaders, pipeline, and vertex
 * buffers needed to turn display-list boxes and text into colored quads.
 * nybler_painter_record() begins and ends the render pass itself, so the caller
 * can finish and submit the encoder. Release the painter only after the
 * submitted command buffers are no longer in use. */
NYBLER_API NyblerResult nybler_painter_create(
  NyblerDevice *device,
  NyblerPainter **out_painter
);
NYBLER_API NyblerResult nybler_painter_record(
  NyblerPainter *painter,
  NyblerCommandEncoder *encoder,
  const NyblerViewport *viewport,
  const NyblerDisplayList *display_list,
  const NyblerRenderPassDescriptor *render_pass
);
/* Damage-aware variant. Empty or NULL rects keep the original behavior;
 * otherwise only display items whose bounds intersect a rect are drawn. */
NYBLER_API NyblerResult nybler_painter_record_dirty(
  NyblerPainter *painter,
  NyblerCommandEncoder *encoder,
  const NyblerViewport *viewport,
  const NyblerDisplayList *display_list,
  const NyblerRenderPassDescriptor *render_pass,
  const NyblerRect *dirty_rects,
  size_t dirty_rect_count
);
NYBLER_API void nybler_painter_release(NyblerPainter *painter);

/* Optional retained vertex staging. Without an attached arena the painter
 * keeps its original per-frame allocation behavior. Attaching or clearing an
 * arena takes effect on the next nybler_painter_record() call. Capacity growth
 * retires the previous GPU buffer instead of freeing it, so already recorded
 * command buffers remain valid until the arena is released. Clear the arena
 * from any painter before releasing it; the painter borrows the pointer. */
NYBLER_API NyblerResult nybler_vertex_arena_create(
  NyblerDevice *device,
  const NyblerVertexArenaDescriptor *descriptor,
  NyblerVertexArena **out_arena
);
NYBLER_API void nybler_vertex_arena_release(NyblerVertexArena *arena);
NYBLER_API void nybler_vertex_arena_get_stats(
  const NyblerVertexArena *arena,
  NyblerVertexArenaStats *out_stats
);
NYBLER_API void nybler_painter_set_vertex_arena(
  NyblerPainter *painter,
  NyblerVertexArena *arena
);

/* Real glyph rendering backed by Trex (FreeType + HarfBuzz). A text renderer
 * owns a glyph atlas texture, sampler, bind group, and textured pipeline.
 * Attach one to a painter with nybler_painter_set_text_renderer(); after that,
 * TEXT display items are drawn as glyph quads instead of colored placeholders.
 * The painter borrows the renderer; keep it alive while commands are in use. */
NYBLER_API NyblerResult nybler_text_renderer_create(
  NyblerDevice *device,
  const char *font_path,
  float font_size,
  NyblerTextRenderer **out_renderer
);
NYBLER_API NyblerResult nybler_text_renderer_create_ex(
  NyblerDevice *device,
  const NyblerTextRendererDescriptorEx *descriptor,
  NyblerTextRenderer **out_renderer
);
/* Add codepoints to the atlas. New codepoints trigger a repack; retired atlas
 * generations stay alive until the renderer is released so already recorded
 * command buffers remain valid. */
NYBLER_API NyblerResult nybler_text_renderer_ensure_codepoints(
  NyblerTextRenderer *renderer,
  const uint32_t *codepoints,
  size_t codepoint_count
);
NYBLER_API NyblerResult nybler_text_renderer_ensure_glyphs(
  NyblerTextRenderer *renderer,
  const char *utf8,
  size_t length
);
NYBLER_API void nybler_text_renderer_get_stats(
  const NyblerTextRenderer *renderer,
  NyblerTextRendererStats *out_stats
);
NYBLER_API void nybler_text_renderer_release(NyblerTextRenderer *renderer);
NYBLER_API void nybler_painter_set_text_renderer(
  NyblerPainter *painter,
  NyblerTextRenderer *renderer
);

/* Shader hot reload. `out_version` receives the module's current generation
 * even when validation fails. VALIDATE_ONLY compiles and diagnoses without
 * changing the module or its pipelines. A successful reload keeps the module
 * handle stable and rebuilds dependent pipelines transactionally. Callers must
 * not reload while commands are being recorded or are in flight. */
NYBLER_API uint32_t nybler_shader_module_get_version(
  const NyblerShaderModule *module
);
NYBLER_API NyblerResult nybler_shader_module_reload(
  NyblerShaderModule *module,
  const NyblerShaderReloadDescriptor *descriptor,
  uint32_t *out_version,
  char **out_error
);

/* Debug overlay. setters borrow their inputs and copy the values; lines are
 * copied by add_line() and may contain embedded NULs or exceed the built-in
 * stats line buffer. build() appends overlay items to an existing display list;
 * record() builds into a temporary list and plays it through a painter. */
NYBLER_API NyblerResult nybler_debug_overlay_create(
  NyblerDevice *device,
  const NyblerDebugOverlayDescriptor *descriptor,
  NyblerDebugOverlay **out_overlay
);
NYBLER_API void nybler_debug_overlay_set_frame_info(
  NyblerDebugOverlay *overlay,
  const NyblerFrameInfo *frame
);
NYBLER_API void nybler_debug_overlay_set_arena_stats(
  NyblerDebugOverlay *overlay,
  const NyblerVertexArenaStats *stats
);
NYBLER_API void nybler_debug_overlay_set_text_stats(
  NyblerDebugOverlay *overlay,
  const NyblerTextRendererStats *stats
);
NYBLER_API void nybler_debug_overlay_set_shader_version(
  NyblerDebugOverlay *overlay,
  const char *label,
  uint32_t version
);
NYBLER_API NyblerResult nybler_debug_overlay_add_line(
  NyblerDebugOverlay *overlay,
  const char *text,
  size_t text_length
);
NYBLER_API void nybler_debug_overlay_clear_lines(NyblerDebugOverlay *overlay);
NYBLER_API NyblerResult nybler_debug_overlay_build(
  const NyblerDebugOverlay *overlay,
  NyblerDisplayList *list
);
NYBLER_API NyblerResult nybler_debug_overlay_record(
  NyblerDebugOverlay *overlay,
  NyblerPainter *painter,
  NyblerCommandEncoder *encoder,
  const NyblerViewport *viewport,
  const NyblerRenderPassDescriptor *render_pass
);
NYBLER_API void nybler_debug_overlay_release(NyblerDebugOverlay *overlay);

/* Frame capture/replay. Capture snapshots are in-memory until serialized;
 * get_data() returns a borrowed buffer owned by the capture. Replay display
 * lists are borrowed and owned by the replay object. No raw NyblerCommand
 * structs or object pointers are stored in the format. */
NYBLER_API NyblerResult nybler_frame_capture_create(
  NyblerDevice *device,
  const NyblerFrameCaptureDescriptor *descriptor,
  NyblerFrameCapture **out_capture
);
NYBLER_API NyblerResult nybler_frame_capture_begin(
  NyblerFrameCapture *capture,
  const NyblerFrameInfo *frame,
  const NyblerViewport *viewport,
  const NyblerRect *dirty_rects,
  size_t dirty_rect_count
);
NYBLER_API NyblerResult nybler_frame_capture_append_display_list(
  NyblerFrameCapture *capture,
  const NyblerDisplayList *list
);
NYBLER_API NyblerResult nybler_frame_capture_end(NyblerFrameCapture *capture);
NYBLER_API NyblerResult nybler_frame_capture_get_data(
  NyblerFrameCapture *capture,
  const uint8_t **out_data,
  size_t *out_size
);
NYBLER_API NyblerResult nybler_frame_capture_write_file(
  NyblerFrameCapture *capture,
  const char *path
);
NYBLER_API void nybler_frame_capture_release(NyblerFrameCapture *capture);

NYBLER_API NyblerResult nybler_frame_replay_create(
  NyblerDevice *device,
  const NyblerFrameReplayDescriptor *descriptor,
  const void *data,
  size_t data_size,
  NyblerFrameReplay **out_replay
);
NYBLER_API NyblerResult nybler_frame_replay_create_from_file(
  NyblerDevice *device,
  const NyblerFrameReplayDescriptor *descriptor,
  const char *path,
  NyblerFrameReplay **out_replay
);
NYBLER_API size_t nybler_frame_replay_get_frame_count(
  const NyblerFrameReplay *replay
);
NYBLER_API NyblerResult nybler_frame_replay_get_frame_info(
  const NyblerFrameReplay *replay,
  size_t index,
  NyblerFrameInfo *out_frame
);
NYBLER_API NyblerResult nybler_frame_replay_get_viewport(
  const NyblerFrameReplay *replay,
  size_t index,
  NyblerViewport *out_viewport
);
NYBLER_API NyblerResult nybler_frame_replay_get_display_list(
  const NyblerFrameReplay *replay,
  size_t index,
  NyblerDisplayList **out_list
);
NYBLER_API size_t nybler_frame_replay_get_dirty_rect_count(
  const NyblerFrameReplay *replay,
  size_t index
);
NYBLER_API const NyblerRect *nybler_frame_replay_get_dirty_rect(
  const NyblerFrameReplay *replay,
  size_t index,
  size_t rect_index
);
NYBLER_API NyblerResult nybler_frame_replay_record_frame(
  const NyblerFrameReplay *replay,
  size_t index,
  NyblerPainter *painter,
  NyblerCommandEncoder *encoder,
  const NyblerRenderPassDescriptor *render_pass
);
NYBLER_API void nybler_frame_replay_release(NyblerFrameReplay *replay);

#ifdef __cplusplus
}
#endif

#endif /* NYBLER_NYBLER_H */
