#include "love.h"
#ifndef __ANDROID__
#include "window_platform.h"
#endif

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
  return zlua_pack(r, values, 2);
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

static void warp_mouse(ZxRuntime *r, int x, int y) {
  love_boot(r);
#ifndef __ANDROID__
  if (love_platform_warp(x, y)) {
    love_mouse_set_position(x, y);
  }
#endif
}

LOVE_NATIVE(set_position) {
  int x = love_image_integer(r, args, n, 0, "setPosition");
  int y = love_image_integer(r, args, n, 1, "setPosition");
  warp_mouse(r, x, y);
  return love_nothing(r);
}

LOVE_NATIVE(set_x) {
  warp_mouse(r, love_image_integer(r, args, n, 0, "setX"), (int)mouse_y);
  return love_nothing(r);
}

LOVE_NATIVE(set_y) {
  warp_mouse(r, (int)mouse_x, love_image_integer(r, args, n, 0, "setY"));
  return love_nothing(r);
}

LOVE_NATIVE(is_down) {
  (void)r;
  (void)self;
  for (size_t i = 0; i < n; i++) {
    int button = (int)love_number(r, args, n, i, "isDown");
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
  if (zlua_truth(love_registry(r, "love.deprecations"))) {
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

typedef struct {
  LoveImageData data;
  int x, y;
} ImageCursor;

static void image_cursor_free(void *object) {
  ImageCursor *cursor = object;
  free(cursor->data.pixels);
  free(cursor);
}

static const ZxClass image_cursor = {.name = "Cursor", .finalize = image_cursor_free};

LOVE_NATIVE(cursor_get_type) {
  (void)self;
  (void)args;
  (void)n;
  if (zx_userdata_data(love_argument(args, n, 0), &image_cursor)) {
    return love_text(r, "image");
  }
  const char *const *type = love_check(args, n, 0, &system_cursor, "getType");
  return love_text(r, *type);
}

LOVE_NATIVE(cursor_type) {
  return love_text(r, "Cursor");
}

LOVE_NATIVE(cursor_type_of) {
  char *type = love_string(r, args, n, 1, NULL, "typeOf");
  int match = !strcmp(type, "Cursor") || !strcmp(type, "Object");
  free(type);
  return zx_boolean(match);
}

static const LoveFunction cursor_methods[] = {{NULL, "type", cursor_type},
                                              {NULL, "typeOf", cursor_type_of},
                                              {NULL, "getType", cursor_get_type},
                                              {NULL, NULL, NULL}};

LOVE_NATIVE(new_cursor) {
  ZxValue source = love_argument(args, n, 0);
  int x = love_is_nil(love_argument(args, n, 1))
              ? 0
              : love_image_integer(r, args, n, 1, "newCursor");
  int y = love_is_nil(love_argument(args, n, 2))
              ? 0
              : love_image_integer(r, args, n, 2, "newCursor");
  LoveImageData *data = zx_userdata_data(source, &love_image_data_class);
  if (!data) {
    ZxValue image = love_field(r, love_table(r), "image");
    source = zlua_call(r, 0, love_field(r, image, "newImageData"), &source, 1);
    data = love_check(&source, 1, 0, &love_image_data_class, "newCursor");
  }
  if (x < 0 || y < 0 || x >= data->width || y >= data->height) {
    zx_error("Invalid cursor hotspot");
  }
  ImageCursor *cursor = calloc(1, sizeof *cursor);
  size_t size = (size_t)data->width * data->height * 4;
  unsigned char *pixels = malloc(size);
  if (!cursor || !pixels) {
    free(cursor);
    free(pixels);
    zx_error("Could not allocate cursor image");
  }
  love_image_rgba8(pixels, data);
  *cursor = (ImageCursor){
      .data = {.width = data->width, .height = data->height, .pixels = pixels},
      .x = x,
      .y = y};
  return love_object(r, &image_cursor, cursor, "love.cursor.methods", cursor_methods);
}

LOVE_NATIVE(get_system_cursor) {
  (void)self;
  size_t length;
  char *name = love_string(r, args, n, 0, &length, "getSystemCursor");
  for (size_t index = 0; index < sizeof system_names / sizeof *system_names; index++) {
    const char *type = system_names[index];
    if (strlen(type) == length && memcmp(type, name, length) == 0) {
      free(name);
      ZxValue cache = love_registry(r, "love.mouse.systemCursors");
      if (cache.type != ZX_ARRAY) {
        cache = zx_array(r, NULL, 0);
        love_set_registry(r, "love.mouse.systemCursors", cache);
      }
      ZxValue cursor =
          index < cache.heap->length ? cache.heap->items[index] : zx_void();
      if (love_is_nil(cursor)) {
        cursor = love_object(r, &system_cursor, (void *)&system_names[index],
                             "love.cursor.methods", cursor_methods);
        zx_set(r, cache, zx_number(index), cursor);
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
  ImageCursor *custom = zx_userdata_data(value, &image_cursor);
  int index = -1;
  love_boot(r);
  if (custom) {
    if (!love_platform_cursor(&custom->data, custom->x, custom->y)) {
      zx_error("Could not create native cursor image");
    }
  } else {
    if (!love_is_nil(value)) {
      const char *const *type = love_check(args, n, 0, &system_cursor, "setCursor");
      index = (int)(type - system_names);
    }
    love_window_set_cursor(index);
  }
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
    {"mouse", "setPosition", set_position},
    {"mouse", "setX", set_x},
    {"mouse", "setY", set_y},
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
    {"mouse", "newCursor", new_cursor},
    {"mouse", "getSystemCursor", get_system_cursor},
    {"mouse", "setCursor", set_cursor},
    {"mouse", "getCursor", get_cursor},
#endif
    {NULL, NULL, NULL}};
