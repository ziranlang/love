#include "window_platform.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* love.window */

static int exclusive_type(ZxRuntime *r, ZxValue value) {
  char *name = love_string(r, &value, 1, 0, NULL, "fullscreen type");
  int exclusive = !strcmp(name, "exclusive") || !strcmp(name, "normal");
  int valid = exclusive || !strcmp(name, "desktop");
  free(name);
  if (!valid) {
    zx_error("Invalid fullscreen type");
  }
  return exclusive;
}

static const char *fullscreen_type(void) {
  return love_settings.fullscreen_exclusive ? "exclusive" : "desktop";
}

static int vsync_value(ZxRuntime *r, ZxValue value) {
  return value.type == ZX_BOOLEAN ? zlua_truth(value)
                                  : love_image_integer(r, &value, 1, 0, "setVSync");
}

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
  return zlua_pack(r, values, 2);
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
  if (!zlua_is_table(flags)) {
    return;
  }
  ZxValue value = love_field(r, flags, "resizable");
  if (!love_is_nil(value)) {
    love_settings.resizable = zlua_truth(value);
  }
  value = love_field(r, flags, "fullscreen");
  if (!love_is_nil(value)) {
    love_settings.fullscreen = zlua_truth(value);
  }
  double number;
  if (zlua_tonumber(r, love_field(r, flags, "minwidth"), &number)) {
    love_settings.min_width = (int)number;
  }
  if (zlua_tonumber(r, love_field(r, flags, "minheight"), &number)) {
    love_settings.min_height = (int)number;
  }
  if (zlua_tonumber(r, love_field(r, flags, "msaa"), &number)) {
    love_settings.msaa = (int)number;
  }
  value = love_field(r, flags, "vsync");
  if (!love_is_nil(value)) {
    love_settings.vsync = vsync_value(r, value);
  }
  value = love_field(r, flags, "fullscreentype");
  if (!love_is_nil(value)) {
    love_settings.fullscreen_exclusive = exclusive_type(r, value);
  }
}

LOVE_NATIVE(window_set_mode) {
  (void)self;
  int width = (int)love_number(r, args, n, 0, "setMode");
  int height = (int)love_number(r, args, n, 1, "setMode");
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
  ZxValue flags = zlua_table(r, 0, 8);
  zlua_table_set(r, flags, love_text(r, "resizable"),
                 zx_boolean(love_settings.resizable));
  zlua_table_set(r, flags, love_text(r, "fullscreen"),
                 zx_boolean(love_window_fullscreen()));
  zlua_table_set(r, flags, love_text(r, "fullscreentype"),
                 love_text(r, fullscreen_type()));
  zlua_table_set(r, flags, love_text(r, "vsync"), zx_number(love_settings.vsync));
  zlua_table_set(r, flags, love_text(r, "msaa"), zx_number(love_settings.msaa));
  zlua_table_set(r, flags, love_text(r, "minwidth"),
                 zx_number(love_settings.min_width));
  zlua_table_set(r, flags, love_text(r, "minheight"),
                 zx_number(love_settings.min_height));
  int width, height;
  love_window_size(&width, &height);
  ZxValue values[] = {zx_number(width), zx_number(height), flags};
  return zlua_pack(r, values, 3);
}

LOVE_NATIVE(window_set_fullscreen) {
  int enabled = love_boolean(args, n, 0, 0);
  ZxValue type = love_argument(args, n, 1);
  int before_type = love_settings.fullscreen_exclusive;
  if (!love_is_nil(type)) {
    love_settings.fullscreen_exclusive = exclusive_type(r, type);
  }
  if (love_window_is_open() && !love_window_set_fullscreen(enabled)) {
    love_settings.fullscreen_exclusive = before_type;
    return zx_boolean(0);
  }
  love_settings.fullscreen = enabled;
  return zx_boolean(1);
}

LOVE_NATIVE(window_get_fullscreen) {
  (void)self;
  (void)args;
  (void)n;
  ZxValue values[] = {zx_boolean(love_window_fullscreen()),
                      love_text(r, fullscreen_type())};
  return zlua_pack(r, values, 2);
}

static int display_index(ZxRuntime *r, const ZxValue *args, size_t n, size_t i) {
  love_boot(r);
  if (love_is_nil(love_argument(args, n, i))) {
    int x, y;
    return love_platform_get_position(&x, &y);
  }
  int index = love_image_integer(r, args, n, i, "display index");
  if (index < 1 || index > love_platform_display_count()) {
    zx_error("Invalid display index");
  }
  return index - 1;
}

static LoveDisplay window_display(ZxRuntime *r, const ZxValue *args, size_t n) {
  LoveDisplay display = {0};
  if (!love_platform_display(display_index(r, args, n, 0), &display)) {
    zx_error("Could not query display");
  }
  return display;
}

LOVE_NATIVE(window_get_desktop_dimensions) {
  LoveDisplay display = window_display(r, args, n);
  ZxValue values[] = {zx_number(display.width), zx_number(display.height)};
  return zlua_pack(r, values, 2);
}

LOVE_NATIVE(window_get_display_count) {
  love_boot(r);
  return zx_number(love_platform_display_count());
}

LOVE_NATIVE(window_get_display_name) {
  LoveDisplay display = window_display(r, args, n);
  return love_text(r, display.name);
}

LOVE_NATIVE(window_get_display_orientation) {
  const char *const names[] = {"unknown", "landscape", "landscapeflipped", "portrait",
                               "portraitflipped"};
  LoveDisplay display = window_display(r, args, n);
  return love_text(r, names[display.orientation]);
}

LOVE_NATIVE(window_get_fullscreen_modes) {
  LoveDisplayMode *modes = NULL;
  int count = love_platform_modes(display_index(r, args, n, 0), &modes);
  ZxValue list = zlua_table(r, count, 0);
  ZxValue item = zx_void();
  ZxValue roots_values[] = {list, item};
  ZxRoots roots = {r->roots, roots_values, 2};
  r->roots = &roots;
  for (int i = 0; i < count; i++) {
    roots_values[1] = zlua_table(r, 0, 2);
    zlua_table_set(r, roots_values[1], love_text(r, "width"),
                   zx_number(modes[i].width));
    zlua_table_set(r, roots_values[1], love_text(r, "height"),
                   zx_number(modes[i].height));
    zlua_table_set(r, list, zx_number(i + 1), roots_values[1]);
  }
  free(modes);
  r->roots = roots.parent;
  return list;
}

LOVE_NATIVE(window_set_position) {
  int x = love_image_integer(r, args, n, 0, "setPosition");
  int y = love_image_integer(r, args, n, 1, "setPosition");
  love_platform_move(x, y, display_index(r, args, n, 2));
  return love_nothing(r);
}

LOVE_NATIVE(window_get_position) {
  int x = 0, y = 0;
  int index = love_platform_get_position(&x, &y);
  ZxValue result[] = {zx_number(x), zx_number(y), zx_number(index + 1)};
  return zlua_pack(r, result, 3);
}

LOVE_NATIVE(window_set_icon) {
  LoveImageData *data = love_check(args, n, 0, &love_image_data_class, "setIcon");
  love_boot(r);
  if (data->rgba16) {
    zx_error("setIcon only accepts 32-bit RGBA images");
  }
  if (!love_platform_icon(data)) {
    return zx_boolean(0);
  }
  love_set_registry(r, "window_icon", args[0]);
  return zx_boolean(1);
}

LOVE_NATIVE(window_get_icon) {
  return love_registry(r, "window_icon");
}

#define GET_STATE(name, kind)                                                          \
  LOVE_NATIVE(name) {                                                                  \
    return zx_boolean(love_platform_get_state(kind));                                  \
  }
GET_STATE(window_has_mouse_focus, WINDOW_MOUSE_FOCUS)
GET_STATE(window_is_visible, WINDOW_VISIBLE)
GET_STATE(window_is_maximized, WINDOW_MAXIMIZED)
GET_STATE(window_is_minimized, WINDOW_MINIMIZED)
GET_STATE(window_is_display_sleep_enabled, WINDOW_SLEEP_ENABLED)
#undef GET_STATE

#define SET_STATE(name, kind)                                                          \
  LOVE_NATIVE(name) {                                                                  \
    love_platform_set_state(kind, 0);                                                  \
    return love_nothing(r);                                                            \
  }
SET_STATE(window_maximize, WINDOW_MAXIMIZE)
SET_STATE(window_minimize, WINDOW_MINIMIZE)
SET_STATE(window_restore, WINDOW_RESTORE)
#undef SET_STATE

LOVE_NATIVE(window_request_attention) {
  love_platform_set_state(WINDOW_ATTENTION, love_boolean(args, n, 0, 0));
  return love_nothing(r);
}

LOVE_NATIVE(window_set_display_sleep_enabled) {
  love_platform_set_state(WINDOW_SLEEP, love_boolean(args, n, 0, 1));
  return love_nothing(r);
}

LOVE_NATIVE(window_set_vsync) {
  int vsync = vsync_value(r, love_argument(args, n, 0));
  love_boot(r);
  if (love_platform_set_state(WINDOW_VSYNC, vsync)) {
    love_settings.vsync = vsync;
  }
  return love_nothing(r);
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
  return zlua_pack(r, values, 4);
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
  enum { MAX_BUTTONS = 24 };

  static const char *const names[] = {"info", "warning", "error"};
  ZxValue options = love_argument(args, n, 2);
  int custom = zlua_is_table(options);
  size_t count = custom ? zlua_table_length(options) : 1;
  if (count < 1 || count > MAX_BUTTONS) {
    zx_error("Invalid number of message box buttons");
  }
  ZxValue type = love_argument(args, n, custom ? 3 : 2);
  int kind = MESSAGE_INFO;
  if (!love_is_nil(type)) {
    char *name = love_string(r, &type, 1, 0, NULL, "showMessageBox type");
    while (kind < 3 && strcmp(name, names[kind])) {
      kind++;
    }
    free(name);
    if (kind == 3) {
      zx_error("Invalid message box type");
    }
  }
  int enter = 0, escape = (int)count - 1;
  const char *buttons[MAX_BUTTONS] = {"OK"};
  if (custom) {
    ZxValue default_enter = love_field(r, options, "enterbutton");
    ZxValue default_escape = love_field(r, options, "escapebutton");
    enter = love_is_nil(default_enter)
                ? 0
                : love_image_integer(r, &default_enter, 1, 0, "enterbutton") - 1;
    escape = love_is_nil(default_escape)
                 ? escape
                 : love_image_integer(r, &default_escape, 1, 0, "escapebutton") - 1;
    if (enter < -1 || escape < -1 || enter >= (int)count || escape >= (int)count) {
      zx_error("Invalid message box default button");
    }
    for (size_t i = 0; i < count; i++) {
      ZxValue button = zlua_table_get(options, zx_number(i + 1));
      if (button.type != ZX_STRING) {
        zx_error("Message box buttons must be strings");
      }
    }
  }
  char *title = love_string(r, args, n, 0, NULL, "showMessageBox");
  char *message = love_string(r, args, n, 1, NULL, "showMessageBox");
  if (custom) {
    for (size_t i = 0; i < count; i++) {
      ZxValue button = zlua_table_get(options, zx_number(i + 1));
      buttons[i] = love_string(r, &button, 1, 0, NULL, "showMessageBox button");
    }
  }
  int result = love_platform_message(title, message, buttons, (int)count, enter, escape,
                                     kind, love_boolean(args, n, custom ? 4 : 3, 1));
  if (custom) {
    for (size_t i = 0; i < count; i++) {
      free((char *)buttons[i]);
    }
  }
  free(title);
  free(message);
  return custom ? zx_number(result + 1) : zx_boolean(result >= 0);
}

static ZxValue convert_pixels(ZxRuntime *r, const ZxValue *args, size_t n,
                              double factor) {
  ZxValue out[2];
  size_t count = n == 1 ? 1 : 2;
  for (size_t i = 0; i < count; i++) {
    out[i] = zx_number(love_number(r, args, n, i, "pixels") * factor);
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
    {"window", "setVSync", window_set_vsync},
    {"window", "getDisplayCount", window_get_display_count},
    {"window", "getDisplayName", window_get_display_name},
    {"window", "getDisplayOrientation", window_get_display_orientation},
    {"window", "getFullscreenModes", window_get_fullscreen_modes},
    {"window", "setPosition", window_set_position},
    {"window", "getPosition", window_get_position},
    {"window", "setIcon", window_set_icon},
    {"window", "getIcon", window_get_icon},
    {"window", "hasMouseFocus", window_has_mouse_focus},
    {"window", "isVisible", window_is_visible},
    {"window", "isMaximized", window_is_maximized},
    {"window", "isMinimized", window_is_minimized},
    {"window", "maximize", window_maximize},
    {"window", "minimize", window_minimize},
    {"window", "restore", window_restore},
    {"window", "requestAttention", window_request_attention},
    {"window", "setDisplaySleepEnabled", window_set_display_sleep_enabled},
    {"window", "isDisplaySleepEnabled", window_is_display_sleep_enabled},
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
