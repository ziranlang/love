#include "love.h"
#include "keyboard_state.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int text_input = 1, repeat = 0;

static int any_down(ZxRuntime *r, const ZxValue *args, size_t n, int scancodes,
                    const char *function) {
  ZxValue first = love_argument(args, n, 0);
  int table = zlua_is_table(first);
  size_t count = table ? zlua_table_length(first) : n;
  int down = 0;
  for (size_t i = 0; i < count; i++) {
    ZxValue value = table ? zlua_table_get(first, zx_number((double)i + 1)) : args[i];
    char *name = love_string(r, &value, 1, 0, NULL, function);
    int valid = scancodes ? love_scancode_index(name) >= 0 : love_key_valid(name);
    if (valid) {
      down |= scancodes ? love_scancode_down(name) : love_key_down(name);
    }
    free(name);
    if (!valid) {
      zx_error("%s: invalid %s at index %zu", function,
               scancodes ? "scancode" : "key constant", i + 1);
    }
  }
  /* Validate every argument, including those after a currently pressed key. */
  return down;
}

static int check_boolean(const ZxValue *args, size_t n, const char *function) {
  ZxValue value = love_argument(args, n, 0);
  if (value.type != ZX_BOOLEAN) {
    zx_error("%s: boolean expected", function);
  }
  return zlua_truth(value);
}

LOVE_NATIVE(is_down) {
  (void)self;
  return zx_boolean(any_down(r, args, n, 0, "isDown"));
}

LOVE_NATIVE(is_scancode_down) {
  (void)self;
  return zx_boolean(any_down(r, args, n, 1, "isScancodeDown"));
}

LOVE_NATIVE(set_key_repeat) {
  (void)self;
  repeat = check_boolean(args, n, "setKeyRepeat");
  return love_nothing(r);
}

LOVE_NATIVE(has_key_repeat) {
  (void)r;
  (void)self;
  (void)args;
  (void)n;
  return zx_boolean(repeat);
}

LOVE_NATIVE(set_text_input) {
  (void)self;
  int enabled = check_boolean(args, n, "setTextInput");
  if (n > 1) {
    for (size_t i = 1; i < 5; i++) {
      love_number(r, args, n, i, "setTextInput");
    }
  }
  text_input = enabled;
  love_window_text_input(text_input);
  return love_nothing(r);
}

LOVE_NATIVE(has_text_input) {
  (void)r;
  (void)self;
  (void)args;
  (void)n;
  return zx_boolean(text_input);
}

LOVE_NATIVE(get_key_from_scancode) {
  (void)self;
  char *key = love_string(r, args, n, 0, NULL, "getKeyFromScancode");
  int valid = love_scancode_index(key) >= 0;
  int known = love_key_valid(key);
  free(key);
  if (!valid) {
    zx_error("Invalid scancode");
  }
  return known ? args[0] : love_text(r, "unknown");
}

LOVE_NATIVE(get_scancode_from_key) {
  char *key = love_string(r, args, n, 0, NULL, "getScancodeFromKey");
  int valid = love_key_valid(key);
  int known = love_scancode_index(key) >= 0;
  free(key);
  if (!valid) {
    zx_error("Invalid key");
  }
  return known ? args[0] : love_text(r, "unknown");
}

/* The on-screen keyboard exists on Android and in the browser. */
LOVE_NATIVE(has_screen_keyboard) {
  (void)r;
  (void)self;
  (void)args;
  (void)n;
#if defined(__EMSCRIPTEN__) || defined(__ANDROID__)
  return zx_boolean(1);
#else
  return zx_boolean(0);
#endif
}

LOVE_NATIVE(show_screen_keyboard) {
  (void)self;
  (void)args;
  (void)n;
  text_input = 1;
#if defined(__EMSCRIPTEN__) || defined(__ANDROID__)
  love_window_text_input(1);
#endif
  return love_nothing(r);
}

LOVE_NATIVE(hide_screen_keyboard) {
  (void)self;
  (void)args;
  (void)n;
#if defined(__EMSCRIPTEN__) || defined(__ANDROID__)
  love_window_text_input(0);
#endif
  return love_nothing(r);
}

const LoveFunction love_keyboard_functions[] = {
    {"keyboard", "isDown", is_down},
    {"keyboard", "isScancodeDown", is_scancode_down},
    {"keyboard", "setKeyRepeat", set_key_repeat},
    {"keyboard", "hasKeyRepeat", has_key_repeat},
    {"keyboard", "setTextInput", set_text_input},
    {"keyboard", "hasTextInput", has_text_input},
    {"keyboard", "getKeyFromScancode", get_key_from_scancode},
    {"keyboard", "getScancodeFromKey", get_scancode_from_key},
    {"keyboard", "hasScreenKeyboard", has_screen_keyboard},
    {"keyboard", "showScreenKeyboard", show_screen_keyboard},
    {"keyboard", "hideScreenKeyboard", hide_screen_keyboard},
    {NULL, NULL, NULL}};
