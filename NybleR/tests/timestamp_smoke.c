#include "nybler/nybler.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

static int check(int condition, const char *message) {
  if (condition) return 1;
  fprintf(stderr, "timestamp smoke failed: %s\n", message);
  return 0;
}

int main(void) {
  NyblerInitOptions options = {1, NYBLER_BACKEND_VULKAN, 0, NULL};
  NyblerSurfaceDescriptorEx surface_descriptor = {
    1, 0, {64, 64, "NybleR timestamp smoke"}, NYBLER_PRESENT_MODE_FIFO
  };
  NyblerQuerySetDescriptor query_descriptor;
  NyblerQuerySetDescriptor invalid_descriptor;
  NyblerBufferDescriptor resolve_descriptor = {
    16,
    NYBLER_BUFFER_USAGE_QUERY_RESOLVE | NYBLER_BUFFER_USAGE_COPY_DST |
      NYBLER_BUFFER_USAGE_MAP_READ,
    NULL,
    "timestamp resolve"
  };
  NyblerBufferDescriptor invalid_resolve_descriptor = {
    16, NYBLER_BUFFER_USAGE_COPY_DST | NYBLER_BUFFER_USAGE_MAP_READ,
    NULL, "timestamp resolve without usage"
  };
  NyblerInstance *instance = NULL;
  NyblerAdapter *adapter = NULL;
  NyblerDevice *device = NULL;
  NyblerSurface *surface = NULL;
  NyblerQuerySet *query_set = NULL;
  NyblerQuerySet *invalid_query_set = (NyblerQuerySet *)0x1;
  NyblerBuffer *resolve_buffer = NULL;
  NyblerBuffer *invalid_resolve_buffer = NULL;
  NyblerCommandEncoder *encoder = NULL;
  NyblerCommandBuffer *commands = NULL;
  uint64_t ticks[2] = {0, 0};
  double period = 0.0;
  NyblerResult result;
  int ok = 1;

  result = nybler_init(&options, &instance);
  if (result != NYBLER_OK ||
      nybler_instance_request_adapter(instance, &adapter) != NYBLER_OK) {
    printf("timestamp smoke: skipped (no Vulkan adapter)\n");
    goto done;
  }
  result = nybler_adapter_request_device(adapter, &device);
  if (result == NYBLER_ERROR_BACKEND_UNAVAILABLE ||
      result == NYBLER_ERROR_UNSUPPORTED) {
    printf("timestamp smoke: skipped (no windowed Vulkan driver)\n");
    goto done;
  }
  if (result != NYBLER_OK || !device) {
    fprintf(stderr, "timestamp smoke failed: device creation (%d)\n", (int)result);
    ok = 0;
    goto done;
  }

  result = nybler_device_create_surface_ex(device, &surface_descriptor, &surface);
  if (result == NYBLER_ERROR_BACKEND_UNAVAILABLE ||
      result == NYBLER_ERROR_UNSUPPORTED) {
    printf("timestamp smoke: skipped (no windowed Vulkan surface)\n");
    goto done;
  }
  if (result != NYBLER_OK || !surface) {
    fprintf(stderr, "timestamp smoke failed: surface creation (%d)\n", (int)result);
    ok = 0;
    goto done;
  }

  if (!nybler_device_supports_capability(
        device, NYBLER_CAPABILITY_TIMESTAMP_QUERIES)) {
    printf("timestamp smoke: skipped (device has no timestamp queries)\n");
    goto done;
  }

  ok &= check(
    nybler_device_get_timestamp_period(device, &period) == NYBLER_OK &&
      period > 0.0,
    "timestamp period"
  );

  memset(&invalid_descriptor, 0, sizeof(invalid_descriptor));
  invalid_descriptor.version = 2;
  invalid_descriptor.type = NYBLER_QUERY_TYPE_TIMESTAMP;
  invalid_descriptor.count = 2;
  ok &= check(
    nybler_device_create_query_set(device, &invalid_descriptor,
      &invalid_query_set) == NYBLER_ERROR_INVALID_ARGUMENT &&
      invalid_query_set == NULL,
    "invalid descriptor version rejected"
  );

  memset(&invalid_descriptor, 0, sizeof(invalid_descriptor));
  invalid_descriptor.version = 1;
  invalid_descriptor.count = 2;
  ok &= check(
    nybler_device_create_query_set(device, &invalid_descriptor,
      &invalid_query_set) == NYBLER_ERROR_INVALID_ARGUMENT &&
      invalid_query_set == NULL,
    "missing query type rejected"
  );

  memset(&invalid_descriptor, 0, sizeof(invalid_descriptor));
  invalid_descriptor.version = 1;
  invalid_descriptor.type = NYBLER_QUERY_TYPE_TIMESTAMP;
  ok &= check(
    nybler_device_create_query_set(device, &invalid_descriptor,
      &invalid_query_set) == NYBLER_ERROR_INVALID_ARGUMENT &&
      invalid_query_set == NULL,
    "zero query count rejected"
  );

  ok &= check(
    nybler_query_set_get_count(NULL) == 0,
    "null query set has no queries"
  );
  nybler_query_set_release(NULL);

  memset(&query_descriptor, 0, sizeof(query_descriptor));
  query_descriptor.version = 1;
  query_descriptor.type = NYBLER_QUERY_TYPE_TIMESTAMP;
  query_descriptor.count = 2;
  query_descriptor.label = "timestamp smoke";
  result = nybler_device_create_query_set(device, &query_descriptor, &query_set);
  ok &= check(result == NYBLER_OK && query_set != NULL, "query set creation");
  if (!ok) goto done;
  ok &= check(
    nybler_query_set_get_count(query_set) == 2,
    "query set count"
  );

  result = nybler_device_create_buffer(device, &resolve_descriptor, &resolve_buffer);
  ok &= check(result == NYBLER_OK && resolve_buffer != NULL, "resolve buffer");
  if (!ok) goto done;

  result = nybler_device_create_buffer(
    device, &invalid_resolve_descriptor, &invalid_resolve_buffer);
  ok &= check(
    result == NYBLER_OK && invalid_resolve_buffer != NULL,
    "resolve buffer without query usage"
  );
  if (!ok) goto done;

  result = nybler_device_create_command_encoder(device, &encoder);
  ok &= check(result == NYBLER_OK && encoder != NULL, "command encoder");
  if (!ok) goto done;

  ok &= check(
    nybler_command_encoder_write_timestamp(encoder, query_set, 0) == NYBLER_OK,
    "write first timestamp"
  );
  ok &= check(
    nybler_command_encoder_write_timestamp(encoder, query_set, 1) == NYBLER_OK,
    "write second timestamp"
  );
  ok &= check(
    nybler_command_encoder_write_timestamp(encoder, query_set, 2) ==
      NYBLER_ERROR_INVALID_ARGUMENT,
    "out-of-range query rejected"
  );
  ok &= check(
    nybler_command_encoder_resolve_query_set(
      encoder, query_set, 1, 2, resolve_buffer, 0) ==
      NYBLER_ERROR_INVALID_ARGUMENT,
    "out-of-range resolve rejected"
  );
  ok &= check(
    nybler_command_encoder_resolve_query_set(
      encoder, query_set, 0, 2, resolve_buffer, 1) ==
      NYBLER_ERROR_INVALID_ARGUMENT,
    "misaligned resolve offset rejected"
  );
  ok &= check(
    nybler_command_encoder_resolve_query_set(
      encoder, query_set, 0, 2, invalid_resolve_buffer, 0) ==
      NYBLER_ERROR_INVALID_ARGUMENT,
    "resolve buffer without query usage rejected"
  );
  ok &= check(
    nybler_command_encoder_resolve_query_set(
      encoder, query_set, 0, 2, resolve_buffer, 0) == NYBLER_OK,
    "resolve timestamps"
  );

  result = nybler_command_encoder_finish(encoder, &commands);
  ok &= check(result == NYBLER_OK && commands != NULL, "command buffer finish");
  if (!ok) goto done;

  result = nybler_queue_submit(nybler_device_get_queue(device), 1, &commands);
  commands = NULL;
  ok &= check(result == NYBLER_OK, "submit");
  if (!ok) goto done;

  ok &= check(
    nybler_buffer_read(resolve_buffer, 0, ticks, sizeof(ticks)) == NYBLER_OK,
    "read timestamps"
  );
  ok &= check(ticks[0] <= ticks[1], "timestamps are ordered");

done:
  if (commands) nybler_command_buffer_release(commands);
  if (encoder) nybler_command_encoder_release(encoder);
  if (invalid_resolve_buffer) nybler_buffer_release(invalid_resolve_buffer);
  if (resolve_buffer) nybler_buffer_release(resolve_buffer);
  if (query_set) nybler_query_set_release(query_set);
  nybler_surface_release(surface);
  nybler_device_release(device);
  nybler_adapter_release(adapter);
  nybler_shutdown(instance);
  return ok ? 0 : 1;
}
