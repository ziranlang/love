#include "love.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { KEY_SLOTS = 128 };

typedef struct {
  char key[16], scancode[16];
  int down;
} KeyState;

static KeyState keys[KEY_SLOTS];
static int text_input = 1, repeat = 0;

void love_key_set(const char *key, const char *scancode, int down) {
  KeyState *free_slot = NULL;
  for (int i = 0; i < KEY_SLOTS; i++) {
    if (!strcmp(keys[i].key, key)) {
      keys[i].down = down;
      return;
    }
    if (!free_slot && !keys[i].key[0]) {
      free_slot = &keys[i];
    }
  }
  if (free_slot) {
    snprintf(free_slot->key, sizeof free_slot->key, "%s", key);
    snprintf(free_slot->scancode, sizeof free_slot->scancode, "%s", scancode);
    free_slot->down = down;
  }
}

void love_key_clear(void) {
  memset(keys, 0, sizeof keys);
}

int love_key_down(const char *key) {
  for (int i = 0; i < KEY_SLOTS; i++) {
    if (keys[i].down && !strcmp(keys[i].key, key)) {
      return 1;
    }
  }
  return 0;
}

static int any_down(ZxRuntime *r, const ZxValue *args, size_t n, int scancodes,
                    const char *function) {
  for (size_t i = 0; i < n; i++) {
    ZxValue value = args[i];
    if (value.type == ZX_TABLE) {
      size_t count = zx_table_length(value);
      for (size_t k = 1; k <= count; k++) {
        ZxValue item = zx_table_get(value, zx_number((double)k));
        if (any_down(r, &item, 1, scancodes, function)) {
          return 1;
        }
      }
      continue;
    }
    char *name = love_string(r, args, n, i, NULL, function);
    for (int k = 0; k < KEY_SLOTS; k++) {
      if (keys[k].down && !strcmp(scancodes ? keys[k].scancode : keys[k].key, name)) {
        free(name);
        return 1;
      }
    }
    free(name);
  }
  return 0;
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
  repeat = love_boolean(args, n, 0, 0);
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
  text_input = love_boolean(args, n, 0, 1);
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
  return love_argument(args, n, 0).type == ZX_STRING ? args[0]
                                                     : love_text(r, "unknown");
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
    {"keyboard", "getScancodeFromKey", get_key_from_scancode},
    {"keyboard", "hasScreenKeyboard", has_screen_keyboard},
    {"keyboard", "showScreenKeyboard", show_screen_keyboard},
    {"keyboard", "hideScreenKeyboard", hide_screen_keyboard},
    {NULL, NULL, NULL}};
