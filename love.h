#ifndef TAO_LOVE_H
#define TAO_LOVE_H

/*
 * Ziran's love module: the LÖVE 11 API in C. Every function is a native
 * named love.<module>.<function>, so Lua and TypeScript programs call the same
 * code. Lua programs that use the global `love` get it automatically.
 */

#include "zx/runtime.h"
#include "../lua/native.h"
#include "ziran_batch.h"

#include <stddef.h>
#include <stdint.h>

/* Natives */

typedef struct {
  const char *module, *name;
  ZxNative function;
} LoveFunction;

#define LOVE_UNUSED __attribute__((unused))

/* Whether an argument is a list or a record of another language: an ordinary
 * array or object. A compiled resource is an object too, but keeps its form. */
static inline int love_is_plain(ZxValue value) {
  if (value.type == ZX_ARRAY) {
    return !zlua_is_table(value) && !zlua_is_pack(value);
  }
  if (value.type != ZX_OBJECT) {
    return 0;
  }
  for (size_t i = 0; i < value.heap->length; i++) {
    if (zlua_named(value.heap->keys[i], "__ziranResource")) {
      return 0;
    }
  }
  return 1;
}

/* Calls FUNCTION with such values as the tables this module reads. */
ZxValue love_call_with_tables(ZxRuntime *, ZxNative function, ZxValue self,
                              const ZxValue *args, size_t n);

/* A native that sees every argument as it is, for values it keeps or hands on. */
#define LOVE_NATIVE_VALUES(name)                                                       \
  static ZxValue name(ZxRuntime *r LOVE_UNUSED, ZxValue self LOVE_UNUSED,              \
                      const ZxValue *args LOVE_UNUSED, size_t n LOVE_UNUSED)

/* An ordinary native. Optional arguments a caller left out may arrive as
 * trailing nothings; they do not count. */
#define LOVE_NATIVE(name)                                                              \
  static ZxValue name##_native(ZxRuntime *, ZxValue, const ZxValue *, size_t);         \
  static ZxValue name(ZxRuntime *r, ZxValue self, const ZxValue *args, size_t n) {     \
    while (n && args[n - 1].type == ZX_VOID) {                                         \
      n--;                                                                             \
    }                                                                                  \
    for (size_t i = 0; i < n; i++) {                                                   \
      if (love_is_plain(args[i])) {                                                    \
        return love_call_with_tables(r, name##_native, self, args, n);                 \
      }                                                                                \
    }                                                                                  \
    return name##_native(r, self, args, n);                                            \
  }                                                                                    \
  static ZxValue name##_native(ZxRuntime *r LOVE_UNUSED, ZxValue self LOVE_UNUSED,     \
                               const ZxValue *args LOVE_UNUSED, size_t n LOVE_UNUSED)

void love_register_graphics_batches(ZxRuntime *);
int love_draw_positions(ZxNative, ZxNumberBatch *, ZxValue *, double);
void love_register_shape_batches(ZxRuntime *);
void love_register_physics_batches(ZxRuntime *);
void love_register_data_batches(ZxRuntime *);
void love_register_event_batches(ZxRuntime *);
void love_register_math_batches(ZxRuntime *);
void love_register_image_batches(ZxRuntime *);
int love_paste_images(ZxNative, ZxValue, const ZxNumberBatch *);
int love_map_channels(ZxNative, ZxValue, const ZxValue *);
void love_register_sound_batches(ZxRuntime *);
int love_repeating_samples(ZxNative, const ZxNumberBatch *, uint32_t);
void love_register_functions(ZxRuntime *, const LoveFunction *functions);
extern const LoveFunction love_graphics_functions[], love_shape_functions[],
    love_image_functions[], love_compressed_functions[], love_font_functions[],
    love_window_functions[], love_event_functions[], love_keyboard_functions[],
    love_mouse_functions[], love_timer_functions[], love_filesystem_functions[],
    love_file_functions[], love_math_functions[], love_system_functions[],
    love_audio_functions[], love_touch_functions[];
extern const LoveFunction love_particle_functions[], love_physics_functions[],
    love_sound_functions[];
extern const ZxClass love_random_class;
extern const ZxGuestBinding love_audio_guest[];

/* Values */

ZxValue love_text(ZxRuntime *, const char *text);
ZxValue love_values(ZxRuntime *, const ZxValue *values, size_t count);
ZxValue love_nothing(ZxRuntime *);
ZxValue love_argument(const ZxValue *args, size_t n, size_t index);
int love_is_nil(ZxValue);
#if defined(__EMSCRIPTEN__) && !defined(ZIRAN_WEB_HOST_SUSPENSION)
/* A web build made with ZIRAN_WEB_WAITS=0 cannot stop inside a call. */
#define LOVE_CANNOT_WAIT 1
_Noreturn void love_cannot_wait(const char *what);
void love_save_load(void);
/* False while the browser still decodes this picture. */
int love_image_ready(const unsigned char *bytes, size_t length);
void love_save_changed(void);
#endif
double love_number(ZxRuntime *r, const ZxValue *args, size_t n, size_t index,
                   const char *function);
double love_optional(ZxRuntime *r, const ZxValue *args, size_t n, size_t index,
                     double fallback, const char *function);
int love_boolean(const ZxValue *args, size_t n, size_t index, int fallback);
char *love_string(ZxRuntime *, const ZxValue *args, size_t n, size_t index,
                  size_t *length, const char *function);
ZxValue love_field(ZxRuntime *, ZxValue table, const char *key);
ZxValue love_registry(ZxRuntime *, const char *key);
void love_set_registry(ZxRuntime *, const char *key, ZxValue value);
ZxValue love_object(ZxRuntime *, const ZxClass *, void *data, const char *methods_key,
                    const LoveFunction *methods);
void *love_check(const ZxValue *args, size_t n, size_t index, const ZxClass *,
                 const char *function);
ZxValue love_table(ZxRuntime *);
ZxValue love_call(ZxRuntime *, const char *callback, const ZxValue *args, size_t count,
                  int *called);

/* Lifecycle */

typedef struct {
  char title[256], identity[256];
  int width, height, min_width, min_height;
  int resizable, fullscreen, vsync, msaa, borderless, centered, exclusive_save;
  int fullscreen_exclusive;
  int default_loop;
} LoveSettings;

void love_boot(ZxRuntime *);
void love_install_callbacks(ZxRuntime *, ZxValue love);
#if !defined(__ANDROID__) && !defined(__EMSCRIPTEN__)
int love_lock_save_directory(void);
#endif
void love_settings_from_conf(ZxRuntime *, LoveSettings *);
extern LoveSettings love_settings;
extern int love_booted;

/* Window backend */

int love_window_open(const LoveSettings *);
void love_window_close(void);
#ifdef __EMSCRIPTEN__
void love_browser_register(ZxRuntime *);
void love_browser_set_vsync(int);
void love_window_dispose(void);
#endif
#if !defined(__EMSCRIPTEN__) && !defined(_WIN32) && !defined(__ANDROID__)
int love_posix_open_url(const char *url);
#endif
int love_window_is_open(void);
void love_window_present(void);
#if defined(__linux__) && !defined(__ANDROID__) && !defined(__EMSCRIPTEN__)
int love_window_preserved(void);
#endif
void love_window_size(int *width, int *height);
void love_window_set_title(const char *title);
void love_window_pump(ZxRuntime *);
int love_window_has_focus(void);
void love_window_set_size(int width, int height, const LoveSettings *);
#ifndef __ANDROID__
void love_window_set_cursor(int system);
int love_window_set_fullscreen(int enabled);
int love_window_fullscreen(void);
void love_window_desktop_size(int *width, int *height);
#endif

/* Events */

void love_gamepad_step(ZxRuntime *);
void love_thread_step(ZxRuntime *);
void love_event_push(ZxRuntime *, const char *name, const ZxValue *args, size_t count);
int love_event_take(ZxRuntime *, ZxValue *pack);
void love_event_clear(ZxRuntime *);
int love_event_pending(ZxRuntime *);
/* Pause what plays while the game waits in the background, and go on with it. */
void love_audio_suspend(ZxRuntime *);
void love_audio_resume(ZxRuntime *);

/* Input state */

void love_key_set(const char *key, const char *scancode, int down);
int love_key_down(const char *key);
void love_key_clear(void);
#ifndef __ANDROID__
void love_window_cursor_visible(int visible);
#endif
/* The on-screen keyboard of a field. LoveActivity.java has the same numbers. */
enum {
  LOVE_KEYBOARD_NONE,
  LOVE_KEYBOARD_TEXT,
  LOVE_KEYBOARD_DIGITS,
  LOVE_KEYBOARD_DECIMAL,
  LOVE_KEYBOARD_PHONE,
  LOVE_KEYBOARD_EMAIL,
  LOVE_KEYBOARD_URL,
};

/* Shows or hides the on-screen keyboard where the platform has one. */
void love_window_text_input(int keyboard);
/* Clipboard text as allocated UTF-8 or NULL; writing takes ownership. */
char *love_clipboard_read(void);
void love_clipboard_write(char *text);
void love_mouse_set_position(double x, double y);
void love_mouse_set_button(int button, int down);
double love_mouse_x(void), love_mouse_y(void);

enum { LOVE_TOUCH_SLOTS = 16 };

typedef struct {
  int32_t id;
  int used;
  double x, y, pressure;
} LoveTouch;

extern LoveTouch love_touches[LOVE_TOUCH_SLOTS];
LoveTouch *love_touch_find(int32_t id);
LoveTouch *love_touch_begin(int32_t id, double x, double y);
void love_touch_event(ZxRuntime *, const char *name, int32_t id, double x, double y,
                      double dx, double dy, double pressure);
/* Confines the pointer when GRABBED, and keeps it recentered for delta
   reporting when RELATIVE; platforms without pointer support ignore it. */
void love_window_mouse_constraint(int grabbed, int relative);

/* Graphics */

typedef ZmAffine LoveMatrix;

typedef ZmColor LoveColor;

typedef struct {
  unsigned id;
  int width, height, min_nearest, mag_nearest;
  int wrap_s, wrap_t, wrap_r;
  int levels;
  const char *compressed_format;
  int type, slices, mipmap, linear, unreadable, opaque;
  int mip_filter, depth_compare;
  float dpi, mip_sharpness;
  const char *format;
  size_t bytes;
} LoveTexture;

void love_graphics_start(int width, int height);
void love_graphics_stop(void);
void love_font_stop(void);
void love_graphics_begin_frame(void);
void love_graphics_present(void);
void love_graphics_flush(void);
void love_graphics_reset(void);
void love_graphics_resize(int width, int height);
/* Pixels per drawing unit: the display density on phones, 1 on desktops. */
void love_graphics_set_dpi(float scale);
float love_graphics_dpi(void);
/* Window pixels behind the system bars, which the game does not draw on. */
void love_graphics_set_insets(int top, int bottom);
/* The game's drawing area in units. */
void love_graphics_size(int *width, int *height);
LoveColor love_graphics_color(void);
const LoveMatrix *love_graphics_transform(void);
void love_graphics_quad(const LoveTexture *texture, const float position[8],
                        const float uv[8], LoveColor color);
void love_graphics_triangles(const LoveTexture *texture, const float *xy, size_t count,
                             LoveColor color);
void love_graphics_point(LoveMatrix m, float x, float y, float *out);
/* Triangles in target pixels with texture coordinates, untransformed. */
void love_graphics_mesh(const LoveTexture *texture, const float *xy, const float *uv,
                        size_t count, LoveColor color);
/* The same with a colour per vertex. */
void love_graphics_colored_mesh(const LoveTexture *texture, const float *xy,
                                const float *uv, const LoveColor *colors, size_t count);
/* The same with a per-vertex alpha multiplier. */
void love_graphics_mesh_alpha(const LoveTexture *texture, const float *xy,
                              const float *uv, const float *alpha, size_t count,
                              LoveColor color);
/* Clips later drawing to RECT in target pixels; NULL removes the clip. The
   previous clip is written to SAVED, which returns whether one was set. */
int love_graphics_clip(const int *rect, int saved[4]);
/* Draws into a transparent layer until the matching end, which composites
   the layer once with ALPHA over the previous target. */
void love_graphics_layer_begin(void);
void love_graphics_layer_end(float alpha);
void love_graphics_target_size(int *width, int *height);
LoveTexture love_texture_create(int width, int height, const unsigned char *rgba,
                                int nearest);
void love_texture_update(LoveTexture *, int x, int y, int width, int height,
                         const unsigned char *rgba);
void love_texture_add_glyph(LoveTexture *, int x, int y, int width, int height,
                            const unsigned char *rgba);
void love_texture_filters(LoveTexture *, int min_nearest, int mag_nearest);
void love_filter_arguments(ZxRuntime *, const ZxValue *, size_t, int *min, int *mag);
LoveMatrix love_local_matrix(ZxRuntime *r, const ZxValue *, size_t, size_t);
LoveMatrix love_transform_matrix(const ZxValue *, size_t);
void love_texture_destroy(LoveTexture *);
int love_default_nearest(void);
LoveMatrix love_matrix_compose(double x, double y, double angle, double sx, double sy,
                               double ox, double oy, double kx, double ky);
LoveMatrix love_matrix_multiply(LoveMatrix a, LoveMatrix b);
float love_line_width(void);
float love_point_size(void);
extern const LoveFunction love_texture_methods[];
int love_image_integer(ZxRuntime *r, const ZxValue *args, size_t n, size_t index,
                       const char *function);

typedef struct {
  int width, height;
  unsigned char *pixels;
  size_t *owners;
  int pinned, rgba16;
} LoveImageData;

static inline size_t love_pixel_size(const LoveImageData *image) {
  return image->rgba16 ? 8 : 4;
}

static inline size_t love_image_size(const LoveImageData *image) {
  return (size_t)image->width * image->height * love_pixel_size(image);
}

void love_image_rgba8(unsigned char *out, const LoveImageData *image);

void love_image_pin(LoveImageData *image);

const unsigned char *love_sound_bytes(ZxValue, size_t *);
const unsigned char *love_glyph_bytes(ZxValue, size_t *);
const unsigned char *love_data_bytes(ZxValue, size_t *);
ZxValue love_encode_image(ZxRuntime *, ZxValue, const ZxValue *, size_t);
void love_add_data_methods(ZxRuntime *, ZxValue, const ZxClass *);
/* Takes ownership of a malloc-allocated, tightly packed RGBA8 pixel array. */
ZxValue love_image_data(ZxRuntime *r, int width, int height, unsigned char *pixels);

/* Images and quads, used by draw */

typedef ZmRegion LoveQuad;

extern const ZxClass love_image_class, love_quad_class, love_canvas_class,
    love_font_class, love_image_data_class;
LoveTexture *love_drawable_texture(ZxValue value);
LoveTexture *love_canvas_texture(ZxValue value);
/* Decodes PNG, JPEG, BMP, TGA, GIF or WebP bytes into allocated RGBA pixels. */
unsigned char *love_image_decode(const unsigned char *bytes, size_t length, int *width,
                                 int *height);

int love_draw_video(ZxValue, LoveMatrix, LoveColor);
int love_draw_text(ZxValue, LoveMatrix, LoveColor);
int love_draw_particles(ZxValue drawable, LoveMatrix transform, LoveColor color);
void love_draw_quad(const LoveTexture *, const LoveQuad *, LoveMatrix, LoveColor);

/* Fonts */

typedef struct LoveFont LoveFont;
LoveFont *love_font_default(ZxRuntime *);
void love_font_print(LoveFont *, const char *text, size_t length, LoveMatrix m,
                     LoveColor color);
void love_font_printf(LoveFont *, const char *text, size_t length, double limit,
                      const char *align, LoveMatrix m, LoveColor color);
LoveFont *love_font_current(ZxRuntime *);
void love_font_set_ui_face(unsigned char *bytes, size_t length);
/* System fonts by CSS family list, weight (100 to 900) and style, with
   missing glyphs drawn from other system fonts. */
LoveFont *love_font_system(const char *families, float size, int weight, int italic);
float love_font_width(LoveFont *, const char *text, size_t length, float spacing);
/* Draws one line in target pixels with its top edge at TOP. */
void love_font_draw(LoveFont *, const char *text, size_t length, float x, float top,
                    float spacing, LoveColor color);
void love_font_metrics(LoveFont *, int *ascent, int *descent);

/* Filesystem */

unsigned char *love_read_file(const char *path, size_t *length);
/* Whether R is an embedded guest opened with love's love-draw grant. */
int love_guest(ZxRuntime *r);
/* The file loaders' read: a guest reads only below its image's folder. */
unsigned char *love_read_for(ZxRuntime *r, const char *path, size_t *length);
const char *love_source_directory(void);

/* Android host hooks, implemented by window_android.c. */
#ifdef __ANDROID__
unsigned char *love_android_decode_webp(const unsigned char *bytes, size_t length,
                                        int *width, int *height);
unsigned char *love_android_asset_read(const char *path, size_t *length);
int love_android_asset_info(const char *path, size_t *length);
char **love_android_asset_items(const char *path, size_t *count);
int love_android_open_url(const char *url);
#endif

/* Timer */

double love_time(void);
double love_timer_step(void);
#endif
