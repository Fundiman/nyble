#include "internal.h"

#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define NYBLER_DEBUG_OVERLAY_MAX_LINES 256u
#define NYBLER_DEBUG_OVERLAY_LINE_CAPACITY 256u

typedef struct NyblerDebugOverlayLine {
  char *text;
  size_t length;
} NyblerDebugOverlayLine;

struct NyblerDebugOverlay {
  NyblerDevice *device;
  NyblerDebugOverlayDescriptor descriptor;
  NyblerDisplayList *list;
  NyblerDebugOverlayLine *lines;
  size_t line_count;
  size_t line_capacity;
  NyblerFrameInfo frame;
  NyblerVertexArenaStats arena;
  NyblerTextRendererStats text;
  char shader_label[64];
  uint32_t shader_version;
  int has_frame;
  int has_arena;
  int has_text;
  int has_shader;
};

NyblerResult nybler_debug_overlay_create(
  NyblerDevice *device,
  const NyblerDebugOverlayDescriptor *descriptor,
  NyblerDebugOverlay **out_overlay
) {
  static const uint32_t known_flags =
    NYBLER_DEBUG_OVERLAY_FLAG_FRAME |
    NYBLER_DEBUG_OVERLAY_FLAG_ARENA |
    NYBLER_DEBUG_OVERLAY_FLAG_TEXT |
    NYBLER_DEBUG_OVERLAY_FLAG_SHADER;
  NyblerDebugOverlay *overlay;
  NyblerResult result;

  if (!device || !descriptor || !out_overlay) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  *out_overlay = NULL;
  if (descriptor->version != 1 ||
      descriptor->flags & ~known_flags ||
      descriptor->width < 0.0f ||
      descriptor->line_height < 0.0f ||
      descriptor->max_lines > NYBLER_DEBUG_OVERLAY_MAX_LINES) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }

  overlay = (NyblerDebugOverlay *)calloc(1, sizeof(*overlay));
  if (!overlay) return NYBLER_ERROR_OUT_OF_MEMORY;
  result = nybler_display_list_create(&overlay->list);
  if (result != NYBLER_OK) {
    free(overlay);
    return result;
  }

  overlay->device = device;
  overlay->descriptor = *descriptor;
  if (overlay->descriptor.width == 0.0f) overlay->descriptor.width = 240.0f;
  if (overlay->descriptor.line_height == 0.0f) {
    overlay->descriptor.line_height = 14.0f;
  }
  if (overlay->descriptor.max_lines == 0) {
    overlay->descriptor.max_lines = 16;
  }
  *out_overlay = overlay;
  return NYBLER_OK;
}

void nybler_debug_overlay_set_frame_info(
  NyblerDebugOverlay *overlay,
  const NyblerFrameInfo *frame
) {
  if (!overlay || !frame) return;
  overlay->frame = *frame;
  overlay->has_frame = 1;
}

void nybler_debug_overlay_set_arena_stats(
  NyblerDebugOverlay *overlay,
  const NyblerVertexArenaStats *stats
) {
  if (!overlay || !stats) return;
  overlay->arena = *stats;
  overlay->has_arena = 1;
}

void nybler_debug_overlay_set_text_stats(
  NyblerDebugOverlay *overlay,
  const NyblerTextRendererStats *stats
) {
  if (!overlay || !stats) return;
  overlay->text = *stats;
  overlay->has_text = 1;
}

void nybler_debug_overlay_set_shader_version(
  NyblerDebugOverlay *overlay,
  const char *label,
  uint32_t version
) {
  if (!overlay) return;
  if (label) {
    snprintf(overlay->shader_label, sizeof(overlay->shader_label),
      "%s", label);
  } else {
    overlay->shader_label[0] = '\0';
  }
  overlay->shader_version = version;
  overlay->has_shader = 1;
}

void nybler_debug_overlay_clear_lines(NyblerDebugOverlay *overlay) {
  size_t i;

  if (!overlay) return;
  for (i = 0; i < overlay->line_count; ++i) free(overlay->lines[i].text);
  overlay->line_count = 0;
}

NyblerResult nybler_debug_overlay_add_line(
  NyblerDebugOverlay *overlay,
  const char *text,
  size_t text_length
) {
  NyblerDebugOverlayLine *grown;
  char *copy;
  size_t next;

  if (!overlay || !text || !text_length) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  if (overlay->line_count >= NYBLER_DEBUG_OVERLAY_MAX_LINES) {
    return NYBLER_ERROR_OUT_OF_MEMORY;
  }
  if (text_length == SIZE_MAX) return NYBLER_ERROR_OUT_OF_MEMORY;
  copy = (char *)malloc(text_length + 1);
  if (!copy) return NYBLER_ERROR_OUT_OF_MEMORY;
  memcpy(copy, text, text_length);
  copy[text_length] = '\0';

  if (overlay->line_count == overlay->line_capacity) {
    next = overlay->line_capacity ? overlay->line_capacity * 2 : 16;
    if (next > NYBLER_DEBUG_OVERLAY_MAX_LINES) {
      next = NYBLER_DEBUG_OVERLAY_MAX_LINES;
    }
    grown = (NyblerDebugOverlayLine *)realloc(
      overlay->lines, next * sizeof(*grown));
    if (!grown) {
      free(copy);
      return NYBLER_ERROR_OUT_OF_MEMORY;
    }
    overlay->lines = grown;
    overlay->line_capacity = next;
  }
  overlay->lines[overlay->line_count].text = copy;
  overlay->lines[overlay->line_count].length = text_length;
  ++overlay->line_count;
  return NYBLER_OK;
}

static NyblerResult nybler_overlay_append_line(
  const NyblerDebugOverlay *overlay,
  NyblerDisplayList *list,
  size_t line_index,
  const char *text,
  size_t text_length
) {
  NyblerRect background;
  NyblerRect label;
  NyblerResult result;

  background.x = overlay->descriptor.x;
  background.y = overlay->descriptor.y +
    (float)line_index * overlay->descriptor.line_height;
  background.width = overlay->descriptor.width;
  background.height = overlay->descriptor.line_height - 1.0f;
  result = nybler_display_list_append_rect(
    list, &background, &overlay->descriptor.background);
  if (result != NYBLER_OK) return result;
  if (!text || !text_length) return NYBLER_OK;

  label.x = background.x + 4.0f;
  label.y = background.y + 1.0f;
  label.width = background.width - 8.0f;
  label.height = background.height - 2.0f;
  if (label.width <= 0.0f || label.height <= 0.0f) {
    return NYBLER_OK;
  }
  return nybler_display_list_append_text(
    list, &label, &overlay->descriptor.text_color, text, text_length);
}

static NyblerResult nybler_overlay_format_line(
  const NyblerDebugOverlay *overlay,
  NyblerDisplayList *list,
  size_t line_index,
  const char *format,
  ...
) {
  char buffer[NYBLER_DEBUG_OVERLAY_LINE_CAPACITY];
  va_list args;
  int written;

  va_start(args, format);
  written = vsnprintf(buffer, sizeof(buffer), format, args);
  va_end(args);
  if (written <= 0) return NYBLER_OK;
  return nybler_overlay_append_line(
    overlay, list, line_index, buffer,
    written >= (int)sizeof(buffer) ? sizeof(buffer) - 1 : (size_t)written);
}

NyblerResult nybler_debug_overlay_build(
  const NyblerDebugOverlay *overlay,
  NyblerDisplayList *list
) {
  size_t written = 0;
  size_t i;
  NyblerResult result;
  const uint32_t flags = overlay ? overlay->descriptor.flags : 0;

  if (!overlay || !list) return NYBLER_ERROR_INVALID_ARGUMENT;

  if ((flags & NYBLER_DEBUG_OVERLAY_FLAG_FRAME) && overlay->has_frame &&
      written < overlay->descriptor.max_lines) {
    const double delta = overlay->frame.delta_seconds;
    const double fps = delta > 0.0 ? 1.0 / delta : 0.0;
    result = nybler_overlay_format_line(overlay, list, written,
      "frame %llu  %6.2f fps  %6.2f ms  %ux%u",
      (unsigned long long)overlay->frame.frame_index,
      fps,
      delta * 1000.0,
      overlay->frame.width,
      overlay->frame.height);
    if (result != NYBLER_OK) return result;
    ++written;
  }
  if ((flags & NYBLER_DEBUG_OVERLAY_FLAG_ARENA) && overlay->has_arena &&
      written < overlay->descriptor.max_lines) {
    result = nybler_overlay_format_line(overlay, list, written,
      "arena frames=%llu reuse=%llu creates=%llu growths=%llu",
      (unsigned long long)overlay->arena.frames_recorded,
      (unsigned long long)overlay->arena.buffer_reuses,
      (unsigned long long)overlay->arena.buffer_creations,
      (unsigned long long)overlay->arena.buffer_growths);
    if (result != NYBLER_OK) return result;
    ++written;
  }
  if ((flags & NYBLER_DEBUG_OVERLAY_FLAG_TEXT) && overlay->has_text &&
      written < overlay->descriptor.max_lines) {
    result = nybler_overlay_format_line(overlay, list, written,
      "glyphs=%u cps=%u atlas=%ux%u repack=%u retired=%u",
      overlay->text.glyph_count,
      overlay->text.codepoint_count,
      overlay->text.atlas_width,
      overlay->text.atlas_height,
      overlay->text.repack_count,
      overlay->text.retired_generations);
    if (result != NYBLER_OK) return result;
    ++written;
  }
  if ((flags & NYBLER_DEBUG_OVERLAY_FLAG_SHADER) && overlay->has_shader &&
      written < overlay->descriptor.max_lines) {
    if (overlay->shader_label[0]) {
      result = nybler_overlay_format_line(overlay, list, written,
        "shader %s v%u", overlay->shader_label, overlay->shader_version);
    } else {
      result = nybler_overlay_format_line(overlay, list, written,
        "shader v%u", overlay->shader_version);
    }
    if (result != NYBLER_OK) return result;
    ++written;
  }

  for (i = 0; i < overlay->line_count &&
       written < overlay->descriptor.max_lines; ++i) {
    result = nybler_overlay_append_line(
      overlay, list, written,
      overlay->lines[i].text, overlay->lines[i].length);
    if (result != NYBLER_OK) return result;
    ++written;
  }
  return NYBLER_OK;
}

NyblerResult nybler_debug_overlay_record(
  NyblerDebugOverlay *overlay,
  NyblerPainter *painter,
  NyblerCommandEncoder *encoder,
  const NyblerViewport *viewport,
  const NyblerRenderPassDescriptor *render_pass
) {
  NyblerResult result;

  if (!overlay || !painter || !encoder || !viewport || !render_pass) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  nybler_display_list_clear(overlay->list);
  result = nybler_debug_overlay_build(overlay, overlay->list);
  if (result != NYBLER_OK) return result;
  return nybler_painter_record(
    painter, encoder, viewport, overlay->list, render_pass);
}

void nybler_debug_overlay_release(NyblerDebugOverlay *overlay) {
  if (!overlay) return;
  nybler_debug_overlay_clear_lines(overlay);
  free(overlay->lines);
  nybler_display_list_release(overlay->list);
  free(overlay);
}
