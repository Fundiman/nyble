#include "internal.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define NYBLER_CAPTURE_MAGIC "NYBLFRM1"
#define NYBLER_CAPTURE_VERSION 1u
#define NYBLER_CAPTURE_MAX_FRAMES 65536u
#define NYBLER_CAPTURE_MAX_ITEMS 1048576u
#define NYBLER_CAPTURE_MAX_RECTS 65536u
#define NYBLER_CAPTURE_MAX_TEXT 1048576u

static FILE *nybler_capture_open_file(const char *path, const char *mode) {
  FILE *file = NULL;

#if defined(_MSC_VER)
  if (fopen_s(&file, path, mode) != 0) return NULL;
#else
  file = fopen(path, mode);
#endif
  return file;
}

typedef struct NyblerCapturedFrame {
  NyblerFrameInfo info;
  NyblerViewport viewport;
  NyblerRect *dirty_rects;
  size_t dirty_rect_count;
  NyblerDisplayList *list;
} NyblerCapturedFrame;

struct NyblerFrameCapture {
  NyblerDevice *device;
  NyblerCapturedFrame *frames;
  size_t frame_count;
  size_t frame_capacity;
  NyblerCapturedFrame pending;
  int recording;
  uint8_t *data;
  size_t data_size;
};

struct NyblerFrameReplay {
  NyblerDevice *device;
  NyblerCapturedFrame *frames;
  size_t frame_count;
};

static void nybler_capture_free_frame(NyblerCapturedFrame *frame) {
  if (!frame) return;
  nybler_display_list_release(frame->list);
  free(frame->dirty_rects);
  memset(frame, 0, sizeof(*frame));
}

static void nybler_capture_invalidate_data(NyblerFrameCapture *capture) {
  if (!capture) return;
  free(capture->data);
  capture->data = NULL;
  capture->data_size = 0;
}

typedef struct NyblerCaptureWriter {
  uint8_t *data;
  size_t size;
  size_t capacity;
  int failed;
} NyblerCaptureWriter;

static void nybler_writer_fail(NyblerCaptureWriter *writer) {
  writer->failed = 1;
}

static void nybler_writer_reserve(
  NyblerCaptureWriter *writer,
  size_t amount
) {
  uint8_t *grown;
  size_t next;

  if (writer->failed || amount > SIZE_MAX - writer->size) {
    nybler_writer_fail(writer);
    return;
  }
  if (writer->size + amount <= writer->capacity) return;
  next = writer->capacity ? writer->capacity : 1024;
  while (next < writer->size + amount) {
    if (next > SIZE_MAX / 2) {
      nybler_writer_fail(writer);
      return;
    }
    next *= 2;
  }
  grown = (uint8_t *)realloc(writer->data, next);
  if (!grown) {
    nybler_writer_fail(writer);
    return;
  }
  writer->data = grown;
  writer->capacity = next;
}

static void nybler_writer_bytes(
  NyblerCaptureWriter *writer,
  const void *bytes,
  size_t size
) {
  nybler_writer_reserve(writer, size);
  if (writer->failed) return;
  if (size) memcpy(writer->data + writer->size, bytes, size);
  writer->size += size;
}

static void nybler_writer_u32(NyblerCaptureWriter *writer, uint32_t value) {
  uint8_t bytes[4];
  bytes[0] = (uint8_t)(value & 0xffu);
  bytes[1] = (uint8_t)((value >> 8) & 0xffu);
  bytes[2] = (uint8_t)((value >> 16) & 0xffu);
  bytes[3] = (uint8_t)((value >> 24) & 0xffu);
  nybler_writer_bytes(writer, bytes, sizeof(bytes));
}

static void nybler_writer_u64(NyblerCaptureWriter *writer, uint64_t value) {
  nybler_writer_u32(writer, (uint32_t)(value & 0xffffffffu));
  nybler_writer_u32(writer, (uint32_t)(value >> 32));
}

static void nybler_writer_f32(NyblerCaptureWriter *writer, float value) {
  uint32_t bits;
  memcpy(&bits, &value, sizeof(bits));
  nybler_writer_u32(writer, bits);
}

static void nybler_writer_f64(NyblerCaptureWriter *writer, double value) {
  uint64_t bits;
  memcpy(&bits, &value, sizeof(bits));
  nybler_writer_u64(writer, bits);
}

typedef struct NyblerCaptureReader {
  const uint8_t *data;
  size_t size;
  size_t offset;
  int failed;
} NyblerCaptureReader;

static void nybler_reader_fail(NyblerCaptureReader *reader) {
  reader->failed = 1;
}

static void nybler_reader_bytes(
  NyblerCaptureReader *reader,
  void *bytes,
  size_t size
) {
  if (reader->failed || reader->offset > reader->size ||
      size > reader->size - reader->offset) {
    nybler_reader_fail(reader);
    return;
  }
  if (size) memcpy(bytes, reader->data + reader->offset, size);
  reader->offset += size;
}

static uint32_t nybler_reader_u32(NyblerCaptureReader *reader) {
  uint8_t bytes[4];
  nybler_reader_bytes(reader, bytes, sizeof(bytes));
  if (reader->failed) return 0;
  return (uint32_t)bytes[0] |
    ((uint32_t)bytes[1] << 8) |
    ((uint32_t)bytes[2] << 16) |
    ((uint32_t)bytes[3] << 24);
}

static uint64_t nybler_reader_u64(NyblerCaptureReader *reader) {
  uint64_t low = nybler_reader_u32(reader);
  uint64_t high = nybler_reader_u32(reader);
  return low | (high << 32);
}

static float nybler_reader_f32(NyblerCaptureReader *reader) {
  uint32_t bits = nybler_reader_u32(reader);
  float value;
  memcpy(&value, &bits, sizeof(value));
  return value;
}

static double nybler_reader_f64(NyblerCaptureReader *reader) {
  uint64_t bits = nybler_reader_u64(reader);
  double value;
  memcpy(&value, &bits, sizeof(value));
  return value;
}

static void nybler_writer_rect(
  NyblerCaptureWriter *writer,
  const NyblerRect *rect
) {
  nybler_writer_f32(writer, rect->x);
  nybler_writer_f32(writer, rect->y);
  nybler_writer_f32(writer, rect->width);
  nybler_writer_f32(writer, rect->height);
}

static void nybler_writer_color(
  NyblerCaptureWriter *writer,
  const NyblerColor *color
) {
  nybler_writer_f32(writer, color->r);
  nybler_writer_f32(writer, color->g);
  nybler_writer_f32(writer, color->b);
  nybler_writer_f32(writer, color->a);
}

static void nybler_reader_rect(
  NyblerCaptureReader *reader,
  NyblerRect *rect
) {
  rect->x = nybler_reader_f32(reader);
  rect->y = nybler_reader_f32(reader);
  rect->width = nybler_reader_f32(reader);
  rect->height = nybler_reader_f32(reader);
}

static void nybler_reader_color(
  NyblerCaptureReader *reader,
  NyblerColor *color
) {
  color->r = nybler_reader_f32(reader);
  color->g = nybler_reader_f32(reader);
  color->b = nybler_reader_f32(reader);
  color->a = nybler_reader_f32(reader);
}

static NyblerResult nybler_capture_serialize(
  const NyblerFrameCapture *capture,
  uint8_t **out_data,
  size_t *out_size
) {
  NyblerCaptureWriter writer;
  size_t frame_index;
  size_t i;

  if (capture->frame_count > NYBLER_CAPTURE_MAX_FRAMES) {
    return NYBLER_ERROR_OUT_OF_MEMORY;
  }
  memset(&writer, 0, sizeof(writer));
  nybler_writer_bytes(&writer, NYBLER_CAPTURE_MAGIC, 8);
  nybler_writer_u32(&writer, NYBLER_CAPTURE_VERSION);
  nybler_writer_u32(&writer, (uint32_t)capture->frame_count);

  for (frame_index = 0; frame_index < capture->frame_count; ++frame_index) {
    const NyblerCapturedFrame *frame = &capture->frames[frame_index];
    nybler_writer_u64(&writer, frame->info.frame_index);
    nybler_writer_u64(&writer, frame->info.time_ns);
    nybler_writer_f64(&writer, frame->info.elapsed_seconds);
    nybler_writer_f64(&writer, frame->info.delta_seconds);
    nybler_writer_u32(&writer, frame->info.width);
    nybler_writer_u32(&writer, frame->info.height);
    nybler_writer_u32(&writer, frame->info.should_close ? 1u : 0u);
    nybler_writer_f32(&writer, frame->viewport.width);
    nybler_writer_f32(&writer, frame->viewport.height);

    nybler_writer_u32(&writer, (uint32_t)frame->dirty_rect_count);
    for (i = 0; i < frame->dirty_rect_count; ++i) {
      nybler_writer_rect(&writer, &frame->dirty_rects[i]);
    }

    if (nybler_display_list_length(frame->list) > NYBLER_CAPTURE_MAX_ITEMS) {
      free(writer.data);
      return NYBLER_ERROR_OUT_OF_MEMORY;
    }
    nybler_writer_u32(&writer, (uint32_t)nybler_display_list_length(frame->list));
    for (i = 0; i < nybler_display_list_length(frame->list); ++i) {
      const NyblerDisplayItem *item = nybler_display_list_item(frame->list, i);

      if (item->kind == NYBLER_DISPLAY_ITEM_TEXT && item->text &&
          item->text_length > NYBLER_CAPTURE_MAX_TEXT) {
        free(writer.data);
        return NYBLER_ERROR_OUT_OF_MEMORY;
      }
      nybler_writer_u32(&writer, (uint32_t)item->kind);
      nybler_writer_rect(&writer, &item->rect);
      nybler_writer_color(&writer, &item->color);
      if (item->kind == NYBLER_DISPLAY_ITEM_TEXT && item->text &&
          item->text_length) {
        nybler_writer_u64(&writer, (uint64_t)item->text_length);
        nybler_writer_bytes(&writer, item->text, item->text_length);
      } else {
        nybler_writer_u64(&writer, 0);
      }
    }
  }

  if (writer.failed) {
    free(writer.data);
    return NYBLER_ERROR_OUT_OF_MEMORY;
  }
  *out_data = writer.data;
  *out_size = writer.size;
  return NYBLER_OK;
}

static NyblerResult nybler_capture_add_frame(
  NyblerFrameCapture *capture,
  const NyblerCapturedFrame *frame
) {
  NyblerCapturedFrame *grown;
  size_t next;

  if (capture->frame_count == capture->frame_capacity) {
    next = capture->frame_capacity ? capture->frame_capacity * 2 : 4;
    if (next <= capture->frame_capacity ||
        next > SIZE_MAX / sizeof(*grown)) {
      return NYBLER_ERROR_OUT_OF_MEMORY;
    }
    grown = (NyblerCapturedFrame *)realloc(
      capture->frames, next * sizeof(*grown));
    if (!grown) return NYBLER_ERROR_OUT_OF_MEMORY;
    capture->frames = grown;
    capture->frame_capacity = next;
  }
  capture->frames[capture->frame_count++] = *frame;
  return NYBLER_OK;
}

NyblerResult nybler_frame_capture_create(
  NyblerDevice *device,
  const NyblerFrameCaptureDescriptor *descriptor,
  NyblerFrameCapture **out_capture
) {
  NyblerFrameCapture *capture;

  if (!device || !descriptor || !out_capture) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  *out_capture = NULL;
  if (descriptor->version != 1 || descriptor->flags != 0) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  capture = (NyblerFrameCapture *)calloc(1, sizeof(*capture));
  if (!capture) return NYBLER_ERROR_OUT_OF_MEMORY;
  capture->device = device;
  *out_capture = capture;
  return NYBLER_OK;
}

NyblerResult nybler_frame_capture_begin(
  NyblerFrameCapture *capture,
  const NyblerFrameInfo *frame,
  const NyblerViewport *viewport,
  const NyblerRect *dirty_rects,
  size_t dirty_rect_count
) {
  NyblerResult result;

  if (!capture || !frame || !viewport) return NYBLER_ERROR_INVALID_ARGUMENT;
  if (capture->recording ||
      (dirty_rect_count && !dirty_rects) ||
      dirty_rect_count > NYBLER_CAPTURE_MAX_RECTS ||
      dirty_rect_count > SIZE_MAX / sizeof(*dirty_rects)) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  nybler_capture_invalidate_data(capture);
  nybler_capture_free_frame(&capture->pending);

  capture->pending.info = *frame;
  capture->pending.viewport = *viewport;
  if (dirty_rect_count) {
    capture->pending.dirty_rects = (NyblerRect *)malloc(
      dirty_rect_count * sizeof(*dirty_rects));
    if (!capture->pending.dirty_rects) return NYBLER_ERROR_OUT_OF_MEMORY;
    memcpy(capture->pending.dirty_rects, dirty_rects,
      dirty_rect_count * sizeof(*dirty_rects));
    capture->pending.dirty_rect_count = dirty_rect_count;
  }
  result = nybler_display_list_create(&capture->pending.list);
  if (result != NYBLER_OK) {
    nybler_capture_free_frame(&capture->pending);
    return result;
  }
  capture->recording = 1;
  return NYBLER_OK;
}

NyblerResult nybler_frame_capture_append_display_list(
  NyblerFrameCapture *capture,
  const NyblerDisplayList *list
) {
  size_t i;

  if (!capture || !list || !capture->recording) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  nybler_capture_invalidate_data(capture);
  if (nybler_display_list_length(list) > NYBLER_CAPTURE_MAX_ITEMS ||
      nybler_display_list_length(capture->pending.list) +
        nybler_display_list_length(list) > NYBLER_CAPTURE_MAX_ITEMS) {
    return NYBLER_ERROR_OUT_OF_MEMORY;
  }
  for (i = 0; i < nybler_display_list_length(list); ++i) {
    const NyblerDisplayItem *item = nybler_display_list_item(list, i);
    NyblerResult result;

    if (item->kind == NYBLER_DISPLAY_ITEM_TEXT && item->text &&
        item->text_length > NYBLER_CAPTURE_MAX_TEXT) {
      return NYBLER_ERROR_OUT_OF_MEMORY;
    }

    if (item->kind == NYBLER_DISPLAY_ITEM_BOX) {
      result = nybler_display_list_append_rect(
        capture->pending.list, &item->rect, &item->color);
    } else if (item->kind == NYBLER_DISPLAY_ITEM_TEXT && item->text &&
               item->text_length) {
      result = nybler_display_list_append_text(
        capture->pending.list, &item->rect, &item->color,
        item->text, item->text_length);
    } else {
      continue;
    }
    if (result != NYBLER_OK) return result;
  }
  return NYBLER_OK;
}

NyblerResult nybler_frame_capture_end(NyblerFrameCapture *capture) {
  NyblerCapturedFrame frame;
  NyblerResult result;

  if (!capture || !capture->recording) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  if (capture->frame_count >= NYBLER_CAPTURE_MAX_FRAMES) {
    nybler_capture_free_frame(&capture->pending);
    capture->recording = 0;
    return NYBLER_ERROR_OUT_OF_MEMORY;
  }
  frame = capture->pending;
  memset(&capture->pending, 0, sizeof(capture->pending));
  capture->recording = 0;
  result = nybler_capture_add_frame(capture, &frame);
  if (result != NYBLER_OK) {
    nybler_capture_free_frame(&frame);
    return result;
  }
  nybler_capture_invalidate_data(capture);
  return NYBLER_OK;
}

NyblerResult nybler_frame_capture_get_data(
  NyblerFrameCapture *capture,
  const uint8_t **out_data,
  size_t *out_size
) {
  uint8_t *data;
  size_t size;
  NyblerResult result;

  if (!capture || !out_data || !out_size) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  if (capture->recording) return NYBLER_ERROR_INVALID_ARGUMENT;
  result = nybler_capture_serialize(capture, &data, &size);
  if (result != NYBLER_OK) return result;
  nybler_capture_invalidate_data(capture);
  capture->data = data;
  capture->data_size = size;
  *out_data = capture->data;
  *out_size = capture->data_size;
  return NYBLER_OK;
}

NyblerResult nybler_frame_capture_write_file(
  NyblerFrameCapture *capture,
  const char *path
) {
  const uint8_t *data;
  size_t size;
  FILE *file;
  NyblerResult result;

  if (!capture || !path || !*path) return NYBLER_ERROR_INVALID_ARGUMENT;
  result = nybler_frame_capture_get_data(capture, &data, &size);
  if (result != NYBLER_OK) return result;
  file = nybler_capture_open_file(path, "wb");
  if (!file) return NYBLER_ERROR_INVALID_ARGUMENT;
  if (size && fwrite(data, 1, size, file) != size) {
    fclose(file);
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  if (fclose(file) != 0) return NYBLER_ERROR_INVALID_ARGUMENT;
  return NYBLER_OK;
}

void nybler_frame_capture_release(NyblerFrameCapture *capture) {
  size_t i;

  if (!capture) return;
  for (i = 0; i < capture->frame_count; ++i) {
    nybler_capture_free_frame(&capture->frames[i]);
  }
  nybler_capture_free_frame(&capture->pending);
  free(capture->frames);
  free(capture->data);
  free(capture);
}

static NyblerResult nybler_replay_read_item(
  NyblerCaptureReader *reader,
  NyblerDisplayList *list
) {
  uint32_t kind = nybler_reader_u32(reader);
  NyblerRect rect;
  NyblerColor color;
  uint64_t text_length;
  NyblerResult result;

  nybler_reader_rect(reader, &rect);
  nybler_reader_color(reader, &color);
  text_length = nybler_reader_u64(reader);
  if (reader->failed) return NYBLER_ERROR_INVALID_ARGUMENT;
  if (text_length > NYBLER_CAPTURE_MAX_TEXT ||
      text_length > reader->size - reader->offset) {
    nybler_reader_fail(reader);
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }

  if (kind == NYBLER_DISPLAY_ITEM_TEXT && text_length) {
    result = nybler_display_list_append_text(
      list, &rect, &color,
      (const char *)(reader->data + reader->offset), (size_t)text_length);
    reader->offset += (size_t)text_length;
  } else {
    result = nybler_display_list_append_rect(list, &rect, &color);
  }
  return result;
}

static NyblerResult nybler_replay_parse_frames(
  NyblerDevice *device,
  NyblerCaptureReader *reader,
  uint32_t frame_count,
  NyblerCapturedFrame **out_frames,
  size_t *out_count
) {
  NyblerCapturedFrame *frames;
  size_t parsed = 0;
  uint32_t frame_index;

  if (frame_count > NYBLER_CAPTURE_MAX_FRAMES) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  frames = (NyblerCapturedFrame *)calloc(
    frame_count ? frame_count : 1, sizeof(*frames));
  if (!frames) return NYBLER_ERROR_OUT_OF_MEMORY;

  for (frame_index = 0; frame_index < frame_count; ++frame_index) {
    NyblerCapturedFrame *frame = &frames[frame_index];
    uint32_t should_close;
    uint32_t dirty_count;
    uint32_t item_count;
    uint32_t i;

    frame->info.frame_index = nybler_reader_u64(reader);
    frame->info.time_ns = nybler_reader_u64(reader);
    frame->info.elapsed_seconds = nybler_reader_f64(reader);
    frame->info.delta_seconds = nybler_reader_f64(reader);
    frame->info.width = nybler_reader_u32(reader);
    frame->info.height = nybler_reader_u32(reader);
    should_close = nybler_reader_u32(reader);
    frame->info.should_close = should_close ? 1 : 0;
    frame->viewport.width = nybler_reader_f32(reader);
    frame->viewport.height = nybler_reader_f32(reader);
    if (reader->failed) goto fail;

    dirty_count = nybler_reader_u32(reader);
    if (dirty_count > NYBLER_CAPTURE_MAX_RECTS) goto fail;
    if (dirty_count) {
      frame->dirty_rects = (NyblerRect *)malloc(
        dirty_count * sizeof(*frame->dirty_rects));
      if (!frame->dirty_rects) goto fail;
      frame->dirty_rect_count = dirty_count;
      for (i = 0; i < dirty_count; ++i) {
        nybler_reader_rect(reader, &frame->dirty_rects[i]);
      }
    }
    if (reader->failed) goto fail;

    {
      NyblerResult result = nybler_display_list_create(&frame->list);
      if (result != NYBLER_OK) goto fail;
    }
    item_count = nybler_reader_u32(reader);
    if (item_count > NYBLER_CAPTURE_MAX_ITEMS) goto fail;
    for (i = 0; i < item_count; ++i) {
      NyblerResult result = nybler_replay_read_item(reader, frame->list);
      if (result != NYBLER_OK || reader->failed) goto fail;
    }
    parsed++;
  }

  *out_frames = frames;
  *out_count = frame_count;
  return NYBLER_OK;

fail:
  {
    size_t i;
    for (i = 0; i < parsed + 1 && i < frame_count; ++i) {
      nybler_capture_free_frame(&frames[i]);
    }
  }
  free(frames);
  return NYBLER_ERROR_INVALID_ARGUMENT;
}

NyblerResult nybler_frame_replay_create(
  NyblerDevice *device,
  const NyblerFrameReplayDescriptor *descriptor,
  const void *data,
  size_t data_size,
  NyblerFrameReplay **out_replay
) {
  NyblerCaptureReader reader;
  NyblerFrameReplay *replay;
  NyblerCapturedFrame *frames = NULL;
  size_t frame_count = 0;
  uint8_t magic[8];
  uint32_t version;
  uint32_t count;
  NyblerResult result;

  if (!device || !descriptor || !data || !out_replay) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  *out_replay = NULL;
  if (descriptor->version != 1 || descriptor->flags != 0) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  memset(&reader, 0, sizeof(reader));
  reader.data = (const uint8_t *)data;
  reader.size = data_size;
  nybler_reader_bytes(&reader, magic, sizeof(magic));
  if (reader.failed || memcmp(magic, NYBLER_CAPTURE_MAGIC, sizeof(magic))) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  version = nybler_reader_u32(&reader);
  count = nybler_reader_u32(&reader);
  if (reader.failed || version != NYBLER_CAPTURE_VERSION) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }

  result = nybler_replay_parse_frames(
    device, &reader, count, &frames, &frame_count);
  if (result != NYBLER_OK) return result;
  if (reader.failed || reader.offset != reader.size) {
    {
      size_t i;
      for (i = 0; i < frame_count; ++i) nybler_capture_free_frame(&frames[i]);
    }
    free(frames);
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }

  replay = (NyblerFrameReplay *)calloc(1, sizeof(*replay));
  if (!replay) {
    {
      size_t i;
      for (i = 0; i < frame_count; ++i) nybler_capture_free_frame(&frames[i]);
    }
    free(frames);
    return NYBLER_ERROR_OUT_OF_MEMORY;
  }
  replay->device = device;
  replay->frames = frames;
  replay->frame_count = frame_count;
  *out_replay = replay;
  return NYBLER_OK;
}

NyblerResult nybler_frame_replay_create_from_file(
  NyblerDevice *device,
  const NyblerFrameReplayDescriptor *descriptor,
  const char *path,
  NyblerFrameReplay **out_replay
) {
  FILE *file;
  long size;
  uint8_t *data;
  size_t read;
  NyblerResult result;

  if (!device || !descriptor || !path || !*path || !out_replay) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  *out_replay = NULL;
  file = nybler_capture_open_file(path, "rb");
  if (!file) return NYBLER_ERROR_INVALID_ARGUMENT;
  if (fseek(file, 0, SEEK_END) != 0) {
    fclose(file);
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  size = ftell(file);
  if (size < 0 || fseek(file, 0, SEEK_SET) != 0) {
    fclose(file);
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  data = (uint8_t *)malloc((size_t)size ? (size_t)size : 1);
  if (!data) {
    fclose(file);
    return NYBLER_ERROR_OUT_OF_MEMORY;
  }
  read = fread(data, 1, (size_t)size, file);
  fclose(file);
  if (read != (size_t)size) {
    free(data);
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  result = nybler_frame_replay_create(
    device, descriptor, data, (size_t)size, out_replay);
  free(data);
  return result;
}

size_t nybler_frame_replay_get_frame_count(
  const NyblerFrameReplay *replay
) {
  return replay ? replay->frame_count : 0;
}

NyblerResult nybler_frame_replay_get_frame_info(
  const NyblerFrameReplay *replay,
  size_t index,
  NyblerFrameInfo *out_frame
) {
  if (!replay || !out_frame || index >= replay->frame_count) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  *out_frame = replay->frames[index].info;
  return NYBLER_OK;
}

NyblerResult nybler_frame_replay_get_viewport(
  const NyblerFrameReplay *replay,
  size_t index,
  NyblerViewport *out_viewport
) {
  if (!replay || !out_viewport || index >= replay->frame_count) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  *out_viewport = replay->frames[index].viewport;
  return NYBLER_OK;
}

NyblerResult nybler_frame_replay_get_display_list(
  const NyblerFrameReplay *replay,
  size_t index,
  NyblerDisplayList **out_list
) {
  if (!replay || !out_list || index >= replay->frame_count) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  *out_list = replay->frames[index].list;
  return NYBLER_OK;
}

size_t nybler_frame_replay_get_dirty_rect_count(
  const NyblerFrameReplay *replay,
  size_t index
) {
  if (!replay || index >= replay->frame_count) return 0;
  return replay->frames[index].dirty_rect_count;
}

const NyblerRect *nybler_frame_replay_get_dirty_rect(
  const NyblerFrameReplay *replay,
  size_t index,
  size_t rect_index
) {
  if (!replay || index >= replay->frame_count ||
      rect_index >= replay->frames[index].dirty_rect_count) {
    return NULL;
  }
  return &replay->frames[index].dirty_rects[rect_index];
}

NyblerResult nybler_frame_replay_record_frame(
  const NyblerFrameReplay *replay,
  size_t index,
  NyblerPainter *painter,
  NyblerCommandEncoder *encoder,
  const NyblerRenderPassDescriptor *render_pass
) {
  const NyblerCapturedFrame *frame;

  if (!replay || !painter || !encoder || !render_pass ||
      index >= replay->frame_count) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  frame = &replay->frames[index];
  return nybler_painter_record_dirty(
    painter, encoder, &frame->viewport, frame->list, render_pass,
    frame->dirty_rect_count ? frame->dirty_rects : NULL,
    frame->dirty_rect_count);
}

void nybler_frame_replay_release(NyblerFrameReplay *replay) {
  size_t i;

  if (!replay) return;
  for (i = 0; i < replay->frame_count; ++i) {
    nybler_capture_free_frame(&replay->frames[i]);
  }
  free(replay->frames);
  free(replay);
}
