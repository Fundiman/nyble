#include "nyble_browser_c.h"

#include "nybler/nybler.h"

/* The browser bridge is the second NybleJS file allowed to see Ant's C-only
 * headers. It mirrors ant_engine.c's packaged/source include split. */
#ifdef NYBLE_ANT_PACKAGED
#include <ant/ant/runtime.h>
#include <ant/bootstrap.h>
#include <ant/cfunc.h>
#include <ant/errors.h>
#include <ant/internal.h>
#include <ant/isolate.h>
#include <ant/modules/events.h>
#include <ant/native_tag.h>
#include <ant/objects.h>
#include <ant/ptr.h>
#include <ant/reactor.h>
#include <ant/runtime.h>
#include <ant/silver/call.h>
#include <ant/values.h>
#else
#include <ant/runtime.h>
#include <bootstrap.h>
#include <cfunc.h>
#include <errors.h>
#include <internal.h>
#include <isolate.h>
#include <modules/events.h>
#include <native_tag.h>
#include <objects.h>
#include <ptr.h>
#include <reactor.h>
#include <runtime.h>
#include <silver/call.h>
#include <values.h>
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define NYBLE_BROWSER_TAG Ant_NativeTag("NYBR")

/* Ant's packaged dist names the native new_target parameter differently from
 * the submodule headers. */
#ifdef NYBLE_ANT_PACKAGED
#define NYBLE_NEW_TARGET call_new_target
#else
#define NYBLE_NEW_TARGET new_target
#endif

/* Single-host fallback for the CLI. Host-pointer-tagged native functions are
 * preferred so embedders can own more than one isolate. */
static nyble_browser *g_active_browser = NULL;

static const char default_html[] =
  "<html><head><title>Nyble</title></head>"
  "<body style=\"background-color:#181818;color:#f5f5f5\">"
  "<h1>Nyble</h1><p>Requesting animation frames.</p></body></html>";

struct nyble_browser {
  ant_t *js;
  nyble_browser *next;

  NyblerInstance *instance;
  NyblerAdapter *adapter;
  NyblerDevice *device;
  NyblerQueue *queue;
  NyblerSurface *surface;
  NyblerPainter *painter;
  NyblerDocument *document;
  NyblerLayout *layout;
  NyblerDisplayList *display_list;

  ant_value_t private_obj;
  ant_value_t raf_obj;
  ant_value_t window_obj;
  ant_value_t document_obj;
  ant_value_t body_obj;
  ant_value_t stats_obj;

  uint32_t *raf_ids;
  size_t raf_count;
  size_t raf_capacity;
  uint32_t next_raf_id;

  float viewport_width;
  float viewport_height;
  uint32_t target_fps;
  uint32_t auto_close_frames;
  uint32_t frames;
  uint32_t events;
  uint32_t relayouts;
  uint32_t repaints;
  uint32_t dirty_rects;

  int needs_relayout;
  int close_requested;
  int skipped;
  char *last_error;
};

static char *browser_strdup(const char *s) {
  size_t n;
  char *p;
  if (!s) s = "";
  n = strlen(s) + 1;
  p = (char *)malloc(n);
  if (p) memcpy(p, s, n);
  return p;
}

static void browser_set_error(nyble_browser *b, const char *message) {
  if (!b) return;
  free(b->last_error);
  b->last_error = browser_strdup(message ? message : "browser error");
}

static nyble_browser *browser_from_call(ant_value_t call_func) {
  nyble_browser *b = (nyble_browser *)js_get_native(call_func, NYBLE_BROWSER_TAG);
  return b ? b : g_active_browser;
}

static ant_value_t browser_function(nyble_browser *b, ant_value_t (*fn)(ant_params_t)) {
  return js_heavy_mkfun_native(b->js, fn, b, NYBLE_BROWSER_TAG);
}

static int browser_callable(ant_value_t value) {
  return vtype(value) == kTypeFunction || vtype(value) == kTypeBuiltin;
}

static void browser_number(nyble_browser *b, ant_value_t object, const char *key, double value) {
  js_set(b->js, object, key, Ant_Value_FromNumber(value));
}

static void browser_string(nyble_browser *b, ant_value_t object, const char *key, const char *value) {
  js_set(b->js, object, key, js_mkstr(b->js, value, strlen(value)));
}

static void browser_bool(nyble_browser *b, ant_value_t object, const char *key, int value) {
  js_set(b->js, object, key, value ? Ant_Value_True : Ant_Value_False);
}

static void browser_key_string(int32_t key, char *buf, size_t n) {
  switch (key) {
    case NYBLER_KEY_BACKSPACE: snprintf(buf, n, "Backspace"); return;
    case NYBLER_KEY_TAB: snprintf(buf, n, "Tab"); return;
    case NYBLER_KEY_ENTER: snprintf(buf, n, "Enter"); return;
    case NYBLER_KEY_SHIFT: snprintf(buf, n, "Shift"); return;
    case NYBLER_KEY_CONTROL: snprintf(buf, n, "Control"); return;
    case NYBLER_KEY_ALT: snprintf(buf, n, "Alt"); return;
    case NYBLER_KEY_META: snprintf(buf, n, "Meta"); return;
    case NYBLER_KEY_CAPS_LOCK: snprintf(buf, n, "CapsLock"); return;
    case NYBLER_KEY_ESCAPE: snprintf(buf, n, "Escape"); return;
    case NYBLER_KEY_SPACE: snprintf(buf, n, " "); return;
    case NYBLER_KEY_PAGE_UP: snprintf(buf, n, "PageUp"); return;
    case NYBLER_KEY_PAGE_DOWN: snprintf(buf, n, "PageDown"); return;
    case NYBLER_KEY_HOME: snprintf(buf, n, "Home"); return;
    case NYBLER_KEY_END: snprintf(buf, n, "End"); return;
    case NYBLER_KEY_RIGHT: snprintf(buf, n, "ArrowRight"); return;
    case NYBLER_KEY_LEFT: snprintf(buf, n, "ArrowLeft"); return;
    case NYBLER_KEY_DOWN: snprintf(buf, n, "ArrowDown"); return;
    case NYBLER_KEY_UP: snprintf(buf, n, "ArrowUp"); return;
    case NYBLER_KEY_INSERT: snprintf(buf, n, "Insert"); return;
    case NYBLER_KEY_DELETE: snprintf(buf, n, "Delete"); return;
    default: break;
  }
  if (key >= NYBLER_KEY_F1 && key <= NYBLER_KEY_F12) {
    snprintf(buf, n, "F%d", (int)(key - NYBLER_KEY_F1 + 1));
  } else if (key >= 32 && key < 127) {
    snprintf(buf, n, "%c", (char)key);
  } else {
    snprintf(buf, n, "Unidentified(%d)", (int)key);
  }
}

static void browser_char_string(uint32_t cp, char *buf, size_t n) {
  if (cp < 0x80) {
    snprintf(buf, n, "%c", (char)cp);
  } else if (cp < 0x800) {
    snprintf(buf, n, "%c%c", (char)(0xc0 | (cp >> 6)), (char)(0x80 | (cp & 0x3f)));
  } else if (cp < 0x10000) {
    snprintf(buf, n, "%c%c%c", (char)(0xe0 | (cp >> 12)),
             (char)(0x80 | ((cp >> 6) & 0x3f)), (char)(0x80 | (cp & 0x3f)));
  } else {
    snprintf(buf, n, "%c%c%c%c", (char)(0xf0 | (cp >> 18)),
             (char)(0x80 | ((cp >> 12) & 0x3f)),
             (char)(0x80 | ((cp >> 6) & 0x3f)), (char)(0x80 | (cp & 0x3f)));
  }
}

static const char *browser_event_type(NyblerEventType type) {
  switch (type) {
    case NYBLER_EVENT_CLOSE: return "close";
    case NYBLER_EVENT_RESIZE: return "resize";
    case NYBLER_EVENT_FOCUS: return "focus";
    case NYBLER_EVENT_BLUR: return "blur";
    case NYBLER_EVENT_KEY_DOWN: return "keydown";
    case NYBLER_EVENT_KEY_UP: return "keyup";
    case NYBLER_EVENT_CHAR: return "keypress";
    case NYBLER_EVENT_POINTER_DOWN: return "pointerdown";
    case NYBLER_EVENT_POINTER_UP: return "pointerup";
    case NYBLER_EVENT_POINTER_MOVE: return "pointermove";
    case NYBLER_EVENT_POINTER_ENTER: return "pointerenter";
    case NYBLER_EVENT_POINTER_LEAVE: return "pointerleave";
    case NYBLER_EVENT_SCROLL: return "wheel";
    default: return NULL;
  }
}

static ant_value_t js_event_prevent_default(ant_params_t);

static ant_value_t browser_node_object(nyble_browser *b, NyblerNode *node) {
  ant_value_t object;
  const char *name;
  const char *id;
  char *text;
  size_t length;

  object = Ant_Object_Create(b->js);
  if (!node && b->document) node = nybler_document_body(b->document);
  if (node) {
    name = nybler_node_get_local_name(node, &length);
    if (name && length) {
      char upper[64];
      size_t i;
      size_t count = length < sizeof(upper) - 1 ? length : sizeof(upper) - 1;
      for (i = 0; i < count; ++i) {
        upper[i] = name[i] >= 'a' && name[i] <= 'z' ? (char)(name[i] - 32) : name[i];
      }
      upper[count] = 0;
      browser_string(b, object, "tagName", upper);
      browser_string(b, object, "localName", name);
    }
    id = nybler_node_get_attribute(node, "id", 2, &length);
    browser_string(b, object, "id", id && length ? id : "");
    text = NULL;
    if (nybler_node_get_text_content(node, &text, &length) == NYBLER_OK && text) {
      js_set(b->js, object, "textContent", js_mkstr(b->js, text, length));
      nybler_string_release(text);
    } else {
      browser_string(b, object, "textContent", "");
    }
  }
  return object;
}

static void browser_set_body(nyble_browser *b) {
  ant_value_t node;
  if (!b->document || vtype(b->body_obj) != kTypeObject) return;
  node = browser_node_object(b, nybler_document_body(b->document));
  js_set(b->js, b->body_obj, "tagName", js_get(b->js, node, "tagName"));
  js_set(b->js, b->body_obj, "id", js_get(b->js, node, "id"));
  js_set(b->js, b->body_obj, "textContent", js_get(b->js, node, "textContent"));
}

static ant_value_t browser_make_event(nyble_browser *b, const char *type, NyblerEvent *native) {
  ant_value_t event = Ant_Object_Create(b->js);
  char text[64];
  double timestamp = native->timestamp > 0 ? native->timestamp : 0;

  browser_string(b, event, "type", type);
  browser_number(b, event, "timeStamp", timestamp);
  js_set(b->js, event, "target", browser_node_object(b, native->target));
  js_set(b->js, event, "preventDefault", Ant_Function_Create(js_event_prevent_default));
  js_set(b->js, event, "stopPropagation", Ant_Function_Create(js_event_prevent_default));
  browser_bool(b, event, "ctrlKey", (native->modifiers & NYBLER_MODIFIER_CONTROL) != 0);
  browser_bool(b, event, "shiftKey", (native->modifiers & NYBLER_MODIFIER_SHIFT) != 0);
  browser_bool(b, event, "altKey", (native->modifiers & NYBLER_MODIFIER_ALT) != 0);
  browser_bool(b, event, "metaKey", (native->modifiers & NYBLER_MODIFIER_META) != 0);

  switch (native->type) {
    case NYBLER_EVENT_RESIZE:
      browser_number(b, event, "width", native->width);
      browser_number(b, event, "height", native->height);
      break;
    case NYBLER_EVENT_KEY_DOWN:
    case NYBLER_EVENT_KEY_UP:
      browser_key_string(native->key, text, sizeof(text));
      browser_string(b, event, "key", text);
      browser_string(b, event, "code", text);
      browser_number(b, event, "keyCode", native->key);
      browser_bool(b, event, "repeat", native->action == NYBLER_ACTION_REPEAT);
      break;
    case NYBLER_EVENT_CHAR:
      browser_char_string(native->char_code, text, sizeof(text));
      browser_string(b, event, "key", text);
      browser_string(b, event, "data", text);
      break;
    case NYBLER_EVENT_POINTER_DOWN:
    case NYBLER_EVENT_POINTER_UP:
    case NYBLER_EVENT_POINTER_MOVE:
    case NYBLER_EVENT_POINTER_ENTER:
    case NYBLER_EVENT_POINTER_LEAVE:
      browser_number(b, event, "clientX", native->x);
      browser_number(b, event, "clientY", native->y);
      browser_number(b, event, "button", native->button);
      browser_string(b, event, "pointerType", "mouse");
      break;
    case NYBLER_EVENT_SCROLL:
      browser_number(b, event, "clientX", native->x);
      browser_number(b, event, "clientY", native->y);
      browser_number(b, event, "deltaX", native->delta_x);
      browser_number(b, event, "deltaY", native->delta_y);
      break;
    default:
      break;
  }
  return event;
}

static ant_value_t js_event_prevent_default(ant_params_t) {
  (void)js;
  (void)args;
  (void)nargs;
  (void)NYBLE_NEW_TARGET;
  js_set(js, call_this, "__nybleHandled", Ant_Value_True);
  return Ant_Value_Undefined;
}

static void browser_take_exception(nyble_browser *b) {
  if (!Ant_Exception_Pending(b->js)) return;
  browser_set_error(b, js_str(b->js, Ant_Exception_Peek(b->js)));
  Ant_Exception_Clear(b->js);
}

static void browser_dispatch_event(
  NyblerSurface *surface,
  NyblerEvent *native,
  void *userdata
) {
  nyble_browser *b = (nyble_browser *)userdata;
  const char *type;
  ant_value_t event;
  double handled;

  (void)surface;
  if (!b) return;
  b->events++;

  if (native->type == NYBLER_EVENT_RESIZE && native->width && native->height) {
    b->viewport_width = (float)native->width;
    b->viewport_height = (float)native->height;
    b->needs_relayout = 1;
  }

  type = browser_event_type(native->type);
  if (!type) return;
  event = browser_make_event(b, type, native);
  /* DOM order: document first, then bubbling up to window. */
  if (vtype(b->document_obj) == kTypeObject) {
    Ant_EventTarget_Dispatch(b->js, b->document_obj, event);
  }
  if (vtype(b->window_obj) == kTypeObject) {
    Ant_EventTarget_Dispatch(b->js, b->window_obj, event);
  }
  handled = js_to_number(b->js, js_get(b->js, event, "__nybleHandled"));
  if (handled != 0) native->handled = 1;
  if (native->type == NYBLER_EVENT_CLOSE && handled == 0) b->close_requested = 1;
  browser_take_exception(b);
}

static int browser_push_raf(nyble_browser *b, uint32_t id) {
  uint32_t *ids;
  size_t capacity;

  if (b->raf_count < b->raf_capacity) {
    b->raf_ids[b->raf_count++] = id;
    return 1;
  }
  capacity = b->raf_capacity ? b->raf_capacity * 2 : 16;
  ids = (uint32_t *)realloc(b->raf_ids, capacity * sizeof(*ids));
  if (!ids) return 0;
  b->raf_ids = ids;
  b->raf_capacity = capacity;
  b->raf_ids[b->raf_count++] = id;
  return 1;
}

static void browser_raf_key(uint32_t id, char *buf, size_t n) {
  snprintf(buf, n, "%u", id);
}

static ant_value_t js_request_animation_frame(ant_params_t) {
  nyble_browser *b = browser_from_call(call_func);
  uint32_t id;
  char key[32];

  (void)NYBLE_NEW_TARGET;
  if (!b || nargs < 1 || !browser_callable(args[0])) return Ant_Value_FromNumber(0);
  id = ++b->next_raf_id;
  if (id == 0) id = ++b->next_raf_id;
  if (!browser_push_raf(b, id)) return Ant_Value_FromNumber(0);
  browser_raf_key(id, key, sizeof(key));
  js_set(b->js, b->raf_obj, key, args[0]);
  browser_take_exception(b);
  return Ant_Value_FromNumber((double)id);
}

static ant_value_t js_cancel_animation_frame(ant_params_t) {
  nyble_browser *b = browser_from_call(call_func);
  uint32_t id;
  size_t i;
  char key[32];

  (void)NYBLE_NEW_TARGET;
  (void)call_this;
  if (!b || nargs < 1) return Ant_Value_Undefined;
  id = (uint32_t)js_to_number(b->js, args[0]);
  {
    size_t kept = 0;
    for (i = 0; i < b->raf_count; ++i) {
      if (b->raf_ids[i] && b->raf_ids[i] != id) b->raf_ids[kept++] = b->raf_ids[i];
    }
    b->raf_count = kept;
  }
  browser_raf_key(id, key, sizeof(key));
  js_set(b->js, b->raf_obj, key, Ant_Value_Undefined);
  browser_take_exception(b);
  return Ant_Value_Undefined;
}

static ant_value_t js_invalidate(ant_params_t) {
  nyble_browser *b = browser_from_call(call_func);
  NyblerRect rect;
  double x, y, width, height;

  (void)NYBLE_NEW_TARGET;
  (void)call_this;
  if (!b || !b->surface) return Ant_Value_Undefined;
  x = nargs > 0 ? js_to_number(b->js, args[0]) : 0;
  y = nargs > 1 ? js_to_number(b->js, args[1]) : 0;
  width = nargs > 2 ? js_to_number(b->js, args[2]) : b->viewport_width;
  height = nargs > 3 ? js_to_number(b->js, args[3]) : b->viewport_height;
  if (width <= 0 || height <= 0) return Ant_Value_Undefined;
  rect.x = (float)x;
  rect.y = (float)y;
  rect.width = (float)width;
  rect.height = (float)height;
  nybler_surface_add_dirty_rect(b->surface, &rect);
  return Ant_Value_Undefined;
}

static ant_value_t js_window_close(ant_params_t) {
  nyble_browser *b = browser_from_call(call_func);
  (void)args;
  (void)nargs;
  (void)NYBLE_NEW_TARGET;
  (void)call_this;
  if (b) nyble_browser_close(b);
  return Ant_Value_Undefined;
}

static void browser_add_listener(
  nyble_browser *b,
  ant_value_t target,
  ant_value_t type,
  ant_value_t listener
) {
  if (!b || vtype(target) != kTypeObject) return;
  Ant_EventTarget_AddListener(b->js, target, type, listener);
  browser_take_exception(b);
}

static void browser_remove_listener(
  nyble_browser *b,
  ant_value_t target,
  ant_value_t type,
  ant_value_t listener
) {
  if (!b || vtype(target) != kTypeObject) return;
  Ant_EventTarget_RemoveListener(b->js, target, type, listener);
  browser_take_exception(b);
}

static ant_value_t js_document_add_listener(ant_params_t) {
  nyble_browser *b = browser_from_call(call_func);
  (void)NYBLE_NEW_TARGET;
  (void)call_this;
  if (b && nargs >= 2 && browser_callable(args[1])) {
    browser_add_listener(b, b->document_obj, args[0], args[1]);
  }
  return Ant_Value_Undefined;
}

static ant_value_t js_document_remove_listener(ant_params_t) {
  nyble_browser *b = browser_from_call(call_func);
  (void)NYBLE_NEW_TARGET;
  (void)call_this;
  if (b && nargs >= 2 && browser_callable(args[1])) {
    browser_remove_listener(b, b->document_obj, args[0], args[1]);
  }
  return Ant_Value_Undefined;
}

static ant_value_t js_window_add_listener(ant_params_t) {
  nyble_browser *b = browser_from_call(call_func);
  (void)NYBLE_NEW_TARGET;
  (void)call_this;
  if (b && nargs >= 2 && browser_callable(args[1])) {
    browser_add_listener(b, b->window_obj, args[0], args[1]);
  }
  return Ant_Value_Undefined;
}

static ant_value_t js_window_remove_listener(ant_params_t) {
  nyble_browser *b = browser_from_call(call_func);
  (void)NYBLE_NEW_TARGET;
  (void)call_this;
  if (b && nargs >= 2 && browser_callable(args[1])) {
    browser_remove_listener(b, b->window_obj, args[0], args[1]);
  }
  return Ant_Value_Undefined;
}

static int browser_rebuild_layout(nyble_browser *b) {
  NyblerViewport viewport;
  NyblerLayout *next = NULL;

  if (!b->document || !b->display_list) return 0;
  viewport.width = b->viewport_width;
  viewport.height = b->viewport_height;
  if (nybler_layout_compute(b->document, &viewport, &next) != NYBLER_OK) return 0;
  if (nybler_layout_display_list_into(next, b->display_list) != NYBLER_OK) {
    nybler_layout_release(next);
    return 0;
  }
  /* A skipped browser still owns a document/layout; it just has no surface. */
  if (b->surface) nybler_surface_bind_event_document(b->surface, b->document, next);
  nybler_layout_release(b->layout);
  b->layout = next;
  b->relayouts++;
  return 1;
}

static ant_value_t js_document_write(ant_params_t) {
  nyble_browser *b = browser_from_call(call_func);
  const char *html;
  NyblerDocument *next = NULL;

  (void)NYBLE_NEW_TARGET;
  (void)call_this;
  if (!b) return Ant_Value_Undefined;
  html = nargs > 0 ? js_str(b->js, args[0]) : "";
  if (!html) html = "";
  if (nybler_document_parse(html, strlen(html), &next) != NYBLER_OK || !next) {
    browser_set_error(b, "document.write: failed to parse HTML");
    return Ant_Value_Undefined;
  }
  /* Unbind and retire the old layout before its document goes away. */
  if (b->surface) nybler_surface_bind_event_document(b->surface, NULL, NULL);
  nybler_layout_release(b->layout);
  b->layout = NULL;
  nybler_document_release(b->document);
  b->document = next;
  browser_set_body(b);
  b->needs_relayout = 1;
  return Ant_Value_Undefined;
}

static void browser_install_bindings(nyble_browser *b) {
  ant_value_t global = js_eval_bytecode_eval(b->js, "globalThis", sizeof("globalThis") - 1, false);
  ant_value_t nyble;
  ant_value_t window_obj;
  ant_value_t document_obj;
  ant_value_t body_obj;
  ant_value_t raf_fn;
  ant_value_t cancel_raf_fn;
  ant_value_t invalidate_fn;
  ant_value_t close_fn;
  ant_value_t add_listener_fn;
  ant_value_t remove_listener_fn;

  b->private_obj = Ant_Object_Create(b->js);
  b->raf_obj = Ant_Object_Create(b->js);
  js_set(b->js, global, "__nybleBrowser", b->private_obj);
  js_set(b->js, b->private_obj, "raf", b->raf_obj);

  raf_fn = browser_function(b, js_request_animation_frame);
  cancel_raf_fn = browser_function(b, js_cancel_animation_frame);
  invalidate_fn = browser_function(b, js_invalidate);
  close_fn = browser_function(b, js_window_close);
  add_listener_fn = browser_function(b, js_window_add_listener);
  remove_listener_fn = browser_function(b, js_window_remove_listener);

  js_set(b->js, global, "requestAnimationFrame", raf_fn);
  js_set(b->js, global, "cancelAnimationFrame", cancel_raf_fn);
  js_set(b->js, global, "invalidate", invalidate_fn);
  js_set(b->js, global, "close", close_fn);
  js_set(b->js, global, "addEventListener", add_listener_fn);
  js_set(b->js, global, "removeEventListener", remove_listener_fn);

  window_obj = Ant_Object_Create(b->js);
  b->window_obj = window_obj;
  js_set(b->js, global, "window", window_obj);
  js_set(b->js, global, "self", window_obj);
  js_set(b->js, window_obj, "window", window_obj);
  js_set(b->js, window_obj, "addEventListener", add_listener_fn);
  js_set(b->js, window_obj, "removeEventListener", remove_listener_fn);
  js_set(b->js, window_obj, "requestAnimationFrame", raf_fn);
  js_set(b->js, window_obj, "cancelAnimationFrame", cancel_raf_fn);
  js_set(b->js, window_obj, "invalidate", invalidate_fn);
  js_set(b->js, window_obj, "close", close_fn);

  document_obj = Ant_Object_Create(b->js);
  body_obj = Ant_Object_Create(b->js);
  b->document_obj = document_obj;
  b->body_obj = body_obj;
  js_set(b->js, document_obj, "addEventListener", browser_function(b, js_document_add_listener));
  js_set(b->js, document_obj, "removeEventListener", browser_function(b, js_document_remove_listener));
  js_set(b->js, document_obj, "write", browser_function(b, js_document_write));
  js_set(b->js, document_obj, "body", body_obj);
  browser_string(b, document_obj, "readyState", "complete");
  js_set(b->js, global, "document", document_obj);
  js_set(b->js, window_obj, "document", document_obj);
  js_set(b->js, b->private_obj, "document", document_obj);
  browser_set_body(b);

  nyble = js_get(b->js, global, "Nyble");
  if (vtype(nyble) != kTypeObject) {
    nyble = Ant_Object_Create(b->js);
    js_set(b->js, global, "Nyble", nyble);
  }
  b->stats_obj = Ant_Object_Create(b->js);
  js_set(b->js, nyble, "browser", b->stats_obj);
  js_set(b->js, b->private_obj, "stats", b->stats_obj);

  browser_number(b, b->stats_obj, "frames", 0);
  browser_number(b, b->stats_obj, "events", 0);
  browser_number(b, b->stats_obj, "relayouts", 0);
  browser_number(b, b->stats_obj, "repaints", 0);
  browser_number(b, b->stats_obj, "dirtyRects", 0);
  browser_number(b, b->stats_obj, "rafPending", 0);
  browser_number(b, b->stats_obj, "width", b->viewport_width);
  browser_number(b, b->stats_obj, "height", b->viewport_height);
  browser_string(b, b->stats_obj, "backend", "unavailable");
}

static void browser_run_raf(nyble_browser *b, double timestamp_ms) {
  uint32_t *pending;
  size_t count = b->raf_count;
  size_t i;
  ant_value_t timestamp = Ant_Value_FromNumber(timestamp_ms);

  if (!count) return;
  pending = (uint32_t *)malloc(count * sizeof(*pending));
  if (!pending) return;
  memcpy(pending, b->raf_ids, count * sizeof(*pending));

  /* One-shot semantics: a callback that wants another frame must call
   * requestAnimationFrame() again, just like the browser API. */
  b->raf_count = 0;
  for (i = 0; i < count; ++i) {
    uint32_t id = pending[i];
    char key[32];
    ant_value_t callback;

    if (!id) continue;
    browser_raf_key(id, key, sizeof(key));
    callback = js_get(b->js, b->raf_obj, key);
    if (!browser_callable(callback)) continue;
    js_set(b->js, b->raf_obj, key, Ant_Value_Undefined);
    (void)sv_call_value(b->js, callback, b->window_obj, &timestamp, 1);
    browser_take_exception(b);
  }
  free(pending);
}

static void browser_update_stats(nyble_browser *b, const NyblerFrameInfo *frame) {
  if (vtype(b->stats_obj) != kTypeObject) return;
  browser_number(b, b->stats_obj, "frames", b->frames);
  browser_number(b, b->stats_obj, "events", b->events);
  browser_number(b, b->stats_obj, "relayouts", b->relayouts);
  browser_number(b, b->stats_obj, "repaints", b->repaints);
  browser_number(b, b->stats_obj, "dirtyRects", b->dirty_rects);
  browser_number(b, b->stats_obj, "rafPending", b->raf_count);
  browser_number(b, b->stats_obj, "width", frame->width);
  browser_number(b, b->stats_obj, "height", frame->height);
  browser_take_exception(b);
}

static int browser_paint(nyble_browser *b, const NyblerFrameInfo *frame) {
  NyblerTexture *texture;
  NyblerCommandEncoder *encoder = NULL;
  NyblerCommandBuffer *commands = NULL;
  NyblerRenderPassColorAttachment attachment;
  NyblerRenderPassDescriptor render_pass;
  NyblerViewport viewport;
  NyblerRect *dirty = NULL;
  size_t dirty_count;
  size_t i;
  NyblerResult result;

  texture = nybler_surface_current_texture(b->surface);
  if (!texture) {
    browser_set_error(b, "browser frame: no current surface texture");
    return 0;
  }
  if (nybler_device_create_command_encoder(b->device, &encoder) != NYBLER_OK || !encoder) {
    browser_set_error(b, "browser frame: command encoder creation failed");
    return 0;
  }

  memset(&attachment, 0, sizeof(attachment));
  attachment.texture = texture;
  attachment.clear_value.a = 1.0f;
  attachment.load_op = NYBLER_LOAD_OP_CLEAR;
  attachment.store_op = NYBLER_STORE_OP_STORE;
  memset(&render_pass, 0, sizeof(render_pass));
  render_pass.color_attachments = &attachment;
  render_pass.color_attachment_count = 1;
  render_pass.label = "NybleJS browser frame";

  viewport.width = (float)frame->width;
  viewport.height = (float)frame->height;

  dirty_count = nybler_surface_dirty_rect_count(b->surface);
  if (dirty_count) {
    dirty = (NyblerRect *)malloc(dirty_count * sizeof(*dirty));
    if (!dirty) {
      nybler_command_encoder_release(encoder);
      browser_set_error(b, "browser frame: dirty rect allocation failed");
      return 0;
    }
    for (i = 0; i < dirty_count; ++i) {
      if (nybler_surface_get_dirty_rect(b->surface, i, &dirty[i]) != NYBLER_OK) {
        memset(&dirty[i], 0, sizeof(dirty[i]));
      }
    }
  }

  if (dirty_count) {
    result = nybler_painter_record_dirty(
      b->painter, encoder, &viewport, b->display_list, &render_pass, dirty, dirty_count);
  } else {
    result = nybler_painter_record(
      b->painter, encoder, &viewport, b->display_list, &render_pass);
  }
  nybler_surface_clear_dirty_rects(b->surface);
  free(dirty);

  if (result != NYBLER_OK) {
    nybler_command_encoder_release(encoder);
    browser_set_error(b, "browser frame: paint recording failed");
    return 0;
  }
  if (nybler_command_encoder_finish(encoder, &commands) != NYBLER_OK || !commands) {
    nybler_command_encoder_release(encoder);
    browser_set_error(b, "browser frame: command finish failed");
    return 0;
  }
  nybler_command_encoder_release(encoder);
  result = nybler_queue_submit(b->queue, 1, &commands);
  if (result != NYBLER_OK) {
    browser_set_error(b, "browser frame: command submit failed");
    return 0;
  }
  b->repaints++;
  return 1;
}

static const char *browser_backend_name(NyblerBackend backend) {
  switch (backend) {
    case NYBLER_BACKEND_MESA_VULKAN: return "mesa-vulkan";
    case NYBLER_BACKEND_MESA_GL: return "mesa-gl";
    case NYBLER_BACKEND_NULL: return "null";
    case NYBLER_BACKEND_METAL: return "metal";
    case NYBLER_BACKEND_VULKAN: return "vulkan";
    case NYBLER_BACKEND_SOFTWARE: return "software";
    default: return "auto";
  }
}

static NyblerFrameAction browser_on_frame(
  NyblerSurface *surface,
  const NyblerFrameInfo *frame,
  void *userdata
) {
  nyble_browser *b = (nyble_browser *)userdata;
  NyblerRect full;

  js_run_event_loop(b->js);
  browser_take_exception(b);
  browser_run_raf(b, frame->elapsed_seconds * 1000.0);

  if (b->needs_relayout) {
    b->needs_relayout = 0;
    if (!browser_rebuild_layout(b)) {
      browser_set_error(b, "browser frame: relayout failed");
      return NYBLER_FRAME_STOP;
    }
    full.x = 0;
    full.y = 0;
    full.width = (float)frame->width;
    full.height = (float)frame->height;
    nybler_surface_add_dirty_rect(surface, &full);
  }

  b->dirty_rects = (uint32_t)nybler_surface_dirty_rect_count(surface);
  if (!browser_paint(b, frame)) return NYBLER_FRAME_STOP;
  b->frames++;
  browser_update_stats(b, frame);
  if (b->close_requested) return NYBLER_FRAME_STOP;
  if (b->auto_close_frames && b->frames >= b->auto_close_frames) {
    return NYBLER_FRAME_STOP;
  }
  return NYBLER_FRAME_CONTINUE;
}

static void browser_release_native(nyble_browser *b) {
  if (!b) return;
  nybler_surface_set_event_callback(b->surface, NULL, NULL);
  nybler_surface_bind_event_document(b->surface, NULL, NULL);
  nybler_display_list_release(b->display_list);
  nybler_layout_release(b->layout);
  nybler_document_release(b->document);
  nybler_painter_release(b->painter);
  nybler_surface_release(b->surface);
  nybler_device_release(b->device);
  nybler_adapter_release(b->adapter);
  nybler_shutdown(b->instance);
  b->display_list = NULL;
  b->layout = NULL;
  b->document = NULL;
  b->painter = NULL;
  b->surface = NULL;
  b->device = NULL;
  b->adapter = NULL;
  b->instance = NULL;
}

nyble_browser *nyble_browser_create(
  void *isolate,
  const char *html,
  size_t html_length,
  const char *title,
  uint32_t width,
  uint32_t height,
  uint32_t target_fps,
  uint32_t auto_close_frames
) {
  nyble_browser *b;
  NyblerInitOptions init_options;
  NyblerSurfaceDescriptor descriptor;
  NyblerResult result;

  b = (nyble_browser *)calloc(1, sizeof(*b));
  if (!b) return NULL;
  b->js = (ant_t *)isolate;
  b->viewport_width = width ? (float)width : 640.0f;
  b->viewport_height = height ? (float)height : 480.0f;
  b->target_fps = target_fps;
  b->auto_close_frames = auto_close_frames;
  b->last_error = browser_strdup("");
  if (!b->js || !b->last_error) {
    browser_set_error(b, "browser: missing Ant isolate");
    nyble_browser_release(b);
    return NULL;
  }
  g_active_browser = b;

  if (!html || html_length == 0) {
    html = default_html;
    html_length = sizeof(default_html) - 1;
  }
  if (!title) title = "Nyble";

  memset(&init_options, 0, sizeof(init_options));
  init_options.version = 1;
  init_options.backend = NYBLER_BACKEND_AUTO;
  result = nybler_init(&init_options, &b->instance);
  if (result != NYBLER_OK || !b->instance) {
    browser_set_error(b, "browser: nybler_init failed");
    nyble_browser_release(b);
    return NULL;
  }
  result = nybler_instance_request_adapter(b->instance, &b->adapter);
  if (result != NYBLER_OK || !b->adapter) {
    browser_set_error(b, "browser: no adapter");
    nyble_browser_release(b);
    return NULL;
  }
  result = nybler_adapter_request_device(b->adapter, &b->device);
  if (result != NYBLER_OK || !b->device) {
    browser_set_error(b, "browser: no device");
    nyble_browser_release(b);
    return NULL;
  }
  b->queue = nybler_device_get_queue(b->device);

  descriptor.width = width ? width : 640;
  descriptor.height = height ? height : 480;
  descriptor.title = title;
  result = nybler_device_create_surface(b->device, &descriptor, &b->surface);
  if (result == NYBLER_ERROR_BACKEND_UNAVAILABLE || result == NYBLER_ERROR_UNSUPPORTED) {
    /* Still install the JS surface so startup scripts can register callbacks;
     * run() reports NYBLE_BROWSER_SKIPPED and no frames are produced. */
    browser_set_error(b, "browser: no windowed backend available");
    b->skipped = 1;
  } else if (result != NYBLER_OK || !b->surface) {
    browser_set_error(b, "browser: surface creation failed");
    nyble_browser_release(b);
    return NULL;
  }

  if (nybler_document_parse(html, html_length, &b->document) != NYBLER_OK || !b->document) {
    browser_set_error(b, "browser: HTML parse failed");
    nyble_browser_release(b);
    return NULL;
  }
  if (nybler_display_list_create(&b->display_list) != NYBLER_OK || !b->display_list) {
    browser_set_error(b, "browser: display list creation failed");
    nyble_browser_release(b);
    return NULL;
  }
  if (!browser_rebuild_layout(b)) {
    browser_set_error(b, "browser: initial layout failed");
    nyble_browser_release(b);
    return NULL;
  }
  if (nybler_painter_create(b->device, &b->painter) != NYBLER_OK || !b->painter) {
    browser_set_error(b, "browser: painter creation failed");
    nyble_browser_release(b);
    return NULL;
  }

  nybler_surface_set_event_callback(b->surface, browser_dispatch_event, b);
  nybler_surface_bind_event_document(b->surface, b->document, b->layout);
  browser_install_bindings(b);
  if (vtype(b->stats_obj) == kTypeObject && b->surface) {
    browser_string(b, b->stats_obj, "backend", browser_backend_name(nybler_surface_backend(b->surface)));
  }
  if (b->surface) {
    NyblerRect full = {0, 0, b->viewport_width, b->viewport_height};
    nybler_surface_add_dirty_rect(b->surface, &full);
  }
  return b;
}

int nyble_browser_run(nyble_browser *b) {
  NyblerFrameLoopOptions options;
  NyblerResult result;

  if (!b) return 1;
  if (b->skipped) return NYBLE_BROWSER_SKIPPED;
  options.version = 1;
  options.target_fps = b->target_fps;
  options.flags = NYBLER_FRAME_LOOP_FLAG_POLL_EVENTS | NYBLER_FRAME_LOOP_FLAG_PRESENT;
  result = nybler_surface_run_loop(b->surface, &options, browser_on_frame, b);
  if (result != NYBLER_OK) {
    char message[256];
    snprintf(message, sizeof(message), "browser loop failed: %s", nybler_result_string(result));
    browser_set_error(b, message);
    return 1;
  }
  return 0;
}

void nyble_browser_close(nyble_browser *b) {
  if (!b) return;
  b->close_requested = 1;
  if (b->surface) nybler_surface_set_should_close(b->surface, 1);
}

void nyble_browser_invalidate(
  nyble_browser *b,
  float x,
  float y,
  float width,
  float height
) {
  NyblerRect rect;
  if (!b || !b->surface || width <= 0 || height <= 0) return;
  rect.x = x;
  rect.y = y;
  rect.width = width;
  rect.height = height;
  nybler_surface_add_dirty_rect(b->surface, &rect);
}

const char *nyble_browser_last_error(const nyble_browser *b) {
  return b && b->last_error ? b->last_error : "";
}

void nyble_browser_release(nyble_browser *b) {
  if (!b) return;
  if (g_active_browser == b) g_active_browser = NULL;
  browser_release_native(b);
  free(b->raf_ids);
  free(b->last_error);
  free(b);
}
