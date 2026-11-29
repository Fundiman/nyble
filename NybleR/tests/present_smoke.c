#include "nybler/nybler.h"

#include <stdint.h>
#include <stdio.h>

static int check(int condition, const char *message) {
  if (condition) return 1;
  fprintf(stderr, "present smoke failed: %s\n", message);
  return 0;
}

int main(void) {
  NyblerInitOptions options = {1, NYBLER_BACKEND_AUTO, 0, NULL};
  NyblerSurfaceDescriptorEx surface_descriptor_ex = {
    1, 0, {64, 64, "NybleR present smoke"}, NYBLER_PRESENT_MODE_FIFO
  };
  NyblerSurfaceDescriptorEx invalid_descriptor = {
    2, 0, {64, 64, "NybleR present smoke"}, NYBLER_PRESENT_MODE_FIFO
  };
  NyblerSurface *invalid_surface = (NyblerSurface *)0x1;
  NyblerBufferDescriptor readback_descriptor = {
    256, NYBLER_BUFFER_USAGE_COPY_DST | NYBLER_BUFFER_USAGE_MAP_READ,
    NULL, "present readback"
  };
  NyblerColor clear = {1.0f, 0.0f, 0.0f, 1.0f};
  NyblerRenderPassColorAttachment attachment;
  NyblerRenderPassDescriptor render_pass_descriptor;
  NyblerImageCopyTexture source;
  NyblerImageCopyBuffer destination;
  NyblerExtent3D copy_size = {1, 1, 1};
  NyblerInstance *instance = NULL;
  NyblerAdapter *adapter = NULL;
  NyblerDevice *device = NULL;
  NyblerSurface *surface = NULL;
  NyblerTexture *texture = NULL;
  NyblerBuffer *readback = NULL;
  NyblerCommandEncoder *encoder = NULL;
  NyblerRenderPassEncoder *pass = NULL;
  NyblerCommandBuffer *commands = NULL;
  uint8_t pixels[4] = {0, 0, 0, 0};
  uint32_t width = 0;
  uint32_t height = 0;
  NyblerResult result;
  int ok = 1;

  if (nybler_init(&options, &instance) != NYBLER_OK ||
      !instance ||
      nybler_instance_request_adapter(instance, &adapter) != NYBLER_OK ||
      !adapter ||
      nybler_adapter_request_device(adapter, &device) != NYBLER_OK ||
      !device) {
    fprintf(stderr, "present smoke failed: device creation\n");
    nybler_device_release(device);
    nybler_adapter_release(adapter);
    nybler_shutdown(instance);
    return 0;
  }

  ok &= check(
    nybler_device_create_surface_ex(device, &invalid_descriptor, &invalid_surface) ==
        NYBLER_ERROR_INVALID_ARGUMENT &&
      invalid_surface == NULL,
    "invalid surface descriptor rejected"
  );
  result = nybler_device_create_surface_ex(
    device, &surface_descriptor_ex, &surface);
  if (result == NYBLER_ERROR_BACKEND_UNAVAILABLE ||
      result == NYBLER_ERROR_UNSUPPORTED) {
    printf("present smoke: skipped (no windowed backend available)\n");
    nybler_device_release(device);
    nybler_adapter_release(adapter);
    nybler_shutdown(instance);
    return 0;
  }
  if (result != NYBLER_OK || !surface) {
    fprintf(stderr, "present smoke failed: surface creation (%d)\n", (int)result);
    nybler_surface_release(surface);
    nybler_device_release(device);
    nybler_adapter_release(adapter);
    nybler_shutdown(instance);
    return 0;
  }

  printf("present smoke: backend %d\n", (int)nybler_surface_backend(surface));
  ok &= check(
    (nybler_surface_get_supported_present_modes(surface) &
     NYBLER_PRESENT_MODE_FIFO) != 0,
    "FIFO present mode supported"
  );
  ok &= check(
    nybler_surface_get_present_mode(surface) == NYBLER_PRESENT_MODE_FIFO,
    "FIFO is the initial mode"
  );
  if (nybler_surface_get_supported_present_modes(surface) &
      NYBLER_PRESENT_MODE_MAILBOX) {
    ok &= check(
      nybler_surface_set_present_mode(surface, NYBLER_PRESENT_MODE_MAILBOX) ==
          NYBLER_OK &&
        nybler_surface_get_present_mode(surface) == NYBLER_PRESENT_MODE_MAILBOX,
      "select mailbox present mode"
    );
    ok &= check(
      nybler_surface_set_present_mode(surface, NYBLER_PRESENT_MODE_FIFO) ==
          NYBLER_OK &&
        nybler_surface_get_present_mode(surface) == NYBLER_PRESENT_MODE_FIFO,
      "restore FIFO present mode"
    );
  } else {
    ok &= check(
      nybler_surface_set_present_mode(surface, NYBLER_PRESENT_MODE_MAILBOX) ==
        NYBLER_ERROR_UNSUPPORTED,
      "unsupported present mode rejected"
    );
  }
  texture = nybler_surface_current_texture(surface);
  ok &= check(texture != NULL, "surface current texture");
  ok &= check(
    nybler_surface_get_size(surface, &width, &height) == NYBLER_OK &&
      width != 0 && height != 0,
    "surface size");

  if (ok) {
    result = nybler_device_create_buffer(device, &readback_descriptor, &readback);
    ok &= check(result == NYBLER_OK && readback != NULL, "readback buffer");
  }
  if (ok) {
    result = nybler_device_create_command_encoder(device, &encoder);
    ok &= check(result == NYBLER_OK && encoder != NULL, "command encoder");
  }

  if (ok) {
    attachment.texture = texture;
    attachment.clear_value = clear;
    attachment.load_op = NYBLER_LOAD_OP_CLEAR;
    attachment.store_op = NYBLER_STORE_OP_STORE;
    render_pass_descriptor.color_attachments = &attachment;
    render_pass_descriptor.color_attachment_count = 1;
    render_pass_descriptor.label = "present clear";

    result = nybler_command_encoder_begin_render_pass(
      encoder, &render_pass_descriptor, &pass);
    ok &= check(result == NYBLER_OK && pass != NULL, "render pass");
    if (pass) nybler_render_pass_end(pass);
  }

  if (ok) {
    source.texture = texture;
    source.mip_level = 0;
    source.origin.x = 0;
    source.origin.y = 0;
    source.origin.z = 0;
    destination.buffer = readback;
    destination.offset = 0;
    destination.bytes_per_row = readback_descriptor.size;
    destination.rows_per_image = 1;
    result = nybler_command_encoder_copy_texture_to_buffer(
      encoder, &source, &destination, &copy_size);
    ok &= check(result == NYBLER_OK, "texture copy");
  }

  if (ok) {
    result = nybler_command_encoder_finish(encoder, &commands);
    ok &= check(result == NYBLER_OK && commands != NULL, "command buffer finish");
  }
  if (ok) {
    NyblerQueue *queue = nybler_device_get_queue(device);
    ok &= check(queue != NULL, "device queue");
    if (queue) {
      result = nybler_queue_submit(queue, 1, &commands);
      commands = NULL;
      ok &= check(result == NYBLER_OK, "queue submit");
    }
  }

  if (ok) {
    result = nybler_buffer_read(readback, 0, pixels, sizeof(pixels));
    ok &= check(result == NYBLER_OK, "pixel readback");
    /* RGBA8 stores red first; BGRA8 stores blue first. */
    ok &= check(
      (pixels[0] == 255 && pixels[1] == 0 && pixels[2] == 0 &&
       pixels[3] == 255) ||
        (pixels[0] == 0 && pixels[1] == 0 && pixels[2] == 255 &&
         pixels[3] == 255),
      "cleared pixel");
  }

  if (ok) {
    nybler_surface_poll_events(surface);
    result = nybler_surface_present(surface);
    ok &= check(result == NYBLER_OK, "surface present");
  }

  nybler_command_buffer_release(commands);
  nybler_command_encoder_release(encoder);
  nybler_buffer_release(readback);
  nybler_surface_release(surface);
  nybler_device_release(device);
  nybler_adapter_release(adapter);
  nybler_shutdown(instance);

  if (ok) puts("present smoke: ok");
  return ok ? 0 : 1;
}
