#include "love_ui.h"
#include "zx/ui/builder.h"
#include "zx/ui/internal.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

/* love.ui shows one Ziran view inside the game: a TSX, Lua or C module's
   element tree, laid out by the UI core and painted into the game's own
   window. The game decides where it appears and passes its input on. */

void zx_data_prepare(ZxRuntime *);

enum { TOUCH_SLOP = 8 };

static ZxRuntime *runtime;
static ZxValue saved_root;
static int shown, area_x, area_y, area_w, area_h, keyboard_shown;
static unsigned long pending_key;

/* Touch input: a tap clicks, a drag scrolls and keeps its momentum. */
static int touching, dragging, captured, touch_x, touch_y, last_y;
static double velocity, last_time, fling_at;

static ZxValue view_root(ZxRuntime *r, ZxValue view) {
  ZxUiProperty props[] = {{"w", zx_number(area_w > 0 ? area_w : 320)},
                          {"h", zx_number(area_h > 0 ? area_h : 240)},
                          {"title", zx_utf8(r, "")}};
  return zx_ui_element(r, "window", props, 3, &view, 1);
}

static int inside(double x, double y) {
  return x >= area_x && y >= area_y && x < area_x + area_w && y < area_y + area_h;
}

static int local_x(double x) {
  return (int)floor(x) - area_x;
}

static int local_y(double y) {
  return (int)floor(y) - area_y;
}

static void require_open(const char *function) {
  if (!shown) {
    zx_error("love.ui.%s: no view is open", function);
  }
}

static void close_view(void);

LOVE_NATIVE_VALUES(ui_open) {
  (void)self;
  ZxValue view = love_argument(args, n, 0);
  if (love_is_nil(view)) {
    zx_error("bad argument #1 to 'open' (view expected, got no value)");
  }
  unsigned char *face = NULL;
  size_t length = 0;
  if (!love_is_nil(love_argument(args, n, 1))) {
    char *path = love_string(r, args, n, 1, NULL, "open");
    face = love_read_for(r, path, &length);
    free(path);
    if (!face) {
      zx_error("love.ui.open: could not read the view font");
    }
  }
  close_view();
  if (face) {
    love_font_set_ui_face(face, length);
  }
  runtime = r;
  saved_root = r->root;
  r->root = view_root(r, view);
  shown = 1;
  zx_ui_open(r);
  return love_nothing(r);
}

static void close_view(void) {
  if (!shown) {
    return;
  }
  zx_ui_close();
  love_font_set_ui_face(NULL, 0);
  runtime->root = saved_root;
  shown = touching = dragging = captured = 0;
  velocity = 0;
  pending_key = 0;
  if (keyboard_shown) {
    keyboard_shown = 0;
    love_window_text_input(0);
  }
}

LOVE_NATIVE(ui_close) {
  (void)self;
  (void)args;
  (void)n;
  close_view();
  return love_nothing(r);
}

LOVE_NATIVE(ui_is_open) {
  (void)r;
  (void)self;
  (void)args;
  (void)n;
  return zx_boolean(shown);
}

static void fling(double now) {
  if (touching || fabs(velocity) < 20) {
    velocity = 0;
    return;
  }
  double elapsed = fmin(now - fling_at, 0.05);
  fling_at = now;
  int step = (int)lround(velocity * elapsed);
  if (step) {
    zx_ui_scroll_delta(0, step);
  }
  velocity *= pow(0.05, elapsed);
}

/* The keyboard that the focused field asks for with inputmode or its type. */
static int field_keyboard(void) {
  static const struct {
    const char *name;
    int keyboard;
  } kinds[] = {
      {"none", LOVE_KEYBOARD_NONE},       {"numeric", LOVE_KEYBOARD_DIGITS},
      {"decimal", LOVE_KEYBOARD_DECIMAL}, {"tel", LOVE_KEYBOARD_PHONE},
      {"email", LOVE_KEYBOARD_EMAIL},     {"url", LOVE_KEYBOARD_URL},
      {"number", LOVE_KEYBOARD_DECIMAL},
  };

  const Node *field = zx_ui.focused_input ? zx_ui_input_node() : NULL;
  if (!field) {
    return LOVE_KEYBOARD_NONE;
  }
  const int keys[] = {SEM_INPUTMODE, SEM_TYPE};
  for (size_t i = 0; i < 2; i++) {
    const char *asked = zx_ui_node_string(field, keys[i]);
    for (size_t j = 0; j < sizeof kinds / sizeof *kinds; j++) {
      if (!strcmp(asked, kinds[j].name)) {
        return kinds[j].keyboard;
      }
    }
  }
  return LOVE_KEYBOARD_TEXT;
}

/* Draws the view in a rectangle of the window, after advancing its
   animations and frame callbacks. */
LOVE_NATIVE(ui_draw) {
  (void)self;
  require_open("draw");
  int x = (int)floor(love_number(r, args, n, 0, "draw"));
  int y = (int)floor(love_number(r, args, n, 1, "draw"));
  int w = (int)floor(love_number(r, args, n, 2, "draw"));
  int h = (int)floor(love_number(r, args, n, 3, "draw"));
  if (w <= 0 || h <= 0) {
    return zx_boolean(0);
  }
  area_x = x;
  area_y = y;
  if (w != area_w || h != area_h) {
    area_w = w;
    area_h = h;
    zx_ui_resize(w, h);
  }
  double now = zx_frame_clock();
  fling(now / 1000.0);
  int event = platform_poll(0, NULL, NULL, NULL, NULL, 0);
  if ((event & PlatformWake) || zx_ui_frame_delay(0) >= 0) {
    zx_ui_frame(now);
  }
  if (!shown) {
    return zx_boolean(0);
  }
  int keyboard = field_keyboard();
  if (keyboard != keyboard_shown) {
    keyboard_shown = keyboard;
    love_window_text_input(keyboard);
  }
  love_ui_paint(&zx_ui.bundle->scene, x, y, w, h);
  return zx_boolean(zx_ui.bundle->scene.cursor == CURSOR_POINTER);
}

LOVE_NATIVE(ui_mousepressed) {
  (void)self;
  require_open("mousepressed");
  double x = love_number(r, args, n, 0, "mousepressed");
  double y = love_number(r, args, n, 1, "mousepressed");
  int button = (int)love_optional(r, args, n, 2, 1, "mousepressed");
  int touch = love_boolean(args, n, 3, 0);
  if (!inside(x, y) && !zx_ui.dropdown.open && !zx_ui.popovers.count) {
    return zx_boolean(0);
  }
  if (touch) {
    touching = 1;
    dragging = 0;
    velocity = 0;
    touch_x = local_x(x);
    touch_y = last_y = local_y(y);
    last_time = zx_frame_clock() / 1000.0;
    captured = zx_ui_pointer_down(touch_x, touch_y, "touch");
  } else if (button == 2) {
    zx_ui_context_menu(local_x(x), local_y(y));
  } else if (button == 1) {
    zx_ui_press(local_x(x), local_y(y), "mouse");
  }
  return zx_boolean(1);
}

LOVE_NATIVE(ui_mousemoved) {
  (void)self;
  require_open("mousemoved");
  double x = love_number(r, args, n, 0, "mousemoved");
  double y = love_number(r, args, n, 1, "mousemoved");
  int touch = love_boolean(args, n, 4, 0);
  int lx = local_x(x), ly = local_y(y);
  if (touch && touching && !captured) {
    if (!dragging &&
        (abs(lx - touch_x) > TOUCH_SLOP || abs(ly - touch_y) > TOUCH_SLOP)) {
      dragging = 1;
      zx_ui.pointer.x = touch_x;
      zx_ui.pointer.y = touch_y;
      zx_ui.pointer.valid = 1;
    }
    if (dragging) {
      double now = zx_frame_clock() / 1000.0;
      int step = last_y - ly;
      if (step) {
        zx_ui_scroll_delta(0, step);
      }
      if (now > last_time) {
        velocity = 0.7 * velocity + 0.3 * step / (now - last_time);
      }
      last_y = ly;
      last_time = now;
    }
    return zx_boolean(1);
  }
  if (!inside(x, y) && !touching) {
    zx_ui_pointer_leave();
    return zx_boolean(0);
  }
  zx_ui_pointer_move(lx, ly);
  return zx_boolean(1);
}

LOVE_NATIVE(ui_mousereleased) {
  (void)self;
  require_open("mousereleased");
  double x = love_number(r, args, n, 0, "mousereleased");
  double y = love_number(r, args, n, 1, "mousereleased");
  int touch = love_boolean(args, n, 3, 0);
  int cancelled = love_optional(r, args, n, 4, 1, "mousereleased") == 0;
  int lx = local_x(x), ly = local_y(y);
  if (touch && touching) {
    touching = 0;
    if (cancelled) {
      zx_ui_pointer_up(lx, ly, 1);
      zx_ui_pointer_leave();
      velocity = 0;
    } else if (captured) {
      zx_ui_pointer_up(lx, ly, 0);
    } else if (!dragging) {
      zx_ui_pointer_up(lx, ly, 0);
      zx_ui_click(lx, ly);
      zx_ui_pointer_leave();
    } else {
      zx_ui_pointer_up(lx, ly, 1);
      zx_ui_pointer_leave();
      fling_at = zx_frame_clock() / 1000.0;
    }
    captured = dragging = 0;
    return zx_boolean(1);
  }
  zx_ui_pointer_up(lx, ly, 0);
  return zx_boolean(inside(x, y));
}

LOVE_NATIVE(ui_wheelmoved) {
  (void)self;
  require_open("wheelmoved");
  double dx = love_number(r, args, n, 0, "wheelmoved");
  double dy = love_number(r, args, n, 1, "wheelmoved");
  if (!zx_ui.pointer.valid) {
    /* The view may have opened under a mouse that rests. */
    double x = love_mouse_x(), y = love_mouse_y();
    if (!inside(x, y)) {
      return zx_boolean(0);
    }
    zx_ui_pointer_move(local_x(x), local_y(y));
  }
  zx_ui_scroll_delta((int)lround(-dx * 48), (int)lround(-dy * 48));
  return zx_boolean(1);
}

/* LÖVE key names as the X11 keysyms the UI core reads. */
static unsigned long keysym(const char *key) {
  static const struct {
    const char *name;
    unsigned long sym;
  } keys[] = {{"return", 0xff0d},    {"kpenter", 0xff8d},  {"tab", 0xff09},
              {"backspace", 0xff08}, {"escape", 0xff1b},   {"delete", 0xffff},
              {"left", 0xff51},      {"up", 0xff52},       {"right", 0xff53},
              {"down", 0xff54},      {"home", 0xff50},     {"end", 0xff57},
              {"pageup", 0xff55},    {"pagedown", 0xff56}, {"insert", 0xff63},
              {"space", ' '},        {"lshift", 0xffe1},   {"rshift", 0xffe2},
              {"lctrl", 0xffe3},     {"rctrl", 0xffe4},    {"lalt", 0xffe9},
              {"ralt", 0xffea},      {"menu", 0xff67},     {"f10", 0xffc7}};

  for (size_t i = 0; i < sizeof keys / sizeof *keys; i++) {
    if (!strcmp(keys[i].name, key)) {
      return keys[i].sym;
    }
  }
  if (key[0] && !key[1] && (unsigned char)key[0] >= 32 && (unsigned char)key[0] < 127) {
    return (unsigned char)key[0];
  }
  if (key[0] == 'f' && key[1] >= '1' && key[1] <= '9') {
    int number = atoi(key + 1);
    if (number >= 1 && number <= 12) {
      return 0xffbe + (unsigned long)(number - 1);
    }
  }
  return 0;
}

static void paste_if_requested(void) {
  if (zx_ui.paste_target) {
    if (zx_ui.focused_input && !strcmp(zx_ui.focused_input, zx_ui.paste_target) &&
        *platform_clipboard_text()) {
      zx_ui_input_insert(platform_clipboard_text());
      zx_ui_update();
    }
    free(zx_ui.paste_target);
    zx_ui.paste_target = NULL;
  }
}

static void dispatch_key(unsigned long sym, const char *text) {
  love_ui_typed(text);
  zx_ui_key(sym, text);
  love_ui_typed("");
  paste_if_requested();
}

LOVE_NATIVE(ui_keypressed) {
  (void)self;
  require_open("keypressed");
  char *key = love_string(r, args, n, 0, NULL, "keypressed");
  unsigned long sym = keysym(key);
  free(key);
  if (!sym) {
    return zx_boolean(0);
  }
  unsigned modifiers = platform_modifiers();
  int printable = sym >= 32 && sym < 127;
  if (printable && !(modifiers & (PlatformControl | PlatformAlt))) {
    pending_key = sym;
    return zx_boolean(1);
  }
  if (sym >= 0xffe1 && sym <= 0xffea) {
    return zx_boolean(1);
  }
  dispatch_key(sym, "");
  return zx_boolean(1);
}

LOVE_NATIVE(ui_textinput) {
  (void)self;
  require_open("textinput");
  char *text = love_string(r, args, n, 0, NULL, "textinput");
  unsigned long sym = pending_key ? pending_key : (unsigned char)text[0];
  pending_key = 0;
  dispatch_key(sym < 127 ? sym : 0, text);
  free(text);
  return zx_boolean(1);
}

/* The platform's back action: closes the view's own menus, popovers and
   dialogs first. False means the view has nothing left to dismiss. */
LOVE_NATIVE(ui_back) {
  (void)self;
  (void)args;
  (void)n;
  require_open("back");
  return zx_boolean(zx_ui_back());
}

const LoveFunction love_ui_functions[] = {{"ui", "open", ui_open},
                                          {"ui", "close", ui_close},
                                          {"ui", "isOpen", ui_is_open},
                                          {"ui", "draw", ui_draw},
                                          {"ui", "mousepressed", ui_mousepressed},
                                          {"ui", "mousemoved", ui_mousemoved},
                                          {"ui", "mousereleased", ui_mousereleased},
                                          {"ui", "wheelmoved", ui_wheelmoved},
                                          {"ui", "keypressed", ui_keypressed},
                                          {"ui", "textinput", ui_textinput},
                                          {"ui", "back", ui_back},
                                          {NULL, NULL, NULL}};

/* The native Linux UI uses the POSIX document store. */
void love_ui_register(ZxRuntime *r) {
#if !defined(__ANDROID__) && !defined(__EMSCRIPTEN__)
  zx_data_prepare(r);
#endif
  love_register_functions(r, love_ui_functions);
}
