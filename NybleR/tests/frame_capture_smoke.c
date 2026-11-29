#include "nybler/nybler.h"

#include <stdio.h>
#include <string.h>

static int check(int condition, const char *message) {
  if (condition) return 1;
  fprintf(stderr, "frame capture smoke failed: %s\n", message);
  return 0;
}

static const char *capture_path = "nybler-frame-capture-smoke.nyf";

static NyblerResult build_list(NyblerDisplayList **out_list) {
  static const NyblerRect rect = {1.0f, 2.0f, 3.0f, 4.0f};
  static const NyblerColor color = {0.25f, 0.5f, 0.75f, 1.0f};
  NyblerResult result = nybler_display_list_create(out_list);
  if (result != NYBLER_OK) return result;
  result = nybler_display_list_append_rect(*out_list, &rect, &color);
  if (result != NYBLER_OK) return result;
  return nybler_display_list_append_text(
    *out_list, &rect, &color, "captured", 8);
}

static int verify_replay(const NyblerFrameReplay *replay) {
  NyblerFrameInfo frame;
  NyblerViewport viewport;
  NyblerDisplayList *list = NULL;
  const NyblerRect *dirty;
  const NyblerDisplayItem *item;
  int ok = 1;

  ok = check(nybler_frame_replay_get_frame_count(replay) == 2, "replay frame count") && ok;
  ok = check(
    nybler_frame_replay_get_frame_info(replay, 0, &frame) == NYBLER_OK &&
      frame.frame_index == 11 && frame.time_ns == 1234 &&
      frame.width == 320 && frame.height == 240,
    "replay frame timing metadata"
  ) && ok;
  ok = check(
    nybler_frame_replay_get_viewport(replay, 0, &viewport) == NYBLER_OK &&
      viewport.width == 320.0f && viewport.height == 240.0f,
    "replay viewport"
  ) && ok;
  ok = check(
    nybler_frame_replay_get_dirty_rect_count(replay, 0) == 1,
    "replay dirty rect count"
  ) && ok;
  dirty = nybler_frame_replay_get_dirty_rect(replay, 0, 0);
  ok = check(
    dirty && dirty->x == 1.0f && dirty->y == 2.0f &&
      dirty->width == 3.0f && dirty->height == 4.0f,
    "replay dirty rect"
  ) && ok;
  ok = check(
    nybler_frame_replay_get_dirty_rect_count(replay, 1) == 0,
    "second frame has no dirty rects"
  ) && ok;
  ok = check(
    nybler_frame_replay_get_display_list(replay, 0, &list) == NYBLER_OK && list,
    "borrow replay display list"
  ) && ok;
  ok = check(
    list && nybler_display_list_length(list) == 2,
    "replay display list length"
  ) && ok;
  item = list ? nybler_display_list_item(list, 1) : NULL;
  ok = check(
    item && item->kind == NYBLER_DISPLAY_ITEM_TEXT &&
      item->text_length == 8 && item->text &&
      memcmp(item->text, "captured", 8) == 0,
    "replay copies text"
  ) && ok;
  ok = check(
    nybler_frame_replay_get_frame_info(replay, 2, &frame) ==
      NYBLER_ERROR_INVALID_ARGUMENT,
    "reject out-of-range replay frame"
  ) && ok;
  return ok;
}

int main(void) {
  NyblerInitOptions options = {1, NYBLER_BACKEND_SOFTWARE, 1, NULL};
  NyblerInstance *instance = NULL;
  NyblerAdapter *adapter = NULL;
  NyblerDevice *device = NULL;
  NyblerFrameCapture *capture = NULL;
  NyblerFrameReplay *memory_replay = NULL;
  NyblerFrameReplay *file_replay = NULL;
  NyblerDisplayList *list = NULL;
  NyblerFrameCaptureDescriptor capture_descriptor;
  NyblerFrameReplayDescriptor replay_descriptor;
  NyblerFrameInfo frame;
  NyblerViewport viewport;
  NyblerRect dirty_rect = {1.0f, 2.0f, 3.0f, 4.0f};
  const uint8_t *data = NULL;
  size_t size = 0;
  int ok = 1;

  remove(capture_path);

  ok = check(nybler_init(&options, &instance) == NYBLER_OK, "init software") && ok;
  ok = check(
    nybler_instance_request_adapter(instance, &adapter) == NYBLER_OK,
    "request adapter"
  ) && ok;
  ok = check(
    nybler_adapter_request_device(adapter, &device) == NYBLER_OK,
    "request device"
  ) && ok;
  if (!device) goto done;

  memset(&capture_descriptor, 0, sizeof(capture_descriptor));
  capture_descriptor.version = 1;
  memset(&replay_descriptor, 0, sizeof(replay_descriptor));
  replay_descriptor.version = 1;

  {
    NyblerFrameCaptureDescriptor invalid = capture_descriptor;
    invalid.flags = 1;
    ok = check(
      nybler_frame_capture_create(device, &invalid, &capture) ==
        NYBLER_ERROR_INVALID_ARGUMENT,
      "reject unknown capture flags"
    ) && ok;
  }

  ok = check(
    nybler_frame_capture_create(device, &capture_descriptor, &capture) == NYBLER_OK,
    "create capture"
  ) && ok;
  ok = check(build_list(&list) == NYBLER_OK, "build source display list") && ok;

  memset(&frame, 0, sizeof(frame));
  frame.frame_index = 11;
  frame.time_ns = 1234;
  frame.elapsed_seconds = 1.25;
  frame.delta_seconds = 0.016;
  frame.width = 320;
  frame.height = 240;
  viewport.width = 320.0f;
  viewport.height = 240.0f;

  ok = check(
    nybler_frame_capture_begin(
      capture, &frame, &viewport, &dirty_rect, 1) == NYBLER_OK &&
      nybler_frame_capture_append_display_list(capture, list) == NYBLER_OK &&
      nybler_frame_capture_end(capture) == NYBLER_OK,
    "capture first frame"
  ) && ok;
  frame.frame_index = 12;
  ok = check(
    nybler_frame_capture_begin(capture, &frame, &viewport, NULL, 0) == NYBLER_OK &&
      nybler_frame_capture_append_display_list(capture, list) == NYBLER_OK &&
      nybler_frame_capture_end(capture) == NYBLER_OK,
    "capture second frame"
  ) && ok;

  ok = check(
    nybler_frame_capture_get_data(capture, &data, &size) == NYBLER_OK &&
      data && size > 16,
    "serialize capture"
  ) && ok;
  ok = check(
    size >= 8 && memcmp(data, "NYBLFRM1", 8) == 0,
    "capture format magic"
  ) && ok;
  ok = check(
    nybler_frame_replay_create(
      device, &replay_descriptor, "not a capture", 12, &memory_replay) ==
      NYBLER_ERROR_INVALID_ARGUMENT,
    "reject malformed capture bytes"
  ) && ok;
  ok = check(
    nybler_frame_replay_create(
      device, &replay_descriptor, data, size, &memory_replay) == NYBLER_OK,
    "replay serialized capture"
  ) && ok;
  ok = check(memory_replay != NULL, "memory replay exists") && ok;
  if (memory_replay) ok = verify_replay(memory_replay) && ok;

  ok = check(
    nybler_frame_capture_write_file(capture, capture_path) == NYBLER_OK,
    "write capture file"
  ) && ok;
  ok = check(
    nybler_frame_replay_create_from_file(
      device, &replay_descriptor, capture_path, &file_replay) == NYBLER_OK,
    "replay capture file"
  ) && ok;
  ok = check(file_replay != NULL, "file replay exists") && ok;
  if (file_replay) ok = verify_replay(file_replay) && ok;

done:
  remove(capture_path);
  nybler_frame_replay_release(file_replay);
  nybler_frame_replay_release(memory_replay);
  nybler_display_list_release(list);
  nybler_frame_capture_release(capture);
  nybler_device_release(device);
  nybler_adapter_release(adapter);
  nybler_shutdown(instance);
  if (ok) puts("nybler frame capture smoke: versioned memory/file replay round trip ok");
  return ok ? 0 : 1;
}
