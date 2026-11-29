#include "nybler/nybler.hpp"

#include <cstdio>
#include <cstring>
#include <type_traits>
#include <vector>

namespace {

int check(bool condition, const char *message) {
  if (condition) return 1;
  std::fprintf(stderr, "cpp api smoke failed: %s\n", message);
  return 0;
}

/* Compile-only coverage for the additive frame-pacing wrapper. */
[[maybe_unused]] void frame_pacing_wrapper_syntax(
  nybler::Surface &surface,
  nybler::Surface *out_surface
) {
  static_assert(
    nybler::flags(nybler::PresentMode::Mailbox) == NYBLER_PRESENT_MODE_MAILBOX,
    "typed present modes must match C mask values"
  );
  static_assert(
    nybler::flags(nybler::Capability::PresentModeSelection) ==
      NYBLER_CAPABILITY_PRESENT_MODE_SELECTION,
    "typed presentation capability must match C mask"
  );

  nybler::NySurfaceDescriptorEx descriptor{};
  descriptor.version = 1;
  descriptor.base.width = 64;
  descriptor.base.height = 64;
  descriptor.present_mode =
    static_cast<NyblerPresentMode>(nybler::PresentMode::Fifo);
  (void)nybler::create_surface_ex(nullptr, descriptor, out_surface);
  (void)surface.supported_present_modes();
  (void)surface.supports_present_mode(nybler::PresentMode::Mailbox);
  (void)surface.present_mode();
  (void)surface.set_present_mode(nybler::PresentMode::Fifo);
}

/* Compile-only coverage for the additive timestamp-query wrapper. */
[[maybe_unused]] void timestamp_wrapper_syntax(
  nybler::Device &device,
  nybler::CommandEncoder &encoder,
  nybler::Buffer &destination
) {
  static_assert(
    nybler::flags(nybler::Capability::TimestampQueries) ==
      NYBLER_CAPABILITY_TIMESTAMP_QUERIES,
    "typed timestamp capability must match C mask"
  );

  nybler::NyQuerySetDescriptor descriptor{};
  descriptor.version = 1;
  descriptor.type = static_cast<NyblerQueryType>(nybler::QueryType::Timestamp);
  descriptor.count = 2;

  nybler::QuerySet query_set;
  (void)nybler::create_query_set(nullptr, descriptor, &query_set);
  (void)device.create_query_set(descriptor, query_set);
  (void)query_set.count();

  double period = 0.0;
  (void)device.timestamp_period(period);
  (void)device.timestamp_period();
  (void)encoder.write_timestamp(query_set, 0);
  (void)encoder.resolve_query_set(query_set, 0, 2, destination, 0);
}

/* Compile-only coverage for the additive frame-loop wrapper. */
[[maybe_unused]] void frame_loop_wrapper_syntax(nybler::Surface &surface) {
  nybler::NyFrameLoopOptions options{};
  options.version = 1;
  options.flags = nybler::flags(
    nybler::FrameLoopFlag::PollEvents, nybler::FrameLoopFlag::Present);
  surface.set_event_callback(nullptr, nullptr);
  surface.bind_event_document(nullptr, nullptr);
  surface.set_should_close(false);
  (void)surface.run_loop(options, nullptr, nullptr);
  (void)surface.run_loop(nullptr, nullptr);
}

static_assert(
  NYBLER_VERSION_NUMBER ==
    static_cast<std::uint32_t>((NYBLER_VERSION_MAJOR << 24) |
                               (NYBLER_VERSION_MINOR << 16) |
                               NYBLER_VERSION_PATCH),
  "public C++ wrapper must expose the compile-time version"
);
static_assert(
  nybler::flags(nybler::BufferUsage::Vertex, nybler::BufferUsage::CopyDst) ==
    (NYBLER_BUFFER_USAGE_VERTEX | NYBLER_BUFFER_USAGE_COPY_DST),
  "typed flag helpers must match C usage masks"
);
static_assert(
  std::is_move_constructible<nybler::RenderPassEncoder>::value &&
    std::is_move_assignable<nybler::RenderPassEncoder>::value,
  "render pass encoders must be movable"
);
static_assert(
  std::is_move_constructible<nybler::ComputePassEncoder>::value &&
    std::is_move_assignable<nybler::ComputePassEncoder>::value,
  "compute pass encoders must be movable"
);

/* Compile-only coverage for the additive compute wrapper. */
[[maybe_unused]] void compute_wrapper_syntax(
  nybler::CommandEncoder &encoder,
  nybler::Buffer &source,
  nybler::Buffer &destination,
  nybler::ComputePipeline *pipeline,
  NyblerBindGroup *group
) {
  NyblerComputePipelineDescriptor pipeline_descriptor{};
  nybler::ComputePipeline created;
  (void)nybler::create_compute_pipeline(nullptr, pipeline_descriptor, &created);

  NyblerComputePassDescriptor pass_descriptor{};
  nybler::ComputePassEncoder pass;
  (void)encoder.begin_compute_pass(pass_descriptor, pass);
  (void)encoder.begin_compute_pass(pass);
  pass.set_pipeline(pipeline);
  if (pipeline) pass.set_pipeline(*pipeline);
  pass.set_bind_group(0, group);
  pass.dispatch(4);
  pass.end();

  NyblerBufferCopyDescriptor copy{};
  copy.source = source.native_handle();
  copy.destination = destination.native_handle();
  copy.size = 8;
  (void)encoder.copy_buffer_to_buffer(copy);
  (void)encoder.copy_buffer_to_buffer(source, 0, destination, 8, 8);
}

/* Compile-only coverage for the additive retained-vertex wrapper. */
[[maybe_unused]] void vertex_arena_wrapper_syntax(nybler::NyCanvas &canvas) {
  NyblerVertexArenaDescriptor descriptor{};
  descriptor.version = 1;
  descriptor.initial_vertex_capacity = 256;
  descriptor.max_vertex_capacity = 4096;

  nybler::NyVertexArena arena;
  (void)nybler::create_vertex_arena(nullptr, descriptor, &arena);
  const NyblerVertexArenaStats stats = arena.stats();
  (void)stats.frames_recorded;
  canvas.set_vertex_arena(arena);
  canvas.clear_vertex_arena();
}

/* Compile-only coverage for the additive performance-rendering wrapper. */
[[maybe_unused]] void performance_wrapper_syntax(
  nybler::Surface &surface,
  nybler::NyPicture &picture,
  nybler::NyCanvas &canvas,
  nybler::NyFont &font,
  nybler::NyFont *out_font,
  nybler::CommandEncoder &encoder,
  const NyblerViewport &viewport,
  const NyblerRenderPassDescriptor &render_pass
) {
  static_assert(
    nybler::flags(nybler::TextRendererFlag::IncludeAscii) ==
      NYBLER_TEXT_RENDERER_FLAG_INCLUDE_ASCII,
    "typed text renderer flags must match C flags"
  );

  const nybler::NyRect dirty{1.0f, 2.0f, 3.0f, 4.0f};
  (void)surface.add_dirty_rect(dirty);
  (void)surface.dirty_rect_count();
  nybler::NyRect read_back{};
  (void)surface.get_dirty_rect(0, read_back);
  surface.clear_dirty_rects();

  picture.clear();
  (void)picture.reserve(32);
  (void)picture.layout_into(nullptr);

  const std::vector<nybler::NyRect> dirty_rects{dirty};
  (void)canvas.draw_picture_dirty(
    picture, encoder, viewport, render_pass, dirty_rects);
  (void)canvas.draw_picture_dirty(
    picture, encoder, viewport, render_pass, &dirty, 1);

  NyblerTextRendererDescriptorEx descriptor{};
  descriptor.version = 1;
  descriptor.flags = nybler::flags(nybler::TextRendererFlag::IncludeAscii);
  (void)nybler::create_font_ex(nullptr, descriptor, out_font);
  (void)font.ensure_codepoints({0x00E9U, 0x00F1U});
  (void)font.ensure_glyphs("\xC3\xA9\xC3\xB1");
  const nybler::NyTextRendererStats stats = font.stats();
  (void)stats.codepoint_count;
  (void)stats.repack_count;
}

/* Compile-only coverage for the additive advanced-resource wrapper. */
[[maybe_unused]] void advanced_resource_wrapper_syntax(
  nybler::Device &device,
  nybler::CommandEncoder &encoder,
  nybler::Texture &texture,
  nybler::TextureView &view,
  nybler::TextureView &depth_view,
  const NyblerRenderPipelineDescriptor &base_pipeline,
  const NyblerBindGroupLayout *layout
) {
  static_assert(
    nybler::flags(
      nybler::Capability::TextureViews,
      nybler::Capability::MipmapGeneration) ==
      (NYBLER_CAPABILITY_TEXTURE_VIEWS | NYBLER_CAPABILITY_MIPMAP_GENERATION),
    "typed capability flags must match C capability bits"
  );

  const std::uint32_t capabilities = device.capabilities();
  (void)capabilities;
  (void)device.supports(nybler::Capability::TextureArrays);

  NyblerTextureDescriptorEx texture_ex{};
  texture_ex.version = 1;
  texture_ex.base.format = NYBLER_TEXTURE_FORMAT_RGBA8_UNORM;
  texture_ex.base.mip_level_count = 2;
  texture_ex.base.sample_count = 1;
  nybler::Texture created_texture;
  (void)device.create_texture_ex(texture_ex, created_texture);

  NyblerTextureViewDescriptor view_descriptor{};
  view_descriptor.texture = texture.native_handle();
  view_descriptor.format = NYBLER_TEXTURE_FORMAT_RGBA8_UNORM;
  view_descriptor.dimension = static_cast<NyblerTextureViewDimension>(
    nybler::TextureViewDimension::D2);
  (void)device.create_texture_view(view_descriptor, view);

  NyblerBindGroupEntryEx entry{};
  entry.binding = 0;
  entry.texture_view = view.native_handle();
  NyblerBindGroupDescriptorEx group_descriptor{};
  group_descriptor.version = 1;
  group_descriptor.layout = layout;
  group_descriptor.entries = &entry;
  group_descriptor.entry_count = 1;
  nybler::BindGroup group;
  (void)device.create_bind_group_ex(group_descriptor, group);

  nybler::NyDepthStencilState depth_state{};
  depth_state.format = NYBLER_TEXTURE_FORMAT_DEPTH24_PLUS;
  depth_state.depth_compare = NYBLER_COMPARE_FUNCTION_LESS;
  nybler::NyRenderPipelineDescriptorEx pipeline_descriptor{};
  pipeline_descriptor.version = 1;
  pipeline_descriptor.base = &base_pipeline;
  pipeline_descriptor.sample_count = 4;
  pipeline_descriptor.depth_stencil = &depth_state;

  nybler::NyPipelineCacheDescriptor cache_descriptor{};
  cache_descriptor.version = 1;
  nybler::PipelineCache cache;
  (void)device.create_pipeline_cache(cache_descriptor, cache);
  pipeline_descriptor.cache = cache.native_handle();
  std::vector<std::uint8_t> cache_data;
  (void)cache.get_data(cache_data);
  (void)cache.data();
  nybler::RenderPipeline pipeline;
  (void)device.create_render_pipeline_ex(pipeline_descriptor, pipeline);

  nybler::NyDescriptorPoolDescriptor pool_descriptor{};
  pool_descriptor.version = 1;
  pool_descriptor.max_bind_groups = 1;
  nybler::DescriptorPool pool;
  (void)device.create_descriptor_pool(pool_descriptor, pool);
  (void)pool.create_bind_group(group_descriptor, group);

  nybler::NyRenderPassColorAttachmentEx color_attachment{};
  color_attachment.view = view.native_handle();
  color_attachment.load_op = NYBLER_LOAD_OP_CLEAR;
  color_attachment.store_op = NYBLER_STORE_OP_STORE;
  nybler::NyRenderPassDepthStencilAttachment depth_attachment{};
  depth_attachment.view = depth_view.native_handle();
  depth_attachment.depth_load_op = NYBLER_LOAD_OP_CLEAR;
  depth_attachment.depth_store_op = NYBLER_STORE_OP_STORE;
  nybler::NyRenderPassDescriptorEx pass_descriptor{};
  pass_descriptor.version = 1;
  pass_descriptor.color_attachments = &color_attachment;
  pass_descriptor.color_attachment_count = 1;
  pass_descriptor.depth_stencil_attachment = &depth_attachment;
  nybler::RenderPassEncoder ex_pass;
  (void)encoder.begin_render_pass_ex(pass_descriptor, ex_pass);
  ex_pass.set_pipeline(pipeline);
  ex_pass.set_bind_group(0, group);
  ex_pass.end();

  (void)encoder.generate_mipmaps(texture);
  (void)encoder.generate_mipmaps(texture.native_handle());
}

/* Compile-only coverage for the additive developer-experience wrapper. */
[[maybe_unused]] void developer_experience_wrapper_syntax(
  NyblerDevice *device,
  nybler::NyPicture &picture,
  nybler::NyCanvas &canvas,
  nybler::CommandEncoder &encoder,
  const nybler::NyViewport &viewport,
  const NyblerRenderPassDescriptor &render_pass
) {
  static_assert(
    nybler::flags(nybler::ShaderReloadFlag::ValidateOnly) ==
      NYBLER_SHADER_RELOAD_FLAG_VALIDATE_ONLY,
    "typed shader reload flags must match C flags"
  );
  static_assert(
    nybler::flags(
      nybler::DebugOverlayFlag::Frame, nybler::DebugOverlayFlag::Text) ==
      (NYBLER_DEBUG_OVERLAY_FLAG_FRAME | NYBLER_DEBUG_OVERLAY_FLAG_TEXT),
    "typed overlay flags must match C flags"
  );

  static const char wgsl[] =
    "@compute @workgroup_size(1)\nfn main() {}\n";
  nybler::ShaderModule module;
  (void)nybler::create_shader_module(
    device, nybler::ShaderFormat::WGSL, wgsl, sizeof(wgsl) - 1,
    "wrapper module", &module);
  std::uint32_t version = module.version();
  std::string error;
  nybler::NyShaderReloadDescriptor reload_descriptor{};
  reload_descriptor.version = 1;
  reload_descriptor.flags = nybler::flags(
    nybler::ShaderReloadFlag::ValidateOnly);
  reload_descriptor.format = NYBLER_SHADER_FORMAT_WGSL;
  reload_descriptor.source = wgsl;
  reload_descriptor.source_size = sizeof(wgsl) - 1;
  (void)module.reload(reload_descriptor, &version, &error);

  nybler::NyDebugOverlayDescriptor overlay_descriptor{};
  overlay_descriptor.version = 1;
  overlay_descriptor.flags = nybler::flags(
    nybler::DebugOverlayFlag::Frame,
    nybler::DebugOverlayFlag::Arena,
    nybler::DebugOverlayFlag::Text,
    nybler::DebugOverlayFlag::Shader);
  nybler::NyDebugOverlay overlay;
  (void)nybler::create_debug_overlay(device, overlay_descriptor, &overlay);
  nybler::NyFrameInfo frame{};
  nybler::NyVertexArenaStats arena{};
  nybler::NyTextRendererStats text{};
  overlay.set_frame_info(frame);
  overlay.set_arena_stats(arena);
  overlay.set_text_stats(text);
  overlay.set_shader_version("wrapper", version);
  (void)overlay.add_line(std::string("hello"));
  (void)overlay.build(picture);
  (void)overlay.record(canvas, encoder, viewport, render_pass);
  overlay.clear_lines();

  nybler::NyFrameCaptureDescriptor capture_descriptor{};
  capture_descriptor.version = 1;
  nybler::NyFrameCapture capture;
  (void)nybler::create_frame_capture(device, capture_descriptor, &capture);
  const std::vector<nybler::NyRect> dirty_rects{nybler::NyRect{}};
  (void)capture.begin(frame, viewport, dirty_rects);
  (void)capture.append_display_list(picture);
  (void)capture.end();
  const std::uint8_t *data = nullptr;
  std::size_t data_size = 0;
  (void)capture.get_data(&data, &data_size);
  (void)capture.write_file("unused-wrapper-capture.nyf");

  nybler::NyFrameReplayDescriptor replay_descriptor{};
  replay_descriptor.version = 1;
  nybler::NyFrameReplay replay;
  (void)nybler::create_frame_replay(
    device, replay_descriptor, data, data_size, &replay);
  (void)nybler::create_frame_replay_from_file(
    device, replay_descriptor, "unused-wrapper-capture.nyf", &replay);
  (void)replay.frame_count();
  nybler::NyFrameInfo replayed_frame{};
  nybler::NyViewport replayed_viewport{};
  NyblerDisplayList *borrowed_list = nullptr;
  (void)replay.frame_info(0, replayed_frame);
  (void)replay.viewport(0, replayed_viewport);
  (void)replay.display_list(0, &borrowed_list);
  (void)replay.dirty_rect_count(0);
  (void)replay.dirty_rect(0, 0);
  (void)replay.record_frame(0, canvas, encoder, render_pass);
}

}  // namespace

int main(int argc, char **argv) {
  static const std::uint32_t width = 4;
  static const std::uint32_t height = 4;
  static const std::uint32_t bytes_per_row = width * 4;
  static const std::size_t pixel_size = bytes_per_row * height;
  static const std::uint8_t texture_pixels[] = {
    255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255,
    255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255,
    255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255,
    255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255
  };

  nybler::Instance instance;
  NyblerAdapter *adapter = nullptr;
  NyblerDevice *device = nullptr;
  int ok = 1;

  if (nybler::init(nybler::Backend::MesaGL, true, nullptr, &instance) != NYBLER_OK ||
      nybler_instance_request_adapter(instance.native_handle(), &adapter) != NYBLER_OK) {
    std::fprintf(stderr, "cpp api smoke skipped: instance/adapter unavailable\n");
    nybler_adapter_release(adapter);
    return 0;
  }
  if (nybler_adapter_request_device(adapter, &device) != NYBLER_OK) {
    std::fprintf(stderr, "cpp api smoke skipped: local Mesa GL backend unavailable\n");
    nybler_adapter_release(adapter);
    return 0;
  }

  {
    NyblerTextureDescriptor texture_descriptor{};
    texture_descriptor.format = NYBLER_TEXTURE_FORMAT_RGBA8_UNORM;
    texture_descriptor.size = {width, height, 1};
    texture_descriptor.mip_level_count = 1;
    texture_descriptor.sample_count = 1;
    texture_descriptor.usage =
      NYBLER_TEXTURE_USAGE_RENDER_ATTACHMENT | NYBLER_TEXTURE_USAGE_COPY_SRC;
    texture_descriptor.initial_data = texture_pixels;

    NyblerBufferDescriptor buffer_descriptor{};
    buffer_descriptor.size = pixel_size;
    buffer_descriptor.usage = NYBLER_BUFFER_USAGE_COPY_DST;

    nybler::Texture texture;
    nybler::Buffer readback;
    nybler::Buffer values;
    nybler::CommandEncoder encoder;
    nybler::CommandBuffer commands;
    nybler::Queue queue = nybler::device_queue(device);

    ok = check(
      nybler::create_texture(device, texture_descriptor, &texture) == NYBLER_OK,
      "create texture wrapper"
    ) && ok;
    ok = check(
      nybler::create_buffer(device, buffer_descriptor, &readback) == NYBLER_OK,
      "create readback wrapper"
    ) && ok;
    buffer_descriptor.size = 8;
    ok = check(
      nybler::create_buffer(device, buffer_descriptor, &values) == NYBLER_OK,
      "create value buffer wrapper"
    ) && ok;

    const float written_float = 1.25f;
    float read_float = 0.0f;
    ok = check(values.write(0, written_float) == NYBLER_OK, "typed buffer write") && ok;
    ok = check(values.read(0, read_float) == NYBLER_OK, "typed buffer read") && ok;
    ok = check(read_float == written_float, "typed buffer round trip") && ok;

    const std::vector<std::uint8_t> written_bytes = {1, 2, 3, 4};
    std::vector<std::uint8_t> read_bytes;
    ok = check(values.write(4, written_bytes) == NYBLER_OK, "byte buffer write") && ok;
    ok = check(values.read(4, written_bytes.size(), read_bytes) == NYBLER_OK,
               "byte buffer read") && ok;
    ok = check(read_bytes == written_bytes, "byte buffer round trip") && ok;

    const nybler::NyColor clear_color{1.0f, 0.0f, 0.0f, 1.0f};
    NyblerRenderPassColorAttachment attachment{};
    attachment.texture = texture.native_handle();
    attachment.clear_value = clear_color;
    attachment.load_op = NYBLER_LOAD_OP_CLEAR;
    attachment.store_op = NYBLER_STORE_OP_STORE;

    NyblerRenderPassDescriptor pass_descriptor{};
    pass_descriptor.color_attachments = &attachment;
    pass_descriptor.color_attachment_count = 1;
    pass_descriptor.label = "cpp api clear";

    ok = check(
      nybler::create_command_encoder(device, &encoder) == NYBLER_OK,
      "create command encoder wrapper"
    ) && ok;

    nybler::RenderPassEncoder pass;
    ok = check(
      encoder.begin_render_pass(pass_descriptor, pass) == NYBLER_OK,
      "begin render pass wrapper"
    ) && ok;
    pass.end();
    ok = check(!pass.valid(), "render pass ends once") && ok;

    ok = check(
      encoder.copy_texture_to_buffer(
        texture, readback, {width, height, 1}, bytes_per_row) == NYBLER_OK,
      "copy texture to buffer wrapper"
    ) && ok;
    ok = check(encoder.finish(commands) == NYBLER_OK, "finish command buffer wrapper") && ok;
    ok = check(queue.submit(commands) == NYBLER_OK, "submit command buffer wrapper") && ok;
    ok = check(!commands.valid(), "submitted command buffer is consumed") && ok;

    std::vector<std::uint8_t> pixels;
    ok = check(
      readback.read(0, pixel_size, pixels) == NYBLER_OK,
      "read pixel wrapper"
    ) && ok;
    ok = check(
      pixels.size() == sizeof(texture_pixels) &&
        std::memcmp(pixels.data(), texture_pixels, sizeof(texture_pixels)) == 0,
      "readback matches cleared texture"
    ) && ok;

    nybler::NyPicture picture;
    ok = check(
      nybler::create_picture(&picture) == NYBLER_OK && picture.valid(),
      "create empty picture"
    ) && ok;
    const nybler::NyRect box{0.0f, 0.0f, 1.0f, 1.0f};
    const nybler::NyPaint paint{clear_color};
    ok = check(picture.append_rect(box, paint) == NYBLER_OK, "append rect") && ok;
    ok = check(picture.append_text("Ny", box, paint) == NYBLER_OK, "append text") && ok;
    ok = check(picture.length() == 2, "picture length") && ok;
    ok = check(
      picture.item(0) && picture.item(0)->kind == NYBLER_DISPLAY_ITEM_BOX,
      "picture rect item"
    ) && ok;
    ok = check(
      picture.item(1) && picture.item(1)->kind == NYBLER_DISPLAY_ITEM_TEXT,
      "picture text item"
    ) && ok;

    nybler::NyCanvas canvas;
    ok = check(
      nybler::create_canvas(device, &canvas) == NYBLER_OK,
      "create canvas wrapper"
    ) && ok;

    nybler::CommandEncoder draw_encoder;
    nybler::CommandBuffer draw_commands;
    const nybler::NyViewport viewport{width, height};

    ok = check(
      nybler::create_command_encoder(device, &draw_encoder) == NYBLER_OK,
      "create draw encoder"
    ) && ok;
    ok = check(
      canvas.draw_picture(picture, draw_encoder, viewport, pass_descriptor) == NYBLER_OK,
      "draw picture"
    ) && ok;
    ok = check(
      draw_encoder.finish(draw_commands) == NYBLER_OK,
      "finish draw commands"
    ) && ok;
    ok = check(queue.submit(draw_commands) == NYBLER_OK, "submit draw commands") && ok;

    ok = check(
      nybler::create_command_encoder(device, &draw_encoder) == NYBLER_OK,
      "create rect encoder"
    ) && ok;
    ok = check(
      canvas.draw_rect(box, paint, draw_encoder, viewport, pass_descriptor) == NYBLER_OK,
      "draw rect"
    ) && ok;
    ok = check(
      draw_encoder.finish(draw_commands) == NYBLER_OK,
      "finish rect commands"
    ) && ok;
    ok = check(queue.submit(draw_commands) == NYBLER_OK, "submit rect commands") && ok;

    if (argc > 1) {
      nybler::NyFont font;
      ok = check(
        nybler::create_font(device, argv[1], 16.0f, &font) == NYBLER_OK,
        "create font wrapper"
      ) && ok;
      if (font.valid()) {
        ok = check(
          nybler::create_command_encoder(device, &draw_encoder) == NYBLER_OK,
          "create text encoder"
        ) && ok;
        ok = check(
          canvas.draw_text(
            "Ny", box, paint, font, draw_encoder, viewport, pass_descriptor) == NYBLER_OK,
          "draw text"
        ) && ok;
        ok = check(
          draw_encoder.finish(draw_commands) == NYBLER_OK,
          "finish text commands"
        ) && ok;
        ok = check(queue.submit(draw_commands) == NYBLER_OK, "submit text commands") && ok;
        canvas.clear_font();
      }
    }
  }

  nybler_device_release(device);
  nybler_adapter_release(adapter);

  if (ok) {
    std::puts(
      "nybler cpp api smoke: buffer/NyCanvas/NyFont wrappers, picture drawing, copy/readback ok");
  }
  return ok ? 0 : 1;
}
