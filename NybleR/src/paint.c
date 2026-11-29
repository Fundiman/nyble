#include "internal.h"

#include <stdlib.h>
#include <string.h>

typedef struct NyblerPainterBuffer {
  NyblerBuffer *buffer;
  struct NyblerPainterBuffer *next;
} NyblerPainterBuffer;

struct NyblerPainter {
  NyblerDevice *device;
  NyblerShaderModule *vertex_module;
  NyblerShaderModule *fragment_module;
  NyblerRenderPipeline *pipeline;
  NyblerTextRenderer *text_renderer;
  NyblerPainterBuffer *buffers;
  NyblerVertexArena *vertex_arena;
};

/* Color quads have 6 floats per vertex; textured glyph quads have 8. */
enum {
  NYBLER_VERTEX_ARENA_COLOR = 0,
  NYBLER_VERTEX_ARENA_TEXT = 1,
  NYBLER_VERTEX_ARENA_STREAM_COUNT = 2
};

typedef struct NyblerVertexArenaRetired {
  NyblerBuffer *buffer;
  struct NyblerVertexArenaRetired *next;
} NyblerVertexArenaRetired;

typedef struct NyblerVertexArenaStream {
  NyblerBuffer *buffer;
  NyblerVertexArenaRetired *retired;
  float *host;
  size_t capacity;
  size_t stride_floats;
  const char *label;
} NyblerVertexArenaStream;

struct NyblerVertexArena {
  NyblerDevice *device;
  uint32_t max_vertex_capacity;
  NyblerVertexArenaStream streams[NYBLER_VERTEX_ARENA_STREAM_COUNT];
  NyblerVertexArenaStats stats;
};

static const char painter_vertex_wgsl[] =
  "struct VertexOut {\n"
  "  @builtin(position) position : vec4<f32>,\n"
  "  @location(0) color : vec4<f32>,\n"
  "};\n"
  "@vertex\n"
  "fn vs_main(\n"
  "  @location(0) position : vec2<f32>,\n"
  "  @location(1) color : vec4<f32>\n"
  ") -> VertexOut {\n"
  "  var out : VertexOut;\n"
  "  out.position = vec4<f32>(position, 0.0, 1.0);\n"
  "  out.color = color;\n"
  "  return out;\n"
  "}\n";

static const char painter_fragment_wgsl[] =
  "@fragment\n"
  "fn fs_main(@location(0) color : vec4<f32>) -> @location(0) vec4<f32> {\n"
  "  return color;\n"
  "}\n";

static void nybler_painter_write_vertex(
  float *vertices,
  size_t *index,
  float x,
  float y,
  const NyblerColor *color
) {
  size_t base = *index * 6;
  vertices[base] = x;
  vertices[base + 1] = y;
  vertices[base + 2] = color->r;
  vertices[base + 3] = color->g;
  vertices[base + 4] = color->b;
  vertices[base + 5] = color->a;
  (*index)++;
}

static void nybler_painter_write_quad(
  float *vertices,
  size_t *index,
  const NyblerViewport *viewport,
  const NyblerRect *rect,
  const NyblerColor *color
) {
  float left = (rect->x / viewport->width) * 2.0f - 1.0f;
  float right =
    ((rect->x + rect->width) / viewport->width) * 2.0f - 1.0f;
  float top = 1.0f - (rect->y / viewport->height) * 2.0f;
  float bottom =
    1.0f - ((rect->y + rect->height) / viewport->height) * 2.0f;

  nybler_painter_write_vertex(vertices, index, left, top, color);
  nybler_painter_write_vertex(vertices, index, left, bottom, color);
  nybler_painter_write_vertex(vertices, index, right, top, color);
  nybler_painter_write_vertex(vertices, index, right, top, color);
  nybler_painter_write_vertex(vertices, index, left, bottom, color);
  nybler_painter_write_vertex(vertices, index, right, bottom, color);
}

static int nybler_painter_item_visible(const NyblerDisplayItem *item) {
  return item &&
    (item->kind == NYBLER_DISPLAY_ITEM_BOX ||
     item->kind == NYBLER_DISPLAY_ITEM_TEXT) &&
    item->rect.width > 0.0f && item->rect.height > 0.0f &&
    item->color.a > 0.0f;
}

static int nybler_painter_item_in_dirty(
  const NyblerDisplayItem *item,
  const NyblerRect *dirty_rects,
  size_t dirty_rect_count
) {
  size_t i;

  if (!dirty_rects || dirty_rect_count == 0) return 1;
  for (i = 0; i < dirty_rect_count; ++i) {
    const NyblerRect *dirty = &dirty_rects[i];
    if (item->rect.x + item->rect.width <= dirty->x ||
        dirty->x + dirty->width <= item->rect.x ||
        item->rect.y + item->rect.height <= dirty->y ||
        dirty->y + dirty->height <= item->rect.y) {
      continue;
    }
    return 1;
  }
  return 0;
}

static int nybler_painter_append_buffer(
  NyblerPainter *painter,
  NyblerBuffer *buffer
) {
  NyblerPainterBuffer *entry =
    (NyblerPainterBuffer *)calloc(1, sizeof(*entry));

  if (!entry) return 0;
  entry->buffer = buffer;
  entry->next = painter->buffers;
  painter->buffers = entry;
  return 1;
}

/* ---- Retained vertex staging ---------------------------------------------- */

static int nybler_vertex_arena_reserve_stream(
  NyblerVertexArena *arena,
  NyblerVertexArenaStream *stream,
  size_t required
) {
  NyblerBufferDescriptor descriptor;
  NyblerVertexArenaRetired *retired = NULL;
  NyblerBuffer *buffer = NULL;
  float *host;
  size_t capacity;
  size_t old_bytes;
  size_t new_bytes;
  NyblerResult result;

  if (required <= stream->capacity) return 1;
  if (arena->max_vertex_capacity &&
      required > arena->max_vertex_capacity) {
    return 0;
  }

  capacity = stream->capacity ? stream->capacity : 64;
  while (capacity < required) {
    size_t next = capacity * 2;
    if (next < capacity) return 0;
    if (arena->max_vertex_capacity && next > arena->max_vertex_capacity) {
      capacity = arena->max_vertex_capacity;
      break;
    }
    capacity = next;
  }
  if (capacity > SIZE_MAX / stream->stride_floats / sizeof(float)) return 0;
  new_bytes = capacity * stream->stride_floats * sizeof(float);
  old_bytes = stream->capacity * stream->stride_floats * sizeof(float);

  /* Build the replacement state before mutating the stream. A failed GPU
   * allocation must leave the old host staging and buffer usable together. */
  host = (float *)malloc(new_bytes);
  if (!host) return 0;
  if (stream->host && old_bytes) memcpy(host, stream->host, old_bytes);

  memset(&descriptor, 0, sizeof(descriptor));
  descriptor.size = (uint64_t)new_bytes;
  descriptor.usage = NYBLER_BUFFER_USAGE_VERTEX;
  descriptor.label = stream->label;
  result = nybler_device_create_buffer(arena->device, &descriptor, &buffer);
  if (result != NYBLER_OK) {
    free(host);
    return 0;
  }

  if (stream->buffer) {
    retired = (NyblerVertexArenaRetired *)calloc(1, sizeof(*retired));
    if (!retired) {
      nybler_buffer_release(buffer);
      free(host);
      return 0;
    }
  }

  free(stream->host);
  stream->host = host;
  stream->capacity = capacity;
  arena->stats.host_allocations++;

  if (retired) {
    retired->buffer = stream->buffer;
    retired->next = stream->retired;
    stream->retired = retired;
    arena->stats.buffer_growths++;
  }
  stream->buffer = buffer;
  arena->stats.buffer_creations++;
  return 1;
}

static void nybler_vertex_arena_init_stream(
  NyblerVertexArenaStream *stream,
  size_t stride_floats,
  const char *label
) {
  stream->stride_floats = stride_floats;
  stream->label = label;
}

NyblerResult nybler_vertex_arena_create(
  NyblerDevice *device,
  const NyblerVertexArenaDescriptor *descriptor,
  NyblerVertexArena **out_arena
) {
  NyblerVertexArena *arena;
  size_t initial;

  if (!device || !descriptor || !out_arena) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  *out_arena = NULL;
  if (descriptor->version != 1 || descriptor->flags != 0) {
    return NYBLER_ERROR_UNSUPPORTED;
  }
  initial = descriptor->initial_vertex_capacity ?
    descriptor->initial_vertex_capacity : 256;
  if (descriptor->max_vertex_capacity &&
      initial > descriptor->max_vertex_capacity) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }

  arena = (NyblerVertexArena *)calloc(1, sizeof(*arena));
  if (!arena) return NYBLER_ERROR_OUT_OF_MEMORY;
  arena->device = device;
  arena->max_vertex_capacity = descriptor->max_vertex_capacity;
  nybler_vertex_arena_init_stream(
    &arena->streams[NYBLER_VERTEX_ARENA_COLOR], 6,
    "nybler arena color vertices");
  nybler_vertex_arena_init_stream(
    &arena->streams[NYBLER_VERTEX_ARENA_TEXT], 8,
    "nybler arena text vertices");

  if (!nybler_vertex_arena_reserve_stream(
        arena, &arena->streams[NYBLER_VERTEX_ARENA_COLOR], initial) ||
      !nybler_vertex_arena_reserve_stream(
        arena, &arena->streams[NYBLER_VERTEX_ARENA_TEXT], initial)) {
    nybler_vertex_arena_release(arena);
    return NYBLER_ERROR_OUT_OF_MEMORY;
  }

  *out_arena = arena;
  return NYBLER_OK;
}

void nybler_vertex_arena_release(NyblerVertexArena *arena) {
  NyblerVertexArenaRetired *entry;
  NyblerVertexArenaRetired *next;
  size_t i;

  if (!arena) return;
  for (i = 0; i < NYBLER_VERTEX_ARENA_STREAM_COUNT; ++i) {
    NyblerVertexArenaStream *stream = &arena->streams[i];
    entry = stream->retired;
    while (entry) {
      next = entry->next;
      nybler_buffer_release(entry->buffer);
      free(entry);
      entry = next;
    }
    nybler_buffer_release(stream->buffer);
    free(stream->host);
  }
  free(arena);
}

void nybler_vertex_arena_get_stats(
  const NyblerVertexArena *arena,
  NyblerVertexArenaStats *out_stats
) {
  if (!out_stats) return;
  memset(out_stats, 0, sizeof(*out_stats));
  if (!arena) return;
  *out_stats = arena->stats;
  out_stats->color_capacity =
    (uint32_t)arena->streams[NYBLER_VERTEX_ARENA_COLOR].capacity;
  out_stats->text_capacity =
    (uint32_t)arena->streams[NYBLER_VERTEX_ARENA_TEXT].capacity;
  out_stats->stream_count = 0;
  for (size_t i = 0; i < NYBLER_VERTEX_ARENA_STREAM_COUNT; ++i) {
    if (arena->streams[i].buffer) out_stats->stream_count++;
  }
}

void nybler_painter_set_vertex_arena(
  NyblerPainter *painter,
  NyblerVertexArena *arena
) {
  if (painter) painter->vertex_arena = arena;
}

NyblerResult nybler_painter_create(
  NyblerDevice *device,
  NyblerPainter **out_painter
) {
  static const NyblerVertexAttribute attributes[] = {
    {0, 0, NYBLER_VERTEX_FORMAT_FLOAT32X2},
    {1, 8, NYBLER_VERTEX_FORMAT_FLOAT32X4}
  };
  static const NyblerColorTargetState target = {
    NYBLER_TEXTURE_FORMAT_RGBA8_UNORM, 0
  };
  NyblerRenderPipelineDescriptor pipeline_descriptor;
  NyblerPainter *painter;
  NyblerResult result;

  if (!device || !out_painter) return NYBLER_ERROR_INVALID_ARGUMENT;
  *out_painter = NULL;

  painter = (NyblerPainter *)calloc(1, sizeof(*painter));
  if (!painter) return NYBLER_ERROR_OUT_OF_MEMORY;
  painter->device = device;

  result = nybler_shader_module_create(
    device,
    NYBLER_SHADER_FORMAT_WGSL,
    painter_vertex_wgsl,
    sizeof(painter_vertex_wgsl) - 1,
    "nybler painter vertex",
    &painter->vertex_module
  );
  if (result != NYBLER_OK) goto fail;
  result = nybler_shader_module_create(
    device,
    NYBLER_SHADER_FORMAT_WGSL,
    painter_fragment_wgsl,
    sizeof(painter_fragment_wgsl) - 1,
    "nybler painter fragment",
    &painter->fragment_module
  );
  if (result != NYBLER_OK) goto fail;

  memset(&pipeline_descriptor, 0, sizeof(pipeline_descriptor));
  pipeline_descriptor.vertex_module = painter->vertex_module;
  pipeline_descriptor.fragment_module = painter->fragment_module;
  pipeline_descriptor.vertex_entry_point = "vs_main";
  pipeline_descriptor.fragment_entry_point = "fs_main";
  pipeline_descriptor.targets = &target;
  pipeline_descriptor.target_count = 1;
  pipeline_descriptor.topology = NYBLER_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
  pipeline_descriptor.vertex_attributes = attributes;
  pipeline_descriptor.vertex_attribute_count = 2;
  pipeline_descriptor.vertex_stride = 24;
  pipeline_descriptor.label = "nybler painter";
  result = nybler_device_create_render_pipeline(
    device, &pipeline_descriptor, &painter->pipeline);
  if (result != NYBLER_OK) goto fail;

  *out_painter = painter;
  return NYBLER_OK;

fail:
  nybler_painter_release(painter);
  return result;
}

void nybler_painter_set_text_renderer(
  NyblerPainter *painter,
  NyblerTextRenderer *renderer
) {
  if (painter) painter->text_renderer = renderer;
}

void nybler_painter_release(NyblerPainter *painter) {
  NyblerPainterBuffer *entry;
  NyblerPainterBuffer *next;

  if (!painter) return;
  entry = painter->buffers;
  while (entry) {
    next = entry->next;
    nybler_buffer_release(entry->buffer);
    free(entry);
    entry = next;
  }
  nybler_render_pipeline_release(painter->pipeline);
  nybler_shader_module_release(painter->fragment_module);
  nybler_shader_module_release(painter->vertex_module);
  free(painter);
}

static NyblerResult nybler_painter_record_internal(
  NyblerPainter *painter,
  NyblerCommandEncoder *encoder,
  const NyblerViewport *viewport,
  const NyblerDisplayList *display_list,
  const NyblerRenderPassDescriptor *render_pass,
  const NyblerRect *dirty_rects,
  size_t dirty_rect_count
) {
  NyblerRenderPassEncoder *pass = NULL;
  NyblerBuffer *color_vertices = NULL;
  NyblerBuffer *text_vertices = NULL;
  float *color_quads = NULL;
  float *text_quads = NULL;
  NyblerVertexArena *arena = painter ? painter->vertex_arena : NULL;
  uint64_t arena_creations_before = 0;
  int arena_frame_reused = 0;
  size_t color_required = 0;
  size_t text_required = 0;
  size_t color_count = 0;
  size_t text_count = 0;
  size_t text_glyph_capacity = 0;
  size_t color_index = 0;
  size_t text_index = 0;
  size_t i;
  NyblerResult result;
  NyblerBufferDescriptor descriptor;

  if (!painter || !encoder || !viewport || !display_list || !render_pass) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  if (viewport->width <= 0.0f || viewport->height <= 0.0f ||
      render_pass->color_attachment_count != 1 ||
      !render_pass->color_attachments ||
      !render_pass->color_attachments[0].texture) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }

  for (i = 0; i < nybler_display_list_length(display_list); ++i) {
    const NyblerDisplayItem *item = nybler_display_list_item(display_list, i);
    if (!nybler_painter_item_visible(item)) continue;
    if (!nybler_painter_item_in_dirty(
          item, dirty_rects, dirty_rect_count)) continue;
    if (painter->text_renderer && item->kind == NYBLER_DISPLAY_ITEM_TEXT) {
      text_count++;
      text_glyph_capacity += item->text_length;
    } else {
      color_count++;
    }
  }
  if (color_count > (SIZE_MAX / 6) / sizeof(float) ||
      text_glyph_capacity > SIZE_MAX / (6 * 8 * sizeof(float))) {
    return NYBLER_ERROR_OUT_OF_MEMORY;
  }
  color_required = color_count * 6;
  text_required = text_glyph_capacity * 6;

  if (arena) {
    if (arena->max_vertex_capacity &&
        (color_required > arena->max_vertex_capacity ||
         text_required > arena->max_vertex_capacity)) {
      return NYBLER_ERROR_INVALID_ARGUMENT;
    }
    arena_creations_before = arena->stats.buffer_creations;
    if (!nybler_vertex_arena_reserve_stream(
          arena, &arena->streams[NYBLER_VERTEX_ARENA_COLOR], color_required) ||
        !nybler_vertex_arena_reserve_stream(
          arena, &arena->streams[NYBLER_VERTEX_ARENA_TEXT], text_required)) {
      return NYBLER_ERROR_OUT_OF_MEMORY;
    }
    color_quads = arena->streams[NYBLER_VERTEX_ARENA_COLOR].host;
    text_quads = arena->streams[NYBLER_VERTEX_ARENA_TEXT].host;
    color_vertices = arena->streams[NYBLER_VERTEX_ARENA_COLOR].buffer;
    text_vertices = arena->streams[NYBLER_VERTEX_ARENA_TEXT].buffer;
  } else {
    if (color_count) {
      color_quads = (float *)calloc(
        color_count * 6 * 6, sizeof(*color_quads));
      if (!color_quads) return NYBLER_ERROR_OUT_OF_MEMORY;
    }
    if (text_glyph_capacity) {
      text_quads = (float *)calloc(
        text_glyph_capacity * 6 * 8, sizeof(*text_quads));
      if (!text_quads) {
        free(color_quads);
        return NYBLER_ERROR_OUT_OF_MEMORY;
      }
    }
  }

  for (i = 0; i < nybler_display_list_length(display_list); ++i) {
    const NyblerDisplayItem *item = nybler_display_list_item(display_list, i);
    if (!nybler_painter_item_visible(item)) continue;
    if (!nybler_painter_item_in_dirty(
          item, dirty_rects, dirty_rect_count)) continue;
    if (painter->text_renderer && item->kind == NYBLER_DISPLAY_ITEM_TEXT) {
      size_t produced = 0;
      if (!nybler_text_shape(
            painter->text_renderer,
            item->text, item->text_length,
            &item->rect, viewport, &item->color,
            text_quads + text_index * 8, &produced,
            (text_glyph_capacity * 6) - text_index)) {
        result = NYBLER_ERROR_UNSUPPORTED;
        goto fail_buffers;
      }
      text_index += produced;
    } else {
      nybler_painter_write_quad(
        color_quads, &color_index, viewport, &item->rect, &item->color);
    }
  }

  if (arena) {
    if (color_required) {
      result = nybler_buffer_write(
        color_vertices, 0, color_quads,
        color_required * 6 * sizeof(float));
      if (result != NYBLER_OK) return result;
    }
    if (text_index) {
      result = nybler_buffer_write(
        text_vertices, 0, text_quads, text_index * 8 * sizeof(float));
      if (result != NYBLER_OK) return result;
    }
    arena_frame_reused =
      arena->stats.buffer_creations == arena_creations_before;
  } else {
    if (color_count) {
      memset(&descriptor, 0, sizeof(descriptor));
      descriptor.size = (uint64_t)color_count * 6 * 6 * sizeof(float);
      descriptor.usage = NYBLER_BUFFER_USAGE_VERTEX;
      descriptor.initial_data = color_quads;
      descriptor.label = "nybler painter color vertices";
      result = nybler_device_create_buffer(
        painter->device, &descriptor, &color_vertices);
      if (result != NYBLER_OK) goto fail_buffers;
      if (!nybler_painter_append_buffer(painter, color_vertices)) {
        nybler_buffer_release(color_vertices);
        color_vertices = NULL;
        result = NYBLER_ERROR_OUT_OF_MEMORY;
        goto fail_buffers;
      }
    }
    if (text_count && text_index) {
      memset(&descriptor, 0, sizeof(descriptor));
      descriptor.size = (uint64_t)text_index * 8 * sizeof(float);
      descriptor.usage = NYBLER_BUFFER_USAGE_VERTEX;
      descriptor.initial_data = text_quads;
      descriptor.label = "nybler painter text vertices";
      result = nybler_device_create_buffer(
        painter->device, &descriptor, &text_vertices);
      if (result != NYBLER_OK) goto fail_buffers;
      if (!nybler_painter_append_buffer(painter, text_vertices)) {
        nybler_buffer_release(text_vertices);
        text_vertices = NULL;
        result = NYBLER_ERROR_OUT_OF_MEMORY;
        goto fail_buffers;
      }
    }
    free(color_quads);
    free(text_quads);
    color_quads = NULL;
    text_quads = NULL;
  }

  result = nybler_command_encoder_begin_render_pass(
    encoder, render_pass, &pass);
  if (result != NYBLER_OK) return result;
  if (color_vertices && color_count) {
    nybler_render_pass_set_pipeline(pass, painter->pipeline);
    nybler_render_pass_set_vertex_buffer(pass, 0, color_vertices, 0);
    nybler_render_pass_draw(pass, (uint32_t)color_count * 6, 1, 0, 0);
  }
  if (text_vertices && text_index && painter->text_renderer) {
    nybler_render_pass_set_pipeline(
      pass, painter->text_renderer->pipeline);
    nybler_render_pass_set_bind_group(
      pass, 0, painter->text_renderer->bind_group);
    nybler_render_pass_set_vertex_buffer(pass, 0, text_vertices, 0);
    nybler_render_pass_draw(pass, (uint32_t)text_index, 1, 0, 0);
  }
  nybler_render_pass_end(pass);
  if (arena) {
    arena->stats.frames_recorded++;
    if (arena_frame_reused) arena->stats.buffer_reuses++;
  }
  return NYBLER_OK;

fail_buffers:
  if (!arena) {
    free(color_quads);
    free(text_quads);
  }
  return result;
}

NyblerResult nybler_painter_record(
  NyblerPainter *painter,
  NyblerCommandEncoder *encoder,
  const NyblerViewport *viewport,
  const NyblerDisplayList *display_list,
  const NyblerRenderPassDescriptor *render_pass
) {
  return nybler_painter_record_internal(
    painter, encoder, viewport, display_list, render_pass, NULL, 0);
}

NyblerResult nybler_painter_record_dirty(
  NyblerPainter *painter,
  NyblerCommandEncoder *encoder,
  const NyblerViewport *viewport,
  const NyblerDisplayList *display_list,
  const NyblerRenderPassDescriptor *render_pass,
  const NyblerRect *dirty_rects,
  size_t dirty_rect_count
) {
  if (!dirty_rects || dirty_rect_count == 0) {
    return nybler_painter_record(
      painter, encoder, viewport, display_list, render_pass);
  }
  return nybler_painter_record_internal(
    painter, encoder, viewport, display_list, render_pass,
    dirty_rects, dirty_rect_count);
}
