#include "nybler/nybler.h"

#include <stdio.h>
#include <string.h>

static int check(int condition, const char *message) {
  if (condition) return 1;
  fprintf(stderr, "resources smoke failed: %s\n", message);
  return 0;
}

int main(void) {
  static const char shader_source[] =
    "@vertex fn vs_main() -> @builtin(position) vec4<f32> {\n"
    "  return vec4<f32>(0.0, 0.0, 0.0, 1.0);\n"
    "}\n"
    "@fragment fn fs_main() -> @location(0) vec4<f32> {\n"
    "  return vec4<f32>(1.0, 0.0, 0.0, 1.0);\n"
    "}\n";
  static const float initial_vertices[] = {
    -1.0f, -1.0f, 0.0f, 1.0f,
     1.0f, -1.0f, 0.0f, 1.0f,
     0.0f,  1.0f, 0.0f, 1.0f
  };
  static const float uniform_value = 1.0f;

  NyblerInitOptions options = {1, NYBLER_BACKEND_AUTO, 1, NULL};
  NyblerBindGroupLayoutEntry layout_entry = {0, NYBLER_SHADER_STAGE_VERTEX,
                                              NYBLER_BINDING_TYPE_UNIFORM_BUFFER, 0};
  NyblerBindGroupLayoutDescriptor layout_descriptor = {&layout_entry, 1, "layout"};
  NyblerBindGroupEntry bind_entry;
  NyblerBindGroupDescriptor bind_descriptor;
  NyblerColorTargetState target = {NYBLER_TEXTURE_FORMAT_RGBA8_UNORM, 0};
  NyblerRenderPipelineDescriptor pipeline_descriptor;
  NyblerRenderPassColorAttachment attachment;
  NyblerRenderPassDescriptor pass_descriptor;
  NyblerBufferDescriptor buffer_descriptor;
  NyblerTextureDescriptor texture_descriptor;
  NyblerTextureDescriptorEx texture_ex;
  NyblerTextureViewDescriptor view_descriptor;
  NyblerSamplerDescriptor sampler_descriptor;
  NyblerExtent3D extent = {64, 64, 1};
  NyblerExtent3D mip_extent = {8, 8, 1};
  unsigned char mip0[8 * 8 * 4];
  unsigned char mip1[4 * 4 * 4];
  const void *mip_levels[2];
  uint32_t capabilities;
  uint32_t bit;

  NyblerInstance *instance = NULL;
  NyblerAdapter *adapter = NULL;
  NyblerDevice *device = NULL;
  NyblerQueue *queue = NULL;
  NyblerBuffer *vertices = NULL;
  NyblerBuffer *uniform = NULL;
  NyblerTexture *texture = NULL;
  NyblerTexture *mip_texture = NULL;
  NyblerTextureView *view = NULL;
  NyblerTextureView *base_view = NULL;
  NyblerTexture *msaa_texture = NULL;
  NyblerTexture *resolve_texture = NULL;
  NyblerTexture *depth_texture = NULL;
  NyblerTexture *depth_mismatch_texture = NULL;
  NyblerTextureView *msaa_view = NULL;
  NyblerTextureView *resolve_view = NULL;
  NyblerTextureView *depth_view = NULL;
  NyblerTextureView *depth_mismatch_view = NULL;
  NyblerSampler *sampler = NULL;
  NyblerSampler *compare_sampler = NULL;
  NyblerBindGroupLayout *layout = NULL;
  NyblerBindGroup *group = NULL;
  NyblerBindGroup *pooled_group_a = NULL;
  NyblerBindGroup *pooled_group_b = NULL;
  NyblerBindGroup *pooled_group_c = NULL;
  NyblerPipelineCache *cache = NULL;
  NyblerDescriptorPool *pool = NULL;
  NyblerShaderModule *vertex_module = NULL;
  NyblerShaderModule *fragment_module = NULL;
  NyblerRenderPipeline *pipeline = NULL;
  NyblerRenderPipeline *ex_pipeline = NULL;
  NyblerRenderPipeline *advanced_pipeline = NULL;
  NyblerRenderPipeline *single_sample_depth_pipeline = NULL;
  NyblerCommandEncoder *encoder = NULL;
  NyblerCommandEncoder *mip_encoder = NULL;
  NyblerCommandEncoder *ex_encoder = NULL;
  NyblerCommandEncoder *invalid_encoder = NULL;
  NyblerCommandBuffer *mip_commands = NULL;
  NyblerCommandBuffer *ex_commands = NULL;
  NyblerRenderPassEncoder *pass = NULL;
  NyblerRenderPassEncoder *nested = NULL;
  NyblerRenderPassEncoder *ex_pass = NULL;
  NyblerRenderPassEncoder *advanced_pass = NULL;
  NyblerCommandBuffer *commands = NULL;
  float readback[12] = {0};
  int ok = 1;

  ok = check(nybler_init(&options, &instance) == NYBLER_OK, "init") && ok;
  ok = check(
    nybler_instance_request_adapter(instance, &adapter) == NYBLER_OK,
    "request adapter"
  ) && ok;
  ok = check(
    nybler_adapter_request_device(adapter, &device) == NYBLER_OK,
    "request device"
  ) && ok;
  queue = nybler_device_get_queue(device);
  ok = check(queue != NULL, "get queue") && ok;

  capabilities = nybler_device_get_capabilities(device);
  for (bit = 0; bit < 10; ++bit) {
    const uint32_t mask = 1u << bit;
    ok = check(
      nybler_device_supports_capability(device, (NyblerCapability)mask) ==
        ((capabilities & mask) != 0),
      "capability helper matches capability mask"
    ) && ok;
  }

  memset(&buffer_descriptor, 0, sizeof(buffer_descriptor));
  buffer_descriptor.size = sizeof(initial_vertices);
  buffer_descriptor.usage = NYBLER_BUFFER_USAGE_VERTEX | NYBLER_BUFFER_USAGE_COPY_DST;
  buffer_descriptor.initial_data = initial_vertices;
  buffer_descriptor.label = "vertices";
  ok = check(
    nybler_device_create_buffer(device, &buffer_descriptor, &vertices) == NYBLER_OK,
    "create vertex buffer"
  ) && ok;
  ok = check(
    nybler_buffer_read(vertices, 0, readback, sizeof(readback)) == NYBLER_OK &&
    memcmp(readback, initial_vertices, sizeof(readback)) == 0,
    "read initial vertex data"
  ) && ok;

  memset(&buffer_descriptor, 0, sizeof(buffer_descriptor));
  buffer_descriptor.size = sizeof(uniform_value);
  buffer_descriptor.usage = NYBLER_BUFFER_USAGE_UNIFORM;
  ok = check(
    nybler_device_create_buffer(device, &buffer_descriptor, &uniform) == NYBLER_OK,
    "create uniform buffer"
  ) && ok;
  ok = check(
    nybler_buffer_write(uniform, 0, &uniform_value, sizeof(uniform_value)) == NYBLER_OK,
    "write uniform data"
  ) && ok;
  ok = check(
    nybler_buffer_write(uniform, 8, &uniform_value, sizeof(uniform_value)) != NYBLER_OK,
    "reject out-of-bounds write"
  ) && ok;

  memset(&texture_descriptor, 0, sizeof(texture_descriptor));
  texture_descriptor.format = NYBLER_TEXTURE_FORMAT_RGBA8_UNORM;
  texture_descriptor.size = extent;
  texture_descriptor.mip_level_count = 1;
  texture_descriptor.sample_count = 1;
  texture_descriptor.usage = NYBLER_TEXTURE_USAGE_RENDER_ATTACHMENT;
  ok = check(
    nybler_device_create_texture(device, &texture_descriptor, &texture) == NYBLER_OK,
    "create render texture"
  ) && ok;

  {
    NyblerTextureDescriptor invalid = texture_descriptor;
    invalid.size.width = 0;
    ok = check(
      nybler_device_create_texture(device, &invalid, &mip_texture) != NYBLER_OK,
      "reject zero-width texture"
    ) && ok;
    invalid = texture_descriptor;
    invalid.mip_level_count = 0;
    ok = check(
      nybler_device_create_texture(device, &invalid, &mip_texture) != NYBLER_OK,
      "reject zero-mip texture"
    ) && ok;
    invalid = texture_descriptor;
    invalid.format = NYBLER_TEXTURE_FORMAT_UNDEFINED;
    ok = check(
      nybler_device_create_texture(device, &invalid, &mip_texture) != NYBLER_OK,
      "reject undefined texture format"
    ) && ok;
  }

  memset(mip0, 0x40, sizeof(mip0));
  memset(mip1, 0x80, sizeof(mip1));
  mip_levels[0] = mip0;
  mip_levels[1] = mip1;
  memset(&texture_ex, 0, sizeof(texture_ex));
  texture_ex.version = 1;
  texture_ex.base.format = NYBLER_TEXTURE_FORMAT_RGBA8_UNORM;
  texture_ex.base.size = mip_extent;
  texture_ex.base.mip_level_count = 2;
  texture_ex.base.sample_count = 1;
  texture_ex.base.usage = NYBLER_TEXTURE_USAGE_COPY_SRC |
    NYBLER_TEXTURE_USAGE_COPY_DST | NYBLER_TEXTURE_USAGE_TEXTURE_BINDING;
  texture_ex.mip_data = mip_levels;
  texture_ex.mip_data_count = 2;
  {
    const NyblerResult texture_result =
      nybler_device_create_texture_ex(device, &texture_ex, &mip_texture);
    if (capabilities & NYBLER_CAPABILITY_MIPMAP_GENERATION) {
      ok = check(texture_result == NYBLER_OK, "create mipped texture") && ok;
    } else {
      ok = check(
        texture_result == NYBLER_ERROR_UNSUPPORTED,
        "reject mipped texture without capability"
      ) && ok;
    }
  }
  texture_ex.version = 0;
  ok = check(
    nybler_device_create_texture_ex(device, &texture_ex, &mip_texture) != NYBLER_OK,
    "reject unsupported texture descriptor version"
  ) && ok;

  memset(&view_descriptor, 0, sizeof(view_descriptor));
  view_descriptor.texture = mip_texture;
  view_descriptor.format = NYBLER_TEXTURE_FORMAT_RGBA8_UNORM;
  view_descriptor.dimension = NYBLER_TEXTURE_VIEW_DIMENSION_2D;
  view_descriptor.base_mip_level = 1;
  view_descriptor.mip_level_count = 1;
  {
    const NyblerResult view_result =
      nybler_device_create_texture_view(device, &view_descriptor, &view);
    if (mip_texture && (capabilities & NYBLER_CAPABILITY_TEXTURE_VIEWS)) {
      ok = check(view_result == NYBLER_OK, "create mip texture view") && ok;
    } else {
      ok = check(view_result != NYBLER_OK, "reject texture view without capability") && ok;
    }
  }

  memset(&sampler_descriptor, 0, sizeof(sampler_descriptor));
  sampler_descriptor.address_mode_u = NYBLER_ADDRESS_MODE_CLAMP_TO_EDGE;
  sampler_descriptor.address_mode_v = NYBLER_ADDRESS_MODE_CLAMP_TO_EDGE;
  sampler_descriptor.address_mode_w = NYBLER_ADDRESS_MODE_CLAMP_TO_EDGE;
  sampler_descriptor.min_filter = NYBLER_FILTER_MODE_NEAREST;
  sampler_descriptor.mag_filter = NYBLER_FILTER_MODE_NEAREST;
  sampler_descriptor.mipmap_filter = NYBLER_FILTER_MODE_NEAREST;
  sampler_descriptor.lod_max_clamp = 1.0f;
  ok = check(
    nybler_device_create_sampler(device, &sampler_descriptor, &sampler) == NYBLER_OK,
    "create sampler"
  ) && ok;

  {
    NyblerSamplerDescriptor compare = sampler_descriptor;
    compare.compare = NYBLER_COMPARE_FUNCTION_LESS_EQUAL;
    compare.label = "comparison";
    const NyblerResult compare_result =
      nybler_device_create_sampler(device, &compare, &compare_sampler);
    if (capabilities & NYBLER_CAPABILITY_COMPARISON_SAMPLERS) {
      ok = check(compare_result == NYBLER_OK, "create comparison sampler") && ok;
    } else {
      ok = check(
        compare_result != NYBLER_OK,
        "reject comparison sampler without capability"
      ) && ok;
    }
  }

  ok = check(
    nybler_device_create_bind_group_layout(
      device, &layout_descriptor, &layout) == NYBLER_OK,
    "create bind group layout"
  ) && ok;
  memset(&bind_entry, 0, sizeof(bind_entry));
  bind_entry.binding = 0;
  bind_entry.buffer = uniform;
  bind_descriptor.layout = layout;
  bind_descriptor.entries = &bind_entry;
  bind_descriptor.entry_count = 1;
  ok = check(
    nybler_device_create_bind_group(device, &bind_descriptor, &group) == NYBLER_OK,
    "create bind group"
  ) && ok;

  ok = check(
    nybler_shader_module_create(
      device, NYBLER_SHADER_FORMAT_WGSL, shader_source,
      sizeof(shader_source) - 1, "vs", &vertex_module) == NYBLER_OK,
    "create vertex shader module"
  ) && ok;
  ok = check(
    nybler_shader_module_create(
      device, NYBLER_SHADER_FORMAT_WGSL, shader_source,
      sizeof(shader_source) - 1, "fs", &fragment_module) == NYBLER_OK,
    "create fragment shader module"
  ) && ok;

  memset(&pipeline_descriptor, 0, sizeof(pipeline_descriptor));
  pipeline_descriptor.vertex_module = vertex_module;
  pipeline_descriptor.fragment_module = fragment_module;
  pipeline_descriptor.vertex_entry_point = "vs_main";
  pipeline_descriptor.fragment_entry_point = "fs_main";
  pipeline_descriptor.targets = &target;
  pipeline_descriptor.target_count = 1;
  pipeline_descriptor.topology = NYBLER_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
  pipeline_descriptor.layout = layout;
  ok = check(
    nybler_device_create_render_pipeline(
      device, &pipeline_descriptor, &pipeline) == NYBLER_OK,
    "create render pipeline"
  ) && ok;

  ok = check(
    nybler_device_create_command_encoder(device, &encoder) == NYBLER_OK,
    "create command encoder"
  ) && ok;

  ok = check(
    nybler_device_create_command_encoder(device, &mip_encoder) == NYBLER_OK,
    "create mip command encoder"
  ) && ok;
  {
    NyblerTexture *mip_target = mip_texture ? mip_texture : texture;
    const NyblerResult mip_result =
      nybler_command_encoder_generate_mipmaps(mip_encoder, mip_target);
    if (capabilities & NYBLER_CAPABILITY_MIPMAP_GENERATION) {
      ok = check(mip_result == NYBLER_OK, "encode mipmap generation") && ok;
      ok = check(
        nybler_command_encoder_finish(mip_encoder, &mip_commands) == NYBLER_OK,
        "finish mipmap command buffer"
      ) && ok;
    } else {
      ok = check(
        mip_result == NYBLER_ERROR_UNSUPPORTED,
        "reject mipmap generation without capability"
      ) && ok;
    }
  }

  memset(&attachment, 0, sizeof(attachment));
  attachment.texture = texture;
  attachment.clear_value = (NyblerColor){1.0f, 0.5f, 0.0f, 1.0f};
  attachment.load_op = NYBLER_LOAD_OP_CLEAR;
  attachment.store_op = NYBLER_STORE_OP_STORE;
  pass_descriptor.color_attachments = &attachment;
  pass_descriptor.color_attachment_count = 1;
  ok = check(
    nybler_command_encoder_begin_render_pass(encoder, &pass_descriptor, &pass) == NYBLER_OK,
    "begin render pass"
  ) && ok;
  ok = check(
    nybler_command_encoder_begin_render_pass(encoder, &pass_descriptor, &nested) != NYBLER_OK,
    "reject nested render pass"
  ) && ok;

  nybler_render_pass_set_pipeline(pass, pipeline);
  nybler_render_pass_set_bind_group(pass, 0, group);
  nybler_render_pass_set_vertex_buffer(pass, 0, vertices, 0);
  nybler_render_pass_draw(pass, 3, 1, 0, 0);
  nybler_render_pass_end(pass);

  ok = check(
    nybler_command_encoder_finish(encoder, &commands) == NYBLER_OK,
    "finish command buffer"
  ) && ok;
  ok = check(
    nybler_queue_submit(queue, 1, &commands) == NYBLER_OK,
    "submit consumes command buffer"
  ) && ok;
  commands = NULL; /* nybler_queue_submit() takes ownership. */

  /* Advanced resources: texture views, cached pipelines, pooled bind groups,
   * and view-based render passes. Each capability is checked before use. */
  {
    NyblerTextureViewDescriptor base_view_descriptor = {0};
    NyblerResult result;

    base_view_descriptor.texture = texture;
    base_view_descriptor.format = NYBLER_TEXTURE_FORMAT_RGBA8_UNORM;
    base_view_descriptor.dimension = NYBLER_TEXTURE_VIEW_DIMENSION_2D;
    result = nybler_device_create_texture_view(
      device, &base_view_descriptor, &base_view);
    if (capabilities & NYBLER_CAPABILITY_TEXTURE_VIEWS) {
      ok = check(result == NYBLER_OK, "create base texture view") && ok;
    } else {
      ok = check(
        result == NYBLER_ERROR_UNSUPPORTED,
        "reject texture view without capability"
      ) && ok;
    }
  }

  {
    NyblerPipelineCacheDescriptor cache_descriptor = {0};
    NyblerResult result;

    cache_descriptor.version = 1;
    cache_descriptor.label = "pipeline cache";
    result = nybler_device_create_pipeline_cache(device, &cache_descriptor, &cache);
    if (capabilities & NYBLER_CAPABILITY_PIPELINE_CACHE) {
      ok = check(result == NYBLER_OK, "create pipeline cache") && ok;
      if (result == NYBLER_OK) {
        uint8_t *data = NULL;
        size_t size = 0;
        ok = check(
          nybler_pipeline_cache_get_data(cache, &data, &size) == NYBLER_OK,
          "read pipeline cache data"
        ) && ok;
        nybler_pipeline_cache_data_release(data);
      }
    } else {
      ok = check(
        result == NYBLER_ERROR_UNSUPPORTED,
        "reject pipeline cache without capability"
      ) && ok;
    }
  }

  {
    NyblerRenderPipelineDescriptorEx descriptor = {0};
    NyblerRenderPipelineDescriptorEx invalid;
    NyblerResult result;

    descriptor.version = 1;
    descriptor.base = &pipeline_descriptor;
    descriptor.sample_count = 1;
    descriptor.cache = cache;
    result = nybler_device_create_render_pipeline_ex(
      device, &descriptor, &ex_pipeline);
    ok = check(result == NYBLER_OK, "create EX render pipeline") && ok;
    invalid = descriptor;
    invalid.version = 0;
    ok = check(
      nybler_device_create_render_pipeline_ex(
        device, &invalid, &advanced_pipeline) != NYBLER_OK,
      "reject unsupported EX pipeline version"
    ) && ok;
  }

  {
    NyblerDescriptorPoolDescriptor pool_descriptor = {0};
    NyblerResult result;

    pool_descriptor.version = 1;
    pool_descriptor.max_bind_groups = 2;
    pool_descriptor.label = "descriptor pool";
    result = nybler_device_create_descriptor_pool(device, &pool_descriptor, &pool);
    if (capabilities & NYBLER_CAPABILITY_DESCRIPTOR_POOLING) {
      ok = check(result == NYBLER_OK, "create descriptor pool") && ok;
      if (result == NYBLER_OK) {
        NyblerBindGroupEntryEx entry = {0};
        NyblerBindGroupDescriptorEx descriptor = {0};

        entry.binding = 0;
        entry.buffer = uniform;
        descriptor.version = 1;
        descriptor.layout = layout;
        descriptor.entries = &entry;
        descriptor.entry_count = 1;
        descriptor.label = "pooled group";
        ok = check(
          nybler_descriptor_pool_create_bind_group(
            pool, &descriptor, &pooled_group_a) == NYBLER_OK,
          "allocate first pooled bind group"
        ) && ok;
        ok = check(
          nybler_descriptor_pool_create_bind_group(
            pool, &descriptor, &pooled_group_b) == NYBLER_OK,
          "allocate second pooled bind group"
        ) && ok;
        ok = check(
          nybler_descriptor_pool_create_bind_group(
            pool, &descriptor, &pooled_group_c) == NYBLER_ERROR_OUT_OF_MEMORY,
          "reject descriptor pool exhaustion"
        ) && ok;
        nybler_bind_group_release(pooled_group_a);
        pooled_group_a = NULL;
        ok = check(
          nybler_descriptor_pool_create_bind_group(
            pool, &descriptor, &pooled_group_c) == NYBLER_OK,
          "reuse released descriptor pool slot"
        ) && ok;
      }
    } else {
      ok = check(
        result == NYBLER_ERROR_UNSUPPORTED,
        "reject descriptor pool without capability"
      ) && ok;
    }
  }

  ok = check(
    nybler_device_create_command_encoder(device, &ex_encoder) == NYBLER_OK,
    "create EX command encoder"
  ) && ok;
  {
    NyblerRenderPassColorAttachmentEx attachment = {0};
    NyblerRenderPassDescriptorEx descriptor = {0};
    NyblerResult result;

    attachment.view = base_view;
    attachment.clear_value = (NyblerColor){0.25f, 0.5f, 0.75f, 1.0f};
    attachment.load_op = NYBLER_LOAD_OP_CLEAR;
    attachment.store_op = NYBLER_STORE_OP_STORE;
    descriptor.version = 1;
    descriptor.color_attachments = &attachment;
    descriptor.color_attachment_count = 1;
    descriptor.label = "EX pass";
    result = nybler_command_encoder_begin_render_pass_ex(
      ex_encoder, &descriptor, &ex_pass);
    if (base_view) {
      ok = check(result == NYBLER_OK, "begin EX render pass") && ok;
      if (result == NYBLER_OK) {
        nybler_render_pass_set_pipeline(ex_pass, ex_pipeline);
        nybler_render_pass_set_bind_group(ex_pass, 0, group);
        nybler_render_pass_set_vertex_buffer(ex_pass, 0, vertices, 0);
        nybler_render_pass_draw(ex_pass, 3, 1, 0, 0);
        nybler_render_pass_end(ex_pass);
        ok = check(
          nybler_command_encoder_finish(ex_encoder, &ex_commands) == NYBLER_OK,
          "finish EX command buffer"
        ) && ok;
        ok = check(
          nybler_queue_submit(queue, 1, &ex_commands) == NYBLER_OK,
          "submit EX command buffer"
        ) && ok;
        ex_commands = NULL; /* nybler_queue_submit() takes ownership. */
      }
    } else {
      ok = check(
        result != NYBLER_OK,
        "reject EX render pass without texture views"
      ) && ok;
    }
  }

  {
    const uint32_t advanced_caps = NYBLER_CAPABILITY_TEXTURE_VIEWS |
      NYBLER_CAPABILITY_MSAA | NYBLER_CAPABILITY_DEPTH_STENCIL;

    if ((capabilities & advanced_caps) == advanced_caps) {
      NyblerTextureDescriptor texture_descriptor_ex = {0};
      NyblerTextureViewDescriptor view_descriptor_ex = {0};
      NyblerDepthStencilState depth_state = {0};
      NyblerRenderPipelineDescriptorEx descriptor = {0};
      NyblerRenderPassColorAttachmentEx attachment = {0};
      NyblerRenderPassDepthStencilAttachment depth_attachment = {0};
      NyblerRenderPassDescriptorEx pass_descriptor_ex = {0};
      NyblerCommandEncoder *advanced_encoder = NULL;
      NyblerCommandBuffer *advanced_commands = NULL;
      NyblerResult result;

      texture_descriptor_ex.format = NYBLER_TEXTURE_FORMAT_RGBA8_UNORM;
      texture_descriptor_ex.size = extent;
      texture_descriptor_ex.mip_level_count = 1;
      texture_descriptor_ex.sample_count = 4;
      texture_descriptor_ex.usage = NYBLER_TEXTURE_USAGE_RENDER_ATTACHMENT;
      result = nybler_device_create_texture(
        device, &texture_descriptor_ex, &msaa_texture);
      ok = check(result == NYBLER_OK, "create 4x color texture") && ok;

      texture_descriptor_ex.sample_count = 1;
      result = nybler_device_create_texture(
        device, &texture_descriptor_ex, &resolve_texture);
      ok = check(result == NYBLER_OK, "create resolve texture") && ok;

      texture_descriptor_ex.format = NYBLER_TEXTURE_FORMAT_DEPTH24_PLUS;
      texture_descriptor_ex.sample_count = 4;
      result = nybler_device_create_texture(
        device, &texture_descriptor_ex, &depth_texture);
      ok = check(result == NYBLER_OK, "create 4x depth texture") && ok;

      texture_descriptor_ex.sample_count = 1;
      result = nybler_device_create_texture(
        device, &texture_descriptor_ex, &depth_mismatch_texture);
      ok = check(result == NYBLER_OK, "create single-sample depth texture") && ok;

      view_descriptor_ex.texture = msaa_texture;
      view_descriptor_ex.format = NYBLER_TEXTURE_FORMAT_RGBA8_UNORM;
      view_descriptor_ex.dimension = NYBLER_TEXTURE_VIEW_DIMENSION_2D;
      result = nybler_device_create_texture_view(
        device, &view_descriptor_ex, &msaa_view);
      ok = check(result == NYBLER_OK, "create 4x color view") && ok;

      view_descriptor_ex.texture = resolve_texture;
      result = nybler_device_create_texture_view(
        device, &view_descriptor_ex, &resolve_view);
      ok = check(result == NYBLER_OK, "create resolve view") && ok;

      view_descriptor_ex.texture = depth_texture;
      view_descriptor_ex.format = NYBLER_TEXTURE_FORMAT_DEPTH24_PLUS;
      view_descriptor_ex.dimension = NYBLER_TEXTURE_VIEW_DIMENSION_DEPTH_2D;
      result = nybler_device_create_texture_view(
        device, &view_descriptor_ex, &depth_view);
      ok = check(result == NYBLER_OK, "create 4x depth view") && ok;

      view_descriptor_ex.texture = depth_mismatch_texture;
      result = nybler_device_create_texture_view(
        device, &view_descriptor_ex, &depth_mismatch_view);
      ok = check(result == NYBLER_OK, "create single-sample depth view") && ok;

      depth_state.format = NYBLER_TEXTURE_FORMAT_DEPTH24_PLUS;
      depth_state.depth_write_enabled = 1;
      depth_state.depth_compare = NYBLER_COMPARE_FUNCTION_LESS;
      descriptor.version = 1;
      descriptor.base = &pipeline_descriptor;
      descriptor.sample_count = 4;
      descriptor.depth_stencil = &depth_state;
      descriptor.cache = cache;
      result = nybler_device_create_render_pipeline_ex(
        device, &descriptor, &advanced_pipeline);
      ok = check(result == NYBLER_OK, "create MSAA depth pipeline") && ok;

      descriptor.sample_count = 1;
      result = nybler_device_create_render_pipeline_ex(
        device, &descriptor, &single_sample_depth_pipeline);
      ok = check(
        result == NYBLER_OK, "create single-sample depth pipeline") && ok;
      descriptor.sample_count = 4;

      ok = check(
        nybler_device_create_command_encoder(device, &invalid_encoder) == NYBLER_OK,
        "create validation command encoder"
      ) && ok;
      attachment.view = base_view;
      attachment.resolve_view = resolve_view;
      attachment.load_op = NYBLER_LOAD_OP_CLEAR;
      attachment.store_op = NYBLER_STORE_OP_STORE;
      pass_descriptor_ex.version = 1;
      pass_descriptor_ex.color_attachments = &attachment;
      pass_descriptor_ex.color_attachment_count = 1;
      pass_descriptor_ex.depth_stencil_attachment = NULL;
      ok = check(
        nybler_command_encoder_begin_render_pass_ex(
          invalid_encoder, &pass_descriptor_ex, &advanced_pass) != NYBLER_OK,
        "reject resolve view for single-sample color"
      ) && ok;

      attachment.view = msaa_view;
      attachment.resolve_view = NULL;
      attachment.load_op = NYBLER_LOAD_OP_CLEAR;
      attachment.store_op = NYBLER_STORE_OP_STORE;
      pass_descriptor_ex.version = 1;
      pass_descriptor_ex.color_attachments = &attachment;
      pass_descriptor_ex.color_attachment_count = 1;
      ok = check(
        nybler_command_encoder_begin_render_pass_ex(
          invalid_encoder, &pass_descriptor_ex, &advanced_pass) != NYBLER_OK,
        "reject multisample color without resolve view"
      ) && ok;

      attachment.resolve_view = resolve_view;
      depth_attachment.view = depth_mismatch_view;
      depth_attachment.depth_clear_value = 1.0f;
      depth_attachment.depth_load_op = NYBLER_LOAD_OP_CLEAR;
      depth_attachment.depth_store_op = NYBLER_STORE_OP_STORE;
      depth_attachment.stencil_load_op = NYBLER_LOAD_OP_DONT_CARE;
      depth_attachment.stencil_store_op = NYBLER_STORE_OP_DISCARD;
      pass_descriptor_ex.depth_stencil_attachment = &depth_attachment;
      ok = check(
        nybler_command_encoder_begin_render_pass_ex(
          invalid_encoder, &pass_descriptor_ex, &advanced_pass) != NYBLER_OK,
        "reject depth sample count mismatch"
      ) && ok;
      depth_attachment.view = depth_view;
      nybler_command_encoder_release(invalid_encoder);
      invalid_encoder = NULL;

      ok = check(
        nybler_device_create_command_encoder(device, &advanced_encoder) == NYBLER_OK,
        "create MSAA command encoder"
      ) && ok;
      result = nybler_command_encoder_begin_render_pass_ex(
        advanced_encoder, &pass_descriptor_ex, &advanced_pass);
      ok = check(result == NYBLER_OK, "begin MSAA depth EX pass") && ok;
      if (result == NYBLER_OK) {
        nybler_render_pass_set_pipeline(advanced_pass, advanced_pipeline);
        nybler_render_pass_set_bind_group(advanced_pass, 0, group);
        nybler_render_pass_set_vertex_buffer(advanced_pass, 0, vertices, 0);
        nybler_render_pass_draw(advanced_pass, 3, 1, 0, 0);
        nybler_render_pass_end(advanced_pass);
        ok = check(
          nybler_command_encoder_finish(advanced_encoder, &advanced_commands) == NYBLER_OK,
          "finish MSAA command buffer"
        ) && ok;
        ok = check(
          nybler_queue_submit(queue, 1, &advanced_commands) == NYBLER_OK,
          "submit MSAA command buffer"
        ) && ok;
        advanced_commands = NULL; /* nybler_queue_submit() takes ownership. */
      }
      nybler_command_encoder_release(advanced_encoder);
      advanced_encoder = NULL;
    } else {
      NyblerRenderPipelineDescriptorEx descriptor = {0};
      NyblerDepthStencilState depth_state = {0};

      descriptor.version = 1;
      descriptor.base = &pipeline_descriptor;
      descriptor.sample_count = 4;
      ok = check(
        nybler_device_create_render_pipeline_ex(
          device, &descriptor, &advanced_pipeline) == NYBLER_ERROR_UNSUPPORTED,
        "reject MSAA pipeline without capability"
      ) && ok;

      descriptor.sample_count = 1;
      depth_state.format = NYBLER_TEXTURE_FORMAT_DEPTH24_PLUS;
      depth_state.depth_compare = NYBLER_COMPARE_FUNCTION_LESS;
      descriptor.depth_stencil = &depth_state;
      ok = check(
        nybler_device_create_render_pipeline_ex(
          device, &descriptor, &advanced_pipeline) == NYBLER_ERROR_UNSUPPORTED,
        "reject depth pipeline without capability"
      ) && ok;
    }
  }

  printf("nybler resources smoke: buffer/texture/sampler/pipeline/pass/queue ok\n");

  nybler_command_buffer_release(mip_commands);
  nybler_command_buffer_release(ex_commands);
  nybler_command_encoder_release(mip_encoder);
  nybler_command_encoder_release(encoder);
  nybler_command_encoder_release(ex_encoder);
  nybler_command_encoder_release(invalid_encoder);
  nybler_render_pipeline_release(pipeline);
  nybler_render_pipeline_release(ex_pipeline);
  nybler_render_pipeline_release(advanced_pipeline);
  nybler_render_pipeline_release(single_sample_depth_pipeline);
  nybler_shader_module_release(fragment_module);
  nybler_shader_module_release(vertex_module);
  nybler_bind_group_release(group);
  nybler_bind_group_release(pooled_group_a);
  nybler_bind_group_release(pooled_group_b);
  nybler_bind_group_release(pooled_group_c);
  nybler_bind_group_layout_release(layout);
  nybler_descriptor_pool_release(pool);
  nybler_pipeline_cache_release(cache);
  nybler_sampler_release(sampler);
  nybler_sampler_release(compare_sampler);
  nybler_texture_view_release(view);
  nybler_texture_view_release(base_view);
  nybler_texture_view_release(msaa_view);
  nybler_texture_view_release(resolve_view);
  nybler_texture_view_release(depth_view);
  nybler_texture_view_release(depth_mismatch_view);
  nybler_texture_release(mip_texture);
  nybler_texture_release(msaa_texture);
  nybler_texture_release(resolve_texture);
  nybler_texture_release(depth_texture);
  nybler_texture_release(depth_mismatch_texture);
  nybler_texture_release(texture);
  nybler_buffer_release(uniform);
  nybler_buffer_release(vertices);
  nybler_device_release(device);
  nybler_adapter_release(adapter);
  nybler_shutdown(instance);
  return ok ? 0 : 1;
}
