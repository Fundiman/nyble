#define GLAD_VULKAN_IMPLEMENTATION
#include "vulkan_backend.h"

#include "backend_loader.h"
#include "shader_bridge.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../third_party/glfw/deps/glad/vulkan.h"

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#elif defined(__APPLE__)
#include <dlfcn.h>
#else
#include <dlfcn.h>
#endif

/* GLFW contract provided by another agent. Declared here so vulkan_backend.c
 * can compile independently if glfw_window.h is not present yet. */
extern NyblerResult nybler_glfw_create_vulkan_surface(
  NyblerGlfwWindow *window, void *instance, uint64_t *out_surface);

#ifndef VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME
#define VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME "VK_KHR_portability_enumeration"
#endif
#ifndef VK_INSTANCE_CREATE_ENUMERATE_PORTABILITY_BIT_KHR
#define VK_INSTANCE_CREATE_ENUMERATE_PORTABILITY_BIT_KHR 0x00000001
#endif

typedef struct NyblerVulkanBuffer {
  VkBuffer buffer;
  VkDeviceMemory memory;
  VkDeviceSize size;
  VkBufferUsageFlags usage;
} NyblerVulkanBuffer;

typedef struct NyblerVulkanQuerySet {
  VkQueryPool pool;
} NyblerVulkanQuerySet;

typedef struct NyblerVulkanTexture {
  VkImage image;
  VkDeviceMemory memory;
  VkImageView view;
  VkFormat format;
  VkImageAspectFlags aspect_mask;
  uint32_t width;
  uint32_t height;
  uint32_t mip_level_count;
  uint32_t array_layers;
  uint32_t sample_count;
  int owns_image; /* 0 for swapchain images */
} NyblerVulkanTexture;

typedef struct NyblerVulkanTextureView {
  VkImageView view;
  VkFormat format;
  VkImageAspectFlags aspect_mask;
  uint32_t mip_level_count;
  uint32_t array_layer_count;
} NyblerVulkanTextureView;

typedef struct NyblerVulkanSampler {
  VkSampler sampler;
} NyblerVulkanSampler;

typedef struct NyblerVulkanBindGroupLayout {
  VkDescriptorSetLayout set_layout;
  VkDescriptorPoolSize *pool_sizes;
  uint32_t pool_size_count;
  uint32_t max_sets_hint;
} NyblerVulkanBindGroupLayout;

typedef struct NyblerVulkanBindGroup {
  VkDescriptorPool pool;
  VkDescriptorSet set;
} NyblerVulkanBindGroup;

typedef struct NyblerVulkanPipelineCache {
  VkPipelineCache cache;
} NyblerVulkanPipelineCache;

typedef struct NyblerVulkanDescriptorPool {
  VkDescriptorPool pool;
} NyblerVulkanDescriptorPool;

typedef struct NyblerVulkanPipeline {
  VkPipelineLayout layout;
  VkRenderPass render_pass;
  VkPipeline pipeline;
  VkShaderModule vertex_module;
  VkShaderModule fragment_module;
  VkFormat color_format;
} NyblerVulkanPipeline;

typedef struct NyblerVulkanComputePipeline {
  VkPipelineLayout layout;
  VkPipeline pipeline;
  VkShaderModule module;
} NyblerVulkanComputePipeline;

typedef struct NyblerVulkanSwapchain {
  VkSwapchainKHR swapchain;
  VkImage *images;
  VkImageView *views;
  VkFramebuffer *framebuffers;
  uint32_t image_count;
  VkFormat format;
  VkExtent2D extent;
  uint32_t current_image;
  int image_acquired;
} NyblerVulkanSwapchain;

struct NyblerVulkanContext {
  void *library;
  VkInstance instance;
  VkPhysicalDevice physical_device;
  VkDevice device;
  uint32_t graphics_queue_family;
  uint32_t present_queue_family;
  uint32_t compute_queue_family;
  int compute_supported;
  int timestamp_supported;
  uint32_t timestamp_valid_bits;
  double timestamp_period;
  VkQueue queue;
  VkCommandPool command_pool;
  VkFence fence;
  VkSemaphore image_available;
  VkSemaphore render_finished;
  VkSurfaceKHR surface;
  NyblerVulkanSwapchain swapchain;
  VkPhysicalDeviceMemoryProperties memory_properties;
  int has_swapchain;
  NyblerPresentMode requested_present_mode;
  NyblerPresentMode present_mode;
};

static VkInstance g_loader_instance = VK_NULL_HANDLE;

static GLADapiproc nybler_vk_loader(const char *name) {
  if (!glad_vkGetInstanceProcAddr) return NULL;
  return glad_vkGetInstanceProcAddr(g_loader_instance, name);
}

static void nybler_vk_set_loader_instance(VkInstance instance) {
  g_loader_instance = instance;
}

static NyblerVulkanContext *nybler_vk_context(NyblerDevice *device) {
  if (!device) return NULL;
  return (NyblerVulkanContext *)device->backend_context;
}

static NyblerResult nybler_vk_result(VkResult result) {
  switch (result) {
  case VK_SUCCESS:
  case VK_SUBOPTIMAL_KHR:
    return NYBLER_OK;
  case VK_ERROR_OUT_OF_HOST_MEMORY:
  case VK_ERROR_OUT_OF_DEVICE_MEMORY:
  case VK_ERROR_OUT_OF_POOL_MEMORY:
    return NYBLER_ERROR_OUT_OF_MEMORY;
  case VK_ERROR_FEATURE_NOT_PRESENT:
  case VK_ERROR_FORMAT_NOT_SUPPORTED:
    return NYBLER_ERROR_UNSUPPORTED;
  default:
    return NYBLER_ERROR_BACKEND_UNAVAILABLE;
  }
}

static int nybler_vk_find_memory_type(
  NyblerVulkanContext *context,
  uint32_t type_bits,
  VkMemoryPropertyFlags properties,
  uint32_t *out_type
) {
  uint32_t i;
  for (i = 0; i < context->memory_properties.memoryTypeCount; ++i) {
    if ((type_bits & (1u << i)) &&
        (context->memory_properties.memoryTypes[i].propertyFlags & properties) == properties) {
      *out_type = i;
      return 1;
    }
  }
  return 0;
}

static NyblerResult nybler_vk_create_buffer_object(
  NyblerVulkanContext *context,
  VkDeviceSize size,
  VkBufferUsageFlags usage,
  VkMemoryPropertyFlags properties,
  NyblerVulkanBuffer *out
) {
  VkBufferCreateInfo buffer_info;
  VkMemoryRequirements requirements;
  VkMemoryAllocateInfo alloc_info;
  VkResult vr;

  memset(out, 0, sizeof(*out));
  memset(&buffer_info, 0, sizeof(buffer_info));
  buffer_info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
  buffer_info.size = size ? size : 1;
  buffer_info.usage = usage;
  buffer_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

  vr = vkCreateBuffer(context->device, &buffer_info, NULL, &out->buffer);
  if (vr != VK_SUCCESS) return nybler_vk_result(vr);

  vkGetBufferMemoryRequirements(context->device, out->buffer, &requirements);
  memset(&alloc_info, 0, sizeof(alloc_info));
  alloc_info.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
  alloc_info.allocationSize = requirements.size;
  if (!nybler_vk_find_memory_type(context, requirements.memoryTypeBits, properties, &alloc_info.memoryTypeIndex)) {
    vkDestroyBuffer(context->device, out->buffer, NULL);
    out->buffer = VK_NULL_HANDLE;
    return NYBLER_ERROR_UNSUPPORTED;
  }

  vr = vkAllocateMemory(context->device, &alloc_info, NULL, &out->memory);
  if (vr != VK_SUCCESS) {
    vkDestroyBuffer(context->device, out->buffer, NULL);
    out->buffer = VK_NULL_HANDLE;
    return nybler_vk_result(vr);
  }
  vr = vkBindBufferMemory(context->device, out->buffer, out->memory, 0);
  if (vr != VK_SUCCESS) {
    vkFreeMemory(context->device, out->memory, NULL);
    vkDestroyBuffer(context->device, out->buffer, NULL);
    out->buffer = VK_NULL_HANDLE;
    out->memory = VK_NULL_HANDLE;
    return nybler_vk_result(vr);
  }
  out->size = size;
  out->usage = usage;
  return NYBLER_OK;
}

static void nybler_vk_destroy_buffer_object(NyblerVulkanContext *context, NyblerVulkanBuffer *buffer) {
  if (!context || !buffer) return;
  if (buffer->buffer) vkDestroyBuffer(context->device, buffer->buffer, NULL);
  if (buffer->memory) vkFreeMemory(context->device, buffer->memory, NULL);
  buffer->buffer = VK_NULL_HANDLE;
  buffer->memory = VK_NULL_HANDLE;
  buffer->size = 0;
}

static NyblerResult nybler_vk_begin_single_use(NyblerVulkanContext *context, VkCommandBuffer *out_cmd) {
  VkCommandBufferAllocateInfo alloc_info;
  VkCommandBufferBeginInfo begin_info;
  VkResult vr;

  memset(&alloc_info, 0, sizeof(alloc_info));
  alloc_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
  alloc_info.commandPool = context->command_pool;
  alloc_info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
  alloc_info.commandBufferCount = 1;
  vr = vkAllocateCommandBuffers(context->device, &alloc_info, out_cmd);
  if (vr != VK_SUCCESS) return nybler_vk_result(vr);

  memset(&begin_info, 0, sizeof(begin_info));
  begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
  begin_info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
  vr = vkBeginCommandBuffer(*out_cmd, &begin_info);
  if (vr != VK_SUCCESS) {
    vkFreeCommandBuffers(context->device, context->command_pool, 1, out_cmd);
    *out_cmd = VK_NULL_HANDLE;
    return nybler_vk_result(vr);
  }
  return NYBLER_OK;
}

static NyblerResult nybler_vk_submit_and_wait(NyblerVulkanContext *context, VkCommandBuffer cmd) {
  VkSubmitInfo submit_info;
  VkResult vr;

  vr = vkEndCommandBuffer(cmd);
  if (vr != VK_SUCCESS) {
    vkFreeCommandBuffers(context->device, context->command_pool, 1, &cmd);
    return nybler_vk_result(vr);
  }

  memset(&submit_info, 0, sizeof(submit_info));
  submit_info.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
  submit_info.commandBufferCount = 1;
  submit_info.pCommandBuffers = &cmd;

  vr = vkResetFences(context->device, 1, &context->fence);
  if (vr != VK_SUCCESS) {
    vkFreeCommandBuffers(context->device, context->command_pool, 1, &cmd);
    return nybler_vk_result(vr);
  }
  vr = vkQueueSubmit(context->queue, 1, &submit_info, context->fence);
  if (vr != VK_SUCCESS) {
    vkFreeCommandBuffers(context->device, context->command_pool, 1, &cmd);
    return nybler_vk_result(vr);
  }
  vr = vkWaitForFences(context->device, 1, &context->fence, VK_TRUE, UINT64_MAX);
  vkFreeCommandBuffers(context->device, context->command_pool, 1, &cmd);
  return nybler_vk_result(vr);
}

static NyblerResult nybler_vk_upload_buffer(
  NyblerVulkanContext *context,
  NyblerVulkanBuffer *dst,
  const void *data,
  size_t size,
  VkDeviceSize offset
) {
  NyblerVulkanBuffer staging;
  void *mapped = NULL;
  VkCommandBuffer cmd = VK_NULL_HANDLE;
  VkBufferCopy copy_region;
  NyblerResult result;
  VkResult vr;

  if (!data || size == 0) return NYBLER_OK;
  result = nybler_vk_create_buffer_object(
    context, (VkDeviceSize)size, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
    VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, &staging);
  if (result != NYBLER_OK) return result;

  vr = vkMapMemory(context->device, staging.memory, 0, (VkDeviceSize)size, 0, &mapped);
  if (vr != VK_SUCCESS) {
    nybler_vk_destroy_buffer_object(context, &staging);
    return nybler_vk_result(vr);
  }
  memcpy(mapped, data, size);
  vkUnmapMemory(context->device, staging.memory);

  result = nybler_vk_begin_single_use(context, &cmd);
  if (result != NYBLER_OK) {
    nybler_vk_destroy_buffer_object(context, &staging);
    return result;
  }
  memset(&copy_region, 0, sizeof(copy_region));
  copy_region.srcOffset = 0;
  copy_region.dstOffset = offset;
  copy_region.size = (VkDeviceSize)size;
  vkCmdCopyBuffer(cmd, staging.buffer, dst->buffer, 1, &copy_region);
  result = nybler_vk_submit_and_wait(context, cmd);
  nybler_vk_destroy_buffer_object(context, &staging);
  return result;
}

static NyblerResult nybler_vk_readback_buffer(
  NyblerVulkanContext *context,
  NyblerVulkanBuffer *source,
  VkDeviceSize offset,
  uint8_t *destination,
  size_t size
) {
  NyblerVulkanBuffer staging;
  VkCommandBuffer cmd = VK_NULL_HANDLE;
  VkBufferCopy region;
  void *mapped = NULL;
  NyblerResult result;
  VkResult vr;

  if (!source || !destination || size == 0) return NYBLER_OK;
  result = nybler_vk_create_buffer_object(
    context, (VkDeviceSize)size, VK_BUFFER_USAGE_TRANSFER_DST_BIT,
    VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
    &staging);
  if (result != NYBLER_OK) return result;

  result = nybler_vk_begin_single_use(context, &cmd);
  if (result != NYBLER_OK) {
    nybler_vk_destroy_buffer_object(context, &staging);
    return result;
  }
  memset(&region, 0, sizeof(region));
  region.srcOffset = offset;
  region.dstOffset = 0;
  region.size = (VkDeviceSize)size;
  vkCmdCopyBuffer(cmd, source->buffer, staging.buffer, 1, &region);
  result = nybler_vk_submit_and_wait(context, cmd);
  if (result != NYBLER_OK) {
    nybler_vk_destroy_buffer_object(context, &staging);
    return result;
  }

  vr = vkMapMemory(context->device, staging.memory, 0, (VkDeviceSize)size, 0, &mapped);
  if (vr != VK_SUCCESS) {
    nybler_vk_destroy_buffer_object(context, &staging);
    return nybler_vk_result(vr);
  }
  memcpy(destination, mapped, size);
  vkUnmapMemory(context->device, staging.memory);
  nybler_vk_destroy_buffer_object(context, &staging);
  return NYBLER_OK;
}

static VkFormat nybler_vk_format(NyblerTextureFormat format) {
  switch (format) {
  case NYBLER_TEXTURE_FORMAT_R8_UNORM: return VK_FORMAT_R8_UNORM;
  case NYBLER_TEXTURE_FORMAT_RG8_UNORM: return VK_FORMAT_R8G8_UNORM;
  case NYBLER_TEXTURE_FORMAT_RGBA8_UNORM: return VK_FORMAT_R8G8B8A8_UNORM;
  case NYBLER_TEXTURE_FORMAT_BGRA8_UNORM: return VK_FORMAT_B8G8R8A8_UNORM;
  case NYBLER_TEXTURE_FORMAT_R16_FLOAT: return VK_FORMAT_R16_SFLOAT;
  case NYBLER_TEXTURE_FORMAT_R32_FLOAT: return VK_FORMAT_R32_SFLOAT;
  case NYBLER_TEXTURE_FORMAT_RG32_FLOAT: return VK_FORMAT_R32G32_SFLOAT;
  case NYBLER_TEXTURE_FORMAT_RGBA32_FLOAT: return VK_FORMAT_R32G32B32A32_SFLOAT;
  case NYBLER_TEXTURE_FORMAT_DEPTH24_PLUS: return VK_FORMAT_D24_UNORM_S8_UINT;
  case NYBLER_TEXTURE_FORMAT_DEPTH32_FLOAT: return VK_FORMAT_D32_SFLOAT;
  default: return VK_FORMAT_UNDEFINED;
  }
}

static uint32_t nybler_vk_bytes_per_pixel(VkFormat format) {
  switch (format) {
  case VK_FORMAT_R8_UNORM:
    return 1;
  case VK_FORMAT_R8G8_UNORM:
  case VK_FORMAT_R16_SFLOAT:
    return 2;
  case VK_FORMAT_R8G8B8A8_UNORM:
  case VK_FORMAT_B8G8R8A8_UNORM:
  case VK_FORMAT_R32_SFLOAT:
  case VK_FORMAT_D24_UNORM_S8_UINT:
  case VK_FORMAT_D32_SFLOAT:
    return 4;
  case VK_FORMAT_R32G32_SFLOAT:
    return 8;
  case VK_FORMAT_R32G32B32A32_SFLOAT:
    return 16;
  default:
    return 0;
  }
}

static VkImageAspectFlags nybler_vk_aspect(VkFormat format) {
  if (format == VK_FORMAT_D24_UNORM_S8_UINT ||
      format == VK_FORMAT_D32_SFLOAT) {
    return VK_IMAGE_ASPECT_DEPTH_BIT;
  }
  return VK_IMAGE_ASPECT_COLOR_BIT;
}

static int nybler_vk_format_is_blit_filterable(VkFormat format) {
  switch (format) {
  case VK_FORMAT_R8_UNORM:
  case VK_FORMAT_R8G8_UNORM:
  case VK_FORMAT_R8G8B8A8_UNORM:
  case VK_FORMAT_B8G8R8A8_UNORM:
  case VK_FORMAT_R16_SFLOAT:
    return 1;
  default:
    return 0;
  }
}

static uint32_t nybler_vk_mip_size(uint32_t size, uint32_t level) {
  return size >> level ? size >> level : 1;
}

static VkImageViewType nybler_vk_view_type(
  NyblerTextureViewDimension dimension,
  uint32_t layer_count
) {
  switch (dimension) {
  case NYBLER_TEXTURE_VIEW_DIMENSION_2D_ARRAY:
    return layer_count > 1 ? VK_IMAGE_VIEW_TYPE_2D_ARRAY : VK_IMAGE_VIEW_TYPE_2D;
  case NYBLER_TEXTURE_VIEW_DIMENSION_DEPTH_2D_ARRAY:
    return layer_count > 1 ? VK_IMAGE_VIEW_TYPE_2D_ARRAY : VK_IMAGE_VIEW_TYPE_2D;
  case NYBLER_TEXTURE_VIEW_DIMENSION_DEPTH_2D:
  case NYBLER_TEXTURE_VIEW_DIMENSION_2D:
  default:
    return VK_IMAGE_VIEW_TYPE_2D;
  }
}

static VkFilter nybler_vk_filter(NyblerFilterMode mode) {
  return mode == NYBLER_FILTER_MODE_LINEAR ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
}

static VkSamplerAddressMode nybler_vk_address_mode(NyblerAddressMode mode) {
  switch (mode) {
  case NYBLER_ADDRESS_MODE_REPEAT: return VK_SAMPLER_ADDRESS_MODE_REPEAT;
  case NYBLER_ADDRESS_MODE_MIRROR_REPEAT: return VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT;
  case NYBLER_ADDRESS_MODE_CLAMP_TO_EDGE:
  default: return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
  }
}

static VkCompareOp nybler_vk_compare(NyblerCompareFunction fn) {
  switch (fn) {
  case NYBLER_COMPARE_FUNCTION_NEVER: return VK_COMPARE_OP_NEVER;
  case NYBLER_COMPARE_FUNCTION_LESS: return VK_COMPARE_OP_LESS;
  case NYBLER_COMPARE_FUNCTION_EQUAL: return VK_COMPARE_OP_EQUAL;
  case NYBLER_COMPARE_FUNCTION_LESS_EQUAL: return VK_COMPARE_OP_LESS_OR_EQUAL;
  case NYBLER_COMPARE_FUNCTION_GREATER: return VK_COMPARE_OP_GREATER;
  case NYBLER_COMPARE_FUNCTION_NOT_EQUAL: return VK_COMPARE_OP_NOT_EQUAL;
  case NYBLER_COMPARE_FUNCTION_GREATER_EQUAL: return VK_COMPARE_OP_GREATER_OR_EQUAL;
  case NYBLER_COMPARE_FUNCTION_ALWAYS: return VK_COMPARE_OP_ALWAYS;
  default: return VK_COMPARE_OP_ALWAYS;
  }
}

static VkPrimitiveTopology nybler_vk_topology(NyblerPrimitiveTopology topology) {
  switch (topology) {
  case NYBLER_PRIMITIVE_TOPOLOGY_POINT_LIST: return VK_PRIMITIVE_TOPOLOGY_POINT_LIST;
  case NYBLER_PRIMITIVE_TOPOLOGY_LINE_LIST: return VK_PRIMITIVE_TOPOLOGY_LINE_LIST;
  case NYBLER_PRIMITIVE_TOPOLOGY_LINE_STRIP: return VK_PRIMITIVE_TOPOLOGY_LINE_STRIP;
  case NYBLER_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP: return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP;
  case NYBLER_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST:
  default: return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
  }
}

static VkFormat nybler_vk_vertex_format(NyblerVertexFormat format) {
  switch (format) {
  case NYBLER_VERTEX_FORMAT_FLOAT32: return VK_FORMAT_R32_SFLOAT;
  case NYBLER_VERTEX_FORMAT_FLOAT32X2: return VK_FORMAT_R32G32_SFLOAT;
  case NYBLER_VERTEX_FORMAT_FLOAT32X3: return VK_FORMAT_R32G32B32_SFLOAT;
  case NYBLER_VERTEX_FORMAT_FLOAT32X4: return VK_FORMAT_R32G32B32A32_SFLOAT;
  default: return VK_FORMAT_UNDEFINED;
  }
}

static void nybler_vk_transition_image_range(
  VkCommandBuffer cmd,
  VkImage image,
  VkImageLayout old_layout,
  VkImageLayout new_layout,
  VkImageAspectFlags aspect_mask,
  uint32_t base_mip_level,
  uint32_t level_count,
  uint32_t base_array_layer,
  uint32_t layer_count
) {
  VkImageMemoryBarrier barrier;
  VkPipelineStageFlags src_stage = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
  VkPipelineStageFlags dst_stage = VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT;

  memset(&barrier, 0, sizeof(barrier));
  barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
  barrier.oldLayout = old_layout;
  barrier.newLayout = new_layout;
  barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  barrier.image = image;
  barrier.subresourceRange.aspectMask = aspect_mask;
  barrier.subresourceRange.baseMipLevel = base_mip_level;
  barrier.subresourceRange.levelCount = level_count;
  barrier.subresourceRange.baseArrayLayer = base_array_layer;
  barrier.subresourceRange.layerCount = layer_count;

  if (old_layout == VK_IMAGE_LAYOUT_UNDEFINED && new_layout == VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL) {
    barrier.srcAccessMask = 0;
    barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    src_stage = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
    dst_stage = VK_PIPELINE_STAGE_TRANSFER_BIT;
  } else if (old_layout == VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL && new_layout == VK_IMAGE_LAYOUT_GENERAL) {
    barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    src_stage = VK_PIPELINE_STAGE_TRANSFER_BIT;
    dst_stage = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
  } else if (old_layout == VK_IMAGE_LAYOUT_UNDEFINED && new_layout == VK_IMAGE_LAYOUT_GENERAL) {
    barrier.srcAccessMask = 0;
    barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    src_stage = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
    dst_stage = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
  } else if (old_layout == VK_IMAGE_LAYOUT_GENERAL && new_layout == VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL) {
    barrier.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_TRANSFER_WRITE_BIT;
    barrier.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    src_stage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT;
    dst_stage = VK_PIPELINE_STAGE_TRANSFER_BIT;
  } else if (old_layout == VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL && new_layout == VK_IMAGE_LAYOUT_GENERAL) {
    barrier.srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    src_stage = VK_PIPELINE_STAGE_TRANSFER_BIT;
    dst_stage = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
  } else if (old_layout == VK_IMAGE_LAYOUT_GENERAL && new_layout == VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL) {
    barrier.srcAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    src_stage = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    dst_stage = VK_PIPELINE_STAGE_TRANSFER_BIT;
  } else if (old_layout == VK_IMAGE_LAYOUT_GENERAL && new_layout == VK_IMAGE_LAYOUT_PRESENT_SRC_KHR) {
    barrier.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    barrier.dstAccessMask = 0;
    src_stage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    dst_stage = VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT;
  } else if (old_layout == VK_IMAGE_LAYOUT_PRESENT_SRC_KHR && new_layout == VK_IMAGE_LAYOUT_GENERAL) {
    barrier.srcAccessMask = 0;
    barrier.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    src_stage = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
    dst_stage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
  } else if (old_layout == VK_IMAGE_LAYOUT_UNDEFINED && new_layout == VK_IMAGE_LAYOUT_PRESENT_SRC_KHR) {
    barrier.srcAccessMask = 0;
    barrier.dstAccessMask = 0;
    src_stage = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
    dst_stage = VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT;
  } else {
    barrier.srcAccessMask = 0;
    barrier.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
    src_stage = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
    dst_stage = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
  }

  vkCmdPipelineBarrier(cmd, src_stage, dst_stage, 0, 0, NULL, 0, NULL, 1, &barrier);
}

static void nybler_vk_transition_image(
  VkCommandBuffer cmd,
  VkImage image,
  VkImageLayout old_layout,
  VkImageLayout new_layout
) {
  nybler_vk_transition_image_range(
    cmd, image, old_layout, new_layout, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1);
}

static VkPresentModeKHR nybler_vk_present_mode(NyblerPresentMode mode) {
  switch (mode) {
  case NYBLER_PRESENT_MODE_FIFO_RELAXED: return VK_PRESENT_MODE_FIFO_RELAXED_KHR;
  case NYBLER_PRESENT_MODE_IMMEDIATE: return VK_PRESENT_MODE_IMMEDIATE_KHR;
  case NYBLER_PRESENT_MODE_MAILBOX: return VK_PRESENT_MODE_MAILBOX_KHR;
  case NYBLER_PRESENT_MODE_FIFO:
  default: return VK_PRESENT_MODE_FIFO_KHR;
  }
}

static NyblerPresentMode nybler_vk_public_present_mode(VkPresentModeKHR mode) {
  switch (mode) {
  case VK_PRESENT_MODE_FIFO_RELAXED_KHR: return NYBLER_PRESENT_MODE_FIFO_RELAXED;
  case VK_PRESENT_MODE_IMMEDIATE_KHR: return NYBLER_PRESENT_MODE_IMMEDIATE;
  case VK_PRESENT_MODE_MAILBOX_KHR: return NYBLER_PRESENT_MODE_MAILBOX;
  case VK_PRESENT_MODE_FIFO_KHR:
  default: return NYBLER_PRESENT_MODE_FIFO;
  }
}

static void nybler_vk_destroy_swapchain(NyblerVulkanContext *context) {
  uint32_t i;
  if (!context) return;
  if (context->device) {
    vkDeviceWaitIdle(context->device);
  }
  if (context->swapchain.framebuffers) {
    for (i = 0; i < context->swapchain.image_count; ++i) {
      if (context->swapchain.framebuffers[i]) {
        vkDestroyFramebuffer(context->device, context->swapchain.framebuffers[i], NULL);
      }
    }
    free(context->swapchain.framebuffers);
  }
  if (context->swapchain.views) {
    for (i = 0; i < context->swapchain.image_count; ++i) {
      if (context->swapchain.views[i]) {
        vkDestroyImageView(context->device, context->swapchain.views[i], NULL);
      }
    }
    free(context->swapchain.views);
  }
  free(context->swapchain.images);
  if (context->swapchain.swapchain) {
    vkDestroySwapchainKHR(context->device, context->swapchain.swapchain, NULL);
  }
  memset(&context->swapchain, 0, sizeof(context->swapchain));
  context->has_swapchain = 0;
}

static NyblerResult nybler_vk_create_swapchain(
  NyblerVulkanContext *context,
  uint32_t width,
  uint32_t height,
  VkSwapchainKHR old_swapchain
) {
  VkSurfaceCapabilitiesKHR caps;
  VkSurfaceFormatKHR *formats = NULL;
  VkPresentModeKHR *modes = NULL;
  uint32_t format_count = 0;
  uint32_t mode_count = 0;
  uint32_t i;
  VkSurfaceFormatKHR chosen_format;
  VkPresentModeKHR chosen_mode = VK_PRESENT_MODE_FIFO_KHR;
  VkPresentModeKHR requested_mode = nybler_vk_present_mode(
    context ? context->requested_present_mode : NYBLER_PRESENT_MODE_FIFO);
  VkExtent2D extent;
  uint32_t image_count;
  VkSwapchainCreateInfoKHR create_info;
  VkResult vr;
  NyblerResult result = NYBLER_ERROR_BACKEND_UNAVAILABLE;

  if (!context || !context->surface) return NYBLER_ERROR_BACKEND_UNAVAILABLE;

  vr = vkGetPhysicalDeviceSurfaceCapabilitiesKHR(context->physical_device, context->surface, &caps);
  if (vr != VK_SUCCESS) return nybler_vk_result(vr);
  vr = vkGetPhysicalDeviceSurfaceFormatsKHR(context->physical_device, context->surface, &format_count, NULL);
  if (vr != VK_SUCCESS || format_count == 0) return nybler_vk_result(vr == VK_SUCCESS ? VK_ERROR_INITIALIZATION_FAILED : vr);
  formats = (VkSurfaceFormatKHR *)malloc(sizeof(VkSurfaceFormatKHR) * format_count);
  if (!formats) return NYBLER_ERROR_OUT_OF_MEMORY;
  vr = vkGetPhysicalDeviceSurfaceFormatsKHR(context->physical_device, context->surface, &format_count, formats);
  if (vr != VK_SUCCESS) { free(formats); return nybler_vk_result(vr); }

  chosen_format = formats[0];
  for (i = 0; i < format_count; ++i) {
    if (formats[i].format == VK_FORMAT_B8G8R8A8_UNORM) { chosen_format = formats[i]; break; }
  }
  for (i = 0; i < format_count; ++i) {
    if (formats[i].format == VK_FORMAT_B8G8R8A8_UNORM &&
        formats[i].colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) {
      chosen_format = formats[i];
      break;
    }
  }
  if (chosen_format.format != VK_FORMAT_B8G8R8A8_UNORM) {
    for (i = 0; i < format_count; ++i) {
      if (formats[i].format == VK_FORMAT_R8G8B8A8_UNORM) { chosen_format = formats[i]; break; }
    }
  }
  free(formats);
  formats = NULL;

  vr = vkGetPhysicalDeviceSurfacePresentModesKHR(context->physical_device, context->surface, &mode_count, NULL);
  if (vr == VK_SUCCESS && mode_count > 0) {
    modes = (VkPresentModeKHR *)malloc(sizeof(VkPresentModeKHR) * mode_count);
    if (modes) {
      if (vkGetPhysicalDeviceSurfacePresentModesKHR(context->physical_device, context->surface, &mode_count, modes) == VK_SUCCESS) {
        for (i = 0; i < mode_count; ++i) {
          if (modes[i] == requested_mode) {
            chosen_mode = requested_mode;
            break;
          }
        }
      }
      free(modes);
      modes = NULL;
    }
  }

  if (caps.currentExtent.width != UINT32_MAX) {
    extent = caps.currentExtent;
  } else {
    extent.width = width ? width : 1;
    extent.height = height ? height : 1;
    if (extent.width < caps.minImageExtent.width) extent.width = caps.minImageExtent.width;
    if (extent.height < caps.minImageExtent.height) extent.height = caps.minImageExtent.height;
    if (extent.width > caps.maxImageExtent.width) extent.width = caps.maxImageExtent.width;
    if (extent.height > caps.maxImageExtent.height) extent.height = caps.maxImageExtent.height;
  }
  if (extent.width == 0 || extent.height == 0) {
    extent.width = width ? width : 1;
    extent.height = height ? height : 1;
  }

  image_count = caps.minImageCount + 1;
  if (caps.maxImageCount > 0 && image_count > caps.maxImageCount) image_count = caps.maxImageCount;

  memset(&create_info, 0, sizeof(create_info));
  create_info.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
  create_info.surface = context->surface;
  create_info.minImageCount = image_count;
  create_info.imageFormat = chosen_format.format;
  create_info.imageColorSpace = chosen_format.colorSpace;
  create_info.imageExtent = extent;
  create_info.imageArrayLayers = 1;
  create_info.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;

  {
    uint32_t queue_family_indices[2] = { context->graphics_queue_family, context->present_queue_family };
    if (context->graphics_queue_family != context->present_queue_family) {
      create_info.imageSharingMode = VK_SHARING_MODE_CONCURRENT;
      create_info.queueFamilyIndexCount = 2;
      create_info.pQueueFamilyIndices = queue_family_indices;
    } else {
      create_info.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    }
    create_info.preTransform = caps.currentTransform;
    create_info.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    create_info.presentMode = chosen_mode;
    create_info.clipped = VK_TRUE;
    create_info.oldSwapchain = old_swapchain;

    vr = vkCreateSwapchainKHR(context->device, &create_info, NULL, &context->swapchain.swapchain);
  }
  if (vr != VK_SUCCESS) return nybler_vk_result(vr);

  context->swapchain.format = chosen_format.format;
  context->swapchain.extent = extent;

  vr = vkGetSwapchainImagesKHR(context->device, context->swapchain.swapchain, &context->swapchain.image_count, NULL);
  if (vr != VK_SUCCESS || context->swapchain.image_count == 0) return nybler_vk_result(vr == VK_SUCCESS ? VK_ERROR_INITIALIZATION_FAILED : vr);
  context->swapchain.images = (VkImage *)calloc(context->swapchain.image_count, sizeof(VkImage));
  context->swapchain.views = (VkImageView *)calloc(context->swapchain.image_count, sizeof(VkImageView));
  context->swapchain.framebuffers = (VkFramebuffer *)calloc(context->swapchain.image_count, sizeof(VkFramebuffer));
  if (!context->swapchain.images || !context->swapchain.views || !context->swapchain.framebuffers) return NYBLER_ERROR_OUT_OF_MEMORY;
  vr = vkGetSwapchainImagesKHR(context->device, context->swapchain.swapchain, &context->swapchain.image_count, context->swapchain.images);
  if (vr != VK_SUCCESS) return nybler_vk_result(vr);

  for (i = 0; i < context->swapchain.image_count; ++i) {
    VkImageViewCreateInfo view_info;
    memset(&view_info, 0, sizeof(view_info));
    view_info.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    view_info.image = context->swapchain.images[i];
    view_info.viewType = VK_IMAGE_VIEW_TYPE_2D;
    view_info.format = context->swapchain.format;
    view_info.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    view_info.subresourceRange.baseMipLevel = 0;
    view_info.subresourceRange.levelCount = 1;
    view_info.subresourceRange.baseArrayLayer = 0;
    view_info.subresourceRange.layerCount = 1;
    vr = vkCreateImageView(context->device, &view_info, NULL, &context->swapchain.views[i]);
    if (vr != VK_SUCCESS) return nybler_vk_result(vr);
  }

  /* Transition swapchain images to GENERAL for simple render/copy use. */
  {
    VkCommandBuffer cmd = VK_NULL_HANDLE;
    result = nybler_vk_begin_single_use(context, &cmd);
    if (result != NYBLER_OK) return result;
    for (i = 0; i < context->swapchain.image_count; ++i) {
      nybler_vk_transition_image(cmd, context->swapchain.images[i], VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL);
    }
    result = nybler_vk_submit_and_wait(context, cmd);
    if (result != NYBLER_OK) return result;
  }

  context->swapchain.current_image = 0;
  context->swapchain.image_acquired = 0;
  context->has_swapchain = 1;

  /* Acquire first image. */
  vr = vkAcquireNextImageKHR(
    context->device, context->swapchain.swapchain, UINT64_MAX,
    context->image_available, VK_NULL_HANDLE, &context->swapchain.current_image);
  /* Only publish the effective mode once the swapchain is usable. Error paths
   * must leave the previous mode intact so callers can roll back. */
  if (vr == VK_SUCCESS || vr == VK_SUBOPTIMAL_KHR) {
    context->swapchain.image_acquired = 1;
    context->present_mode = nybler_vk_public_present_mode(chosen_mode);
    return NYBLER_OK;
  }
  if (vr == VK_ERROR_OUT_OF_DATE_KHR) {
    context->swapchain.image_acquired = 0;
    context->present_mode = nybler_vk_public_present_mode(chosen_mode);
    return NYBLER_OK;
  }
  return nybler_vk_result(vr);
}

static int g_vk_available_checked = 0;
static int g_vk_available = 0;

int nybler_vulkan_available(void) {
  static const char *const names[] = {
#if defined(_WIN32)
    "vulkan-1.dll",
#elif defined(__APPLE__)
    "libvulkan.dylib", "libvulkan.1.dylib", "libMoltenVK.dylib",
#else
    "libvulkan.so.1", "libvulkan.so",
#endif
    NULL
  };
  void *lib;
  void *proc;

  if (g_vk_available_checked) return g_vk_available;
  g_vk_available_checked = 1;
  g_vk_available = 0;
  lib = nybler_load_library(names);
  if (!lib) return 0;
  proc = nybler_load_symbol(lib, "vkGetInstanceProcAddr");
  if (proc) g_vk_available = 1;
  nybler_unload_library(lib);
  return g_vk_available;
}

static void nybler_vk_destroy_context(NyblerVulkanContext *context) {
  if (!context) return;
  if (context->device) {
    vkDeviceWaitIdle(context->device);
  }
  nybler_vk_destroy_swapchain(context);
  if (context->image_available) vkDestroySemaphore(context->device, context->image_available, NULL);
  if (context->render_finished) vkDestroySemaphore(context->device, context->render_finished, NULL);
  if (context->fence) vkDestroyFence(context->device, context->fence, NULL);
  if (context->command_pool) vkDestroyCommandPool(context->device, context->command_pool, NULL);
  if (context->device) vkDestroyDevice(context->device, NULL);
  if (context->surface && context->instance) vkDestroySurfaceKHR(context->instance, context->surface, NULL);
  if (context->instance) vkDestroyInstance(context->instance, NULL);
  if (context->library) nybler_unload_library(context->library);
  free(context);
}

static int nybler_vk_pick_physical_device(NyblerVulkanContext *context, NyblerSurface *surface) {
  uint32_t device_count = 0;
  VkPhysicalDevice *devices = NULL;
  uint32_t i;
  VkResult vr;

  vr = vkEnumeratePhysicalDevices(context->instance, &device_count, NULL);
  if (vr != VK_SUCCESS || device_count == 0) return 0;
  devices = (VkPhysicalDevice *)malloc(sizeof(VkPhysicalDevice) * device_count);
  if (!devices) return 0;
  vr = vkEnumeratePhysicalDevices(context->instance, &device_count, devices);
  if (vr != VK_SUCCESS) { free(devices); return 0; }

  for (i = 0; i < device_count; ++i) {
    uint32_t queue_count = 0;
    VkQueueFamilyProperties *queues = NULL;
    uint32_t q;
    uint32_t graphics = UINT32_MAX;
    uint32_t graphics_compute = UINT32_MAX;
    uint32_t present = UINT32_MAX;
    uint32_t selected;
    uint32_t selected_timestamp_bits = 0;

    vkGetPhysicalDeviceQueueFamilyProperties(devices[i], &queue_count, NULL);
    if (queue_count == 0) continue;
    queues = (VkQueueFamilyProperties *)malloc(sizeof(VkQueueFamilyProperties) * queue_count);
    if (!queues) continue;
    vkGetPhysicalDeviceQueueFamilyProperties(devices[i], &queue_count, queues);
    for (q = 0; q < queue_count; ++q) {
      VkBool32 present_support = VK_FALSE;
      if ((queues[q].queueFlags & VK_QUEUE_GRAPHICS_BIT) &&
          graphics == UINT32_MAX) {
        graphics = q;
      }
      /* A single queue family keeps compute and transfer barriers simple. */
      if ((queues[q].queueFlags & VK_QUEUE_GRAPHICS_BIT) &&
          (queues[q].queueFlags & VK_QUEUE_COMPUTE_BIT) &&
          graphics_compute == UINT32_MAX) {
        graphics_compute = q;
      }
      if (context->surface) {
        vkGetPhysicalDeviceSurfaceSupportKHR(devices[i], q, context->surface, &present_support);
        if (present_support && present == UINT32_MAX) present = q;
      }
    }
    selected = graphics_compute != UINT32_MAX ? graphics_compute : graphics;
    if (selected != UINT32_MAX && (!context->surface || present != UINT32_MAX)) {
      selected_timestamp_bits = queues[selected].timestampValidBits;
      free(queues);

      context->physical_device = devices[i];
      context->graphics_queue_family = selected;
      context->present_queue_family = context->surface ? present : selected;
      context->compute_queue_family = selected;
      context->compute_supported = graphics_compute != UINT32_MAX;
      /* Timestamp support is a queue property, not a VkPhysicalDeviceFeatures
       * bit. The queue must report usable bits; timestampPeriod is checked
       * after reading physical-device limits. */
      context->timestamp_supported = selected_timestamp_bits > 0;
      context->timestamp_valid_bits = selected_timestamp_bits;
      vkGetPhysicalDeviceMemoryProperties(devices[i], &context->memory_properties);
      free(devices);
      return 1;
    }
    free(queues);
  }
  free(devices);
  return 0;
}

NyblerResult nybler_vulkan_init(NyblerDevice *device, NyblerSurface *surface, NyblerVulkanContext **out_context) {
  static const char *const lib_names[] = {
#if defined(_WIN32)
    "vulkan-1.dll",
#elif defined(__APPLE__)
    "libvulkan.dylib", "libvulkan.1.dylib", "libMoltenVK.dylib",
#else
    "libvulkan.so.1", "libvulkan.so",
#endif
    NULL
  };
  NyblerVulkanContext *context = NULL;
  PFN_vkGetInstanceProcAddr get_instance_proc_addr = NULL;
  VkApplicationInfo app_info;
  VkInstanceCreateInfo instance_info;
  const char *extensions[16];
  uint32_t extension_count = 0;
  uint32_t avail_ext_count = 0;
  VkExtensionProperties *avail_exts = NULL;
  int has_portability = 0;
  int want_surface = (surface && surface->window) ? 1 : 0;
  VkResult vr;
  NyblerResult result = NYBLER_ERROR_BACKEND_UNAVAILABLE;
  uint32_t i;

  if (out_context) *out_context = NULL;
  if (!device) return NYBLER_ERROR_INVALID_ARGUMENT;

  context = (NyblerVulkanContext *)calloc(1, sizeof(*context));
  if (!context) return NYBLER_ERROR_OUT_OF_MEMORY;

  context->library = nybler_load_library(lib_names);
  if (!context->library) { free(context); return NYBLER_ERROR_BACKEND_UNAVAILABLE; }

  get_instance_proc_addr = (PFN_vkGetInstanceProcAddr)nybler_load_symbol(context->library, "vkGetInstanceProcAddr");
  if (!get_instance_proc_addr) { nybler_vk_destroy_context(context); return NYBLER_ERROR_BACKEND_UNAVAILABLE; }
  glad_vkGetInstanceProcAddr = get_instance_proc_addr;
  nybler_vk_set_loader_instance(VK_NULL_HANDLE);
  if (!gladLoadVulkan(VK_NULL_HANDLE, nybler_vk_loader)) {
    /* Continue anyway; some loaders still work with direct proc addr. */
  }

  /* Query instance extensions for portability and platform surface extensions. */
  if (vkEnumerateInstanceExtensionProperties) {
    vr = vkEnumerateInstanceExtensionProperties(NULL, &avail_ext_count, NULL);
    if (vr == VK_SUCCESS && avail_ext_count > 0) {
      avail_exts = (VkExtensionProperties *)malloc(sizeof(VkExtensionProperties) * avail_ext_count);
      if (avail_exts) {
        if (vkEnumerateInstanceExtensionProperties(NULL, &avail_ext_count, avail_exts) != VK_SUCCESS) {
          free(avail_exts);
          avail_exts = NULL;
          avail_ext_count = 0;
        }
      }
    }
  }
  for (i = 0; i < avail_ext_count; ++i) {
    if (strcmp(avail_exts[i].extensionName, VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME) == 0) has_portability = 1;
  }

  extensions[extension_count++] = VK_KHR_SURFACE_EXTENSION_NAME;
  /* Enable common platform surface extensions if available. */
  for (i = 0; i < avail_ext_count; ++i) {
    const char *name = avail_exts[i].extensionName;
    int is_platform_surface =
      strcmp(name, "VK_KHR_win32_surface") == 0 ||
      strcmp(name, "VK_KHR_xcb_surface") == 0 ||
      strcmp(name, "VK_KHR_xlib_surface") == 0 ||
      strcmp(name, "VK_KHR_wayland_surface") == 0 ||
      strcmp(name, "VK_EXT_metal_surface") == 0 ||
      strcmp(name, "VK_MVK_macos_surface") == 0 ||
      strcmp(name, "VK_KHR_android_surface") == 0;
    if (is_platform_surface && extension_count < 15) {
      extensions[extension_count++] = name;
    }
  }
  if (has_portability && extension_count < 15) {
    extensions[extension_count++] = VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME;
  }

  memset(&app_info, 0, sizeof(app_info));
  app_info.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
  app_info.pApplicationName = "NybleR";
  app_info.applicationVersion = 1;
  app_info.pEngineName = "NybleR";
  app_info.engineVersion = 1;
  app_info.apiVersion = VK_API_VERSION_1_0;

  memset(&instance_info, 0, sizeof(instance_info));
  instance_info.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
  instance_info.pApplicationInfo = &app_info;
  instance_info.enabledExtensionCount = extension_count;
  instance_info.ppEnabledExtensionNames = extensions;
  if (has_portability) {
    instance_info.flags |= VK_INSTANCE_CREATE_ENUMERATE_PORTABILITY_BIT_KHR;
  }

  vr = vkCreateInstance(&instance_info, NULL, &context->instance);
  free(avail_exts);
  avail_exts = NULL;
  if (vr != VK_SUCCESS) {
    nybler_vk_destroy_context(context);
    return NYBLER_ERROR_BACKEND_UNAVAILABLE;
  }

  nybler_vk_set_loader_instance(context->instance);
  gladLoadVulkan(VK_NULL_HANDLE, nybler_vk_loader);

  if (want_surface) {
    uint64_t surface_handle = 0;
    result = nybler_glfw_create_vulkan_surface(surface->window, (void *)context->instance, &surface_handle);
    if (result != NYBLER_OK) {
      nybler_vk_destroy_context(context);
      return NYBLER_ERROR_BACKEND_UNAVAILABLE;
    }
    context->surface = (VkSurfaceKHR)(uintptr_t)surface_handle;
  }

  if (!nybler_vk_pick_physical_device(context, surface)) {
    nybler_vk_destroy_context(context);
    return NYBLER_ERROR_BACKEND_UNAVAILABLE;
  }
  gladLoadVulkan(context->physical_device, nybler_vk_loader);
  {
    VkPhysicalDeviceProperties properties;
    memset(&properties, 0, sizeof(properties));
    vkGetPhysicalDeviceProperties(context->physical_device, &properties);
    context->timestamp_period = properties.limits.timestampPeriod;
    if (context->timestamp_supported && context->timestamp_period <= 0.0) {
      context->timestamp_supported = 0;
    }
  }

  {
    float queue_priority = 1.0f;
    VkDeviceQueueCreateInfo queue_infos[2];
    uint32_t queue_info_count = 0;
    uint32_t unique_families[2];
    VkDeviceCreateInfo device_info;
    const char *device_extensions[4];
    uint32_t device_extension_count = 0;
    VkPhysicalDeviceFeatures features;
    uint32_t q;

    unique_families[queue_info_count++] = context->graphics_queue_family;
    if (context->present_queue_family != context->graphics_queue_family) {
      unique_families[queue_info_count++] = context->present_queue_family;
    }
    for (q = 0; q < queue_info_count; ++q) {
      memset(&queue_infos[q], 0, sizeof(queue_infos[q]));
      queue_infos[q].sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
      queue_infos[q].queueFamilyIndex = unique_families[q];
      queue_infos[q].queueCount = 1;
      queue_infos[q].pQueuePriorities = &queue_priority;
    }

    device_extensions[device_extension_count++] = VK_KHR_SWAPCHAIN_EXTENSION_NAME;
    /* Portability subset if available - check device extensions. */
    {
      uint32_t dev_ext_count = 0;
      VkExtensionProperties *dev_exts = NULL;
      if (vkEnumerateDeviceExtensionProperties(context->physical_device, NULL, &dev_ext_count, NULL) == VK_SUCCESS && dev_ext_count > 0) {
        dev_exts = (VkExtensionProperties *)malloc(sizeof(VkExtensionProperties) * dev_ext_count);
        if (dev_exts && vkEnumerateDeviceExtensionProperties(context->physical_device, NULL, &dev_ext_count, dev_exts) == VK_SUCCESS) {
          uint32_t de;
          for (de = 0; de < dev_ext_count; ++de) {
            if (strcmp(dev_exts[de].extensionName, "VK_KHR_portability_subset") == 0 && device_extension_count < 4) {
              device_extensions[device_extension_count++] = "VK_KHR_portability_subset";
            }
          }
        }
        free(dev_exts);
      }
    }

    memset(&features, 0, sizeof(features));
    memset(&device_info, 0, sizeof(device_info));
    device_info.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    device_info.queueCreateInfoCount = queue_info_count;
    device_info.pQueueCreateInfos = queue_infos;
    device_info.enabledExtensionCount = device_extension_count;
    device_info.ppEnabledExtensionNames = device_extensions;
    device_info.pEnabledFeatures = &features;

    vr = vkCreateDevice(context->physical_device, &device_info, NULL, &context->device);
    if (vr != VK_SUCCESS) {
      nybler_vk_destroy_context(context);
      return NYBLER_ERROR_BACKEND_UNAVAILABLE;
    }
  }

  vkGetDeviceQueue(context->device, context->graphics_queue_family, 0, &context->queue);

  {
    VkCommandPoolCreateInfo pool_info;
    memset(&pool_info, 0, sizeof(pool_info));
    pool_info.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
    pool_info.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    pool_info.queueFamilyIndex = context->graphics_queue_family;
    vr = vkCreateCommandPool(context->device, &pool_info, NULL, &context->command_pool);
    if (vr != VK_SUCCESS) { nybler_vk_destroy_context(context); return nybler_vk_result(vr); }
  }
  {
    VkFenceCreateInfo fence_info;
    VkSemaphoreCreateInfo sem_info;
    memset(&fence_info, 0, sizeof(fence_info));
    fence_info.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
    fence_info.flags = VK_FENCE_CREATE_SIGNALED_BIT;
    vr = vkCreateFence(context->device, &fence_info, NULL, &context->fence);
    if (vr != VK_SUCCESS) { nybler_vk_destroy_context(context); return nybler_vk_result(vr); }
    memset(&sem_info, 0, sizeof(sem_info));
    sem_info.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
    vr = vkCreateSemaphore(context->device, &sem_info, NULL, &context->image_available);
    if (vr != VK_SUCCESS) { nybler_vk_destroy_context(context); return nybler_vk_result(vr); }
    vr = vkCreateSemaphore(context->device, &sem_info, NULL, &context->render_finished);
    if (vr != VK_SUCCESS) { nybler_vk_destroy_context(context); return nybler_vk_result(vr); }
  }

  if (context->surface) {
    context->requested_present_mode = surface && surface->requested_present_mode
      ? surface->requested_present_mode : NYBLER_PRESENT_MODE_FIFO;
    result = nybler_vk_create_swapchain(
      context, surface ? surface->width : 1, surface ? surface->height : 1,
      VK_NULL_HANDLE);
    if (result != NYBLER_OK) {
      nybler_vk_destroy_context(context);
      return result;
    }
  }

  device->backend_context = context;
  if (out_context) *out_context = context;
  return NYBLER_OK;
}

void nybler_vulkan_destroy(NyblerDevice *device) {
  NyblerVulkanContext *context;
  if (!device) return;
  context = (NyblerVulkanContext *)device->backend_context;
  device->backend_context = NULL;
  nybler_vk_destroy_context(context);
}

NyblerResult nybler_vulkan_create_buffer(NyblerDevice *device, NyblerBuffer *buffer) {
  NyblerVulkanContext *context = nybler_vk_context(device);
  NyblerVulkanBuffer *vkbuf;
  VkBufferUsageFlags usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
  NyblerResult result;

  if (!device || !buffer) return NYBLER_ERROR_INVALID_ARGUMENT;
  if (!context) return NYBLER_ERROR_BACKEND_UNAVAILABLE;

  if (buffer->usage & NYBLER_BUFFER_USAGE_VERTEX) usage |= VK_BUFFER_USAGE_VERTEX_BUFFER_BIT;
  if (buffer->usage & NYBLER_BUFFER_USAGE_INDEX) usage |= VK_BUFFER_USAGE_INDEX_BUFFER_BIT;
  if (buffer->usage & NYBLER_BUFFER_USAGE_UNIFORM) usage |= VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT;
  if (buffer->usage & NYBLER_BUFFER_USAGE_STORAGE) usage |= VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
  if (buffer->usage & NYBLER_BUFFER_USAGE_INDIRECT) usage |= VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT;

  vkbuf = (NyblerVulkanBuffer *)calloc(1, sizeof(*vkbuf));
  if (!vkbuf) return NYBLER_ERROR_OUT_OF_MEMORY;
  result = nybler_vk_create_buffer_object(
    context, (VkDeviceSize)(buffer->size ? buffer->size : 1), usage,
    VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, vkbuf);
  if (result != NYBLER_OK) {
    /* Fallback to host-visible memory. */
    nybler_vk_destroy_buffer_object(context, vkbuf);
    memset(vkbuf, 0, sizeof(*vkbuf));
    result = nybler_vk_create_buffer_object(
      context, (VkDeviceSize)(buffer->size ? buffer->size : 1), usage,
      VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, vkbuf);
  }
  if (result != NYBLER_OK) { free(vkbuf); return result; }

  if (buffer->data && buffer->size > 0) {
    result = nybler_vk_upload_buffer(context, vkbuf, buffer->data, (size_t)buffer->size, 0);
    if (result != NYBLER_OK) {
      nybler_vk_destroy_buffer_object(context, vkbuf);
      free(vkbuf);
      return result;
    }
  }

  buffer->backend = vkbuf;
  return NYBLER_OK;
}

void nybler_vulkan_destroy_buffer(NyblerBuffer *buffer) {
  NyblerVulkanContext *context;
  NyblerVulkanBuffer *vkbuf;
  if (!buffer || !buffer->backend) return;
  context = nybler_vk_context(buffer->device);
  vkbuf = (NyblerVulkanBuffer *)buffer->backend;
  if (context) nybler_vk_destroy_buffer_object(context, vkbuf);
  free(vkbuf);
  buffer->backend = NULL;
}

NyblerResult nybler_vulkan_write_buffer(NyblerBuffer *buffer, uint64_t offset, const void *data, size_t size) {
  NyblerVulkanContext *context;
  NyblerVulkanBuffer *vkbuf;
  if (!buffer || !buffer->backend) return NYBLER_ERROR_INVALID_ARGUMENT;
  if (!data || size == 0) return NYBLER_OK;
  if (offset + size > buffer->size) return NYBLER_ERROR_INVALID_ARGUMENT;
  context = nybler_vk_context(buffer->device);
  vkbuf = (NyblerVulkanBuffer *)buffer->backend;
  if (!context || !vkbuf) return NYBLER_ERROR_BACKEND_UNAVAILABLE;
  return nybler_vk_upload_buffer(context, vkbuf, data, size, (VkDeviceSize)offset);
}

int nybler_vulkan_supports_timestamp_queries(const NyblerDevice *device) {
  const NyblerVulkanContext *context =
    device ? (const NyblerVulkanContext *)device->backend_context : NULL;
  return context && context->timestamp_supported ? 1 : 0;
}

NyblerResult nybler_vulkan_get_timestamp_period(
  const NyblerDevice *device,
  double *out_period
) {
  const NyblerVulkanContext *context =
    device ? (const NyblerVulkanContext *)device->backend_context : NULL;

  if (!out_period) return NYBLER_ERROR_INVALID_ARGUMENT;
  *out_period = 0.0;
  if (!context || !context->timestamp_supported) {
    return NYBLER_ERROR_UNSUPPORTED;
  }
  *out_period = context->timestamp_period;
  return NYBLER_OK;
}

NyblerResult nybler_vulkan_create_query_set(
  NyblerDevice *device,
  NyblerQuerySet *query_set
) {
  NyblerVulkanContext *context = nybler_vk_context(device);
  NyblerVulkanQuerySet *vkquery;
  VkQueryPoolCreateInfo info;
  VkQueryPool pool = VK_NULL_HANDLE;
  VkResult vr;

  if (!device || !query_set || !context) return NYBLER_ERROR_INVALID_ARGUMENT;
  if (!context->timestamp_supported) return NYBLER_ERROR_UNSUPPORTED;

  memset(&info, 0, sizeof(info));
  info.sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO;
  info.queryType = VK_QUERY_TYPE_TIMESTAMP;
  info.queryCount = query_set->count;
  vr = vkCreateQueryPool(context->device, &info, NULL, &pool);
  if (vr != VK_SUCCESS) return nybler_vk_result(vr);

  vkquery = (NyblerVulkanQuerySet *)calloc(1, sizeof(*vkquery));
  if (!vkquery) {
    vkDestroyQueryPool(context->device, pool, NULL);
    return NYBLER_ERROR_OUT_OF_MEMORY;
  }
  vkquery->pool = pool;
  query_set->backend = vkquery;
  return NYBLER_OK;
}

void nybler_vulkan_destroy_query_set(NyblerQuerySet *query_set) {
  NyblerVulkanContext *context;
  NyblerVulkanQuerySet *vkquery;

  if (!query_set || !query_set->backend || !query_set->device) return;
  context = nybler_vk_context(query_set->device);
  vkquery = (NyblerVulkanQuerySet *)query_set->backend;
  if (context && vkquery->pool) {
    vkDestroyQueryPool(context->device, vkquery->pool, NULL);
  }
  free(vkquery);
  query_set->backend = NULL;
}

static VkSampleCountFlagBits nybler_vk_sample_count(uint32_t sample_count) {
  return sample_count == 4 ? VK_SAMPLE_COUNT_4_BIT : VK_SAMPLE_COUNT_1_BIT;
}

static VkImageUsageFlags nybler_vk_image_usage(uint32_t usage, int depth) {
  VkImageUsageFlags flags = 0;

  if (usage & NYBLER_TEXTURE_USAGE_COPY_SRC) flags |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
  if (usage & NYBLER_TEXTURE_USAGE_COPY_DST) flags |= VK_IMAGE_USAGE_TRANSFER_DST_BIT;
  if (usage & (NYBLER_TEXTURE_USAGE_TEXTURE_BINDING |
               NYBLER_TEXTURE_USAGE_STORAGE_BINDING)) {
    flags |= VK_IMAGE_USAGE_SAMPLED_BIT;
  }
  if (usage & NYBLER_TEXTURE_USAGE_STORAGE_BINDING) {
    flags |= VK_IMAGE_USAGE_STORAGE_BIT;
  }
  if (usage & NYBLER_TEXTURE_USAGE_RENDER_ATTACHMENT) {
    flags |= depth ? VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT
                   : VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
  }
  return flags;
}

static void nybler_vk_destroy_texture_object(
  NyblerVulkanContext *context,
  NyblerVulkanTexture *vktex
) {
  if (!vktex) return;
  if (context && vktex->owns_image) {
    if (vktex->view) vkDestroyImageView(context->device, vktex->view, NULL);
    if (vktex->image) vkDestroyImage(context->device, vktex->image, NULL);
    if (vktex->memory) vkFreeMemory(context->device, vktex->memory, NULL);
  }
  free(vktex);
}

static NyblerResult nybler_vk_create_image_view(
  NyblerVulkanContext *context,
  VkImage image,
  VkFormat format,
  VkImageViewType view_type,
  VkImageAspectFlags aspect_mask,
  uint32_t base_mip_level,
  uint32_t level_count,
  uint32_t base_array_layer,
  uint32_t layer_count,
  VkImageView *out_view
) {
  VkImageViewCreateInfo view_info;
  VkResult vr;

  if (!context || !image || !out_view || !level_count || !layer_count) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  memset(&view_info, 0, sizeof(view_info));
  view_info.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
  view_info.image = image;
  view_info.viewType = view_type;
  view_info.format = format;
  view_info.subresourceRange.aspectMask = aspect_mask;
  view_info.subresourceRange.baseMipLevel = base_mip_level;
  view_info.subresourceRange.levelCount = level_count;
  view_info.subresourceRange.baseArrayLayer = base_array_layer;
  view_info.subresourceRange.layerCount = layer_count;
  vr = vkCreateImageView(context->device, &view_info, NULL, out_view);
  return vr == VK_SUCCESS ? NYBLER_OK : nybler_vk_result(vr);
}

NyblerResult nybler_vulkan_create_texture(NyblerDevice *device, NyblerTexture *texture) {
  NyblerVulkanContext *context = nybler_vk_context(device);
  NyblerVulkanTexture *vktex;
  const NyblerTextureDescriptor *descriptor;
  VkFormat format;
  VkImageAspectFlags aspect;
  VkImageCreateInfo image_info;
  VkMemoryRequirements requirements;
  VkMemoryAllocateInfo alloc_info;
  VkResult vr;
  NyblerResult result;
  VkImageViewType default_view_type;
  uint32_t level;

  if (!device || !texture) return NYBLER_ERROR_INVALID_ARGUMENT;
  if (!context) return NYBLER_ERROR_BACKEND_UNAVAILABLE;
  descriptor = &texture->descriptor;
  format = nybler_vk_format(descriptor->format);
  if (format == VK_FORMAT_UNDEFINED) return NYBLER_ERROR_UNSUPPORTED;
  if (!descriptor->mip_level_count || !descriptor->size.depth_or_array_layers) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  if (descriptor->sample_count != 1 && descriptor->sample_count != 4) {
    return NYBLER_ERROR_UNSUPPORTED;
  }
  if (descriptor->sample_count == 4 && descriptor->mip_level_count != 1) {
    return NYBLER_ERROR_UNSUPPORTED;
  }

  aspect = nybler_vk_aspect(format);
  vktex = (NyblerVulkanTexture *)calloc(1, sizeof(*vktex));
  if (!vktex) return NYBLER_ERROR_OUT_OF_MEMORY;
  vktex->format = format;
  vktex->aspect_mask = aspect;
  vktex->width = descriptor->size.width;
  vktex->height = descriptor->size.height;
  vktex->mip_level_count = descriptor->mip_level_count;
  vktex->array_layers = descriptor->size.depth_or_array_layers;
  vktex->sample_count = descriptor->sample_count;
  vktex->owns_image = 1;

  memset(&image_info, 0, sizeof(image_info));
  image_info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
  image_info.imageType = VK_IMAGE_TYPE_2D;
  image_info.format = format;
  image_info.extent.width = descriptor->size.width ? descriptor->size.width : 1;
  image_info.extent.height = descriptor->size.height ? descriptor->size.height : 1;
  image_info.extent.depth = 1;
  image_info.mipLevels = vktex->mip_level_count;
  image_info.arrayLayers = vktex->array_layers;
  image_info.samples = nybler_vk_sample_count(vktex->sample_count);
  image_info.tiling = VK_IMAGE_TILING_OPTIMAL;
  image_info.usage = nybler_vk_image_usage(descriptor->usage, aspect != VK_IMAGE_ASPECT_COLOR_BIT);
  image_info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
  image_info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;

  vr = vkCreateImage(context->device, &image_info, NULL, &vktex->image);
  if (vr != VK_SUCCESS) {
    result = nybler_vk_result(vr);
    goto fail;
  }

  vkGetImageMemoryRequirements(context->device, vktex->image, &requirements);
  memset(&alloc_info, 0, sizeof(alloc_info));
  alloc_info.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
  alloc_info.allocationSize = requirements.size;
  if (!nybler_vk_find_memory_type(context, requirements.memoryTypeBits,
                                 VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
                                 &alloc_info.memoryTypeIndex)) {
    result = NYBLER_ERROR_UNSUPPORTED;
    goto fail;
  }
  vr = vkAllocateMemory(context->device, &alloc_info, NULL, &vktex->memory);
  if (vr != VK_SUCCESS) {
    result = nybler_vk_result(vr);
    goto fail;
  }
  vr = vkBindImageMemory(context->device, vktex->image, vktex->memory, 0);
  if (vr != VK_SUCCESS) {
    result = nybler_vk_result(vr);
    goto fail;
  }

  default_view_type = vktex->array_layers > 1
    ? VK_IMAGE_VIEW_TYPE_2D_ARRAY : VK_IMAGE_VIEW_TYPE_2D;
  result = nybler_vk_create_image_view(
    context, vktex->image, format, default_view_type, aspect,
    0, vktex->mip_level_count, 0, vktex->array_layers, &vktex->view);
  if (result != NYBLER_OK) goto fail;

  {
    VkCommandBuffer cmd = VK_NULL_HANDLE;
    result = nybler_vk_begin_single_use(context, &cmd);
    if (result != NYBLER_OK) goto fail;
    nybler_vk_transition_image_range(
      cmd, vktex->image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL,
      aspect, 0, vktex->mip_level_count, 0, vktex->array_layers);
    result = nybler_vk_submit_and_wait(context, cmd);
    if (result != NYBLER_OK) goto fail;
  }

  for (level = 0; level < vktex->mip_level_count; ++level) {
    const void *initial_data = NULL;
    NyblerVulkanBuffer staging;
    void *mapped = NULL;
    VkCommandBuffer cmd = VK_NULL_HANDLE;
    VkBufferImageCopy region;
    uint32_t mip_width = nybler_vk_mip_size(vktex->width, level);
    uint32_t mip_height = nybler_vk_mip_size(vktex->height, level);
    size_t bpp = nybler_vk_bytes_per_pixel(format);
    size_t data_size;

    if (texture->initial_data_levels && level < texture->initial_data_level_count) {
      initial_data = texture->initial_data_levels[level];
    } else if (level == 0) {
      initial_data = descriptor->initial_data;
    }
    if (!initial_data) continue;
    if (!bpp || descriptor->sample_count != 1) {
      result = NYBLER_ERROR_UNSUPPORTED;
      goto fail;
    }
    data_size = (size_t)mip_width * (size_t)mip_height * bpp;

    memset(&staging, 0, sizeof(staging));
    result = nybler_vk_create_buffer_object(
      context, (VkDeviceSize)data_size, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
      VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
      &staging);
    if (result != NYBLER_OK) goto fail;
    vr = vkMapMemory(context->device, staging.memory, 0, (VkDeviceSize)data_size, 0, &mapped);
    if (vr != VK_SUCCESS) {
      nybler_vk_destroy_buffer_object(context, &staging);
      result = nybler_vk_result(vr);
      goto fail;
    }
    memcpy(mapped, initial_data, data_size);
    vkUnmapMemory(context->device, staging.memory);

    result = nybler_vk_begin_single_use(context, &cmd);
    if (result != NYBLER_OK) {
      nybler_vk_destroy_buffer_object(context, &staging);
      goto fail;
    }
    nybler_vk_transition_image_range(
      cmd, vktex->image, VK_IMAGE_LAYOUT_GENERAL,
      VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, aspect, level, 1, 0, 1);
    memset(&region, 0, sizeof(region));
    region.imageSubresource.aspectMask = aspect;
    region.imageSubresource.mipLevel = level;
    region.imageSubresource.baseArrayLayer = 0;
    region.imageSubresource.layerCount = 1;
    region.imageExtent.width = mip_width;
    region.imageExtent.height = mip_height;
    region.imageExtent.depth = 1;
    vkCmdCopyBufferToImage(cmd, staging.buffer, vktex->image,
      VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
    nybler_vk_transition_image_range(
      cmd, vktex->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
      VK_IMAGE_LAYOUT_GENERAL, aspect, level, 1, 0, 1);
    result = nybler_vk_submit_and_wait(context, cmd);
    nybler_vk_destroy_buffer_object(context, &staging);
    if (result != NYBLER_OK) goto fail;
  }

  texture->backend = vktex;
  return NYBLER_OK;

fail:
  nybler_vk_destroy_texture_object(context, vktex);
  return result;
}

void nybler_vulkan_destroy_texture(NyblerTexture *texture) {
  NyblerVulkanContext *context;
  NyblerVulkanTexture *vktex;
  if (!texture || !texture->backend) return;
  context = nybler_vk_context(texture->device);
  vktex = (NyblerVulkanTexture *)texture->backend;
  nybler_vk_destroy_texture_object(context, vktex);
  texture->backend = NULL;
}

NyblerResult nybler_vulkan_create_texture_view(
  NyblerDevice *device,
  NyblerTextureView *view
) {
  NyblerVulkanContext *context = nybler_vk_context(device);
  NyblerVulkanTexture *vktex;
  NyblerVulkanTextureView *vkview;
  const NyblerTextureViewDescriptor *descriptor;
  VkFormat format;
  VkImageAspectFlags aspect;
  uint32_t mip_count;
  uint32_t layer_count;
  NyblerResult result;

  if (!device || !view || !view->texture) return NYBLER_ERROR_INVALID_ARGUMENT;
  if (!context) return NYBLER_ERROR_BACKEND_UNAVAILABLE;
  vktex = (NyblerVulkanTexture *)view->texture->backend;
  if (!vktex) return NYBLER_ERROR_UNSUPPORTED;
  descriptor = &view->descriptor;
  format = nybler_vk_format(descriptor->format);
  if (format != vktex->format) return NYBLER_ERROR_UNSUPPORTED;
  aspect = nybler_vk_aspect(format);
  if (descriptor->base_mip_level >= vktex->mip_level_count ||
      descriptor->base_array_layer >= vktex->array_layers) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  mip_count = descriptor->mip_level_count
    ? descriptor->mip_level_count
    : vktex->mip_level_count - descriptor->base_mip_level;
  layer_count = descriptor->array_layer_count
    ? descriptor->array_layer_count
    : vktex->array_layers - descriptor->base_array_layer;
  if (descriptor->base_mip_level + mip_count > vktex->mip_level_count ||
      descriptor->base_array_layer + layer_count > vktex->array_layers) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }

  vkview = (NyblerVulkanTextureView *)calloc(1, sizeof(*vkview));
  if (!vkview) return NYBLER_ERROR_OUT_OF_MEMORY;
  result = nybler_vk_create_image_view(
    context, vktex->image, format,
    nybler_vk_view_type(descriptor->dimension, layer_count), aspect,
    descriptor->base_mip_level, mip_count,
    descriptor->base_array_layer, layer_count, &vkview->view);
  if (result != NYBLER_OK) {
    free(vkview);
    return result;
  }
  vkview->format = format;
  vkview->aspect_mask = aspect;
  vkview->mip_level_count = mip_count;
  vkview->array_layer_count = layer_count;
  view->backend = vkview;
  return NYBLER_OK;
}

void nybler_vulkan_destroy_texture_view(NyblerTextureView *view) {
  NyblerVulkanContext *context;
  NyblerVulkanTextureView *vkview;
  if (!view || !view->backend) return;
  context = nybler_vk_context(view->device);
  vkview = (NyblerVulkanTextureView *)view->backend;
  if (context && vkview->view) {
    vkDestroyImageView(context->device, vkview->view, NULL);
  }
  free(vkview);
  view->backend = NULL;
}

NyblerResult nybler_vulkan_generate_mipmaps(NyblerTexture *texture) {
  NyblerVulkanContext *context;
  NyblerVulkanTexture *vktex;

  if (!texture) return NYBLER_ERROR_INVALID_ARGUMENT;
  context = nybler_vk_context(texture->device);
  vktex = (NyblerVulkanTexture *)texture->backend;
  if (!context || !vktex) return NYBLER_ERROR_BACKEND_UNAVAILABLE;
  if (vktex->mip_level_count < 2 || vktex->sample_count != 1 ||
      !nybler_vk_format_is_blit_filterable(vktex->format)) {
    return NYBLER_ERROR_UNSUPPORTED;
  }
  return NYBLER_OK;
}

NyblerResult nybler_vulkan_create_sampler(NyblerDevice *device, NyblerSampler *sampler) {
  NyblerVulkanContext *context = nybler_vk_context(device);
  NyblerVulkanSampler *vks;
  VkSamplerCreateInfo info;
  VkResult vr;

  if (!device || !sampler) return NYBLER_ERROR_INVALID_ARGUMENT;
  if (!context) return NYBLER_ERROR_BACKEND_UNAVAILABLE;

  vks = (NyblerVulkanSampler *)calloc(1, sizeof(*vks));
  if (!vks) return NYBLER_ERROR_OUT_OF_MEMORY;

  memset(&info, 0, sizeof(info));
  info.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
  info.magFilter = nybler_vk_filter(sampler->descriptor.mag_filter);
  info.minFilter = nybler_vk_filter(sampler->descriptor.min_filter);
  info.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
  info.addressModeU = nybler_vk_address_mode(sampler->descriptor.address_mode_u);
  info.addressModeV = nybler_vk_address_mode(sampler->descriptor.address_mode_v);
  info.addressModeW = nybler_vk_address_mode(sampler->descriptor.address_mode_w);
  info.maxAnisotropy = 1.0f;
  info.minLod = sampler->descriptor.lod_min_clamp;
  info.maxLod = sampler->descriptor.lod_max_clamp > sampler->descriptor.lod_min_clamp
    ? sampler->descriptor.lod_max_clamp : 1000.0f;
  info.borderColor = VK_BORDER_COLOR_FLOAT_OPAQUE_BLACK;
  if (sampler->descriptor.compare != NYBLER_COMPARE_FUNCTION_NONE) {
    info.compareEnable = VK_TRUE;
    info.compareOp = nybler_vk_compare(sampler->descriptor.compare);
  }

  vr = vkCreateSampler(context->device, &info, NULL, &vks->sampler);
  if (vr != VK_SUCCESS) { free(vks); return nybler_vk_result(vr); }
  sampler->backend = vks;
  return NYBLER_OK;
}

void nybler_vulkan_destroy_sampler(NyblerSampler *sampler) {
  NyblerVulkanContext *context;
  NyblerVulkanSampler *vks;
  if (!sampler || !sampler->backend) return;
  context = nybler_vk_context(sampler->device);
  vks = (NyblerVulkanSampler *)sampler->backend;
  if (context && vks->sampler) vkDestroySampler(context->device, vks->sampler, NULL);
  free(vks);
  sampler->backend = NULL;
}

static VkDescriptorType nybler_vk_descriptor_type(NyblerBindingType type) {
  switch (type) {
  case NYBLER_BINDING_TYPE_UNIFORM_BUFFER: return VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
  case NYBLER_BINDING_TYPE_STORAGE_BUFFER:
  case NYBLER_BINDING_TYPE_READ_ONLY_STORAGE_BUFFER: return VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
  case NYBLER_BINDING_TYPE_SAMPLER:
  case NYBLER_BINDING_TYPE_COMPARISON_SAMPLER: return VK_DESCRIPTOR_TYPE_SAMPLER;
  case NYBLER_BINDING_TYPE_TEXTURE: return VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
  case NYBLER_BINDING_TYPE_STORAGE_TEXTURE: return VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
  default: return VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
  }
}

NyblerResult nybler_vulkan_create_bind_group_layout(NyblerDevice *device, NyblerBindGroupLayout *layout) {
  NyblerVulkanContext *context = nybler_vk_context(device);
  NyblerVulkanBindGroupLayout *vkl;
  VkDescriptorSetLayoutBinding *bindings = NULL;
  VkDescriptorSetLayoutCreateInfo info;
  VkResult vr;
  size_t i;

  if (!device || !layout) return NYBLER_ERROR_INVALID_ARGUMENT;
  if (!context) return NYBLER_ERROR_BACKEND_UNAVAILABLE;

  vkl = (NyblerVulkanBindGroupLayout *)calloc(1, sizeof(*vkl));
  if (!vkl) return NYBLER_ERROR_OUT_OF_MEMORY;

  if (layout->entry_count > 0) {
    bindings = (VkDescriptorSetLayoutBinding *)calloc(layout->entry_count, sizeof(VkDescriptorSetLayoutBinding));
    if (!bindings) { free(vkl); return NYBLER_ERROR_OUT_OF_MEMORY; }
  }
  for (i = 0; i < layout->entry_count; ++i) {
    bindings[i].binding = layout->entries[i].binding;
    bindings[i].descriptorType = nybler_vk_descriptor_type(layout->entries[i].binding_type);
    bindings[i].descriptorCount = 1;
    bindings[i].stageFlags = VK_SHADER_STAGE_VERTEX_BIT |
      VK_SHADER_STAGE_FRAGMENT_BIT | VK_SHADER_STAGE_COMPUTE_BIT;
  }

  memset(&info, 0, sizeof(info));
  info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
  info.bindingCount = (uint32_t)layout->entry_count;
  info.pBindings = bindings;
  vr = vkCreateDescriptorSetLayout(context->device, &info, NULL, &vkl->set_layout);
  free(bindings);
  if (vr != VK_SUCCESS) { free(vkl); return nybler_vk_result(vr); }

  if (layout->entry_count > 0) {
    vkl->pool_sizes = (VkDescriptorPoolSize *)calloc(layout->entry_count, sizeof(VkDescriptorPoolSize));
    if (!vkl->pool_sizes) {
      vkDestroyDescriptorSetLayout(context->device, vkl->set_layout, NULL);
      free(vkl);
      return NYBLER_ERROR_OUT_OF_MEMORY;
    }
    vkl->pool_size_count = (uint32_t)layout->entry_count;
    for (i = 0; i < layout->entry_count; ++i) {
      vkl->pool_sizes[i].type = nybler_vk_descriptor_type(layout->entries[i].binding_type);
      vkl->pool_sizes[i].descriptorCount = 1;
    }
  }
  vkl->max_sets_hint = 1;
  layout->backend = vkl;
  return NYBLER_OK;
}

void nybler_vulkan_destroy_bind_group_layout(NyblerBindGroupLayout *layout) {
  NyblerVulkanContext *context;
  NyblerVulkanBindGroupLayout *vkl;
  if (!layout || !layout->backend) return;
  context = nybler_vk_context(layout->device);
  vkl = (NyblerVulkanBindGroupLayout *)layout->backend;
  if (context && vkl->set_layout) vkDestroyDescriptorSetLayout(context->device, vkl->set_layout, NULL);
  free(vkl->pool_sizes);
  free(vkl);
  layout->backend = NULL;
}

static void nybler_vulkan_release_shared_descriptor_set(
  NyblerVulkanContext *context,
  NyblerVulkanBindGroup *vkg,
  NyblerDescriptorPool *pool
) {
  NyblerVulkanDescriptorPool *vkpool;

  if (!context || !vkg || !vkg->set || !pool || !pool->backend) return;
  vkpool = (NyblerVulkanDescriptorPool *)pool->backend;
  if (vkpool->pool) {
    vkFreeDescriptorSets(context->device, vkpool->pool, 1, &vkg->set);
  }
  vkg->set = VK_NULL_HANDLE;
}

static NyblerResult nybler_vulkan_create_bind_group_internal(
  NyblerDevice *device,
  NyblerBindGroup *group,
  NyblerDescriptorPool *pool
) {
  NyblerVulkanContext *context = nybler_vk_context(device);
  NyblerVulkanBindGroup *vkg;
  NyblerVulkanBindGroupLayout *vkl;
  VkDescriptorPoolCreateInfo pool_info;
  VkDescriptorSetAllocateInfo alloc_info;
  VkWriteDescriptorSet *writes = NULL;
  VkDescriptorBufferInfo *buffer_infos = NULL;
  VkDescriptorImageInfo *image_infos = NULL;
  VkDescriptorPool shared_pool = VK_NULL_HANDLE;
  VkResult vr;
  size_t i;

  if (!device || !group || !group->layout) return NYBLER_ERROR_INVALID_ARGUMENT;
  if (!context) return NYBLER_ERROR_BACKEND_UNAVAILABLE;
  vkl = (NyblerVulkanBindGroupLayout *)group->layout->backend;
  if (!vkl) return NYBLER_ERROR_INVALID_ARGUMENT;
  if (pool) {
    NyblerVulkanDescriptorPool *vkpool =
      (NyblerVulkanDescriptorPool *)pool->backend;
    if (!vkpool || !vkpool->pool) return NYBLER_ERROR_BACKEND_UNAVAILABLE;
    shared_pool = vkpool->pool;
  }

  vkg = (NyblerVulkanBindGroup *)calloc(1, sizeof(*vkg));
  if (!vkg) return NYBLER_ERROR_OUT_OF_MEMORY;

  if (vkl->pool_size_count > 0) {
    if (shared_pool == VK_NULL_HANDLE) {
      memset(&pool_info, 0, sizeof(pool_info));
      pool_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
      pool_info.maxSets = 1;
      pool_info.poolSizeCount = vkl->pool_size_count;
      pool_info.pPoolSizes = vkl->pool_sizes;
      vr = vkCreateDescriptorPool(context->device, &pool_info, NULL, &vkg->pool);
      if (vr != VK_SUCCESS) { free(vkg); return nybler_vk_result(vr); }
    }

    memset(&alloc_info, 0, sizeof(alloc_info));
    alloc_info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    alloc_info.descriptorPool = shared_pool != VK_NULL_HANDLE
      ? shared_pool : vkg->pool;
    alloc_info.descriptorSetCount = 1;
    alloc_info.pSetLayouts = &vkl->set_layout;
    vr = vkAllocateDescriptorSets(context->device, &alloc_info, &vkg->set);
    if (vr != VK_SUCCESS) {
      if (vkg->pool) vkDestroyDescriptorPool(context->device, vkg->pool, NULL);
      free(vkg);
      return nybler_vk_result(vr);
    }
  }

  if (group->entry_count > 0) {
    writes = (VkWriteDescriptorSet *)calloc(group->entry_count, sizeof(VkWriteDescriptorSet));
    buffer_infos = (VkDescriptorBufferInfo *)calloc(group->entry_count, sizeof(VkDescriptorBufferInfo));
    image_infos = (VkDescriptorImageInfo *)calloc(group->entry_count, sizeof(VkDescriptorImageInfo));
    if (!writes || !buffer_infos || !image_infos) {
      free(writes); free(buffer_infos); free(image_infos);
      nybler_vulkan_release_shared_descriptor_set(context, vkg, pool);
      if (vkg->pool) vkDestroyDescriptorPool(context->device, vkg->pool, NULL);
      free(vkg);
      return NYBLER_ERROR_OUT_OF_MEMORY;
    }
    for (i = 0; i < group->entry_count; ++i) {
      const NyblerBindGroupEntryStorage *e = &group->entries[i];
      writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
      writes[i].dstSet = vkg->set;
      writes[i].dstBinding = e->binding;
      writes[i].descriptorCount = 1;
      writes[i].descriptorType = nybler_vk_descriptor_type(e->binding_type);

      if (e->binding_type == NYBLER_BINDING_TYPE_UNIFORM_BUFFER ||
          e->binding_type == NYBLER_BINDING_TYPE_STORAGE_BUFFER ||
          e->binding_type == NYBLER_BINDING_TYPE_READ_ONLY_STORAGE_BUFFER) {
        NyblerVulkanBuffer *buf = e->buffer ? (NyblerVulkanBuffer *)e->buffer->backend : NULL;
        buffer_infos[i].buffer = buf ? buf->buffer : VK_NULL_HANDLE;
        buffer_infos[i].offset = (VkDeviceSize)e->offset;
        buffer_infos[i].range = e->size ? (VkDeviceSize)e->size : (buf ? (buf->size - e->offset) : 0);
        writes[i].pBufferInfo = &buffer_infos[i];
      } else if (e->binding_type == NYBLER_BINDING_TYPE_TEXTURE ||
                 e->binding_type == NYBLER_BINDING_TYPE_STORAGE_TEXTURE) {
        NyblerVulkanTextureView *tex_view = e->texture_view
          ? (NyblerVulkanTextureView *)e->texture_view->backend : NULL;
        NyblerVulkanTexture *tex = !tex_view && e->texture
          ? (NyblerVulkanTexture *)e->texture->backend : NULL;
        image_infos[i].imageView = tex_view ? tex_view->view
          : (tex ? tex->view : VK_NULL_HANDLE);
        image_infos[i].imageLayout = VK_IMAGE_LAYOUT_GENERAL;
        writes[i].pImageInfo = &image_infos[i];
      } else if (e->binding_type == NYBLER_BINDING_TYPE_SAMPLER ||
                 e->binding_type == NYBLER_BINDING_TYPE_COMPARISON_SAMPLER) {
        NyblerVulkanSampler *samp = e->sampler ? (NyblerVulkanSampler *)e->sampler->backend : NULL;
        image_infos[i].sampler = samp ? samp->sampler : VK_NULL_HANDLE;
        writes[i].pImageInfo = &image_infos[i];
      }
    }
    if (vkg->set) vkUpdateDescriptorSets(context->device, (uint32_t)group->entry_count, writes, 0, NULL);
    free(writes);
    free(buffer_infos);
    free(image_infos);
  }

  group->backend = vkg;
  return NYBLER_OK;
}

NyblerResult nybler_vulkan_create_bind_group(NyblerDevice *device, NyblerBindGroup *group) {
  return nybler_vulkan_create_bind_group_internal(device, group, NULL);
}

NyblerResult nybler_vulkan_create_pooled_bind_group(
  NyblerDevice *device,
  NyblerBindGroup *group,
  NyblerDescriptorPool *pool
) {
  if (!pool || !group) return NYBLER_ERROR_INVALID_ARGUMENT;
  return nybler_vulkan_create_bind_group_internal(device, group, pool);
}

void nybler_vulkan_destroy_bind_group(NyblerBindGroup *group) {
  NyblerVulkanContext *context;
  NyblerVulkanBindGroup *vkg;
  if (!group || !group->backend) return;
  context = nybler_vk_context(group->device);
  vkg = (NyblerVulkanBindGroup *)group->backend;
  nybler_vulkan_release_shared_descriptor_set(context, vkg, group->pool);
  if (context && vkg->pool) vkDestroyDescriptorPool(context->device, vkg->pool, NULL);
  free(vkg);
  group->backend = NULL;
}

NyblerResult nybler_vulkan_create_pipeline_cache(
  NyblerDevice *device,
  NyblerPipelineCache *cache
) {
  NyblerVulkanContext *context = nybler_vk_context(device);
  NyblerVulkanPipelineCache *vkc;
  VkPipelineCacheCreateInfo info;
  VkResult vr;

  if (!device || !cache) return NYBLER_ERROR_INVALID_ARGUMENT;
  if (!context) return NYBLER_ERROR_BACKEND_UNAVAILABLE;
  vkc = (NyblerVulkanPipelineCache *)calloc(1, sizeof(*vkc));
  if (!vkc) return NYBLER_ERROR_OUT_OF_MEMORY;

  memset(&info, 0, sizeof(info));
  info.sType = VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO;
  info.initialDataSize = cache->initial_data_size;
  info.pInitialData = cache->initial_data;
  vr = vkCreatePipelineCache(context->device, &info, NULL, &vkc->cache);
  if (vr != VK_SUCCESS) { free(vkc); return nybler_vk_result(vr); }
  cache->backend = vkc;
  return NYBLER_OK;
}

NyblerResult nybler_vulkan_get_pipeline_cache_data(
  const NyblerPipelineCache *cache,
  uint8_t **out_data,
  size_t *out_size
) {
  NyblerVulkanContext *context;
  NyblerVulkanPipelineCache *vkc;
  size_t size = 0;
  VkResult vr;
  uint8_t *data;

  if (!cache || !cache->backend || !out_data || !out_size) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  context = nybler_vk_context(cache->device);
  if (!context) return NYBLER_ERROR_BACKEND_UNAVAILABLE;
  vkc = (NyblerVulkanPipelineCache *)cache->backend;
  vr = vkGetPipelineCacheData(context->device, vkc->cache, NULL, &size);
  if (vr != VK_SUCCESS) return nybler_vk_result(vr);
  if (size == 0) {
    *out_data = NULL;
    *out_size = 0;
    return NYBLER_OK;
  }
  data = (uint8_t *)malloc(size);
  if (!data) return NYBLER_ERROR_OUT_OF_MEMORY;
  vr = vkGetPipelineCacheData(context->device, vkc->cache, &size, data);
  if (vr != VK_SUCCESS) { free(data); return nybler_vk_result(vr); }
  *out_data = data;
  *out_size = size;
  return NYBLER_OK;
}

void nybler_vulkan_destroy_pipeline_cache(NyblerPipelineCache *cache) {
  NyblerVulkanContext *context;
  NyblerVulkanPipelineCache *vkc;
  if (!cache || !cache->backend) return;
  context = nybler_vk_context(cache->device);
  vkc = (NyblerVulkanPipelineCache *)cache->backend;
  if (context && vkc->cache) vkDestroyPipelineCache(context->device, vkc->cache, NULL);
  free(vkc);
  cache->backend = NULL;
}

NyblerResult nybler_vulkan_create_descriptor_pool(
  NyblerDevice *device,
  NyblerDescriptorPool *pool
) {
  NyblerVulkanContext *context = nybler_vk_context(device);
  NyblerVulkanDescriptorPool *vkpool;
  VkDescriptorPoolSize sizes[5];
  VkDescriptorPoolCreateInfo info;
  VkResult vr;
  uint32_t i;

  if (!device || !pool) return NYBLER_ERROR_INVALID_ARGUMENT;
  if (!context) return NYBLER_ERROR_BACKEND_UNAVAILABLE;
  /* The public pool descriptor only bounds group count, so reserve a generous
   * per-type allowance for each group instead of assuming a particular layout. */
  if (pool->max_bind_groups > UINT32_MAX / 16) {
    return NYBLER_ERROR_OUT_OF_MEMORY;
  }
  vkpool = (NyblerVulkanDescriptorPool *)calloc(1, sizeof(*vkpool));
  if (!vkpool) return NYBLER_ERROR_OUT_OF_MEMORY;

  {
    const VkDescriptorType types[5] = {
      VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
      VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
      VK_DESCRIPTOR_TYPE_SAMPLER,
      VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
      VK_DESCRIPTOR_TYPE_STORAGE_IMAGE
    };
    for (i = 0; i < 5; ++i) {
      sizes[i].type = types[i];
      sizes[i].descriptorCount = pool->max_bind_groups * 16;
    }
  }
  memset(&info, 0, sizeof(info));
  info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
  info.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
  info.maxSets = pool->max_bind_groups;
  info.poolSizeCount = 5;
  info.pPoolSizes = sizes;
  vr = vkCreateDescriptorPool(context->device, &info, NULL, &vkpool->pool);
  if (vr != VK_SUCCESS) { free(vkpool); return nybler_vk_result(vr); }
  pool->backend = vkpool;
  return NYBLER_OK;
}

void nybler_vulkan_destroy_descriptor_pool(NyblerDescriptorPool *pool) {
  NyblerVulkanContext *context;
  NyblerVulkanDescriptorPool *vkpool;
  if (!pool || !pool->backend) return;
  context = nybler_vk_context(pool->device);
  vkpool = (NyblerVulkanDescriptorPool *)pool->backend;
  if (context && vkpool->pool) vkDestroyDescriptorPool(context->device, vkpool->pool, NULL);
  free(vkpool);
  pool->backend = NULL;
}

static VkStencilOp nybler_vk_stencil_op(NyblerStencilOp op) {
  switch (op) {
  case NYBLER_STENCIL_OP_ZERO: return VK_STENCIL_OP_ZERO;
  case NYBLER_STENCIL_OP_REPLACE: return VK_STENCIL_OP_REPLACE;
  case NYBLER_STENCIL_OP_INCREMENT_CLAMP: return VK_STENCIL_OP_INCREMENT_AND_CLAMP;
  case NYBLER_STENCIL_OP_DECREMENT_CLAMP: return VK_STENCIL_OP_DECREMENT_AND_CLAMP;
  case NYBLER_STENCIL_OP_INVERT: return VK_STENCIL_OP_INVERT;
  case NYBLER_STENCIL_OP_INCREMENT_WRAP: return VK_STENCIL_OP_INCREMENT_AND_WRAP;
  case NYBLER_STENCIL_OP_DECREMENT_WRAP: return VK_STENCIL_OP_DECREMENT_AND_WRAP;
  case NYBLER_STENCIL_OP_KEEP:
  default: return VK_STENCIL_OP_KEEP;
  }
}

NyblerResult nybler_vulkan_create_pipeline(NyblerDevice *device, NyblerRenderPipeline *pipeline) {
  NyblerVulkanContext *context = nybler_vk_context(device);
  NyblerVulkanPipeline *vkp;
  VkShaderModuleCreateInfo sm_info;
  VkPipelineShaderStageCreateInfo stages[2];
  VkVertexInputBindingDescription binding_desc;
  VkVertexInputAttributeDescription *attrs = NULL;
  VkPipelineVertexInputStateCreateInfo vertex_input;
  VkPipelineInputAssemblyStateCreateInfo input_assembly;
  VkPipelineViewportStateCreateInfo viewport_state;
  VkPipelineRasterizationStateCreateInfo raster;
  VkPipelineMultisampleStateCreateInfo multisample;
  VkPipelineColorBlendAttachmentState blend_attachment;
  VkPipelineColorBlendStateCreateInfo blend;
  VkPipelineDepthStencilStateCreateInfo depth_stencil;
  VkPipelineCache vkcache = VK_NULL_HANDLE;
  VkDynamicState dynamic_states[2] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
  VkPipelineDynamicStateCreateInfo dynamic_state;
  VkPipelineLayoutCreateInfo layout_info;
  VkAttachmentDescription attachment;
  VkAttachmentDescription resolve_attachment;
  VkAttachmentDescription depth_attachment_desc;
  VkAttachmentReference color_ref;
  VkAttachmentReference resolve_ref;
  VkAttachmentReference depth_ref;
  VkSubpassDescription subpass;
  VkRenderPassCreateInfo rp_info;
  VkGraphicsPipelineCreateInfo gp_info;
  VkResult vr;
  NyblerResult result;
  const void *vs_code = NULL;
  size_t vs_size = 0;
  const void *fs_code = NULL;
  size_t fs_size = 0;
  size_t i;

  if (!device || !pipeline) return NYBLER_ERROR_INVALID_ARGUMENT;
  if (!context) return NYBLER_ERROR_BACKEND_UNAVAILABLE;
  if (pipeline->target_count < 1 || !pipeline->targets) return NYBLER_ERROR_UNSUPPORTED;

  vs_code = pipeline->vertex_module ? pipeline->vertex_module->code : NULL;
  vs_size = pipeline->vertex_module ? pipeline->vertex_module->code_size : 0;
  fs_code = pipeline->fragment_module ? pipeline->fragment_module->code : NULL;
  fs_size = pipeline->fragment_module ? pipeline->fragment_module->code_size : 0;
  if (!vs_code || !fs_code || vs_size < 4 || fs_size < 4) return NYBLER_ERROR_UNSUPPORTED;

  result = nybler_spirv_validate(vs_code, vs_size, NULL);
  if (result != NYBLER_OK) return result;
  result = nybler_spirv_validate(fs_code, fs_size, NULL);
  if (result != NYBLER_OK) return result;

  vkp = (NyblerVulkanPipeline *)calloc(1, sizeof(*vkp));
  if (!vkp) return NYBLER_ERROR_OUT_OF_MEMORY;
  vkp->color_format = nybler_vk_format(pipeline->targets[0].format);
  if (vkp->color_format == VK_FORMAT_UNDEFINED) { free(vkp); return NYBLER_ERROR_UNSUPPORTED; }

  memset(&sm_info, 0, sizeof(sm_info));
  sm_info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
  sm_info.codeSize = vs_size;
  sm_info.pCode = (const uint32_t *)vs_code;
  vr = vkCreateShaderModule(context->device, &sm_info, NULL, &vkp->vertex_module);
  if (vr != VK_SUCCESS) { free(vkp); return nybler_vk_result(vr); }
  sm_info.codeSize = fs_size;
  sm_info.pCode = (const uint32_t *)fs_code;
  vr = vkCreateShaderModule(context->device, &sm_info, NULL, &vkp->fragment_module);
  if (vr != VK_SUCCESS) { vkDestroyShaderModule(context->device, vkp->vertex_module, NULL); free(vkp); return nybler_vk_result(vr); }

  memset(&attachment, 0, sizeof(attachment));
  attachment.format = vkp->color_format;
  attachment.samples = nybler_vk_sample_count(pipeline->sample_count);
  attachment.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
  attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
  attachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
  attachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
  attachment.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
  attachment.finalLayout = VK_IMAGE_LAYOUT_GENERAL;

  memset(&color_ref, 0, sizeof(color_ref));
  color_ref.attachment = 0;
  color_ref.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

  memset(&resolve_attachment, 0, sizeof(resolve_attachment));
  resolve_attachment.format = vkp->color_format;
  resolve_attachment.samples = VK_SAMPLE_COUNT_1_BIT;
  resolve_attachment.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
  resolve_attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
  resolve_attachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
  resolve_attachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
  resolve_attachment.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
  resolve_attachment.finalLayout = VK_IMAGE_LAYOUT_GENERAL;
  memset(&resolve_ref, 0, sizeof(resolve_ref));
  resolve_ref.attachment = 1;
  resolve_ref.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

  memset(&depth_attachment_desc, 0, sizeof(depth_attachment_desc));
  if (pipeline->has_depth_stencil) {
    depth_attachment_desc.format = nybler_vk_format(
      pipeline->depth_stencil.format);
    depth_attachment_desc.samples =
      nybler_vk_sample_count(pipeline->sample_count);
    depth_attachment_desc.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
    depth_attachment_desc.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    depth_attachment_desc.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    depth_attachment_desc.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    depth_attachment_desc.initialLayout = VK_IMAGE_LAYOUT_GENERAL;
    depth_attachment_desc.finalLayout = VK_IMAGE_LAYOUT_GENERAL;
  }
  memset(&depth_ref, 0, sizeof(depth_ref));
  depth_ref.layout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

  memset(&subpass, 0, sizeof(subpass));
  subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
  subpass.colorAttachmentCount = 1;
  subpass.pColorAttachments = &color_ref;
  if (pipeline->sample_count == 4) subpass.pResolveAttachments = &resolve_ref;
  if (pipeline->has_depth_stencil) subpass.pDepthStencilAttachment = &depth_ref;

  memset(&rp_info, 0, sizeof(rp_info));
  rp_info.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
  rp_info.attachmentCount = 1 +
    (pipeline->sample_count == 4 ? 1 : 0) +
    (pipeline->has_depth_stencil ? 1 : 0);
  {
    size_t next_attachment = 0;
    VkAttachmentDescription *copies =
      (VkAttachmentDescription *)calloc(rp_info.attachmentCount,
        sizeof(*copies));
    if (!copies) {
      vkDestroyShaderModule(context->device, vkp->fragment_module, NULL);
      vkDestroyShaderModule(context->device, vkp->vertex_module, NULL);
      free(vkp);
      return NYBLER_ERROR_OUT_OF_MEMORY;
    }
    copies[next_attachment++] = attachment;
    if (pipeline->sample_count == 4) {
      copies[next_attachment++] = resolve_attachment;
    }
    if (pipeline->has_depth_stencil) {
      depth_ref.attachment = (uint32_t)next_attachment;
      copies[next_attachment++] = depth_attachment_desc;
    }
    rp_info.pAttachments = copies;
    /* vkCreateRenderPass reads the array synchronously. */
    vr = vkCreateRenderPass(context->device, &rp_info, NULL, &vkp->render_pass);
    free(copies);
  }
  if (vr != VK_SUCCESS) {
    vkDestroyShaderModule(context->device, vkp->fragment_module, NULL);
    vkDestroyShaderModule(context->device, vkp->vertex_module, NULL);
    free(vkp);
    return nybler_vk_result(vr);
  }

  memset(&layout_info, 0, sizeof(layout_info));
  layout_info.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
  if (pipeline->layout && pipeline->layout->backend) {
    NyblerVulkanBindGroupLayout *vkl = (NyblerVulkanBindGroupLayout *)pipeline->layout->backend;
    layout_info.setLayoutCount = 1;
    layout_info.pSetLayouts = &vkl->set_layout;
  }
  vr = vkCreatePipelineLayout(context->device, &layout_info, NULL, &vkp->layout);
  if (vr != VK_SUCCESS) {
    vkDestroyRenderPass(context->device, vkp->render_pass, NULL);
    vkDestroyShaderModule(context->device, vkp->fragment_module, NULL);
    vkDestroyShaderModule(context->device, vkp->vertex_module, NULL);
    free(vkp);
    return nybler_vk_result(vr);
  }

  memset(stages, 0, sizeof(stages));
  stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
  stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
  stages[0].module = vkp->vertex_module;
  stages[0].pName = pipeline->vertex_entry_point ? pipeline->vertex_entry_point : "main";
  stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
  stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
  stages[1].module = vkp->fragment_module;
  stages[1].pName = pipeline->fragment_entry_point ? pipeline->fragment_entry_point : "main";

  memset(&binding_desc, 0, sizeof(binding_desc));
  binding_desc.binding = 0;
  binding_desc.stride = pipeline->vertex_stride;
  binding_desc.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;

  if (pipeline->vertex_attribute_count > 0) {
    attrs = (VkVertexInputAttributeDescription *)calloc(pipeline->vertex_attribute_count, sizeof(VkVertexInputAttributeDescription));
    if (!attrs) {
      vkDestroyPipelineLayout(context->device, vkp->layout, NULL);
      vkDestroyRenderPass(context->device, vkp->render_pass, NULL);
      vkDestroyShaderModule(context->device, vkp->fragment_module, NULL);
      vkDestroyShaderModule(context->device, vkp->vertex_module, NULL);
      free(vkp);
      return NYBLER_ERROR_OUT_OF_MEMORY;
    }
    for (i = 0; i < pipeline->vertex_attribute_count; ++i) {
      attrs[i].location = pipeline->vertex_attributes[i].shader_location;
      attrs[i].binding = 0;
      attrs[i].format = nybler_vk_vertex_format(pipeline->vertex_attributes[i].format);
      attrs[i].offset = pipeline->vertex_attributes[i].offset;
      if (attrs[i].format == VK_FORMAT_UNDEFINED) {
        free(attrs);
        vkDestroyPipelineLayout(context->device, vkp->layout, NULL);
        vkDestroyRenderPass(context->device, vkp->render_pass, NULL);
        vkDestroyShaderModule(context->device, vkp->fragment_module, NULL);
        vkDestroyShaderModule(context->device, vkp->vertex_module, NULL);
        free(vkp);
        return NYBLER_ERROR_UNSUPPORTED;
      }
    }
  }

  memset(&vertex_input, 0, sizeof(vertex_input));
  vertex_input.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
  vertex_input.vertexBindingDescriptionCount = pipeline->vertex_attribute_count > 0 ? 1 : 0;
  vertex_input.pVertexBindingDescriptions = pipeline->vertex_attribute_count > 0 ? &binding_desc : NULL;
  vertex_input.vertexAttributeDescriptionCount = (uint32_t)pipeline->vertex_attribute_count;
  vertex_input.pVertexAttributeDescriptions = attrs;

  memset(&input_assembly, 0, sizeof(input_assembly));
  input_assembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
  input_assembly.topology = nybler_vk_topology(pipeline->topology);
  input_assembly.primitiveRestartEnable = VK_FALSE;

  memset(&viewport_state, 0, sizeof(viewport_state));
  viewport_state.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
  viewport_state.viewportCount = 1;
  viewport_state.scissorCount = 1;

  memset(&raster, 0, sizeof(raster));
  raster.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
  raster.polygonMode = VK_POLYGON_MODE_FILL;
  raster.cullMode = VK_CULL_MODE_NONE;
  raster.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
  raster.lineWidth = 1.0f;

  memset(&multisample, 0, sizeof(multisample));
  multisample.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
  multisample.rasterizationSamples = nybler_vk_sample_count(pipeline->sample_count);

  memset(&blend_attachment, 0, sizeof(blend_attachment));
  blend_attachment.blendEnable = VK_FALSE;
  blend_attachment.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                                    VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;

  memset(&blend, 0, sizeof(blend));
  blend.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
  blend.attachmentCount = 1;
  blend.pAttachments = &blend_attachment;

  memset(&depth_stencil, 0, sizeof(depth_stencil));
  depth_stencil.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
  depth_stencil.depthTestEnable =
    pipeline->has_depth_stencil ? VK_TRUE : VK_FALSE;
  depth_stencil.depthWriteEnable =
    pipeline->has_depth_stencil && pipeline->depth_stencil.depth_write_enabled
      ? VK_TRUE : VK_FALSE;
  depth_stencil.depthCompareOp = pipeline->has_depth_stencil
    ? nybler_vk_compare(pipeline->depth_stencil.depth_compare)
    : VK_COMPARE_OP_ALWAYS;
  if (pipeline->has_depth_stencil && pipeline->depth_stencil.stencil_enabled) {
    const NyblerDepthStencilState *state = &pipeline->depth_stencil;
    depth_stencil.stencilTestEnable = VK_TRUE;
    depth_stencil.front.failOp = nybler_vk_stencil_op(state->front.fail_op);
    depth_stencil.front.passOp = nybler_vk_stencil_op(state->front.pass_op);
    depth_stencil.front.depthFailOp = nybler_vk_stencil_op(state->front.depth_fail_op);
    depth_stencil.front.compareOp = nybler_vk_compare(state->front.compare);
    depth_stencil.front.compareMask = state->stencil_read_mask;
    depth_stencil.front.writeMask = state->stencil_write_mask;
    depth_stencil.back = depth_stencil.front;
    depth_stencil.back.failOp = nybler_vk_stencil_op(state->back.fail_op);
    depth_stencil.back.passOp = nybler_vk_stencil_op(state->back.pass_op);
    depth_stencil.back.depthFailOp = nybler_vk_stencil_op(state->back.depth_fail_op);
    depth_stencil.back.compareOp = nybler_vk_compare(state->back.compare);
  }

  memset(&dynamic_state, 0, sizeof(dynamic_state));
  dynamic_state.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
  dynamic_state.dynamicStateCount = 2;
  dynamic_state.pDynamicStates = dynamic_states;

  memset(&gp_info, 0, sizeof(gp_info));
  gp_info.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
  gp_info.stageCount = 2;
  gp_info.pStages = stages;
  gp_info.pVertexInputState = &vertex_input;
  gp_info.pInputAssemblyState = &input_assembly;
  gp_info.pViewportState = &viewport_state;
  gp_info.pRasterizationState = &raster;
  gp_info.pMultisampleState = &multisample;
  gp_info.pDepthStencilState = &depth_stencil;
  gp_info.pColorBlendState = &blend;
  gp_info.pDynamicState = &dynamic_state;
  gp_info.layout = vkp->layout;
  gp_info.renderPass = vkp->render_pass;
  gp_info.subpass = 0;

  if (pipeline->cache && pipeline->cache->backend) {
    NyblerVulkanPipelineCache *vkc =
      (NyblerVulkanPipelineCache *)pipeline->cache->backend;
    vkcache = vkc->cache;
  }
  vr = vkCreateGraphicsPipelines(context->device, vkcache, 1, &gp_info, NULL, &vkp->pipeline);
  free(attrs);
  if (vr != VK_SUCCESS) {
    vkDestroyPipelineLayout(context->device, vkp->layout, NULL);
    vkDestroyRenderPass(context->device, vkp->render_pass, NULL);
    vkDestroyShaderModule(context->device, vkp->fragment_module, NULL);
    vkDestroyShaderModule(context->device, vkp->vertex_module, NULL);
    free(vkp);
    return nybler_vk_result(vr);
  }

  pipeline->backend = vkp;
  return NYBLER_OK;
}

void nybler_vulkan_destroy_pipeline(NyblerRenderPipeline *pipeline) {
  NyblerVulkanContext *context;
  NyblerVulkanPipeline *vkp;
  if (!pipeline || !pipeline->backend) return;
  context = nybler_vk_context(pipeline->device);
  vkp = (NyblerVulkanPipeline *)pipeline->backend;
  if (context) {
    if (vkp->pipeline) vkDestroyPipeline(context->device, vkp->pipeline, NULL);
    if (vkp->layout) vkDestroyPipelineLayout(context->device, vkp->layout, NULL);
    if (vkp->render_pass) vkDestroyRenderPass(context->device, vkp->render_pass, NULL);
    if (vkp->fragment_module) vkDestroyShaderModule(context->device, vkp->fragment_module, NULL);
    if (vkp->vertex_module) vkDestroyShaderModule(context->device, vkp->vertex_module, NULL);
  }
  free(vkp);
  pipeline->backend = NULL;
}

NyblerResult nybler_vulkan_create_compute_pipeline(
  NyblerDevice *device,
  NyblerComputePipeline *pipeline
) {
  NyblerVulkanContext *context = nybler_vk_context(device);
  NyblerVulkanComputePipeline *vkp;
  VkShaderModuleCreateInfo module_info;
  VkPipelineLayoutCreateInfo layout_info;
  VkDescriptorSetLayout set_layouts[1];
  VkComputePipelineCreateInfo pipeline_info;
  VkResult vr;

  if (!device || !pipeline || !pipeline->module) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  if (!context) return NYBLER_ERROR_BACKEND_UNAVAILABLE;
  if (!context->compute_supported) return NYBLER_ERROR_UNSUPPORTED;
  if (pipeline->module->code_size == 0 ||
      pipeline->module->code_size % sizeof(uint32_t) != 0) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }

  vkp = (NyblerVulkanComputePipeline *)calloc(1, sizeof(*vkp));
  if (!vkp) return NYBLER_ERROR_OUT_OF_MEMORY;

  memset(&layout_info, 0, sizeof(layout_info));
  layout_info.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
  if (pipeline->layout && pipeline->layout->backend) {
    NyblerVulkanBindGroupLayout *vkl =
      (NyblerVulkanBindGroupLayout *)pipeline->layout->backend;
    set_layouts[0] = vkl->set_layout;
    layout_info.setLayoutCount = 1;
    layout_info.pSetLayouts = set_layouts;
  }
  vr = vkCreatePipelineLayout(context->device, &layout_info, NULL, &vkp->layout);
  if (vr != VK_SUCCESS) {
    free(vkp);
    return nybler_vk_result(vr);
  }

  memset(&module_info, 0, sizeof(module_info));
  module_info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
  module_info.codeSize = pipeline->module->code_size;
  module_info.pCode = (const uint32_t *)pipeline->module->code;
  vr = vkCreateShaderModule(context->device, &module_info, NULL, &vkp->module);
  if (vr != VK_SUCCESS) {
    vkDestroyPipelineLayout(context->device, vkp->layout, NULL);
    free(vkp);
    return nybler_vk_result(vr);
  }

  memset(&pipeline_info, 0, sizeof(pipeline_info));
  pipeline_info.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
  pipeline_info.layout = vkp->layout;
  pipeline_info.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
  pipeline_info.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
  pipeline_info.stage.module = vkp->module;
  pipeline_info.stage.pName = pipeline->entry_point;
  vr = vkCreateComputePipelines(
    context->device, VK_NULL_HANDLE, 1, &pipeline_info, NULL, &vkp->pipeline);
  if (vr != VK_SUCCESS) {
    vkDestroyShaderModule(context->device, vkp->module, NULL);
    vkDestroyPipelineLayout(context->device, vkp->layout, NULL);
    free(vkp);
    return nybler_vk_result(vr);
  }

  pipeline->backend = vkp;
  return NYBLER_OK;
}

void nybler_vulkan_destroy_compute_pipeline(NyblerComputePipeline *pipeline) {
  NyblerVulkanContext *context;
  NyblerVulkanComputePipeline *vkp;

  if (!pipeline || !pipeline->backend) return;
  context = nybler_vk_context(pipeline->device);
  vkp = (NyblerVulkanComputePipeline *)pipeline->backend;
  if (context) {
    if (vkp->pipeline) vkDestroyPipeline(context->device, vkp->pipeline, NULL);
    if (vkp->module) vkDestroyShaderModule(context->device, vkp->module, NULL);
    if (vkp->layout) vkDestroyPipelineLayout(context->device, vkp->layout, NULL);
  }
  free(vkp);
  pipeline->backend = NULL;
}

static VkAttachmentLoadOp nybler_vk_load_op(NyblerLoadOp op) {
  switch (op) {
  case NYBLER_LOAD_OP_CLEAR: return VK_ATTACHMENT_LOAD_OP_CLEAR;
  case NYBLER_LOAD_OP_DONT_CARE: return VK_ATTACHMENT_LOAD_OP_DONT_CARE;
  case NYBLER_LOAD_OP_LOAD:
  default: return VK_ATTACHMENT_LOAD_OP_LOAD;
  }
}

static VkAttachmentStoreOp nybler_vk_store_op(NyblerStoreOp op) {
  switch (op) {
  case NYBLER_STORE_OP_DISCARD: return VK_ATTACHMENT_STORE_OP_DONT_CARE;
  case NYBLER_STORE_OP_STORE:
  default: return VK_ATTACHMENT_STORE_OP_STORE;
  }
}

NyblerResult nybler_vulkan_execute(NyblerDevice *device, size_t command_count, NyblerCommandBuffer *const *command_buffers) {
  NyblerVulkanContext *context = nybler_vk_context(device);
  VkCommandBuffer cmd = VK_NULL_HANDLE;
  NyblerResult result = NYBLER_OK;
  VkResult vr;
  size_t bi, ci;
  NyblerVulkanPipeline *current_pipeline = NULL;
  NyblerRenderPipeline *current_pipeline_obj = NULL;
  NyblerBindGroup *current_bind_group = NULL;
  uint32_t current_bind_group_index = 0;
  NyblerBuffer *current_vertex_buffer = NULL;
  uint64_t current_vertex_offset = 0;
  uint32_t current_vertex_slot = 0;
  NyblerVulkanComputePipeline *current_compute_pipeline = NULL;
  NyblerBindGroup *current_compute_bind_group = NULL;
  uint32_t current_compute_bind_group_index = 0;
  int in_render_pass = 0;
  int in_compute_pass = 0;
  VkFramebuffer temp_framebuffer = VK_NULL_HANDLE;
  VkRenderPass temp_render_pass = VK_NULL_HANDLE;
  VkAttachmentDescription *ex_attachments = NULL;
  VkAttachmentReference *ex_color_refs = NULL;
  VkAttachmentReference *ex_resolve_refs = NULL;
  VkClearValue *ex_clear_values = NULL;
  VkImageView *ex_framebuffer_views = NULL;
  uint32_t rp_width = 0, rp_height = 0;

  if (!device || !context) return NYBLER_ERROR_BACKEND_UNAVAILABLE;
  if (command_count > 0 && !command_buffers) return NYBLER_ERROR_INVALID_ARGUMENT;

  result = nybler_vk_begin_single_use(context, &cmd);
  if (result != NYBLER_OK) return result;

  for (bi = 0; bi < command_count; ++bi) {
    NyblerCommandBuffer *cb = command_buffers[bi];
    if (!cb) { result = NYBLER_ERROR_INVALID_ARGUMENT; goto done; }
    for (ci = 0; ci < cb->command_count; ++ci) {
      NyblerCommand *command = &cb->commands[ci];
      switch (command->kind) {
      case NYBLER_COMMAND_BEGIN_RENDER_PASS: {
        NyblerRenderPassColorAttachment *att;
        NyblerVulkanTexture *tex;
        VkAttachmentDescription attachment;
        VkAttachmentReference color_ref;
        VkSubpassDescription subpass;
        VkRenderPassCreateInfo rp_info;
        VkFramebufferCreateInfo fb_info;
        VkClearValue clear_value;
        VkRenderPassBeginInfo begin_info;

        if (in_render_pass || in_compute_pass) { result = NYBLER_ERROR_INVALID_ARGUMENT; goto done; }
        if (command->data.render_pass.attachment_count != 1) { result = NYBLER_ERROR_UNSUPPORTED; goto done; }
        att = &command->data.render_pass.attachments[0];
        tex = att->texture ? (NyblerVulkanTexture *)att->texture->backend : NULL;
        if (!tex || !tex->view) { result = NYBLER_ERROR_UNSUPPORTED; goto done; }

        memset(&attachment, 0, sizeof(attachment));
        attachment.format = tex->format;
        attachment.samples = VK_SAMPLE_COUNT_1_BIT;
        attachment.loadOp = nybler_vk_load_op(att->load_op);
        attachment.storeOp = nybler_vk_store_op(att->store_op);
        attachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        attachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        attachment.initialLayout = (att->load_op == NYBLER_LOAD_OP_LOAD)
          ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_UNDEFINED;
        attachment.finalLayout = VK_IMAGE_LAYOUT_GENERAL;
        memset(&color_ref, 0, sizeof(color_ref));
        color_ref.attachment = 0;
        color_ref.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        memset(&subpass, 0, sizeof(subpass));
        subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        subpass.colorAttachmentCount = 1;
        subpass.pColorAttachments = &color_ref;
        memset(&rp_info, 0, sizeof(rp_info));
        rp_info.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
        rp_info.attachmentCount = 1;
        rp_info.pAttachments = &attachment;
        rp_info.subpassCount = 1;
        rp_info.pSubpasses = &subpass;
        vr = vkCreateRenderPass(context->device, &rp_info, NULL, &temp_render_pass);
        if (vr != VK_SUCCESS) { result = nybler_vk_result(vr); goto done; }

        memset(&fb_info, 0, sizeof(fb_info));
        fb_info.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
        fb_info.renderPass = temp_render_pass;
        fb_info.attachmentCount = 1;
        fb_info.pAttachments = &tex->view;
        fb_info.width = tex->width;
        fb_info.height = tex->height;
        fb_info.layers = 1;
        vr = vkCreateFramebuffer(context->device, &fb_info, NULL, &temp_framebuffer);
        if (vr != VK_SUCCESS) { result = nybler_vk_result(vr); goto done; }

        memset(&clear_value, 0, sizeof(clear_value));
        clear_value.color.float32[0] = att->clear_value.r;
        clear_value.color.float32[1] = att->clear_value.g;
        clear_value.color.float32[2] = att->clear_value.b;
        clear_value.color.float32[3] = att->clear_value.a;

        memset(&begin_info, 0, sizeof(begin_info));
        begin_info.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
        begin_info.renderPass = temp_render_pass;
        begin_info.framebuffer = temp_framebuffer;
        begin_info.renderArea.offset.x = 0;
        begin_info.renderArea.offset.y = 0;
        begin_info.renderArea.extent.width = tex->width;
        begin_info.renderArea.extent.height = tex->height;
        begin_info.clearValueCount = 1;
        begin_info.pClearValues = &clear_value;
        vkCmdBeginRenderPass(cmd, &begin_info, VK_SUBPASS_CONTENTS_INLINE);
        in_render_pass = 1;
        rp_width = tex->width;
        rp_height = tex->height;
        current_pipeline = NULL;
        current_pipeline_obj = NULL;
        current_bind_group = NULL;
        current_bind_group_index = 0;
        current_vertex_buffer = NULL;
        current_vertex_offset = 0;
        current_vertex_slot = 0;
        break;
      }
      case NYBLER_COMMAND_BEGIN_RENDER_PASS_EX: {
        const size_t color_count =
          command->data.render_pass_ex.attachment_count;
        const NyblerRenderPassColorAttachmentEx *color_attachments =
          command->data.render_pass_ex.attachments;
        const NyblerRenderPassDepthStencilAttachment *depth_attachment =
          command->data.render_pass_ex.depth_stencil;
        size_t attachment_index = 0;
        size_t i;
        uint32_t sample_count = 0;
        uint32_t framebuffer_layers = 1;
        int has_resolve = 0;
        VkSubpassDescription subpass;
        VkRenderPassCreateInfo rp_info;
        VkFramebufferCreateInfo fb_info;
        VkRenderPassBeginInfo begin_info;
        VkAttachmentReference depth_ref;

        if (in_render_pass || in_compute_pass || !color_attachments ||
            color_count == 0) {
          result = NYBLER_ERROR_INVALID_ARGUMENT; goto done;
        }

        ex_attachments = (VkAttachmentDescription *)calloc(
          color_count * 2 + 1, sizeof(*ex_attachments));
        ex_color_refs = (VkAttachmentReference *)calloc(
          color_count, sizeof(*ex_color_refs));
        ex_resolve_refs = (VkAttachmentReference *)calloc(
          color_count, sizeof(*ex_resolve_refs));
        ex_clear_values = (VkClearValue *)calloc(
          color_count * 2 + 1, sizeof(*ex_clear_values));
        ex_framebuffer_views = (VkImageView *)calloc(
          color_count * 2 + 1, sizeof(*ex_framebuffer_views));
        if (!ex_attachments || !ex_color_refs || !ex_resolve_refs ||
            !ex_clear_values || !ex_framebuffer_views) {
          result = NYBLER_ERROR_OUT_OF_MEMORY; goto done;
        }

        for (i = 0; i < color_count; ++i) {
          const NyblerRenderPassColorAttachmentEx *att = &color_attachments[i];
          NyblerVulkanTextureView *color_view = att->view
            ? (NyblerVulkanTextureView *)att->view->backend : NULL;
          NyblerVulkanTexture *color_texture = att->view && att->view->texture
            ? (NyblerVulkanTexture *)att->view->texture->backend : NULL;

          if (!color_view || !color_texture || !color_view->view) {
            result = NYBLER_ERROR_UNSUPPORTED; goto done;
          }
          if (sample_count == 0) {
            sample_count = color_texture->sample_count;
            rp_width = nybler_vk_mip_size(
              color_texture->width, att->view->descriptor.base_mip_level);
            rp_height = nybler_vk_mip_size(
              color_texture->height, att->view->descriptor.base_mip_level);
            framebuffer_layers = color_view->array_layer_count
              ? color_view->array_layer_count : 1;
          }
          if (color_texture->sample_count != sample_count) {
            result = NYBLER_ERROR_INVALID_ARGUMENT; goto done;
          }

          memset(&ex_attachments[attachment_index], 0,
            sizeof(ex_attachments[attachment_index]));
          ex_attachments[attachment_index].format = color_view->format;
          ex_attachments[attachment_index].samples =
            nybler_vk_sample_count(sample_count);
          ex_attachments[attachment_index].loadOp = nybler_vk_load_op(att->load_op);
          ex_attachments[attachment_index].storeOp = nybler_vk_store_op(att->store_op);
          ex_attachments[attachment_index].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
          ex_attachments[attachment_index].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
          ex_attachments[attachment_index].initialLayout =
            att->load_op == NYBLER_LOAD_OP_LOAD
              ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_UNDEFINED;
          ex_attachments[attachment_index].finalLayout = VK_IMAGE_LAYOUT_GENERAL;
          ex_color_refs[i].attachment = (uint32_t)attachment_index;
          ex_color_refs[i].layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
          ex_framebuffer_views[attachment_index] = color_view->view;
          ex_clear_values[attachment_index].color.float32[0] = att->clear_value.r;
          ex_clear_values[attachment_index].color.float32[1] = att->clear_value.g;
          ex_clear_values[attachment_index].color.float32[2] = att->clear_value.b;
          ex_clear_values[attachment_index].color.float32[3] = att->clear_value.a;
          ++attachment_index;

          if (att->resolve_view) {
            NyblerVulkanTextureView *resolve_view =
              (NyblerVulkanTextureView *)att->resolve_view->backend;
            if (!resolve_view || !resolve_view->view) {
              result = NYBLER_ERROR_UNSUPPORTED; goto done;
            }
            memset(&ex_attachments[attachment_index], 0,
              sizeof(ex_attachments[attachment_index]));
            ex_attachments[attachment_index].format = resolve_view->format;
            ex_attachments[attachment_index].samples = VK_SAMPLE_COUNT_1_BIT;
            ex_attachments[attachment_index].loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
            ex_attachments[attachment_index].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
            ex_attachments[attachment_index].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
            ex_attachments[attachment_index].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
            ex_attachments[attachment_index].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
            ex_attachments[attachment_index].finalLayout = VK_IMAGE_LAYOUT_GENERAL;
            ex_resolve_refs[i].attachment = (uint32_t)attachment_index;
            ex_resolve_refs[i].layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            ex_framebuffer_views[attachment_index] = resolve_view->view;
            has_resolve = 1;
            ++attachment_index;
          }
        }

        memset(&depth_ref, 0, sizeof(depth_ref));
        if (depth_attachment) {
          NyblerVulkanTextureView *depth_view = depth_attachment->view
            ? (NyblerVulkanTextureView *)depth_attachment->view->backend : NULL;
          if (!depth_view || !depth_view->view) {
            result = NYBLER_ERROR_UNSUPPORTED; goto done;
          }
          memset(&ex_attachments[attachment_index], 0,
            sizeof(ex_attachments[attachment_index]));
          ex_attachments[attachment_index].format = depth_view->format;
          ex_attachments[attachment_index].samples =
            nybler_vk_sample_count(sample_count);
          ex_attachments[attachment_index].loadOp =
            nybler_vk_load_op(depth_attachment->depth_load_op);
          ex_attachments[attachment_index].storeOp =
            nybler_vk_store_op(depth_attachment->depth_store_op);
          ex_attachments[attachment_index].stencilLoadOp =
            nybler_vk_load_op(depth_attachment->stencil_load_op);
          ex_attachments[attachment_index].stencilStoreOp =
            nybler_vk_store_op(depth_attachment->stencil_store_op);
          ex_attachments[attachment_index].initialLayout = VK_IMAGE_LAYOUT_GENERAL;
          ex_attachments[attachment_index].finalLayout = VK_IMAGE_LAYOUT_GENERAL;
          depth_ref.attachment = (uint32_t)attachment_index;
          depth_ref.layout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
          ex_framebuffer_views[attachment_index] = depth_view->view;
          ex_clear_values[attachment_index].depthStencil.depth =
            depth_attachment->depth_clear_value;
          ex_clear_values[attachment_index].depthStencil.stencil =
            depth_attachment->stencil_clear_value;
          ++attachment_index;
        }

        memset(&subpass, 0, sizeof(subpass));
        subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        subpass.colorAttachmentCount = (uint32_t)color_count;
        subpass.pColorAttachments = ex_color_refs;
        subpass.pResolveAttachments = has_resolve ? ex_resolve_refs : NULL;
        if (depth_attachment) subpass.pDepthStencilAttachment = &depth_ref;

        memset(&rp_info, 0, sizeof(rp_info));
        rp_info.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
        rp_info.attachmentCount = (uint32_t)attachment_index;
        rp_info.pAttachments = ex_attachments;
        rp_info.subpassCount = 1;
        rp_info.pSubpasses = &subpass;
        vr = vkCreateRenderPass(context->device, &rp_info, NULL, &temp_render_pass);
        if (vr != VK_SUCCESS) { result = nybler_vk_result(vr); goto done; }

        memset(&fb_info, 0, sizeof(fb_info));
        fb_info.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
        fb_info.renderPass = temp_render_pass;
        fb_info.attachmentCount = (uint32_t)attachment_index;
        fb_info.pAttachments = ex_framebuffer_views;
        fb_info.width = rp_width;
        fb_info.height = rp_height;
        fb_info.layers = framebuffer_layers;
        vr = vkCreateFramebuffer(context->device, &fb_info, NULL, &temp_framebuffer);
        if (vr != VK_SUCCESS) { result = nybler_vk_result(vr); goto done; }

        memset(&begin_info, 0, sizeof(begin_info));
        begin_info.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
        begin_info.renderPass = temp_render_pass;
        begin_info.framebuffer = temp_framebuffer;
        begin_info.renderArea.extent.width = rp_width;
        begin_info.renderArea.extent.height = rp_height;
        begin_info.clearValueCount = (uint32_t)attachment_index;
        begin_info.pClearValues = ex_clear_values;
        vkCmdBeginRenderPass(cmd, &begin_info, VK_SUBPASS_CONTENTS_INLINE);
        in_render_pass = 1;
        current_pipeline = NULL;
        current_pipeline_obj = NULL;
        current_bind_group = NULL;
        current_bind_group_index = 0;
        current_vertex_buffer = NULL;
        current_vertex_offset = 0;
        current_vertex_slot = 0;
        break;
      }
      case NYBLER_COMMAND_END_RENDER_PASS:
        if (in_render_pass) {
          vkCmdEndRenderPass(cmd);
          in_render_pass = 0;
        }
        if (temp_framebuffer) { vkDestroyFramebuffer(context->device, temp_framebuffer, NULL); temp_framebuffer = VK_NULL_HANDLE; }
        if (temp_render_pass) { vkDestroyRenderPass(context->device, temp_render_pass, NULL); temp_render_pass = VK_NULL_HANDLE; }
        free(ex_attachments); ex_attachments = NULL;
        free(ex_color_refs); ex_color_refs = NULL;
        free(ex_resolve_refs); ex_resolve_refs = NULL;
        free(ex_clear_values); ex_clear_values = NULL;
        free(ex_framebuffer_views); ex_framebuffer_views = NULL;
        current_pipeline = NULL;
        current_pipeline_obj = NULL;
        break;
      case NYBLER_COMMAND_SET_PIPELINE:
        current_pipeline_obj = command->data.set_pipeline.pipeline;
        current_pipeline = current_pipeline_obj ? (NyblerVulkanPipeline *)current_pipeline_obj->backend : NULL;
        if (in_render_pass && current_pipeline) {
          VkViewport viewport;
          VkRect2D scissor;
          vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, current_pipeline->pipeline);
          memset(&viewport, 0, sizeof(viewport));
          viewport.x = 0.0f; viewport.y = 0.0f;
          viewport.width = (float)rp_width;
          viewport.height = (float)rp_height;
          viewport.minDepth = 0.0f; viewport.maxDepth = 1.0f;
          vkCmdSetViewport(cmd, 0, 1, &viewport);
          memset(&scissor, 0, sizeof(scissor));
          scissor.extent.width = rp_width;
          scissor.extent.height = rp_height;
          vkCmdSetScissor(cmd, 0, 1, &scissor);
          if (current_bind_group && current_bind_group->backend) {
            NyblerVulkanBindGroup *vkg = (NyblerVulkanBindGroup *)current_bind_group->backend;
            if (vkg->set) {
              vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, current_pipeline->layout,
                current_bind_group_index, 1, &vkg->set, 0, NULL);
            }
          }
          if (current_vertex_buffer && current_vertex_buffer->backend) {
            NyblerVulkanBuffer *vkbuf = (NyblerVulkanBuffer *)current_vertex_buffer->backend;
            VkDeviceSize offsets[1] = { (VkDeviceSize)current_vertex_offset };
            vkCmdBindVertexBuffers(cmd, current_vertex_slot, 1, &vkbuf->buffer, offsets);
          }
        }
        break;
      case NYBLER_COMMAND_SET_BIND_GROUP:
        current_bind_group = command->data.set_bind_group.group;
        current_bind_group_index = command->data.set_bind_group.index;
        if (in_render_pass && current_pipeline && current_bind_group && current_bind_group->backend) {
          NyblerVulkanBindGroup *vkg = (NyblerVulkanBindGroup *)current_bind_group->backend;
          if (vkg->set) {
            vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, current_pipeline->layout,
              current_bind_group_index, 1, &vkg->set, 0, NULL);
          }
        }
        break;
      case NYBLER_COMMAND_SET_VERTEX_BUFFER:
        current_vertex_buffer = command->data.set_vertex_buffer.buffer;
        current_vertex_offset = command->data.set_vertex_buffer.offset;
        current_vertex_slot = command->data.set_vertex_buffer.slot;
        if (in_render_pass && current_vertex_buffer && current_vertex_buffer->backend) {
          NyblerVulkanBuffer *vkbuf = (NyblerVulkanBuffer *)current_vertex_buffer->backend;
          VkDeviceSize offsets[1] = { (VkDeviceSize)current_vertex_offset };
          vkCmdBindVertexBuffers(cmd, current_vertex_slot, 1, &vkbuf->buffer, offsets);
        }
        break;
      case NYBLER_COMMAND_DRAW:
        if (in_render_pass && current_pipeline) {
          uint32_t instance_count = command->data.draw.instance_count ? command->data.draw.instance_count : 1;
          vkCmdDraw(cmd, command->data.draw.vertex_count, instance_count,
            command->data.draw.first_vertex, command->data.draw.first_instance);
        }
        break;
      case NYBLER_COMMAND_BEGIN_COMPUTE_PASS:
        if (in_render_pass || in_compute_pass) {
          result = NYBLER_ERROR_INVALID_ARGUMENT; goto done;
        }
        in_compute_pass = 1;
        current_compute_pipeline = NULL;
        current_compute_bind_group = NULL;
        current_compute_bind_group_index = 0;
        break;
      case NYBLER_COMMAND_END_COMPUTE_PASS:
        if (!in_compute_pass) {
          result = NYBLER_ERROR_INVALID_ARGUMENT; goto done;
        }
        in_compute_pass = 0;
        current_compute_pipeline = NULL;
        current_compute_bind_group = NULL;
        break;
      case NYBLER_COMMAND_SET_COMPUTE_PIPELINE:
        current_compute_pipeline = command->data.set_compute_pipeline.pipeline
          ? (NyblerVulkanComputePipeline *)
              command->data.set_compute_pipeline.pipeline->backend
          : NULL;
        if (!current_compute_pipeline) {
          result = NYBLER_ERROR_UNSUPPORTED; goto done;
        }
        break;
      case NYBLER_COMMAND_SET_COMPUTE_BIND_GROUP:
        if (command->data.set_compute_bind_group.index != 0) {
          result = NYBLER_ERROR_INVALID_ARGUMENT; goto done;
        }
        current_compute_bind_group = command->data.set_compute_bind_group.group;
        current_compute_bind_group_index = 0;
        break;
      case NYBLER_COMMAND_DISPATCH: {
        VkMemoryBarrier barrier;

        if (!in_compute_pass || !current_compute_pipeline) {
          result = NYBLER_ERROR_INVALID_ARGUMENT; goto done;
        }

        /* A global memory barrier covers storage buffers and storage images.
         * A VkBufferMemoryBarrier would require a concrete buffer handle, which
         * this command stream does not track. Including the compute stage on
         * the source side also orders consecutive dispatches that touch the
         * same storage resource. */
        memset(&barrier, 0, sizeof(barrier));
        barrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
        barrier.srcAccessMask = VK_ACCESS_HOST_WRITE_BIT |
          VK_ACCESS_TRANSFER_WRITE_BIT | VK_ACCESS_SHADER_WRITE_BIT;
        barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT;
        vkCmdPipelineBarrier(cmd,
          VK_PIPELINE_STAGE_HOST_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT |
            VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
          VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
          0, 1, &barrier, 0, NULL, 0, NULL);

        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE,
          current_compute_pipeline->pipeline);
        if (current_compute_bind_group && current_compute_bind_group->backend) {
          NyblerVulkanBindGroup *vkg =
            (NyblerVulkanBindGroup *)current_compute_bind_group->backend;
          if (vkg->set) {
            vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE,
              current_compute_pipeline->layout,
              current_compute_bind_group_index, 1, &vkg->set, 0, NULL);
          }
        }
        vkCmdDispatch(cmd,
          command->data.dispatch.workgroup_count_x,
          command->data.dispatch.workgroup_count_y,
          command->data.dispatch.workgroup_count_z);

        memset(&barrier, 0, sizeof(barrier));
        barrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
        barrier.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
        barrier.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_HOST_READ_BIT;
        vkCmdPipelineBarrier(cmd,
          VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
          VK_PIPELINE_STAGE_TRANSFER_BIT | VK_PIPELINE_STAGE_HOST_BIT,
          0, 1, &barrier, 0, NULL, 0, NULL);
        break;
      }
      case NYBLER_COMMAND_COPY_BUFFER_TO_BUFFER: {
        NyblerBuffer *source = command->data.copy_buffer_to_buffer.source;
        NyblerBuffer *destination = command->data.copy_buffer_to_buffer.destination;
        NyblerVulkanBuffer *vk_source;
        NyblerVulkanBuffer *vk_destination;
        VkBufferCopy region;

        if (in_render_pass || in_compute_pass) {
          result = NYBLER_ERROR_INVALID_ARGUMENT; goto done;
        }
        vk_source = source ? (NyblerVulkanBuffer *)source->backend : NULL;
        vk_destination = destination
          ? (NyblerVulkanBuffer *)destination->backend : NULL;
        if (!vk_source || !vk_destination || !destination->data) {
          result = NYBLER_ERROR_UNSUPPORTED; goto done;
        }

        if (cmd != VK_NULL_HANDLE) {
          result = nybler_vk_submit_and_wait(context, cmd);
          cmd = VK_NULL_HANDLE;
          if (result != NYBLER_OK) goto done;
        }
        result = nybler_vk_begin_single_use(context, &cmd);
        if (result != NYBLER_OK) goto done;
        memset(&region, 0, sizeof(region));
        region.srcOffset =
          (VkDeviceSize)command->data.copy_buffer_to_buffer.source_offset;
        region.dstOffset =
          (VkDeviceSize)command->data.copy_buffer_to_buffer.destination_offset;
        region.size = (VkDeviceSize)command->data.copy_buffer_to_buffer.size;
        vkCmdCopyBuffer(cmd, vk_source->buffer, vk_destination->buffer,
          1, &region);
        result = nybler_vk_submit_and_wait(context, cmd);
        cmd = VK_NULL_HANDLE;
        if (result != NYBLER_OK) goto done;

        result = nybler_vk_readback_buffer(context, vk_destination,
          (VkDeviceSize)command->data.copy_buffer_to_buffer.destination_offset,
          destination->data +
            command->data.copy_buffer_to_buffer.destination_offset,
          (size_t)command->data.copy_buffer_to_buffer.size);
        if (result != NYBLER_OK) goto done;
        result = nybler_vk_begin_single_use(context, &cmd);
        break;
      }
      case NYBLER_COMMAND_COPY_TEXTURE_TO_BUFFER: {
        NyblerTexture *src_tex = command->data.copy_texture_to_buffer.source.texture;
        NyblerBuffer *dst_buf = command->data.copy_texture_to_buffer.destination.buffer;
        NyblerVulkanTexture *vktex = src_tex ? (NyblerVulkanTexture *)src_tex->backend : NULL;
        NyblerVulkanBuffer *vkdst = dst_buf ? (NyblerVulkanBuffer *)dst_buf->backend : NULL;
        NyblerExtent3D size = command->data.copy_texture_to_buffer.size;
        uint32_t bpp;
        VkDeviceSize staging_size;
        NyblerVulkanBuffer staging;
        VkBufferImageCopy region;
        void *mapped = NULL;
        uint32_t row;
        uint32_t layer;

        if (in_render_pass || in_compute_pass) { result = NYBLER_ERROR_INVALID_ARGUMENT; goto done; }
        if (!vktex || !vkdst) { result = NYBLER_ERROR_UNSUPPORTED; goto done; }
        bpp = nybler_vk_bytes_per_pixel(vktex->format);
        if (bpp == 0) { result = NYBLER_ERROR_UNSUPPORTED; goto done; }
        staging_size = (VkDeviceSize)size.width * size.height *
          size.depth_or_array_layers * bpp;
        memset(&staging, 0, sizeof(staging));
        result = nybler_vk_create_buffer_object(context, staging_size, VK_BUFFER_USAGE_TRANSFER_DST_BIT,
          VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, &staging);
        if (result != NYBLER_OK) goto done;

        nybler_vk_transition_image_range(
          cmd, vktex->image, VK_IMAGE_LAYOUT_GENERAL,
          VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, vktex->aspect_mask,
          command->data.copy_texture_to_buffer.source.mip_level, 1,
          command->data.copy_texture_to_buffer.source.origin.z,
          size.depth_or_array_layers);
        memset(&region, 0, sizeof(region));
        region.imageSubresource.aspectMask = vktex->aspect_mask;
        region.imageSubresource.mipLevel = command->data.copy_texture_to_buffer.source.mip_level;
        region.imageSubresource.baseArrayLayer = command->data.copy_texture_to_buffer.source.origin.z;
        region.imageSubresource.layerCount = size.depth_or_array_layers;
        region.imageOffset.x = (int32_t)command->data.copy_texture_to_buffer.source.origin.x;
        region.imageOffset.y = (int32_t)command->data.copy_texture_to_buffer.source.origin.y;
        region.imageOffset.z = 0;
        region.imageExtent.width = size.width;
        region.imageExtent.height = size.height;
        region.imageExtent.depth = 1;
        vkCmdCopyImageToBuffer(cmd, vktex->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, staging.buffer, 1, &region);
        nybler_vk_transition_image_range(
          cmd, vktex->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
          VK_IMAGE_LAYOUT_GENERAL, vktex->aspect_mask,
          command->data.copy_texture_to_buffer.source.mip_level, 1,
          command->data.copy_texture_to_buffer.source.origin.z,
          size.depth_or_array_layers);

        /* Submit to make staging readable, then copy to CPU buffer. */
        result = nybler_vk_submit_and_wait(context, cmd);
        cmd = VK_NULL_HANDLE;
        if (result != NYBLER_OK) { nybler_vk_destroy_buffer_object(context, &staging); goto done; }
        vr = vkMapMemory(context->device, staging.memory, 0, staging_size, 0, &mapped);
        if (vr != VK_SUCCESS) { nybler_vk_destroy_buffer_object(context, &staging); result = nybler_vk_result(vr); goto done; }
        for (layer = 0; layer < size.depth_or_array_layers; ++layer) {
          uint64_t rows_per_image =
            command->data.copy_texture_to_buffer.destination.rows_per_image
              ? command->data.copy_texture_to_buffer.destination.rows_per_image
              : size.height;
          for (row = 0; row < size.height; ++row) {
            size_t dst_off = (size_t)command->data.copy_texture_to_buffer.destination.offset +
                             (size_t)layer * (size_t)rows_per_image *
                               command->data.copy_texture_to_buffer.destination.bytes_per_row +
                             (size_t)row * command->data.copy_texture_to_buffer.destination.bytes_per_row;
            size_t src_off = ((size_t)layer * size.height + row) * size.width * bpp;
            size_t row_bytes = (size_t)size.width * bpp;
            if (dst_off + row_bytes <= dst_buf->size) {
              memcpy(dst_buf->data + dst_off, (uint8_t *)mapped + src_off, row_bytes);
            }
          }
        }
        vkUnmapMemory(context->device, staging.memory);
        nybler_vk_destroy_buffer_object(context, &staging);

        /* Start a fresh command buffer for remaining commands. */
        result = nybler_vk_begin_single_use(context, &cmd);
        if (result != NYBLER_OK) goto done;
        break;
      }
      case NYBLER_COMMAND_GENERATE_MIPMAPS: {
        NyblerTexture *texture = command->data.generate_mipmaps.texture;
        NyblerVulkanTexture *vktex = texture
          ? (NyblerVulkanTexture *)texture->backend : NULL;
        uint32_t level;
        VkImageBlit blit;

        if (in_render_pass || in_compute_pass) {
          result = NYBLER_ERROR_INVALID_ARGUMENT; goto done;
        }
        if (!vktex) { result = NYBLER_ERROR_UNSUPPORTED; goto done; }
        if (vktex->mip_level_count < 2 || vktex->sample_count != 1 ||
            !nybler_vk_format_is_blit_filterable(vktex->format)) {
          result = NYBLER_ERROR_UNSUPPORTED; goto done;
        }

        nybler_vk_transition_image_range(
          cmd, vktex->image, VK_IMAGE_LAYOUT_GENERAL,
          VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, vktex->aspect_mask,
          0, 1, 0, vktex->array_layers);
        for (level = 1; level < vktex->mip_level_count; ++level) {
          nybler_vk_transition_image_range(
            cmd, vktex->image, VK_IMAGE_LAYOUT_GENERAL,
            VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, vktex->aspect_mask,
            level, 1, 0, vktex->array_layers);

          memset(&blit, 0, sizeof(blit));
          blit.srcSubresource.aspectMask = vktex->aspect_mask;
          blit.srcSubresource.mipLevel = level - 1;
          blit.srcSubresource.baseArrayLayer = 0;
          blit.srcSubresource.layerCount = vktex->array_layers;
          blit.dstSubresource.aspectMask = vktex->aspect_mask;
          blit.dstSubresource.mipLevel = level;
          blit.dstSubresource.baseArrayLayer = 0;
          blit.dstSubresource.layerCount = vktex->array_layers;
          blit.srcOffsets[0].x = 0;
          blit.srcOffsets[0].y = 0;
          blit.srcOffsets[0].z = 0;
          blit.srcOffsets[1].x = (int32_t)nybler_vk_mip_size(vktex->width, level - 1);
          blit.srcOffsets[1].y = (int32_t)nybler_vk_mip_size(vktex->height, level - 1);
          blit.srcOffsets[1].z = 1;
          blit.dstOffsets[0].x = 0;
          blit.dstOffsets[0].y = 0;
          blit.dstOffsets[0].z = 0;
          blit.dstOffsets[1].x = (int32_t)nybler_vk_mip_size(vktex->width, level);
          blit.dstOffsets[1].y = (int32_t)nybler_vk_mip_size(vktex->height, level);
          blit.dstOffsets[1].z = 1;
          vkCmdBlitImage(cmd, vktex->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
            vktex->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit,
            VK_FILTER_LINEAR);

          nybler_vk_transition_image_range(
            cmd, vktex->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            VK_IMAGE_LAYOUT_GENERAL, vktex->aspect_mask,
            level, 1, 0, vktex->array_layers);
        }
        nybler_vk_transition_image_range(
          cmd, vktex->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
          VK_IMAGE_LAYOUT_GENERAL, vktex->aspect_mask,
          0, 1, 0, vktex->array_layers);
        break;
      }
      case NYBLER_COMMAND_WRITE_TIMESTAMP: {
        NyblerQuerySet *query_set = command->data.write_timestamp.query_set;
        NyblerVulkanQuerySet *vkquery = query_set
          ? (NyblerVulkanQuerySet *)query_set->backend : NULL;

        if (in_render_pass || in_compute_pass) {
          result = NYBLER_ERROR_INVALID_ARGUMENT; goto done;
        }
        if (!vkquery || !vkquery->pool || !context->timestamp_supported) {
          result = NYBLER_ERROR_UNSUPPORTED; goto done;
        }
        vkCmdResetQueryPool(cmd, vkquery->pool,
          command->data.write_timestamp.query_index, 1);
        vkCmdWriteTimestamp(cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,
          vkquery->pool, command->data.write_timestamp.query_index);
        break;
      }
      case NYBLER_COMMAND_RESOLVE_QUERY_SET: {
        NyblerQuerySet *query_set = command->data.resolve_query_set.query_set;
        NyblerBuffer *destination = command->data.resolve_query_set.destination;
        NyblerVulkanQuerySet *vkquery = query_set
          ? (NyblerVulkanQuerySet *)query_set->backend : NULL;
        NyblerVulkanBuffer *vkdst = destination
          ? (NyblerVulkanBuffer *)destination->backend : NULL;
        const uint32_t count = command->data.resolve_query_set.count;
        const uint64_t destination_offset =
          command->data.resolve_query_set.destination_offset;
        VkDeviceSize staging_size = 0;
        NyblerVulkanBuffer staging;
        void *mapped = NULL;
        uint64_t *ticks = NULL;
        size_t compact_size = 0;
        uint32_t i;

        if (in_render_pass || in_compute_pass) {
          result = NYBLER_ERROR_INVALID_ARGUMENT; goto done;
        }
        if (!vkquery || !vkquery->pool || !vkdst || !destination->data ||
            !context->timestamp_supported) {
          result = NYBLER_ERROR_UNSUPPORTED; goto done;
        }
        if (count == 0) {
          result = NYBLER_ERROR_INVALID_ARGUMENT; goto done;
        }
        staging_size = (VkDeviceSize)count * 16u;
        memset(&staging, 0, sizeof(staging));
        result = nybler_vk_create_buffer_object(context, staging_size,
          VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
          VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
            VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
          &staging);
        if (result != NYBLER_OK) goto done;

        vkCmdCopyQueryPoolResults(cmd, vkquery->pool,
          command->data.resolve_query_set.first_query, count,
          staging.buffer, 0, 16,
          VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WITH_AVAILABILITY_BIT);

        /* Host-side compaction needs the query results to be complete. */
        result = nybler_vk_submit_and_wait(context, cmd);
        cmd = VK_NULL_HANDLE;
        if (result != NYBLER_OK) {
          nybler_vk_destroy_buffer_object(context, &staging);
          goto done;
        }

        ticks = (uint64_t *)calloc(count, sizeof(uint64_t));
        if (!ticks) {
          nybler_vk_destroy_buffer_object(context, &staging);
          result = NYBLER_ERROR_OUT_OF_MEMORY;
          goto done;
        }
        /* calloc() succeeding proves the compact result fits in size_t. */
        compact_size = (size_t)count * sizeof(uint64_t);
        vr = vkMapMemory(context->device, staging.memory, 0, staging_size, 0, &mapped);
        if (vr != VK_SUCCESS) {
          nybler_vk_destroy_buffer_object(context, &staging);
          free(ticks);
          result = nybler_vk_result(vr);
          goto done;
        }
        {
          const uint64_t *records = (const uint64_t *)mapped;
          for (i = 0; i < count; ++i) {
            ticks[i] = records[i * 2u + 1u] ? records[i * 2u] : 0u;
          }
        }
        vkUnmapMemory(context->device, staging.memory);
        nybler_vk_destroy_buffer_object(context, &staging);

        memcpy(destination->data + destination_offset, ticks, compact_size);
        result = nybler_vk_upload_buffer(context, vkdst, ticks,
          compact_size, (VkDeviceSize)destination_offset);
        free(ticks);
        if (result != NYBLER_OK) goto done;

        result = nybler_vk_begin_single_use(context, &cmd);
        if (result != NYBLER_OK) goto done;
        break;
      }
      default:
        break;
      }
    }
  }

done:
  if (in_render_pass) vkCmdEndRenderPass(cmd);
  if (temp_framebuffer) vkDestroyFramebuffer(context->device, temp_framebuffer, NULL);
  if (temp_render_pass) vkDestroyRenderPass(context->device, temp_render_pass, NULL);
  free(ex_attachments);
  free(ex_color_refs);
  free(ex_resolve_refs);
  free(ex_clear_values);
  free(ex_framebuffer_views);
  if (cmd != VK_NULL_HANDLE) {
    NyblerResult submit_result = nybler_vk_submit_and_wait(context, cmd);
    if (result == NYBLER_OK) result = submit_result;
  }
  return result;
}

NyblerResult nybler_vulkan_surface_current_texture(NyblerSurface *surface, NyblerTexture **out_texture) {
  NyblerVulkanContext *context;
  NyblerTexture *texture;
  NyblerVulkanTexture *vktex;

  if (!surface || !out_texture) return NYBLER_ERROR_INVALID_ARGUMENT;
  context = (NyblerVulkanContext *)surface->backend_context;
  if (!context || !context->has_swapchain) return NYBLER_ERROR_BACKEND_UNAVAILABLE;

  texture = *out_texture ? *out_texture : surface->current_texture;
  if (!texture) return NYBLER_ERROR_INVALID_ARGUMENT;

  /* Acquire if needed. */
  if (!context->swapchain.image_acquired) {
    VkResult vr = vkAcquireNextImageKHR(
      context->device, context->swapchain.swapchain, UINT64_MAX,
      context->image_available, VK_NULL_HANDLE, &context->swapchain.current_image);
    if (vr == VK_SUCCESS || vr == VK_SUBOPTIMAL_KHR) {
      context->swapchain.image_acquired = 1;
    } else if (vr == VK_ERROR_OUT_OF_DATE_KHR) {
      return NYBLER_ERROR_BACKEND_UNAVAILABLE;
    } else {
      return nybler_vk_result(vr);
    }
  }

  if (texture->backend) {
    /* If already pointing to a swapchain wrapper, update it; otherwise leave alone. */
    vktex = (NyblerVulkanTexture *)texture->backend;
    if (!vktex->owns_image) {
      vktex->image = context->swapchain.images[context->swapchain.current_image];
      vktex->view = context->swapchain.views[context->swapchain.current_image];
      vktex->format = context->swapchain.format;
      vktex->aspect_mask = VK_IMAGE_ASPECT_COLOR_BIT;
      vktex->width = context->swapchain.extent.width;
      vktex->height = context->swapchain.extent.height;
      vktex->mip_level_count = 1;
      vktex->array_layers = 1;
      vktex->sample_count = 1;
    }
  } else {
    vktex = (NyblerVulkanTexture *)calloc(1, sizeof(*vktex));
    if (!vktex) return NYBLER_ERROR_OUT_OF_MEMORY;
    vktex->image = context->swapchain.images[context->swapchain.current_image];
    vktex->view = context->swapchain.views[context->swapchain.current_image];
    vktex->format = context->swapchain.format;
    vktex->aspect_mask = VK_IMAGE_ASPECT_COLOR_BIT;
    vktex->width = context->swapchain.extent.width;
    vktex->height = context->swapchain.extent.height;
    vktex->mip_level_count = 1;
    vktex->array_layers = 1;
    vktex->sample_count = 1;
    vktex->owns_image = 0;
    texture->backend = vktex;
  }

  texture->descriptor.size.width = context->swapchain.extent.width;
  texture->descriptor.size.height = context->swapchain.extent.height;
  texture->descriptor.size.depth_or_array_layers = 1;
  texture->descriptor.mip_level_count = 1;
  texture->descriptor.sample_count = 1;
  texture->descriptor.format = (context->swapchain.format == VK_FORMAT_B8G8R8A8_UNORM)
    ? NYBLER_TEXTURE_FORMAT_BGRA8_UNORM : NYBLER_TEXTURE_FORMAT_RGBA8_UNORM;

  *out_texture = texture;
  return NYBLER_OK;
}

NyblerResult nybler_vulkan_surface_present(NyblerSurface *surface) {
  NyblerVulkanContext *context;
  VkCommandBuffer cmd = VK_NULL_HANDLE;
  VkPresentInfoKHR present_info;
  VkResult vr;
  NyblerResult result;

  if (!surface) return NYBLER_ERROR_INVALID_ARGUMENT;
  context = (NyblerVulkanContext *)surface->backend_context;
  if (!context || !context->has_swapchain) return NYBLER_ERROR_BACKEND_UNAVAILABLE;
  if (!context->swapchain.image_acquired) return NYBLER_OK;

  /* Transition current image to PRESENT_SRC_KHR. */
  result = nybler_vk_begin_single_use(context, &cmd);
  if (result != NYBLER_OK) return result;
  nybler_vk_transition_image(cmd, context->swapchain.images[context->swapchain.current_image],
    VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
  result = nybler_vk_submit_and_wait(context, cmd);
  if (result != NYBLER_OK) return result;

  memset(&present_info, 0, sizeof(present_info));
  present_info.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
  present_info.waitSemaphoreCount = 0;
  present_info.swapchainCount = 1;
  present_info.pSwapchains = &context->swapchain.swapchain;
  present_info.pImageIndices = &context->swapchain.current_image;
  vr = vkQueuePresentKHR(context->queue, &present_info);
  if (vr != VK_SUCCESS && vr != VK_SUBOPTIMAL_KHR && vr != VK_ERROR_OUT_OF_DATE_KHR) {
    return nybler_vk_result(vr);
  }
  vkQueueWaitIdle(context->queue);

  /* Transition back to GENERAL for next frame rendering/copies. */
  result = nybler_vk_begin_single_use(context, &cmd);
  if (result != NYBLER_OK) return result;
  nybler_vk_transition_image(cmd, context->swapchain.images[context->swapchain.current_image],
    VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_IMAGE_LAYOUT_GENERAL);
  result = nybler_vk_submit_and_wait(context, cmd);
  if (result != NYBLER_OK) return result;

  context->swapchain.image_acquired = 0;
  vr = vkAcquireNextImageKHR(
    context->device, context->swapchain.swapchain, UINT64_MAX,
    context->image_available, VK_NULL_HANDLE, &context->swapchain.current_image);
  if (vr == VK_SUCCESS || vr == VK_SUBOPTIMAL_KHR) {
    context->swapchain.image_acquired = 1;
  } else if (vr == VK_ERROR_OUT_OF_DATE_KHR) {
    context->swapchain.image_acquired = 0;
  } else {
    return nybler_vk_result(vr);
  }
  return NYBLER_OK;
}

static NyblerResult nybler_vk_recreate_swapchain(
  NyblerSurface *surface,
  uint32_t width,
  uint32_t height
) {
  NyblerVulkanContext *context;
  VkSwapchainKHR old_swapchain;
  NyblerResult result;
  uint32_t i;

  if (!surface) return NYBLER_ERROR_INVALID_ARGUMENT;
  context = (NyblerVulkanContext *)surface->backend_context;
  if (!context) return NYBLER_ERROR_BACKEND_UNAVAILABLE;

  vkDeviceWaitIdle(context->device);
  old_swapchain = context->swapchain.swapchain;

  /* Destroy old views/framebuffers but keep the old swapchain handle for
   * vkCreateSwapchainKHR's oldSwapchain argument. */
  if (context->swapchain.views) {
    for (i = 0; i < context->swapchain.image_count; ++i) {
      if (context->swapchain.views[i]) {
        vkDestroyImageView(context->device, context->swapchain.views[i], NULL);
      }
    }
    free(context->swapchain.views);
    context->swapchain.views = NULL;
  }
  if (context->swapchain.framebuffers) {
    for (i = 0; i < context->swapchain.image_count; ++i) {
      if (context->swapchain.framebuffers[i]) {
        vkDestroyFramebuffer(context->device, context->swapchain.framebuffers[i], NULL);
      }
    }
    free(context->swapchain.framebuffers);
    context->swapchain.framebuffers = NULL;
  }
  free(context->swapchain.images);
  memset(&context->swapchain, 0, sizeof(context->swapchain));
  context->has_swapchain = 0;

  result = nybler_vk_create_swapchain(context, width, height, old_swapchain);
  if (old_swapchain) {
    vkDestroySwapchainKHR(context->device, old_swapchain, NULL);
  }
  if (result != NYBLER_OK) {
    nybler_vk_destroy_swapchain(context);
    return result;
  }

  surface->width = context->swapchain.extent.width;
  surface->height = context->swapchain.extent.height;
  return NYBLER_OK;
}

NyblerResult nybler_vulkan_surface_resize(NyblerSurface *surface, uint32_t width, uint32_t height) {
  if (!surface || width == 0 || height == 0) return NYBLER_ERROR_INVALID_ARGUMENT;
  return nybler_vk_recreate_swapchain(surface, width, height);
}

uint32_t nybler_vulkan_surface_supported_present_modes(const NyblerSurface *surface) {
  NyblerVulkanContext *context;
  VkPresentModeKHR *modes = NULL;
  uint32_t mode_count = 0;
  uint32_t mask = NYBLER_PRESENT_MODE_FIFO;
  uint32_t i;

  if (!surface) return mask;
  context = (NyblerVulkanContext *)surface->backend_context;
  if (!context || !context->surface) return mask;
  if (vkGetPhysicalDeviceSurfacePresentModesKHR(
        context->physical_device, context->surface, &mode_count, NULL) != VK_SUCCESS ||
      mode_count == 0) {
    return mask;
  }
  modes = (VkPresentModeKHR *)malloc(sizeof(VkPresentModeKHR) * mode_count);
  if (!modes) return mask;
  if (vkGetPhysicalDeviceSurfacePresentModesKHR(
        context->physical_device, context->surface, &mode_count, modes) == VK_SUCCESS) {
    for (i = 0; i < mode_count; ++i) {
      mask |= (uint32_t)nybler_vk_public_present_mode(modes[i]);
    }
  }
  free(modes);
  return mask;
}

NyblerPresentMode nybler_vulkan_surface_get_present_mode(const NyblerSurface *surface) {
  NyblerVulkanContext *context;

  if (!surface) return NYBLER_PRESENT_MODE_FIFO;
  context = (NyblerVulkanContext *)surface->backend_context;
  if (!context || !context->present_mode) return NYBLER_PRESENT_MODE_FIFO;
  return context->present_mode;
}

NyblerResult nybler_vulkan_surface_set_present_mode(
  NyblerSurface *surface,
  NyblerPresentMode mode
) {
  NyblerVulkanContext *context;
  NyblerResult result;

  if (!surface) return NYBLER_ERROR_INVALID_ARGUMENT;
  context = (NyblerVulkanContext *)surface->backend_context;
  if (!context) return NYBLER_ERROR_BACKEND_UNAVAILABLE;
  if (!(nybler_vulkan_surface_supported_present_modes(surface) & (uint32_t)mode)) {
    return NYBLER_ERROR_UNSUPPORTED;
  }
  /* A stale effective mode is not a no-op: recreate if the swapchain is gone. */
  if (mode == context->present_mode && context->has_swapchain) {
    context->requested_present_mode = mode;
    return NYBLER_OK;
  }

  context->requested_present_mode = mode;
  result = nybler_vk_recreate_swapchain(surface, surface->width, surface->height);
  if (result == NYBLER_OK) {
    surface->present_mode = context->present_mode;
  }
  return result;
}
