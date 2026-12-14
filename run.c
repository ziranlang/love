#include "love.h"
#include "zx/lua_ops.h"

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
  ZxValue love = love_table(r);
  if (love.type == ZX_TABLE) {
    ZxValue run = zx_table_get(love, love_text(r, "run"));
    love_settings.default_loop = run.type == ZX_FUNCTION &&
                                 zx_lua_raw_equal(run, love_registry(r, "default_run"));
  }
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

/* LÖVE 11.5's public handlers have fixed signatures, including nil arguments.
   Resolve the callback on each invocation so games can replace it at runtime. */
static const struct {
  const char *name;
  size_t arguments;
} callbacks[] = {{"keypressed", 3},
                 {"keyreleased", 2},
                 {"textinput", 1},
                 {"textedited", 3},
                 {"mousemoved", 5},
                 {"mousepressed", 5},
                 {"mousereleased", 5},
                 {"wheelmoved", 2},
                 {"touchpressed", 6},
                 {"touchreleased", 6},
                 {"touchmoved", 6},
                 {"joystickpressed", 2},
                 {"joystickreleased", 2},
                 {"joystickaxis", 3},
                 {"joystickhat", 3},
                 {"gamepadpressed", 2},
                 {"gamepadreleased", 2},
                 {"gamepadaxis", 3},
                 {"joystickadded", 1},
                 {"joystickremoved", 1},
                 {"focus", 1},
                 {"mousefocus", 1},
                 {"visible", 1},
                 {"quit", 0},
                 {"threaderror", 2},
                 {"resize", 2},
                 {"filedropped", 1},
                 {"directorydropped", 1},
                 {"lowmemory", 0},
                 {"displayrotated", 2},
                 /* Ziran's Android host also delivers application URLs. */
                 {"urlopened", 1}};

LOVE_NATIVE(event_handler) {
  size_t index = (size_t)self.heap->items[0].number;
  const char *name = callbacks[index].name;
  if (!strcmp(name, "quit")) {
    /* The loop asks love.quit for permission before dispatching the event. */
    return love_nothing(r);
  }
  ZxValue fn = love_field(r, love_table(r), name);
  if (zx_lua_truth(fn)) {
    ZxValue values[6];
    for (size_t i = 0; i < callbacks[index].arguments; i++) {
      values[i] = love_argument(args, n, i);
    }
    ZxValue result =
        zx_lua_call(r, ZX_LUA_KEEP, fn, values, callbacks[index].arguments);
    if (strcmp(name, "lowmemory")) {
      return result;
    }
  }
  if (!strcmp(name, "lowmemory")) {
    zx_collect(r);
    zx_collect(r);
  }
  return love_nothing(r);
}

LOVE_NATIVE(unknown_event) {
  ZxValue parts[] = {love_text(r, "Unknown event: "), love_argument(args, n, 1)};
  zx_throw(r, zx_lua_concat(r, parts, 2));
}

LOVE_NATIVE(create_handlers) {
  ZxValue handlers = zx_table(r, 0, 32);
  zx_table_set(r, love_table(r), love_text(r, "handlers"), handlers);
  ZxValue meta = zx_table(r, 0, 1);
  zx_table_set_metatable(handlers, meta);
  zx_table_set(r, meta, love_text(r, "__index"),
               zx_native_closure(r, unknown_event, NULL, 0));
  for (size_t i = 0; i < sizeof callbacks / sizeof callbacks[0]; i++) {
    ZxValue capture = zx_number((double)i);
    zx_table_set(r, handlers, love_text(r, callbacks[i].name),
                 zx_native_closure(r, event_handler, &capture, 1));
  }
  return love_nothing(r);
}

/* One iteration returns no values until a non-vetoed quit supplies a status. */
LOVE_NATIVE(default_frame) {
  love_thread_step(r);
  love_gamepad_step(r);
  love_window_pump(r);
  ZxValue event;
  while (love_event_take(r, &event)) {
    ZxRoots roots = {r->roots, &event, 1};
    r->roots = &roots;
    const ZxValue *items;
    size_t count = zx_lua_unpack(event, &items);
    if (count && zx_lua_raw_equal(items[0], love_text(r, "quit")) &&
        quit_confirmed(r)) {
      ZxValue status = love_argument(items, count, 1);
      r->roots = roots.parent;
      return zx_lua_truth(status) ? status : zx_number(0);
    }
    if (count) {
      ZxValue handlers = love_field(r, love_table(r), "handlers");
      ZxValue handler = zx_lua_index(r, handlers, items[0]);
      ZxValue values[6];
      for (size_t i = 0; i < 6; i++) {
        values[i] = love_argument(items, count, i + 1);
      }
      zx_lua_call(r, 0, handler, values, 6);
    }
    r->roots = roots.parent;
  }
  double dt = love_timer_step();
  ZxValue delta = zx_number(dt);
  love_call(r, "update", &delta, 1, NULL);
  int drawing = love_window_is_open();
  if (drawing) {
    love_graphics_begin_frame();
    love_call(r, "draw", NULL, 0, NULL);
  }
#ifndef __EMSCRIPTEN__
  double before_present = love_time();
#endif
  if (drawing) {
    love_graphics_present();
  }
#ifndef __EMSCRIPTEN__
  /* A blocking swap already paces the loop. Keep the one millisecond
     minimum for immediate swaps and for games with no open window. */
  double remaining = 0.001 - (love_time() - before_present);
  if (remaining > 0) {
    struct timespec pause = {0, (long)(remaining * 1e9)};
    nanosleep(&pause, NULL);
  }
#endif
  return love_nothing(r);
}

LOVE_NATIVE(default_run) {
  love_boot(r);
  ZxValue raw = love_field(r, zx_lua_globals(r), "arg");
  ZxValue arguments[] = {zx_table(r, 0, 0), raw};
  if (raw.type == ZX_TABLE) {
    for (size_t i = 1; i <= zx_table_length(raw); i++) {
      ZxValue key = zx_number((double)i);
      zx_table_set(r, arguments[0], key, zx_table_get(raw, key));
    }
  }
  love_call(r, "load", arguments, 2, NULL);
  love_timer_step();
  return zx_native_closure(r, default_frame, NULL, 0);
}

LOVE_NATIVE(error_frame) {
  love_window_pump(r);
  ZxValue event;
  while (love_event_take(r, &event)) {
    ZxRoots roots = {r->roots, &event, 1};
    r->roots = &roots;
    const ZxValue *items;
    size_t count = zx_lua_unpack(event, &items);
    int quit = count &&
               (zx_lua_raw_equal(items[0], love_text(r, "quit")) ||
                (count >= 2 && zx_lua_raw_equal(items[0], love_text(r, "keypressed")) &&
                 zx_lua_raw_equal(items[1], love_text(r, "escape"))));
    r->roots = roots.parent;
    if (quit) {
      return zx_number(1);
    }
  }
  if (!love_window_is_open()) {
    return zx_number(1);
  }
  ZxValue graphics = love_field(r, love_table(r), "graphics");
  ZxValue clear = love_field(r, graphics, "clear");
  ZxValue print = love_field(r, graphics, "printf");
  ZxValue blue[] = {zx_number(89.0 / 255), zx_number(157.0 / 255),
                    zx_number(220.0 / 255)};
  int width, height;
  love_graphics_size(&width, &height);
  ZxValue text[] = {self.heap->items[0], zx_number(24), zx_number(24),
                    zx_number(width > 48 ? width - 48 : width)};
  love_graphics_begin_frame();
  zx_lua_call(r, 0, clear, blue, 3);
  zx_lua_call(r, 0, print, text, 4);
  love_graphics_present();
#ifndef __EMSCRIPTEN__
  struct timespec pause = {0, 16000000};
  nanosleep(&pause, NULL);
#endif
  return love_nothing(r);
}

LOVE_NATIVE(default_errorhandler) {
  ZxValue message = zx_lua_tostring(r, love_argument(args, n, 0));
  char *text = zx_to_utf8(r, message);
  fprintf(stderr, "Error: %s\n", text);
  free(text);
  if (!love_window_is_open()) {
    return love_nothing(r);
  }
  love_window_mouse_constraint(0, 0);
#ifndef __ANDROID__
  love_window_cursor_visible(1);
  love_window_set_cursor(-1);
#endif
  ZxValue graphics = love_field(r, love_table(r), "graphics");
  zx_lua_call(r, 0, love_field(r, graphics, "setCanvas"), NULL, 0);
  love_graphics_reset();
  ZxValue parts[] = {love_text(r, "Error\n\n"), message};
  ZxValue formatted = zx_lua_concat(r, parts, 2);
  return zx_native_closure(r, error_frame, &formatted, 1);
}

static ZxValue dispatch_error(ZxRuntime *r, ZxValue error) {
  ZxValue love = love_table(r);
  ZxValue handler = love_field(r, love, "errorhandler");
  if (handler.type != ZX_FUNCTION) {
    handler = love_field(r, love, "errhand");
  }
  ZxValue result = zx_void();
  if (handler.type == ZX_FUNCTION &&
      zx_protected_call(r, handler, &error, 1, &result)) {
    return zx_lua_first(result);
  }
  char *message = zx_to_utf8(r, zx_lua_tostring(r, error));
  fprintf(stderr, "love: %s\n", message);
  free(message);
  return zx_void();
}

void love_install_callbacks(ZxRuntime *r, ZxValue love) {
  zx_table_set(r, love, love_text(r, "createhandlers"),
               zx_native_closure(r, create_handlers, NULL, 0));
  create_handlers(r, zx_void(), NULL, 0);
  ZxValue run = zx_native_closure(r, default_run, NULL, 0);
  zx_table_set(r, love, love_text(r, "run"), run);
  love_set_registry(r, "default_run", run);
  ZxValue errorhandler = zx_native_closure(r, default_errorhandler, NULL, 0);
  zx_table_set(r, love, love_text(r, "errorhandler"), errorhandler);
  zx_table_set(r, love, love_text(r, "errhand"), errorhandler);
}

#ifdef __EMSCRIPTEN__
/* The registry roots the custom step and this guard after love.run returns.
   Runtime disposal finalizes the guard, cancelling RAF before freeing ZX data. */
typedef struct {
  ZxRuntime *runtime;
  int active, handling_error;
} BrowserLoop;

static BrowserLoop *browser_loop;

void love_browser_set_vsync(int enabled) {
  if (browser_loop && browser_loop->active) {
    emscripten_set_main_loop_timing(enabled ? EM_TIMING_RAF : EM_TIMING_SETTIMEOUT,
                                    enabled);
  }
}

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
  ZxValue result = zx_lua_call(r, 0, step, NULL, 0);
  zx_safepoint(r);
  return zx_boolean(love_is_nil(result));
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
  if (!ok && !loop->handling_error) {
    ZxValue handler = dispatch_error(r, result);
    if (handler.type == ZX_FUNCTION) {
      loop->handling_error = 1;
      love_set_registry(r, "browser_step", handler);
      return;
    }
  }
  if (!ok || !zx_lua_truth(zx_lua_first(result))) {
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
  love_browser_set_vsync(love_settings.vsync != 0);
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
  ZxValue run = love_field(r, love, "run");
  ZxValue step;
  int handling_error = !zx_protected_call(r, run, NULL, 0, &step);
  if (handling_error) {
    step = dispatch_error(r, step);
  } else {
    step = zx_lua_first(step);
  }
  if (step.type == ZX_FUNCTION) {
#ifdef __EMSCRIPTEN__
    start_browser_loop(r, step);
    browser_loop->handling_error = handling_error;
    return zx_void();
#else
    ZxRoots roots = {r->roots, &step, 1};
    r->roots = &roots;
    for (;;) {
      ZxValue result;
      if (!zx_protected_call(r, step, NULL, 0, &result)) {
        if (handling_error) {
          break;
        }
        handling_error = 1;
        step = dispatch_error(r, result);
        if (step.type != ZX_FUNCTION) {
          break;
        }
        continue;
      }
      if (!love_is_nil(zx_lua_first(result))) {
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
