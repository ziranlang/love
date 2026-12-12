#include "love.h"

#include <stdio.h>
#include <stdlib.h>

/* love.window */

LOVE_NATIVE(window_set_title) {
  (void)self;
  char *title = love_string(r, args, n, 0, NULL, "setTitle");
  snprintf(love_settings.title, sizeof love_settings.title, "%s", title);
  love_window_set_title(title);
  free(title);
  return love_nothing(r);
}

LOVE_NATIVE(window_get_title) {
  (void)self;
  (void)args;
  (void)n;
  return love_text(r, love_settings.title);
}

LOVE_NATIVE(window_get_dimensions) {
  (void)self;
  (void)args;
  (void)n;
  love_boot(r);
  int width, height;
  love_window_size(&width, &height);
  ZxValue values[] = {zx_number(width), zx_number(height)};
  return zx_lua_pack(r, values, 2);
}

LOVE_NATIVE(window_get_width) {
  (void)self;
  (void)args;
  (void)n;
  love_boot(r);
  int width, height;
  love_window_size(&width, &height);
  return zx_number(width);
}

LOVE_NATIVE(window_get_height) {
  (void)self;
  (void)args;
  (void)n;
  love_boot(r);
  int width, height;
  love_window_size(&width, &height);
  return zx_number(height);
}

static void apply_flags(ZxRuntime *r, ZxValue flags) {
  if (flags.type != ZX_TABLE) {
    return;
  }
  ZxValue value = love_field(r, flags, "resizable");
  if (!love_is_nil(value)) {
    love_settings.resizable = zx_lua_truth(value);
  }
  value = love_field(r, flags, "fullscreen");
  if (!love_is_nil(value)) {
    love_settings.fullscreen = zx_lua_truth(value);
  }
  double number;
  if (zx_lua_tonumber(love_field(r, flags, "minwidth"), &number)) {
    love_settings.min_width = (int)number;
  }
  if (zx_lua_tonumber(love_field(r, flags, "minheight"), &number)) {
    love_settings.min_height = (int)number;
  }
  if (zx_lua_tonumber(love_field(r, flags, "msaa"), &number)) {
    love_settings.msaa = (int)number;
  }
  value = love_field(r, flags, "vsync");
  if (!love_is_nil(value)) {
    love_settings.vsync =
        zx_lua_truth(value) && !(value.type == ZX_NUMBER && value.number == 0);
  }
}

LOVE_NATIVE(window_set_mode) {
  (void)self;
  int width = (int)love_number(args, n, 0, "setMode");
  int height = (int)love_number(args, n, 1, "setMode");
  apply_flags(r, love_argument(args, n, 2));
  love_settings.width = width;
  love_settings.height = height;
  if (!love_booted) {
    love_booted = 1;
    if (!love_window_open(&love_settings)) {
      zx_error("love: could not open a window");
    }
    love_window_size(&width, &height);
    love_graphics_start(width, height);
  } else {
    love_window_set_size(width, height, &love_settings);
  }
  return zx_boolean(1);
}

LOVE_NATIVE(window_get_mode) {
  (void)self;
  (void)args;
  (void)n;
  love_boot(r);
  ZxValue flags = zx_table(r, 0, 8);
  zx_table_set(r, flags, love_text(r, "resizable"),
               zx_boolean(love_settings.resizable));
  zx_table_set(r, flags, love_text(r, "fullscreen"),
               zx_boolean(love_window_fullscreen()));
  zx_table_set(r, flags, love_text(r, "vsync"), zx_number(love_settings.vsync));
  zx_table_set(r, flags, love_text(r, "msaa"), zx_number(love_settings.msaa));
  zx_table_set(r, flags, love_text(r, "minwidth"), zx_number(love_settings.min_width));
  zx_table_set(r, flags, love_text(r, "minheight"),
               zx_number(love_settings.min_height));
  int width, height;
  love_window_size(&width, &height);
  ZxValue values[] = {zx_number(width), zx_number(height), flags};
  return zx_lua_pack(r, values, 3);
}

LOVE_NATIVE(window_set_fullscreen) {
  (void)self;
  love_settings.fullscreen = love_boolean(args, n, 0, 0);
  return zx_boolean(!love_window_is_open() ||
                    love_window_set_fullscreen(love_settings.fullscreen));
}

LOVE_NATIVE(window_get_fullscreen) {
  (void)self;
  (void)args;
  (void)n;
  ZxValue values[] = {zx_boolean(love_window_fullscreen()), love_text(r, "desktop")};
  return zx_lua_pack(r, values, 2);
}

LOVE_NATIVE(window_get_desktop_dimensions) {
  (void)self;
  (void)args;
  (void)n;
  love_boot(r);
  int width, height;
  love_window_desktop_size(&width, &height);
  ZxValue values[] = {zx_number(width), zx_number(height)};
  return zx_lua_pack(r, values, 2);
}

LOVE_NATIVE(window_has_focus) {
  (void)r;
  (void)self;
  (void)args;
  (void)n;
  return zx_boolean(love_window_has_focus());
}

LOVE_NATIVE(window_is_open) {
  (void)r;
  (void)self;
  (void)args;
  (void)n;
  return zx_boolean(love_window_is_open());
}

/* Desktop windows have no system bars or on-screen keyboard over them. */
LOVE_NATIVE(window_get_safe_area) {
  (void)self;
  (void)args;
  (void)n;
  int width, height;
  love_window_size(&width, &height);
  ZxValue values[] = {zx_number(0), zx_number(0), zx_number(width), zx_number(height)};
  return zx_lua_pack(r, values, 4);
}

LOVE_NATIVE(window_get_dpi_scale) {
  (void)r;
  (void)self;
  (void)args;
  (void)n;
  return zx_number(1);
}

LOVE_NATIVE(window_close) {
  (void)self;
  (void)args;
  (void)n;
  love_window_close();
  return love_nothing(r);
}

LOVE_NATIVE(window_show_message_box) {
  (void)self;
  char *title = love_string(r, args, n, 0, NULL, "showMessageBox");
  char *message = love_string(r, args, n, 1, NULL, "showMessageBox");
  love_window_message_box(title, message);
  free(title);
  free(message);
  return zx_boolean(1);
}

static ZxValue convert_pixels(ZxRuntime *r, const ZxValue *args, size_t n,
                              double factor) {
  ZxValue out[2];
  size_t count = n == 1 ? 1 : 2;
  for (size_t i = 0; i < count; i++) {
    out[i] = zx_number(love_number(args, n, i, "pixels") * factor);
  }
  return love_values(r, out, count);
}

LOVE_NATIVE(to_pixels) {
  return convert_pixels(r, args, n, love_graphics_dpi());
}

LOVE_NATIVE(from_pixels) {
  return convert_pixels(r, args, n, 1.0 / love_graphics_dpi());
}

LOVE_NATIVE(get_vsync) {
  return zx_number(love_settings.vsync);
}

const LoveFunction love_window_functions[] = {
    {"window", "toPixels", to_pixels},
    {"window", "fromPixels", from_pixels},
    {"window", "getVSync", get_vsync},
    {"window", "setTitle", window_set_title},
    {"window", "getTitle", window_get_title},
    {"window", "getDimensions", window_get_dimensions},
    {"window", "getWidth", window_get_width},
    {"window", "getHeight", window_get_height},
    {"window", "setMode", window_set_mode},
    {"window", "updateMode", window_set_mode},
    {"window", "getMode", window_get_mode},
    {"window", "setFullscreen", window_set_fullscreen},
    {"window", "getFullscreen", window_get_fullscreen},
    {"window", "getDesktopDimensions", window_get_desktop_dimensions},
    {"window", "hasFocus", window_has_focus},
    {"window", "isOpen", window_is_open},
    {"window", "getDPIScale", window_get_dpi_scale},
    {"window", "getSafeArea", window_get_safe_area},
    {"window", "close", window_close},
    {"window", "showMessageBox", window_show_message_box},
    {NULL, NULL, NULL}};
