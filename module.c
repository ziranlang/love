#include "love.h"
#include "file.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "range.h"

ZxValue love_text(ZxRuntime *r, const char *text) {
  return zx_byte_string(r, text, strlen(text));
}

ZxValue love_values(ZxRuntime *r, const ZxValue *values, size_t count) {
  return count == 1 ? values[0] : zlua_pack(r, values, count);
}

enum { PLAIN_DEPTH = 8 };

static ZxValue plain_table(ZxRuntime *r, ZxValue value, int depth) {
  if (!love_is_plain(value)) {
    return value;
  }
  if (depth == PLAIN_DEPTH) {
    zx_error("a value passed to love is nested too deeply");
  }
  int list = value.type == ZX_ARRAY;
  size_t length = list ? zlua_array_length(value) : value.heap->length;
  ZxValue values[] = {value, zx_void(), zx_void(), zx_void()};
  ZxRoots roots = {r->roots, values, 4};
  r->roots = &roots;
  values[1] = zlua_table(r, list ? length : 0, list ? 0 : length);
  for (size_t i = 0; i < length && (list || i < value.heap->length); i++) {
    values[2] = list ? zx_number((double)i + 1) : zlua_bytes(r, value.heap->keys[i]);
    values[3] = plain_table(
        r, list ? zlua_array_item(value, i) : zx_get(r, value, value.heap->keys[i]),
        depth + 1);
    if (!zlua_nil(values[3])) {
      zlua_table_set(r, values[1], values[2], values[3]);
    }
  }
  r->roots = roots.parent;
  return values[1];
}

ZxValue love_call_with_tables(ZxRuntime *r, ZxNative function, ZxValue self,
                              const ZxValue *args, size_t n) {
  ZxValue *values = malloc(n * sizeof *values);
  if (!values) {
    zx_error("out of memory");
  }
  memcpy(values, args, n * sizeof *values);
  ZxRoots roots = {r->roots, values, n};
  r->roots = &roots;
  for (size_t i = 0; i < n; i++) {
    values[i] = plain_table(r, values[i], 0);
  }
  ZxValue result = function(r, self, values, n);
  r->roots = roots.parent;
  free(values);
  return result;
}

ZxValue love_nothing(ZxRuntime *r) {
  return zlua_pack(r, NULL, 0);
}

ZxValue love_argument(const ZxValue *args, size_t n, size_t index) {
  return index < n ? args[index] : zx_void();
}

int love_is_nil(ZxValue value) {
  return value.type == ZX_VOID || value.type == ZX_NULL;
}

double love_number(ZxRuntime *r, const ZxValue *args, size_t n, size_t index,
                   const char *function) {
  ZxValue value = love_argument(args, n, index);
  double number;
  if (!zlua_tonumber(r, value, &number)) {
    zx_error("bad argument #%zu to '%s' (number expected, got %s)", index + 1, function,
             love_is_nil(value) ? "no value" : zx_type_name(value));
  }
  return number;
}

double love_optional(ZxRuntime *r, const ZxValue *args, size_t n, size_t index,
                     double fallback, const char *function) {
  if (love_is_nil(love_argument(args, n, index))) {
    return fallback;
  }
  return love_number(r, args, n, index, function);
}

int love_boolean(const ZxValue *args, size_t n, size_t index, int fallback) {
  ZxValue value = love_argument(args, n, index);
  return love_is_nil(value) ? fallback : zlua_truth(value);
}

char *love_string(ZxRuntime *r, const ZxValue *args, size_t n, size_t index,
                  size_t *length, const char *function) {
  ZxValue value = love_argument(args, n, index);
  if (value.type == ZX_NUMBER) {
    value = zlua_tostring(r, value);
  }
  if (value.type != ZX_STRING) {
    zx_error("bad argument #%zu to '%s' (string expected, got %s)", index + 1, function,
             love_is_nil(value) ? "no value" : zx_type_name(value));
  }
  return zx_to_utf8_bytes(r, value, length);
}

ZxValue love_field(ZxRuntime *r, ZxValue table, const char *key) {
  if (zlua_is_table(table)) {
    return zlua_table_get(table, love_text(r, key));
  }
  if (table.type == ZX_OBJECT) {
    return zx_get(r, table, zx_utf8(r, key));
  }
  return zx_void();
}

/* Detach the public handle. A retained drawable, joint, or data view still owns
 * its backing storage until the collector can safely finalize it. */
LOVE_NATIVE(release_object) {
  ZxValue value = love_argument(args, n, 0);
  if (value.type != ZX_USERDATA) {
    zx_error("Expected Object");
  }
  ZxValue released = love_registry(r, "love.released");
  if (released.type != ZX_OBJECT) {
    released = zx_object(r, NULL, NULL, 0);
    zx_set(r, released, zx_utf8(r, "release"),
           zx_native_closure(r, release_object, NULL, 0));
    love_set_registry(r, "love.released", released);
  }
  if (value.heap->items[0].heap == released.heap) {
    return zx_boolean(0);
  }
  love_release_drop(value);
  value.heap->items[0] = released;
  return zx_boolean(1);
}

static const char *object_name(const ZxValue *args, size_t n) {
  ZxValue value = love_argument(args, n, 0);
  if (value.type != ZX_USERDATA || !value.heap->userdata_class) {
    zx_error("Expected Object");
  }
  return value.heap->userdata_class == &love_random_class ? "RandomGenerator"
                                                          : zx_type_name(value);
}

LOVE_NATIVE(object_type) {
  return love_text(r, object_name(args, n));
}

/* The public LÖVE hierarchy is independent of the native storage classes. */
static const char *object_parent(const char *name) {
  if (!strcmp(name, "Object")) {
    return NULL;
  }
  if (!strcmp(name, "Image") || !strcmp(name, "Canvas")) {
    return "Texture";
  }
  if (!strcmp(name, "Texture") || !strcmp(name, "Mesh") ||
      !strcmp(name, "ParticleSystem") || !strcmp(name, "SpriteBatch") ||
      !strcmp(name, "Text") || !strcmp(name, "Video")) {
    return "Drawable";
  }
  if (!strcmp(name, "ImageData") || !strcmp(name, "SoundData") ||
      !strcmp(name, "GlyphData")) {
    return "Data";
  }
  size_t length = strlen(name);
  if (length > 5 && !strcmp(name + length - 5, "Joint")) {
    return "Joint";
  }
  if (length > 5 && !strcmp(name + length - 5, "Shape")) {
    return "Shape";
  }
  return "Object";
}

LOVE_NATIVE(object_type_of) {
  const char *name = object_name(args, n);
  char *requested = love_string(r, args, n, 1, NULL, "typeOf");
  while (name && strcmp(name, requested)) {
    name = object_parent(name);
  }
  free(requested);
  return zx_boolean(name != NULL);
}

/* Objects keep one methods table per class in the registry. Lua reads the
   methods directly; TypeScript receives them bound to the object. */
ZxValue love_object(ZxRuntime *r, const ZxClass *class_info, void *data,
                    const char *methods_key, const LoveFunction *methods) {
  ZxValue table = love_registry(r, methods_key);
  if (table.type != ZX_OBJECT) {
    table = zx_object(r, NULL, NULL, 0);
    zx_set(r, table, zx_utf8(r, "release"),
           zx_native_closure(r, release_object, NULL, 0));
    zx_set(r, table, zx_utf8(r, "type"), zx_native_closure(r, object_type, NULL, 0));
    zx_set(r, table, zx_utf8(r, "typeOf"),
           zx_native_closure(r, object_type_of, NULL, 0));
    love_add_data_methods(r, table, class_info);
    if (class_info == &love_image_data_class) {
      zx_set(r, table, zx_utf8(r, "encode"),
             zx_native_closure(r, love_encode_image, NULL, 0));
    }
    if (class_info == &love_image_class || class_info == &love_canvas_class) {
      for (const LoveFunction *m = love_texture_methods; m->name; m++) {
        zx_set(r, table, zx_utf8(r, m->name),
               zx_native_closure(r, m->function, NULL, 0));
      }
    }
    for (const LoveFunction *m = methods; m->name; m++) {
      zx_set(r, table, zx_utf8(r, m->name), zx_native_closure(r, m->function, NULL, 0));
    }
    love_set_registry(r, methods_key, table);
  }
  return zx_userdata(r, class_info, data, table);
}

void *love_check(const ZxValue *args, size_t n, size_t index, const ZxClass *class_info,
                 const char *function) {
  ZxValue value = love_argument(args, n, index);
  void *data = zx_userdata_data(value, class_info);
  if (!data) {
    zx_error("bad argument #%zu to '%s' (%s expected, got %s)", index + 1, function,
             class_info->name, love_is_nil(value) ? "no value" : zx_type_name(value));
  }
  return data;
}

ZxValue love_table(ZxRuntime *r) {
  return love_registry(r, "love");
}

ZxValue love_call(ZxRuntime *r, const char *callback, const ZxValue *args, size_t count,
                  int *called) {
  ZxValue fn = love_field(r, love_table(r), callback);
  if (called) {
    *called = fn.type == ZX_FUNCTION;
  }
  if (fn.type != ZX_FUNCTION) {
    return zx_void();
  }
  return zlua_call(r, 0, fn, args, count);
}

LOVE_NATIVE_VALUES(love_get_version);

LOVE_NATIVE(version_compatible) {
  double major, minor, patch;
  if (love_argument(args, n, 0).type == ZX_STRING) {
    char *s = love_string(r, args, n, 0, NULL, "isVersionCompatible");
    int a = 0, b = 0, c = 0, used = 0;
    int parts = sscanf(s, "%d.%d.%d%n", &a, &b, &c, &used);
    if (parts != 3) {
      parts = sscanf(s, "%d.%d%n", &a, &b, &used);
    }
    int ok = parts >= 2 && s[used] == 0;
    free(s);
    if (!ok) {
      return zx_boolean(0);
    }
    major = a;
    minor = b;
    patch = c;
  } else {
    major = love_number(r, args, n, 0, "isVersionCompatible");
    minor = love_number(r, args, n, 1, "isVersionCompatible");
    patch = love_optional(r, args, n, 2, 0, "isVersionCompatible");
  }
  return zx_boolean(major == 11 && minor >= 0 && minor <= 5 && minor == floor(minor) &&
                    patch == 0);
}

LOVE_NATIVE(deprecations) {
  return zx_boolean(zlua_truth(love_registry(r, "love.deprecations")));
}

LOVE_NATIVE(set_deprecations) {
  if (love_argument(args, n, 0).type != ZX_BOOLEAN) {
    zx_error("Expected boolean");
  }
  love_set_registry(r, "love.deprecations", args[0]);
  return love_nothing(r);
}

/* Registration */

extern const LoveFunction love_math_object_functions[];
extern const LoveFunction love_dynamics_functions[], love_joint_functions[];
extern const LoveFunction love_video_functions[], love_scene_functions[];
extern const LoveFunction love_data_functions[];
extern const LoveFunction love_thread_functions[];
extern const LoveFunction love_gamepad_functions[];

static const LoveFunction *const all_functions[] = {love_graphics_functions,
                                                    love_particle_functions,
                                                    love_physics_functions,
                                                    love_dynamics_functions,
                                                    love_joint_functions,
                                                    love_sound_functions,
                                                    love_shape_functions,
                                                    love_image_functions,
                                                    love_compressed_functions,
                                                    love_font_functions,
                                                    love_window_functions,
                                                    love_event_functions,
                                                    love_keyboard_functions,
                                                    love_mouse_functions,
#if !defined(__ANDROID__) && !defined(_WIN32)
                                                    love_video_functions,
#endif
                                                    love_data_functions,
                                                    love_thread_functions,
                                                    love_gamepad_functions,
                                                    love_timer_functions,
                                                    love_filesystem_functions,
                                                    love_file_functions,
                                                    love_math_functions,
                                                    love_math_object_functions,
                                                    love_audio_functions,
                                                    love_scene_functions,
                                                    love_system_functions,
                                                    love_touch_functions,
                                                    NULL};

void love_register_functions(ZxRuntime *r, const LoveFunction *functions) {
  for (const LoveFunction *f = functions; f->name; f++) {
    char name[128];
    snprintf(name, sizeof name, "love.%s.%s", f->module, f->name);
    char *stored = strdup(name);
    if (!stored) {
      zx_error("out of memory");
    }
    zx_register_native(r, stored, f->function);
  }
}

static ZxValue module_table(ZxRuntime *r, ZxValue love, const char *module) {
  ZxValue key = love_text(r, module);
  ZxValue table = zlua_table_get(love, key);
  if (!zlua_is_table(table)) {
    table = zlua_table(r, 0, 32);
    zlua_table_set(r, love, key, table);
  }
  return table;
}

/* These interfaces consume explicit byte lengths. Their closures can read
 * Lua strings directly without decoding binary data as UTF-8 first. */
static int accepts_bytes(const LoveFunction *f) {
  return !strcmp(f->module, "data") ||
         (!strcmp(f->module, "image") && !strcmp(f->name, "newImageData")) ||
         (!strcmp(f->module, "filesystem") &&
          (!strcmp(f->name, "write") || !strcmp(f->name, "append") ||
           !strcmp(f->name, "newFileData")));
}

/* love.open builds the `love` table once and stores it in the globals. */
LOVE_NATIVE(love_open) {
  (void)self;
  ZxValue love = love_table(r);
  if (!zlua_is_table(love)) {
    love = zlua_table(r, 0, 32);
    love_set_registry(r, "love", love);
    ZxValue live[] = {love, zx_void(), zx_void()};
    ZxRoots roots = {r->roots, live, 3};
    r->roots = &roots;
    live[1] = n > 1 ? args[1] : zlua_export(r, "lua", "accept_bytes");
    for (int group = 0; all_functions[group]; group++) {
      for (const LoveFunction *f = all_functions[group]; f->name; f++) {
        live[2] = zx_native_closure(r, f->function, NULL, 0);
        zlua_table_set(r, module_table(r, love, f->module), love_text(r, f->name),
                       live[2]);
        if (accepts_bytes(f)) {
          zx_call(r, live[1], live + 2, 1);
        }
      }
    }
    love_install_callbacks(r, love);
    ZxValue version[] = {zx_number(11), zx_number(5), zx_number(0),
                         love_text(r, "Mysterious Mysteries")};
    zlua_table_set(r, love, love_text(r, "_version"), love_text(r, "11.5"));
    zlua_table_set(r, love, love_text(r, "_version_major"), version[0]);
    zlua_table_set(r, love, love_text(r, "_version_minor"), version[1]);
    zlua_table_set(r, love, love_text(r, "_version_revision"), version[2]);
#ifdef __EMSCRIPTEN__
    zlua_table_set(r, love, love_text(r, "_os"), love_text(r, "Web"));
#elif defined(__ANDROID__)
    zlua_table_set(r, love, love_text(r, "_os"), love_text(r, "Android"));
#else
    zlua_table_set(r, love, love_text(r, "_os"), love_text(r, "Linux"));
#endif
    zlua_table_set(r, love, love_text(r, "_tao"), zx_boolean(1));
    love_set_registry(r, "love.deprecations", zx_boolean(0));
    zlua_table_set(r, love, love_text(r, "isVersionCompatible"),
                   zx_native_closure(r, version_compatible, NULL, 0));
    zlua_table_set(r, love, love_text(r, "hasDeprecationOutput"),
                   zx_native_closure(r, deprecations, NULL, 0));
    zlua_table_set(r, love, love_text(r, "setDeprecationOutput"),
                   zx_native_closure(r, set_deprecations, NULL, 0));
    zlua_table_set(r, love, love_text(r, "getVersion"),
                   zx_native_closure(r, love_get_version, NULL, 0));
    r->roots = roots.parent;
  }
  ZxValue globals = love_argument(args, n, 0);
  if (!zlua_is_table(globals)) {
    globals = zlua_globals(r);
  }
  zlua_table_set(r, globals, love_text(r, "love"), love);
  return love;
}

/* What love's love-draw grant gives an embedded guest: drawing, the clock
   and sounds. Input reaches it through its host; it has no window, events,
   files or system access, and loads pictures, fonts and sounds only from its
   own folder (love_read_for). */
static const char *const guest_functions[] = {"graphics.setColor",
                                              "graphics.getColor",
                                              "graphics.rectangle",
                                              "graphics.circle",
                                              "graphics.ellipse",
                                              "graphics.arc",
                                              "graphics.line",
                                              "graphics.polygon",
                                              "graphics.points",
                                              "graphics.print",
                                              "graphics.printf",
                                              "graphics.draw",
                                              "graphics.newImage",
                                              "graphics.newQuad",
                                              "graphics.newMesh",
                                              "graphics.newFont",
                                              "graphics.setFont",
                                              "graphics.getFont",
                                              "graphics.setLineWidth",
                                              "graphics.getLineWidth",
                                              "graphics.push",
                                              "graphics.pop",
                                              "graphics.translate",
                                              "graphics.scale",
                                              "graphics.rotate",
                                              "graphics.origin",
                                              "graphics.setScissor",
                                              "graphics.intersectScissor",
                                              "graphics.getScissor",
                                              "graphics.setBlendMode",
                                              "graphics.getWidth",
                                              "graphics.getHeight",
                                              "graphics.getDimensions",
                                              "timer.getTime",
                                              "audio.newSource",
                                              "audio.play",
                                              "audio.stop",
                                              NULL};

int love_guest(ZxRuntime *r) {
  return zlua_truth(love_registry(r, "guest"));
}

static int guest_function(const LoveFunction *f) {
  char name[128];
  snprintf(name, sizeof name, "%s.%s", f->module, f->name);
  for (int i = 0; guest_functions[i]; i++) {
    if (!strcmp(guest_functions[i], name)) {
      return 1;
    }
  }
  return 0;
}

/* love.open for a guest: the `love` table with only guest_functions. */
LOVE_NATIVE(love_open_guest) {
  (void)self;
  ZxValue love = love_table(r);
  if (!zlua_is_table(love)) {
    love = zlua_table(r, 0, 8);
    love_set_registry(r, "love", love);
    love_set_registry(r, "guest", zx_boolean(1));
    ZxRoots roots = {r->roots, &love, 1};
    r->roots = &roots;
    for (int group = 0; all_functions[group]; group++) {
      for (const LoveFunction *f = all_functions[group]; f->name; f++) {
        if (guest_function(f)) {
          zlua_table_set(r, module_table(r, love, f->module), love_text(r, f->name),
                         zx_native_closure(r, f->function, NULL, 0));
        }
      }
    }
    zlua_table_set(r, love, love_text(r, "_tao"), zx_boolean(1));
    r->roots = roots.parent;
  }
  ZxValue globals = love_argument(args, n, 0);
  if (!zlua_is_table(globals)) {
    globals = zlua_globals(r);
  }
  zlua_table_set(r, globals, love_text(r, "love"), love);
  return love;
}

static const ZxGuestBinding guest_love[] = {{"love.open", love_open_guest},
                                            {NULL, NULL}};

LOVE_NATIVE(love_get_version) {
  (void)self;
  (void)args;
  (void)n;
  ZxValue values[] = {zx_number(11), zx_number(5), zx_number(0),
                      love_text(r, "Mysterious Mysteries")};
  return zlua_pack(r, values, 4);
}

ZxValue love_run_native(ZxRuntime *r, ZxValue self, const ZxValue *args, size_t n);

#ifdef LOVE_CANNOT_WAIT
void love_cannot_wait(const char *what) {
  zx_error("%s has to wait, which this web build cannot do (ZIRAN_WEB_WAITS=0)", what);
}
#endif

/* love.ui is linked into programs that import modules/love/ui.ts. */
void love_ui_register(ZxRuntime *) __attribute__((weak));

void zx_love_register(ZxRuntime *r, void *platform) {
  (void)platform;
#ifdef __EMSCRIPTEN__
  love_browser_register(r);
#endif
#ifdef LOVE_CANNOT_WAIT
  love_save_load();
#endif
  zx_register_native(r, "love.open", love_open);
  zx_register_native(r, "love.methodRange", love_method_range);
  zx_register_native(r, "love.channelMap", love_channel_map);
  zx_register_native(r, "love.checkRange", love_check_range);
  zx_register_native(r, "love.callRange", love_call_range);
  zx_register_native(r, "love.checkRows", love_check_rows);
  zx_register_native(r, "love.countRows", love_count_rows);
  zx_register_native(r, "love.recordRange", love_record_range);
  zx_register_native(r, "love.arrayRange", love_array_range);
  zx_register_native(r, "love.denseTable", love_dense_table);
  zx_register_native(r, "love.run", love_run_native);
  zx_register_native(r, "love.getVersion", love_get_version);
  zx_register_native(r, "love.isVersionCompatible", version_compatible);
  zx_register_native(r, "love.hasDeprecationOutput", deprecations);
  zx_register_native(r, "love.setDeprecationOutput", set_deprecations);
  zx_register_guest_grant(r, "love-draw", guest_love);
  zx_register_guest_grant(r, "love-audio", love_audio_guest);
  for (int group = 0; all_functions[group]; group++) {
    love_register_functions(r, all_functions[group]);
  }
  love_register_data_batches(r);
  love_register_event_batches(r);
  love_register_shape_batches(r);
  love_register_physics_batches(r);
  love_register_graphics_batches(r);
  love_register_math_batches(r);
  love_register_image_batches(r);
  love_register_sound_batches(r);
  if (love_ui_register) {
    love_ui_register(r);
  }
}
