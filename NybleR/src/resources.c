#include "backend_dispatch.h"
#include "internal.h"

#include <stdlib.h>
#include <string.h>

char *nybler_internal_duplicate_string(const char *value) {
  char *copy;
  size_t length;

  if (!value) return NULL;
  length = strlen(value);
  copy = (char *)malloc(length + 1);
  if (!copy) return NULL;
  memcpy(copy, value, length + 1);
  return copy;
}

static NyblerResult nybler_registry_add(
  void ***items,
  size_t *count,
  size_t *capacity,
  void *item
) {
  void **grown;
  size_t next;

  if (!items || !count || !capacity || !item) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  if (*count < *capacity) {
    (*items)[(*count)++] = item;
    return NYBLER_OK;
  }
  next = *capacity ? *capacity * 2 : 8;
  if (next <= *capacity || next > SIZE_MAX / sizeof(*grown)) {
    return NYBLER_ERROR_OUT_OF_MEMORY;
  }
  grown = (void **)realloc(*items, next * sizeof(*grown));
  if (!grown) return NYBLER_ERROR_OUT_OF_MEMORY;
  *items = grown;
  *capacity = next;
  (*items)[(*count)++] = item;
  return NYBLER_OK;
}

static void nybler_registry_remove(
  void **items,
  size_t *count,
  void *item
) {
  size_t i;

  if (!items || !count || !item) return;
  for (i = 0; i < *count; ++i) {
    if (items[i] == item) {
      memmove(&items[i], &items[i + 1],
        ((*count - i - 1) * sizeof(*items)));
      --*count;
      return;
    }
  }
}

NyblerResult nybler_device_register_render_pipeline(
  NyblerDevice *device,
  NyblerRenderPipeline *pipeline
) {
  if (!device || !pipeline) return NYBLER_ERROR_INVALID_ARGUMENT;
  return nybler_registry_add(
    (void ***)&device->render_pipelines,
    &device->render_pipeline_count,
    &device->render_pipeline_capacity,
    pipeline);
}

void nybler_device_unregister_render_pipeline(
  NyblerDevice *device,
  NyblerRenderPipeline *pipeline
) {
  if (!device) return;
  nybler_registry_remove(
    (void **)device->render_pipelines,
    &device->render_pipeline_count,
    pipeline);
}

NyblerResult nybler_device_register_compute_pipeline(
  NyblerDevice *device,
  NyblerComputePipeline *pipeline
) {
  if (!device || !pipeline) return NYBLER_ERROR_INVALID_ARGUMENT;
  return nybler_registry_add(
    (void ***)&device->compute_pipelines,
    &device->compute_pipeline_count,
    &device->compute_pipeline_capacity,
    pipeline);
}

void nybler_device_unregister_compute_pipeline(
  NyblerDevice *device,
  NyblerComputePipeline *pipeline
) {
  if (!device) return;
  nybler_registry_remove(
    (void **)device->compute_pipelines,
    &device->compute_pipeline_count,
    pipeline);
}

void nybler_internal_free_commands(NyblerCommand *commands, size_t count) {
  size_t i;

  if (!commands) return;
  for (i = 0; i < count; ++i) {
    if (commands[i].kind == NYBLER_COMMAND_BEGIN_RENDER_PASS) {
      free(commands[i].data.render_pass.attachments);
      free(commands[i].data.render_pass.label);
    } else if (commands[i].kind == NYBLER_COMMAND_BEGIN_RENDER_PASS_EX) {
      free(commands[i].data.render_pass_ex.attachments);
      free(commands[i].data.render_pass_ex.depth_stencil);
      free(commands[i].data.render_pass_ex.label);
    } else if (commands[i].kind == NYBLER_COMMAND_BEGIN_COMPUTE_PASS) {
      free(commands[i].data.compute_pass.label);
    }
  }
  free(commands);
}

static int nybler_in_range(uint32_t value, uint32_t first, uint32_t last) {
  return value >= first && value <= last;
}

static int nybler_buffer_fits(const NyblerBuffer *buffer, uint64_t offset, uint64_t size) {
  if (!buffer || offset > buffer->size) return 0;
  return size <= buffer->size - offset;
}

static int nybler_buffer_ranges_overlap(
  uint64_t first_offset,
  uint64_t first_size,
  uint64_t second_offset,
  uint64_t second_size
) {
  if (first_size == 0 || second_size == 0) return 0;
  if (first_offset <= second_offset) {
    return second_offset - first_offset < first_size;
  }
  return first_offset - second_offset < second_size;
}

static uint32_t nybler_vertex_format_size(NyblerVertexFormat format) {
  switch (format) {
    case NYBLER_VERTEX_FORMAT_FLOAT32: return 4;
    case NYBLER_VERTEX_FORMAT_FLOAT32X2: return 8;
    case NYBLER_VERTEX_FORMAT_FLOAT32X3: return 12;
    case NYBLER_VERTEX_FORMAT_FLOAT32X4: return 16;
    default: return 0;
  }
}

static uint32_t nybler_texture_bytes_per_pixel(NyblerTextureFormat format) {
  switch (format) {
    case NYBLER_TEXTURE_FORMAT_R8_UNORM: return 1;
    case NYBLER_TEXTURE_FORMAT_RG8_UNORM: return 2;
    case NYBLER_TEXTURE_FORMAT_RGBA8_UNORM:
    case NYBLER_TEXTURE_FORMAT_BGRA8_UNORM:
    case NYBLER_TEXTURE_FORMAT_R32_FLOAT:
    case NYBLER_TEXTURE_FORMAT_DEPTH24_PLUS:
    case NYBLER_TEXTURE_FORMAT_DEPTH32_FLOAT: return 4;
    case NYBLER_TEXTURE_FORMAT_R16_FLOAT: return 2;
    case NYBLER_TEXTURE_FORMAT_RG32_FLOAT: return 8;
    case NYBLER_TEXTURE_FORMAT_RGBA32_FLOAT: return 16;
    default: return 0;
  }
}

static int nybler_texture_is_depth(NyblerTextureFormat format) {
  return format == NYBLER_TEXTURE_FORMAT_DEPTH24_PLUS ||
         format == NYBLER_TEXTURE_FORMAT_DEPTH32_FLOAT;
}

static uint32_t nybler_mip_level_limit(uint32_t width, uint32_t height) {
  uint32_t largest = width > height ? width : height;
  uint32_t levels = 1;
  while (largest > 1) {
    ++levels;
    largest >>= 1;
  }
  return levels;
}

static int nybler_stencil_format_has_stencil(NyblerTextureFormat format) {
  return format == NYBLER_TEXTURE_FORMAT_DEPTH24_PLUS;
}

static int nybler_validate_stencil_face(const NyblerStencilFaceState *face) {
  return face->compare >= NYBLER_COMPARE_FUNCTION_NONE &&
         face->compare <= NYBLER_COMPARE_FUNCTION_ALWAYS &&
         face->fail_op >= NYBLER_STENCIL_OP_KEEP &&
         face->fail_op <= NYBLER_STENCIL_OP_DECREMENT_WRAP &&
         face->depth_fail_op >= NYBLER_STENCIL_OP_KEEP &&
         face->depth_fail_op <= NYBLER_STENCIL_OP_DECREMENT_WRAP &&
         face->pass_op >= NYBLER_STENCIL_OP_KEEP &&
         face->pass_op <= NYBLER_STENCIL_OP_DECREMENT_WRAP;
}

static int nybler_validate_depth_stencil_state(
  const NyblerDepthStencilState *state
) {
  if (!state || !nybler_texture_is_depth(state->format)) return 0;
  if (state->depth_compare < NYBLER_COMPARE_FUNCTION_NONE ||
      state->depth_compare > NYBLER_COMPARE_FUNCTION_ALWAYS) {
    return 0;
  }
  if (state->stencil_enabled) {
    if (!nybler_stencil_format_has_stencil(state->format)) return 0;
    if (!nybler_validate_stencil_face(&state->front) ||
        !nybler_validate_stencil_face(&state->back)) {
      return 0;
    }
  }
  return 1;
}

/* Advanced attachment views borrow a renderable texture. Mip/array selection
 * itself requires texture views; layer counts beyond one also require the
 * texture-array capability bit. */
static NyblerResult nybler_validate_attachment_view(
  const NyblerDevice *device,
  const NyblerTextureView *view
) {
  const NyblerTextureDescriptor *texture_descriptor;

  if (!view || !view->texture || !view->backend) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  texture_descriptor = &view->texture->descriptor;
  if (!(texture_descriptor->usage & NYBLER_TEXTURE_USAGE_RENDER_ATTACHMENT)) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  if (!nybler_device_supports_capability(device, NYBLER_CAPABILITY_TEXTURE_VIEWS)) {
    return NYBLER_ERROR_UNSUPPORTED;
  }
  if (view->descriptor.base_mip_level > 0 &&
      !nybler_device_supports_capability(device, NYBLER_CAPABILITY_TEXTURE_VIEWS)) {
    return NYBLER_ERROR_UNSUPPORTED;
  }
  if ((view->descriptor.base_array_layer > 0 ||
       view->descriptor.array_layer_count > 1 ||
       texture_descriptor->size.depth_or_array_layers > 1) &&
      !nybler_device_supports_capability(device, NYBLER_CAPABILITY_TEXTURE_ARRAYS)) {
    return NYBLER_ERROR_UNSUPPORTED;
  }
  return NYBLER_OK;
}

static NyblerResult nybler_validate_render_pipeline_base(
  const NyblerRenderPipelineDescriptor *descriptor
) {
  size_t i;

  if (!descriptor->vertex_module || !descriptor->fragment_module ||
      !descriptor->vertex_entry_point || !descriptor->fragment_entry_point ||
      !descriptor->targets || descriptor->target_count == 0 ||
      !nybler_in_range(descriptor->topology,
                       NYBLER_PRIMITIVE_TOPOLOGY_POINT_LIST,
                       NYBLER_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP)) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  if (descriptor->vertex_module->format != NYBLER_SHADER_FORMAT_SPIRV ||
      descriptor->fragment_module->format != NYBLER_SHADER_FORMAT_SPIRV) {
    return NYBLER_ERROR_UNSUPPORTED;
  }
  for (i = 0; i < descriptor->target_count; ++i) {
    if (descriptor->targets[i].format == NYBLER_TEXTURE_FORMAT_UNDEFINED) {
      return NYBLER_ERROR_INVALID_ARGUMENT;
    }
  }
  if (descriptor->vertex_attribute_count) {
    if (!descriptor->vertex_attributes || descriptor->vertex_stride == 0) {
      return NYBLER_ERROR_INVALID_ARGUMENT;
    }
    for (i = 0; i < descriptor->vertex_attribute_count; ++i) {
      const NyblerVertexAttribute *attribute = &descriptor->vertex_attributes[i];
      uint32_t size = nybler_vertex_format_size(attribute->format);
      if (!size || attribute->offset > descriptor->vertex_stride ||
          size > descriptor->vertex_stride - attribute->offset) {
        return NYBLER_ERROR_INVALID_ARGUMENT;
      }
    }
  }
  return NYBLER_OK;
}

static int nybler_validate_texture_descriptor(
  const NyblerTextureDescriptor *descriptor
) {
  const uint32_t known_usage =
    NYBLER_TEXTURE_USAGE_COPY_SRC | NYBLER_TEXTURE_USAGE_COPY_DST |
    NYBLER_TEXTURE_USAGE_TEXTURE_BINDING |
    NYBLER_TEXTURE_USAGE_STORAGE_BINDING |
    NYBLER_TEXTURE_USAGE_RENDER_ATTACHMENT;

  if (!descriptor) return 0;
  if (descriptor->format == NYBLER_TEXTURE_FORMAT_UNDEFINED ||
      !nybler_texture_bytes_per_pixel(descriptor->format)) {
    return 0;
  }
  if (descriptor->size.width == 0 || descriptor->size.height == 0 ||
      descriptor->size.depth_or_array_layers == 0 ||
      descriptor->mip_level_count == 0 || descriptor->sample_count == 0 ||
      descriptor->usage == 0 || (descriptor->usage & ~known_usage)) {
    return 0;
  }
  if (descriptor->sample_count != 1 && descriptor->sample_count != 4) return 0;
  if (descriptor->sample_count == 4 && descriptor->mip_level_count != 1) return 0;
  if (descriptor->mip_level_count >
      nybler_mip_level_limit(descriptor->size.width, descriptor->size.height)) {
    return 0;
  }
  if (descriptor->initial_data &&
      (descriptor->sample_count != 1 ||
       descriptor->size.depth_or_array_layers != 1)) {
    return 0;
  }
  return 1;
}

uint32_t nybler_device_get_capabilities(const NyblerDevice *device) {
  return nybler_backend_get_capabilities(device);
}

int nybler_device_supports_capability(
  const NyblerDevice *device,
  NyblerCapability capability
) {
  const uint32_t bit = (uint32_t)capability;
  if (!bit) return 0;
  return (nybler_backend_get_capabilities(device) & bit) != 0;
}

NyblerResult nybler_device_create_buffer(
  NyblerDevice *device,
  const NyblerBufferDescriptor *descriptor,
  NyblerBuffer **out_buffer
) {
  NyblerBuffer *buffer;
  uint64_t allocation_size;
  NyblerResult result;

  if (!device || !descriptor || !out_buffer) return NYBLER_ERROR_INVALID_ARGUMENT;
  *out_buffer = NULL;
  if (descriptor->size == 0 || descriptor->usage == 0) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  if ((descriptor->usage & NYBLER_BUFFER_USAGE_MAP_READ) &&
      (descriptor->usage & NYBLER_BUFFER_USAGE_MAP_WRITE)) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }

  allocation_size = descriptor->size;
  if (allocation_size > (uint64_t)SIZE_MAX) return NYBLER_ERROR_OUT_OF_MEMORY;

  buffer = (NyblerBuffer *)calloc(1, sizeof(*buffer));
  if (!buffer) return NYBLER_ERROR_OUT_OF_MEMORY;
  buffer->data = (uint8_t *)calloc(1, (size_t)allocation_size);
  if (!buffer->data) {
    free(buffer);
    return NYBLER_ERROR_OUT_OF_MEMORY;
  }
  if (descriptor->initial_data) {
    memcpy(buffer->data, descriptor->initial_data, (size_t)descriptor->size);
  }
  if (descriptor->label) {
    buffer->label = nybler_internal_duplicate_string(descriptor->label);
    if (!buffer->label) {
      free(buffer->data);
      free(buffer);
      return NYBLER_ERROR_OUT_OF_MEMORY;
    }
  }

  buffer->device = device;
  buffer->size = descriptor->size;
  buffer->usage = descriptor->usage;
  result = nybler_backend_create_buffer(device, buffer);
  if (result != NYBLER_OK) {
    free(buffer->label);
    free(buffer->data);
    free(buffer);
    return result;
  }
  *out_buffer = buffer;
  return NYBLER_OK;
}

NyblerResult nybler_buffer_write(
  NyblerBuffer *buffer,
  uint64_t offset,
  const void *data,
  size_t size
) {
  if (!buffer || !data) return NYBLER_ERROR_INVALID_ARGUMENT;
  if (!nybler_buffer_fits(buffer, offset, (uint64_t)size)) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  if (size) memcpy(buffer->data + offset, data, size);
  return nybler_backend_write_buffer(buffer, offset, data, size);
}

NyblerResult nybler_buffer_read(
  const NyblerBuffer *buffer,
  uint64_t offset,
  void *data,
  size_t size
) {
  if (!buffer || !data) return NYBLER_ERROR_INVALID_ARGUMENT;
  if (!nybler_buffer_fits(buffer, offset, (uint64_t)size)) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  if (size) memcpy(data, buffer->data + offset, size);
  return NYBLER_OK;
}

void nybler_buffer_release(NyblerBuffer *buffer) {
  if (!buffer) return;
  nybler_backend_destroy_buffer(buffer);
  free(buffer->label);
  free(buffer->data);
  free(buffer);
}

NyblerResult nybler_device_get_timestamp_period(
  const NyblerDevice *device,
  double *out_period
) {
  if (!device || !out_period) return NYBLER_ERROR_INVALID_ARGUMENT;
  *out_period = 0.0;
  if (!nybler_device_supports_capability(
        device, NYBLER_CAPABILITY_TIMESTAMP_QUERIES)) {
    return NYBLER_ERROR_UNSUPPORTED;
  }
  return nybler_backend_get_timestamp_period(device, out_period);
}

NyblerResult nybler_device_create_query_set(
  NyblerDevice *device,
  const NyblerQuerySetDescriptor *descriptor,
  NyblerQuerySet **out_query_set
) {
  NyblerQuerySet *query_set;
  NyblerResult result;

  if (!device || !descriptor || !out_query_set) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  *out_query_set = NULL;
  if (descriptor->version != 1 || descriptor->flags != 0 ||
      descriptor->type != NYBLER_QUERY_TYPE_TIMESTAMP ||
      descriptor->count == 0) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  if (!nybler_device_supports_capability(
        device, NYBLER_CAPABILITY_TIMESTAMP_QUERIES)) {
    return NYBLER_ERROR_UNSUPPORTED;
  }

  query_set = (NyblerQuerySet *)calloc(1, sizeof(*query_set));
  if (!query_set) return NYBLER_ERROR_OUT_OF_MEMORY;
  if (descriptor->label) {
    query_set->label = nybler_internal_duplicate_string(descriptor->label);
    if (!query_set->label) {
      free(query_set);
      return NYBLER_ERROR_OUT_OF_MEMORY;
    }
  }
  query_set->device = device;
  query_set->type = descriptor->type;
  query_set->count = descriptor->count;

  result = nybler_backend_create_query_set(device, query_set);
  if (result != NYBLER_OK) {
    nybler_query_set_release(query_set);
    return result;
  }
  *out_query_set = query_set;
  return NYBLER_OK;
}

uint32_t nybler_query_set_get_count(const NyblerQuerySet *query_set) {
  return query_set ? query_set->count : 0;
}

void nybler_query_set_release(NyblerQuerySet *query_set) {
  if (!query_set) return;
  nybler_backend_destroy_query_set(query_set);
  free(query_set->label);
  free(query_set);
}

static NyblerResult nybler_device_create_texture_common(
  NyblerDevice *device,
  const NyblerTextureDescriptor *descriptor,
  const void *const *mip_data,
  uint32_t mip_data_count,
  NyblerTexture **out_texture
) {
  NyblerTexture *texture;
  NyblerResult result;

  if (!device || !out_texture || !nybler_validate_texture_descriptor(descriptor)) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  *out_texture = NULL;

  texture = (NyblerTexture *)calloc(1, sizeof(*texture));
  if (!texture) return NYBLER_ERROR_OUT_OF_MEMORY;
  texture->descriptor = *descriptor;
  texture->initial_data_levels = mip_data;
  texture->initial_data_level_count = mip_data_count;
  if (descriptor->label) {
    texture->label = nybler_internal_duplicate_string(descriptor->label);
    if (!texture->label) {
      free(texture);
      return NYBLER_ERROR_OUT_OF_MEMORY;
    }
  }
  texture->device = device;
  result = nybler_backend_create_texture(device, texture);
  texture->initial_data_levels = NULL;
  texture->initial_data_level_count = 0;
  if (result != NYBLER_OK) {
    free(texture->label);
    free(texture);
    return result;
  }
  *out_texture = texture;
  return NYBLER_OK;
}

NyblerResult nybler_device_create_texture(
  NyblerDevice *device,
  const NyblerTextureDescriptor *descriptor,
  NyblerTexture **out_texture
) {
  return nybler_device_create_texture_common(
    device, descriptor, NULL, 0, out_texture);
}

NyblerResult nybler_device_create_texture_ex(
  NyblerDevice *device,
  const NyblerTextureDescriptorEx *descriptor,
  NyblerTexture **out_texture
) {
  if (!descriptor || !out_texture) return NYBLER_ERROR_INVALID_ARGUMENT;
  *out_texture = NULL;
  if (descriptor->version != 1 || descriptor->flags != 0) {
    return NYBLER_ERROR_UNSUPPORTED;
  }
  if (!nybler_validate_texture_descriptor(&descriptor->base)) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  if (descriptor->mip_data) {
    if (descriptor->mip_data_count != descriptor->base.mip_level_count) {
      return NYBLER_ERROR_INVALID_ARGUMENT;
    }
  } else if (descriptor->mip_data_count != 0) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }

  return nybler_device_create_texture_common(
    device,
    &descriptor->base,
    descriptor->mip_data,
    descriptor->mip_data_count,
    out_texture
  );
}

void nybler_texture_release(NyblerTexture *texture) {
  if (!texture) return;
  nybler_backend_destroy_texture(texture);
  free(texture->label);
  free(texture);
}

NyblerResult nybler_device_create_texture_view(
  NyblerDevice *device,
  const NyblerTextureViewDescriptor *descriptor,
  NyblerTextureView **out_view
) {
  NyblerTextureView *view;
  NyblerResult result;
  const NyblerTextureDescriptor *texture_descriptor;
  uint32_t remaining_mips;
  uint32_t remaining_layers;

  if (!device || !descriptor || !out_view || !descriptor->texture) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  *out_view = NULL;
  texture_descriptor = &descriptor->texture->descriptor;
  if (descriptor->format != texture_descriptor->format ||
      !nybler_in_range(descriptor->dimension,
                       NYBLER_TEXTURE_VIEW_DIMENSION_2D,
                       NYBLER_TEXTURE_VIEW_DIMENSION_DEPTH_2D_ARRAY)) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  if ((nybler_texture_is_depth(descriptor->format) &&
       descriptor->dimension != NYBLER_TEXTURE_VIEW_DIMENSION_DEPTH_2D &&
       descriptor->dimension != NYBLER_TEXTURE_VIEW_DIMENSION_DEPTH_2D_ARRAY) ||
      (!nybler_texture_is_depth(descriptor->format) &&
       (descriptor->dimension == NYBLER_TEXTURE_VIEW_DIMENSION_DEPTH_2D ||
        descriptor->dimension == NYBLER_TEXTURE_VIEW_DIMENSION_DEPTH_2D_ARRAY))) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  if (descriptor->base_mip_level >= texture_descriptor->mip_level_count ||
      descriptor->base_array_layer >=
        texture_descriptor->size.depth_or_array_layers) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  remaining_mips =
    texture_descriptor->mip_level_count - descriptor->base_mip_level;
  remaining_layers =
    texture_descriptor->size.depth_or_array_layers - descriptor->base_array_layer;
  if ((descriptor->mip_level_count &&
       descriptor->mip_level_count > remaining_mips) ||
      (descriptor->array_layer_count &&
       descriptor->array_layer_count > remaining_layers) ||
      (descriptor->array_layer_count > 1 &&
       descriptor->dimension != NYBLER_TEXTURE_VIEW_DIMENSION_2D_ARRAY &&
       descriptor->dimension != NYBLER_TEXTURE_VIEW_DIMENSION_DEPTH_2D_ARRAY)) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }

  view = (NyblerTextureView *)calloc(1, sizeof(*view));
  if (!view) return NYBLER_ERROR_OUT_OF_MEMORY;
  view->descriptor = *descriptor;
  if (descriptor->label) {
    view->label = nybler_internal_duplicate_string(descriptor->label);
    if (!view->label) {
      free(view);
      return NYBLER_ERROR_OUT_OF_MEMORY;
    }
  }
  view->device = device;
  view->texture = descriptor->texture;
  result = nybler_backend_create_texture_view(device, view);
  if (result != NYBLER_OK) {
    free(view->label);
    free(view);
    return result;
  }
  *out_view = view;
  return NYBLER_OK;
}

void nybler_texture_view_release(NyblerTextureView *view) {
  if (!view) return;
  nybler_backend_destroy_texture_view(view);
  free(view->label);
  free(view);
}

NyblerResult nybler_device_create_sampler(
  NyblerDevice *device,
  const NyblerSamplerDescriptor *descriptor,
  NyblerSampler **out_sampler
) {
  NyblerSampler *sampler;
  NyblerResult result;

  if (!device || !descriptor || !out_sampler) return NYBLER_ERROR_INVALID_ARGUMENT;
  *out_sampler = NULL;
  if (!nybler_in_range(descriptor->address_mode_u, NYBLER_ADDRESS_MODE_CLAMP_TO_EDGE,
                       NYBLER_ADDRESS_MODE_MIRROR_REPEAT) ||
      !nybler_in_range(descriptor->address_mode_v, NYBLER_ADDRESS_MODE_CLAMP_TO_EDGE,
                       NYBLER_ADDRESS_MODE_MIRROR_REPEAT) ||
      !nybler_in_range(descriptor->address_mode_w, NYBLER_ADDRESS_MODE_CLAMP_TO_EDGE,
                       NYBLER_ADDRESS_MODE_MIRROR_REPEAT) ||
      !nybler_in_range(descriptor->min_filter, NYBLER_FILTER_MODE_NEAREST,
                       NYBLER_FILTER_MODE_LINEAR) ||
      !nybler_in_range(descriptor->mag_filter, NYBLER_FILTER_MODE_NEAREST,
                       NYBLER_FILTER_MODE_LINEAR) ||
      !nybler_in_range(descriptor->mipmap_filter, NYBLER_FILTER_MODE_NEAREST,
                       NYBLER_FILTER_MODE_LINEAR) ||
      !nybler_in_range(descriptor->compare, NYBLER_COMPARE_FUNCTION_NONE,
                       NYBLER_COMPARE_FUNCTION_ALWAYS) ||
      descriptor->lod_min_clamp > descriptor->lod_max_clamp) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }

  sampler = (NyblerSampler *)calloc(1, sizeof(*sampler));
  if (!sampler) return NYBLER_ERROR_OUT_OF_MEMORY;
  sampler->descriptor = *descriptor;
  if (descriptor->label) {
    sampler->label = nybler_internal_duplicate_string(descriptor->label);
    if (!sampler->label) {
      free(sampler);
      return NYBLER_ERROR_OUT_OF_MEMORY;
    }
  }
  sampler->device = device;
  result = nybler_backend_create_sampler(device, sampler);
  if (result != NYBLER_OK) {
    free(sampler->label);
    free(sampler);
    return result;
  }
  *out_sampler = sampler;
  return NYBLER_OK;
}

void nybler_sampler_release(NyblerSampler *sampler) {
  if (!sampler) return;
  nybler_backend_destroy_sampler(sampler);
  free(sampler->label);
  free(sampler);
}

NyblerResult nybler_device_create_bind_group_layout(
  NyblerDevice *device,
  const NyblerBindGroupLayoutDescriptor *descriptor,
  NyblerBindGroupLayout **out_layout
) {
  NyblerBindGroupLayout *layout;
  NyblerResult result;
  size_t i;
  size_t j;

  if (!device || !descriptor || !out_layout) return NYBLER_ERROR_INVALID_ARGUMENT;
  *out_layout = NULL;
  if (descriptor->entry_count == 0 || !descriptor->entries) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  for (i = 0; i < descriptor->entry_count; ++i) {
    const NyblerBindGroupLayoutEntry *entry = &descriptor->entries[i];
    if (entry->visibility == 0 ||
        !nybler_in_range(entry->binding_type, NYBLER_BINDING_TYPE_UNIFORM_BUFFER,
                         NYBLER_BINDING_TYPE_STORAGE_TEXTURE) ||
        (entry->has_dynamic_offset &&
         entry->binding_type != NYBLER_BINDING_TYPE_UNIFORM_BUFFER &&
         entry->binding_type != NYBLER_BINDING_TYPE_STORAGE_BUFFER &&
         entry->binding_type != NYBLER_BINDING_TYPE_READ_ONLY_STORAGE_BUFFER)) {
      return NYBLER_ERROR_INVALID_ARGUMENT;
    }
    for (j = 0; j < i; ++j) {
      if (descriptor->entries[j].binding == entry->binding) {
        return NYBLER_ERROR_INVALID_ARGUMENT;
      }
    }
  }

  layout = (NyblerBindGroupLayout *)calloc(1, sizeof(*layout));
  if (!layout) return NYBLER_ERROR_OUT_OF_MEMORY;
  layout->entries = (NyblerBindGroupLayoutEntry *)calloc(
    descriptor->entry_count, sizeof(*layout->entries));
  if (!layout->entries) {
    free(layout);
    return NYBLER_ERROR_OUT_OF_MEMORY;
  }
  memcpy(layout->entries, descriptor->entries,
         descriptor->entry_count * sizeof(*layout->entries));
  if (descriptor->label) {
    layout->label = nybler_internal_duplicate_string(descriptor->label);
    if (!layout->label) {
      free(layout->entries);
      free(layout);
      return NYBLER_ERROR_OUT_OF_MEMORY;
    }
  }
  layout->device = device;
  layout->entry_count = descriptor->entry_count;
  result = nybler_backend_create_bind_group_layout(device, layout);
  if (result != NYBLER_OK) {
    free(layout->label);
    free(layout->entries);
    free(layout);
    return result;
  }
  *out_layout = layout;
  return NYBLER_OK;
}

void nybler_bind_group_layout_release(NyblerBindGroupLayout *layout) {
  if (!layout) return;
  nybler_backend_destroy_bind_group_layout(layout);
  free(layout->label);
  free(layout->entries);
  free(layout);
}

static const NyblerBindGroupLayoutEntry *nybler_layout_entry(
  const NyblerBindGroupLayout *layout,
  uint32_t binding
) {
  size_t i;

  if (!layout) return NULL;
  for (i = 0; i < layout->entry_count; ++i) {
    if (layout->entries[i].binding == binding) return &layout->entries[i];
  }
  return NULL;
}

typedef struct NyblerBindGroupInputEntry {
  uint32_t binding;
  NyblerBuffer *buffer;
  uint64_t offset;
  uint64_t size;
  NyblerTexture *texture;
  NyblerTextureView *texture_view;
  NyblerSampler *sampler;
} NyblerBindGroupInputEntry;

static NyblerResult nybler_device_create_bind_group_common(
  NyblerDevice *device,
  const NyblerBindGroupLayout *layout,
  const NyblerBindGroupInputEntry *entries,
  size_t entry_count,
  const char *label,
  NyblerDescriptorPool *pool,
  NyblerBindGroup **out_group
) {
  NyblerBindGroup *group;
  NyblerResult result;
  size_t i;
  uint64_t size;

  if (!device || !out_group || !layout || !entries ||
      entry_count != layout->entry_count) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  *out_group = NULL;

  for (i = 0; i < entry_count; ++i) {
    const NyblerBindGroupInputEntry *entry = &entries[i];
    const NyblerBindGroupLayoutEntry *layout_entry =
      nybler_layout_entry(layout, entry->binding);
    int is_buffer = layout_entry &&
      layout_entry->binding_type >= NYBLER_BINDING_TYPE_UNIFORM_BUFFER &&
      layout_entry->binding_type <= NYBLER_BINDING_TYPE_READ_ONLY_STORAGE_BUFFER;
    int is_sampler = layout_entry &&
      (layout_entry->binding_type == NYBLER_BINDING_TYPE_SAMPLER ||
       layout_entry->binding_type == NYBLER_BINDING_TYPE_COMPARISON_SAMPLER);
    int is_texture = layout_entry &&
      (layout_entry->binding_type == NYBLER_BINDING_TYPE_TEXTURE ||
       layout_entry->binding_type == NYBLER_BINDING_TYPE_STORAGE_TEXTURE);

    if (!layout_entry) return NYBLER_ERROR_INVALID_ARGUMENT;
    if (is_buffer && (!entry->buffer ||
        !nybler_buffer_fits(entry->buffer, entry->offset, entry->size))) {
      return NYBLER_ERROR_INVALID_ARGUMENT;
    }
    if (is_sampler && !entry->sampler) return NYBLER_ERROR_INVALID_ARGUMENT;
    if (is_sampler &&
        (layout_entry->binding_type == NYBLER_BINDING_TYPE_COMPARISON_SAMPLER) !=
        (entry->sampler->descriptor.compare != NYBLER_COMPARE_FUNCTION_NONE)) {
      return NYBLER_ERROR_INVALID_ARGUMENT;
    }
    if (is_texture && (!entry->texture_view && !entry->texture)) {
      return NYBLER_ERROR_INVALID_ARGUMENT;
    }
    if (is_texture && entry->texture_view &&
        !(entry->texture_view->texture->descriptor.usage &
          NYBLER_TEXTURE_USAGE_TEXTURE_BINDING)) {
      return NYBLER_ERROR_INVALID_ARGUMENT;
    }
  }

  group = (NyblerBindGroup *)calloc(1, sizeof(*group));
  if (!group) return NYBLER_ERROR_OUT_OF_MEMORY;
  group->entries = (NyblerBindGroupEntryStorage *)calloc(
    entry_count, sizeof(*group->entries));
  if (!group->entries) {
    free(group);
    return NYBLER_ERROR_OUT_OF_MEMORY;
  }
  for (i = 0; i < entry_count; ++i) {
    const NyblerBindGroupInputEntry *entry = &entries[i];
    const NyblerBindGroupLayoutEntry *layout_entry =
      nybler_layout_entry(layout, entry->binding);
    size = entry->size;
    if (entry->buffer && size == 0) size = entry->buffer->size - entry->offset;
    group->entries[i].binding = entry->binding;
    group->entries[i].buffer = entry->buffer;
    group->entries[i].offset = entry->offset;
    group->entries[i].size = size;
    group->entries[i].texture = entry->texture;
    group->entries[i].texture_view = entry->texture_view;
    group->entries[i].sampler = entry->sampler;
    group->entries[i].binding_type = layout_entry->binding_type;
  }
  if (label) {
    group->label = nybler_internal_duplicate_string(label);
    if (!group->label) {
      free(group->entries);
      free(group);
      return NYBLER_ERROR_OUT_OF_MEMORY;
    }
  }

  group->device = device;
  group->layout = layout;
  group->entry_count = entry_count;
  group->pool = pool;
  result = pool
    ? nybler_backend_create_pooled_bind_group(device, group, pool)
    : nybler_backend_create_bind_group(device, group);
  if (result != NYBLER_OK) {
    free(group->label);
    free(group->entries);
    free(group);
    return result;
  }
  *out_group = group;
  return NYBLER_OK;
}

NyblerResult nybler_device_create_bind_group(
  NyblerDevice *device,
  const NyblerBindGroupDescriptor *descriptor,
  NyblerBindGroup **out_group
) {
  NyblerBindGroupInputEntry *entries;
  NyblerResult result;
  size_t i;

  if (!device || !descriptor || !out_group) return NYBLER_ERROR_INVALID_ARGUMENT;
  *out_group = NULL;
  if (!descriptor->layout || !descriptor->entries ||
      descriptor->entry_count != descriptor->layout->entry_count) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  entries = (NyblerBindGroupInputEntry *)calloc(
    descriptor->entry_count, sizeof(*entries));
  if (!entries) return NYBLER_ERROR_OUT_OF_MEMORY;
  for (i = 0; i < descriptor->entry_count; ++i) {
    entries[i].binding = descriptor->entries[i].binding;
    entries[i].buffer = descriptor->entries[i].buffer;
    entries[i].offset = descriptor->entries[i].offset;
    entries[i].size = descriptor->entries[i].size;
    entries[i].texture = descriptor->entries[i].texture;
    entries[i].sampler = descriptor->entries[i].sampler;
  }
  result = nybler_device_create_bind_group_common(
    device,
    descriptor->layout,
    entries,
    descriptor->entry_count,
    descriptor->label,
    NULL,
    out_group
  );
  free(entries);
  return result;
}

NyblerResult nybler_device_create_bind_group_ex(
  NyblerDevice *device,
  const NyblerBindGroupDescriptorEx *descriptor,
  NyblerBindGroup **out_group
) {
  NyblerBindGroupInputEntry *entries;
  NyblerResult result;
  size_t i;

  if (!device || !descriptor || !out_group) return NYBLER_ERROR_INVALID_ARGUMENT;
  *out_group = NULL;
  if (descriptor->version != 1 || descriptor->flags != 0) {
    return NYBLER_ERROR_UNSUPPORTED;
  }
  if (!descriptor->layout || !descriptor->entries ||
      descriptor->entry_count != descriptor->layout->entry_count) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  entries = (NyblerBindGroupInputEntry *)calloc(
    descriptor->entry_count, sizeof(*entries));
  if (!entries) return NYBLER_ERROR_OUT_OF_MEMORY;
  for (i = 0; i < descriptor->entry_count; ++i) {
    entries[i].binding = descriptor->entries[i].binding;
    entries[i].buffer = descriptor->entries[i].buffer;
    entries[i].offset = descriptor->entries[i].offset;
    entries[i].size = descriptor->entries[i].size;
    entries[i].texture_view = descriptor->entries[i].texture_view;
    entries[i].sampler = descriptor->entries[i].sampler;
  }
  result = nybler_device_create_bind_group_common(
    device,
    descriptor->layout,
    entries,
    descriptor->entry_count,
    descriptor->label,
    NULL,
    out_group
  );
  free(entries);
  return result;
}

void nybler_bind_group_release(NyblerBindGroup *group) {
  if (!group) return;
  if (group->pool && group->pool->bind_group_count > 0) {
    --group->pool->bind_group_count;
  }
  nybler_backend_destroy_bind_group(group);
  free(group->label);
  free(group->entries);
  free(group);
}

NyblerResult nybler_device_create_pipeline_cache(
  NyblerDevice *device,
  const NyblerPipelineCacheDescriptor *descriptor,
  NyblerPipelineCache **out_cache
) {
  NyblerPipelineCache *cache;
  NyblerResult result;

  if (!device || !descriptor || !out_cache) return NYBLER_ERROR_INVALID_ARGUMENT;
  *out_cache = NULL;
  if (descriptor->version != 1 || descriptor->flags != 0 ||
      (descriptor->initial_data && descriptor->initial_data_size == 0) ||
      (!descriptor->initial_data && descriptor->initial_data_size != 0)) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  if (!nybler_device_supports_capability(
        device, NYBLER_CAPABILITY_PIPELINE_CACHE)) {
    return NYBLER_ERROR_UNSUPPORTED;
  }

  cache = (NyblerPipelineCache *)calloc(1, sizeof(*cache));
  if (!cache) return NYBLER_ERROR_OUT_OF_MEMORY;
  if (descriptor->label) {
    cache->label = nybler_internal_duplicate_string(descriptor->label);
    if (!cache->label) {
      free(cache);
      return NYBLER_ERROR_OUT_OF_MEMORY;
    }
  }
  cache->device = device;
  cache->initial_data = descriptor->initial_data;
  cache->initial_data_size = descriptor->initial_data_size;
  result = nybler_backend_create_pipeline_cache(device, cache);
  if (result != NYBLER_OK) {
    nybler_pipeline_cache_release(cache);
    return result;
  }
  *out_cache = cache;
  return NYBLER_OK;
}

NyblerResult nybler_pipeline_cache_get_data(
  const NyblerPipelineCache *cache,
  uint8_t **out_data,
  size_t *out_size
) {
  if (!out_data || !out_size) return NYBLER_ERROR_INVALID_ARGUMENT;
  *out_data = NULL;
  *out_size = 0;
  if (!cache) return NYBLER_ERROR_INVALID_ARGUMENT;
  return nybler_backend_get_pipeline_cache_data(cache, out_data, out_size);
}

void nybler_pipeline_cache_data_release(uint8_t *data) {
  free(data);
}

void nybler_pipeline_cache_release(NyblerPipelineCache *cache) {
  if (!cache) return;
  nybler_backend_destroy_pipeline_cache(cache);
  free(cache->label);
  free(cache);
}

NyblerResult nybler_device_create_descriptor_pool(
  NyblerDevice *device,
  const NyblerDescriptorPoolDescriptor *descriptor,
  NyblerDescriptorPool **out_pool
) {
  NyblerDescriptorPool *pool;
  NyblerResult result;

  if (!device || !descriptor || !out_pool) return NYBLER_ERROR_INVALID_ARGUMENT;
  *out_pool = NULL;
  if (descriptor->version != 1 || descriptor->flags != 0 ||
      descriptor->max_bind_groups == 0) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  if (!nybler_device_supports_capability(
        device, NYBLER_CAPABILITY_DESCRIPTOR_POOLING)) {
    return NYBLER_ERROR_UNSUPPORTED;
  }

  pool = (NyblerDescriptorPool *)calloc(1, sizeof(*pool));
  if (!pool) return NYBLER_ERROR_OUT_OF_MEMORY;
  if (descriptor->label) {
    pool->label = nybler_internal_duplicate_string(descriptor->label);
    if (!pool->label) {
      free(pool);
      return NYBLER_ERROR_OUT_OF_MEMORY;
    }
  }
  pool->device = device;
  pool->max_bind_groups = descriptor->max_bind_groups;
  result = nybler_backend_create_descriptor_pool(device, pool);
  if (result != NYBLER_OK) {
    nybler_descriptor_pool_release(pool);
    return result;
  }
  *out_pool = pool;
  return NYBLER_OK;
}

NyblerResult nybler_descriptor_pool_create_bind_group(
  NyblerDescriptorPool *pool,
  const NyblerBindGroupDescriptorEx *descriptor,
  NyblerBindGroup **out_group
) {
  NyblerBindGroupInputEntry *entries;
  NyblerResult result;
  size_t i;

  if (!pool || !descriptor || !out_group) return NYBLER_ERROR_INVALID_ARGUMENT;
  *out_group = NULL;
  if (pool->bind_group_count >= pool->max_bind_groups) return NYBLER_ERROR_OUT_OF_MEMORY;
  if (descriptor->version != 1 || descriptor->flags != 0) {
    return NYBLER_ERROR_UNSUPPORTED;
  }
  if (!descriptor->layout || !descriptor->entries ||
      descriptor->entry_count != descriptor->layout->entry_count ||
      descriptor->layout->device != pool->device) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }

  entries = (NyblerBindGroupInputEntry *)calloc(
    descriptor->entry_count, sizeof(*entries));
  if (!entries) return NYBLER_ERROR_OUT_OF_MEMORY;
  for (i = 0; i < descriptor->entry_count; ++i) {
    entries[i].binding = descriptor->entries[i].binding;
    entries[i].buffer = descriptor->entries[i].buffer;
    entries[i].offset = descriptor->entries[i].offset;
    entries[i].size = descriptor->entries[i].size;
    entries[i].texture_view = descriptor->entries[i].texture_view;
    entries[i].sampler = descriptor->entries[i].sampler;
  }
  result = nybler_device_create_bind_group_common(
    pool->device, descriptor->layout, entries, descriptor->entry_count,
    descriptor->label, pool, out_group);
  free(entries);
  if (result == NYBLER_OK) ++pool->bind_group_count;
  return result;
}

void nybler_descriptor_pool_release(NyblerDescriptorPool *pool) {
  if (!pool) return;
  nybler_backend_destroy_descriptor_pool(pool);
  free(pool->label);
  free(pool);
}

static NyblerResult nybler_create_render_pipeline(
  NyblerDevice *device,
  const NyblerRenderPipelineDescriptor *descriptor,
  uint32_t sample_count,
  const NyblerDepthStencilState *depth_stencil,
  const NyblerPipelineCache *cache,
  NyblerRenderPipeline **out_pipeline
) {
  NyblerRenderPipeline *pipeline;
  NyblerResult result;

  result = nybler_validate_render_pipeline_base(descriptor);
  if (result != NYBLER_OK) return result;
  if (sample_count != 1 && sample_count != 4) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  if (sample_count == 4 &&
      !nybler_device_supports_capability(device, NYBLER_CAPABILITY_MSAA)) {
    return NYBLER_ERROR_UNSUPPORTED;
  }
  if (depth_stencil) {
    if (!nybler_validate_depth_stencil_state(depth_stencil)) {
      return NYBLER_ERROR_INVALID_ARGUMENT;
    }
    if (!nybler_device_supports_capability(
          device, NYBLER_CAPABILITY_DEPTH_STENCIL)) {
      return NYBLER_ERROR_UNSUPPORTED;
    }
  }
  if (cache) {
    if (cache->device != device) return NYBLER_ERROR_INVALID_ARGUMENT;
    if (!nybler_device_supports_capability(
          device, NYBLER_CAPABILITY_PIPELINE_CACHE)) {
      return NYBLER_ERROR_UNSUPPORTED;
    }
  }

  pipeline = (NyblerRenderPipeline *)calloc(1, sizeof(*pipeline));
  if (!pipeline) return NYBLER_ERROR_OUT_OF_MEMORY;
  pipeline->targets = (NyblerColorTargetState *)calloc(
    descriptor->target_count, sizeof(*pipeline->targets));
  if (!pipeline->targets) {
    free(pipeline);
    return NYBLER_ERROR_OUT_OF_MEMORY;
  }
  memcpy(pipeline->targets, descriptor->targets,
         descriptor->target_count * sizeof(*pipeline->targets));
  if (descriptor->vertex_attribute_count) {
    pipeline->vertex_attributes = (NyblerVertexAttribute *)calloc(
      descriptor->vertex_attribute_count,
      sizeof(*pipeline->vertex_attributes));
    if (!pipeline->vertex_attributes) {
      nybler_render_pipeline_release(pipeline);
      return NYBLER_ERROR_OUT_OF_MEMORY;
    }
    memcpy(
      pipeline->vertex_attributes,
      descriptor->vertex_attributes,
      descriptor->vertex_attribute_count * sizeof(*pipeline->vertex_attributes));
    pipeline->vertex_attribute_count = descriptor->vertex_attribute_count;
    pipeline->vertex_stride = descriptor->vertex_stride;
  }

  pipeline->vertex_entry_point =
    nybler_internal_duplicate_string(descriptor->vertex_entry_point);
  pipeline->fragment_entry_point =
    nybler_internal_duplicate_string(descriptor->fragment_entry_point);
  if (descriptor->label) {
    pipeline->label = nybler_internal_duplicate_string(descriptor->label);
  }
  if (!pipeline->vertex_entry_point || !pipeline->fragment_entry_point ||
      (descriptor->label && !pipeline->label)) {
    nybler_render_pipeline_release(pipeline);
    return NYBLER_ERROR_OUT_OF_MEMORY;
  }

  pipeline->device = device;
  pipeline->vertex_module = descriptor->vertex_module;
  pipeline->fragment_module = descriptor->fragment_module;
  pipeline->target_count = descriptor->target_count;
  pipeline->topology = descriptor->topology;
  pipeline->layout = descriptor->layout;
  pipeline->sample_count = sample_count ? sample_count : 1;
  pipeline->cache = cache;
  if (depth_stencil) {
    pipeline->has_depth_stencil = 1;
    pipeline->depth_stencil = *depth_stencil;
  }
  result = nybler_backend_create_pipeline(device, pipeline);
  if (result != NYBLER_OK) {
    nybler_render_pipeline_release(pipeline);
    return result;
  }
  result = nybler_device_register_render_pipeline(device, pipeline);
  if (result != NYBLER_OK) {
    nybler_render_pipeline_release(pipeline);
    return result;
  }
  *out_pipeline = pipeline;
  return NYBLER_OK;
}

NyblerResult nybler_device_create_render_pipeline(
  NyblerDevice *device,
  const NyblerRenderPipelineDescriptor *descriptor,
  NyblerRenderPipeline **out_pipeline
) {
  if (!device || !descriptor || !out_pipeline) return NYBLER_ERROR_INVALID_ARGUMENT;
  *out_pipeline = NULL;
  return nybler_create_render_pipeline(
    device, descriptor, 1, NULL, NULL, out_pipeline);
}

NyblerResult nybler_device_create_render_pipeline_ex(
  NyblerDevice *device,
  const NyblerRenderPipelineDescriptorEx *descriptor,
  NyblerRenderPipeline **out_pipeline
) {
  if (!device || !descriptor || !out_pipeline) return NYBLER_ERROR_INVALID_ARGUMENT;
  *out_pipeline = NULL;
  if (descriptor->version != 1 || descriptor->flags != 0 || !descriptor->base) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  return nybler_create_render_pipeline(
    device, descriptor->base, descriptor->sample_count,
    descriptor->depth_stencil, descriptor->cache, out_pipeline);
}

void nybler_render_pipeline_release(NyblerRenderPipeline *pipeline) {
  if (!pipeline) return;
  nybler_device_unregister_render_pipeline(pipeline->device, pipeline);
  nybler_backend_destroy_pipeline(pipeline);
  free(pipeline->vertex_glsl);
  free(pipeline->fragment_glsl);
  free(pipeline->label);
  free(pipeline->vertex_entry_point);
  free(pipeline->fragment_entry_point);
  free(pipeline->targets);
  free(pipeline->vertex_attributes);
  free(pipeline);
}

NyblerResult nybler_device_create_compute_pipeline(
  NyblerDevice *device,
  const NyblerComputePipelineDescriptor *descriptor,
  NyblerComputePipeline **out_pipeline
) {
  NyblerComputePipeline *pipeline;
  NyblerResult result;
  size_t i;
  int compute_visible = 0;

  if (!device || !descriptor || !out_pipeline) return NYBLER_ERROR_INVALID_ARGUMENT;
  *out_pipeline = NULL;
  if (!descriptor->module || !descriptor->entry_point ||
      !*descriptor->entry_point) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  if (descriptor->module->format != NYBLER_SHADER_FORMAT_SPIRV) {
    return NYBLER_ERROR_UNSUPPORTED;
  }
  if (descriptor->layout) {
    for (i = 0; i < descriptor->layout->entry_count; ++i) {
      if (descriptor->layout->entries[i].visibility &
          NYBLER_SHADER_STAGE_COMPUTE) {
        compute_visible = 1;
        break;
      }
    }
    if (!compute_visible) return NYBLER_ERROR_INVALID_ARGUMENT;
  }

  pipeline = (NyblerComputePipeline *)calloc(1, sizeof(*pipeline));
  if (!pipeline) return NYBLER_ERROR_OUT_OF_MEMORY;
  pipeline->entry_point =
    nybler_internal_duplicate_string(descriptor->entry_point);
  if (descriptor->label) {
    pipeline->label = nybler_internal_duplicate_string(descriptor->label);
  }
  if (!pipeline->entry_point || (descriptor->label && !pipeline->label)) {
    nybler_compute_pipeline_release(pipeline);
    return NYBLER_ERROR_OUT_OF_MEMORY;
  }

  pipeline->device = device;
  pipeline->module = descriptor->module;
  pipeline->layout = descriptor->layout;
  result = nybler_backend_create_compute_pipeline(device, pipeline);
  if (result != NYBLER_OK) {
    nybler_compute_pipeline_release(pipeline);
    return result;
  }
  result = nybler_device_register_compute_pipeline(device, pipeline);
  if (result != NYBLER_OK) {
    nybler_compute_pipeline_release(pipeline);
    return result;
  }
  *out_pipeline = pipeline;
  return NYBLER_OK;
}

void nybler_compute_pipeline_release(NyblerComputePipeline *pipeline) {
  if (!pipeline) return;
  nybler_device_unregister_compute_pipeline(pipeline->device, pipeline);
  nybler_backend_destroy_compute_pipeline(pipeline);
  free(pipeline->label);
  free(pipeline->entry_point);
  free(pipeline);
}

static NyblerResult nybler_encoder_reserve(NyblerCommandEncoder *encoder) {
  NyblerCommand *grown;
  size_t capacity;

  if (encoder->command_count < encoder->command_capacity) return NYBLER_OK;
  capacity = encoder->command_capacity ? encoder->command_capacity * 2 : 8;
  if (capacity < encoder->command_capacity ||
      capacity > SIZE_MAX / sizeof(*grown)) {
    return NYBLER_ERROR_OUT_OF_MEMORY;
  }
  grown = (NyblerCommand *)realloc(
    encoder->commands, capacity * sizeof(*grown));
  if (!grown) return NYBLER_ERROR_OUT_OF_MEMORY;
  encoder->commands = grown;
  encoder->command_capacity = capacity;
  return NYBLER_OK;
}

static NyblerResult nybler_encoder_append(
  NyblerCommandEncoder *encoder,
  const NyblerCommand *command
) {
  NyblerResult result = nybler_encoder_reserve(encoder);

  if (result != NYBLER_OK) return result;
  encoder->commands[encoder->command_count++] = *command;
  return NYBLER_OK;
}

static int nybler_encoder_has_active_pass(const NyblerCommandEncoder *encoder) {
  if (!encoder) return 0;
  return (encoder->active_pass && !encoder->active_pass->ended) ||
         (encoder->active_compute_pass && !encoder->active_compute_pass->ended);
}

static void nybler_free_render_pass_command(NyblerCommand *command) {
  free(command->data.render_pass.attachments);
  free(command->data.render_pass.label);
  memset(command, 0, sizeof(*command));
}

NyblerResult nybler_device_create_command_encoder(
  NyblerDevice *device,
  NyblerCommandEncoder **out_encoder
) {
  NyblerCommandEncoder *encoder;

  if (!device || !out_encoder) return NYBLER_ERROR_INVALID_ARGUMENT;
  *out_encoder = NULL;
  encoder = (NyblerCommandEncoder *)calloc(1, sizeof(*encoder));
  if (!encoder) return NYBLER_ERROR_OUT_OF_MEMORY;
  encoder->device = device;
  *out_encoder = encoder;
  return NYBLER_OK;
}

NyblerResult nybler_command_encoder_begin_render_pass(
  NyblerCommandEncoder *encoder,
  const NyblerRenderPassDescriptor *descriptor,
  NyblerRenderPassEncoder **out_pass
) {
  NyblerCommand command;
  NyblerRenderPassEncoder *pass;
  size_t i;

  if (!encoder || !descriptor || !out_pass) return NYBLER_ERROR_INVALID_ARGUMENT;
  *out_pass = NULL;
  if (nybler_encoder_has_active_pass(encoder)) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  if (descriptor->color_attachment_count == 0 || !descriptor->color_attachments) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  for (i = 0; i < descriptor->color_attachment_count; ++i) {
    const NyblerRenderPassColorAttachment *attachment =
      &descriptor->color_attachments[i];
    if (!attachment->texture ||
        !(attachment->texture->descriptor.usage &
          NYBLER_TEXTURE_USAGE_RENDER_ATTACHMENT) ||
        !nybler_in_range(attachment->load_op, NYBLER_LOAD_OP_LOAD,
                         NYBLER_LOAD_OP_DONT_CARE) ||
        !nybler_in_range(attachment->store_op, NYBLER_STORE_OP_STORE,
                         NYBLER_STORE_OP_DISCARD)) {
      return NYBLER_ERROR_INVALID_ARGUMENT;
    }
  }

  memset(&command, 0, sizeof(command));
  command.kind = NYBLER_COMMAND_BEGIN_RENDER_PASS;
  command.data.render_pass.attachments =
    (NyblerRenderPassColorAttachment *)calloc(
      descriptor->color_attachment_count,
      sizeof(*command.data.render_pass.attachments));
  if (!command.data.render_pass.attachments) return NYBLER_ERROR_OUT_OF_MEMORY;
  memcpy(command.data.render_pass.attachments, descriptor->color_attachments,
         descriptor->color_attachment_count *
         sizeof(*command.data.render_pass.attachments));
  if (descriptor->label) {
    command.data.render_pass.label =
      nybler_internal_duplicate_string(descriptor->label);
    if (!command.data.render_pass.label) {
      free(command.data.render_pass.attachments);
      return NYBLER_ERROR_OUT_OF_MEMORY;
    }
  }
  command.data.render_pass.attachment_count = descriptor->color_attachment_count;

  if (nybler_encoder_append(encoder, &command) != NYBLER_OK) {
    nybler_free_render_pass_command(&command);
    return NYBLER_ERROR_OUT_OF_MEMORY;
  }

  free(encoder->active_pass);
  encoder->active_pass = (NyblerRenderPassEncoder *)calloc(
    1, sizeof(*encoder->active_pass));
  if (!encoder->active_pass) {
    encoder->command_count--;
    nybler_free_render_pass_command(&command);
    return NYBLER_ERROR_OUT_OF_MEMORY;
  }
  encoder->active_pass->encoder = encoder;
  encoder->active_pass->ended = 0;
  *out_pass = encoder->active_pass;
  return NYBLER_OK;
}

static void nybler_free_render_pass_ex_command(NyblerCommand *command) {
  free(command->data.render_pass_ex.attachments);
  free(command->data.render_pass_ex.depth_stencil);
  free(command->data.render_pass_ex.label);
  memset(command, 0, sizeof(*command));
}

NyblerResult nybler_command_encoder_begin_render_pass_ex(
  NyblerCommandEncoder *encoder,
  const NyblerRenderPassDescriptorEx *descriptor,
  NyblerRenderPassEncoder **out_pass
) {
  NyblerCommand command;
  NyblerRenderPassEncoder *pass;
  uint32_t sample_count = 0;
  size_t i;

  if (!encoder || !descriptor || !out_pass) return NYBLER_ERROR_INVALID_ARGUMENT;
  *out_pass = NULL;
  if (nybler_encoder_has_active_pass(encoder)) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  if (descriptor->version != 1 || descriptor->flags != 0 ||
      !descriptor->color_attachments ||
      descriptor->color_attachment_count == 0 ||
      descriptor->color_attachment_count > 1) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  if (!nybler_backend_supports_render_pass_ex(encoder->device)) {
    return NYBLER_ERROR_UNSUPPORTED;
  }

  for (i = 0; i < descriptor->color_attachment_count; ++i) {
    const NyblerRenderPassColorAttachmentEx *attachment =
      &descriptor->color_attachments[i];
    NyblerResult result =
      nybler_validate_attachment_view(encoder->device, attachment->view);
    uint32_t attachment_samples;

    if (result != NYBLER_OK) return result;
    if (!nybler_in_range(attachment->load_op, NYBLER_LOAD_OP_LOAD,
                         NYBLER_LOAD_OP_DONT_CARE) ||
        !nybler_in_range(attachment->store_op, NYBLER_STORE_OP_STORE,
                         NYBLER_STORE_OP_DISCARD)) {
      return NYBLER_ERROR_INVALID_ARGUMENT;
    }
    attachment_samples =
      attachment->view->texture->descriptor.sample_count;
    if (attachment_samples != 1 && attachment_samples != 4) {
      return NYBLER_ERROR_INVALID_ARGUMENT;
    }
    if (sample_count == 0) sample_count = attachment_samples;
    if (sample_count != attachment_samples) {
      return NYBLER_ERROR_INVALID_ARGUMENT;
    }
    if (attachment_samples == 4 &&
        !nybler_device_supports_capability(
          encoder->device, NYBLER_CAPABILITY_MSAA)) {
      return NYBLER_ERROR_UNSUPPORTED;
    }
    if (attachment->resolve_view) {
      result = nybler_validate_attachment_view(
        encoder->device, attachment->resolve_view);
      if (result != NYBLER_OK) return result;
      if (attachment_samples == 1 ||
          attachment->resolve_view->texture->descriptor.sample_count != 1 ||
          attachment->resolve_view->descriptor.format !=
            attachment->view->descriptor.format) {
        return NYBLER_ERROR_INVALID_ARGUMENT;
      }
    } else if (attachment_samples > 1) {
      return NYBLER_ERROR_INVALID_ARGUMENT;
    }
  }

  if (descriptor->depth_stencil_attachment) {
    const NyblerRenderPassDepthStencilAttachment *attachment =
      descriptor->depth_stencil_attachment;
    NyblerResult result =
      nybler_validate_attachment_view(encoder->device, attachment->view);

    if (result != NYBLER_OK) return result;
    if (!nybler_device_supports_capability(
          encoder->device, NYBLER_CAPABILITY_DEPTH_STENCIL)) {
      return NYBLER_ERROR_UNSUPPORTED;
    }
    if (!nybler_texture_is_depth(attachment->view->descriptor.format) ||
        attachment->view->texture->descriptor.sample_count != sample_count ||
        !nybler_in_range(attachment->depth_load_op, NYBLER_LOAD_OP_LOAD,
                         NYBLER_LOAD_OP_DONT_CARE) ||
        !nybler_in_range(attachment->depth_store_op, NYBLER_STORE_OP_STORE,
                         NYBLER_STORE_OP_DISCARD) ||
        !nybler_in_range(attachment->stencil_load_op, NYBLER_LOAD_OP_LOAD,
                         NYBLER_LOAD_OP_DONT_CARE) ||
        !nybler_in_range(attachment->stencil_store_op, NYBLER_STORE_OP_STORE,
                         NYBLER_STORE_OP_DISCARD)) {
      return NYBLER_ERROR_INVALID_ARGUMENT;
    }
  }

  memset(&command, 0, sizeof(command));
  command.kind = NYBLER_COMMAND_BEGIN_RENDER_PASS_EX;
  command.data.render_pass_ex.attachment_count =
    descriptor->color_attachment_count;
  command.data.render_pass_ex.attachments =
    (NyblerRenderPassColorAttachmentEx *)calloc(
      descriptor->color_attachment_count,
      sizeof(*command.data.render_pass_ex.attachments));
  if (!command.data.render_pass_ex.attachments) {
    return NYBLER_ERROR_OUT_OF_MEMORY;
  }
  memcpy(
    command.data.render_pass_ex.attachments,
    descriptor->color_attachments,
    descriptor->color_attachment_count *
      sizeof(*command.data.render_pass_ex.attachments));
  if (descriptor->depth_stencil_attachment) {
    command.data.render_pass_ex.depth_stencil =
      (NyblerRenderPassDepthStencilAttachment *)calloc(
        1, sizeof(*command.data.render_pass_ex.depth_stencil));
    if (!command.data.render_pass_ex.depth_stencil) {
      nybler_free_render_pass_ex_command(&command);
      return NYBLER_ERROR_OUT_OF_MEMORY;
    }
    *command.data.render_pass_ex.depth_stencil =
      *descriptor->depth_stencil_attachment;
  }
  if (descriptor->label) {
    command.data.render_pass_ex.label =
      nybler_internal_duplicate_string(descriptor->label);
    if (!command.data.render_pass_ex.label) {
      nybler_free_render_pass_ex_command(&command);
      return NYBLER_ERROR_OUT_OF_MEMORY;
    }
  }

  if (nybler_encoder_append(encoder, &command) != NYBLER_OK) {
    nybler_free_render_pass_ex_command(&command);
    return NYBLER_ERROR_OUT_OF_MEMORY;
  }

  pass = (NyblerRenderPassEncoder *)calloc(1, sizeof(*pass));
  if (!pass) {
    encoder->command_count--;
    nybler_free_render_pass_ex_command(&command);
    return NYBLER_ERROR_OUT_OF_MEMORY;
  }
  free(encoder->active_pass);
  pass->encoder = encoder;
  pass->ended = 0;
  encoder->active_pass = pass;
  *out_pass = pass;
  return NYBLER_OK;
}

static NyblerResult nybler_append_encoder_command(
  NyblerCommandEncoder *encoder,
  NyblerCommandKind kind,
  const NyblerCommand *command
) {
  NyblerResult result;

  if (!encoder) return NYBLER_ERROR_INVALID_ARGUMENT;
  result = nybler_encoder_reserve(encoder);
  if (result != NYBLER_OK) return result;
  encoder->commands[encoder->command_count] = *command;
  encoder->commands[encoder->command_count].kind = kind;
  encoder->command_count++;
  return NYBLER_OK;
}

static NyblerResult nybler_append_pass_command(
  NyblerRenderPassEncoder *pass,
  NyblerCommandKind kind,
  const NyblerCommand *command
) {
  if (!pass || pass->ended || !pass->encoder) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  return nybler_append_encoder_command(pass->encoder, kind, command);
}

static NyblerResult nybler_append_compute_pass_command(
  NyblerComputePassEncoder *pass,
  NyblerCommandKind kind,
  const NyblerCommand *command
) {
  if (!pass || pass->ended || !pass->encoder) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  return nybler_append_encoder_command(pass->encoder, kind, command);
}

void nybler_render_pass_set_pipeline(
  NyblerRenderPassEncoder *pass,
  NyblerRenderPipeline *pipeline
) {
  NyblerCommand command;

  if (!pipeline) return;
  memset(&command, 0, sizeof(command));
  command.data.set_pipeline.pipeline = pipeline;
  (void)nybler_append_pass_command(
    pass, NYBLER_COMMAND_SET_PIPELINE, &command);
}

void nybler_render_pass_set_bind_group(
  NyblerRenderPassEncoder *pass,
  uint32_t index,
  NyblerBindGroup *group
) {
  NyblerCommand command;

  if (index >= 32 || !group) return;
  memset(&command, 0, sizeof(command));
  command.data.set_bind_group.index = index;
  command.data.set_bind_group.group = group;
  (void)nybler_append_pass_command(
    pass, NYBLER_COMMAND_SET_BIND_GROUP, &command);
}

void nybler_render_pass_set_vertex_buffer(
  NyblerRenderPassEncoder *pass,
  uint32_t slot,
  NyblerBuffer *buffer,
  uint64_t offset
) {
  NyblerCommand command;

  if (slot >= 8 || !buffer || !(buffer->usage & NYBLER_BUFFER_USAGE_VERTEX) ||
      !nybler_buffer_fits(buffer, offset, 0)) {
    return;
  }
  memset(&command, 0, sizeof(command));
  command.data.set_vertex_buffer.slot = slot;
  command.data.set_vertex_buffer.buffer = buffer;
  command.data.set_vertex_buffer.offset = offset;
  (void)nybler_append_pass_command(
    pass, NYBLER_COMMAND_SET_VERTEX_BUFFER, &command);
}

void nybler_render_pass_draw(
  NyblerRenderPassEncoder *pass,
  uint32_t vertex_count,
  uint32_t instance_count,
  uint32_t first_vertex,
  uint32_t first_instance
) {
  NyblerCommand command;

  if (vertex_count == 0 || instance_count == 0) return;
  memset(&command, 0, sizeof(command));
  command.data.draw.vertex_count = vertex_count;
  command.data.draw.instance_count = instance_count;
  command.data.draw.first_vertex = first_vertex;
  command.data.draw.first_instance = first_instance;
  (void)nybler_append_pass_command(pass, NYBLER_COMMAND_DRAW, &command);
}

NyblerResult nybler_command_encoder_begin_compute_pass(
  NyblerCommandEncoder *encoder,
  const NyblerComputePassDescriptor *descriptor,
  NyblerComputePassEncoder **out_pass
) {
  NyblerCommand command;
  NyblerComputePassEncoder *pass;

  if (!encoder || !descriptor || !out_pass) return NYBLER_ERROR_INVALID_ARGUMENT;
  *out_pass = NULL;
  if (nybler_encoder_has_active_pass(encoder)) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }

  memset(&command, 0, sizeof(command));
  command.kind = NYBLER_COMMAND_BEGIN_COMPUTE_PASS;
  if (descriptor->label) {
    command.data.compute_pass.label =
      nybler_internal_duplicate_string(descriptor->label);
    if (!command.data.compute_pass.label) return NYBLER_ERROR_OUT_OF_MEMORY;
  }
  if (nybler_encoder_append(encoder, &command) != NYBLER_OK) {
    free(command.data.compute_pass.label);
    return NYBLER_ERROR_OUT_OF_MEMORY;
  }

  free(encoder->active_compute_pass);
  encoder->active_compute_pass = (NyblerComputePassEncoder *)calloc(
    1, sizeof(*encoder->active_compute_pass));
  if (!encoder->active_compute_pass) {
    encoder->command_count--;
    free(command.data.compute_pass.label);
    return NYBLER_ERROR_OUT_OF_MEMORY;
  }
  encoder->active_compute_pass->encoder = encoder;
  encoder->active_compute_pass->ended = 0;
  *out_pass = encoder->active_compute_pass;
  return NYBLER_OK;
}

void nybler_compute_pass_set_pipeline(
  NyblerComputePassEncoder *pass,
  NyblerComputePipeline *pipeline
) {
  NyblerCommand command;

  if (!pipeline) return;
  memset(&command, 0, sizeof(command));
  command.data.set_compute_pipeline.pipeline = pipeline;
  (void)nybler_append_compute_pass_command(
    pass, NYBLER_COMMAND_SET_COMPUTE_PIPELINE, &command);
}

void nybler_compute_pass_set_bind_group(
  NyblerComputePassEncoder *pass,
  uint32_t index,
  NyblerBindGroup *group
) {
  NyblerCommand command;

  /* The compute pipeline descriptor exposes one bind group layout, so only
   * group 0 has a descriptor set on Vulkan or an argument table on Metal. */
  if (index != 0 || !group) return;
  memset(&command, 0, sizeof(command));
  command.data.set_compute_bind_group.index = index;
  command.data.set_compute_bind_group.group = group;
  (void)nybler_append_compute_pass_command(
    pass, NYBLER_COMMAND_SET_COMPUTE_BIND_GROUP, &command);
}

void nybler_compute_pass_dispatch(
  NyblerComputePassEncoder *pass,
  uint32_t workgroup_count_x,
  uint32_t workgroup_count_y,
  uint32_t workgroup_count_z
) {
  NyblerCommand command;

  if (!workgroup_count_x || !workgroup_count_y || !workgroup_count_z) return;
  memset(&command, 0, sizeof(command));
  command.data.dispatch.workgroup_count_x = workgroup_count_x;
  command.data.dispatch.workgroup_count_y = workgroup_count_y;
  command.data.dispatch.workgroup_count_z = workgroup_count_z;
  (void)nybler_append_compute_pass_command(
    pass, NYBLER_COMMAND_DISPATCH, &command);
}

void nybler_compute_pass_end(NyblerComputePassEncoder *pass) {
  NyblerCommand command;

  if (!pass || pass->ended || !pass->encoder) return;
  memset(&command, 0, sizeof(command));
  if (nybler_append_compute_pass_command(
        pass, NYBLER_COMMAND_END_COMPUTE_PASS, &command) != NYBLER_OK) {
    return;
  }
  pass->ended = 1;
}

NyblerResult nybler_command_encoder_copy_buffer_to_buffer(
  NyblerCommandEncoder *encoder,
  const NyblerBufferCopyDescriptor *copy
) {
  NyblerCommand command;

  if (!encoder || !copy) return NYBLER_ERROR_INVALID_ARGUMENT;
  if (nybler_encoder_has_active_pass(encoder)) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  if (!copy->source || !copy->destination || copy->size == 0 ||
      !(copy->source->usage & NYBLER_BUFFER_USAGE_COPY_SRC) ||
      !(copy->destination->usage & NYBLER_BUFFER_USAGE_COPY_DST) ||
      !nybler_buffer_fits(copy->source, copy->source_offset, copy->size) ||
      !nybler_buffer_fits(copy->destination, copy->destination_offset,
                          copy->size)) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  if (copy->source == copy->destination &&
      nybler_buffer_ranges_overlap(
        copy->source_offset, copy->size,
        copy->destination_offset, copy->size)) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }

  memset(&command, 0, sizeof(command));
  command.kind = NYBLER_COMMAND_COPY_BUFFER_TO_BUFFER;
  command.data.copy_buffer_to_buffer.source = copy->source;
  command.data.copy_buffer_to_buffer.source_offset = copy->source_offset;
  command.data.copy_buffer_to_buffer.destination = copy->destination;
  command.data.copy_buffer_to_buffer.destination_offset =
    copy->destination_offset;
  command.data.copy_buffer_to_buffer.size = copy->size;
  return nybler_encoder_append(encoder, &command);
}

NyblerResult nybler_command_encoder_copy_texture_to_buffer(
  NyblerCommandEncoder *encoder,
  const NyblerImageCopyTexture *source,
  const NyblerImageCopyBuffer *destination,
  const NyblerExtent3D *copy_size
) {
  NyblerCommand command;
  uint32_t bytes_per_pixel;
  uint64_t row_size;
  uint64_t required;
  const NyblerTextureDescriptor *descriptor;

  if (!encoder || !source || !destination || !copy_size) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  if (nybler_encoder_has_active_pass(encoder)) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  descriptor = source->texture ? &source->texture->descriptor : NULL;
  if (!descriptor ||
      !(descriptor->usage & NYBLER_TEXTURE_USAGE_COPY_SRC) ||
      !destination->buffer ||
      !(destination->buffer->usage & NYBLER_BUFFER_USAGE_COPY_DST)) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  if (source->mip_level >= descriptor->mip_level_count) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }

  bytes_per_pixel = nybler_texture_bytes_per_pixel(descriptor->format);
  if (!bytes_per_pixel || copy_size->width == 0 || copy_size->height == 0 ||
      copy_size->depth_or_array_layers == 0 ||
      (uint64_t)source->origin.x + copy_size->width > descriptor->size.width ||
      (uint64_t)source->origin.y + copy_size->height > descriptor->size.height ||
      (uint64_t)source->origin.z + copy_size->depth_or_array_layers >
        descriptor->size.depth_or_array_layers) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }

  row_size = (uint64_t)copy_size->width * bytes_per_pixel;
  if (destination->bytes_per_row < row_size ||
      (destination->rows_per_image &&
       destination->rows_per_image < copy_size->height)) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  {
    uint64_t rows_per_image = destination->rows_per_image
      ? destination->rows_per_image : copy_size->height;
    required =
      ((uint64_t)copy_size->depth_or_array_layers - 1) * rows_per_image *
        destination->bytes_per_row +
      ((uint64_t)copy_size->height - 1) * destination->bytes_per_row +
      row_size;
  }
  if (!nybler_buffer_fits(destination->buffer, destination->offset, required)) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }

  memset(&command, 0, sizeof(command));
  command.kind = NYBLER_COMMAND_COPY_TEXTURE_TO_BUFFER;
  command.data.copy_texture_to_buffer.source = *source;
  command.data.copy_texture_to_buffer.destination = *destination;
  command.data.copy_texture_to_buffer.size = *copy_size;
  return nybler_encoder_append(encoder, &command);
}

NyblerResult nybler_command_encoder_generate_mipmaps(
  NyblerCommandEncoder *encoder,
  NyblerTexture *texture
) {
  NyblerCommand command;
  const NyblerTextureDescriptor *descriptor;

  if (!encoder || !texture) return NYBLER_ERROR_INVALID_ARGUMENT;
  if (nybler_encoder_has_active_pass(encoder)) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  descriptor = &texture->descriptor;
  if (!nybler_device_supports_capability(
        texture->device, NYBLER_CAPABILITY_MIPMAP_GENERATION)) {
    return NYBLER_ERROR_UNSUPPORTED;
  }
  if (descriptor->mip_level_count < 2 || descriptor->sample_count != 1 ||
      !(descriptor->usage & NYBLER_TEXTURE_USAGE_COPY_SRC) ||
      !(descriptor->usage & NYBLER_TEXTURE_USAGE_COPY_DST)) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }

  memset(&command, 0, sizeof(command));
  command.kind = NYBLER_COMMAND_GENERATE_MIPMAPS;
  command.data.generate_mipmaps.texture = texture;
  return nybler_encoder_append(encoder, &command);
}

NyblerResult nybler_command_encoder_write_timestamp(
  NyblerCommandEncoder *encoder,
  NyblerQuerySet *query_set,
  uint32_t query_index
) {
  NyblerCommand command;

  if (!encoder || !query_set || query_set->device != encoder->device) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  if (nybler_encoder_has_active_pass(encoder)) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  if (!nybler_device_supports_capability(
        encoder->device, NYBLER_CAPABILITY_TIMESTAMP_QUERIES)) {
    return NYBLER_ERROR_UNSUPPORTED;
  }
  if (query_set->type != NYBLER_QUERY_TYPE_TIMESTAMP ||
      query_index >= query_set->count) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }

  memset(&command, 0, sizeof(command));
  command.kind = NYBLER_COMMAND_WRITE_TIMESTAMP;
  command.data.write_timestamp.query_set = query_set;
  command.data.write_timestamp.query_index = query_index;
  return nybler_encoder_append(encoder, &command);
}

NyblerResult nybler_command_encoder_resolve_query_set(
  NyblerCommandEncoder *encoder,
  NyblerQuerySet *query_set,
  uint32_t first_query,
  uint32_t count,
  NyblerBuffer *destination,
  uint64_t destination_offset
) {
  NyblerCommand command;
  uint64_t required;

  if (!encoder || !query_set || !destination ||
      query_set->device != encoder->device ||
      destination->device != encoder->device) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  if (nybler_encoder_has_active_pass(encoder)) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  if (!nybler_device_supports_capability(
        encoder->device, NYBLER_CAPABILITY_TIMESTAMP_QUERIES)) {
    return NYBLER_ERROR_UNSUPPORTED;
  }
  if (query_set->type != NYBLER_QUERY_TYPE_TIMESTAMP || count == 0 ||
      first_query >= query_set->count ||
      count > query_set->count - first_query) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  if (!(destination->usage & NYBLER_BUFFER_USAGE_QUERY_RESOLVE) ||
      !(destination->usage & NYBLER_BUFFER_USAGE_COPY_DST) ||
      (destination_offset & 7u) != 0) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  required = (uint64_t)count * 8u;
  if (!nybler_buffer_fits(destination, destination_offset, required)) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }

  memset(&command, 0, sizeof(command));
  command.kind = NYBLER_COMMAND_RESOLVE_QUERY_SET;
  command.data.resolve_query_set.query_set = query_set;
  command.data.resolve_query_set.first_query = first_query;
  command.data.resolve_query_set.count = count;
  command.data.resolve_query_set.destination = destination;
  command.data.resolve_query_set.destination_offset = destination_offset;
  return nybler_encoder_append(encoder, &command);
}

void nybler_render_pass_end(NyblerRenderPassEncoder *pass) {
  NyblerCommand command;

  if (!pass || pass->ended || !pass->encoder) return;
  memset(&command, 0, sizeof(command));
  if (nybler_append_pass_command(
        pass, NYBLER_COMMAND_END_RENDER_PASS, &command) != NYBLER_OK) {
    return;
  }
  pass->ended = 1;
}

NyblerResult nybler_command_encoder_finish(
  NyblerCommandEncoder *encoder,
  NyblerCommandBuffer **out_commands
) {
  NyblerCommandBuffer *commands;

  if (!encoder || !out_commands) return NYBLER_ERROR_INVALID_ARGUMENT;
  *out_commands = NULL;
  if (nybler_encoder_has_active_pass(encoder)) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  if (encoder->command_count == 0) return NYBLER_ERROR_INVALID_ARGUMENT;

  commands = (NyblerCommandBuffer *)calloc(1, sizeof(*commands));
  if (!commands) return NYBLER_ERROR_OUT_OF_MEMORY;
  commands->commands = encoder->commands;
  commands->command_count = encoder->command_count;
  commands->device = encoder->device;

  encoder->commands = NULL;
  encoder->command_count = 0;
  encoder->command_capacity = 0;
  free(encoder->active_pass);
  encoder->active_pass = NULL;
  free(encoder->active_compute_pass);
  encoder->active_compute_pass = NULL;

  *out_commands = commands;
  return NYBLER_OK;
}

void nybler_command_encoder_release(NyblerCommandEncoder *encoder) {
  if (!encoder) return;
  free(encoder->active_pass);
  free(encoder->active_compute_pass);
  nybler_internal_free_commands(encoder->commands, encoder->command_count);
  free(encoder);
}

void nybler_command_buffer_release(NyblerCommandBuffer *commands) {
  if (!commands) return;
  nybler_internal_free_commands(commands->commands, commands->command_count);
  free(commands);
}

NyblerQueue *nybler_device_get_queue(NyblerDevice *device) {
  return device ? device->queue : NULL;
}

NyblerResult nybler_queue_submit(
  NyblerQueue *queue,
  size_t command_count,
  NyblerCommandBuffer *const *commands
) {
  NyblerResult result;
  size_t i;

  if (!queue || !queue->device || !commands) return NYBLER_ERROR_INVALID_ARGUMENT;
  for (i = 0; i < command_count; ++i) {
    if (!commands[i] || commands[i]->device != queue->device) {
      return NYBLER_ERROR_INVALID_ARGUMENT;
    }
  }

  result = nybler_backend_execute(queue->device, command_count, commands);

  /* Commands are validated and consumed here. */
  for (i = 0; i < command_count; ++i) {
    nybler_command_buffer_release(commands[i]);
  }
  return result;
}
