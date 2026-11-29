#include "nybler/nybler.h"

#include <stdio.h>
#include <string.h>

static int check(int condition, const char *message) {
  if (condition) return 1;
  fprintf(stderr, "compute red smoke failed: %s\n", message);
  return 0;
}

int main(void) {
  static const char compute_source[] =
    "@group(0) @binding(0) var<storage, read_write> pixel: array<u32>;\n"
    "@compute @workgroup_size(1) fn make_red() {\n"
    "  pixel[0] = 4278190335u;\n"
    "}\n";
  static const unsigned char expected[4] = {0xff, 0x00, 0x00, 0xff};
  static const NyblerBindGroupLayoutEntry layout_entry = {
    0, NYBLER_SHADER_STAGE_COMPUTE, NYBLER_BINDING_TYPE_STORAGE_BUFFER, 0
  };

  NyblerInitOptions options = {1, NYBLER_BACKEND_VULKAN, 0, NULL};
  NyblerSurfaceDescriptorEx surface_descriptor = {
    1, 0, {64, 64, "NybleR compute red smoke"}, NYBLER_PRESENT_MODE_FIFO
  };
  NyblerBufferDescriptor buffer_descriptor;
  NyblerBindGroupLayoutDescriptor layout_descriptor;
  NyblerComputePipelineDescriptor pipeline_descriptor;
  NyblerComputePassDescriptor pass_descriptor;
  NyblerBindGroupDescriptor group_descriptor;
  NyblerBindGroupEntry group_entry;
  NyblerBufferCopyDescriptor copy;
  NyblerBindGroupLayout *layout = NULL;
  NyblerBindGroup *group = NULL;
  NyblerShaderModule *module = NULL;
  NyblerComputePipeline *pipeline = NULL;
  NyblerBuffer *storage = NULL;
  NyblerBuffer *readback = NULL;
  NyblerCommandEncoder *encoder = NULL;
  NyblerComputePassEncoder *pass = NULL;
  NyblerCommandBuffer *commands = NULL;
  NyblerQueue *queue = NULL;
  NyblerInstance *instance = NULL;
  NyblerAdapter *adapter = NULL;
  NyblerDevice *device = NULL;
  NyblerSurface *surface = NULL;
  unsigned char pixels[4] = {0};
  NyblerResult status;
  int ok = 1;

  ok = check(nybler_init(&options, &instance) == NYBLER_OK, "init") && ok;
  ok = check(
    nybler_instance_request_adapter(instance, &adapter) == NYBLER_OK,
    "request adapter"
  ) && ok;
  if (!instance || !adapter) goto done;

  /* Vulkan compute needs a windowed device; skip cleanly where there is no
   * Vulkan surface instead of silently falling back to the software backend. */
  status = nybler_adapter_request_device(adapter, &device);
  if (status == NYBLER_ERROR_BACKEND_UNAVAILABLE ||
      status == NYBLER_ERROR_UNSUPPORTED) {
    printf(
      "nybler compute red smoke: skipped (no Vulkan backend: %d)\n",
      (int)status);
    goto done;
  }
  if (!check(status == NYBLER_OK && device, "request Vulkan device")) {
    ok = 0;
    goto done;
  }
  status = nybler_device_create_surface_ex(
    device, &surface_descriptor, &surface);
  if (status == NYBLER_ERROR_BACKEND_UNAVAILABLE ||
      status == NYBLER_ERROR_UNSUPPORTED) {
    printf(
      "nybler compute red smoke: skipped (no Vulkan surface: %d)\n",
      (int)status);
    goto done;
  }
  if (!check(status == NYBLER_OK && surface, "create Vulkan surface")) {
    ok = 0;
    goto done;
  }
  ok = check(
    nybler_surface_backend(surface) == NYBLER_BACKEND_VULKAN,
    "surface uses Vulkan"
  ) && ok;

  queue = nybler_device_get_queue(device);
  if (!queue) {
    ok = check(0, "request queue") && ok;
    goto done;
  }

  memset(&layout_descriptor, 0, sizeof(layout_descriptor));
  layout_descriptor.entries = &layout_entry;
  layout_descriptor.entry_count = 1;
  layout_descriptor.label = "compute red layout";
  status = nybler_device_create_bind_group_layout(
    device, &layout_descriptor, &layout);
  if (!check(status == NYBLER_OK && layout, "create compute layout")) {
    ok = 0;
    goto done;
  }

  status = nybler_shader_module_create(
    device, NYBLER_SHADER_FORMAT_WGSL, compute_source,
    sizeof(compute_source) - 1, "compute red", &module);
  if (!check(status == NYBLER_OK && module, "create WGSL module")) {
    ok = 0;
    goto done;
  }

  memset(&pipeline_descriptor, 0, sizeof(pipeline_descriptor));
  pipeline_descriptor.module = module;
  pipeline_descriptor.entry_point = "make_red";
  pipeline_descriptor.layout = layout;
  status = nybler_device_create_compute_pipeline(
    device, &pipeline_descriptor, &pipeline);
  if (status == NYBLER_ERROR_UNSUPPORTED ||
      status == NYBLER_ERROR_BACKEND_UNAVAILABLE) {
    printf("nybler compute red smoke: skipped (compute unsupported: %d)\n",
      (int)status);
    goto done;
  }
  if (!check(status == NYBLER_OK && pipeline, "create compute pipeline")) {
    ok = 0;
    goto done;
  }

  memset(&buffer_descriptor, 0, sizeof(buffer_descriptor));
  buffer_descriptor.size = sizeof(expected);
  buffer_descriptor.usage = NYBLER_BUFFER_USAGE_STORAGE |
    NYBLER_BUFFER_USAGE_COPY_SRC;
  buffer_descriptor.label = "compute red storage";
  status = nybler_device_create_buffer(device, &buffer_descriptor, &storage);
  if (!check(status == NYBLER_OK && storage, "create storage buffer")) {
    ok = 0;
    goto done;
  }

  buffer_descriptor.usage = NYBLER_BUFFER_USAGE_MAP_WRITE |
    NYBLER_BUFFER_USAGE_COPY_DST;
  buffer_descriptor.label = "compute red readback";
  status = nybler_device_create_buffer(device, &buffer_descriptor, &readback);
  if (!check(status == NYBLER_OK && readback, "create readback buffer")) {
    ok = 0;
    goto done;
  }

  memset(&group_entry, 0, sizeof(group_entry));
  group_entry.binding = 0;
  group_entry.buffer = storage;
  group_entry.size = sizeof(expected);
  memset(&group_descriptor, 0, sizeof(group_descriptor));
  group_descriptor.layout = layout;
  group_descriptor.entries = &group_entry;
  group_descriptor.entry_count = 1;
  group_descriptor.label = "compute red group";
  status = nybler_device_create_bind_group(device, &group_descriptor, &group);
  if (!check(status == NYBLER_OK && group, "create compute bind group")) {
    ok = 0;
    goto done;
  }

  status = nybler_device_create_command_encoder(device, &encoder);
  if (!check(status == NYBLER_OK && encoder, "create command encoder")) {
    ok = 0;
    goto done;
  }
  memset(&pass_descriptor, 0, sizeof(pass_descriptor));
  status = nybler_command_encoder_begin_compute_pass(
    encoder, &pass_descriptor, &pass);
  if (!check(status == NYBLER_OK && pass, "begin compute pass")) {
    ok = 0;
    goto done;
  }
  nybler_compute_pass_set_pipeline(pass, pipeline);
  nybler_compute_pass_set_bind_group(pass, 0, group);
  nybler_compute_pass_dispatch(pass, 1, 1, 1);
  nybler_compute_pass_end(pass);
  pass = NULL;

  memset(&copy, 0, sizeof(copy));
  copy.source = storage;
  copy.destination = readback;
  copy.size = sizeof(expected);
  status = nybler_command_encoder_copy_buffer_to_buffer(encoder, &copy);
  if (!check(status == NYBLER_OK, "encode storage readback copy")) {
    ok = 0;
    goto done;
  }
  status = nybler_command_encoder_finish(encoder, &commands);
  if (!check(status == NYBLER_OK && commands, "finish commands")) {
    ok = 0;
    goto done;
  }
  status = nybler_queue_submit(queue, 1, &commands);
  if (!check(status == NYBLER_OK, "submit commands")) {
    ok = 0;
    goto done;
  }
  commands = NULL;

  status = nybler_buffer_read(readback, 0, pixels, sizeof(pixels));
  if (!check(status == NYBLER_OK, "read compute result")) {
    ok = 0;
    goto done;
  }
  if (!check(memcmp(pixels, expected, sizeof(expected)) == 0,
             "compute shader wrote RGBA red")) {
    fprintf(stderr, "  expected ff 00 00 ff, got %02x %02x %02x %02x\n",
      pixels[0], pixels[1], pixels[2], pixels[3]);
    ok = 0;
  } else {
    printf("nybler compute red smoke: WGSL wrote RGBA red (ff 00 00 ff)\n");
  }

done:
  nybler_compute_pass_end(pass);
  nybler_command_buffer_release(commands);
  nybler_command_encoder_release(encoder);
  nybler_bind_group_release(group);
  nybler_buffer_release(readback);
  nybler_buffer_release(storage);
  nybler_compute_pipeline_release(pipeline);
  nybler_shader_module_release(module);
  nybler_bind_group_layout_release(layout);
  nybler_surface_release(surface);
  nybler_device_release(device);
  nybler_adapter_release(adapter);
  nybler_shutdown(instance);
  return ok ? 0 : 1;
}
