#include "love.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

LoveSettings love_settings;
int love_booted;

static void defaults(LoveSettings *s) {
  memset(s, 0, sizeof *s);
  snprintf(s->title, sizeof s->title, "Untitled");
  s->width = 800;
  s->height = 600;
  s->min_width = 1;
  s->min_height = 1;
  s->vsync = 1;
  s->centered = 1;
}

static int integer_field(ZxRuntime *r, ZxValue table, const char *key, int fallback) {
  double number;
  ZxValue value = love_field(r, table, key);
  return zx_lua_tonumber(value, &number) ? (int)number : fallback;
}

static int boolean_field(ZxRuntime *r, ZxValue table, const char *key, int fallback) {
  ZxValue value = love_field(r, table, key);
  return love_is_nil(value) ? fallback : zx_lua_truth(value);
}

static void text_field(ZxRuntime *r, ZxValue table, const char *key, char *out,
                       size_t size) {
  ZxValue value = love_field(r, table, key);
  if (value.type != ZX_STRING) {
    return;
  }
  size_t length;
  char *text = zx_to_utf8_bytes(r, value, &length);
  snprintf(out, size, "%.*s", (int)length, text);
  free(text);
}

/* Calls love.conf with LÖVE's configuration table, as conf.lua expects. */
void love_settings_from_conf(ZxRuntime *r, LoveSettings *s) {
  defaults(s);
  ZxValue love = love_table(r);
  ZxValue conf = love_field(r, love, "conf");
  if (conf.type != ZX_FUNCTION) {
    return;
  }
  ZxValue t = zx_table(r, 0, 16), window = zx_table(r, 0, 16),
          modules = zx_table(r, 0, 16), audio = zx_table(r, 0, 4);
  ZxValue all[] = {t, window, modules, audio};
  ZxRoots roots = {r->roots, all, 4};
  r->roots = &roots;
  zx_table_set(r, t, love_text(r, "window"), window);
  zx_table_set(r, t, love_text(r, "modules"), modules);
  zx_table_set(r, t, love_text(r, "audio"), audio);
  zx_table_set(r, t, love_text(r, "version"), love_text(r, "11.5"));
  zx_table_set(r, t, love_text(r, "console"), zx_boolean(0));
  zx_table_set(r, window, love_text(r, "title"), love_text(r, s->title));
  zx_table_set(r, window, love_text(r, "width"), zx_number(s->width));
  zx_table_set(r, window, love_text(r, "height"), zx_number(s->height));
  zx_table_set(r, window, love_text(r, "resizable"), zx_boolean(0));
  zx_table_set(r, window, love_text(r, "vsync"), zx_number(1));
  zx_table_set(r, window, love_text(r, "msaa"), zx_number(0));
  zx_table_set(r, window, love_text(r, "minwidth"), zx_number(1));
  zx_table_set(r, window, love_text(r, "minheight"), zx_number(1));
  static const char *const names[] = {
      "audio",    "data",  "event", "font",    "graphics", "image",  "joystick",
      "keyboard", "math",  "mouse", "physics", "sound",    "system", "thread",
      "timer",    "touch", "video", "window",  NULL};
  for (int i = 0; names[i]; i++) {
    zx_table_set(r, modules, love_text(r, names[i]), zx_boolean(1));
  }
  zx_lua_call(r, 0, conf, &t, 1);
  text_field(r, t, "identity", s->identity, sizeof s->identity);
  s->exclusive_save = boolean_field(r, t, "exclusiveSave", 0);
  text_field(r, window, "title", s->title, sizeof s->title);
  s->width = integer_field(r, window, "width", s->width);
  s->height = integer_field(r, window, "height", s->height);
  s->min_width = integer_field(r, window, "minwidth", 1);
  s->min_height = integer_field(r, window, "minheight", 1);
  s->resizable = boolean_field(r, window, "resizable", 0);
  s->fullscreen = boolean_field(r, window, "fullscreen", 0);
  s->borderless = boolean_field(r, window, "borderless", 0);
  s->vsync = integer_field(r, window, "vsync", 1);
  s->msaa = integer_field(r, window, "msaa", 0);
  r->roots = roots.parent;
}

void love_boot(ZxRuntime *r) {
  if (love_booted) {
    return;
  }
  love_booted = 1;
  love_settings_from_conf(r, &love_settings);
#if !defined(__ANDROID__) && !defined(__EMSCRIPTEN__)
  if (love_settings.exclusive_save && !love_lock_save_directory()) {
    zx_error("love: could not lock the save directory");
  }
#endif
  if (!love_window_open(&love_settings)) {
    zx_error("love: could not open a window (is a display available?)");
  }
  int width, height;
  love_window_size(&width, &height);
  love_graphics_start(width, height);
  love_timer_step();
}

static int quit_confirmed(ZxRuntime *r) {
  int called;
  ZxValue result = love_call(r, "quit", NULL, 0, &called);
  return !(called && zx_lua_truth(result));
}

static void dispatch(ZxRuntime *r, ZxValue event) {
  const ZxValue *items;
  size_t count = zx_lua_unpack(event, &items);
  if (!count || items[0].type != ZX_STRING) {
    return;
  }
  size_t length;
  char *name = zx_to_utf8_bytes(r, items[0], &length);
  ZxValue handlers = love_field(r, love_table(r), "handlers");
  ZxValue handler = love_field(r, handlers, name);
  if (handler.type == ZX_FUNCTION) {
    zx_lua_call(r, 0, handler, items + 1, count - 1);
  } else {
    love_call(r, name, items + 1, count - 1, NULL);
  }
  free(name);
}

/* One iteration of LÖVE 11's default love.run. Returns 0 to stop. */
static int frame(ZxRuntime *r) {
  love_window_pump(r);
  ZxValue event;
  while (love_event_take(r, &event)) {
    ZxRoots roots = {r->roots, &event, 1};
    r->roots = &roots;
    const ZxValue *items;
    size_t count = zx_lua_unpack(event, &items);
    int quit = 0;
    if (count && items[0].type == ZX_STRING) {
      char *name = zx_to_utf8(r, items[0]);
      quit = !strcmp(name, "quit");
      free(name);
    }
    if (quit) {
      r->roots = roots.parent;
      if (quit_confirmed(r)) {
        return 0;
      }
      continue;
    }
    dispatch(r, event);
    r->roots = roots.parent;
  }
  double dt = love_timer_step();
  ZxValue delta = zx_number(dt);
  love_call(r, "update", &delta, 1, NULL);
  if (love_window_is_open()) {
    love_graphics_begin_frame();
    love_call(r, "draw", NULL, 0, NULL);
    love_graphics_present();
  }
  zx_safepoint(r);
#ifndef __EMSCRIPTEN__
  struct timespec pause = {0, 1000000};
  nanosleep(&pause, NULL);
#endif
  return 1;
}

#ifdef __EMSCRIPTEN__
/* The registry roots the custom step and this guard after love.run returns.
   Runtime disposal finalizes the guard, cancelling RAF before freeing ZX data. */
typedef struct {
  ZxRuntime *runtime;
  int active;
} BrowserLoop;

static BrowserLoop *browser_loop;

static void stop_browser_loop(BrowserLoop *loop) {
  if (loop->active) {
    loop->active = 0;
    emscripten_cancel_main_loop();
    love_window_close();
  }
  if (browser_loop == loop) {
    browser_loop = NULL;
  }
}

static void dispose_browser_loop(void *data) {
  BrowserLoop *loop = data;
  stop_browser_loop(loop);
  free(loop);
}

static void dispose_browser_platform(void *data) {
  ZxRuntime *runtime = data;
  if (browser_loop && browser_loop->runtime == runtime) {
    stop_browser_loop(browser_loop);
  }
  love_window_close();
  love_graphics_stop();
  love_font_stop();
  love_window_dispose();
}

static const ZxClass browser_platform_class = {.name = "LoveBrowserPlatform",
                                               .finalize = dispose_browser_platform};

void love_browser_register(ZxRuntime *r) {
  love_set_registry(r, "browser_platform",
                    zx_userdata(r, &browser_platform_class, r, zx_void()));
}

static const ZxClass browser_loop_class = {.name = "LoveBrowserLoop",
                                           .finalize = dispose_browser_loop};

static ZxValue browser_frame(ZxRuntime *r, ZxValue self, const ZxValue *args,
                             size_t count) {
  (void)self;
  (void)args;
  (void)count;
  ZxValue step = love_registry(r, "browser_step");
  if (step.type == ZX_FUNCTION) {
    ZxValue result = zx_lua_call(r, 0, step, NULL, 0);
    zx_safepoint(r);
    return zx_boolean(love_is_nil(result));
  }
  return zx_boolean(frame(r));
}

static void browser_tick(void *data) {
  BrowserLoop *loop = data;
  if (!loop->active || !love_window_is_open()) {
    stop_browser_loop(loop);
    return;
  }
  ZxRuntime *r = loop->runtime;
  ZxValue result;
  int ok = zx_protected_call(r, zx_native_closure(r, browser_frame, NULL, 0), NULL, 0,
                             &result);
  if (!ok) {
    char *message = zx_to_utf8(r, zx_lua_tostring(r, result));
    fprintf(stderr, "love: %s\n", message);
    free(message);
  }
  if (!ok || !zx_lua_truth(result)) {
    stop_browser_loop(loop);
    love_set_registry(r, "browser_step", zx_void());
  }
}

static void start_browser_loop(ZxRuntime *r, ZxValue step) {
  if (browser_loop && browser_loop->active) {
    zx_error("love.run is already running");
  }
  love_set_registry(r, "browser_step", step);
  BrowserLoop *loop = calloc(1, sizeof *loop);
  if (!loop) {
    zx_error("out of memory");
  }
  loop->runtime = r;
  loop->active = 1;
  love_set_registry(r, "browser_loop",
                    zx_userdata(r, &browser_loop_class, loop, zx_void()));
  browser_loop = loop;
  emscripten_set_main_loop_arg(browser_tick, loop, 0, 0);
}
#endif

ZxValue love_run_native(ZxRuntime *r, ZxValue self, const ZxValue *args, size_t n) {
  (void)self;
  (void)args;
  (void)n;
  ZxValue love = love_table(r);
  if (love.type != ZX_TABLE) {
    return zx_void();
  }
  love_boot(r);
  ZxValue custom = love_field(r, love, "run");
  if (custom.type == ZX_FUNCTION) {
    ZxValue step = zx_lua_call(r, 0, custom, NULL, 0);
    if (step.type == ZX_FUNCTION) {
#ifdef __EMSCRIPTEN__
      start_browser_loop(r, step);
      return zx_void();
#else
      ZxRoots roots = {r->roots, &step, 1};
      r->roots = &roots;
      for (;;) {
        ZxValue result = zx_lua_call(r, 0, step, NULL, 0);
        if (!love_is_nil(result)) {
          break;
        }
        zx_safepoint(r);
      }
      r->roots = roots.parent;
#endif
    }
    love_window_close();
    return zx_void();
  }
  ZxValue arguments = zx_table(r, 0, 0);
  love_call(r, "load", &arguments, 1, NULL);
  love_timer_step();
#ifdef __EMSCRIPTEN__
  start_browser_loop(r, zx_void());
#else
  while (frame(r)) {
  }
  love_window_close();
#endif
  return zx_void();
}
