#ifndef NYBLER_GLFW_WINDOW_H_
#define NYBLER_GLFW_WINDOW_H_
#include "internal.h"

enum { NYBLER_GLFW_API_NONE = 0, NYBLER_GLFW_API_EGL = 1 };
enum { NYBLER_GLFW_NATIVE_UNKNOWN = 0, NYBLER_GLFW_NATIVE_WIN32 = 1, NYBLER_GLFW_NATIVE_X11 = 2, NYBLER_GLFW_NATIVE_COCOA = 3 };

#ifdef __cplusplus
extern "C" {
#endif

NyblerResult nybler_glfw_create(uint32_t width, uint32_t height, const char *title, int api, NyblerGlfwWindow **out_window);
void nybler_glfw_destroy(NyblerGlfwWindow *window);
void nybler_glfw_set_owner(NyblerGlfwWindow *window, void *owner);
void nybler_glfw_poll_events(NyblerGlfwWindow *window);
int nybler_glfw_should_close(NyblerGlfwWindow *window);
void nybler_glfw_set_should_close(NyblerGlfwWindow *window, int value);
void nybler_glfw_get_size(NyblerGlfwWindow *window, uint32_t *width, uint32_t *height);
void nybler_glfw_get_content_size(NyblerGlfwWindow *window, uint32_t *width, uint32_t *height);
void nybler_glfw_drain_events(
  NyblerGlfwWindow *window,
  void (*emit)(void *userdata, const NyblerGlfwEvent *event),
  void *userdata
);
void *nybler_glfw_native_window(NyblerGlfwWindow *window, int *kind);
NyblerResult nybler_glfw_get_egl(NyblerGlfwWindow *window, void **display, void **config, void **surface);
NyblerResult nybler_glfw_create_vulkan_surface(NyblerGlfwWindow *window, void *instance, uint64_t *out_surface);
int nybler_glfw_available(void);

#ifdef __cplusplus
}
#endif
#endif
