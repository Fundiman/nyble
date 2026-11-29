#ifndef NYBLER_BACKEND_DISPATCH_H_
#define NYBLER_BACKEND_DISPATCH_H_

#include "internal.h"

/* Private dispatch over the selected renderer backend. Resources call through
 * here instead of depending on Mesa, Vulkan, Metal, or GLFW directly. */

#ifdef __cplusplus
extern "C" {
#endif

NyblerResult nybler_backend_init_offscreen(NyblerDevice *device);
NyblerResult nybler_backend_init_windowed(
  NyblerDevice *device,
  NyblerSurface *surface
);
void nybler_backend_destroy_device(NyblerDevice *device);

NyblerResult nybler_backend_create_buffer(
  NyblerDevice *device,
  NyblerBuffer *buffer
);
NyblerResult nybler_backend_write_buffer(
  NyblerBuffer *buffer,
  uint64_t offset,
  const void *data,
  size_t size
);
void nybler_backend_destroy_buffer(NyblerBuffer *buffer);

NyblerResult nybler_backend_create_texture(
  NyblerDevice *device,
  NyblerTexture *texture
);
void nybler_backend_destroy_texture(NyblerTexture *texture);

NyblerResult nybler_backend_create_texture_view(
  NyblerDevice *device,
  NyblerTextureView *view
);
void nybler_backend_destroy_texture_view(NyblerTextureView *view);

NyblerResult nybler_backend_generate_mipmaps(NyblerTexture *texture);

uint32_t nybler_backend_get_capabilities(const NyblerDevice *device);

NyblerResult nybler_backend_create_sampler(
  NyblerDevice *device,
  NyblerSampler *sampler
);
void nybler_backend_destroy_sampler(NyblerSampler *sampler);

NyblerResult nybler_backend_create_bind_group_layout(
  NyblerDevice *device,
  NyblerBindGroupLayout *layout
);
void nybler_backend_destroy_bind_group_layout(NyblerBindGroupLayout *layout);

NyblerResult nybler_backend_create_bind_group(
  NyblerDevice *device,
  NyblerBindGroup *group
);
void nybler_backend_destroy_bind_group(NyblerBindGroup *group);

NyblerResult nybler_backend_create_pipeline(
  NyblerDevice *device,
  NyblerRenderPipeline *pipeline
);
void nybler_backend_destroy_pipeline(NyblerRenderPipeline *pipeline);

NyblerResult nybler_backend_create_compute_pipeline(
  NyblerDevice *device,
  NyblerComputePipeline *pipeline
);
void nybler_backend_destroy_compute_pipeline(NyblerComputePipeline *pipeline);

NyblerResult nybler_backend_execute(
  NyblerDevice *device,
  size_t command_count,
  NyblerCommandBuffer *const *command_buffers
);

NyblerResult nybler_backend_surface_current_texture(
  NyblerSurface *surface,
  NyblerTexture **out_texture
);
NyblerResult nybler_backend_surface_present(NyblerSurface *surface);
NyblerResult nybler_backend_surface_resize(
  NyblerSurface *surface,
  uint32_t width,
  uint32_t height
);

/* Runtime capability probes used by AUTO selection. */
int nybler_backend_vulkan_available(void);
int nybler_backend_metal_available(void);
int nybler_backend_glfw_available(void);

#ifdef __cplusplus
}
#endif

#endif /* NYBLER_BACKEND_DISPATCH_H_ */
