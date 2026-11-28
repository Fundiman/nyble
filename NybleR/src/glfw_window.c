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
  NYBLER_GLFW_FALSE = 0,

  NYBLER_GLFW_RELEASE = 0,
  NYBLER_GLFW_PRESS = 1,
  NYBLER_GLFW_REPEAT = 2,

  NYBLER_GLFW_MOD_SHIFT = 0x0001,
  NYBLER_GLFW_MOD_CONTROL = 0x0002,
  NYBLER_GLFW_MOD_ALT = 0x0004,
  NYBLER_GLFW_MOD_SUPER = 0x0008,
  NYBLER_GLFW_MOD_CAPS_LOCK = 0x0010,
  NYBLER_GLFW_MOD_NUM_LOCK = 0x0020,

  NYBLER_GLFW_MOUSE_BUTTON_1 = 0,
  NYBLER_GLFW_MOUSE_BUTTON_2 = 1,
  NYBLER_GLFW_MOUSE_BUTTON_3 = 2,
  NYBLER_GLFW_MOUSE_BUTTON_4 = 3,
  NYBLER_GLFW_MOUSE_BUTTON_5 = 4,

  NYBLER_GLFW_KEY_UNKNOWN = -1,
  NYBLER_GLFW_KEY_SPACE = 32,
  NYBLER_GLFW_KEY_APOSTROPHE = 39,
  NYBLER_GLFW_KEY_COMMA = 44,
  NYBLER_GLFW_KEY_MINUS = 45,
  NYBLER_GLFW_KEY_PERIOD = 46,
  NYBLER_GLFW_KEY_SLASH = 47,
  NYBLER_GLFW_KEY_0 = 48,
  NYBLER_GLFW_KEY_9 = 57,
  NYBLER_GLFW_KEY_SEMICOLON = 59,
  NYBLER_GLFW_KEY_EQUAL = 61,
  NYBLER_GLFW_KEY_A = 65,
  NYBLER_GLFW_KEY_Z = 90,
  NYBLER_GLFW_KEY_LEFT_BRACKET = 91,
  NYBLER_GLFW_KEY_BACKSLASH = 92,
  NYBLER_GLFW_KEY_RIGHT_BRACKET = 93,
  NYBLER_GLFW_KEY_GRAVE_ACCENT = 96,
  NYBLER_GLFW_KEY_ESCAPE = 256,
  NYBLER_GLFW_KEY_ENTER = 257,
  NYBLER_GLFW_KEY_TAB = 258,
  NYBLER_GLFW_KEY_BACKSPACE = 259,
  NYBLER_GLFW_KEY_INSERT = 260,
  NYBLER_GLFW_KEY_DELETE = 261,
  NYBLER_GLFW_KEY_RIGHT = 262,
  NYBLER_GLFW_KEY_LEFT = 263,
  NYBLER_GLFW_KEY_DOWN = 264,
  NYBLER_GLFW_KEY_UP = 265,
  NYBLER_GLFW_KEY_PAGE_UP = 266,
  NYBLER_GLFW_KEY_PAGE_DOWN = 267,
  NYBLER_GLFW_KEY_HOME = 268,
  NYBLER_GLFW_KEY_END = 269,
  NYBLER_GLFW_KEY_CAPS_LOCK = 280,
  NYBLER_GLFW_KEY_SCROLL_LOCK = 281,
  NYBLER_GLFW_KEY_NUM_LOCK = 282,
  NYBLER_GLFW_KEY_PRINT_SCREEN = 283,
  NYBLER_GLFW_KEY_PAUSE = 284,
  NYBLER_GLFW_KEY_F1 = 290,
  NYBLER_GLFW_KEY_F24 = 313,
  NYBLER_GLFW_KEY_KP_0 = 320,
  NYBLER_GLFW_KEY_KP_9 = 329,
  NYBLER_GLFW_KEY_KP_DECIMAL = 330,
  NYBLER_GLFW_KEY_KP_DIVIDE = 331,
  NYBLER_GLFW_KEY_KP_MULTIPLY = 332,
  NYBLER_GLFW_KEY_KP_SUBTRACT = 333,
  NYBLER_GLFW_KEY_KP_ADD = 334,
  NYBLER_GLFW_KEY_KP_ENTER = 335,
  NYBLER_GLFW_KEY_KP_EQUAL = 336,
  NYBLER_GLFW_KEY_LEFT_SHIFT = 340,
  NYBLER_GLFW_KEY_LEFT_CONTROL = 341,
  NYBLER_GLFW_KEY_LEFT_ALT = 342,
  NYBLER_GLFW_KEY_LEFT_SUPER = 343,
  NYBLER_GLFW_KEY_RIGHT_SHIFT = 344,
  NYBLER_GLFW_KEY_RIGHT_CONTROL = 345,
  NYBLER_GLFW_KEY_RIGHT_ALT = 346,
  NYBLER_GLFW_KEY_RIGHT_SUPER = 347,
  NYBLER_GLFW_KEY_MENU = 348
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
typedef void (*NyblerGlfwWindowCallbackFn)(void *window);
typedef void (*NyblerGlfwWindowIntCallbackFn)(void *window, int value);
typedef void (*NyblerGlfwKeyCallbackFn)(
  void *window,
  int key,
  int scancode,
  int action,
  int modifiers
);
typedef void (*NyblerGlfwCharCallbackFn)(void *window, unsigned int codepoint);
typedef void (*NyblerGlfwMouseButtonCallbackFn)(
  void *window,
  int button,
  int action,
  int modifiers
);
typedef void (*NyblerGlfwCursorPosCallbackFn)(
  void *window,
  double x,
  double y
);
typedef void (*NyblerGlfwScrollCallbackFn)(
  void *window,
  double delta_x,
  double delta_y
);
typedef void *(*NyblerGlfwGetWindowUserPointerFn)(void *window);
typedef void (*NyblerGlfwSetWindowUserPointerFn)(void *window, void *pointer);
typedef void (*NyblerGlfwSetWindowShouldCloseFn)(void *window, int value);
typedef NyblerGlfwWindowCallbackFn (*NyblerGlfwSetWindowCloseCallbackFn)(
  void *window,
  NyblerGlfwWindowCallbackFn callback
);
typedef NyblerGlfwWindowIntCallbackFn (*NyblerGlfwSetWindowFocusCallbackFn)(
  void *window,
  NyblerGlfwWindowIntCallbackFn callback
);
typedef NyblerGlfwKeyCallbackFn (*NyblerGlfwSetKeyCallbackFn)(
  void *window,
  NyblerGlfwKeyCallbackFn callback
);
typedef NyblerGlfwCharCallbackFn (*NyblerGlfwSetCharCallbackFn)(
  void *window,
  NyblerGlfwCharCallbackFn callback
);
typedef NyblerGlfwMouseButtonCallbackFn (*NyblerGlfwSetMouseButtonCallbackFn)(
  void *window,
  NyblerGlfwMouseButtonCallbackFn callback
);
typedef NyblerGlfwCursorPosCallbackFn (*NyblerGlfwSetCursorPosCallbackFn)(
  void *window,
  NyblerGlfwCursorPosCallbackFn callback
);
typedef NyblerGlfwWindowIntCallbackFn (*NyblerGlfwSetCursorEnterCallbackFn)(
  void *window,
  NyblerGlfwWindowIntCallbackFn callback
);
typedef NyblerGlfwScrollCallbackFn (*NyblerGlfwSetScrollCallbackFn)(
  void *window,
  NyblerGlfwScrollCallbackFn callback
);

struct NyblerGlfwWindow {
  void *window;
  int api;
  void *owner;
  int close_requested;
  int focused;
  struct NyblerGlfwWindow *next;
  NyblerGlfwEvent *events;
  size_t event_count;
  size_t event_capacity;
  size_t event_head;
};

typedef struct NyblerGlfwState {
  void *library;
  int resolved;
  int failed;
  int initialized;
  unsigned int window_count;
  NyblerGlfwWindow *windows;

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
  NyblerGlfwGetWindowUserPointerFn get_window_user_pointer;
  NyblerGlfwSetWindowUserPointerFn set_window_user_pointer;
  NyblerGlfwSetWindowShouldCloseFn set_window_should_close;
  NyblerGlfwSetWindowCloseCallbackFn set_window_close_callback;
  NyblerGlfwSetWindowFocusCallbackFn set_window_focus_callback;
  NyblerGlfwSetKeyCallbackFn set_key_callback;
  NyblerGlfwSetCharCallbackFn set_char_callback;
  NyblerGlfwSetMouseButtonCallbackFn set_mouse_button_callback;
  NyblerGlfwSetCursorPosCallbackFn set_cursor_pos_callback;
  NyblerGlfwSetCursorEnterCallbackFn set_cursor_enter_callback;
  NyblerGlfwSetScrollCallbackFn set_scroll_callback;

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

static NyblerGlfwWindow *nybler_glfw_window_from_native(void *native) {
  NyblerGlfwWindow *window;

  if (!native) return NULL;
  if (g_glfw.get_window_user_pointer) {
    window = (NyblerGlfwWindow *)g_glfw.get_window_user_pointer(native);
    if (window) return window;
  }
  for (window = g_glfw.windows; window; window = window->next) {
    if (window->window == native) return window;
  }
  return NULL;
}

static NyblerGlfwEvent nybler_glfw_event(NyblerEventType type) {
  NyblerGlfwEvent event;
  memset(&event, 0, sizeof(event));
  event.type = type;
  event.timestamp_ns = nybler_internal_monotonic_ns();
  event.button = NYBLER_MOUSE_BUTTON_NONE;
  event.action = NYBLER_ACTION_UNKNOWN;
  return event;
}

static void nybler_glfw_queue_event(
  NyblerGlfwWindow *window,
  const NyblerGlfwEvent *event
) {
  size_t tail;
  NyblerGlfwEvent *events;
  size_t capacity;

  if (!window || !event) return;
  if (window->event_count == window->event_capacity) {
    if (window->event_head != 0) {
      size_t live = window->event_count - window->event_head;
      memmove(
        window->events,
        window->events + window->event_head,
        live * sizeof(*window->events)
      );
      window->event_head = 0;
      window->event_count = live;
    }
    if (window->event_count == window->event_capacity) {
      capacity = window->event_capacity ? window->event_capacity * 2 : 32;
      events = (NyblerGlfwEvent *)realloc(
        window->events, capacity * sizeof(*events));
      if (!events) return;
      window->events = events;
      window->event_capacity = capacity;
    }
  }

  tail = window->event_head + window->event_count;
  if (tail >= window->event_capacity) tail -= window->event_capacity;
  window->events[tail] = *event;
  window->event_count++;
}

static uint32_t nybler_glfw_map_modifiers(int modifiers) {
  uint32_t result = 0;
  if (modifiers & NYBLER_GLFW_MOD_SHIFT) result |= NYBLER_MODIFIER_SHIFT;
  if (modifiers & NYBLER_GLFW_MOD_CONTROL) result |= NYBLER_MODIFIER_CONTROL;
  if (modifiers & NYBLER_GLFW_MOD_ALT) result |= NYBLER_MODIFIER_ALT;
  if (modifiers & NYBLER_GLFW_MOD_SUPER) result |= NYBLER_MODIFIER_META;
  if (modifiers & NYBLER_GLFW_MOD_CAPS_LOCK) result |= NYBLER_MODIFIER_CAPS_LOCK;
  if (modifiers & NYBLER_GLFW_MOD_NUM_LOCK) result |= NYBLER_MODIFIER_NUM_LOCK;
  return result;
}

static NyblerAction nybler_glfw_map_action(int action) {
  if (action == NYBLER_GLFW_PRESS) return NYBLER_ACTION_PRESS;
  if (action == NYBLER_GLFW_RELEASE) return NYBLER_ACTION_RELEASE;
  if (action == NYBLER_GLFW_REPEAT) return NYBLER_ACTION_REPEAT;
  return NYBLER_ACTION_UNKNOWN;
}

static NyblerMouseButton nybler_glfw_map_button(int button) {
  switch (button) {
    case NYBLER_GLFW_MOUSE_BUTTON_1: return NYBLER_MOUSE_BUTTON_LEFT;
    case NYBLER_GLFW_MOUSE_BUTTON_2: return NYBLER_MOUSE_BUTTON_RIGHT;
    case NYBLER_GLFW_MOUSE_BUTTON_3: return NYBLER_MOUSE_BUTTON_MIDDLE;
    case NYBLER_GLFW_MOUSE_BUTTON_4: return NYBLER_MOUSE_BUTTON_X1;
    case NYBLER_GLFW_MOUSE_BUTTON_5: return NYBLER_MOUSE_BUTTON_X2;
    default: return NYBLER_MOUSE_BUTTON_NONE;
  }
}

static int32_t nybler_glfw_map_key(int key) {
  switch (key) {
    case NYBLER_GLFW_KEY_SPACE: return NYBLER_KEY_SPACE;
    case NYBLER_GLFW_KEY_APOSTROPHE: return NYBLER_KEY_APOSTROPHE;
    case NYBLER_GLFW_KEY_COMMA: return NYBLER_KEY_COMMA;
    case NYBLER_GLFW_KEY_MINUS: return NYBLER_KEY_MINUS;
    case NYBLER_GLFW_KEY_PERIOD: return NYBLER_KEY_PERIOD;
    case NYBLER_GLFW_KEY_SLASH: return NYBLER_KEY_SLASH;
    case NYBLER_GLFW_KEY_SEMICOLON: return NYBLER_KEY_SEMICOLON;
    case NYBLER_GLFW_KEY_EQUAL: return NYBLER_KEY_EQUAL;
    case NYBLER_GLFW_KEY_LEFT_BRACKET: return NYBLER_KEY_LEFT_BRACKET;
    case NYBLER_GLFW_KEY_BACKSLASH: return NYBLER_KEY_BACKSLASH;
    case NYBLER_GLFW_KEY_RIGHT_BRACKET: return NYBLER_KEY_RIGHT_BRACKET;
    case NYBLER_GLFW_KEY_GRAVE_ACCENT: return NYBLER_KEY_GRAVE_ACCENT;
    case NYBLER_GLFW_KEY_ESCAPE: return NYBLER_KEY_ESCAPE;
    case NYBLER_GLFW_KEY_ENTER: return NYBLER_KEY_ENTER;
    case NYBLER_GLFW_KEY_TAB: return NYBLER_KEY_TAB;
    case NYBLER_GLFW_KEY_BACKSPACE: return NYBLER_KEY_BACKSPACE;
    case NYBLER_GLFW_KEY_INSERT: return NYBLER_KEY_INSERT;
    case NYBLER_GLFW_KEY_DELETE: return NYBLER_KEY_DELETE;
    case NYBLER_GLFW_KEY_RIGHT: return NYBLER_KEY_RIGHT;
    case NYBLER_GLFW_KEY_LEFT: return NYBLER_KEY_LEFT;
    case NYBLER_GLFW_KEY_DOWN: return NYBLER_KEY_DOWN;
    case NYBLER_GLFW_KEY_UP: return NYBLER_KEY_UP;
    case NYBLER_GLFW_KEY_PAGE_UP: return NYBLER_KEY_PAGE_UP;
    case NYBLER_GLFW_KEY_PAGE_DOWN: return NYBLER_KEY_PAGE_DOWN;
    case NYBLER_GLFW_KEY_HOME: return NYBLER_KEY_HOME;
    case NYBLER_GLFW_KEY_END: return NYBLER_KEY_END;
    case NYBLER_GLFW_KEY_CAPS_LOCK: return NYBLER_KEY_CAPS_LOCK;
    case NYBLER_GLFW_KEY_SCROLL_LOCK: return NYBLER_KEY_SCROLL_LOCK;
    case NYBLER_GLFW_KEY_NUM_LOCK: return NYBLER_KEY_NUM_LOCK;
    case NYBLER_GLFW_KEY_PRINT_SCREEN: return NYBLER_KEY_UNKNOWN;
    case NYBLER_GLFW_KEY_PAUSE: return NYBLER_KEY_PAUSE;
    case NYBLER_GLFW_KEY_LEFT_SHIFT:
    case NYBLER_GLFW_KEY_RIGHT_SHIFT: return NYBLER_KEY_SHIFT;
    case NYBLER_GLFW_KEY_LEFT_CONTROL:
    case NYBLER_GLFW_KEY_RIGHT_CONTROL: return NYBLER_KEY_CONTROL;
    case NYBLER_GLFW_KEY_LEFT_ALT:
    case NYBLER_GLFW_KEY_RIGHT_ALT: return NYBLER_KEY_ALT;
    case NYBLER_GLFW_KEY_LEFT_SUPER:
    case NYBLER_GLFW_KEY_RIGHT_SUPER: return NYBLER_KEY_META;
    case NYBLER_GLFW_KEY_MENU: return NYBLER_KEY_CONTEXT_MENU;
    default: break;
  }

  if (key >= NYBLER_GLFW_KEY_0 && key <= NYBLER_GLFW_KEY_9) return key;
  if (key >= NYBLER_GLFW_KEY_A && key <= NYBLER_GLFW_KEY_Z) return key;
  if (key >= NYBLER_GLFW_KEY_F1 && key <= NYBLER_GLFW_KEY_F1 + 23) {
    return NYBLER_KEY_F1 + (key - NYBLER_GLFW_KEY_F1);
  }
  if (key >= NYBLER_GLFW_KEY_KP_0 && key <= NYBLER_GLFW_KEY_KP_9) {
    return NYBLER_KEY_NUMPAD_0 + (key - NYBLER_GLFW_KEY_KP_0);
  }
  switch (key) {
    case NYBLER_GLFW_KEY_KP_DECIMAL: return NYBLER_KEY_NUMPAD_DECIMAL;
    case NYBLER_GLFW_KEY_KP_DIVIDE: return NYBLER_KEY_NUMPAD_DIVIDE;
    case NYBLER_GLFW_KEY_KP_MULTIPLY: return NYBLER_KEY_NUMPAD_MULTIPLY;
    case NYBLER_GLFW_KEY_KP_SUBTRACT: return NYBLER_KEY_NUMPAD_SUBTRACT;
    case NYBLER_GLFW_KEY_KP_ADD: return NYBLER_KEY_NUMPAD_ADD;
    case NYBLER_GLFW_KEY_KP_ENTER: return NYBLER_KEY_ENTER;
    case NYBLER_GLFW_KEY_KP_EQUAL: return NYBLER_KEY_EQUAL;
    default: return NYBLER_KEY_UNKNOWN;
  }
}

static void nybler_glfw_on_close(void *native) {
  NyblerGlfwWindow *window = nybler_glfw_window_from_native(native);
  NyblerGlfwEvent event;

  if (!window) return;
  window->close_requested = 1;
  event = nybler_glfw_event(NYBLER_EVENT_CLOSE);
  nybler_glfw_queue_event(window, &event);
}

static void nybler_glfw_on_focus(void *native, int focused) {
  NyblerGlfwWindow *window = nybler_glfw_window_from_native(native);
  NyblerGlfwEvent event;

  if (!window) return;
  window->focused = focused != 0;
  event = nybler_glfw_event(focused ? NYBLER_EVENT_FOCUS : NYBLER_EVENT_BLUR);
  nybler_glfw_queue_event(window, &event);
}

static void nybler_glfw_on_key(
  void *native,
  int key,
  int scancode,
  int action,
  int modifiers
) {
  NyblerGlfwWindow *window = nybler_glfw_window_from_native(native);
  NyblerGlfwEvent event;

  if (!window) return;
  event = nybler_glfw_event(
    action == NYBLER_GLFW_RELEASE ? NYBLER_EVENT_KEY_UP : NYBLER_EVENT_KEY_DOWN);
  event.modifiers = nybler_glfw_map_modifiers(modifiers);
  event.action = nybler_glfw_map_action(action);
  event.key = nybler_glfw_map_key(key);
  event.scancode = scancode;
  nybler_glfw_queue_event(window, &event);
}

static void nybler_glfw_on_char(void *native, unsigned int codepoint) {
  NyblerGlfwWindow *window = nybler_glfw_window_from_native(native);
  NyblerGlfwEvent event;

  if (!window) return;
  event = nybler_glfw_event(NYBLER_EVENT_CHAR);
  event.action = NYBLER_ACTION_PRESS;
  event.char_code = codepoint;
  event.key = (int32_t)codepoint;
  nybler_glfw_queue_event(window, &event);
}

static void nybler_glfw_on_mouse_button(
  void *native,
  int button,
  int action,
  int modifiers
) {
  NyblerGlfwWindow *window = nybler_glfw_window_from_native(native);
  NyblerGlfwEvent event;

  if (!window) return;
  event = nybler_glfw_event(
    action == NYBLER_GLFW_RELEASE ?
      NYBLER_EVENT_POINTER_UP : NYBLER_EVENT_POINTER_DOWN);
  event.modifiers = nybler_glfw_map_modifiers(modifiers);
  event.action = nybler_glfw_map_action(action);
  event.button = nybler_glfw_map_button(button);
  nybler_glfw_queue_event(window, &event);
}

static void nybler_glfw_on_cursor_pos(void *native, double x, double y) {
  NyblerGlfwWindow *window = nybler_glfw_window_from_native(native);
  NyblerGlfwEvent event;

  if (!window) return;
  event = nybler_glfw_event(NYBLER_EVENT_POINTER_MOVE);
  event.action = NYBLER_ACTION_UNKNOWN;
  event.x = x;
  event.y = y;
  nybler_glfw_queue_event(window, &event);
}

static void nybler_glfw_on_cursor_enter(void *native, int entered) {
  NyblerGlfwWindow *window = nybler_glfw_window_from_native(native);
  NyblerGlfwEvent event;

  if (!window) return;
  event = nybler_glfw_event(
    entered ? NYBLER_EVENT_POINTER_ENTER : NYBLER_EVENT_POINTER_LEAVE);
  nybler_glfw_queue_event(window, &event);
}

static void nybler_glfw_on_scroll(void *native, double delta_x, double delta_y) {
  NyblerGlfwWindow *window = nybler_glfw_window_from_native(native);
  NyblerGlfwEvent event;

  if (!window) return;
  event = nybler_glfw_event(NYBLER_EVENT_SCROLL);
  event.delta_x = delta_x;
  event.delta_y = delta_y;
  nybler_glfw_queue_event(window, &event);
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
  candidate.get_window_user_pointer = (NyblerGlfwGetWindowUserPointerFn)
    nybler_load_symbol(library, "glfwGetWindowUserPointer");
  candidate.set_window_user_pointer = (NyblerGlfwSetWindowUserPointerFn)
    nybler_load_symbol(library, "glfwSetWindowUserPointer");
  candidate.set_window_should_close = (NyblerGlfwSetWindowShouldCloseFn)
    nybler_load_symbol(library, "glfwSetWindowShouldClose");
  candidate.set_window_close_callback = (NyblerGlfwSetWindowCloseCallbackFn)
    nybler_load_symbol(library, "glfwSetWindowCloseCallback");
  candidate.set_window_focus_callback = (NyblerGlfwSetWindowFocusCallbackFn)
    nybler_load_symbol(library, "glfwSetWindowFocusCallback");
  candidate.set_key_callback = (NyblerGlfwSetKeyCallbackFn)
    nybler_load_symbol(library, "glfwSetKeyCallback");
  candidate.set_char_callback = (NyblerGlfwSetCharCallbackFn)
    nybler_load_symbol(library, "glfwSetCharCallback");
  candidate.set_mouse_button_callback =
    (NyblerGlfwSetMouseButtonCallbackFn)
    nybler_load_symbol(library, "glfwSetMouseButtonCallback");
  candidate.set_cursor_pos_callback = (NyblerGlfwSetCursorPosCallbackFn)
    nybler_load_symbol(library, "glfwSetCursorPosCallback");
  candidate.set_cursor_enter_callback =
    (NyblerGlfwSetCursorEnterCallbackFn)
    nybler_load_symbol(library, "glfwSetCursorEnterCallback");
  candidate.set_scroll_callback = (NyblerGlfwSetScrollCallbackFn)
    nybler_load_symbol(library, "glfwSetScrollCallback");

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
  window->focused = 1;
  if (g_glfw.set_window_user_pointer) {
    g_glfw.set_window_user_pointer(native_window, window);
  }
  if (g_glfw.set_window_close_callback) {
    g_glfw.set_window_close_callback(native_window, nybler_glfw_on_close);
  }
  if (g_glfw.set_window_focus_callback) {
    g_glfw.set_window_focus_callback(native_window, nybler_glfw_on_focus);
  }
  if (g_glfw.set_key_callback) {
    g_glfw.set_key_callback(native_window, nybler_glfw_on_key);
  }
  if (g_glfw.set_char_callback) {
    g_glfw.set_char_callback(native_window, nybler_glfw_on_char);
  }
  if (g_glfw.set_mouse_button_callback) {
    g_glfw.set_mouse_button_callback(native_window, nybler_glfw_on_mouse_button);
  }
  if (g_glfw.set_cursor_pos_callback) {
    g_glfw.set_cursor_pos_callback(native_window, nybler_glfw_on_cursor_pos);
  }
  if (g_glfw.set_cursor_enter_callback) {
    g_glfw.set_cursor_enter_callback(native_window, nybler_glfw_on_cursor_enter);
  }
  if (g_glfw.set_scroll_callback) {
    g_glfw.set_scroll_callback(native_window, nybler_glfw_on_scroll);
  }
  window->next = g_glfw.windows;
  g_glfw.windows = window;
  ++g_glfw.window_count;
  *out_window = window;
  return NYBLER_OK;
}

void nybler_glfw_destroy(NyblerGlfwWindow *window) {
  NyblerGlfwWindow **link;

  if (!window) return;

  if (g_glfw.initialized && g_glfw.destroy_window && window->window) {
    g_glfw.destroy_window(window->window);
  }

  link = &g_glfw.windows;
  while (*link && *link != window) link = &(*link)->next;
  if (*link) *link = window->next;

  free(window->events);
  free(window);

  if (g_glfw.window_count > 0) --g_glfw.window_count;
  if (g_glfw.window_count == 0 && g_glfw.initialized) {
    if (g_glfw.terminate) g_glfw.terminate();
    g_glfw.initialized = 0;
    nybler_glfw_release_library();
  }
}

void nybler_glfw_set_owner(NyblerGlfwWindow *window, void *owner) {
  if (window) window->owner = owner;
}

void nybler_glfw_poll_events(NyblerGlfwWindow *window) {
  if (!window || !g_glfw.initialized || !g_glfw.poll_events) return;
  g_glfw.poll_events();
}

int nybler_glfw_should_close(NyblerGlfwWindow *window) {
  int native_close = 0;

  if (!window) return 1;
  if (g_glfw.initialized && g_glfw.window_should_close) {
    native_close = g_glfw.window_should_close(window->window) != 0;
  }
  return window->close_requested || native_close;
}

void nybler_glfw_set_should_close(NyblerGlfwWindow *window, int value) {
  if (!window) return;
  window->close_requested = value != 0;
  if (g_glfw.initialized && g_glfw.set_window_should_close && window->window) {
    g_glfw.set_window_should_close(window->window, value != 0 ? 1 : 0);
  }
}

void nybler_glfw_drain_events(
  NyblerGlfwWindow *window,
  void (*emit)(void *userdata, const NyblerGlfwEvent *event),
  void *userdata
) {
  size_t i;

  if (!window || !emit) return;
  for (i = 0; i < window->event_count; i++) {
    size_t index = window->event_head + i;
    if (index >= window->event_capacity) index -= window->event_capacity;
    emit(userdata, &window->events[index]);
  }
  window->event_head = 0;
  window->event_count = 0;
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

void nybler_glfw_get_content_size(
  NyblerGlfwWindow *window,
  uint32_t *width,
  uint32_t *height
) {
  int window_width = 0;
  int window_height = 0;

  if (width) *width = 0;
  if (height) *height = 0;
  if (!window || !g_glfw.initialized || !g_glfw.get_window_size) return;
  g_glfw.get_window_size(window->window, &window_width, &window_height);
  if (window_width > 0 && width) *width = (uint32_t)window_width;
  if (window_height > 0 && height) *height = (uint32_t)window_height;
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
