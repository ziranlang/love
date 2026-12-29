/* LÖVE naming, tables and units. The reusable audio service owns the listener,
   effect buses, capture device and PCM buffers on both hosts. */
#include "sound.h"
#include "../json/host.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

static void put(ZxRuntime *r, ZxValue object, const char *key, ZxValue value) {
  zx_set(r, object, zx_utf8(r, key), value);
}

static ZxValue message(ZxRuntime *r, const char *op) {
  ZxValue object = zx_object(r, NULL, NULL, 0);
  put(r, object, "op", zx_utf8(r, op));
  return object;
}

static ZxValue send_message(ZxRuntime *r, ZxValue object) {
  ZxValue service = zx_service(r, zx_utf8(r, "audio"));
  ZiranJsonHostResult encoded = ziran_json_host_write(r, object);
  if (encoded.error) {
    zx_error("Cannot encode audio scene command: %s", encoded.error);
  }
  ZxValue input = encoded.value;
  ZxValue reply = zx_call(r, service, &input, 1);
  if (reply.type != ZX_STRING) {
    zx_error("Audio service unavailable");
  }
  ZiranJsonHostResult decoded = ziran_json_host_read(r, reply);
  if (decoded.error) {
    zx_error("Invalid audio scene reply at %zu: %s", decoded.offset, decoded.error);
  }
  return decoded.value;
}

static ZxValue query(ZxRuntime *r, const char *op, const char *field) {
  ZxValue reply = send_message(r, message(r, op));
  return love_field(r, reply, field);
}

static ZxValue checked_text(ZxRuntime *r, ZxValue v) {
  if (v.type != ZX_STRING) {
    zx_error("Expected audio parameter name");
  }
  return zlua_text(r, v);
}

static int success(ZxRuntime *r, ZxValue reply) {
  return reply.type == ZX_OBJECT && love_is_nil(love_field(r, reply, "error"));
}

static ZxValue listener(ZxRuntime *r, const ZxValue *args, size_t n,
                        const char *const *keys, size_t count, int write) {
  ZxValue q = message(r, write ? "listener" : "listenerState"), values[6];
  if (write) {
    for (size_t i = 0; i < count; i++) {
      double v = love_number(r, args, n, i, "listener");
      if (!isfinite(v) || (count == 1 && v < 0)) {
        zx_error("Invalid listener parameter");
      }
      put(r, q, keys[i], zx_number(v));
    }
    if (!success(r, send_message(r, q))) {
      zx_error("Cannot update listener");
    }
    return love_nothing(r);
  }
  ZxValue reply = send_message(r, q);
  for (size_t i = 0; i < count; i++) {
    values[i] = love_field(r, reply, keys[i]);
  }
  return love_values(r, values, count);
}

#define LISTENER(name, ...)                                                            \
  static const char *const name##_fields[] = {__VA_ARGS__};                            \
  LOVE_NATIVE(get##name) {                                                             \
    return listener(r, args, n, name##_fields,                                         \
                    sizeof name##_fields / sizeof *name##_fields, 0);                  \
  }                                                                                    \
  LOVE_NATIVE(set##name) {                                                             \
    return listener(r, args, n, name##_fields,                                         \
                    sizeof name##_fields / sizeof *name##_fields, 1);                  \
  }
LISTENER(Position, "x", "y", "z")
LISTENER(Velocity, "vx", "vy", "vz")
LISTENER(Orientation, "fx", "fy", "fz", "ux", "uy", "uz")
LISTENER(DopplerScale, "doppler")

LOVE_NATIVE(get_model) {
  return zlua_bytes(r, query(r, "listenerState", "model"));
}

LOVE_NATIVE(set_model) {
  ZxValue q = message(r, "distanceModel");
  put(r, q, "model", checked_text(r, love_argument(args, n, 0)));
  if (!success(r, send_message(r, q))) {
    zx_error("Invalid distance model");
  }
  return love_nothing(r);
}

LOVE_NATIVE(scene_limit) {
  return query(r, "effectSupport", "scene");
}

LOVE_NATIVE(source_limit) {
  return query(r, "effectSupport", "source");
}

LOVE_NATIVE(supported) {
  return query(r, "effectSupport", "supported");
}

LOVE_NATIVE(mix_system) {
  if (love_argument(args, n, 0).type != ZX_BOOLEAN) {
    zx_error("setMixWithSystem requires a boolean");
  }
  /* The iOS audio session category cannot be changed on these hosts. */
  return zx_boolean(0);
}

static ZxValue effect_query(ZxRuntime *r, const char *op, ZxValue name) {
  ZxValue q = message(r, op);
  put(r, q, "name", checked_text(r, name));
  return q;
}

static void setting(ZxRuntime *r, ZxValue q, ZxValue settings, ZxValue key,
                    ZxValue value) {
  key = checked_text(r, key);
  if (value.type == ZX_STRING) {
    value = zlua_text(r, value);
  } else if (value.type != ZX_NUMBER && value.type != ZX_BOOLEAN) {
    zx_error("Invalid effect parameter");
  }
  if (key.heap->length == 4 &&
      !memcmp(key.heap->text, (const uint16_t[]){'t', 'y', 'p', 'e'}, 8)) {
    put(r, q, "type", value);
  } else {
    zx_set(r, settings, key, value);
  }
}

LOVE_NATIVE(set_effect) {
  ZxValue name = love_argument(args, n, 0), v = love_argument(args, n, 1);
  if (v.type == ZX_BOOLEAN && !v.number) {
    return love_field(r, send_message(r, effect_query(r, "effectRemove", name)),
                      "removed");
  }
  ZxValue q = effect_query(r, "effectDefine", name),
          settings = zx_object(r, NULL, NULL, 0);
  if (zlua_is_table(v)) {
    ZxValue key = zx_void(), value;
    while (zlua_table_next(v, &key, &value)) {
      setting(r, q, settings, key, value);
    }
  } else if (v.type == ZX_OBJECT) {
    for (size_t i = 0; i < v.heap->length; i++) {
      setting(r, q, settings, v.heap->keys[i], v.heap->items[i]);
    }
  } else {
    zx_error("setEffect requires a settings table or false");
  }
  put(r, q, "settings", settings);
  ZxValue reply = send_message(r, q);
  return zx_boolean(success(r, reply) && zx_truth(love_field(r, reply, "ok")));
}

LOVE_NATIVE(get_effect) {
  ZxValue reply =
      send_message(r, effect_query(r, "effectInfo", love_argument(args, n, 0)));
  if (!success(r, reply)) {
    return zx_void();
  }
  ZxValue out = love_argument(args, n, 1);
  if (!zlua_is_table(out)) {
    out = zlua_table(r, 0, reply.heap->length);
  }
  for (size_t i = 0; i < reply.heap->length; i++) {
    ZxValue value = reply.heap->items[i];
    zlua_table_set(r, out, zlua_bytes(r, reply.heap->keys[i]),
                   value.type == ZX_STRING ? zlua_bytes(r, value) : value);
  }
  return out;
}

LOVE_NATIVE(active_effects) {
  ZxValue a = query(r, "effectList", "effects");
  if (a.type != ZX_ARRAY) {
    zx_error("Cannot enumerate effects");
  }
  ZxValue out = zlua_table(r, a.heap->length, 0);
  for (size_t i = 0; i < a.heap->length; i++) {
    zlua_table_set(r, out, zx_number(i + 1), zlua_bytes(r, a.heap->items[i]));
  }
  return out;
}

typedef struct {
  LovePcm format;
  char name[];
} Device;

static const ZxClass device_class = {.name = "RecordingDevice", .finalize = free};
#define DEVICE ((Device *)love_check(args, n, 0, &device_class, __func__))

static size_t available(ZxRuntime *r, Device *d) {
  (void)d;
  ZxValue count = query(r, "recordState", "samples");
  return count.type == ZX_NUMBER && count.number > 0 ? (size_t)count.number : 0;
}

LOVE_NATIVE(device_name) {
  return love_text(r, DEVICE->name);
}

LOVE_NATIVE(device_rate) {
  return zx_number(DEVICE->format.rate);
}

LOVE_NATIVE(device_bits) {
  return zx_number(DEVICE->format.bits);
}

LOVE_NATIVE(device_channels) {
  return zx_number(DEVICE->format.channels);
}

LOVE_NATIVE(device_count) {
  return zx_number(available(r, DEVICE));
}

LOVE_NATIVE(device_active) {
  (void)DEVICE;
  return query(r, "recordState", "recording");
}

LOVE_NATIVE(device_start) {
  Device *d = DEVICE;
  LovePcm f = d->format;
  if (n > 1) {
    double frames = love_number(r, args, n, 1, "start"),
           rate = love_optional(r, args, n, 2, 8000, "start"),
           bits = love_optional(r, args, n, 3, 16, "start"),
           channels = love_optional(r, args, n, 4, 1, "start");
    if (!(frames >= 1 && frames <= 16777216 && rate >= 8000 && rate <= 192000 &&
          (bits == 8 || bits == 16) && (channels == 1 || channels == 2))) {
      zx_error("Invalid recording format");
    }
    f = (LovePcm){frames, rate, bits, channels};
  }
  ZxValue q = message(r, "recordStart");
  put(r, q, "samples", zx_number(f.frames));
  put(r, q, "rate", zx_number(f.rate));
  put(r, q, "bits", zx_number(f.bits));
  put(r, q, "channels", zx_number(f.channels));
  ZxValue reply = send_message(r, q);
#ifdef __EMSCRIPTEN__
  while (zx_truth(love_field(r, reply, "pending"))) {
#ifdef LOVE_CANNOT_WAIT
    love_cannot_wait("Asking for the microphone");
#else
    emscripten_sleep(16);
#endif
    reply = send_message(r, message(r, "recordState"));
  }
#endif
  if (!zx_truth(love_field(r, reply, "recording"))) {
    return zx_boolean(0);
  }
  d->format = f;
  return zx_boolean(1);
}

LOVE_NATIVE(device_data) {
  Device *d = DEVICE;
  LovePcm f = d->format;
  f.frames = available(r, d);
  if (!f.frames) {
    return zx_void();
  }
  unsigned char *p;
  ZxValue out = love_new_pcm(r, f, &p);
  size_t count = 0;
  while (count < f.frames) {
    size_t batch = f.frames - count;
    if (batch > 1024) {
      batch = 1024;
    }
    ZxValue q = message(r, "recordData");
    put(r, q, "first", zx_number(count));
    put(r, q, "count", zx_number(batch));
    ZxValue values = love_field(r, send_message(r, q), "data");
    if (values.type != ZX_ARRAY || values.heap->length != batch * f.channels) {
      zx_error("Incomplete capture buffer");
    }
    for (size_t i = 0; i < values.heap->length; i++) {
      int sample = (int)values.heap->items[i].number;
      *p++ = (unsigned char)sample;
      if (f.bits == 16) {
        *p++ = (unsigned char)((uint16_t)sample >> 8);
      }
    }
    count += batch;
  }
  ZxValue consume = message(r, "recordConsume");
  put(r, consume, "count", zx_number(count));
  if (!success(r, send_message(r, consume))) {
    zx_error("Cannot advance audio input");
  }
  return out;
}

LOVE_NATIVE(device_stop) {
  ZxValue data = device_data(r, self, args, n);
  send_message(r, message(r, "recordStop"));
  return data;
}

#define REC(key, fn) {"RecordingDevice", key, device_##fn}
static const LoveFunction recording_methods[] = {REC("getName", name),
                                                 REC("getSampleRate", rate),
                                                 REC("getBitDepth", bits),
                                                 REC("getChannelCount", channels),
                                                 REC("getSampleCount", count),
                                                 REC("start", start),
                                                 REC("stop", stop),
                                                 REC("isRecording", active),
                                                 REC("getData", data),
                                                 {NULL, NULL, NULL}};

LOVE_NATIVE(devices) {
  ZxValue a = query(r, "devices", "devices");
  if (a.type != ZX_ARRAY) {
    zx_error("Cannot enumerate audio inputs");
  }
  ZxValue out = zlua_table(r, a.heap->length, 0);
  for (size_t i = 0; i < a.heap->length; i++) {
    char *name = zx_to_utf8(r, a.heap->items[i]);
    ZxValue key = love_text(r, name);
    ZxValue cache = love_registry(r, "love.recorders");
    if (!zlua_is_table(cache)) {
      cache = zlua_table(r, 0, 1);
      love_set_registry(r, "love.recorders", cache);
    }
    ZxValue object = zlua_table_get(cache, key);
    if (!zx_userdata_data(object, &device_class)) {
      Device *d = calloc(1, sizeof *d + strlen(name) + 1);
      if (!d) {
        free(name);
        zx_error("Cannot allocate audio input");
      }
      strcpy(d->name, name);
      d->format = (LovePcm){8192, 8000, 16, 1};
      object = love_object(r, &device_class, d, "RecordingDevice", recording_methods);
      zlua_table_set(r, cache, key, object);
    }
    free(name);
    zlua_table_set(r, out, zx_number(i + 1), object);
  }
  return out;
}

#define AUDIO(key, fn) {"audio", key, fn}
#define PAIR(name) AUDIO("get" #name, get##name), AUDIO("set" #name, set##name)
const LoveFunction love_scene_functions[] = {PAIR(Position),
                                             PAIR(Velocity),
                                             PAIR(Orientation),
                                             PAIR(DopplerScale),
                                             AUDIO("getDistanceModel", get_model),
                                             AUDIO("setDistanceModel", set_model),
                                             AUDIO("getRecordingDevices", devices),
                                             AUDIO("getMaxSceneEffects", scene_limit),
                                             AUDIO("getMaxSourceEffects", source_limit),
                                             AUDIO("isEffectsSupported", supported),
                                             AUDIO("setMixWithSystem", mix_system),
                                             AUDIO("setEffect", set_effect),
                                             AUDIO("getEffect", get_effect),
                                             AUDIO("getActiveEffects", active_effects),
                                             {NULL, NULL, NULL}};
