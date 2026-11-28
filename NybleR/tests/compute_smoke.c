#include "nybler/nybler.h"

#include <stdio.h>
#include <string.h>

static int check(int condition, const char *message) {
  if (condition) return 1;
  fprintf(stderr, "compute smoke failed: %s\n", message);
  return 0;
}

int main(void) {
  static const char compute_source[] =
    "@group(0) @binding(0) var<storage, read_write> values: array<u32>;\n"
    "@compute @workgroup_size(1) fn bump(\n"
    "  @builtin(global_invocation_id) id: vec3<u32>\n"
    ") {\n"
    "  values[id.x] = values[id.x] + 1u;\n"
    "}\n";
  static const unsigned char source_bytes[] = {1, 2, 3, 4, 5, 6, 7, 8};
  static const NyblerBindGroupLayoutEntry compute_entry = {
    0, NYBLER_SHADER_STAGE_COMPUTE, NYBLER_BINDING_TYPE_STORAGE_BUFFER, 0
  };
  static const NyblerBindGroupLayoutEntry vertex_entry = {
    0, NYBLER_SHADER_STAGE_VERTEX, NYBLER_BINDING_TYPE_STORAGE_BUFFER, 0
  };

  NyblerInitOptions options = {1, NYBLER_BACKEND_SOFTWARE, 1, NULL};
  NyblerBufferDescriptor buffer_descriptor;
  NyblerBufferCopyDescriptor copy;
  NyblerBindGroupLayoutDescriptor layout_descriptor;
  NyblerComputePipelineDescriptor pipeline_descriptor;
  NyblerComputePassDescriptor pass_descriptor;
  NyblerBuffer *source = NULL;
  NyblerBuffer *destination = NULL;
  NyblerBuffer *invalid_usage = NULL;
  NyblerBindGroupLayout *compute_layout = NULL;
  NyblerBindGroupLayout *vertex_layout = NULL;
  NyblerShaderModule *module = NULL;
  NyblerComputePipeline *pipeline = NULL;
  NyblerCommandEncoder *encoder = NULL;
  NyblerComputePassEncoder *pass = NULL;
  NyblerCommandBuffer *commands = NULL;
  NyblerQueue *queue = NULL;
  NyblerInstance *instance = NULL;
  NyblerAdapter *adapter = NULL;
  NyblerDevice *device = NULL;
  unsigned char result_bytes[sizeof(source_bytes)] = {0};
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
  queue = nybler_device_get_queue(device);

  memset(&buffer_descriptor, 0, sizeof(buffer_descriptor));
  buffer_descriptor.size = sizeof(source_bytes);
  buffer_descriptor.usage = NYBLER_BUFFER_USAGE_MAP_WRITE |
    NYBLER_BUFFER_USAGE_COPY_SRC;
  buffer_descriptor.initial_data = source_bytes;
  ok = check(
    nybler_device_create_buffer(device, &buffer_descriptor, &source) == NYBLER_OK,
    "create copy source"
  ) && ok;

  buffer_descriptor.usage = NYBLER_BUFFER_USAGE_MAP_WRITE |
    NYBLER_BUFFER_USAGE_COPY_DST | NYBLER_BUFFER_USAGE_STORAGE;
  ok = check(
    nybler_device_create_buffer(device, &buffer_descriptor, &destination) == NYBLER_OK,
    "create copy destination"
  ) && ok;

  buffer_descriptor.usage = NYBLER_BUFFER_USAGE_MAP_WRITE;
  ok = check(
    nybler_device_create_buffer(device, &buffer_descriptor, &invalid_usage) == NYBLER_OK,
    "create invalid-usage buffer"
  ) && ok;

  memset(&copy, 0, sizeof(copy));
  copy.source = source;
  copy.destination = destination;
  copy.size = sizeof(source_bytes);
  ok = check(
    nybler_command_encoder_copy_buffer_to_buffer(NULL, &copy) != NYBLER_OK,
    "reject copy with null encoder"
  ) && ok;
  ok = check(
    nybler_device_create_command_encoder(device, &encoder) == NYBLER_OK,
    "create copy encoder"
  ) && ok;
  ok = check(
    nybler_command_encoder_copy_buffer_to_buffer(encoder, &copy) == NYBLER_OK,
    "encode buffer copy"
  ) && ok;
  copy.source = invalid_usage;
  ok = check(
    nybler_command_encoder_copy_buffer_to_buffer(encoder, &copy) != NYBLER_OK,
    "reject copy without COPY_SRC usage"
  ) && ok;
  copy.source = source;
  copy.source_offset = 0;
  copy.destination_offset = 0;
  copy.size = sizeof(source_bytes) + 1;
  ok = check(
    nybler_command_encoder_copy_buffer_to_buffer(encoder, &copy) != NYBLER_OK,
    "reject out-of-bounds copy"
  ) && ok;
  copy.source = destination;
  copy.destination = destination;
  copy.source_offset = 0;
  copy.destination_offset = 1;
  copy.size = 4;
  ok = check(
    nybler_command_encoder_copy_buffer_to_buffer(encoder, &copy) != NYBLER_OK,
    "reject overlapping same-buffer copy"
  ) && ok;
  copy.source = source;
  copy.destination = destination;
  copy.source_offset = 0;
  copy.destination_offset = 0;
  copy.size = sizeof(source_bytes);
  ok = check(
    nybler_command_encoder_finish(encoder, &commands) == NYBLER_OK,
    "finish copy commands"
  ) && ok;
  ok = check(
    nybler_queue_submit(queue, 1, &commands) == NYBLER_OK,
    "submit copy commands"
  ) && ok;
  commands = NULL;
  ok = check(
    nybler_buffer_read(destination, 0, result_bytes, sizeof(result_bytes)) == NYBLER_OK &&
    memcmp(result_bytes, source_bytes, sizeof(result_bytes)) == 0,
    "read copied bytes"
  ) && ok;

  layout_descriptor.entries = &compute_entry;
  layout_descriptor.entry_count = 1;
  layout_descriptor.label = "compute layout";
  ok = check(
    nybler_device_create_bind_group_layout(
      device, &layout_descriptor, &compute_layout) == NYBLER_OK,
    "create compute layout"
  ) && ok;
  layout_descriptor.entries = &vertex_entry;
  ok = check(
    nybler_device_create_bind_group_layout(
      device, &layout_descriptor, &vertex_layout) == NYBLER_OK,
    "create vertex layout"
  ) && ok;
  ok = check(
    nybler_shader_module_create(
      device, NYBLER_SHADER_FORMAT_WGSL, compute_source,
      sizeof(compute_source) - 1, "compute", &module) == NYBLER_OK,
    "create compute shader module"
  ) && ok;

  memset(&pipeline_descriptor, 0, sizeof(pipeline_descriptor));
  pipeline_descriptor.module = module;
  pipeline_descriptor.entry_point = "bump";
  pipeline_descriptor.layout = compute_layout;
  ok = check(
    nybler_device_create_compute_pipeline(
      device, &pipeline_descriptor, &pipeline) == NYBLER_ERROR_UNSUPPORTED,
    "software rejects compute pipeline"
  ) && ok;
  pipeline_descriptor.layout = vertex_layout;
  ok = check(
    nybler_device_create_compute_pipeline(
      device, &pipeline_descriptor, &pipeline) != NYBLER_OK,
    "reject compute pipeline without compute visibility"
  ) && ok;

  ok = check(
    nybler_device_create_command_encoder(device, &encoder) == NYBLER_OK,
    "create compute encoder"
  ) && ok;
  memset(&pass_descriptor, 0, sizeof(pass_descriptor));
  ok = check(
    nybler_command_encoder_begin_compute_pass(
      encoder, &pass_descriptor, &pass) == NYBLER_OK,
    "begin compute pass"
  ) && ok;
  memset(&copy, 0, sizeof(copy));
  copy.source = source;
  copy.destination = destination;
  copy.size = 1;
  ok = check(
    nybler_command_encoder_copy_buffer_to_buffer(encoder, &copy) != NYBLER_OK,
    "reject copy inside compute pass"
  ) && ok;
  nybler_compute_pass_set_pipeline(pass, pipeline);
  nybler_compute_pass_dispatch(pass, 1, 1, 1);
  nybler_compute_pass_end(pass);
  pass = NULL;
  ok = check(
    nybler_command_encoder_finish(encoder, &commands) == NYBLER_OK,
    "finish compute commands"
  ) && ok;
  ok = check(
    nybler_queue_submit(queue, 1, &commands) == NYBLER_ERROR_UNSUPPORTED,
    "software rejects compute dispatch"
  ) && ok;
  commands = NULL;

  printf("nybler compute smoke: buffer copy and compute capability behavior ok\n");

  nybler_command_encoder_release(encoder);
  nybler_compute_pipeline_release(pipeline);
  nybler_shader_module_release(module);
  nybler_bind_group_layout_release(vertex_layout);
  nybler_bind_group_layout_release(compute_layout);
  nybler_buffer_release(invalid_usage);
  nybler_buffer_release(destination);
  nybler_buffer_release(source);
  nybler_device_release(device);
  nybler_adapter_release(adapter);
  nybler_shutdown(instance);
  return ok ? 0 : 1;
}
