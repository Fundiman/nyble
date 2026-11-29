/* Buildable C++ quick start: build a retained NyPicture, play it through
 * NyCanvas, and read back a green rectangle. It uses the retained vertex arena
 * so host staging and GPU vertex buffers are reused across frames. Mesa GL is
 * requested because the CPU software fallback clears but does not rasterize
 * draw commands; the example skips cleanly when Mesa GL is unavailable.
 *
 *   c++ -std=c++17 -I<prefix>/include paint_rect.cpp \
 *     $(pkg-config --cflags --static --libs nybler) -o paint_rect */
#include "nybler/nybler.hpp"

#include <cstdio>
#include <cstring>
#include <vector>

namespace {

bool check(NyblerResult result, const char *message) {
  if (result == NYBLER_OK) return true;
  std::fprintf(stderr, "paint rect failed: %s: %s\n",
               message, nybler::result_string(result));
  return false;
}

int paint_rect(NyblerDevice *device) {
  static const std::uint32_t width = 32;
  static const std::uint32_t height = 32;
  static const std::uint32_t bytes_per_row = width * 4;
  static const std::size_t pixel_bytes = bytes_per_row * height;

  nybler::Queue queue = nybler::device_queue(device);
  if (!queue.valid()) {
    std::fprintf(stderr, "paint rect failed: device queue unavailable\n");
    return 0;
  }

  /* The arena is declared before the canvas so it outlives the borrower. */
  nybler::NyVertexArena arena;
  NyblerVertexArenaDescriptor arena_descriptor{};
  arena_descriptor.version = 1;
  arena_descriptor.initial_vertex_capacity = 256;
  arena_descriptor.max_vertex_capacity = 1024;

  nybler::NyCanvas canvas;
  nybler::Texture target;
  nybler::Buffer readback;
  nybler::CommandEncoder encoder;
  nybler::CommandBuffer commands;
  nybler::NyPicture picture;
  std::vector<std::uint8_t> pixels;

  if (!check(nybler::create_vertex_arena(device, arena_descriptor, &arena),
             "create vertex arena") ||
      !check(nybler::create_canvas(device, &canvas), "create canvas")) {
    return 0;
  }
  canvas.set_vertex_arena(arena);

  NyblerTextureDescriptor texture_descriptor{};
  texture_descriptor.format = NYBLER_TEXTURE_FORMAT_RGBA8_UNORM;
  texture_descriptor.size.width = width;
  texture_descriptor.size.height = height;
  texture_descriptor.size.depth_or_array_layers = 1;
  texture_descriptor.mip_level_count = 1;
  texture_descriptor.sample_count = 1;
  texture_descriptor.usage = nybler::flags(nybler::TextureUsage::RenderAttachment,
                                           nybler::TextureUsage::CopySrc);
  if (!check(nybler::create_texture(device, texture_descriptor, &target),
             "create target texture")) {
    return 0;
  }

  NyblerBufferDescriptor buffer_descriptor{};
  buffer_descriptor.size = pixel_bytes;
  buffer_descriptor.usage = nybler::flags(nybler::BufferUsage::CopyDst);
  if (!check(nybler::create_buffer(device, buffer_descriptor, &readback),
             "create readback buffer") ||
      !check(nybler::create_command_encoder(device, &encoder),
             "create command encoder") ||
      !check(nybler::create_picture(&picture), "create picture")) {
    return 0;
  }

  const nybler::NyRect rect{4.0f, 4.0f, 16.0f, 16.0f};
  const nybler::NyPaint paint{nybler::NyColor{0.0f, 1.0f, 0.0f, 1.0f}};
  if (!check(picture.append_rect(rect, paint), "append rect")) return 0;

  NyblerRenderPassColorAttachment attachment{};
  attachment.texture = target.native_handle();
  attachment.clear_value = nybler::NyColor{0.0f, 0.0f, 0.0f, 1.0f};
  attachment.load_op = NYBLER_LOAD_OP_CLEAR;
  attachment.store_op = NYBLER_STORE_OP_STORE;

  NyblerRenderPassDescriptor render_pass{};
  render_pass.color_attachments = &attachment;
  render_pass.color_attachment_count = 1;
  render_pass.label = "paint rect example";

  const nybler::NyViewport viewport{
    static_cast<float>(width), static_cast<float>(height)};
  if (!check(canvas.draw_picture(picture, encoder, viewport, render_pass),
             "record picture")) {
    return 0;
  }

  const NyblerExtent3D copy_size{width, height, 1};
  if (!check(encoder.copy_texture_to_buffer(target, readback, copy_size, bytes_per_row),
             "record readback copy") ||
      !check(encoder.finish(commands), "finish command buffer") ||
      !check(queue.submit(commands), "submit command buffer")) {
    return 0;
  }

  if (!check(readback.read(0, pixel_bytes, pixels), "read pixel")) return 0;
  const std::size_t offset = (8 * width + 8) * 4;
  if (pixels.size() < offset + 4 || pixels[offset + 1] != 255) {
    std::fprintf(stderr, "paint rect failed: expected a green rectangle\n");
    return 0;
  }

  const NyblerVertexArenaStats stats = arena.stats();
  canvas.clear_vertex_arena();
  std::printf(
    "nybler paint rect example: green rect readback ok, arena frames=%u reuses=%u\n",
    static_cast<unsigned>(stats.frames_recorded),
    static_cast<unsigned>(stats.buffer_reuses));
  return 1;
}

}  // namespace

int main() {
  nybler::Instance instance;
  const NyblerResult init_result =
    nybler::init(nybler::Backend::MesaGL, true, nullptr, &instance);
  if (init_result != NYBLER_OK) {
    std::printf("nybler paint rect example: skipped (%s)\n",
                nybler::result_string(init_result));
    return 0;
  }

  NyblerAdapter *adapter = nullptr;
  NyblerDevice *device = nullptr;
  if (nybler_instance_request_adapter(instance.native_handle(), &adapter) != NYBLER_OK ||
      nybler_adapter_request_device(adapter, &device) != NYBLER_OK) {
    std::puts("nybler paint rect example: skipped (no adapter/device)");
    nybler_adapter_release(adapter);
    return 0;
  }

  const int ok = paint_rect(device);
  nybler_device_release(device);
  nybler_adapter_release(adapter);
  return ok ? 0 : 1;
}
