#include "love.h"

static double mouse_x, mouse_y;
static int buttons[16], visible = 1;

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
  return love_nothing(r);
}

LOVE_NATIVE(is_visible) {
  (void)r;
  (void)self;
  (void)args;
  (void)n;
  return zx_boolean(visible);
}

LOVE_NATIVE(ignore) {
  (void)self;
  (void)args;
  (void)n;
  return love_nothing(r);
}

LOVE_NATIVE(is_cursor_supported) {
  (void)r;
  (void)self;
  (void)args;
  (void)n;
  return zx_boolean(0);
}

const LoveFunction love_mouse_functions[] = {
    {"mouse", "getPosition", get_position},
    {"mouse", "getX", get_x},
    {"mouse", "getY", get_y},
    {"mouse", "isDown", is_down},
    {"mouse", "setVisible", set_visible},
    {"mouse", "isVisible", is_visible},
    {"mouse", "setGrabbed", ignore},
    {"mouse", "setRelativeMode", ignore},
    {"mouse", "isCursorSupported", is_cursor_supported},
    {NULL, NULL, NULL}};
