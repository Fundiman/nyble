#include "backend_dispatch.h"

#include "backend_loader.h"
#include "glfw_window.h"
#include "mesa_backend.h"
#include "metal_backend.h"
#include "shader_bridge.h"
#include "vulkan_backend.h"

#include <stdlib.h>
#include <string.h>

typedef struct NyblerSoftwareTexture {
  uint8_t *pixels;
  uint32_t width;
  uint32_t height;
  uint32_t bytes_per_pixel;
} NyblerSoftwareTexture;

static uint32_t nybler_dispatch_bytes_per_pixel(NyblerTextureFormat format) {
  switch (format) {
    case NYBLER_TEXTURE_FORMAT_R8_UNORM: return 1;
    case NYBLER_TEXTURE_FORMAT_RG8_UNORM:
    case NYBLER_TEXTURE_FORMAT_R16_FLOAT: return 2;
    case NYBLER_TEXTURE_FORMAT_RGBA8_UNORM:
    case NYBLER_TEXTURE_FORMAT_BGRA8_UNORM:
    case NYBLER_TEXTURE_FORMAT_R32_FLOAT:
    case NYBLER_TEXTURE_FORMAT_DEPTH24_PLUS:
    case NYBLER_TEXTURE_FORMAT_DEPTH32_FLOAT: return 4;
    case NYBLER_TEXTURE_FORMAT_RG32_FLOAT: return 8;
    case NYBLER_TEXTURE_FORMAT_RGBA32_FLOAT: return 16;
    default: return 0;
  }
}

static int nybler_dispatch_is_vulkan(NyblerBackend backend) {
  return backend == NYBLER_BACKEND_VULKAN ||
         backend == NYBLER_BACKEND_MESA_VULKAN;
}

static int nybler_dispatch_is_software(NyblerBackend backend) {
  return backend == NYBLER_BACKEND_NULL ||
         backend == NYBLER_BACKEND_SOFTWARE;
}

NyblerResult nybler_backend_init_offscreen(NyblerDevice *device) {
  if (!device) return NYBLER_ERROR_INVALID_ARGUMENT;

  switch (device->backend) {
    case NYBLER_BACKEND_AUTO:
    case NYBLER_BACKEND_MESA_GL: {
      NyblerMesaContext *context = NULL;
      NyblerResult result = nybler_mesa_init(&context);
      if (result == NYBLER_OK) {
        device->backend = NYBLER_BACKEND_MESA_GL;
        device->backend_context = context;
        return NYBLER_OK;
      }
      if (device->backend == NYBLER_BACKEND_MESA_GL) return result;
      device->backend = NYBLER_BACKEND_SOFTWARE;
      return NYBLER_OK;
    }
    case NYBLER_BACKEND_MESA_VULKAN:
    case NYBLER_BACKEND_VULKAN:
    case NYBLER_BACKEND_METAL:
      return NYBLER_ERROR_UNSUPPORTED;
    case NYBLER_BACKEND_NULL:
    case NYBLER_BACKEND_SOFTWARE:
      device->backend = NYBLER_BACKEND_SOFTWARE;
      return NYBLER_OK;
    default:
      return NYBLER_ERROR_UNSUPPORTED;
  }
}

NyblerResult nybler_backend_init_windowed(
  NyblerDevice *device,
  NyblerSurface *surface
) {
  if (!device || !surface) return NYBLER_ERROR_INVALID_ARGUMENT;

  switch (device->backend) {
    case NYBLER_BACKEND_MESA_VULKAN:
    case NYBLER_BACKEND_VULKAN: {
      NyblerVulkanContext *context = NULL;
      NyblerResult result = nybler_vulkan_init(device, surface, &context);
      if (result != NYBLER_OK) return result;
      device->backend = NYBLER_BACKEND_VULKAN;
      device->backend_context = context;
      surface->backend_context = context;
      return NYBLER_OK;
    }
    case NYBLER_BACKEND_METAL: {
      NyblerMetalContext *context = NULL;
      NyblerResult result = nybler_metal_init(device, surface, &context);
      if (result != NYBLER_OK) return result;
      device->backend_context = context;
      surface->backend_context = context;
      return NYBLER_OK;
    }
    case NYBLER_BACKEND_AUTO:
    case NYBLER_BACKEND_MESA_GL: {
      void *display = NULL;
      void *config = NULL;
      void *egl_surface = NULL;
      NyblerMesaContext *context = NULL;
      NyblerResult result;

      if (!surface->window) return NYBLER_ERROR_BACKEND_UNAVAILABLE;
      result = nybler_glfw_get_egl(
        surface->window, &display, &config, &egl_surface);
      if (result != NYBLER_OK) return result;
      result = nybler_mesa_init_windowed(
        display, config, egl_surface, &context);
      if (result != NYBLER_OK) return result;
      device->backend = NYBLER_BACKEND_MESA_GL;
      device->backend_context = context;
      return NYBLER_OK;
    }
    case NYBLER_BACKEND_NULL:
    case NYBLER_BACKEND_SOFTWARE:
      device->backend = NYBLER_BACKEND_SOFTWARE;
      return NYBLER_OK;
    default:
      return NYBLER_ERROR_UNSUPPORTED;
  }
}

void nybler_backend_destroy_device(NyblerDevice *device) {
  if (!device) return;

  if (nybler_dispatch_is_vulkan(device->backend)) {
    nybler_vulkan_destroy(device);
  } else if (device->backend == NYBLER_BACKEND_METAL) {
    nybler_metal_destroy(device);
  } else if (device->backend == NYBLER_BACKEND_MESA_GL) {
    nybler_mesa_destroy((NyblerMesaContext *)device->backend_context);
  }
  device->backend_context = NULL;
}

NyblerResult nybler_backend_create_buffer(
  NyblerDevice *device,
  NyblerBuffer *buffer
) {
  if (!device || !buffer) return NYBLER_ERROR_INVALID_ARGUMENT;

  if (nybler_dispatch_is_vulkan(device->backend)) {
    return nybler_vulkan_create_buffer(device, buffer);
  }
  if (device->backend == NYBLER_BACKEND_METAL) {
    return nybler_metal_create_buffer(device, buffer);
  }
  return NYBLER_OK;
}

NyblerResult nybler_backend_write_buffer(
  NyblerBuffer *buffer,
  uint64_t offset,
  const void *data,
  size_t size
) {
  if (!buffer || !buffer->device) return NYBLER_ERROR_INVALID_ARGUMENT;

  if (nybler_dispatch_is_vulkan(buffer->device->backend)) {
    return nybler_vulkan_write_buffer(buffer, offset, data, size);
  }
  if (buffer->device->backend == NYBLER_BACKEND_METAL) {
    return nybler_metal_write_buffer(buffer, offset, data, size);
  }
  return NYBLER_OK;
}

void nybler_backend_destroy_buffer(NyblerBuffer *buffer) {
  if (!buffer || !buffer->device) return;

  if (nybler_dispatch_is_vulkan(buffer->device->backend)) {
    nybler_vulkan_destroy_buffer(buffer);
  } else if (buffer->device->backend == NYBLER_BACKEND_METAL) {
    nybler_metal_destroy_buffer(buffer);
  }
  buffer->backend = NULL;
}

NyblerResult nybler_backend_get_timestamp_period(
  const NyblerDevice *device,
  double *out_period
) {
  if (!device || !out_period) return NYBLER_ERROR_INVALID_ARGUMENT;
  *out_period = 0.0;

  if (nybler_dispatch_is_vulkan(
        device->surface ? device->surface->backend : device->backend)) {
    return nybler_vulkan_get_timestamp_period(device, out_period);
  }
  return NYBLER_ERROR_UNSUPPORTED;
}

NyblerResult nybler_backend_create_query_set(
  NyblerDevice *device,
  NyblerQuerySet *query_set
) {
  if (!device || !query_set) return NYBLER_ERROR_INVALID_ARGUMENT;

  if (nybler_dispatch_is_vulkan(device->backend)) {
    return nybler_vulkan_create_query_set(device, query_set);
  }
  return NYBLER_ERROR_UNSUPPORTED;
}

void nybler_backend_destroy_query_set(NyblerQuerySet *query_set) {
  if (!query_set || !query_set->device) return;

  if (nybler_dispatch_is_vulkan(query_set->device->backend)) {
    nybler_vulkan_destroy_query_set(query_set);
  }
  query_set->backend = NULL;
}

NyblerResult nybler_backend_create_texture(
  NyblerDevice *device,
  NyblerTexture *texture
) {
  uint32_t bpp;
  uint64_t size;

  if (!device || !texture) return NYBLER_ERROR_INVALID_ARGUMENT;

  {
    const uint32_t capabilities = nybler_backend_get_capabilities(device);
    const NyblerTextureDescriptor *descriptor = &texture->descriptor;
    if (descriptor->mip_level_count > 1 &&
        !(capabilities & NYBLER_CAPABILITY_MIPMAP_GENERATION)) {
      return NYBLER_ERROR_UNSUPPORTED;
    }
    if (descriptor->size.depth_or_array_layers > 1 &&
        !(capabilities & NYBLER_CAPABILITY_TEXTURE_ARRAYS)) {
      return NYBLER_ERROR_UNSUPPORTED;
    }
    if (descriptor->sample_count == 4 &&
        !(capabilities & NYBLER_CAPABILITY_MSAA)) {
      return NYBLER_ERROR_UNSUPPORTED;
    }
    if ((descriptor->format == NYBLER_TEXTURE_FORMAT_DEPTH24_PLUS ||
         descriptor->format == NYBLER_TEXTURE_FORMAT_DEPTH32_FLOAT) &&
        !(capabilities & NYBLER_CAPABILITY_DEPTH_STENCIL)) {
      return NYBLER_ERROR_UNSUPPORTED;
    }
  }

  if (nybler_dispatch_is_vulkan(device->backend)) {
    return nybler_vulkan_create_texture(device, texture);
  }
  if (device->backend == NYBLER_BACKEND_METAL) {
    return nybler_metal_create_texture(device, texture);
  }
  if (device->backend == NYBLER_BACKEND_MESA_GL) {
    return nybler_mesa_create_texture(
      (NyblerMesaContext *)device->backend_context, texture);
  }

  bpp = nybler_dispatch_bytes_per_pixel(texture->descriptor.format);
  if (!bpp) return NYBLER_ERROR_UNSUPPORTED;
  size = (uint64_t)texture->descriptor.size.width *
         texture->descriptor.size.height * bpp;
  if (size > SIZE_MAX) return NYBLER_ERROR_OUT_OF_MEMORY;
  NyblerSoftwareTexture *state =
    (NyblerSoftwareTexture *)calloc(1, sizeof(*state));
  if (!state) return NYBLER_ERROR_OUT_OF_MEMORY;
  state->pixels = (uint8_t *)calloc(1, (size_t)size ? (size_t)size : 1);
  if (!state->pixels) {
    free(state);
    return NYBLER_ERROR_OUT_OF_MEMORY;
  }
  state->width = texture->descriptor.size.width;
  state->height = texture->descriptor.size.height;
  state->bytes_per_pixel = bpp;
  if (texture->descriptor.initial_data && size) {
    memcpy(state->pixels, texture->descriptor.initial_data, (size_t)size);
  }
  texture->backend = state;
  return NYBLER_OK;
}

void nybler_backend_destroy_texture(NyblerTexture *texture) {
  if (!texture || !texture->device) return;

  if (nybler_dispatch_is_vulkan(texture->device->backend)) {
    nybler_vulkan_destroy_texture(texture);
  } else if (texture->device->backend == NYBLER_BACKEND_METAL) {
    nybler_metal_destroy_texture(texture);
  } else if (texture->device->backend == NYBLER_BACKEND_MESA_GL) {
    nybler_mesa_destroy_texture(texture);
  } else {
    NyblerSoftwareTexture *state = (NyblerSoftwareTexture *)texture->backend;
    if (state) {
      free(state->pixels);
      free(state);
    }
  }
  texture->backend = NULL;
}

NyblerResult nybler_backend_create_texture_view(
  NyblerDevice *device,
  NyblerTextureView *view
) {
  if (!device || !view || !view->texture) return NYBLER_ERROR_INVALID_ARGUMENT;

  if (nybler_dispatch_is_vulkan(device->backend)) {
    return nybler_vulkan_create_texture_view(device, view);
  }
  if (device->backend == NYBLER_BACKEND_METAL) {
    return nybler_metal_create_texture_view(device, view);
  }
  /* Mesa GL and the software fallback bind whole textures only. */
  return NYBLER_ERROR_UNSUPPORTED;
}

void nybler_backend_destroy_texture_view(NyblerTextureView *view) {
  if (!view || !view->device) return;

  if (nybler_dispatch_is_vulkan(view->device->backend)) {
    nybler_vulkan_destroy_texture_view(view);
  } else if (view->device->backend == NYBLER_BACKEND_METAL) {
    nybler_metal_destroy_texture_view(view);
  }
  view->backend = NULL;
}

NyblerResult nybler_backend_generate_mipmaps(NyblerTexture *texture) {
  NyblerBackend backend;

  if (!texture || !texture->device) return NYBLER_ERROR_INVALID_ARGUMENT;
  backend = texture->device->backend;
  if (nybler_dispatch_is_vulkan(backend)) {
    return nybler_vulkan_generate_mipmaps(texture);
  }
  if (backend == NYBLER_BACKEND_METAL) {
    return nybler_metal_generate_mipmaps(texture);
  }
  return NYBLER_ERROR_UNSUPPORTED;
}

uint32_t nybler_backend_get_capabilities(const NyblerDevice *device) {
  NyblerBackend backend;
  uint32_t capabilities;

  if (!device) return 0;
  backend = device->backend;
  if (device->surface) backend = device->surface->backend;

  switch (backend) {
  case NYBLER_BACKEND_VULKAN:
  case NYBLER_BACKEND_MESA_VULKAN:
    capabilities = NYBLER_CAPABILITY_TEXTURE_VIEWS |
                   NYBLER_CAPABILITY_MIPMAP_GENERATION |
                   NYBLER_CAPABILITY_MSAA |
                   NYBLER_CAPABILITY_DEPTH_STENCIL |
                   NYBLER_CAPABILITY_TEXTURE_ARRAYS |
                   NYBLER_CAPABILITY_COMPARISON_SAMPLERS |
                   NYBLER_CAPABILITY_PIPELINE_CACHE |
                   NYBLER_CAPABILITY_DESCRIPTOR_POOLING |
                   NYBLER_CAPABILITY_PRESENT_MODE_SELECTION;
    if (nybler_vulkan_supports_timestamp_queries(device)) {
      capabilities |= NYBLER_CAPABILITY_TIMESTAMP_QUERIES;
    }
    return capabilities;
  case NYBLER_BACKEND_METAL:
    /* Metal has views, mipmaps, arrays and comparison samplers today. The
     * advanced render-pass/pool APIs are Vulkan-only until the Metal encoder
     * grows matching EX state; capability queries report that honestly. */
    return NYBLER_CAPABILITY_TEXTURE_VIEWS |
           NYBLER_CAPABILITY_MIPMAP_GENERATION |
           NYBLER_CAPABILITY_TEXTURE_ARRAYS |
           NYBLER_CAPABILITY_COMPARISON_SAMPLERS;
  default:
    return 0;
  }
}

int nybler_backend_supports_render_pass_ex(const NyblerDevice *device) {
  NyblerBackend backend;

  if (!device) return 0;
  backend = device->backend;
  if (device->surface) backend = device->surface->backend;
  return nybler_dispatch_is_vulkan(backend) ? 1 : 0;
}

NyblerResult nybler_backend_create_sampler(
  NyblerDevice *device,
  NyblerSampler *sampler
) {
  if (!device || !sampler) return NYBLER_ERROR_INVALID_ARGUMENT;

  if (sampler->descriptor.compare != NYBLER_COMPARE_FUNCTION_NONE &&
      !(nybler_backend_get_capabilities(device) &
        NYBLER_CAPABILITY_COMPARISON_SAMPLERS)) {
    return NYBLER_ERROR_UNSUPPORTED;
  }

  if (nybler_dispatch_is_vulkan(device->backend)) {
    return nybler_vulkan_create_sampler(device, sampler);
  }
  if (device->backend == NYBLER_BACKEND_METAL) {
    return nybler_metal_create_sampler(device, sampler);
  }
  return NYBLER_OK;
}

void nybler_backend_destroy_sampler(NyblerSampler *sampler) {
  if (!sampler || !sampler->device) return;

  if (nybler_dispatch_is_vulkan(sampler->device->backend)) {
    nybler_vulkan_destroy_sampler(sampler);
  } else if (sampler->device->backend == NYBLER_BACKEND_METAL) {
    nybler_metal_destroy_sampler(sampler);
  }
  sampler->backend = NULL;
}

NyblerResult nybler_backend_create_bind_group_layout(
  NyblerDevice *device,
  NyblerBindGroupLayout *layout
) {
  if (!device || !layout) return NYBLER_ERROR_INVALID_ARGUMENT;

  if (nybler_dispatch_is_vulkan(device->backend)) {
    return nybler_vulkan_create_bind_group_layout(device, layout);
  }
  if (device->backend == NYBLER_BACKEND_METAL) {
    return nybler_metal_create_bind_group_layout(device, layout);
  }
  return NYBLER_OK;
}

void nybler_backend_destroy_bind_group_layout(NyblerBindGroupLayout *layout) {
  if (!layout || !layout->device) return;

  if (nybler_dispatch_is_vulkan(layout->device->backend)) {
    nybler_vulkan_destroy_bind_group_layout(layout);
  } else if (layout->device->backend == NYBLER_BACKEND_METAL) {
    nybler_metal_destroy_bind_group_layout(layout);
  }
  layout->backend = NULL;
}

NyblerResult nybler_backend_create_bind_group(
  NyblerDevice *device,
  NyblerBindGroup *group
) {
  if (!device || !group) return NYBLER_ERROR_INVALID_ARGUMENT;

  if (nybler_dispatch_is_vulkan(device->backend)) {
    return nybler_vulkan_create_bind_group(device, group);
  }
  if (device->backend == NYBLER_BACKEND_METAL) {
    return nybler_metal_create_bind_group(device, group);
  }
  return NYBLER_OK;
}

void nybler_backend_destroy_bind_group(NyblerBindGroup *group) {
  if (!group || !group->device) return;

  if (nybler_dispatch_is_vulkan(group->device->backend)) {
    nybler_vulkan_destroy_bind_group(group);
  } else if (group->device->backend == NYBLER_BACKEND_METAL) {
    nybler_metal_destroy_bind_group(group);
  }
  group->backend = NULL;
}

NyblerResult nybler_backend_create_pooled_bind_group(
  NyblerDevice *device,
  NyblerBindGroup *group,
  NyblerDescriptorPool *pool
) {
  if (!device || !group || !pool) return NYBLER_ERROR_INVALID_ARGUMENT;

  if (nybler_dispatch_is_vulkan(device->backend)) {
    return nybler_vulkan_create_pooled_bind_group(device, group, pool);
  }
  return NYBLER_ERROR_UNSUPPORTED;
}

NyblerResult nybler_backend_create_pipeline_cache(
  NyblerDevice *device,
  NyblerPipelineCache *cache
) {
  if (!device || !cache) return NYBLER_ERROR_INVALID_ARGUMENT;

  if (nybler_dispatch_is_vulkan(device->backend)) {
    return nybler_vulkan_create_pipeline_cache(device, cache);
  }
  return NYBLER_ERROR_UNSUPPORTED;
}

NyblerResult nybler_backend_get_pipeline_cache_data(
  const NyblerPipelineCache *cache,
  uint8_t **out_data,
  size_t *out_size
) {
  if (!cache || !cache->device || !out_data || !out_size) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  if (nybler_dispatch_is_vulkan(cache->device->backend)) {
    return nybler_vulkan_get_pipeline_cache_data(cache, out_data, out_size);
  }
  return NYBLER_ERROR_UNSUPPORTED;
}

void nybler_backend_destroy_pipeline_cache(NyblerPipelineCache *cache) {
  if (!cache || !cache->device) return;

  if (nybler_dispatch_is_vulkan(cache->device->backend)) {
    nybler_vulkan_destroy_pipeline_cache(cache);
  }
  cache->backend = NULL;
}

NyblerResult nybler_backend_create_descriptor_pool(
  NyblerDevice *device,
  NyblerDescriptorPool *pool
) {
  if (!device || !pool) return NYBLER_ERROR_INVALID_ARGUMENT;

  if (nybler_dispatch_is_vulkan(device->backend)) {
    return nybler_vulkan_create_descriptor_pool(device, pool);
  }
  return NYBLER_ERROR_UNSUPPORTED;
}

void nybler_backend_destroy_descriptor_pool(NyblerDescriptorPool *pool) {
  if (!pool || !pool->device) return;

  if (nybler_dispatch_is_vulkan(pool->device->backend)) {
    nybler_vulkan_destroy_descriptor_pool(pool);
  }
  pool->backend = NULL;
}

/* Generate GLSL ES 300 for Mesa from the pipeline's exact WGSL modules and
 * layout. Vulkan consumes the validated SPIR-V already stored in the modules;
 * Metal generates MSL in its own backend. */
static NyblerResult nybler_dispatch_pipeline_glsl(NyblerRenderPipeline *pipeline) {
  NyblerGlslBinding *bindings = NULL;
  size_t binding_count = 0;
  uint8_t *code = NULL;
  size_t code_size = 0;
  char *error = NULL;
  NyblerResult result;
  size_t i;

  if (!pipeline->vertex_module->source || !pipeline->fragment_module->source) {
    return NYBLER_ERROR_UNSUPPORTED;
  }
  if (pipeline->layout) {
    binding_count = pipeline->layout->entry_count;
    if (binding_count) {
      bindings = (NyblerGlslBinding *)calloc(binding_count, sizeof(*bindings));
      if (!bindings) return NYBLER_ERROR_OUT_OF_MEMORY;
      for (i = 0; i < binding_count; ++i) {
        bindings[i].group = 0;
        bindings[i].binding = pipeline->layout->entries[i].binding;
        bindings[i].glsl_binding = pipeline->layout->entries[i].binding;
        bindings[i].type = pipeline->layout->entries[i].binding_type;
      }
    }
  }

  result = nybler_tint_translate_glsl(
    pipeline->vertex_module->source,
    pipeline->vertex_module->source_size,
    pipeline->vertex_entry_point,
    NYBLER_GLSL_STAGE_VERTEX,
    bindings,
    binding_count,
    &code,
    &code_size,
    &error
  );
  nybler_string_release(error);
  error = NULL;
  if (result != NYBLER_OK) goto fail;
  pipeline->vertex_glsl = (char *)code;
  pipeline->vertex_glsl_size = code_size;
  code = NULL;

  result = nybler_tint_translate_glsl(
    pipeline->fragment_module->source,
    pipeline->fragment_module->source_size,
    pipeline->fragment_entry_point,
    NYBLER_GLSL_STAGE_FRAGMENT,
    bindings,
    binding_count,
    &code,
    &code_size,
    &error
  );
  nybler_string_release(error);
  if (result != NYBLER_OK) goto fail;
  pipeline->fragment_glsl = (char *)code;
  pipeline->fragment_glsl_size = code_size;
  code = NULL;

  free(bindings);
  return NYBLER_OK;

fail:
  nybler_shader_code_release(code);
  free(bindings);
  return result;
}

NyblerResult nybler_backend_create_pipeline(
  NyblerDevice *device,
  NyblerRenderPipeline *pipeline
) {
  NyblerResult result;

  if (!device || !pipeline) return NYBLER_ERROR_INVALID_ARGUMENT;

  if (nybler_dispatch_is_vulkan(device->backend)) {
    return nybler_vulkan_create_pipeline(device, pipeline);
  }
  if (device->backend == NYBLER_BACKEND_METAL) {
    return nybler_metal_create_pipeline(device, pipeline);
  }
  if (device->backend == NYBLER_BACKEND_MESA_GL) {
    result = nybler_dispatch_pipeline_glsl(pipeline);
    if (result != NYBLER_OK) return result;
    return nybler_mesa_create_pipeline(
      (NyblerMesaContext *)device->backend_context, pipeline);
  }
  return NYBLER_OK;
}

void nybler_backend_destroy_pipeline(NyblerRenderPipeline *pipeline) {
  if (!pipeline || !pipeline->device) return;

  if (nybler_dispatch_is_vulkan(pipeline->device->backend)) {
    nybler_vulkan_destroy_pipeline(pipeline);
  } else if (pipeline->device->backend == NYBLER_BACKEND_METAL) {
    nybler_metal_destroy_pipeline(pipeline);
  } else if (pipeline->device->backend == NYBLER_BACKEND_MESA_GL) {
    nybler_mesa_destroy_pipeline(pipeline);
  }
  pipeline->backend = NULL;
}

NyblerResult nybler_backend_create_compute_pipeline(
  NyblerDevice *device,
  NyblerComputePipeline *pipeline
) {
  if (!device || !pipeline) return NYBLER_ERROR_INVALID_ARGUMENT;

  /* GLES 3.0 has no compute stage and the software path has no WGSL
   * interpreter. Rejecting here is the normal capability behavior. */
  if (nybler_dispatch_is_vulkan(device->backend)) {
    return nybler_vulkan_create_compute_pipeline(device, pipeline);
  }
  if (device->backend == NYBLER_BACKEND_METAL) {
    return nybler_metal_create_compute_pipeline(device, pipeline);
  }
  return NYBLER_ERROR_UNSUPPORTED;
}

void nybler_backend_destroy_compute_pipeline(NyblerComputePipeline *pipeline) {
  if (!pipeline || !pipeline->device) return;

  if (nybler_dispatch_is_vulkan(pipeline->device->backend)) {
    nybler_vulkan_destroy_compute_pipeline(pipeline);
  } else if (pipeline->device->backend == NYBLER_BACKEND_METAL) {
    nybler_metal_destroy_compute_pipeline(pipeline);
  }
  pipeline->backend = NULL;
}

static NyblerResult nybler_software_copy_buffer_to_buffer(
  const NyblerCommand *command
) {
  const NyblerBuffer *source = command->data.copy_buffer_to_buffer.source;
  const NyblerBuffer *destination =
    command->data.copy_buffer_to_buffer.destination;

  if (!source || !destination || !source->data || !destination->data) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  memmove(destination->data + command->data.copy_buffer_to_buffer.destination_offset,
          source->data + command->data.copy_buffer_to_buffer.source_offset,
          (size_t)command->data.copy_buffer_to_buffer.size);
  return NYBLER_OK;
}

static void nybler_software_clear_texture(
  NyblerTexture *texture,
  const NyblerColor *color
) {
  NyblerSoftwareTexture *state = (NyblerSoftwareTexture *)texture->backend;
  uint8_t red = (uint8_t)(color->r * 255.0f + 0.5f);
  uint8_t green = (uint8_t)(color->g * 255.0f + 0.5f);
  uint8_t blue = (uint8_t)(color->b * 255.0f + 0.5f);
  uint8_t alpha = (uint8_t)(color->a * 255.0f + 0.5f);
  size_t i;

  if (!state || state->bytes_per_pixel != 4) return;
  for (i = 0; i < state->width * state->height; ++i) {
    uint8_t *pixel = state->pixels + i * 4;
    pixel[0] = red;
    pixel[1] = green;
    pixel[2] = blue;
    pixel[3] = alpha;
  }
}

static NyblerResult nybler_software_copy_texture_to_buffer(
  const NyblerCommand *command
) {
  const NyblerImageCopyTexture *source = &command->data.copy_texture_to_buffer.source;
  const NyblerImageCopyBuffer *destination =
    &command->data.copy_texture_to_buffer.destination;
  const NyblerExtent3D *size = &command->data.copy_texture_to_buffer.size;
  NyblerSoftwareTexture *state;
  uint64_t destination_offset;
  uint32_t row;

  if (!source->texture || !destination->buffer) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  state = (NyblerSoftwareTexture *)source->texture->backend;
  if (!state || !destination->buffer->data ||
      state->bytes_per_pixel * size->width > destination->bytes_per_row) {
    return NYBLER_ERROR_UNSUPPORTED;
  }
  if (source->origin.x + size->width > state->width ||
      source->origin.y + size->height > state->height ||
      destination->offset > destination->buffer->size) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  destination_offset = destination->offset;
  for (row = 0; row < size->height; ++row) {
    const uint8_t *src = state->pixels +
      ((size_t)(source->origin.y + row) * state->width + source->origin.x) *
        state->bytes_per_pixel;
    if (destination_offset + destination->bytes_per_row >
        destination->buffer->size) {
      return NYBLER_ERROR_INVALID_ARGUMENT;
    }
    memcpy(destination->buffer->data + destination_offset, src,
           (size_t)size->width * state->bytes_per_pixel);
    destination_offset += destination->bytes_per_row;
  }
  return NYBLER_OK;
}

static NyblerResult nybler_software_execute(
  size_t command_count,
  NyblerCommandBuffer *const *command_buffers
) {
  size_t i;
  size_t j;

  if (!command_buffers) return NYBLER_ERROR_INVALID_ARGUMENT;
  for (i = 0; i < command_count; ++i) {
    NyblerCommandBuffer *commands = command_buffers[i];
    if (!commands) continue;
    for (j = 0; j < commands->command_count; ++j) {
      const NyblerCommand *command = &commands->commands[j];
      NyblerResult result = NYBLER_OK;

      switch (command->kind) {
        case NYBLER_COMMAND_BEGIN_RENDER_PASS: {
          size_t attachment;
          for (attachment = 0;
               attachment < command->data.render_pass.attachment_count;
               ++attachment) {
            const NyblerRenderPassColorAttachment *view =
              &command->data.render_pass.attachments[attachment];
            if (view->load_op == NYBLER_LOAD_OP_CLEAR && view->texture) {
              nybler_software_clear_texture(view->texture, &view->clear_value);
            }
          }
          break;
        }
        case NYBLER_COMMAND_COPY_TEXTURE_TO_BUFFER:
          result = nybler_software_copy_texture_to_buffer(command);
          break;
        case NYBLER_COMMAND_COPY_BUFFER_TO_BUFFER:
          result = nybler_software_copy_buffer_to_buffer(command);
          break;
        case NYBLER_COMMAND_BEGIN_COMPUTE_PASS:
        case NYBLER_COMMAND_END_COMPUTE_PASS:
        case NYBLER_COMMAND_SET_COMPUTE_PIPELINE:
        case NYBLER_COMMAND_SET_COMPUTE_BIND_GROUP:
        case NYBLER_COMMAND_DISPATCH:
        case NYBLER_COMMAND_GENERATE_MIPMAPS:
        case NYBLER_COMMAND_WRITE_TIMESTAMP:
        case NYBLER_COMMAND_RESOLVE_QUERY_SET:
          result = NYBLER_ERROR_UNSUPPORTED;
          break;
        default:
          break;
      }
      if (result != NYBLER_OK) return result;
    }
  }
  return NYBLER_OK;
}

NyblerResult nybler_backend_execute(
  NyblerDevice *device,
  size_t command_count,
  NyblerCommandBuffer *const *command_buffers
) {
  if (!device) return NYBLER_ERROR_INVALID_ARGUMENT;

  if (nybler_dispatch_is_vulkan(device->backend)) {
    return nybler_vulkan_execute(device, command_count, command_buffers);
  }
  if (device->backend == NYBLER_BACKEND_METAL) {
    return nybler_metal_execute(device, command_count, command_buffers);
  }
  if (device->backend == NYBLER_BACKEND_MESA_GL) {
    return nybler_mesa_execute(
      (NyblerMesaContext *)device->backend_context,
      command_count,
      command_buffers);
  }
  return nybler_software_execute(command_count, command_buffers);
}

static NyblerResult nybler_dispatch_surface_texture(
  NyblerSurface *surface,
  NyblerTextureFormat format,
  NyblerTexture **out_texture
) {
  NyblerTexture *texture;

  *out_texture = NULL;
  texture = (NyblerTexture *)calloc(1, sizeof(*texture));
  if (!texture) return NYBLER_ERROR_OUT_OF_MEMORY;
  texture->device = surface->device;
  texture->descriptor.format = format;
  texture->descriptor.size.width = surface->width;
  texture->descriptor.size.height = surface->height;
  texture->descriptor.size.depth_or_array_layers = 1;
  texture->descriptor.mip_level_count = 1;
  texture->descriptor.sample_count = 1;
  texture->descriptor.usage =
    NYBLER_TEXTURE_USAGE_RENDER_ATTACHMENT | NYBLER_TEXTURE_USAGE_COPY_SRC;
  *out_texture = texture;
  return NYBLER_OK;
}

NyblerResult nybler_backend_surface_current_texture(
  NyblerSurface *surface,
  NyblerTexture **out_texture
) {
  NyblerResult result;

  if (!surface || !out_texture) return NYBLER_ERROR_INVALID_ARGUMENT;
  *out_texture = NULL;

  if (nybler_dispatch_is_vulkan(surface->backend)) {
    result = nybler_dispatch_surface_texture(
      surface, NYBLER_TEXTURE_FORMAT_BGRA8_UNORM, out_texture);
    if (result != NYBLER_OK) return result;
    result = nybler_vulkan_surface_current_texture(surface, out_texture);
    if (result == NYBLER_OK) return NYBLER_OK;
    nybler_texture_release(*out_texture);
    *out_texture = NULL;
    return result;
  }
  if (surface->backend == NYBLER_BACKEND_METAL) {
    result = nybler_dispatch_surface_texture(
      surface, NYBLER_TEXTURE_FORMAT_BGRA8_UNORM, out_texture);
    if (result != NYBLER_OK) return result;
    result = nybler_metal_surface_current_texture(surface, out_texture);
    if (result == NYBLER_OK) return NYBLER_OK;
    nybler_texture_release(*out_texture);
    *out_texture = NULL;
    return result;
  }
  if (surface->backend == NYBLER_BACKEND_MESA_GL) {
    result = nybler_dispatch_surface_texture(
      surface, NYBLER_TEXTURE_FORMAT_RGBA8_UNORM, out_texture);
    if (result != NYBLER_OK) return result;
    result = nybler_mesa_create_surface_texture(
      (NyblerMesaContext *)surface->device->backend_context, *out_texture);
    if (result == NYBLER_OK) return NYBLER_OK;
    nybler_texture_release(*out_texture);
    *out_texture = NULL;
    return result;
  }

  result = nybler_dispatch_surface_texture(
    surface, NYBLER_TEXTURE_FORMAT_RGBA8_UNORM, out_texture);
  if (result != NYBLER_OK) return result;
  result = nybler_backend_create_texture(surface->device, *out_texture);
  if (result == NYBLER_OK) return NYBLER_OK;
  nybler_texture_release(*out_texture);
  *out_texture = NULL;
  return result;
}

NyblerResult nybler_backend_surface_present(NyblerSurface *surface) {
  if (!surface) return NYBLER_ERROR_INVALID_ARGUMENT;

  if (nybler_dispatch_is_vulkan(surface->backend)) {
    return nybler_vulkan_surface_present(surface);
  }
  if (surface->backend == NYBLER_BACKEND_METAL) {
    return nybler_metal_surface_present(surface);
  }
  if (surface->backend == NYBLER_BACKEND_MESA_GL) {
    return nybler_mesa_present(
      (NyblerMesaContext *)surface->device->backend_context);
  }
  return NYBLER_OK;
}

NyblerResult nybler_backend_surface_resize(
  NyblerSurface *surface,
  uint32_t width,
  uint32_t height
) {
  if (!surface || width == 0 || height == 0) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }

  if (nybler_dispatch_is_vulkan(surface->backend)) {
    return nybler_vulkan_surface_resize(surface, width, height);
  }
  if (surface->backend == NYBLER_BACKEND_METAL) {
    return nybler_metal_surface_resize(surface, width, height);
  }
  surface->width = width;
  surface->height = height;
  return NYBLER_OK;
}

uint32_t nybler_backend_surface_supported_present_modes(
  const NyblerSurface *surface
) {
  if (!surface) return NYBLER_PRESENT_MODE_FIFO;
  if (nybler_dispatch_is_vulkan(surface->backend)) {
    return nybler_vulkan_surface_supported_present_modes(surface);
  }
  /* Mesa EGL, Metal, software, and NULL surfaces use the FIFO default. */
  return NYBLER_PRESENT_MODE_FIFO;
}

NyblerPresentMode nybler_backend_surface_get_present_mode(
  const NyblerSurface *surface
) {
  if (!surface) return NYBLER_PRESENT_MODE_FIFO;
  if (nybler_dispatch_is_vulkan(surface->backend)) {
    return nybler_vulkan_surface_get_present_mode(surface);
  }
  return surface->present_mode;
}

NyblerResult nybler_backend_surface_set_present_mode(
  NyblerSurface *surface,
  NyblerPresentMode mode
) {
  if (!surface) return NYBLER_ERROR_INVALID_ARGUMENT;
  if (nybler_dispatch_is_vulkan(surface->backend)) {
    return nybler_vulkan_surface_set_present_mode(surface, mode);
  }
  /* Other backends present on the display cadence only. */
  if (mode == NYBLER_PRESENT_MODE_FIFO) {
    surface->present_mode = mode;
    return NYBLER_OK;
  }
  return NYBLER_ERROR_UNSUPPORTED;
}

int nybler_backend_vulkan_available(void) {
  return nybler_vulkan_available();
}

int nybler_backend_metal_available(void) {
  return nybler_metal_available();
}

int nybler_backend_glfw_available(void) {
  return nybler_glfw_available();
}
