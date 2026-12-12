#include "love.h"
#include "file.h"
#include "../raster/theora_stream.h"
#include <math.h>

typedef struct {
  ZrTheora movie;
  char *name;
  double cursor, start;
  int playing;
} Stream;

typedef struct {
  ZxValue stream, source;
  LoveTexture texture;
  unsigned char *pixels;
  size_t frame;
  int min, mag;
} Video;

static void close_stream(void *ptr) {
  Stream *s = ptr;
  zr_theora_close(&s->movie);
  free(s->name);
  free(s);
}

static void close_video(void *ptr) {
  Video *v = ptr;
  if (v->texture.id) {
    love_texture_destroy(&v->texture);
  }
  free(v->pixels);
  free(v);
}

static void trace_video(void *ptr, void (*mark)(ZxValue)) {
  Video *v = ptr;
  mark(v->stream);
  mark(v->source);
}

static const ZxClass stream_class = {.name = "VideoStream", .finalize = close_stream},
                     video_class = {"Video", close_video, trace_video};
static const LoveFunction stream_methods[], video_methods[];

static Stream *stream(ZxValue value) {
  Video *v = zx_userdata_data(value, &video_class);
  if (v) {
    value = v->stream;
  }
  return love_check(&value, 1, 0, &stream_class, "VideoStream");
}

#define STREAM stream(love_argument(args, n, 0))
#define VIDEO ((Video *)love_check(args, n, 0, &video_class, "Video"))

static double position(Stream *s) {
  double t = s->cursor + (s->playing ? love_time() - s->start : 0);
  double end = s->movie.count / s->movie.fps;
  if (t >= end) {
    s->playing = 0;
    return s->cursor = end;
  }
  return t;
}

static void control(ZxRuntime *r, ZxValue value, const char *name, double time) {
  Video *v = zx_userdata_data(value, &video_class);
  if (v && !love_is_nil(v->source)) {
    ZxValue method = zx_get(r, v->source, zx_utf8(r, name));
    zx_lua_call(r, 0, method, (ZxValue[]){zx_number(time)}, time >= 0 ? 1 : 0);
  }
}

LOVE_NATIVE(play) {
  Stream *s = STREAM;
  if (!s->playing) {
    control(r, args[0], "play", -1);
    s->start = love_time();
    s->playing = 1;
  }
  return love_nothing(r);
}

LOVE_NATIVE(pause_stream) {
  Stream *s = STREAM;
  s->cursor = position(s);
  s->playing = 0;
  control(r, args[0], "pause", -1);
  return love_nothing(r);
}

LOVE_NATIVE(tell) {
  return zx_number(position(STREAM));
}

LOVE_NATIVE(is_playing) {
  Stream *s = STREAM;
  position(s);
  return zx_boolean(s->playing);
}

static void seek_to(ZxRuntime *r, ZxValue value, double time) {
  Stream *s = stream(value);
  if (!isfinite(time) || time < 0) {
    zx_error("Invalid video position");
  }
  s->cursor = fmin(time, s->movie.count / s->movie.fps);
  s->start = love_time();
  control(r, value, "seek", s->cursor);
}

LOVE_NATIVE(seek) {
  double time = love_number(args, n, 1, "seek");
  seek_to(r, args[0], time);
  return love_nothing(r);
}

LOVE_NATIVE(rewind_video) {
  seek_to(r, love_argument(args, n, 0), 0);
  return love_nothing(r);
}

LOVE_NATIVE(filename) {
  return love_text(r, STREAM->name);
}

LOVE_NATIVE(width) {
  return zx_number(STREAM->movie.info.pic_width);
}

LOVE_NATIVE(height) {
  return zx_number(STREAM->movie.info.pic_height);
}

LOVE_NATIVE(dimensions) {
  Stream *s = STREAM;
  return love_values(r,
                     (ZxValue[]){zx_number(s->movie.info.pic_width),
                                 zx_number(s->movie.info.pic_height)},
                     2);
}

LOVE_NATIVE(get_stream) {
  return VIDEO->stream;
}

LOVE_NATIVE(get_source) {
  return VIDEO->source;
}

LOVE_NATIVE(set_source) {
  Video *v = VIDEO;
  ZxValue source = love_argument(args, n, 1);
  if (!love_is_nil(source) &&
      (source.type != ZX_USERDATA || strcmp(zx_type_name(source), "Source"))) {
    zx_error("Expected audio Source");
  }
  v->source = source;
  return love_nothing(r);
}

LOVE_NATIVE(set_filter) {
  Video *v = VIDEO;
  love_filter_arguments(r, args, n, &v->min, &v->mag);
  if (v->texture.id) {
    love_texture_filters(&v->texture, v->min, v->mag);
  }
  return love_nothing(r);
}

LOVE_NATIVE(get_filter) {
  Video *v = VIDEO;
  return love_values(r,
                     (ZxValue[]){love_text(r, v->min ? "nearest" : "linear"),
                                 love_text(r, v->mag ? "nearest" : "linear"),
                                 zx_number(1)},
                     3);
}

LOVE_NATIVE(object_type) {
  return love_text(r, zx_type_name(args[0]));
}

LOVE_NATIVE(type_of) {
  char *key = love_string(r, args, n, 1, NULL, "typeOf");
  int ok = !strcmp(key, "Object") || !strcmp(key, zx_type_name(args[0])) ||
           (!strcmp(key, "Drawable") && zx_userdata_data(args[0], &video_class));
  free(key);
  return zx_boolean(ok);
}

#define METHOD(k, f) {NULL, k, f}
#define PLAYBACK                                                                       \
  METHOD("type", object_type), METHOD("typeOf", type_of), METHOD("play", play),        \
      METHOD("pause", pause_stream), METHOD("isPlaying", is_playing),                  \
      METHOD("tell", tell), METHOD("seek", seek), METHOD("rewind", rewind_video)
static const LoveFunction stream_methods[] = {
    PLAYBACK, METHOD("getFilename", filename), {0}};
static const LoveFunction video_methods[] = {PLAYBACK,
                                             METHOD("getWidth", width),
                                             METHOD("getHeight", height),
                                             METHOD("getDimensions", dimensions),
                                             METHOD("getStream", get_stream),
                                             METHOD("getSource", get_source),
                                             METHOD("setSource", set_source),
                                             METHOD("getFilter", get_filter),
                                             METHOD("setFilter", set_filter),
                                             {0}};

LOVE_NATIVE(new_stream) {
  ZxValue input = love_argument(args, n, 0);
  if (input.type == ZX_USERDATA && (!strcmp(zx_type_name(input), "File") ||
                                    !strcmp(zx_type_name(input), "FileData"))) {
    input = zx_lua_call(r, 0, zx_get(r, input, zx_utf8(r, "getFilename")), NULL, 0);
  }
  char *name = love_string(r, &input, 1, 0, NULL, "newVideoStream");
  size_t size;
  const uint8_t *data = love_file_data_bytes(args[0], &size);
  uint8_t *owned = NULL;
  if (!data) {
    data = owned = love_read_file(name, &size);
  }
  Stream *s = calloc(1, sizeof *s);
  int ok = s && data && zr_theora_open(&s->movie, data, size);
  free(owned);
  if (!ok) {
    free(name);
    free(s);
    zx_error("Cannot decode Ogg Theora video");
  }
  s->name = name;
  return love_object(r, &stream_class, s, "VideoStream", stream_methods);
}

LOVE_NATIVE(new_video) {
  ZxValue input = love_argument(args, n, 0);
  if (!zx_userdata_data(input, &stream_class)) {
    input = new_stream(r, self, args, n);
  }
  Stream *s = stream(input);
  ZxValue source = zx_void(), audio = love_field(r, love_argument(args, n, 1), "audio");
  if (s->movie.audio && (love_is_nil(audio) || zx_lua_truth(audio))) {
    ZxValue fn = love_field(r, love_field(r, love_table(r), "audio"), "newSource");
    source = zx_lua_call(r, 0, fn,
                         (ZxValue[]){love_text(r, s->name), love_text(r, "stream")}, 2);
  } else if (!s->movie.audio && zx_lua_truth(audio)) {
    zx_error("Video has no audio track");
  }
  Video *v = calloc(1, sizeof *v);
  if (!v) {
    zx_error("Out of memory");
  }
  v->stream = input;
  v->source = source;
  v->frame = SIZE_MAX;
  v->min = v->mag = love_default_nearest();
  return love_object(r, &video_class, v, "Video", video_methods);
}

int love_draw_video(ZxValue value, LoveMatrix transform, LoveColor color) {
  Video *v = zx_userdata_data(value, &video_class);
  if (!v) {
    return 0;
  }
  Stream *s = stream(value);
  size_t index = (size_t)(position(s) * s->movie.fps);
  if (index >= s->movie.count) {
    index = s->movie.count - 1;
  }
  if (index != v->frame) {
    int w = s->movie.info.pic_width, h = s->movie.info.pic_height;
    if (!v->pixels) {
      v->pixels = malloc((size_t)w * h * 4);
    }
    if (!v->pixels || !zr_theora_frame(&s->movie, index, v->pixels)) {
      zx_error("Invalid video frame");
    }
    if (!v->texture.id) {
      v->texture = love_texture_create(w, h, v->pixels, v->min);
      love_texture_filters(&v->texture, v->min, v->mag);
    } else {
      love_graphics_flush();
      love_texture_update(&v->texture, 0, 0, w, h, v->pixels);
    }
    v->frame = index;
  }
  love_draw_quad(&v->texture, NULL, transform, color);
  return 1;
}

const LoveFunction love_video_functions[] = {
    {"video", "newVideoStream", new_stream}, {"graphics", "newVideo", new_video}, {0}};
