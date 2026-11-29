#ifndef NYBLER_VULKAN_BACKEND_H_
#define NYBLER_VULKAN_BACKEND_H_
#include "internal.h"

typedef struct NyblerVulkanContext NyblerVulkanContext;

#ifdef __cplusplus
extern "C" {
#endif

NyblerResult nybler_vulkan_init(NyblerDevice *device, NyblerSurface *surface, NyblerVulkanContext **out_context);
void nybler_vulkan_destroy(NyblerDevice *device);
int nybler_vulkan_available(void);

NyblerResult nybler_vulkan_create_buffer(NyblerDevice *device, NyblerBuffer *buffer);
void nybler_vulkan_destroy_buffer(NyblerBuffer *buffer);
NyblerResult nybler_vulkan_write_buffer(NyblerBuffer *buffer, uint64_t offset, const void *data, size_t size);

int nybler_vulkan_supports_timestamp_queries(const NyblerDevice *device);
NyblerResult nybler_vulkan_get_timestamp_period(
  const NyblerDevice *device,
  double *out_period
);
NyblerResult nybler_vulkan_create_query_set(
  NyblerDevice *device,
  NyblerQuerySet *query_set
);
void nybler_vulkan_destroy_query_set(NyblerQuerySet *query_set);

NyblerResult nybler_vulkan_create_texture(NyblerDevice *device, NyblerTexture *texture);
void nybler_vulkan_destroy_texture(NyblerTexture *texture);

NyblerResult nybler_vulkan_create_texture_view(
  NyblerDevice *device,
  NyblerTextureView *view
);
void nybler_vulkan_destroy_texture_view(NyblerTextureView *view);
NyblerResult nybler_vulkan_generate_mipmaps(NyblerTexture *texture);

NyblerResult nybler_vulkan_create_sampler(NyblerDevice *device, NyblerSampler *sampler);
void nybler_vulkan_destroy_sampler(NyblerSampler *sampler);

NyblerResult nybler_vulkan_create_bind_group_layout(NyblerDevice *device, NyblerBindGroupLayout *layout);
void nybler_vulkan_destroy_bind_group_layout(NyblerBindGroupLayout *layout);

NyblerResult nybler_vulkan_create_bind_group(NyblerDevice *device, NyblerBindGroup *group);
NyblerResult nybler_vulkan_create_pooled_bind_group(
  NyblerDevice *device,
  NyblerBindGroup *group,
  NyblerDescriptorPool *pool
);
void nybler_vulkan_destroy_bind_group(NyblerBindGroup *group);

NyblerResult nybler_vulkan_create_pipeline_cache(
  NyblerDevice *device,
  NyblerPipelineCache *cache
);
NyblerResult nybler_vulkan_get_pipeline_cache_data(
  const NyblerPipelineCache *cache,
  uint8_t **out_data,
  size_t *out_size
);
void nybler_vulkan_destroy_pipeline_cache(NyblerPipelineCache *cache);

NyblerResult nybler_vulkan_create_descriptor_pool(
  NyblerDevice *device,
  NyblerDescriptorPool *pool
);
void nybler_vulkan_destroy_descriptor_pool(NyblerDescriptorPool *pool);

NyblerResult nybler_vulkan_create_pipeline(NyblerDevice *device, NyblerRenderPipeline *pipeline);
void nybler_vulkan_destroy_pipeline(NyblerRenderPipeline *pipeline);

NyblerResult nybler_vulkan_create_compute_pipeline(
  NyblerDevice *device,
  NyblerComputePipeline *pipeline
);
void nybler_vulkan_destroy_compute_pipeline(NyblerComputePipeline *pipeline);

NyblerResult nybler_vulkan_execute(NyblerDevice *device, size_t command_count, NyblerCommandBuffer *const *command_buffers);
NyblerResult nybler_vulkan_surface_current_texture(NyblerSurface *surface, NyblerTexture **out_texture);
NyblerResult nybler_vulkan_surface_present(NyblerSurface *surface);
NyblerResult nybler_vulkan_surface_resize(NyblerSurface *surface, uint32_t width, uint32_t height);
uint32_t nybler_vulkan_surface_supported_present_modes(const NyblerSurface *surface);
NyblerPresentMode nybler_vulkan_surface_get_present_mode(const NyblerSurface *surface);
NyblerResult nybler_vulkan_surface_set_present_mode(
  NyblerSurface *surface,
  NyblerPresentMode mode
);

#ifdef __cplusplus
}
#endif
#endif
