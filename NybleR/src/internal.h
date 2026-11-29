#ifndef NYBLER_INTERNAL_H_
#define NYBLER_INTERNAL_H_

#include "nybler/nybler.h"

#include <stddef.h>

/* Private object layouts shared by the instance and resource implementations.
 * Every public object except a command buffer borrows its creating device. */

struct NyblerInstance {
  NyblerBackend backend;
  int headless;
  char *preferred_adapter;
};

struct NyblerAdapter {
  NyblerInstance *instance;
};

struct NyblerQueue {
  NyblerDevice *device;
};

typedef struct NyblerGlfwWindow NyblerGlfwWindow;

struct NyblerDevice {
  NyblerAdapter *adapter;
  NyblerQueue *queue;
  NyblerSurface *surface;
  NyblerBackend backend;
  void *backend_context;
  /* Pipeline registries used by shader hot reload. Pipelines borrow modules,
   * so reload walks these lists to rebuild dependent backend state. */
  NyblerRenderPipeline **render_pipelines;
  size_t render_pipeline_count;
  size_t render_pipeline_capacity;
  NyblerComputePipeline **compute_pipelines;
  size_t compute_pipeline_count;
  size_t compute_pipeline_capacity;
};

struct NyblerShaderModule {
  NyblerDevice *device;
  NyblerShaderFormat format;
  uint8_t *code;
  size_t code_size;
  /* Original WGSL text, retained for pipeline-specific GLSL generation. */
  uint8_t *source;
  size_t source_size;
  char *label;
  /* Incremented only after a reload and all dependent pipelines rebuild. */
  uint32_t generation;
};

struct NyblerBuffer {
  NyblerDevice *device;
  uint64_t size;
  uint32_t usage;
  uint8_t *data;
  char *label;
  void *backend;
};

struct NyblerQuerySet {
  NyblerDevice *device;
  NyblerQueryType type;
  uint32_t count;
  char *label;
  void *backend;
};

struct NyblerTexture {
  NyblerDevice *device;
  NyblerTextureDescriptor descriptor;
  /* Borrowed only during creation; backends consume it synchronously. */
  const void *const *initial_data_levels;
  uint32_t initial_data_level_count;
  char *label;
  void *backend;
};

struct NyblerTextureView {
  NyblerDevice *device;
  NyblerTexture *texture;
  NyblerTextureViewDescriptor descriptor;
  char *label;
  void *backend;
};

struct NyblerSampler {
  NyblerDevice *device;
  NyblerSamplerDescriptor descriptor;
  char *label;
  void *backend;
};

struct NyblerBindGroupLayout {
  NyblerDevice *device;
  NyblerBindGroupLayoutEntry *entries;
  size_t entry_count;
  char *label;
  void *backend;
};

typedef struct NyblerBindGroupEntryStorage {
  uint32_t binding;
  NyblerBuffer *buffer;
  uint64_t offset;
  uint64_t size;
  NyblerTexture *texture;
  NyblerTextureView *texture_view;
  NyblerSampler *sampler;
  NyblerBindingType binding_type;
} NyblerBindGroupEntryStorage;

struct NyblerBindGroup {
  NyblerDevice *device;
  const NyblerBindGroupLayout *layout;
  NyblerBindGroupEntryStorage *entries;
  size_t entry_count;
  char *label;
  /* Borrowed when this group was allocated from a descriptor pool. */
  NyblerDescriptorPool *pool;
  void *backend;
};

struct NyblerPipelineCache {
  NyblerDevice *device;
  const void *initial_data;
  size_t initial_data_size;
  char *label;
  void *backend;
};

struct NyblerDescriptorPool {
  NyblerDevice *device;
  uint32_t max_bind_groups;
  uint32_t bind_group_count;
  char *label;
  void *backend;
};

struct NyblerTextRenderer {
  NyblerDevice *device;
  void *atlas;
  void *shaper;
  NyblerTexture *atlas_texture;
  NyblerSampler *sampler;
  NyblerBindGroupLayout *bind_group_layout;
  NyblerBindGroup *bind_group;
  NyblerShaderModule *vertex_module;
  NyblerShaderModule *fragment_module;
  NyblerRenderPipeline *pipeline;
  float font_size;
  char *font_path;
  unsigned int atlas_width;
  unsigned int atlas_height;
  uint32_t *codepoints;
  size_t codepoint_count;
  size_t codepoint_capacity;
  uint32_t repack_count;
  /* Retired texture/bind-group generations. Defined privately in text.cpp. */
  void *retired_generations;
  size_t retired_generation_count;
};

struct NyblerComputePipeline {
  NyblerDevice *device;
  NyblerShaderModule *module;
  char *entry_point;
  const NyblerBindGroupLayout *layout;
  char *label;
  void *backend;
};

struct NyblerRenderPipeline {
  NyblerDevice *device;
  NyblerShaderModule *vertex_module;
  NyblerShaderModule *fragment_module;
  char *vertex_entry_point;
  char *fragment_entry_point;
  NyblerColorTargetState *targets;
  size_t target_count;
  NyblerPrimitiveTopology topology;
  const NyblerBindGroupLayout *layout;
  NyblerVertexAttribute *vertex_attributes;
  size_t vertex_attribute_count;
  uint32_t vertex_stride;
  /* Additive multisample/depth state and borrowed pipeline cache. */
  uint32_t sample_count;
  int has_depth_stencil;
  NyblerDepthStencilState depth_stencil;
  const NyblerPipelineCache *cache;
  /* Pipeline-specific GLSL ES 300 generated from the modules' WGSL. */
  char *vertex_glsl;
  size_t vertex_glsl_size;
  char *fragment_glsl;
  size_t fragment_glsl_size;
  char *label;
  void *backend;
};

typedef enum NyblerCommandKind {
  NYBLER_COMMAND_NONE = 0,
  NYBLER_COMMAND_BEGIN_RENDER_PASS,
  NYBLER_COMMAND_BEGIN_RENDER_PASS_EX,
  NYBLER_COMMAND_END_RENDER_PASS,
  NYBLER_COMMAND_SET_PIPELINE,
  NYBLER_COMMAND_SET_BIND_GROUP,
  NYBLER_COMMAND_SET_VERTEX_BUFFER,
  NYBLER_COMMAND_DRAW,
  NYBLER_COMMAND_COPY_TEXTURE_TO_BUFFER,
  NYBLER_COMMAND_BEGIN_COMPUTE_PASS,
  NYBLER_COMMAND_END_COMPUTE_PASS,
  NYBLER_COMMAND_SET_COMPUTE_PIPELINE,
  NYBLER_COMMAND_SET_COMPUTE_BIND_GROUP,
  NYBLER_COMMAND_DISPATCH,
  NYBLER_COMMAND_COPY_BUFFER_TO_BUFFER,
  NYBLER_COMMAND_GENERATE_MIPMAPS,
  NYBLER_COMMAND_WRITE_TIMESTAMP,
  NYBLER_COMMAND_RESOLVE_QUERY_SET
} NyblerCommandKind;

typedef struct NyblerCommand {
  NyblerCommandKind kind;
  union {
    struct {
      NyblerRenderPassColorAttachment *attachments;
      size_t attachment_count;
      char *label;
    } render_pass;
    struct {
      NyblerRenderPassColorAttachmentEx *attachments;
      size_t attachment_count;
      NyblerRenderPassDepthStencilAttachment *depth_stencil;
      char *label;
    } render_pass_ex;
    struct {
      NyblerRenderPipeline *pipeline;
    } set_pipeline;
    struct {
      uint32_t index;
      NyblerBindGroup *group;
    } set_bind_group;
    struct {
      uint32_t slot;
      NyblerBuffer *buffer;
      uint64_t offset;
    } set_vertex_buffer;
    struct {
      uint32_t vertex_count;
      uint32_t instance_count;
      uint32_t first_vertex;
      uint32_t first_instance;
    } draw;
    struct {
      NyblerImageCopyTexture source;
      NyblerImageCopyBuffer destination;
      NyblerExtent3D size;
    } copy_texture_to_buffer;
    struct {
      char *label;
    } compute_pass;
    struct {
      NyblerComputePipeline *pipeline;
    } set_compute_pipeline;
    struct {
      uint32_t index;
      NyblerBindGroup *group;
    } set_compute_bind_group;
    struct {
      uint32_t workgroup_count_x;
      uint32_t workgroup_count_y;
      uint32_t workgroup_count_z;
    } dispatch;
    struct {
      NyblerBuffer *source;
      uint64_t source_offset;
      NyblerBuffer *destination;
      uint64_t destination_offset;
      uint64_t size;
    } copy_buffer_to_buffer;
    struct {
      NyblerTexture *texture;
    } generate_mipmaps;
    struct {
      NyblerQuerySet *query_set;
      uint32_t query_index;
    } write_timestamp;
    struct {
      NyblerQuerySet *query_set;
      uint32_t first_query;
      uint32_t count;
      NyblerBuffer *destination;
      uint64_t destination_offset;
    } resolve_query_set;
  } data;
} NyblerCommand;

struct NyblerRenderPassEncoder {
  NyblerCommandEncoder *encoder;
  int ended;
};

struct NyblerComputePassEncoder {
  NyblerCommandEncoder *encoder;
  int ended;
};

struct NyblerCommandEncoder {
  NyblerDevice *device;
  NyblerCommand *commands;
  size_t command_count;
  size_t command_capacity;
  NyblerRenderPassEncoder *active_pass;
  NyblerComputePassEncoder *active_compute_pass;
};

struct NyblerCommandBuffer {
  NyblerDevice *device;
  NyblerCommand *commands;
  size_t command_count;
};

/* Private window event payload. It uses only NybleR public value types so the
 * GLFW bridge never leaks platform types into installed headers. */
typedef struct NyblerGlfwEvent {
  NyblerEventType type;
  uint64_t timestamp_ns;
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
} NyblerGlfwEvent;

struct NyblerSurface {
  NyblerDevice *device;
  NyblerGlfwWindow *window;
  NyblerBackend backend;
  void *backend_context;
  NyblerTexture *current_texture;
  uint32_t width;
  uint32_t height;
  uint32_t content_width;
  uint32_t content_height;
  double pointer_x;
  double pointer_y;
  int close_requested;
  uint64_t loop_start_ns;
  NyblerDocument *event_document;
  NyblerLayout *event_layout;
  int event_layout_owned;
  NyblerEventCallback event_callback;
  void *event_userdata;
  NyblerRect *dirty_rects;
  size_t dirty_rect_count;
  size_t dirty_rect_capacity;
  /* Frame pacing state. FIFO is the default for the original create path. */
  NyblerPresentMode requested_present_mode;
  NyblerPresentMode present_mode;
  uint32_t supported_present_modes;
};

#ifdef __cplusplus
extern "C" {
#endif
char *nybler_internal_duplicate_string(const char *value);
void nybler_string_release(char *value);
void nybler_shader_code_release(uint8_t *code);

uint64_t nybler_internal_monotonic_ns(void);
void nybler_internal_sleep_ns(uint64_t duration_ns);

void nybler_internal_free_commands(NyblerCommand *commands, size_t count);

/* Device pipeline registries, implemented in resources.c. */
NyblerResult nybler_device_register_render_pipeline(
  NyblerDevice *device,
  NyblerRenderPipeline *pipeline
);
void nybler_device_unregister_render_pipeline(
  NyblerDevice *device,
  NyblerRenderPipeline *pipeline
);
NyblerResult nybler_device_register_compute_pipeline(
  NyblerDevice *device,
  NyblerComputePipeline *pipeline
);
void nybler_device_unregister_compute_pipeline(
  NyblerDevice *device,
  NyblerComputePipeline *pipeline
);
#ifdef __cplusplus
}
#endif

/* Text bridge implemented in text.cpp. Fills `vertices` with 32-byte textured
 * quads (position.xy, uv.xy, color.rgba) for a single display item. Returns 1
 * on success, 0 if the capacity is insufficient. */
#ifdef __cplusplus
extern "C" {
#endif
int nybler_text_shape(
  NyblerTextRenderer *renderer,
  const char *text,
  size_t text_length,
  const NyblerRect *rect,
  const NyblerViewport *viewport,
  const NyblerColor *color,
  float *vertices,
  size_t *vertex_count,
  size_t capacity
);
#ifdef __cplusplus
}
#endif

/* Computed style bridge. document.c owns Lexbor's CSSOM and exposes serialized
 * cascade winners to layout.c without leaking Lexbor types into the public API.
 * Returned strings are heap allocated and must be released with the matching
 * release function. */
#ifdef __cplusplus
extern "C" {
#endif
char *nybler_internal_computed_style_value(
  NyblerDocument *document,
  NyblerNode *node,
  const char *property_name,
  size_t property_length,
  size_t *out_length
);

void nybler_internal_computed_style_value_release(char *value);
#ifdef __cplusplus
}
#endif

#endif /* NYBLER_INTERNAL_H_ */
