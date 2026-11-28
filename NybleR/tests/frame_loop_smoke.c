#include "nybler/nybler.h"

#include <stdio.h>

typedef struct FrameState {
  unsigned int frames;
  unsigned int events;
  uint64_t last_index;
  int ordered;
} FrameState;

static NyblerFrameAction on_frame(
  NyblerSurface *surface,
  const NyblerFrameInfo *frame,
  void *userdata
) {
  FrameState *state = (FrameState *)userdata;
  (void)surface;

  if (!frame) return NYBLER_FRAME_STOP;
  if (state->frames != 0 && frame->frame_index <= state->last_index) {
    state->ordered = 0;
  }
  state->last_index = frame->frame_index;
  state->frames++;
  return state->frames >= 3 ? NYBLER_FRAME_STOP : NYBLER_FRAME_CONTINUE;
}

static NyblerFrameAction on_closing_frame(
  NyblerSurface *surface,
  const NyblerFrameInfo *frame,
  void *userdata
) {
  FrameState *state = (FrameState *)userdata;
  (void)surface;
  (void)frame;
  state->frames++;
  return NYBLER_FRAME_CONTINUE;
}

static void on_event(
  NyblerSurface *surface,
  NyblerEvent *event,
  void *userdata
) {
  FrameState *state = (FrameState *)userdata;
  (void)surface;
  (void)event;
  state->events++;
}

static int check(int condition, const char *message) {
  if (condition) return 1;
  fprintf(stderr, "frame loop smoke failed: %s\n", message);
  return 0;
}

int main(void) {
  NyblerInitOptions options = {1, NYBLER_BACKEND_AUTO, 0, NULL};
  NyblerSurfaceDescriptor descriptor = {64, 64, "NybleR frame loop smoke"};
  NyblerFrameLoopOptions loop_options = {
    1, 0, NYBLER_FRAME_LOOP_FLAG_POLL_EVENTS | NYBLER_FRAME_LOOP_FLAG_PRESENT
  };
  NyblerInstance *instance = NULL;
  NyblerAdapter *adapter = NULL;
  NyblerDevice *device = NULL;
  NyblerSurface *surface = NULL;
  FrameState state = {0, 0, 0, 1};
  NyblerResult result;
  int ok = 1;

  if (nybler_init(&options, &instance) != NYBLER_OK ||
      !instance ||
      nybler_instance_request_adapter(instance, &adapter) != NYBLER_OK ||
      !adapter ||
      nybler_adapter_request_device(adapter, &device) != NYBLER_OK ||
      !device) {
    fprintf(stderr, "frame loop smoke failed: device creation\n");
    nybler_device_release(device);
    nybler_adapter_release(adapter);
    nybler_shutdown(instance);
    return 0;
  }

  result = nybler_device_create_surface(device, &descriptor, &surface);
  if (result == NYBLER_ERROR_BACKEND_UNAVAILABLE ||
      result == NYBLER_ERROR_UNSUPPORTED) {
    printf("frame loop smoke: skipped (no windowed backend available)\n");
    nybler_device_release(device);
    nybler_adapter_release(adapter);
    nybler_shutdown(instance);
    return 0;
  }
  if (result != NYBLER_OK || !surface) {
    fprintf(stderr, "frame loop smoke failed: surface creation (%d)\n", (int)result);
    nybler_surface_release(surface);
    nybler_device_release(device);
    nybler_adapter_release(adapter);
    nybler_shutdown(instance);
    return 0;
  }

  nybler_surface_set_event_callback(surface, on_event, &state);
  result = nybler_surface_run_loop(surface, &loop_options, on_frame, &state);
  if (result == NYBLER_ERROR_BACKEND_UNAVAILABLE ||
      result == NYBLER_ERROR_UNSUPPORTED) {
    printf("frame loop smoke: skipped (loop unavailable in this build)\n");
    nybler_surface_release(surface);
    nybler_device_release(device);
    nybler_adapter_release(adapter);
    nybler_shutdown(instance);
    return 0;
  }
  ok &= check(result == NYBLER_OK, "run_loop result");
  ok &= check(state.frames == 3, "frame count");
  ok &= check(state.ordered, "monotonic frame index");

  state.frames = 0;
  nybler_surface_set_should_close(surface, 1);
  ok &= check(nybler_surface_should_close(surface) != 0, "close request");
  result = nybler_surface_run_loop(surface, NULL, on_closing_frame, &state);
  ok &= check(result == NYBLER_OK, "close loop result");
  ok &= check(state.frames == 1, "close stops after one frame");

  nybler_surface_set_event_callback(surface, NULL, NULL);
  nybler_surface_release(surface);
  nybler_device_release(device);
  nybler_adapter_release(adapter);
  nybler_shutdown(instance);

  if (ok) puts("frame loop smoke: ok");
  return ok ? 0 : 1;
}
