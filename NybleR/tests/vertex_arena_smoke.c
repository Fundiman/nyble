#include "nybler/nybler.h"

#include <stdio.h>
#include <string.h>

static int check(int condition, const char *message) {
  if (condition) return 1;
  fprintf(stderr, "vertex arena smoke failed: %s\n", message);
  return 0;
}

static NyblerResult record_frame(
  NyblerDevice *device,
  NyblerPainter *painter,
  const NyblerViewport *viewport,
  const NyblerDisplayList *list,
  NyblerTexture *target
) {
  NyblerRenderPassColorAttachment attachment;
  NyblerRenderPassDescriptor render_pass;
  NyblerCommandEncoder *encoder = NULL;
  NyblerCommandBuffer *commands = NULL;
  NyblerResult result;

  result = nybler_device_create_command_encoder(device, &encoder);
  if (result != NYBLER_OK) return result;

  memset(&attachment, 0, sizeof(attachment));
  attachment.texture = target;
  attachment.load_op = NYBLER_LOAD_OP_CLEAR;
  attachment.store_op = NYBLER_STORE_OP_STORE;
  memset(&render_pass, 0, sizeof(render_pass));
  render_pass.color_attachments = &attachment;
  render_pass.color_attachment_count = 1;
  render_pass.label = "vertex arena frame";

  result = nybler_painter_record(
    painter, encoder, viewport, list, &render_pass);
  if (result == NYBLER_OK) {
    result = nybler_command_encoder_finish(encoder, &commands);
  }
  nybler_command_buffer_release(commands);
  nybler_command_encoder_release(encoder);
  return result;
}

static NyblerResult append_rects(NyblerDisplayList *list, size_t count) {
  NyblerRect rect;
  NyblerColor color;
  size_t i;

  memset(&rect, 0, sizeof(rect));
  memset(&color, 0, sizeof(color));
  color.a = 1.0f;
  rect.width = 8.0f;
  rect.height = 8.0f;
  for (i = 0; i < count; ++i) {
    rect.x = (float)(i % 16);
    rect.y = (float)(i / 16);
    const NyblerResult result = nybler_display_list_append_rect(
      list, &rect, &color);
    if (result != NYBLER_OK) return result;
  }
  return NYBLER_OK;
}

int main(void) {
  static const NyblerViewport viewport = {128.0f, 128.0f};

  NyblerInitOptions options = {1, NYBLER_BACKEND_SOFTWARE, 1, NULL};
  NyblerVertexArenaDescriptor descriptor = {1, 256, 1024, 0};
  NyblerVertexArenaStats stats;
  NyblerTextureDescriptor texture_descriptor;
  NyblerDisplayList *small_list = NULL;
  NyblerDisplayList *large_list = NULL;
  NyblerInstance *instance = NULL;
  NyblerAdapter *adapter = NULL;
  NyblerDevice *device = NULL;
  NyblerTexture *target = NULL;
  NyblerPainter *painter = NULL;
  NyblerVertexArena *arena = NULL;
  NyblerVertexArena *grown = NULL;
  int ok = 1;

  ok = check(nybler_init(&options, &instance) == NYBLER_OK, "init software") && ok;
  ok = check(
    nybler_instance_request_adapter(instance, &adapter) == NYBLER_OK,
    "request adapter"
  ) && ok;
  ok = check(
    nybler_adapter_request_device(adapter, &device) == NYBLER_OK,
    "request device"
  ) && ok;
  if (!device) {
    nybler_adapter_release(adapter);
    nybler_shutdown(instance);
    return 0;
  }

  memset(&texture_descriptor, 0, sizeof(texture_descriptor));
  texture_descriptor.format = NYBLER_TEXTURE_FORMAT_RGBA8_UNORM;
  texture_descriptor.size.width = 128;
  texture_descriptor.size.height = 128;
  texture_descriptor.size.depth_or_array_layers = 1;
  texture_descriptor.mip_level_count = 1;
  texture_descriptor.sample_count = 1;
  texture_descriptor.usage = NYBLER_TEXTURE_USAGE_RENDER_ATTACHMENT;
  ok = check(
    nybler_device_create_texture(device, &texture_descriptor, &target) == NYBLER_OK,
    "create target texture"
  ) && ok;

  ok = check(
    nybler_display_list_create(&small_list) == NYBLER_OK &&
      append_rects(small_list, 4) == NYBLER_OK,
    "build small display list"
  ) && ok;
  ok = check(
    nybler_display_list_create(&large_list) == NYBLER_OK &&
      append_rects(large_list, 600) == NYBLER_OK,
    "build large display list"
  ) && ok;
  ok = check(
    nybler_painter_create(device, &painter) == NYBLER_OK,
    "create painter"
  ) && ok;

  /* Invalid versioned descriptors are rejected without allocating an arena. */
  {
    NyblerVertexArenaDescriptor invalid = descriptor;
    invalid.version = 0;
    ok = check(
      nybler_vertex_arena_create(device, &invalid, &arena) ==
        NYBLER_ERROR_UNSUPPORTED,
      "reject unknown descriptor version"
    ) && ok;
    invalid = descriptor;
    invalid.flags = 1;
    ok = check(
      nybler_vertex_arena_create(device, &invalid, &arena) ==
        NYBLER_ERROR_UNSUPPORTED,
      "reject unknown flags"
    ) && ok;
    invalid = descriptor;
    invalid.initial_vertex_capacity = 2048;
    ok = check(
      nybler_vertex_arena_create(device, &invalid, &arena) ==
        NYBLER_ERROR_INVALID_ARGUMENT,
      "reject initial capacity above maximum"
    ) && ok;
    ok = check(
      nybler_vertex_arena_create(NULL, &descriptor, &arena) ==
        NYBLER_ERROR_INVALID_ARGUMENT,
      "reject null device"
    ) && ok;
  }

  ok = check(
    nybler_vertex_arena_create(device, &descriptor, &arena) == NYBLER_OK,
    "create bounded arena"
  ) && ok;
  nybler_vertex_arena_get_stats(arena, &stats);
  ok = check(
    stats.frames_recorded == 0 && stats.host_allocations == 2 &&
      stats.buffer_creations == 2 && stats.buffer_reuses == 0 &&
      stats.buffer_growths == 0 && stats.color_capacity == 256 &&
      stats.text_capacity == 256 && stats.stream_count == 2,
    "initial arena stats"
  ) && ok;
  nybler_vertex_arena_get_stats(NULL, &stats);
  ok = check(stats.frames_recorded == 0, "null arena stats are zeroed") && ok;

  nybler_painter_set_vertex_arena(painter, arena);
  ok = check(
    record_frame(device, painter, &viewport, small_list, target) == NYBLER_OK,
    "record first arena frame"
  ) && ok;
  ok = check(
    record_frame(device, painter, &viewport, small_list, target) == NYBLER_OK,
    "record second arena frame"
  ) && ok;
  nybler_vertex_arena_get_stats(arena, &stats);
  ok = check(
    stats.frames_recorded == 2 && stats.buffer_reuses == 2 &&
      stats.buffer_creations == 2 && stats.buffer_growths == 0 &&
      stats.host_allocations == 2,
    "reused host memory and GPU buffers"
  ) && ok;

  ok = check(
    record_frame(device, painter, &viewport, large_list, target) ==
      NYBLER_ERROR_INVALID_ARGUMENT,
    "reject frame above arena maximum"
  ) && ok;
  nybler_vertex_arena_get_stats(arena, &stats);
  ok = check(stats.frames_recorded == 2, "rejected frame has no stats effect") && ok;

  /* An unbounded arena grows geometrically, not once per frame. */
  {
    NyblerVertexArenaDescriptor unbounded = {1, 8, 0, 0};
    ok = check(
      nybler_vertex_arena_create(device, &unbounded, &grown) == NYBLER_OK,
      "create unbounded arena"
    ) && ok;
  }
  nybler_painter_set_vertex_arena(painter, grown);
  ok = check(
    record_frame(device, painter, &viewport, large_list, target) == NYBLER_OK,
    "record growing arena frame"
  ) && ok;
  nybler_vertex_arena_get_stats(grown, &stats);
  ok = check(
    stats.frames_recorded == 1 && stats.buffer_reuses == 0 &&
      stats.buffer_growths > 0 && stats.host_allocations > 2 &&
      stats.color_capacity >= 600 * 6 && stats.stream_count == 2,
    "geometric arena growth"
  ) && ok;
  ok = check(
    record_frame(device, painter, &viewport, large_list, target) == NYBLER_OK,
    "record frame after growth"
  ) && ok;
  nybler_vertex_arena_get_stats(grown, &stats);
  ok = check(
    stats.frames_recorded == 2 && stats.buffer_reuses == 1 &&
      stats.buffer_growths > 0,
    "reuse after growth"
  ) && ok;

  /* Clearing the arena restores the original per-frame painter path. */
  nybler_painter_set_vertex_arena(painter, NULL);
  ok = check(
    record_frame(device, painter, &viewport, small_list, target) == NYBLER_OK,
    "record detached frame"
  ) && ok;
  nybler_vertex_arena_get_stats(grown, &stats);
  ok = check(stats.frames_recorded == 2, "detached painter does not use arena") && ok;

  nybler_painter_set_vertex_arena(painter, NULL);
  nybler_vertex_arena_release(grown);
  nybler_vertex_arena_release(arena);
  nybler_painter_release(painter);
  nybler_display_list_release(large_list);
  nybler_display_list_release(small_list);
  nybler_texture_release(target);
  nybler_device_release(device);
  nybler_adapter_release(adapter);
  nybler_shutdown(instance);

  if (ok) puts("nybler vertex arena smoke: reuse, growth, limits, and stats ok");
  return ok ? 0 : 1;
}
