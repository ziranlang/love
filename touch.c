#include "love.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

LoveTouch love_touches[LOVE_TOUCH_SLOTS];

LoveTouch *love_touch_find(int32_t id) {
  for (int i = 0; i < LOVE_TOUCH_SLOTS; i++) {
    if (love_touches[i].used && love_touches[i].id == id) {
      return &love_touches[i];
    }
  }
  return NULL;
}

LoveTouch *love_touch_begin(int32_t id, double x, double y) {
  LoveTouch *slot = love_touch_find(id);
  if (!slot) {
    for (int i = 0; i < LOVE_TOUCH_SLOTS; i++) {
      if (!love_touches[i].used) {
        slot = &love_touches[i];
        break;
      }
    }
  }
  if (slot) {
    *slot = (LoveTouch){.id = id, .used = 1, .x = x, .y = y};
  }
  return slot;
}

static int id_text(char text[24], int32_t id) {
  return snprintf(text, 24, "%d", (int)id);
}

void love_touch_event(ZxRuntime *r, const char *name, int32_t id, double x, double y,
                      double dx, double dy, double pressure) {
  LoveTouch *touch = love_touch_find(id);
  if (touch) {
    touch->pressure = pressure;
  }
  char text[24];
  id_text(text, id);
  ZxValue args[] = {love_text(r, text), zx_number(x),  zx_number(y),
                    zx_number(dx),      zx_number(dy), zx_number(pressure)};
  love_event_push(r, name, args, 6);
}

static LoveTouch *touch_argument(ZxRuntime *r, const ZxValue *args, size_t n,
                                 const char *function) {
  size_t length;
  char *id = love_string(r, args, n, 0, &length, function);
  LoveTouch *found = NULL;
  for (int i = 0; i < LOVE_TOUCH_SLOTS; i++) {
    char text[24];
    if (love_touches[i].used && (size_t)id_text(text, love_touches[i].id) == length &&
        !memcmp(id, text, length)) {
      found = &love_touches[i];
      break;
    }
  }
  free(id);
  return found;
}

LOVE_NATIVE(touch_get_position) {
  LoveTouch *touch = touch_argument(r, args, n, "getPosition");
  if (!touch) {
    zx_error("Unknown active touch");
  }
  ZxValue result[] = {zx_number(touch->x), zx_number(touch->y)};
  return zlua_pack(r, result, 2);
}

LOVE_NATIVE(touch_get_pressure) {
  LoveTouch *touch = touch_argument(r, args, n, "getPressure");
  if (!touch) {
    zx_error("Unknown active touch");
  }
  return zx_number(touch->pressure);
}

LOVE_NATIVE(touch_get_touches) {
  ZxValue list = zlua_table(r, LOVE_TOUCH_SLOTS, 0);
  ZxRoots roots = {r->roots, &list, 1};
  r->roots = &roots;
  double at = 1;
  for (int i = 0; i < LOVE_TOUCH_SLOTS; i++) {
    if (love_touches[i].used) {
      char text[24];
      id_text(text, love_touches[i].id);
      zlua_table_set(r, list, zx_number(at++), love_text(r, text));
    }
  }
  r->roots = roots.parent;
  return list;
}

LOVE_NATIVE(touch_is_down) {
  return zx_boolean(touch_argument(r, args, n, "isDown") != NULL);
}

const LoveFunction love_touch_functions[] = {
    {"touch", "getPosition", touch_get_position},
    {"touch", "getPressure", touch_get_pressure},
    {"touch", "getTouches", touch_get_touches},
    {"touch", "isDown", touch_is_down},
    {NULL, NULL, NULL}};
