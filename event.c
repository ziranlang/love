#include "love.h"

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

#include <stdlib.h>
#include <string.h>

/* Pending events live in a registry table as value packs: name, arguments. */

static ZxValue queue(ZxRuntime *r) {
  ZxValue q = love_registry(r, "event_queue");
  if (q.type != ZX_TABLE) {
    q = zx_table(r, 64, 0);
    love_set_registry(r, "event_queue", q);
    love_set_registry(r, "event_head", zx_number(1));
    love_set_registry(r, "event_tail", zx_number(0));
  }
  return q;
}

void love_event_push(ZxRuntime *r, const char *name, const ZxValue *args,
                     size_t count) {
  ZxValue *all = malloc((count + 1) * sizeof *all);
  if (!all) {
    zx_error("out of memory");
  }
  all[0] = love_text(r, name);
  if (count) {
    memcpy(all + 1, args, count * sizeof *args);
  }
  ZxValue pack = zx_lua_pack(r, all, count + 1);
  free(all);
  ZxValue q = queue(r);
  double tail = love_registry(r, "event_tail").number + 1;
  zx_table_set(r, q, zx_number(tail), pack);
  love_set_registry(r, "event_tail", zx_number(tail));
}

int love_event_take(ZxRuntime *r, ZxValue *pack) {
  ZxValue q = queue(r);
  double head = love_registry(r, "event_head").number;
  ZxValue value = zx_table_get(q, zx_number(head));
  if (love_is_nil(value)) {
    if (head > 1) {
      love_event_clear(r);
    }
    return 0;
  }
  zx_table_set(r, q, zx_number(head), zx_void());
  love_set_registry(r, "event_head", zx_number(head + 1));
  *pack = value;
  return 1;
}

void love_event_clear(ZxRuntime *r) {
  love_set_registry(r, "event_queue", zx_table(r, 64, 0));
  love_set_registry(r, "event_head", zx_number(1));
  love_set_registry(r, "event_tail", zx_number(0));
}

LOVE_NATIVE(event_push) {
  (void)self;
  size_t length;
  char *name = love_string(r, args, n, 0, &length, "push");
  love_event_push(r, name, args + 1, n ? n - 1 : 0);
  free(name);
  return love_nothing(r);
}

LOVE_NATIVE(event_quit) {
  (void)self;
  ZxValue status = love_argument(args, n, 0);
  love_event_push(r, "quit", love_is_nil(status) ? NULL : &status,
                  love_is_nil(status) ? 0 : 1);
  return love_nothing(r);
}

LOVE_NATIVE(event_pump) {
  (void)self;
  (void)args;
  (void)n;
  love_thread_step(r);
  love_gamepad_step(r);
  love_window_pump(r);
  return love_nothing(r);
}

LOVE_NATIVE(event_clear) {
  (void)self;
  (void)args;
  (void)n;
  love_event_clear(r);
  return love_nothing(r);
}

static ZxValue poll_step(ZxRuntime *r, ZxValue self, const ZxValue *args, size_t n) {
  (void)self;
  (void)args;
  (void)n;
  ZxValue pack;
  if (!love_event_take(r, &pack)) {
    return zx_void();
  }
  return pack;
}

LOVE_NATIVE(event_poll) {
  (void)self;
  (void)args;
  (void)n;
  return zx_native_closure(r, poll_step, NULL, 0);
}

LOVE_NATIVE(event_wait) {
  (void)self;
  (void)args;
  (void)n;
  ZxValue pack;
  while (!love_event_take(r, &pack)) {
    love_thread_step(r);
    love_gamepad_step(r);
    love_window_pump(r);
    if (!love_window_is_open()) {
      return zx_void();
    }
#ifdef __EMSCRIPTEN__
    emscripten_sleep(0);
#endif
  }
  return pack;
}

const LoveFunction love_event_functions[] = {{"event", "push", event_push},
                                             {"event", "quit", event_quit},
                                             {"event", "pump", event_pump},
                                             {"event", "clear", event_clear},
                                             {"event", "poll", event_poll},
                                             {"event", "wait", event_wait},
                                             {NULL, NULL, NULL}};
