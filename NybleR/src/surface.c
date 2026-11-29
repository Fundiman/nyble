#include "backend_dispatch.h"
#include "glfw_window.h"
#include "internal.h"

#include <stdlib.h>
#include <string.h>
#include <time.h>

#if defined(_WIN32)
#include <windows.h>
#endif

#define NYBLER_NS_PER_SECOND 1000000000ULL

static int nybler_surface_explicit_backend(NyblerBackend backend) {
  return backend != NYBLER_BACKEND_AUTO;
}

static NyblerBackend nybler_surface_select_backend(NyblerDevice *device) {
#if defined(__APPLE__)
  if (nybler_backend_metal_available()) return NYBLER_BACKEND_METAL;
#endif
  if (nybler_backend_vulkan_available()) return NYBLER_BACKEND_VULKAN;
  return NYBLER_BACKEND_MESA_GL;
}

static int nybler_surface_glfw_api(NyblerBackend backend) {
  if (backend == NYBLER_BACKEND_MESA_GL) return NYBLER_GLFW_API_EGL;
  return NYBLER_GLFW_API_NONE;
}

uint64_t nybler_internal_monotonic_ns(void) {
#if defined(_WIN32)
  static LARGE_INTEGER frequency;
  static int frequency_ready = 0;
  LARGE_INTEGER counter;

  if (!frequency_ready) {
    if (QueryPerformanceFrequency(&frequency) && frequency.QuadPart > 0) {
      frequency_ready = 1;
    }
  }
  if (frequency_ready && QueryPerformanceCounter(&counter)) {
    return (uint64_t)(
      counter.QuadPart * (LONGLONG)NYBLER_NS_PER_SECOND /
      frequency.QuadPart);
  }
  return (uint64_t)GetTickCount64() * 1000000ULL;
#else
  struct timespec value;
  if (clock_gettime(CLOCK_MONOTONIC, &value) != 0) return 0;
  return (uint64_t)value.tv_sec * NYBLER_NS_PER_SECOND +
    (uint64_t)value.tv_nsec;
#endif
}

void nybler_internal_sleep_ns(uint64_t duration_ns) {
  if (duration_ns == 0) return;
#if defined(_WIN32)
  {
    DWORD milliseconds = (DWORD)(duration_ns / 1000000ULL);
    if (milliseconds == 0) milliseconds = 1;
    Sleep(milliseconds);
  }
#else
  {
    struct timespec request;
    request.tv_sec = (time_t)(duration_ns / NYBLER_NS_PER_SECOND);
    request.tv_nsec = (long)(duration_ns % NYBLER_NS_PER_SECOND);
    nanosleep(&request, NULL);
  }
#endif
}

static NyblerResult nybler_surface_create_window(
  const NyblerSurfaceDescriptor *descriptor,
  NyblerBackend backend,
  NyblerGlfwWindow **out_window
) {
  *out_window = NULL;
  if (backend == NYBLER_BACKEND_SOFTWARE ||
      backend == NYBLER_BACKEND_NULL) {
    return NYBLER_OK;
  }
  if (!nybler_backend_glfw_available()) {
    return NYBLER_ERROR_BACKEND_UNAVAILABLE;
  }
  return nybler_glfw_create(
    descriptor->width,
    descriptor->height,
    descriptor->title ? descriptor->title : "NybleR",
    nybler_surface_glfw_api(backend),
    out_window
  );
}

static void nybler_surface_reset_backend(NyblerDevice *device) {
  nybler_backend_destroy_device(device);
  device->backend = device->adapter && device->adapter->instance
    ? device->adapter->instance->backend
    : NYBLER_BACKEND_AUTO;
}

static int nybler_surface_valid_present_mode(NyblerPresentMode mode) {
  return mode == NYBLER_PRESENT_MODE_FIFO ||
         mode == NYBLER_PRESENT_MODE_FIFO_RELAXED ||
         mode == NYBLER_PRESENT_MODE_IMMEDIATE ||
         mode == NYBLER_PRESENT_MODE_MAILBOX;
}

static NyblerResult nybler_device_create_surface_internal(
  NyblerDevice *device,
  const NyblerSurfaceDescriptor *descriptor,
  NyblerPresentMode requested_mode,
  NyblerSurface **out_surface
) {
  NyblerSurface *surface;
  NyblerBackend requested;
  NyblerBackend selected;
  NyblerBackend tried_fallback = NYBLER_BACKEND_AUTO;
  NyblerResult result;
  int allow_fallback;

  *out_surface = NULL;
  if (descriptor->width == 0 || descriptor->height == 0) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  if (device->surface) return NYBLER_ERROR_UNSUPPORTED;
  if (device->backend_context) return NYBLER_ERROR_UNSUPPORTED;
  if (device->adapter && device->adapter->instance &&
      device->adapter->instance->headless) {
    return NYBLER_ERROR_UNSUPPORTED;
  }

  requested = device->backend;
  selected = nybler_surface_explicit_backend(requested)
    ? requested
    : nybler_surface_select_backend(device);
  allow_fallback = !nybler_surface_explicit_backend(requested);

  surface = (NyblerSurface *)calloc(1, sizeof(*surface));
  if (!surface) return NYBLER_ERROR_OUT_OF_MEMORY;
  surface->device = device;
  surface->width = descriptor->width;
  surface->height = descriptor->height;
  surface->content_width = descriptor->width;
  surface->content_height = descriptor->height;
  surface->requested_present_mode = requested_mode;
  surface->present_mode = NYBLER_PRESENT_MODE_FIFO;

again:
  device->backend = selected;
  result = nybler_surface_create_window(descriptor, selected, &surface->window);
  if (result != NYBLER_OK) goto fail;
  nybler_glfw_set_owner(surface->window, surface);
  result = nybler_backend_init_windowed(device, surface);
  if (result != NYBLER_OK) {
    nybler_glfw_destroy(surface->window);
    surface->window = NULL;
    nybler_surface_reset_backend(device);
    goto fallback;
  }
  surface->backend = device->backend;
  surface->supported_present_modes =
    nybler_backend_surface_supported_present_modes(surface);
  surface->present_mode = nybler_backend_surface_get_present_mode(surface);
  if (!(surface->supported_present_modes & (uint32_t)requested_mode)) {
    result = NYBLER_ERROR_UNSUPPORTED;
    goto fail;
  }
  result = nybler_backend_surface_current_texture(surface, &surface->current_texture);
  if (result != NYBLER_OK) goto fail;

  device->surface = surface;
  *out_surface = surface;
  return NYBLER_OK;

fallback:
  if (!allow_fallback || tried_fallback != NYBLER_BACKEND_AUTO) goto fail;
  tried_fallback = NYBLER_BACKEND_SOFTWARE;
  if (selected == NYBLER_BACKEND_SOFTWARE) goto fail;
  selected = NYBLER_BACKEND_SOFTWARE;
  goto again;

fail:
  if (surface->current_texture) {
    nybler_texture_release(surface->current_texture);
    surface->current_texture = NULL;
  }
  nybler_glfw_destroy(surface->window);
  nybler_surface_reset_backend(device);
  free(surface);
  return result;
}

NyblerResult nybler_device_create_surface(
  NyblerDevice *device,
  const NyblerSurfaceDescriptor *descriptor,
  NyblerSurface **out_surface
) {
  if (!device || !descriptor || !out_surface) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  return nybler_device_create_surface_internal(
    device, descriptor, NYBLER_PRESENT_MODE_FIFO, out_surface);
}

NyblerResult nybler_device_create_surface_ex(
  NyblerDevice *device,
  const NyblerSurfaceDescriptorEx *descriptor,
  NyblerSurface **out_surface
) {
  if (!device || !descriptor || !out_surface) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  *out_surface = NULL;
  if (descriptor->version != 1 || descriptor->flags != 0 ||
      !nybler_surface_valid_present_mode(descriptor->present_mode)) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  return nybler_device_create_surface_internal(
    device, &descriptor->base, descriptor->present_mode, out_surface);
}

NyblerBackend nybler_surface_backend(const NyblerSurface *surface) {
  return surface ? surface->backend : NYBLER_BACKEND_AUTO;
}

NyblerTexture *nybler_surface_current_texture(NyblerSurface *surface) {
  return surface ? surface->current_texture : NULL;
}

NyblerResult nybler_surface_present(NyblerSurface *surface) {
  if (!surface) return NYBLER_ERROR_INVALID_ARGUMENT;
  return nybler_backend_surface_present(surface);
}

NyblerResult nybler_surface_set_present_mode(
  NyblerSurface *surface,
  NyblerPresentMode mode
) {
  NyblerPresentMode old_requested;
  NyblerPresentMode old_effective;
  NyblerResult result;

  if (!surface || !nybler_surface_valid_present_mode(mode)) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  if (!(surface->supported_present_modes & (uint32_t)mode)) {
    return NYBLER_ERROR_UNSUPPORTED;
  }
  if (mode == surface->present_mode &&
      mode == surface->requested_present_mode &&
      surface->current_texture) {
    return NYBLER_OK;
  }

  old_requested = surface->requested_present_mode;
  old_effective = surface->present_mode;
  if (surface->current_texture) {
    nybler_texture_release(surface->current_texture);
    surface->current_texture = NULL;
  }
  surface->requested_present_mode = mode;
  result = nybler_backend_surface_set_present_mode(surface, mode);
  if (result == NYBLER_OK) {
    surface->supported_present_modes =
      nybler_backend_surface_supported_present_modes(surface);
    surface->present_mode = nybler_backend_surface_get_present_mode(surface);
    result = nybler_backend_surface_current_texture(
      surface, &surface->current_texture);
  }
  if (result != NYBLER_OK) {
    surface->requested_present_mode = old_requested;
    if (nybler_backend_surface_set_present_mode(
          surface, old_requested) == NYBLER_OK) {
      surface->supported_present_modes =
        nybler_backend_surface_supported_present_modes(surface);
      surface->present_mode = nybler_backend_surface_get_present_mode(surface);
      (void)nybler_backend_surface_current_texture(
        surface, &surface->current_texture);
    } else {
      surface->present_mode = old_effective;
    }
  }
  return result;
}

NyblerPresentMode nybler_surface_get_present_mode(const NyblerSurface *surface) {
  return surface ? surface->present_mode : NYBLER_PRESENT_MODE_FIFO;
}

uint32_t nybler_surface_get_supported_present_modes(
  const NyblerSurface *surface
) {
  return surface ? surface->supported_present_modes
                 : (uint32_t)NYBLER_PRESENT_MODE_FIFO;
}

NyblerResult nybler_surface_add_dirty_rect(
  NyblerSurface *surface,
  const NyblerRect *rect
) {
  NyblerRect clamped;

  if (!surface || !rect || rect->width <= 0.0f || rect->height <= 0.0f) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  clamped = *rect;
  if (clamped.x < 0.0f) {
    clamped.width += clamped.x;
    clamped.x = 0.0f;
  }
  if (clamped.y < 0.0f) {
    clamped.height += clamped.y;
    clamped.y = 0.0f;
  }
  if (surface->content_width && clamped.x >= (float)surface->content_width) {
    return NYBLER_OK;
  }
  if (surface->content_height && clamped.y >= (float)surface->content_height) {
    return NYBLER_OK;
  }
  if (surface->content_width &&
      clamped.x + clamped.width > (float)surface->content_width) {
    clamped.width = (float)surface->content_width - clamped.x;
  }
  if (surface->content_height &&
      clamped.y + clamped.height > (float)surface->content_height) {
    clamped.height = (float)surface->content_height - clamped.y;
  }
  if (clamped.width <= 0.0f || clamped.height <= 0.0f) return NYBLER_OK;

  if (surface->dirty_rect_count == surface->dirty_rect_capacity) {
    size_t next = surface->dirty_rect_capacity
      ? surface->dirty_rect_capacity * 2 : 8;
    NyblerRect *grown = (NyblerRect *)realloc(
      surface->dirty_rects, next * sizeof(*grown));
    if (!grown) return NYBLER_ERROR_OUT_OF_MEMORY;
    surface->dirty_rects = grown;
    surface->dirty_rect_capacity = next;
  }
  surface->dirty_rects[surface->dirty_rect_count++] = clamped;
  return NYBLER_OK;
}

void nybler_surface_clear_dirty_rects(NyblerSurface *surface) {
  if (!surface) return;
  surface->dirty_rect_count = 0;
}

size_t nybler_surface_dirty_rect_count(const NyblerSurface *surface) {
  return surface ? surface->dirty_rect_count : 0;
}

NyblerResult nybler_surface_get_dirty_rect(
  const NyblerSurface *surface,
  size_t index,
  NyblerRect *out_rect
) {
  if (!surface || !out_rect || index >= surface->dirty_rect_count) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  *out_rect = surface->dirty_rects[index];
  return NYBLER_OK;
}

static void nybler_surface_clear_event_layout(NyblerSurface *surface) {
  if (!surface) return;
  if (surface->event_layout_owned && surface->event_layout) {
    nybler_layout_release(surface->event_layout);
  }
  surface->event_layout = NULL;
  surface->event_layout_owned = 0;
}

static NyblerLayout *nybler_surface_event_layout(NyblerSurface *surface) {
  NyblerViewport viewport;

  if (!surface || !surface->event_document) return NULL;
  if (surface->event_layout) return surface->event_layout;

  viewport.width = (float)surface->content_width;
  viewport.height = (float)surface->content_height;
  if (nybler_layout_compute(
        surface->event_document, &viewport, &surface->event_layout
      ) != NYBLER_OK) {
    surface->event_layout = NULL;
    return NULL;
  }
  surface->event_layout_owned = 1;
  return surface->event_layout;
}

static NyblerNode *nybler_surface_default_target(NyblerSurface *surface) {
  NyblerNode *node;

  if (!surface || !surface->event_document) return NULL;
  node = nybler_document_body(surface->event_document);
  if (node) return node;
  return nybler_document_document_element(surface->event_document);
}

static NyblerNode *nybler_surface_hit_test(
  NyblerSurface *surface,
  double x,
  double y
) {
  NyblerDisplayList *list = NULL;
  NyblerNode *target = NULL;
  size_t i;
  size_t length;
  NyblerLayout *layout;

  if (!surface || !surface->event_document) return NULL;
  layout = nybler_surface_event_layout(surface);
  if (layout && nybler_layout_display_list(layout, &list) == NYBLER_OK) {
    length = nybler_display_list_length(list);
    for (i = length; i > 0; i--) {
      const NyblerDisplayItem *item = nybler_display_list_item(list, i - 1);
      if (!item || !item->node) continue;
      if (x >= item->rect.x &&
          y >= item->rect.y &&
          x < item->rect.x + item->rect.width &&
          y < item->rect.y + item->rect.height) {
        target = item->node;
        break;
      }
    }
    nybler_display_list_release(list);
  }
  return target ? target : nybler_surface_default_target(surface);
}

static double nybler_surface_event_timestamp(
  NyblerSurface *surface,
  uint64_t timestamp_ns
) {
  if (!surface->loop_start_ns || timestamp_ns < surface->loop_start_ns) {
    return 0.0;
  }
  return (double)(timestamp_ns - surface->loop_start_ns) /
    (double)NYBLER_NS_PER_SECOND;
}

static int nybler_surface_is_pointer_event(NyblerEventType type) {
  return type == NYBLER_EVENT_POINTER_DOWN ||
    type == NYBLER_EVENT_POINTER_UP ||
    type == NYBLER_EVENT_POINTER_MOVE ||
    type == NYBLER_EVENT_POINTER_ENTER ||
    type == NYBLER_EVENT_POINTER_LEAVE ||
    type == NYBLER_EVENT_SCROLL;
}

static void nybler_surface_emit_event(
  void *userdata,
  const NyblerGlfwEvent *source
) {
  NyblerSurface *surface = (NyblerSurface *)userdata;
  NyblerEvent event;
  int has_position;

  if (!surface || !source || !surface->event_callback) return;

  memset(&event, 0, sizeof(event));
  event.type = source->type;
  event.timestamp = nybler_surface_event_timestamp(surface, source->timestamp_ns);
  event.modifiers = source->modifiers;
  event.action = source->action;
  event.key = source->key;
  event.scancode = source->scancode;
  event.char_code = source->char_code;
  event.button = source->button;
  event.delta_x = source->delta_x;
  event.delta_y = source->delta_y;
  event.width = source->width ? source->width : surface->content_width;
  event.height = source->height ? source->height : surface->content_height;

  has_position = source->type == NYBLER_EVENT_POINTER_MOVE ||
    source->type == NYBLER_EVENT_SCROLL;
  if (has_position) {
    surface->pointer_x = source->x;
    surface->pointer_y = source->y;
  }
  event.x = source->type == NYBLER_EVENT_POINTER_MOVE ?
    source->x : surface->pointer_x;
  event.y = source->type == NYBLER_EVENT_POINTER_MOVE ?
    source->y : surface->pointer_y;

  event.target = nybler_surface_is_pointer_event(event.type)
    ? nybler_surface_hit_test(surface, event.x, event.y)
    : nybler_surface_default_target(surface);

  surface->event_callback(surface, &event, surface->event_userdata);

  if (event.type == NYBLER_EVENT_CLOSE && event.handled) {
    surface->close_requested = 0;
    if (surface->window) nybler_glfw_set_should_close(surface->window, 0);
  }
}

void nybler_surface_poll_events(NyblerSurface *surface) {
  uint32_t width = 0;
  uint32_t height = 0;
  uint32_t content_width = 0;
  uint32_t content_height = 0;
  NyblerResult result;

  if (!surface) return;
  if (surface->window) {
    nybler_glfw_poll_events(surface->window);
    nybler_glfw_get_size(surface->window, &width, &height);
    if (width && height && (width != surface->width || height != surface->height)) {
      result = nybler_backend_surface_resize(surface, width, height);
      if (result == NYBLER_OK) {
        surface->width = width;
        surface->height = height;
        nybler_surface_clear_dirty_rects(surface);
        if (surface->current_texture) {
          nybler_texture_release(surface->current_texture);
          surface->current_texture = NULL;
        }
        nybler_backend_surface_current_texture(
          surface, &surface->current_texture);
      }
    }

    nybler_glfw_get_content_size(
      surface->window, &content_width, &content_height);
    if (content_width && content_height &&
        (content_width != surface->content_width ||
         content_height != surface->content_height)) {
      surface->content_width = content_width;
      surface->content_height = content_height;
      nybler_surface_clear_dirty_rects(surface);
      nybler_surface_clear_event_layout(surface);
      if (surface->event_callback) {
        NyblerGlfwEvent event;
        memset(&event, 0, sizeof(event));
        event.type = NYBLER_EVENT_RESIZE;
        event.timestamp_ns = nybler_internal_monotonic_ns();
        event.button = NYBLER_MOUSE_BUTTON_NONE;
        event.width = content_width;
        event.height = content_height;
        nybler_surface_emit_event(surface, &event);
      }
    }

    nybler_glfw_drain_events(
      surface->window, nybler_surface_emit_event, surface);
  }
}

int nybler_surface_should_close(NyblerSurface *surface) {
  if (!surface) return 0;
  if (surface->close_requested) return 1;
  if (surface->window) return nybler_glfw_should_close(surface->window);
  return 0;
}

NyblerResult nybler_surface_get_size(
  NyblerSurface *surface,
  uint32_t *width,
  uint32_t *height
) {
  if (!surface || !width || !height) return NYBLER_ERROR_INVALID_ARGUMENT;
  *width = surface->width;
  *height = surface->height;
  return NYBLER_OK;
}

void nybler_surface_set_event_callback(
  NyblerSurface *surface,
  NyblerEventCallback callback,
  void *userdata
) {
  if (!surface) return;
  surface->event_callback = callback;
  surface->event_userdata = userdata;
}

void nybler_surface_bind_event_document(
  NyblerSurface *surface,
  NyblerDocument *document,
  NyblerLayout *layout
) {
  if (!surface) return;
  nybler_surface_clear_event_layout(surface);
  surface->event_document = document;
  surface->event_layout = document ? layout : NULL;
  surface->event_layout_owned = 0;
}

void nybler_surface_set_should_close(NyblerSurface *surface, int value) {
  if (!surface) return;
  surface->close_requested = value != 0;
  if (surface->window) {
    nybler_glfw_set_should_close(surface->window, surface->close_requested);
  }
}

NyblerResult nybler_surface_run_loop(
  NyblerSurface *surface,
  const NyblerFrameLoopOptions *options,
  NyblerFrameCallback callback,
  void *userdata
) {
  NyblerFrameLoopOptions defaults;
  const NyblerFrameLoopOptions *selected;
  NyblerFrameInfo frame;
  uint64_t start_ns;
  uint64_t previous_ns;
  uint64_t next_ns;
  uint64_t interval_ns = 0;
  uint64_t frame_index = 0;
  uint32_t flags;
  NyblerResult result;

  if (!surface || !callback) return NYBLER_ERROR_INVALID_ARGUMENT;
  if (options && options->version != 1) return NYBLER_ERROR_INVALID_ARGUMENT;
  if (options && options->target_fps > 1000000000u) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }

  defaults.version = 1;
  defaults.target_fps = 0;
  defaults.flags = NYBLER_FRAME_LOOP_FLAG_POLL_EVENTS |
    NYBLER_FRAME_LOOP_FLAG_PRESENT;
  selected = options ? options : &defaults;
  flags = selected->flags;
  if (selected->target_fps) {
    interval_ns = NYBLER_NS_PER_SECOND / selected->target_fps;
  }

  start_ns = nybler_internal_monotonic_ns();
  previous_ns = start_ns;
  next_ns = start_ns;
  surface->loop_start_ns = start_ns;

  for (;;) {
    uint64_t now_ns = nybler_internal_monotonic_ns();

    if (interval_ns) {
      if (now_ns < next_ns) {
        nybler_internal_sleep_ns(next_ns - now_ns);
        now_ns = nybler_internal_monotonic_ns();
      }
    }

    if (flags & NYBLER_FRAME_LOOP_FLAG_POLL_EVENTS) {
      nybler_surface_poll_events(surface);
      now_ns = nybler_internal_monotonic_ns();
    }

    memset(&frame, 0, sizeof(frame));
    frame.frame_index = frame_index;
    frame.time_ns = now_ns;
    frame.elapsed_seconds =
      (double)(now_ns - start_ns) / (double)NYBLER_NS_PER_SECOND;
    frame.delta_seconds =
      (double)(now_ns - previous_ns) / (double)NYBLER_NS_PER_SECOND;
    frame.width = surface->width;
    frame.height = surface->height;
    frame.should_close = nybler_surface_should_close(surface);

    if (callback(surface, &frame, userdata) != NYBLER_FRAME_CONTINUE) break;

    if (flags & NYBLER_FRAME_LOOP_FLAG_PRESENT) {
      result = nybler_surface_present(surface);
      if (result != NYBLER_OK) {
        surface->loop_start_ns = 0;
        return result;
      }
    }
    if (nybler_surface_should_close(surface)) break;

    previous_ns = now_ns;
    frame_index++;
    if (interval_ns) {
      next_ns += interval_ns;
      if (next_ns <= now_ns) next_ns = now_ns + interval_ns;
    }
  }

  surface->loop_start_ns = 0;
  return NYBLER_OK;
}

void nybler_surface_release(NyblerSurface *surface) {
  if (!surface) return;

  if (surface->device && surface->device->surface == surface) {
    surface->device->surface = NULL;
  }
  if (surface->current_texture) {
    nybler_texture_release(surface->current_texture);
    surface->current_texture = NULL;
  }
  nybler_surface_clear_event_layout(surface);
  free(surface->dirty_rects);
  surface->dirty_rects = NULL;
  surface->dirty_rect_count = 0;
  surface->dirty_rect_capacity = 0;
  surface->event_document = NULL;
  surface->event_callback = NULL;
  surface->event_userdata = NULL;
  nybler_glfw_destroy(surface->window);
  surface->window = NULL;
  surface->backend_context = NULL;
  free(surface);
}
