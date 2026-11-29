#ifndef NYBLER_METAL_BACKEND_H_
#define NYBLER_METAL_BACKEND_H_

#include "internal.h"

typedef struct NyblerMetalContext NyblerMetalContext;

#ifdef __cplusplus
extern "C" {
#endif

NyblerResult nybler_metal_init(NyblerDevice *device, NyblerSurface *surface, NyblerMetalContext **out_context);
void nybler_metal_destroy(NyblerDevice *device);
int nybler_metal_available(void);

NyblerResult nybler_metal_create_buffer(NyblerDevice *device, NyblerBuffer *buffer);
void nybler_metal_destroy_buffer(NyblerBuffer *buffer);
NyblerResult nybler_metal_write_buffer(NyblerBuffer *buffer, uint64_t offset, const void *data, size_t size);

NyblerResult nybler_metal_create_texture(NyblerDevice *device, NyblerTexture *texture);
void nybler_metal_destroy_texture(NyblerTexture *texture);

NyblerResult nybler_metal_create_texture_view(
  NyblerDevice *device,
  NyblerTextureView *view
);
void nybler_metal_destroy_texture_view(NyblerTextureView *view);
NyblerResult nybler_metal_generate_mipmaps(NyblerTexture *texture);

NyblerResult nybler_metal_create_sampler(NyblerDevice *device, NyblerSampler *sampler);
void nybler_metal_destroy_sampler(NyblerSampler *sampler);

NyblerResult nybler_metal_create_bind_group_layout(NyblerDevice *device, NyblerBindGroupLayout *layout);
void nybler_metal_destroy_bind_group_layout(NyblerBindGroupLayout *layout);

NyblerResult nybler_metal_create_bind_group(NyblerDevice *device, NyblerBindGroup *group);
void nybler_metal_destroy_bind_group(NyblerBindGroup *group);

NyblerResult nybler_metal_create_pipeline(NyblerDevice *device, NyblerRenderPipeline *pipeline);
void nybler_metal_destroy_pipeline(NyblerRenderPipeline *pipeline);

NyblerResult nybler_metal_create_compute_pipeline(
  NyblerDevice *device,
  NyblerComputePipeline *pipeline
);
void nybler_metal_destroy_compute_pipeline(NyblerComputePipeline *pipeline);

NyblerResult nybler_metal_execute(NyblerDevice *device, size_t command_count, NyblerCommandBuffer *const *command_buffers);
NyblerResult nybler_metal_surface_current_texture(NyblerSurface *surface, NyblerTexture **out_texture);
NyblerResult nybler_metal_surface_present(NyblerSurface *surface);
NyblerResult nybler_metal_surface_resize(NyblerSurface *surface, uint32_t width, uint32_t height);

#ifdef __cplusplus
}
#endif
#endif
