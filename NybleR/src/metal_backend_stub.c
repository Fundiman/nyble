#include "metal_backend.h"

/* Non-Apple builds still reference the Metal dispatch symbols. Capability
 * detection reports unavailable before any of these are called. */

NyblerResult nybler_metal_init(
  NyblerDevice *device,
  NyblerSurface *surface,
  NyblerMetalContext **out_context
) {
  (void)device;
  (void)surface;
  (void)out_context;
  return NYBLER_ERROR_BACKEND_UNAVAILABLE;
}

void nybler_metal_destroy(NyblerDevice *device) {
  (void)device;
}

int nybler_metal_available(void) {
  return 0;
}

NyblerResult nybler_metal_create_buffer(
  NyblerDevice *device,
  NyblerBuffer *buffer
) {
  (void)device;
  (void)buffer;
  return NYBLER_ERROR_BACKEND_UNAVAILABLE;
}

void nybler_metal_destroy_buffer(NyblerBuffer *buffer) {
  (void)buffer;
}

NyblerResult nybler_metal_write_buffer(
  NyblerBuffer *buffer,
  uint64_t offset,
  const void *data,
  size_t size
) {
  (void)buffer;
  (void)offset;
  (void)data;
  (void)size;
  return NYBLER_ERROR_BACKEND_UNAVAILABLE;
}

NyblerResult nybler_metal_create_texture(
  NyblerDevice *device,
  NyblerTexture *texture
) {
  (void)device;
  (void)texture;
  return NYBLER_ERROR_BACKEND_UNAVAILABLE;
}

void nybler_metal_destroy_texture(NyblerTexture *texture) {
  (void)texture;
}

NyblerResult nybler_metal_create_texture_view(
  NyblerDevice *device,
  NyblerTextureView *view
) {
  (void)device;
  (void)view;
  return NYBLER_ERROR_BACKEND_UNAVAILABLE;
}

void nybler_metal_destroy_texture_view(NyblerTextureView *view) {
  (void)view;
}

NyblerResult nybler_metal_generate_mipmaps(NyblerTexture *texture) {
  (void)texture;
  return NYBLER_ERROR_BACKEND_UNAVAILABLE;
}

NyblerResult nybler_metal_create_sampler(
  NyblerDevice *device,
  NyblerSampler *sampler
) {
  (void)device;
  (void)sampler;
  return NYBLER_ERROR_BACKEND_UNAVAILABLE;
}

void nybler_metal_destroy_sampler(NyblerSampler *sampler) {
  (void)sampler;
}

NyblerResult nybler_metal_create_bind_group_layout(
  NyblerDevice *device,
  NyblerBindGroupLayout *layout
) {
  (void)device;
  (void)layout;
  return NYBLER_ERROR_BACKEND_UNAVAILABLE;
}

void nybler_metal_destroy_bind_group_layout(NyblerBindGroupLayout *layout) {
  (void)layout;
}

NyblerResult nybler_metal_create_bind_group(
  NyblerDevice *device,
  NyblerBindGroup *group
) {
  (void)device;
  (void)group;
  return NYBLER_ERROR_BACKEND_UNAVAILABLE;
}

void nybler_metal_destroy_bind_group(NyblerBindGroup *group) {
  (void)group;
}

NyblerResult nybler_metal_create_pipeline(
  NyblerDevice *device,
  NyblerRenderPipeline *pipeline
) {
  (void)device;
  (void)pipeline;
  return NYBLER_ERROR_BACKEND_UNAVAILABLE;
}

void nybler_metal_destroy_pipeline(NyblerRenderPipeline *pipeline) {
  (void)pipeline;
}

NyblerResult nybler_metal_create_compute_pipeline(
  NyblerDevice *device,
  NyblerComputePipeline *pipeline
) {
  (void)device;
  (void)pipeline;
  return NYBLER_ERROR_BACKEND_UNAVAILABLE;
}

void nybler_metal_destroy_compute_pipeline(NyblerComputePipeline *pipeline) {
  (void)pipeline;
}

NyblerResult nybler_metal_execute(
  NyblerDevice *device,
  size_t command_count,
  NyblerCommandBuffer *const *command_buffers
) {
  (void)device;
  (void)command_count;
  (void)command_buffers;
  return NYBLER_ERROR_BACKEND_UNAVAILABLE;
}

NyblerResult nybler_metal_surface_current_texture(
  NyblerSurface *surface,
  NyblerTexture **out_texture
) {
  (void)surface;
  (void)out_texture;
  return NYBLER_ERROR_BACKEND_UNAVAILABLE;
}

NyblerResult nybler_metal_surface_present(NyblerSurface *surface) {
  (void)surface;
  return NYBLER_ERROR_BACKEND_UNAVAILABLE;
}

NyblerResult nybler_metal_surface_resize(
  NyblerSurface *surface,
  uint32_t width,
  uint32_t height
) {
  (void)surface;
  (void)width;
  (void)height;
  return NYBLER_ERROR_BACKEND_UNAVAILABLE;
}
