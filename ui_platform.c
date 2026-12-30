#include "love.h"
#include "love_ui.h"
#include "ui/bidi.h"
#include "ui/text_input.h"
#include "zx/ui/internal.h"

#include <math.h>
#ifdef _WIN32
#include "platform/windows/host.h"
#include <io.h>
#include <windows.h>
#else
#include <poll.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The UI core's platform layer for views shown by love.ui: the game owns the
   window and its loop, love's fonts measure text and love's renderer paints
   the scene (ui_paint.c). */

static const char *typed = "";
static char *clipboard;

enum { WAKE_SLOTS = 8 };

static int wake_descriptors[WAKE_SLOTS], wake_count;

LoveFont *love_ui_font(int stack, float size, int weight, int italic) {
  char families[BUNDLE_MAX_FONTFAM * (BUNDLE_FONTNAME + 1) + 1] = "";
  Bundle *bundle = zx_ui.bundle;
  if (bundle && stack > 0 && stack < bundle->nfontstacks) {
    for (int i = 0; i < bundle->fontstack_len[stack]; i++) {
      if (families[0]) {
        strcat(families, ",");
      }
      strncat(families, bundle->fontstacks[stack][i], BUNDLE_FONTNAME - 1);
    }
  }
  int css = weight == 1 ? 700 : weight >= 10 ? weight * 10 : 400;
  return love_font_system(families, size, css, italic);
}

void love_ui_typed(const char *text) {
  typed = text ? text : "";
}

/* love_ui_font reads the page's own lists. */
void platform_use_fonts(const App *scene) {
  (void)scene;
}

static size_t letter_end(const char *text, size_t at) {
  do {
    at++;
  } while (((unsigned char)text[at] & 0xc0) == 0x80);
  return at;
}

/* Mirrored characters take as many bytes as those they stand for. */
static void put_letter(char *out, size_t length, uint32_t point) {
  for (size_t i = length; i-- > 1; point >>= 6) {
    out[i] = (char)(0x80 | (point & 0x3f));
  }
  out[0] = (char)(point | (length > 1 ? 0xf00 >> length : 0));
}

char *love_ui_letters(const char *text) {
  const size_t length = strlen(text);
  char *letters = malloc(length + 1);
  if (!letters) {
    zx_error("love.ui: cannot allocate text");
  }
  size_t used = 0;
  int turned = 0;
  for (size_t at = 0; at < length;) {
    const size_t next = letter_end(text, at);
    const uint32_t point = text_point(text, at);
    if (point < 0x200d || point > 0x202e || (point > 0x200f && point < 0x202a)) {
      memcpy(letters + used, text + at, next - at);
      used += next - at;
    }
    turned |= point == 0x200f || point == 0x202e;
    at = next;
  }
  letters[used] = 0;
  if (!turned) {
    return letters;
  }
  char *order = malloc(used + 1);
  if (!order) {
    zx_error("love.ui: cannot allocate text");
  }
  for (size_t at = 0, left = used; at < used;) {
    size_t next = letter_end(letters, at);
    const uint32_t point = text_point(letters, at), other = bidi_mirrored(point);
    while (next < used && bidi_type(text_point(letters, next)) == BIDI_NSM) {
      next = letter_end(letters, next); /* Accents stay behind their letter. */
    }
    left -= next - at;
    memcpy(order + left, letters + at, next - at);
    if (other != point) {
      put_letter(order + left, letter_end(letters, at) - at, other);
    }
    at = next;
  }
  order[used] = 0;
  free(letters);
  return order;
}

int platform_text_width(int font, float size, int weight, int italic, float spacing,
                        const char *s) {
  LoveFont *face = love_ui_font(font, size, weight, italic);
  char *letters = strstr(s, "\xe2\x80") ? love_ui_letters(s) : NULL;
  s = letters ? letters : s;
  const int width = (int)ceilf(love_font_width(face, s, strlen(s), spacing));
  free(letters);
  return width;
}

int platform_text_height(int font, float size, int weight, int italic) {
  int ascent, descent;
  love_font_metrics(love_ui_font(font, size, weight, italic), &ascent, &descent);
  return ascent + descent;
}

PlatformFontMetrics platform_font_metrics(int font, float size, int weight,
                                          int italic) {
  int ascent, descent;
  love_font_metrics(love_ui_font(font, size, weight, italic), &ascent, &descent);
  return (PlatformFontMetrics){ascent, ascent, descent, 0};
}

void platform_window_options(const PlatformWindowOptions *options) {
  (void)options;
}

/* The game scales its views itself. */
double platform_display_scale(void) {
  return 1;
}

int platform_monitor_bounds(int *x, int *y, int *width, int *height) {
  (void)x;
  (void)y;
  (void)width;
  (void)height;
  return 0;
}

int platform_window_bounds(int x, int y, int width, int height) {
  (void)x;
  (void)y;
  (void)width;
  (void)height;
  return 0;
}

int platform_open(const App *a) {
  (void)a;
  return 1;
}

int platform_apply(const App *a) {
  return a->ntext > MAX_TEXT || a->nbutton > MAX_BUTTON || a->nrect > MAX_RECT ? -1 : 0;
}

void platform_redraw(const App *a) {
  (void)a;
}

#ifndef __EMSCRIPTEN__
/* The game draws every frame itself, so no view moves on without it. */
double platform_hold(int owner) {
  (void)owner;
  return zx_frame_clock();
}

double platform_event_time(void) {
  return zx_frame_clock();
}
#endif

int platform_poll(int timeout_ms, int *x, int *y, unsigned long *keysym, char *text,
                  int textcap) {
  (void)x;
  (void)y;
  (void)keysym;
  (void)text;
  (void)textcap;
#ifdef _WIN32
  HANDLE watches[WAKE_SLOTS];
  for (int i = 0; i < wake_count; i++) {
    watches[i] = (HANDLE)_get_osfhandle(wake_descriptors[i]);
  }
  DWORD ready = MsgWaitForMultipleObjectsEx(
      wake_count, watches, timeout_ms < 0 ? INFINITE : (DWORD)timeout_ms, QS_ALLINPUT,
      MWMO_INPUTAVAILABLE);
  if (ready < WAIT_OBJECT_0 + (DWORD)wake_count) {
    return PlatformWake;
  }
#else
  struct pollfd watches[WAKE_SLOTS];
  for (int i = 0; i < wake_count; i++) {
    watches[i] = (struct pollfd){wake_descriptors[i], POLLIN, 0};
  }
  if (poll(watches, (nfds_t)wake_count, timeout_ms) > 0) {
    for (int i = 0; i < wake_count; i++) {
      if (watches[i].revents) {
        return PlatformWake;
      }
    }
  }
#endif
  return 0;
}

int platform_wake(int descriptor, int on) {
  for (int i = 0; i < wake_count; i++) {
    if (wake_descriptors[i] == descriptor) {
      if (!on) {
        wake_descriptors[i] = wake_descriptors[--wake_count];
      }
      return 0;
    }
  }
  if (!on) {
    return 0;
  }
  if (descriptor < 0 || wake_count == WAKE_SLOTS) {
    return -1;
  }
  wake_descriptors[wake_count++] = descriptor;
  return 0;
}

void platform_close(void) {
  wake_count = 0;
}

unsigned platform_modifiers(void) {
  unsigned modifiers = 0;
  if (love_key_down("lshift") || love_key_down("rshift")) {
    modifiers |= PlatformShift;
  }
  if (love_key_down("lctrl") || love_key_down("rctrl")) {
    modifiers |= PlatformControl;
  }
  if (love_key_down("lalt") || love_key_down("ralt")) {
    modifiers |= PlatformAlt;
  }
  return modifiers;
}

const char *platform_text_input(void) {
  return typed;
}

/* love.ui receives committed text only. The game host owns composition. */
const char *platform_composition_text(void) {
  return "";
}

int platform_composition_caret(int *caret, int *start, int *end) {
  if (caret) {
    *caret = -1;
  }
  if (start) {
    *start = -1;
  }
  if (end) {
    *end = -1;
  }
  return 0;
}

void platform_clipboard_write(const char *text) {
  char *copy = strdup(text);
  if (!copy) {
    zx_error("out of memory");
  }
  love_clipboard_write(copy);
}

void platform_clipboard_read(void) {
  free(clipboard);
  clipboard = love_clipboard_read();
}

const char *platform_clipboard_text(void) {
  return clipboard ? clipboard : "";
}

int platform_dropped(const char *out[], int max) {
  (void)out;
  (void)max;
  return 0;
}

#if defined(__linux__) && !defined(__ANDROID__)
/* The game owns the window, so its views cannot place or control it. */
int platform_window_control(const char *action) {
  (void)action;
  return 0;
}

int platform_window_position(int *x, int *y) {
  (void)x;
  (void)y;
  return 0;
}

void platform_open_url(const char *url) {
  int error = love_posix_open_url(url);
  if (error) {
    fprintf(stderr, "love.ui: cannot open link: %s\n", strerror(error));
  }
}
#endif

#ifdef _WIN32
const char *platform_media(const char *feature) {
  if (!strcmp(feature, "prefers-color-scheme")) {
    return zx_windows_prefers_dark(NULL) ? "dark" : "light";
  }
  if (!strcmp(feature, "prefers-reduced-motion")) {
    return zx_windows_prefers_reduced_motion() ? "reduce" : "no-preference";
  }
  return NULL;
}
#endif

#ifndef __ANDROID__
void platform_raise_window(void) {
}

int platform_window_visible(int visible) {
  (void)visible;
  return 0;
}

/* The game dispatches keys through ui_keypressed and ui_textinput.
   This poller only handles wake descriptors and never queues PlatformKey. */
int platform_key_pending(void) {
  return 0;
}

void platform_poll_with(int descriptor) {
  (void)descriptor;
}
#endif
