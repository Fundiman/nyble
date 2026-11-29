#ifndef NYBLE_BROWSER_C_H
#define NYBLE_BROWSER_C_H

#include <stddef.h>
#include <stdint.h>

/* Browser host bridge for NybleJS. This is plain C ABI so the main C++17 host
 * can stay small while the Ant bindings and NybleR surface loop stay in C. */

#ifdef __cplusplus
extern "C" {
#endif

typedef struct nyble_browser nyble_browser;

/* nyble_browser_run() result used when no windowed NybleR backend exists. */
#define NYBLE_BROWSER_SKIPPED 2

/* `isolate` is the ant_t* returned by Ny_GetIsolate(). The host installs
 * window/self, document, and requestAnimationFrame bindings before returning.
 * auto_close_frames > 0 stops the loop after that many frames (smoke/tests). */
nyble_browser *nyble_browser_create(
  void *isolate,
  const char *html,
  size_t html_length,
  const char *title,
  uint32_t width,
  uint32_t height,
  uint32_t target_fps,
  uint32_t auto_close_frames
);

/* Runs the native frame loop. Returns 0 on a clean stop, 1 on error, or
 * NYBLE_BROWSER_SKIPPED (2) when windowed presentation is unavailable. */
int nyble_browser_run(nyble_browser *browser);

/* Request a stop from native host code. Safe before/inside nyble_browser_run. */
void nyble_browser_close(nyble_browser *browser);

/* Add a surface-pixel damage rect from native host code. */
void nyble_browser_invalidate(
  nyble_browser *browser,
  float x,
  float y,
  float width,
  float height
);

/* Borrowed error text; empty string when no error is pending. */
const char *nyble_browser_last_error(const nyble_browser *browser);

void nyble_browser_release(nyble_browser *browser);

#ifdef __cplusplus
}
#endif

#endif
