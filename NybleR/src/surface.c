#include "backend_dispatch.h"
#include "glfw_window.h"
#include "internal.h"

#include <stdlib.h>
#include <string.h>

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

NyblerResult nybler_device_create_surface(
  NyblerDevice *device,
  const NyblerSurfaceDescriptor *descriptor,
  NyblerSurface **out_surface
) {
  NyblerSurface *surface;
  NyblerBackend requested;
  NyblerBackend selected;
  NyblerBackend tried_fallback = NYBLER_BACKEND_AUTO;
  NyblerResult result;
  int allow_fallback;

  if (!device || !descriptor || !out_surface) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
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

again:
  device->backend = selected;
  result = nybler_surface_create_window(descriptor, selected, &surface->window);
  if (result != NYBLER_OK) goto fail;
  result = nybler_backend_init_windowed(device, surface);
  if (result != NYBLER_OK) {
    nybler_glfw_destroy(surface->window);
    surface->window = NULL;
    nybler_surface_reset_backend(device);
    goto fallback;
  }
  surface->backend = device->backend;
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

void nybler_surface_poll_events(NyblerSurface *surface) {
  uint32_t width = 0;
  uint32_t height = 0;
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
        if (surface->current_texture) {
          nybler_texture_release(surface->current_texture);
          surface->current_texture = NULL;
        }
        nybler_backend_surface_current_texture(
          surface, &surface->current_texture);
      }
    }
  }
}

int nybler_surface_should_close(NyblerSurface *surface) {
  if (!surface || !surface->window) return 0;
  return nybler_glfw_should_close(surface->window);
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

void nybler_surface_release(NyblerSurface *surface) {
  if (!surface) return;

  if (surface->device && surface->device->surface == surface) {
    surface->device->surface = NULL;
  }
  if (surface->current_texture) {
    nybler_texture_release(surface->current_texture);
    surface->current_texture = NULL;
  }
  nybler_glfw_destroy(surface->window);
  surface->window = NULL;
  surface->backend_context = NULL;
  free(surface);
}
