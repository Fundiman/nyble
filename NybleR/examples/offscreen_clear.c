/* Minimal C quick start: create a headless device, clear an offscreen texture,
 * copy it to a buffer, and read one pixel back.
 *
 *   cc -std=c11 -I<prefix>/include offscreen_clear.c \
 *     $(pkg-config --cflags --static --libs nybler) -o offscreen_clear
 *
 * The package-config command assumes PKG_CONFIG_PATH points at
 * <prefix>/lib/pkgconfig. */
#include "nybler/nybler.h"

#include <stdio.h>
#include <string.h>

static int check(NyblerResult result, const char *message) {
  if (result == NYBLER_OK) return 1;
  fprintf(stderr, "offscreen clear failed: %s: %s\n",
          message, nybler_result_string(result));
  return 0;
}

int main(void) {
  static const uint32_t width = 8;
  static const uint32_t height = 8;
  static const uint32_t bytes_per_row = width * 4;
  static const uint64_t pixel_bytes = bytes_per_row * height;

  NyblerInitOptions options = {1, NYBLER_BACKEND_SOFTWARE, 1, NULL};
  NyblerTextureDescriptor texture_descriptor;
  NyblerBufferDescriptor buffer_descriptor;
  NyblerRenderPassColorAttachment attachment;
  NyblerRenderPassDescriptor render_pass;
  NyblerImageCopyTexture source;
  NyblerImageCopyBuffer destination;
  NyblerExtent3D copy_size = {width, height, 1};
  NyblerInstance *instance = NULL;
  NyblerAdapter *adapter = NULL;
  NyblerDevice *device = NULL;
  NyblerQueue *queue = NULL;
  NyblerTexture *texture = NULL;
  NyblerBuffer *readback = NULL;
  NyblerCommandEncoder *encoder = NULL;
  NyblerRenderPassEncoder *pass = NULL;
  NyblerCommandBuffer *commands = NULL;
  uint8_t pixel[4] = {0, 0, 0, 0};
  int ok = 1;

  if (!check(nybler_init(&options, &instance), "initialize") ||
      !check(nybler_instance_request_adapter(instance, &adapter), "request adapter") ||
      !check(nybler_adapter_request_device(adapter, &device), "request device")) {
    ok = 0;
    goto done;
  }
  queue = nybler_device_get_queue(device);
  if (!queue) {
    fprintf(stderr, "offscreen clear failed: device queue unavailable\n");
    ok = 0;
    goto done;
  }

  memset(&texture_descriptor, 0, sizeof(texture_descriptor));
  texture_descriptor.format = NYBLER_TEXTURE_FORMAT_RGBA8_UNORM;
  texture_descriptor.size.width = width;
  texture_descriptor.size.height = height;
  texture_descriptor.size.depth_or_array_layers = 1;
  texture_descriptor.mip_level_count = 1;
  texture_descriptor.sample_count = 1;
  texture_descriptor.usage =
    NYBLER_TEXTURE_USAGE_RENDER_ATTACHMENT | NYBLER_TEXTURE_USAGE_COPY_SRC;
  if (!check(nybler_device_create_texture(device, &texture_descriptor, &texture),
             "create target texture")) {
    ok = 0;
    goto done;
  }

  memset(&buffer_descriptor, 0, sizeof(buffer_descriptor));
  buffer_descriptor.size = pixel_bytes;
  buffer_descriptor.usage = NYBLER_BUFFER_USAGE_COPY_DST;
  if (!check(nybler_device_create_buffer(device, &buffer_descriptor, &readback),
             "create readback buffer") ||
      !check(nybler_device_create_command_encoder(device, &encoder),
             "create command encoder")) {
    ok = 0;
    goto done;
  }

  memset(&attachment, 0, sizeof(attachment));
  attachment.texture = texture;
  attachment.clear_value = (NyblerColor){1.0f, 0.0f, 0.0f, 1.0f};
  attachment.load_op = NYBLER_LOAD_OP_CLEAR;
  attachment.store_op = NYBLER_STORE_OP_STORE;

  memset(&render_pass, 0, sizeof(render_pass));
  render_pass.color_attachments = &attachment;
  render_pass.color_attachment_count = 1;
  render_pass.label = "offscreen clear";
  if (!check(nybler_command_encoder_begin_render_pass(encoder, &render_pass, &pass),
             "begin render pass")) {
    ok = 0;
    goto done;
  }
  nybler_render_pass_end(pass);
  pass = NULL;

  memset(&source, 0, sizeof(source));
  source.texture = texture;
  memset(&destination, 0, sizeof(destination));
  destination.buffer = readback;
  destination.bytes_per_row = bytes_per_row;

  if (!check(nybler_command_encoder_copy_texture_to_buffer(
               encoder, &source, &destination, &copy_size),
             "record readback copy") ||
      !check(nybler_command_encoder_finish(encoder, &commands),
             "finish command buffer") ||
      !check(nybler_queue_submit(queue, 1, &commands),
             "submit command buffer")) {
    ok = 0;
    goto done;
  }
  commands = NULL; /* nybler_queue_submit() consumed it. */

  if (!check(nybler_buffer_read(readback, 0, pixel, sizeof(pixel)),
             "read pixel")) {
    ok = 0;
    goto done;
  }
  if (pixel[0] != 255 || pixel[3] != 255) {
    fprintf(stderr, "offscreen clear failed: unexpected pixel %u,%u,%u,%u\n",
            pixel[0], pixel[1], pixel[2], pixel[3]);
    ok = 0;
  }

done:
  nybler_command_buffer_release(commands);
  nybler_command_encoder_release(encoder);
  nybler_buffer_release(readback);
  nybler_texture_release(texture);
  nybler_device_release(device);
  nybler_adapter_release(adapter);
  nybler_shutdown(instance);
  if (ok) {
    printf("nybler offscreen clear example: %ux%u RGBA8 readback ok\n", width, height);
  }
  return ok ? 0 : 1;
}
