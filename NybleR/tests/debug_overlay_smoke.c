#include "nybler/nybler.h"

#include <stdio.h>
#include <string.h>

static int check(int condition, const char *message) {
  if (condition) return 1;
  fprintf(stderr, "debug overlay smoke failed: %s\n", message);
  return 0;
}

int main(void) {
  static const uint32_t known_flags =
    NYBLER_DEBUG_OVERLAY_FLAG_FRAME |
    NYBLER_DEBUG_OVERLAY_FLAG_ARENA |
    NYBLER_DEBUG_OVERLAY_FLAG_TEXT |
    NYBLER_DEBUG_OVERLAY_FLAG_SHADER;
  NyblerInitOptions options = {1, NYBLER_BACKEND_SOFTWARE, 1, NULL};
  NyblerInstance *instance = NULL;
  NyblerAdapter *adapter = NULL;
  NyblerDevice *device = NULL;
  NyblerDebugOverlay *overlay = NULL;
  NyblerDebugOverlay *capped = NULL;
  NyblerDebugOverlay *long_line = NULL;
  NyblerDisplayList *list = NULL;
  NyblerDebugOverlayDescriptor descriptor;
  NyblerFrameInfo frame;
  NyblerVertexArenaStats arena;
  NyblerTextRendererStats text;
  NyblerRect rect = {2.0f, 3.0f, 4.0f, 5.0f};
  NyblerColor color = {1.0f, 1.0f, 1.0f, 1.0f};
  size_t i;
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
  if (!device) goto done;

  memset(&descriptor, 0, sizeof(descriptor));
  descriptor.version = 1;
  descriptor.flags = known_flags;
  descriptor.background = (NyblerColor){0.0f, 0.0f, 0.0f, 0.75f};
  descriptor.text_color = color;

  {
    NyblerDebugOverlayDescriptor invalid = descriptor;
    invalid.version = 0;
    ok = check(
      nybler_debug_overlay_create(device, &invalid, &overlay) ==
        NYBLER_ERROR_INVALID_ARGUMENT,
      "reject unknown descriptor version"
    ) && ok;
    invalid = descriptor;
    invalid.flags = 0x8000u;
    ok = check(
      nybler_debug_overlay_create(device, &invalid, &overlay) ==
        NYBLER_ERROR_INVALID_ARGUMENT,
      "reject unknown flags"
    ) && ok;
    invalid = descriptor;
    invalid.max_lines = 257;
    ok = check(
      nybler_debug_overlay_create(device, &invalid, &overlay) ==
        NYBLER_ERROR_INVALID_ARGUMENT,
      "reject excessive max_lines"
    ) && ok;
  }

  ok = check(
    nybler_debug_overlay_create(device, &descriptor, &overlay) == NYBLER_OK,
    "create overlay"
  ) && ok;
  if (!overlay) goto done;

  memset(&frame, 0, sizeof(frame));
  frame.frame_index = 7;
  frame.delta_seconds = 0.016;
  frame.width = 640;
  frame.height = 480;
  memset(&arena, 0, sizeof(arena));
  arena.frames_recorded = 9;
  arena.buffer_reuses = 8;
  memset(&text, 0, sizeof(text));
  text.glyph_count = 12;
  nybler_debug_overlay_set_frame_info(overlay, &frame);
  nybler_debug_overlay_set_arena_stats(overlay, &arena);
  nybler_debug_overlay_set_text_stats(overlay, &text);
  nybler_debug_overlay_set_shader_version(overlay, "paint", 3);

  ok = check(
    nybler_debug_overlay_add_line(overlay, "first", 5) == NYBLER_OK &&
      nybler_debug_overlay_add_line(overlay, "a\0b", 3) == NYBLER_OK,
    "add copied lines"
  ) && ok;
  ok = check(
    nybler_debug_overlay_add_line(overlay, NULL, 1) ==
      NYBLER_ERROR_INVALID_ARGUMENT,
    "reject empty line source"
  ) && ok;

  ok = check(
    nybler_display_list_create(&list) == NYBLER_OK &&
      nybler_display_list_append_rect(list, &rect, &color) == NYBLER_OK,
    "create caller display list"
  ) && ok;
  ok = check(
    nybler_debug_overlay_build(overlay, list) == NYBLER_OK,
    "build overlay into caller list"
  ) && ok;
  /* Four enabled stats lines plus two custom lines; each emits a rect and a
   * text item, on top of the caller's original rect. */
  ok = check(nybler_display_list_length(list) == 13, "appended overlay item count") && ok;
  for (i = 0; i < nybler_display_list_length(list); ++i) {
    const NyblerDisplayItem *item = nybler_display_list_item(list, i);
    ok = check(item != NULL, "overlay item present") && ok;
    if (!item) break;
    ok = check(
      item->kind == NYBLER_DISPLAY_ITEM_BOX ||
        item->kind == NYBLER_DISPLAY_ITEM_TEXT,
      "overlay item is a normal display item"
    ) && ok;
  }
  {
    const NyblerDisplayItem *first_text = NULL;
    for (i = 0; i < nybler_display_list_length(list); ++i) {
      const NyblerDisplayItem *item = nybler_display_list_item(list, i);
      if (item && item->kind == NYBLER_DISPLAY_ITEM_TEXT) {
        first_text = item;
        break;
      }
    }
    ok = check(first_text != NULL, "overlay emitted text") && ok;
  }
  {
    const NyblerDisplayItem *embedded_nul = NULL;
    for (i = 0; i < nybler_display_list_length(list); ++i) {
      const NyblerDisplayItem *item = nybler_display_list_item(list, i);
      if (item && item->kind == NYBLER_DISPLAY_ITEM_TEXT &&
          item->text_length == 3 && item->text &&
          memcmp(item->text, "a\0b", 3) == 0) {
        embedded_nul = item;
        break;
      }
    }
    ok = check(embedded_nul != NULL, "overlay preserves explicit line length") && ok;
  }

  nybler_debug_overlay_clear_lines(overlay);
  nybler_display_list_clear(list);
  ok = check(
    nybler_debug_overlay_build(overlay, list) == NYBLER_OK &&
      nybler_display_list_length(list) == 8,
    "clear_lines removes custom lines only"
  ) && ok;

  {
    NyblerDebugOverlayDescriptor capped_descriptor = descriptor;
    capped_descriptor.max_lines = 2;
    nybler_display_list_clear(list);
    ok = check(
      nybler_debug_overlay_create(device, &capped_descriptor, &capped) == NYBLER_OK,
      "create capped overlay"
    ) && ok;
    nybler_debug_overlay_set_frame_info(capped, &frame);
    nybler_debug_overlay_set_arena_stats(capped, &arena);
    nybler_debug_overlay_set_text_stats(capped, &text);
    nybler_debug_overlay_set_shader_version(capped, "paint", 3);
    ok = check(
      nybler_debug_overlay_add_line(capped, "third", 5) == NYBLER_OK &&
        nybler_debug_overlay_build(capped, list) == NYBLER_OK &&
        nybler_display_list_length(list) == 4,
      "max_lines caps stats and custom lines"
    ) && ok;
  }

  {
    char long_text[300];
    NyblerDebugOverlayDescriptor plain_descriptor = descriptor;
    const NyblerDisplayItem *item;
    int found = 0;

    memset(long_text, 'r', sizeof(long_text));
    plain_descriptor.flags = NYBLER_DEBUG_OVERLAY_FLAG_NONE;
    nybler_display_list_clear(list);
    ok = check(
      nybler_debug_overlay_create(device, &plain_descriptor, &long_line) == NYBLER_OK,
      "create overlay for long line"
    ) && ok;
    ok = check(
      nybler_debug_overlay_add_line(long_line, long_text, sizeof(long_text)) == NYBLER_OK &&
        nybler_debug_overlay_build(long_line, list) == NYBLER_OK &&
        nybler_display_list_length(list) == 2,
      "build long custom line"
    ) && ok;
    item = nybler_display_list_item(list, 1);
    if (item && item->kind == NYBLER_DISPLAY_ITEM_TEXT) {
      found = item->text_length == sizeof(long_text) && item->text &&
        memcmp(item->text, long_text, sizeof(long_text)) == 0;
    }
    ok = check(found, "overlay emits full long line text") && ok;
  }

done:
  nybler_display_list_release(list);
  nybler_debug_overlay_release(long_line);
  nybler_debug_overlay_release(capped);
  nybler_debug_overlay_release(overlay);
  nybler_device_release(device);
  nybler_adapter_release(adapter);
  nybler_shutdown(instance);
  if (ok) puts("nybler debug overlay smoke: retained lines, stats, and painter display items ok");
  return ok ? 0 : 1;
}
