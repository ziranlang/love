#include "love.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static double mouse_x, mouse_y;
static int buttons[16], visible = 1;
static int grabbed, relative;

void love_mouse_set_position(double x, double y) {
  mouse_x = x;
  mouse_y = y;
}

void love_mouse_set_button(int button, int down) {
  if (button > 0 && button < 16) {
    buttons[button] = down;
  }
}

double love_mouse_x(void) {
  return mouse_x;
}

double love_mouse_y(void) {
  return mouse_y;
}

LOVE_NATIVE(get_position) {
  (void)self;
  (void)args;
  (void)n;
  ZxValue values[] = {zx_number(mouse_x), zx_number(mouse_y)};
  return zx_lua_pack(r, values, 2);
}

LOVE_NATIVE(get_x) {
  (void)r;
  (void)self;
  (void)args;
  (void)n;
  return zx_number(mouse_x);
}

LOVE_NATIVE(get_y) {
  (void)r;
  (void)self;
  (void)args;
  (void)n;
  return zx_number(mouse_y);
}

LOVE_NATIVE(is_down) {
  (void)r;
  (void)self;
  for (size_t i = 0; i < n; i++) {
    int button = (int)love_number(args, n, i, "isDown");
    if (button > 0 && button < 16 && buttons[button]) {
      return zx_boolean(1);
    }
  }
  return zx_boolean(0);
}

LOVE_NATIVE(set_visible) {
  (void)self;
  visible = love_boolean(args, n, 0, 1);
#ifndef __ANDROID__
  love_window_cursor_visible(visible);
#endif
  return love_nothing(r);
}

LOVE_NATIVE(is_visible) {
  (void)r;
  (void)self;
  (void)args;
  (void)n;
  return zx_boolean(visible);
}

/* The desktop confines the pointer to the window; the browser uses pointer
   lock for the same guarantee. */
LOVE_NATIVE(set_grabbed) {
  (void)self;
  grabbed = love_boolean(args, n, 0, 0);
  love_window_mouse_constraint(grabbed, relative);
  return love_nothing(r);
}

LOVE_NATIVE(get_grabbed) {
  (void)r;
  (void)self;
  (void)args;
  (void)n;
  return zx_boolean(grabbed);
}

LOVE_NATIVE(legacy_grabbed) {
  if (zx_lua_truth(love_registry(r, "love.deprecations"))) {
    fputs("love.mouse.getGrabbed is deprecated. Use isGrabbed.\n", stderr);
  }
  return get_grabbed(r, self, args, n);
}

LOVE_NATIVE(is_grab_supported) {
  (void)r;
  (void)self;
  (void)args;
  (void)n;
#ifdef __ANDROID__
  return zx_boolean(0);
#else
  return zx_boolean(1);
#endif
}

/* Relative mode reports unbounded deltas: the desktop keeps the cursor
   recentered, the browser locks it and reads movement deltas. */
LOVE_NATIVE(set_relative_mode) {
  (void)self;
  relative = love_boolean(args, n, 0, 0);
  love_window_mouse_constraint(grabbed, relative);
  return love_nothing(r);
}

LOVE_NATIVE(get_relative_mode) {
  (void)r;
  (void)self;
  (void)args;
  (void)n;
  return zx_boolean(relative);
}

LOVE_NATIVE(is_relative_supported) {
  (void)r;
  (void)self;
  (void)args;
  (void)n;
#ifdef __ANDROID__
  return zx_boolean(0);
#else
  return zx_boolean(1);
#endif
}

LOVE_NATIVE(is_cursor_supported) {
  (void)r;
  (void)self;
  (void)args;
  (void)n;
#ifdef __ANDROID__
  return zx_boolean(0);
#else
  return zx_boolean(1);
#endif
}

#ifndef __ANDROID__
static const char *const system_names[] = {
    "arrow",    "ibeam",  "wait",   "crosshair", "waitarrow", "sizenwse",
    "sizenesw", "sizewe", "sizens", "sizeall",   "no",        "hand",
};

static const ZxClass system_cursor = {.name = "Cursor"};

LOVE_NATIVE(cursor_get_type) {
  (void)self;
  (void)args;
  (void)n;
  const char *const *type = love_check(args, n, 0, &system_cursor, "getType");
  return love_text(r, *type);
}

static const LoveFunction cursor_methods[] = {{NULL, "getType", cursor_get_type},
                                              {NULL, NULL, NULL}};

LOVE_NATIVE(get_system_cursor) {
  (void)self;
  size_t length;
  char *name = love_string(r, args, n, 0, &length, "getSystemCursor");
  for (size_t index = 0; index < sizeof system_names / sizeof *system_names; index++) {
    const char *type = system_names[index];
    if (strlen(type) == length && memcmp(type, name, length) == 0) {
      free(name);
      ZxValue cache = love_registry(r, "love.mouse.systemCursors");
      if (cache.type != ZX_TABLE) {
        cache = zx_table(r, 0, 12);
        love_set_registry(r, "love.mouse.systemCursors", cache);
      }
      ZxValue key = zx_number((double)index + 1);
      ZxValue cursor = zx_table_get(cache, key);
      if (love_is_nil(cursor)) {
        cursor = love_object(r, &system_cursor, (void *)&system_names[index],
                             "love.cursor.methods", cursor_methods);
        zx_table_set(r, cache, key, cursor);
      }
      return cursor;
    }
  }
  free(name);
  zx_error("invalid system cursor type");
  return love_nothing(r);
}

LOVE_NATIVE(set_cursor) {
  (void)self;
  ZxValue value = love_argument(args, n, 0);
  int index = -1;
  if (!love_is_nil(value)) {
    const char *const *type = love_check(args, n, 0, &system_cursor, "setCursor");
    index = (int)(type - system_names);
  }
  love_window_set_cursor(index);
  love_set_registry(r, "love.mouse.cursor", value);
  return love_nothing(r);
}

LOVE_NATIVE(get_cursor) {
  (void)self;
  (void)args;
  (void)n;
  return love_registry(r, "love.mouse.cursor");
}
#endif

const LoveFunction love_mouse_functions[] = {
    {"mouse", "getPosition", get_position},
    {"mouse", "getX", get_x},
    {"mouse", "getY", get_y},
    {"mouse", "isDown", is_down},
    {"mouse", "setVisible", set_visible},
    {"mouse", "isVisible", is_visible},
    {"mouse", "setGrabbed", set_grabbed},
    {"mouse", "getGrabbed", legacy_grabbed},
    {"mouse", "isGrabbed", get_grabbed},
    {"mouse", "isGrabSupported", is_grab_supported},
    {"mouse", "setRelativeMode", set_relative_mode},
    {"mouse", "getRelativeMode", get_relative_mode},
    {"mouse", "isRelativeSupported", is_relative_supported},
    {"mouse", "isCursorSupported", is_cursor_supported},
#ifndef __ANDROID__
    {"mouse", "getSystemCursor", get_system_cursor},
    {"mouse", "setCursor", set_cursor},
    {"mouse", "getCursor", get_cursor},
#endif
    {NULL, NULL, NULL}};
