#include "love.h"
#include "sound.h"

#include "zx/heap.h"
#include "../json/host.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "file.h"
#include "reader-native.h"
#include "../audio/decode.h"
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

/* Keep values in LÖVE units until a voice is submitted. Each mixer voice is
   retained in the runtime registry while playing, including during pause. */
typedef struct {
  int kind;
  double volume, low, high;
} Filter;

typedef struct {
  uint32_t id;
  size_t frames;
} Buffer;

enum { POS, VEL, DIR, CONE, LIMITS, DISTANCES, PITCH, ROLLOFF, AIR };

static const char *const parameters[][4] = {
    {"x", "y", "z"},
    {"vx", "vy", "vz"},
    {"dx", "dy", "dz"},
    {"coneInner", "coneOuter", "coneOuterGain", "coneOuterHigh"},
    {"minVolume", "maxVolume"},
    {"refDist", "maxDist"},
    {"rate"},
    {"rolloff"},
    {"air"}};
static const char *const filters[] = {"none", "lowpass", "highpass", "bandpass"};

typedef struct {
  ZxRuntime *mixer;
  uint32_t resource;
  double voice, volume, offset, params[9][4];
  int looping, paused, relative, stream;
  LovePcm pcm;
  Filter filter, wet;
  char send[32];
  size_t capacity, count, consumed, voice_slot;
  Buffer queue[64];
} LoveSource;

static const ZxClass source_class = {.name = "Source", .finalize = free};

static double master(ZxRuntime *r) {
  ZxValue v = love_registry(r, "audio.volume");
  return v.type == ZX_NUMBER ? v.number : 1;
}

static ZxValue voices(ZxRuntime *r) {
  ZxValue v = love_registry(r, "audio.voices");
  if (v.type != ZX_ARRAY) {
    v = zx_array(r, NULL, 0);
    love_set_registry(r, "audio.voices", v);
  }
  return v;
}

static ZxValue request(ZxRuntime *r, ZxRuntime *mixer, const char *text) {
  ZxValue service = zx_service(mixer, zx_utf8(mixer, "audio"));
  ZxValue body = zx_utf8(mixer, text);
  ZxValue reply;
  if (mixer == r) {
    reply = zx_call(r, service, &body, 1);
  } else {
    int ok = zx_protected_call(mixer, service, &body, 1, &reply);
    zx_raise_runtime(r);
    if (!ok || reply.type != ZX_STRING) {
      return zx_void();
    }
    reply = zx_string(r, reply.heap->text, reply.heap->length);
  }
  if (reply.type != ZX_STRING) {
    return zx_void();
  }
  ZiranJsonHostResult decoded = ziran_json_host_read(r, reply);
  if (decoded.error) {
    zx_error("Invalid audio service reply at %zu: %s", decoded.offset, decoded.error);
  }
  ZxValue parsed = decoded.value;
  if (parsed.type != ZX_OBJECT ||
      zx_get(r, parsed, zx_utf8(r, "error")).type != ZX_VOID) {
    return zx_void();
  }
  return parsed;
}

static double reply_number(ZxRuntime *r, ZxValue reply, const char *key,
                           double fallback) {
  if (reply.type != ZX_OBJECT) {
    return fallback;
  }
  ZxValue value = zx_get(r, reply, zx_utf8(r, key));
  return value.type == ZX_NUMBER ? value.number : fallback;
}

static ZxValue command(ZxRuntime *r, LoveSource *s, ZxValue q) {
  ZiranJsonHostResult encoded = ziran_json_host_write(r, q);
  if (encoded.error) {
    zx_error("Cannot encode audio command: %s", encoded.error);
  }
  char *text = zx_to_utf8(r, encoded.value);
  ZxValue result = request(r, s->mixer, text);
  free(text);
  return result;
}

static void put(ZxRuntime *r, ZxValue q, const char *k, ZxValue v) {
  zx_set(r, q, zx_utf8(r, k), v);
}

static ZxValue packet(ZxRuntime *r, const char *op, LoveSource *s) {
  ZxValue q = zx_object(r, NULL, NULL, 0);
  put(r, q, "op", zx_utf8(r, op));
  if (s->voice) {
    put(r, q, "id", zx_number(s->voice));
  }
  return q;
}

static ZxValue control(ZxRuntime *r, LoveSource *s, const char *op) {
  char text[96];
  snprintf(text, sizeof text, "{\"op\":\"%s\",\"id\":%.0f}", op, s->voice);
  return request(r, s->mixer, text);
}

static int playing(ZxRuntime *r, LoveSource *s) {
  return s->voice && !s->paused &&
         zx_truth(love_field(r, control(r, s, "playing"), "playing"));
}

static double position(ZxRuntime *r, LoveSource *s) {
  return s->voice ? reply_number(r, control(r, s, "tell"), "frames", 0) / AUDIO_RATE
                  : s->offset;
}

static void move_to(ZxRuntime *r, LoveSource *s, double t) {
  if (!s->voice) {
    s->offset = t;
    return;
  }
  ZxValue q = packet(r, "seek", s);
  put(r, q, "seconds", zx_number(t));
  command(r, s, q);
}

static void stop(ZxRuntime *r, LoveSource *s) {
  if (s->voice) {
    control(r, s, "stop");
    ZxValue active = voices(r);
    /* A completed voice may already have been removed by collect_voices. */
    if (s->voice_slot < active.heap->length &&
        zx_userdata_data(active.heap->items[s->voice_slot], &source_class) == s) {
      zx_set(r, active, zx_number(s->voice_slot), zx_void());
    }
  }
  s->voice = 0;
  s->paused = 0;
  s->offset = 0;
  s->count = s->consumed = 0;
  if (s->capacity) {
    s->pcm.frames = 0;
  }
}

static void pause_voice(ZxRuntime *r, LoveSource *s) {
  if (playing(r, s)) {
    control(r, s, "pause");
    s->paused = 1;
  }
}

static void configure(ZxRuntime *r, LoveSource *s, ZxValue q) {
  for (size_t i = 0; i < 9; i++) {
    for (size_t j = 0; j < 4 && parameters[i][j]; j++) {
      double v = s->params[i][j];
      if (i == CONE && j < 2) {
        v *= 180 / M_PI;
      }
      put(r, q, parameters[i][j], zx_number(v));
    }
  }
  put(r, q, "mono", zx_number(s->pcm.channels == 1));
  put(r, q, "relative", zx_boolean(s->relative));
  put(r, q, "filter", zx_utf8(r, filters[s->filter.kind]));
  put(r, q, "filterVolume", zx_number(s->filter.volume));
  put(r, q, "filterLow", zx_number(s->filter.low));
  put(r, q, "filterHigh", zx_number(s->filter.high));
  put(r, q, "send", zx_utf8(r, s->send));
  put(r, q, "sendVolume", zx_number(s->wet.kind ? s->wet.volume : 1));
  put(r, q, "sendFilter", zx_utf8(r, filters[s->wet.kind]));
  put(r, q, "sendLow", zx_number(s->wet.low));
  put(r, q, "sendHigh", zx_number(s->wet.high));
}

static void refresh(ZxRuntime *r, LoveSource *s) {
  if (s->voice) {
    ZxValue q = packet(r, "voiceState", s);
    put(r, q, "loop", zx_boolean(s->looping));
    configure(r, s, q);
    command(r, s, q);
  }
}

static void parts(ZxRuntime *r, ZxValue q, const Buffer *buffers, size_t count) {
  ZxValue a = zx_array(r, NULL, 0);
  for (size_t i = 0; i < count; i++) {
    ZxValue id = zx_number(buffers[i].id), key = zx_utf8(r, "sound");
    zx_set(r, a, zx_number(i), zx_object(r, &key, &id, 1));
  }
  put(r, q, "parts", a);
}

/* Keep playing and paused sources alive independently of the mixer IDs.
 * Compact stopped slots and completed one-shots every 32 starts. */
static void collect_voices(ZxRuntime *r) {
  ZxValue active = voices(r);
  size_t kept = 0;
  for (size_t i = 0; i < active.heap->length; i++) {
    ZxValue v = active.heap->items[i];
    LoveSource *s = zx_userdata_data(v, &source_class);
    if (s && (s->paused || playing(r, s))) {
      s->voice_slot = kept;
      if (kept != i) {
        zx_set(r, active, zx_number(kept), v);
      }
      kept++;
    }
  }
  zx_set(r, active, zx_utf8(r, "length"), zx_number(kept));
}

static int play(ZxRuntime *r, ZxValue value) {
  LoveSource *s = love_check(&value, 1, 0, &source_class, "play");
  if (s->paused) {
    control(r, s, "resume");
    s->paused = 0;
    return playing(r, s);
  }
  if (playing(r, s)) {
    return 1;
  }
  if (s->voice) {
    stop(r, s);
  }
  if (s->capacity && !s->count) {
    return 0;
  }
  ZxValue q = packet(r, "play", s);
  put(r, q, "volume", zx_number(s->volume * master(r)));
  put(r, q, "loop", zx_boolean(s->looping));
  if (s->capacity) {
    put(r, q, "queue", zx_boolean(1));
    parts(r, q, s->queue, s->count);
  } else {
    put(r, q, "sound", zx_number(s->resource));
  }
  configure(r, s, q);
  s->voice = reply_number(r, command(r, s, q), "id", 0);
  if (!s->voice) {
    return 0;
  }
  if (!((uint64_t)s->voice % 32)) {
    collect_voices(r);
  }
  ZxValue active = voices(r);
  s->voice_slot = active.heap->length;
  zx_array_push(r, active, value);
  if (s->offset > 0) {
    move_to(r, s, s->offset);
    s->offset = 0;
  }
  return 1;
}

#define SOURCE ((LoveSource *)love_check(args, n, 0, &source_class, __func__))

LOVE_NATIVE(source_play) {
  (void)SOURCE;
  return zx_boolean(play(r, args[0]));
}

LOVE_NATIVE(source_stop) {
  stop(r, SOURCE);
  return love_nothing(r);
}

LOVE_NATIVE(source_pause) {
  pause_voice(r, SOURCE);
  return love_nothing(r);
}

LOVE_NATIVE(source_is_playing) {
  return zx_boolean(playing(r, SOURCE));
}

static void adjust_volume(ZxRuntime *r, LoveSource *s) {
  if (s->voice) {
    ZxValue q = packet(r, "volume", s);
    put(r, q, "volume", zx_number(s->volume * master(r)));
    command(r, s, q);
  }
}

LOVE_NATIVE(source_set_volume) {
  LoveSource *s = SOURCE;
  s->volume = love_number(r, args, n, 1, "setVolume");
  adjust_volume(r, s);
  return love_nothing(r);
}

LOVE_NATIVE(source_get_volume) {
  return zx_number(SOURCE->volume);
}

LOVE_NATIVE(source_set_looping) {
  LoveSource *s = SOURCE;
  int b = love_boolean(args, n, 1, 0);
  if (b && (s->mixer != r || s->capacity)) {
    zx_error("This Source cannot loop");
  }
  s->looping = b;
  refresh(r, s);
  return love_nothing(r);
}

LOVE_NATIVE(source_is_looping) {
  return zx_boolean(SOURCE->looping);
}

LOVE_NATIVE(source_relative) {
  return zx_boolean(SOURCE->relative);
}

LOVE_NATIVE(set_relative) {
  LoveSource *s = SOURCE;
  if (s->pcm.channels > 1) {
    zx_error("Expected mono Source");
  }
  s->relative = love_boolean(args, n, 1, 0);
  refresh(r, s);
  return love_nothing(r);
}

static int samples(ZxRuntime *r, const ZxValue *args, size_t n, size_t i) {
  if (love_is_nil(love_argument(args, n, i))) {
    return 0;
  }
  char *unit = love_string(r, args, n, i, NULL, "time unit");
  int sample = !strcmp(unit, "samples"), ok = sample || !strcmp(unit, "seconds");
  free(unit);
  if (!ok) {
    zx_error("Invalid time unit");
  }
  return sample;
}

LOVE_NATIVE(source_seek) {
  LoveSource *s = SOURCE;
  double t = love_number(r, args, n, 1, "seek");
  if (samples(r, args, n, 2)) {
    if (!s->pcm.rate) {
      zx_error("Sample rate unavailable");
    }
    t /= s->pcm.rate;
  }
  if (!(t >= 0 && isfinite(t))) {
    zx_error("Invalid seek position");
  }
  move_to(r, s, t);
  return love_nothing(r);
}

LOVE_NATIVE(source_tell) {
  LoveSource *s = SOURCE;
  double t = position(r, s);
  return zx_number(samples(r, args, n, 1) ? round(t * s->pcm.rate) : t);
}

static ZxValue parameter(ZxRuntime *r, const ZxValue *args, size_t n, size_t key,
                         int write) {
  LoveSource *s = SOURCE;
  double *p = s->params[key];
  size_t count = 0;
  ZxValue values[4];
  double next[4];
  if ((key <= CONE || key == DISTANCES || key == ROLLOFF || key == AIR) &&
      s->pcm.channels > 1) {
    zx_error("Expected mono Source");
  }
  for (; count < 4 && parameters[key][count]; count++) {
    if (!write) {
      values[count] = zx_number(p[count]);
      continue;
    }
    double x = key == CONE && count >= 2
                   ? love_optional(r, args, n, count + 1, count == 3, "setCone")
                   : love_number(r, args, n, count + 1, parameters[key][count]);
    if (!isfinite(x) || (key == PITCH && x <= 0) || (key == AIR && (x < 0 || x > 10)) ||
        ((key == ROLLOFF || key == DISTANCES || key == LIMITS || key == CONE) &&
         x < 0)) {
      zx_error("Invalid Source parameter");
    }
    next[count] = x;
  }
  if (!write) {
    return love_values(r, values, count);
  }
  if ((key == LIMITS || key == DISTANCES) && next[0] > next[1]) {
    zx_error("Invalid Source limits");
  }
  memcpy(p, next, count * sizeof *p);
  refresh(r, s);
  return love_nothing(r);
}

#define PARAM(name, key)                                                               \
  LOVE_NATIVE(get_##name) {                                                            \
    return parameter(r, args, n, key, 0);                                              \
  }                                                                                    \
  LOVE_NATIVE(set_##name) {                                                            \
    return parameter(r, args, n, key, 1);                                              \
  }

PARAM(Position, POS)

PARAM(Direction, DIR)

PARAM(Velocity, VEL)

PARAM(Cone, CONE)

PARAM(VolumeLimits, LIMITS)

PARAM(AttenuationDistances, DISTANCES)

PARAM(Pitch, PITCH)

PARAM(Rolloff, ROLLOFF)

PARAM(AirAbsorption, AIR)

#undef PARAM

static Filter read_filter(ZxRuntime *r, ZxValue t) {
  Filter f = {.volume = 1, .low = 1, .high = 1};
  if (love_is_nil(t) || (t.type == ZX_BOOLEAN && !t.number)) {
    return f;
  }
  ZxValue type = love_field(r, t, "type");
  char *name = love_string(r, &type, 1, 0, NULL, "filter type");
  for (int i = 1; i <= 3; i++) {
    if (!strcmp(name, filters[i])) {
      f.kind = i;
    }
  }
  free(name);
  if (!f.kind) {
    zx_error("Invalid filter type");
  }
  const char *keys[] = {"volume", "lowgain", "highgain"};
  double *fields[] = {&f.volume, &f.low, &f.high};
  for (size_t i = 0; i < 3; i++) {
    ZxValue v = love_field(r, t, keys[i]);
    if (love_is_nil(v)) {
      continue;
    }
    if (v.type != ZX_NUMBER || !(v.number >= 0 && v.number <= 1) ||
        (f.kind == 1 && i == 1) || (f.kind == 2 && i == 2)) {
      zx_error("Invalid filter gain");
    }
    *fields[i] = v.number;
  }
  return f;
}

static ZxValue write_filter(ZxRuntime *r, Filter f, ZxValue out) {
  if (!f.kind) {
    return zx_void();
  }
  if (!zlua_is_table(out)) {
    out = zlua_table(r, 0, 4);
  }
  zlua_table_set(r, out, love_text(r, "type"), love_text(r, filters[f.kind]));
  zlua_table_set(r, out, love_text(r, "volume"), zx_number(f.volume));
  if (f.kind != 1) {
    zlua_table_set(r, out, love_text(r, "lowgain"), zx_number(f.low));
  }
  if (f.kind != 2) {
    zlua_table_set(r, out, love_text(r, "highgain"), zx_number(f.high));
  }
  return out;
}

LOVE_NATIVE(set_filter) {
  LoveSource *s = SOURCE;
  s->filter = read_filter(r, love_argument(args, n, 1));
  refresh(r, s);
  return zx_boolean(1);
}

LOVE_NATIVE(get_filter) {
  return write_filter(r, SOURCE->filter, love_argument(args, n, 1));
}

static int known_effect(ZxRuntime *r, LoveSource *s, const char *name) {
  ZxValue q = packet(r, "effectInfo", s);
  put(r, q, "name", zx_utf8(r, name));
  return command(r, s, q).type == ZX_OBJECT;
}

LOVE_NATIVE(set_effect) {
  LoveSource *s = SOURCE;
  ZxValue settings = love_argument(args, n, 2);
  int remove = settings.type == ZX_BOOLEAN && !settings.number;
  Filter f = settings.type == ZX_BOOLEAN ? (Filter){0} : read_filter(r, settings);
  char *name = love_string(r, args, n, 1, NULL, "effect");
  int ok =
      *name && (remove ? !strcmp(s->send, name)
                       : strlen(name) < sizeof s->send && known_effect(r, s, name) &&
                             (!*s->send || !strcmp(s->send, name) ||
                              !known_effect(r, s, s->send)));
  if (ok) {
    strcpy(s->send, remove ? "" : name);
    s->wet = f;
    refresh(r, s);
  }
  free(name);
  return zx_boolean(ok);
}

LOVE_NATIVE(get_effect) {
  LoveSource *s = SOURCE;
  char *name = love_string(r, args, n, 1, NULL, "effect");
  int ok = *name && !strcmp(name, s->send) && known_effect(r, s, name);
  free(name);
  if (!ok || !s->wet.kind) {
    return zx_boolean(ok);
  }
  return love_values(
      r, (ZxValue[]){zx_boolean(1), write_filter(r, s->wet, love_argument(args, n, 2))},
      2);
}

LOVE_NATIVE(active_effects) {
  LoveSource *s = SOURCE;
  ZxValue list = zlua_table(r, 1, 0);
  if (*s->send && known_effect(r, s, s->send)) {
    zlua_table_set(r, list, zx_number(1), love_text(r, s->send));
  }
  return list;
}

static uint32_t store_wave(ZxRuntime *r, const char *mime, unsigned char *bytes,
                           size_t length) {
  for (uint32_t i = 0; i < r->program.resource_count; i++) {
    ZxResource *it = &r->program.resources[i];
    if (it->length == length && !strcmp(it->mime, mime) &&
        !memcmp(it->bytes, bytes, length)) {
      free(bytes);
      return i;
    }
  }
  return zx_resource_append(r, mime, bytes, length);
}

static void recycle(ZxRuntime *r, LoveSource *s) {
  if (!s->voice || !s->count || s->paused) {
    return;
  }
  if (!playing(r, s)) {
    stop(r, s);
    return;
  }
  size_t played = (size_t)round(position(r, s) * s->pcm.rate), used = 0;
  while (used < s->count && played >= s->consumed + s->queue[used].frames) {
    s->consumed += s->queue[used++].frames;
  }
  if (used) {
    s->count -= used;
    memmove(s->queue, s->queue + used, s->count * sizeof *s->queue);
  }
}

LOVE_NATIVE(free_buffers) {
  LoveSource *s = SOURCE;
  recycle(r, s);
  return zx_number(s->capacity - s->count);
}

LOVE_NATIVE(queue_buffer) {
  LoveSource *s = SOURCE;
  if (!s->capacity) {
    zx_error("Expected queueable Source");
  }
  recycle(r, s);
  if (s->count == s->capacity) {
    return zx_boolean(0);
  }
  size_t size, offset;
  unsigned char *bytes = love_sound_wave(love_argument(args, n, 1), &size);
  LovePcm pcm;
  if (!bytes || !love_wave_info(bytes, size, &pcm, &offset) ||
      pcm.rate != s->pcm.rate || pcm.channels != s->pcm.channels ||
      pcm.bits != s->pcm.bits) {
    free(bytes);
    zx_error("Queued audio format does not match Source");
  }
  size_t stride = pcm.channels * pcm.bits / 8;
  double start = love_optional(r, args, n, 2, 0, "queue"),
         length = love_optional(r, args, n, 3, pcm.frames * stride - start, "queue");
  if (!(start >= 0 && length > 0 && start + length <= pcm.frames * stride &&
        fmod(start, stride) == 0 && fmod(length, stride) == 0)) {
    free(bytes);
    zx_error("Invalid queue range");
  }
  if (start || length != pcm.frames * stride) {
    pcm.frames = (size_t)length / stride;
    unsigned char *dst;
    ZxValue chunk = love_new_pcm(r, pcm, &dst);
    memcpy(dst, bytes + offset + (size_t)start, (size_t)length);
    free(bytes);
    bytes = love_sound_wave(chunk, &size);
  }
  Buffer b = {store_wave(r, "audio/wav", bytes, size), pcm.frames};
  if (s->voice) {
    ZxValue q = packet(r, "queue", s);
    parts(r, q, &b, 1);
    if (command(r, s, q).type != ZX_OBJECT) {
      return zx_boolean(0);
    }
  }
  s->queue[s->count++] = b;
  s->pcm.frames += pcm.frames;
  return zx_boolean(1);
}

LOVE_NATIVE(source_get_duration) {
  LoveSource *s = SOURCE;
  int samples = 0;
  if (!love_is_nil(love_argument(args, n, 1))) {
    char *unit = love_string(r, args, n, 1, NULL, "getDuration");
    samples = !strcmp(unit, "samples");
    int valid = samples || !strcmp(unit, "seconds");
    free(unit);
    if (!valid) {
      zx_error("Invalid time unit");
    }
  }
  if (s->pcm.rate) {
    return zx_number(samples ? (double)s->pcm.frames
                             : (double)s->pcm.frames / s->pcm.rate);
  }
  if (samples) {
    zx_error("Source sample rate unavailable");
  }
  char text[96];
  snprintf(text, sizeof text, "{\"op\":\"duration\",\"sound\":%u}", s->resource);
  return zx_number(reply_number(r, request(r, s->mixer, text), "seconds", -1));
}

static ZxValue source_value(ZxRuntime *r, LoveSource *s);

LOVE_NATIVE(source_clone) {
  LoveSource *s = SOURCE;
  LoveSource *copy = malloc(sizeof *copy);
  if (!copy) {
    zx_error("out of memory");
  }
  *copy = *s;
  copy->voice = 0;
  copy->offset = 0;
  copy->paused = 0;
  copy->count = copy->consumed = 0;
  if (copy->capacity) {
    copy->pcm.frames = 0;
  }
  return source_value(r, copy);
}

LOVE_NATIVE(source_kind) {
  LoveSource *s = SOURCE;
  return love_text(r, s->capacity ? "queue" : s->stream ? "stream" : "static");
}

LOVE_NATIVE(source_channels) {
  LoveSource *s = SOURCE;
  if (!s->pcm.channels) {
    zx_error("Source channel count unavailable");
  }
  return zx_number(s->pcm.channels);
}

LOVE_NATIVE(source_type) {
  return love_text(r, "Source");
}

static const LoveFunction source_methods[] = {
    {"Source", "play", source_play},
    {"Source", "stop", source_stop},
    {"Source", "pause", source_pause},
    {"Source", "resume", source_play},
    {"Source", "isPlaying", source_is_playing},
    {"Source", "setVolume", source_set_volume},
    {"Source", "getVolume", source_get_volume},
    {"Source", "setLooping", source_set_looping},
    {"Source", "isLooping", source_is_looping},
    {"Source", "isRelative", source_relative},
    {"Source", "setRelative", set_relative},
    {"Source", "seek", source_seek},
    {"Source", "tell", source_tell},
    {"Source", "queue", queue_buffer},
    {"Source", "getFreeBufferCount", free_buffers},
    {"Source", "setFilter", set_filter},
    {"Source", "getFilter", get_filter},
    {"Source", "setEffect", set_effect},
    {"Source", "getEffect", get_effect},
    {"Source", "getActiveEffects", active_effects},
    {"Source", "setPosition", set_Position},
    {"Source", "getPosition", get_Position},
    {"Source", "setDirection", set_Direction},
    {"Source", "getDirection", get_Direction},
    {"Source", "setVelocity", set_Velocity},
    {"Source", "getVelocity", get_Velocity},
    {"Source", "setCone", set_Cone},
    {"Source", "getCone", get_Cone},
    {"Source", "setVolumeLimits", set_VolumeLimits},
    {"Source", "getVolumeLimits", get_VolumeLimits},
    {"Source", "setAttenuationDistances", set_AttenuationDistances},
    {"Source", "getAttenuationDistances", get_AttenuationDistances},
    {"Source", "setPitch", set_Pitch},
    {"Source", "getPitch", get_Pitch},
    {"Source", "setRolloff", set_Rolloff},
    {"Source", "getRolloff", get_Rolloff},
    {"Source", "setAirAbsorption", set_AirAbsorption},
    {"Source", "getAirAbsorption", get_AirAbsorption},
    {"Source", "getDuration", source_get_duration},
    {"Source", "clone", source_clone},
    {"Source", "type", source_type},
    {"Source", "getType", source_kind},
    {"Source", "getChannelCount", source_channels},
    {NULL, NULL, NULL}};

static ZxValue source_value(ZxRuntime *r, LoveSource *s) {
  return love_object(r, &source_class, s, "Source", source_methods);
}

static LoveSource *allocate_source(ZxRuntime *mixer) {
  LoveSource *s = calloc(1, sizeof *s);
  if (!s) {
    zx_error("Cannot allocate Source");
  }
  s->mixer = mixer;
  s->volume = 1;
  s->params[PITCH][0] = 1;
  s->params[ROLLOFF][0] = 1;
  s->params[DISTANCES][0] = 1;
  s->params[DISTANCES][1] = 1e30;
  s->params[LIMITS][1] = 1;
  s->params[CONE][0] = s->params[CONE][1] = 2 * M_PI;
  s->params[CONE][3] = 1;
  s->filter = (Filter){0, 1, 1, 1};
  return s;
}

static ZxValue make_source(ZxRuntime *r, ZxRuntime *mixer, uint32_t resource) {
  LoveSource *s = allocate_source(mixer);
  s->resource = resource;
  const ZxResource *asset = &mixer->program.resources[resource];
  size_t offset;
  love_wave_info(asset->bytes, asset->length, &s->pcm, &offset);
  return source_value(r, s);
}

LOVE_NATIVE(new_queue) {
  double rate = love_number(r, args, n, 0, "newQueueableSource"),
         bits = love_number(r, args, n, 1, "newQueueableSource"),
         channels = love_number(r, args, n, 2, "newQueueableSource"),
         capacity = love_optional(r, args, n, 3, 8, "newQueueableSource");
  if (!(rate >= 1 && rate <= 384000 && (bits == 8 || bits == 16) &&
        (channels == 1 || channels == 2) && capacity >= 1 && capacity <= 64 &&
        floor(capacity) == capacity)) {
    zx_error("Invalid queue format or capacity");
  }
  LoveSource *s = allocate_source(r);
  s->pcm = (LovePcm){0, rate, bits, channels};
  s->capacity = capacity;
  return source_value(r, s);
}

static uint32_t mixer_resource(ZxRuntime *mixer, const ZxResource *resource) {
  for (uint32_t index = 0; index < mixer->program.resource_count; index++) {
    const ZxResource *candidate = &mixer->program.resources[index];
    if (candidate->length == resource->length &&
        !strcmp(candidate->mime, resource->mime) &&
        !memcmp(candidate->bytes, resource->bytes, resource->length)) {
      return index;
    }
  }
  unsigned char *bytes = malloc(resource->length);
  if (!bytes) {
    zx_error("out of memory");
  }
  memcpy(bytes, resource->bytes, resource->length);
  return zx_resource_append(mixer, resource->mime, bytes, resource->length);
}

LOVE_NATIVE(new_resource_source) {
  ZxValue value = love_argument(args, n, 0);
  ZxValue index = value.type == ZX_OBJECT
                      ? zx_get(r, value, zx_utf8(r, "__ziranResource"))
                      : zx_void();
  if (!r->guest_parent || index.type != ZX_NUMBER || !(index.number >= 0) ||
      index.number >= r->program.resource_count ||
      floor(index.number) != index.number) {
    zx_error("newSource requires an audio resource from the guest image");
  }
  const ZxResource *resource = &r->program.resources[(uint32_t)index.number];
  if (resource->value.heap != value.heap || !resource->length ||
      (strcmp(resource->mime, "audio/wav") && strcmp(resource->mime, "audio/ogg"))) {
    zx_error(
        "newSource requires a registered WAV or Ogg resource from the guest image");
  }
  if (!love_is_nil(love_argument(args, n, 1))) {
    char *mode = love_string(r, args, n, 1, NULL, "newSource");
    int is_static = !strcmp(mode, "static");
    free(mode);
    if (!is_static) {
      zx_error("embedded audio sources must be static");
    }
  }
  ZxRuntime *mixer = r->guest_parent;
  return make_source(r, mixer, mixer_resource(mixer, resource));
}

const ZxGuestBinding love_audio_guest[] = {
    {"love.audio.newResourceSource", new_resource_source}, {NULL, NULL}};

/* Disk files are streamed directly. A decoder or virtual file supplies its
   encoded bytes through a private, seekable regular file owned by the reader. */
static ZxValue streamed(ZxRuntime *r, FILE *file, const unsigned char *bytes,
                        size_t size, unsigned char *owned) {
  LovePcm format = {0};
  size_t offset;
  if (bytes) {
    love_wave_info(bytes, size, &format, &offset);
    file = tmpfile();
    if (!file || fwrite(bytes, 1, size, file) != size || fflush(file)) {
      if (file) {
        fclose(file);
      }
      free(owned);
      zx_error("Cannot stage audio stream");
    }
    free(owned);
  } else if (file) {
    unsigned char header[44];
    if (fread(header, 1, sizeof header, file) == sizeof header &&
        !memcmp(header, "RIFF", 4) && !memcmp(header + 8, "WAVEfmt ", 8) &&
        !memcmp(header + 36, "data", 4)) {
      format.channels = header[22] | header[23] << 8;
      format.bits = header[34] | header[35] << 8;
      for (int i = 3; i >= 0; i--) {
        format.rate = format.rate * 256 + header[24 + i];
        format.frames = format.frames * 256 + header[40 + i];
      }
      if (format.channels && format.bits >= 8) {
        format.frames /= format.channels * (format.bits / 8);
      }
    }
    rewind(file);
  }
  if (!file) {
    zx_error("Cannot open audio stream");
  }
  ZxValue reader = files_reader_wrap_file(r, file);
  fclose(file);
  if (reader.type != ZX_USERDATA) {
    zx_error("Audio stream requires a seekable file");
  }
  ZxValue load = zx_native(r, zx_utf8(r, "audio.loadStream"));
  ZxValue handle =
      zx_call(r, load, (ZxValue[]){zx_service(r, zx_utf8(r, "audio")), reader}, 2);
  files_reader_close(files_reader_from_value(reader));
  ZxValue poll = love_field(r, handle, "poll"), id;
  for (;;) {
    ZxValue result = zx_call(r, poll, NULL, 0);
    id = love_field(r, love_field(r, result, "sound"), "__ziranAudioSound");
    if (id.type == ZX_NUMBER) {
      break;
    }
#ifdef __EMSCRIPTEN__
    char *status = zx_to_utf8(r, love_field(r, result, "state"));
    int pending = !strcmp(status, "pending");
    free(status);
    if (pending) {
#ifdef LOVE_CANNOT_WAIT
      love_cannot_wait("Reading this audio stream");
#else
      emscripten_sleep(10);
      continue;
#endif
    }
#endif
    zx_error("Cannot decode audio stream");
  }
  LoveSource *s = allocate_source(r);
  s->stream = 1;
  s->resource = id.number;
  s->pcm = format;
  return source_value(r, s);
}

LOVE_NATIVE(new_source) {
  ZxValue input = love_argument(args, n, 0);
  if (love_guest(r) && input.type == ZX_OBJECT) {
    ZxValue binding = zx_native(r, zx_utf8(r, "love.audio.newResourceSource"));
    return zx_call(r, binding, args, n);
  }
  int decoder = love_sound_stream_info(input, NULL, NULL), stream = decoder;
  if (!love_is_nil(love_argument(args, n, 1))) {
    char *mode = love_string(r, args, n, 1, NULL, "newSource");
    stream = !strcmp(mode, "stream");
    int valid = stream || !strcmp(mode, "static");
    free(mode);
    if (!valid) {
      zx_error("Invalid source type");
    }
  }
  size_t size = 0;
  unsigned char *wave = love_sound_wave(input, &size);
  if (wave) {
    if (stream) {
      free(wave);
      zx_error("SoundData requires a static Source");
    }
    return make_source(r, r, store_wave(r, "audio/wav", wave, size));
  }
  unsigned char *owned = decoder ? love_decoder_wave(input, &size) : NULL;
  const unsigned char *bytes = owned ? owned : love_file_data_bytes(input, &size);
  if (!bytes) {
    char *path = love_string(r, args, n, 0, NULL, "newSource");
    if (stream) {
      FILE *file = love_open_read(path, &owned, &size);
      free(path);
      return streamed(r, file, owned, size, owned);
    }
    bytes = owned = love_read_for(r, path, &size);
    free(path);
  }
  if (!bytes || !size) {
    free(owned);
    zx_error("Cannot read audio input");
  }
  if (stream) {
    return streamed(r, NULL, bytes, size, owned);
  }
  const char *mime = size >= 4 && !memcmp(bytes, "OggS", 4) ? "audio/ogg" : "audio/wav";
  if (!owned) {
    owned = malloc(size);
    if (!owned) {
      zx_error("out of memory");
    }
    memcpy(owned, bytes, size);
  }
  return make_source(r, r, store_wave(r, mime, owned, size));
}

static ZxValue group(ZxRuntime *r, const ZxValue *args, size_t n, int op) {
  ZxValue list = love_argument(args, n, 0);
  int table = zlua_is_table(list), array = list.type == ZX_ARRAY;
  size_t total = table ? zlua_table_length(list) : array ? list.heap->length : n;
  int ok = 1;
  for (size_t i = 0; i < total; i++) {
    ZxValue v = table   ? zlua_table_get(list, zx_number(i + 1))
                : array ? list.heap->items[i]
                        : args[i];
    LoveSource *s = love_check(&v, 1, 0, &source_class, "audio");
    if (!op) {
      ok &= play(r, v);
    } else if (op == 1) {
      pause_voice(r, s);
    } else {
      stop(r, s);
    }
  }
  return op ? love_nothing(r) : zx_boolean(ok);
}

LOVE_NATIVE(audio_play) {
  return group(r, args, n, 0);
}

LOVE_NATIVE(audio_pause) {
  if (n) {
    return group(r, args, n, 1);
  }
  ZxValue active = voices(r), paused = zlua_table(r, 0, 0);
  size_t count = 0;
  for (size_t i = 0; i < active.heap->length; i++) {
    ZxValue v = active.heap->items[i];
    LoveSource *s = zx_userdata_data(v, &source_class);
    if (s && playing(r, s)) {
      pause_voice(r, s);
      zlua_table_set(r, paused, zx_number(++count), v);
    }
  }
  return paused;
}

/* A frame may run between two waits, so later sounds join the same list. */
void love_audio_suspend(ZxRuntime *r) {
  ZxValue list = love_registry(r, "audio.suspended");
  if (list.type != ZX_ARRAY) {
    list = zx_array(r, NULL, 0);
    love_set_registry(r, "audio.suspended", list);
  }
  ZxValue active = voices(r);
  for (size_t i = 0; i < active.heap->length; i++) {
    ZxValue v = active.heap->items[i];
    LoveSource *s = zx_userdata_data(v, &source_class);
    if (s && playing(r, s)) {
      pause_voice(r, s);
      zx_array_push(r, list, v);
    }
  }
}

void love_audio_resume(ZxRuntime *r) {
  ZxValue list = love_registry(r, "audio.suspended");
  if (list.type != ZX_ARRAY) {
    return;
  }
  for (size_t i = 0; i < list.heap->length; i++) {
    ZxValue v = list.heap->items[i];
    LoveSource *s = zx_userdata_data(v, &source_class);
    /* The game may have stopped it meanwhile. */
    if (s && s->paused) {
      play(r, v);
    }
  }
  love_set_registry(r, "audio.suspended", zx_void());
}

LOVE_NATIVE(audio_stop) {
  if (n) {
    return group(r, args, n, 2);
  }
  ZxValue active = voices(r);
  for (size_t i = 0; i < active.heap->length; i++) {
    ZxValue v = active.heap->items[i];
    LoveSource *s = zx_userdata_data(v, &source_class);
    if (s) {
      s->voice = 0;
      s->paused = 0;
      s->offset = 0;
      s->count = s->consumed = 0;
      if (s->capacity) {
        s->pcm.frames = 0;
      }
    }
  }
  love_set_registry(r, "audio.voices", zx_void());
  request(r, r, "{\"op\":\"stopAll\"}");
  return love_nothing(r);
}

LOVE_NATIVE(active_count) {
  return love_field(r, request(r, r, "{\"op\":\"activeCount\"}"), "count");
}

LOVE_NATIVE(audio_set_volume) {
  double volume = love_number(r, args, n, 0, "setVolume");
  love_set_registry(r, "audio.volume", zx_number(volume));
  ZxValue active = voices(r);
  for (size_t i = 0; i < active.heap->length; i++) {
    ZxValue v = active.heap->items[i];
    LoveSource *s = zx_userdata_data(v, &source_class);
    if (s) {
      adjust_volume(r, s);
    }
  }
  return love_nothing(r);
}

LOVE_NATIVE(audio_get_volume) {
  return zx_number(master(r));
}

const LoveFunction love_audio_functions[] = {
    {"audio", "newSource", new_source},
    {"audio", "newQueueableSource", new_queue},
    {"audio", "play", audio_play},
    {"audio", "pause", audio_pause},
    {"audio", "stop", audio_stop},
    {"audio", "getActiveSourceCount", active_count},
    {"audio", "setVolume", audio_set_volume},
    {"audio", "getVolume", audio_get_volume},
    {NULL, NULL, NULL}};
