#include "glfw_window.h"
#include "backend_loader.h"

#include <limits.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* Private GLFW 3.5 constants. GLFW headers are deliberately not included so
 * the public ABI never depends on the submodule's include path. */
enum {
  NYBLER_GLFW_CLIENT_API = 0x00022001,
  NYBLER_GLFW_CONTEXT_CREATION_API = 0x0002200B,
  NYBLER_GLFW_VISIBLE = 0x00020004,
  NYBLER_GLFW_RESIZABLE = 0x00020003,
  NYBLER_GLFW_NO_API = 0,
  NYBLER_GLFW_OPENGL_API = 0x00030001,
  NYBLER_GLFW_NATIVE_CONTEXT_API = 0x00036001,
  NYBLER_GLFW_EGL_CONTEXT_API = 0x00036002,
  NYBLER_GLFW_TRUE = 1,
  NYBLER_GLFW_FALSE = 0
};

#if defined(_WIN32)
#define NYBLER_GLFW_NATIVE_SYMBOL "glfwGetWin32Window"
#define NYBLER_GLFW_NATIVE_KIND NYBLER_GLFW_NATIVE_WIN32
typedef void *(*NyblerGlfwNativeWindowFn)(void *window);
#elif defined(__APPLE__)
#define NYBLER_GLFW_NATIVE_SYMBOL "glfwGetCocoaWindow"
#define NYBLER_GLFW_NATIVE_KIND NYBLER_GLFW_NATIVE_COCOA
typedef void *(*NyblerGlfwNativeWindowFn)(void *window);
#else
#define NYBLER_GLFW_NATIVE_SYMBOL "glfwGetX11Window"
#define NYBLER_GLFW_NATIVE_KIND NYBLER_GLFW_NATIVE_X11
typedef unsigned long (*NyblerGlfwNativeWindowFn)(void *window);
#endif

typedef int (*NyblerGlfwInitFn)(void);
typedef void (*NyblerGlfwTerminateFn)(void);
typedef void (*NyblerGlfwWindowHintFn)(int hint, int value);
typedef void *(*NyblerGlfwCreateWindowFn)(
  int width,
  int height,
  const char *title,
  void *monitor,
  void *share
);
typedef void (*NyblerGlfwDestroyWindowFn)(void *window);
typedef void (*NyblerGlfwPollEventsFn)(void);
typedef int (*NyblerGlfwWindowShouldCloseFn)(void *window);
typedef void (*NyblerGlfwGetWindowSizeFn)(
  void *window,
  int *width,
  int *height
);
typedef void (*NyblerGlfwGetFramebufferSizeFn)(
  void *window,
  int *width,
  int *height
);
typedef void (*NyblerGlfwErrorCallbackFn)(int code, const char *description);
typedef NyblerGlfwErrorCallbackFn (*NyblerGlfwSetErrorCallbackFn)(
  NyblerGlfwErrorCallbackFn callback
);
typedef void *(*NyblerGlfwGetEGLDisplayFn)(void);
typedef void *(*NyblerGlfwGetEGLSurfaceFn)(void *window);
typedef int (*NyblerGlfwGetEGLConfigFn)(void *window, void **config);
typedef int (*NyblerGlfwCreateWindowSurfaceFn)(
  void *instance,
  void *window,
  const void *allocator,
  uint64_t *surface
);

struct NyblerGlfwWindow {
  void *window;
  int api;
};

typedef struct NyblerGlfwState {
  void *library;
  int resolved;
  int failed;
  int initialized;
  unsigned int window_count;

  NyblerGlfwInitFn init;
  NyblerGlfwTerminateFn terminate;
  NyblerGlfwWindowHintFn window_hint;
  NyblerGlfwCreateWindowFn create_window;
  NyblerGlfwDestroyWindowFn destroy_window;
  NyblerGlfwPollEventsFn poll_events;
  NyblerGlfwWindowShouldCloseFn window_should_close;
  NyblerGlfwGetWindowSizeFn get_window_size;
  NyblerGlfwGetFramebufferSizeFn get_framebuffer_size;
  NyblerGlfwNativeWindowFn get_native_window;
  NyblerGlfwSetErrorCallbackFn set_error_callback;

  NyblerGlfwGetEGLDisplayFn get_egl_display;
  NyblerGlfwGetEGLSurfaceFn get_egl_surface;
  NyblerGlfwGetEGLConfigFn get_egl_config;
  NyblerGlfwCreateWindowSurfaceFn create_window_surface;
} NyblerGlfwState;

static NyblerGlfwState g_glfw;

static void nybler_glfw_no_error(int code, const char *description) {
  (void)code;
  (void)description;
}

static int nybler_glfw_ensure_library(void) {
  static const char *const names[] = {
#if defined(_WIN32)
    "glfw3.dll",
#elif defined(__APPLE__)
    "libglfw.dylib", "libglfw.3.dylib",
#else
    "libglfw.so.3", "libglfw.so",
#endif
    NULL
  };
  NyblerGlfwState candidate;
  void *library;

  if (g_glfw.resolved) return 1;
  if (g_glfw.failed) return 0;

  library = nybler_load_library(names);
  if (!library) {
    g_glfw.failed = 1;
    return 0;
  }

  memset(&candidate, 0, sizeof(candidate));
  candidate.library = library;
  candidate.init = (NyblerGlfwInitFn)nybler_load_symbol(library, "glfwInit");
  candidate.terminate =
    (NyblerGlfwTerminateFn)nybler_load_symbol(library, "glfwTerminate");
  candidate.window_hint =
    (NyblerGlfwWindowHintFn)nybler_load_symbol(library, "glfwWindowHint");
  candidate.create_window =
    (NyblerGlfwCreateWindowFn)nybler_load_symbol(library, "glfwCreateWindow");
  candidate.destroy_window =
    (NyblerGlfwDestroyWindowFn)nybler_load_symbol(library, "glfwDestroyWindow");
  candidate.poll_events =
    (NyblerGlfwPollEventsFn)nybler_load_symbol(library, "glfwPollEvents");
  candidate.window_should_close = (NyblerGlfwWindowShouldCloseFn)
    nybler_load_symbol(library, "glfwWindowShouldClose");
  candidate.get_window_size = (NyblerGlfwGetWindowSizeFn)
    nybler_load_symbol(library, "glfwGetWindowSize");
  candidate.get_framebuffer_size = (NyblerGlfwGetFramebufferSizeFn)
    nybler_load_symbol(library, "glfwGetFramebufferSize");
  candidate.get_native_window = (NyblerGlfwNativeWindowFn)
    nybler_load_symbol(library, NYBLER_GLFW_NATIVE_SYMBOL);
  candidate.set_error_callback = (NyblerGlfwSetErrorCallbackFn)
    nybler_load_symbol(library, "glfwSetErrorCallback");

  candidate.get_egl_display = (NyblerGlfwGetEGLDisplayFn)
    nybler_load_symbol(library, "glfwGetEGLDisplay");
  candidate.get_egl_surface = (NyblerGlfwGetEGLSurfaceFn)
    nybler_load_symbol(library, "glfwGetEGLSurface");
  candidate.get_egl_config = (NyblerGlfwGetEGLConfigFn)
    nybler_load_symbol(library, "glfwGetEGLConfig");
  candidate.create_window_surface = (NyblerGlfwCreateWindowSurfaceFn)
    nybler_load_symbol(library, "glfwCreateWindowSurface");

  if (!candidate.init || !candidate.terminate || !candidate.window_hint ||
      !candidate.create_window || !candidate.destroy_window ||
      !candidate.poll_events || !candidate.window_should_close ||
      !candidate.get_window_size || !candidate.get_framebuffer_size ||
      !candidate.get_native_window) {
    /* Keep the handle loaded for the lifetime of the process on failure. */
    g_glfw.library = library;
    g_glfw.failed = 1;
    return 0;
  }

  g_glfw = candidate;
  g_glfw.resolved = 1;
  if (g_glfw.set_error_callback) {
    g_glfw.set_error_callback(nybler_glfw_no_error);
  }
  return 1;
}

static void nybler_glfw_release_library(void) {
  nybler_unload_library(g_glfw.library);
  memset(&g_glfw, 0, sizeof(g_glfw));
}

NyblerResult nybler_glfw_create(
  uint32_t width,
  uint32_t height,
  const char *title,
  int api,
  NyblerGlfwWindow **out_window
) {
  NyblerGlfwWindow *window;
  void *native_window;

  if (!out_window) return NYBLER_ERROR_INVALID_ARGUMENT;
  *out_window = NULL;

  if (!nybler_glfw_ensure_library()) {
    return NYBLER_ERROR_BACKEND_UNAVAILABLE;
  }
  if (api != NYBLER_GLFW_API_NONE && api != NYBLER_GLFW_API_EGL) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  if (width == 0 || height == 0 ||
      width > (uint32_t)INT_MAX || height > (uint32_t)INT_MAX) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  if (api == NYBLER_GLFW_API_EGL &&
      (!g_glfw.get_egl_display || !g_glfw.get_egl_surface)) {
    return NYBLER_ERROR_BACKEND_UNAVAILABLE;
  }

  if (!g_glfw.initialized) {
    g_glfw.window_hint(
      NYBLER_GLFW_CLIENT_API,
      api == NYBLER_GLFW_API_EGL
        ? NYBLER_GLFW_OPENGL_API
        : NYBLER_GLFW_NO_API);
    if (api == NYBLER_GLFW_API_EGL) {
      g_glfw.window_hint(
        NYBLER_GLFW_CONTEXT_CREATION_API, NYBLER_GLFW_EGL_CONTEXT_API);
    }
    g_glfw.window_hint(NYBLER_GLFW_VISIBLE, NYBLER_GLFW_TRUE);
    g_glfw.window_hint(NYBLER_GLFW_RESIZABLE, NYBLER_GLFW_TRUE);
    if (!g_glfw.init()) return NYBLER_ERROR_BACKEND_UNAVAILABLE;
    g_glfw.initialized = 1;
  }

  window = (NyblerGlfwWindow *)calloc(1, sizeof(*window));
  if (!window) return NYBLER_ERROR_OUT_OF_MEMORY;

  native_window = g_glfw.create_window(
    (int)width, (int)height, title ? title : "", NULL, NULL);
  if (!native_window) {
    free(window);
    return NYBLER_ERROR_BACKEND_UNAVAILABLE;
  }

  window->window = native_window;
  window->api = api;
  ++g_glfw.window_count;
  *out_window = window;
  return NYBLER_OK;
}

void nybler_glfw_destroy(NyblerGlfwWindow *window) {
  if (!window) return;

  if (g_glfw.initialized && g_glfw.destroy_window && window->window) {
    g_glfw.destroy_window(window->window);
  }
  free(window);

  if (g_glfw.window_count > 0) --g_glfw.window_count;
  if (g_glfw.window_count == 0 && g_glfw.initialized) {
    if (g_glfw.terminate) g_glfw.terminate();
    g_glfw.initialized = 0;
    nybler_glfw_release_library();
  }
}

void nybler_glfw_poll_events(NyblerGlfwWindow *window) {
  if (!window || !g_glfw.initialized || !g_glfw.poll_events) return;
  g_glfw.poll_events();
}

int nybler_glfw_should_close(NyblerGlfwWindow *window) {
  if (!window || !g_glfw.initialized || !g_glfw.window_should_close) return 1;
  return g_glfw.window_should_close(window->window) != 0;
}

void nybler_glfw_get_size(
  NyblerGlfwWindow *window,
  uint32_t *width,
  uint32_t *height
) {
  int framebuffer_width = 0;
  int framebuffer_height = 0;
  int window_width = 0;
  int window_height = 0;

  if (width) *width = 0;
  if (height) *height = 0;
  if (!window || !g_glfw.initialized) return;
  if (!width && !height) return;
  if (!g_glfw.get_framebuffer_size || !g_glfw.get_window_size) return;

  g_glfw.get_framebuffer_size(
    window->window, &framebuffer_width, &framebuffer_height);
  g_glfw.get_window_size(window->window, &window_width, &window_height);

  if (framebuffer_width > 0 && framebuffer_height > 0) {
    if (width) *width = (uint32_t)framebuffer_width;
    if (height) *height = (uint32_t)framebuffer_height;
  } else if (window_width > 0 && window_height > 0) {
    if (width) *width = (uint32_t)window_width;
    if (height) *height = (uint32_t)window_height;
  }
}

void *nybler_glfw_native_window(NyblerGlfwWindow *window, int *kind) {
  if (kind) *kind = NYBLER_GLFW_NATIVE_UNKNOWN;
  if (!window || !g_glfw.initialized || !g_glfw.get_native_window) return NULL;

#if defined(_WIN32) || defined(__APPLE__)
  {
    void *native = g_glfw.get_native_window(window->window);
    if (native && kind) *kind = NYBLER_GLFW_NATIVE_KIND;
    return native;
  }
#else
  {
    unsigned long native = g_glfw.get_native_window(window->window);
    if (native && kind) *kind = NYBLER_GLFW_NATIVE_KIND;
    return (void *)(uintptr_t)native;
  }
#endif
}

NyblerResult nybler_glfw_get_egl(
  NyblerGlfwWindow *window,
  void **display,
  void **config,
  void **surface
) {
  void *egl_display;
  void *egl_surface;
  void *egl_config = NULL;

  if (!window || !display || !config || !surface) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  *display = NULL;
  *config = NULL;
  *surface = NULL;

  if (!g_glfw.initialized) return NYBLER_ERROR_BACKEND_UNAVAILABLE;
  if (window->api != NYBLER_GLFW_API_EGL) return NYBLER_ERROR_UNSUPPORTED;
  if (!g_glfw.get_egl_display || !g_glfw.get_egl_surface) {
    return NYBLER_ERROR_BACKEND_UNAVAILABLE;
  }
  /* GLFW 3.5 added glfwGetEGLConfig; older builds only expose the display
   * and surface accessors. */
  if (!g_glfw.get_egl_config) return NYBLER_ERROR_UNSUPPORTED;

  egl_display = g_glfw.get_egl_display();
  egl_surface = g_glfw.get_egl_surface(window->window);
  if (!g_glfw.get_egl_config(window->window, &egl_config)) {
    return NYBLER_ERROR_UNSUPPORTED;
  }
  if (!egl_display || !egl_surface || !egl_config) {
    return NYBLER_ERROR_BACKEND_UNAVAILABLE;
  }

  *display = egl_display;
  *config = egl_config;
  *surface = egl_surface;
  return NYBLER_OK;
}

NyblerResult nybler_glfw_create_vulkan_surface(
  NyblerGlfwWindow *window,
  void *instance,
  uint64_t *out_surface
) {
  int result;

  if (!window || !out_surface) return NYBLER_ERROR_INVALID_ARGUMENT;
  *out_surface = 0;
  if (!g_glfw.initialized || !g_glfw.create_window_surface) {
    return NYBLER_ERROR_BACKEND_UNAVAILABLE;
  }

  result = g_glfw.create_window_surface(
    instance, window->window, NULL, out_surface);
  if (result != 0 || *out_surface == 0) {
    return NYBLER_ERROR_BACKEND_UNAVAILABLE;
  }
  return NYBLER_OK;
}

int nybler_glfw_available(void) {
  return nybler_glfw_ensure_library() ? 1 : 0;
}
