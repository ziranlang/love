#include "love.h"
#include "sound.h"

#include "zx/heap.h"
#include "zx/json.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* love.audio plays through Ziran's audio module. A Source's file becomes a
   runtime resource; each play starts a voice in the shared mixer. */

typedef struct {
  ZxRuntime *mixer;
  uint32_t resource;
  double voice, volume, pitch;
  int looping;
  LovePcm pcm;
} LoveSource;

static double master_volume = 1;

static void source_finalize(void *data) {
  free(data);
}

static const ZxClass source_class = {.name = "Source", .finalize = source_finalize};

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
  ZxValue parsed = zx_json_parse(r, reply, 0);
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

static int playing(ZxRuntime *r, LoveSource *s) {
  if (!s->voice) {
    return 0;
  }
  char text[96];
  snprintf(text, sizeof text, "{\"op\":\"playing\",\"id\":%.0f}", s->voice);
  ZxValue reply = request(r, s->mixer, text);
  ZxValue value =
      reply.type == ZX_OBJECT ? zx_get(r, reply, zx_utf8(r, "playing")) : zx_void();
  return value.type == ZX_BOOLEAN && value.number;
}

static int play(ZxRuntime *r, LoveSource *s) {
  if (playing(r, s)) {
    return 1;
  }
  char text[160];
  snprintf(text, sizeof text,
           "{\"op\":\"play\",\"sound\":%u,\"volume\":%.6f,\"loop\":%s}", s->resource,
           s->volume * master_volume, s->looping ? "true" : "false");
  s->voice = reply_number(r, request(r, s->mixer, text), "id", 0);
  return s->voice != 0;
}

static void voice_op(ZxRuntime *r, LoveSource *s, const char *op) {
  if (!s->voice) {
    return;
  }
  char text[96];
  snprintf(text, sizeof text, "{\"op\":\"%s\",\"id\":%.0f}", op, s->voice);
  request(r, s->mixer, text);
  if (!strcmp(op, "stop")) {
    s->voice = 0;
  }
}

static LoveSource *source_argument(const ZxValue *args, size_t n,
                                   const char *function) {
  return love_check(args, n, 0, &source_class, function);
}

LOVE_NATIVE(source_play) {
  return zx_boolean(play(r, source_argument(args, n, "play")));
}

LOVE_NATIVE(source_stop) {
  voice_op(r, source_argument(args, n, "stop"), "stop");
  return love_nothing(r);
}

LOVE_NATIVE(source_pause) {
  voice_op(r, source_argument(args, n, "pause"), "pause");
  return love_nothing(r);
}

LOVE_NATIVE(source_resume) {
  voice_op(r, source_argument(args, n, "resume"), "resume");
  return love_nothing(r);
}

LOVE_NATIVE(source_is_playing) {
  return zx_boolean(playing(r, source_argument(args, n, "isPlaying")));
}

LOVE_NATIVE(source_set_volume) {
  LoveSource *s = source_argument(args, n, "setVolume");
  s->volume = love_number(args, n, 1, "setVolume");
  if (s->voice) {
    char text[128];
    snprintf(text, sizeof text, "{\"op\":\"volume\",\"id\":%.0f,\"volume\":%.6f}",
             s->voice, s->volume * master_volume);
    request(r, s->mixer, text);
  }
  return love_nothing(r);
}

LOVE_NATIVE(source_get_volume) {
  return zx_number(source_argument(args, n, "getVolume")->volume);
}

LOVE_NATIVE(source_set_looping) {
  LoveSource *s = source_argument(args, n, "setLooping");
  int looping = love_boolean(args, n, 1, 0);
  if (looping && s->mixer != r) {
    zx_error("embedded audio sources cannot loop");
  }
  s->looping = looping;
  return love_nothing(r);
}

LOVE_NATIVE(source_is_looping) {
  return zx_boolean(source_argument(args, n, "isLooping")->looping);
}

LOVE_NATIVE(source_set_pitch) {
  source_argument(args, n, "setPitch")->pitch = love_number(args, n, 1, "setPitch");
  return love_nothing(r);
}

LOVE_NATIVE(source_get_pitch) {
  return zx_number(source_argument(args, n, "getPitch")->pitch);
}

LOVE_NATIVE(source_get_duration) {
  LoveSource *s = source_argument(args, n, "getDuration");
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
  LoveSource *s = source_argument(args, n, "clone");
  LoveSource *copy = malloc(sizeof *copy);
  if (!copy) {
    zx_error("out of memory");
  }
  *copy = *s;
  copy->voice = 0;
  return source_value(r, copy);
}

LOVE_NATIVE(source_kind) {
  source_argument(args, n, "getType");
  return love_text(r, "static");
}

LOVE_NATIVE(source_channels) {
  LoveSource *s = source_argument(args, n, "getChannelCount");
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
    {"Source", "resume", source_resume},
    {"Source", "isPlaying", source_is_playing},
    {"Source", "setVolume", source_set_volume},
    {"Source", "getVolume", source_get_volume},
    {"Source", "setLooping", source_set_looping},
    {"Source", "isLooping", source_is_looping},
    {"Source", "setPitch", source_set_pitch},
    {"Source", "getPitch", source_get_pitch},
    {"Source", "getDuration", source_get_duration},
    {"Source", "clone", source_clone},
    {"Source", "type", source_type},
    {"Source", "getType", source_kind},
    {"Source", "getChannelCount", source_channels},
    {NULL, NULL, NULL}};

static ZxValue source_value(ZxRuntime *r, LoveSource *s) {
  return love_object(r, &source_class, s, "Source", source_methods);
}

static ZxValue make_source(ZxRuntime *r, ZxRuntime *mixer, uint32_t resource) {
  LoveSource *source = calloc(1, sizeof *source);
  if (!source) {
    zx_error("out of memory");
  }
  *source = (LoveSource){.mixer = mixer, .resource = resource, .volume = 1, .pitch = 1};
  const ZxResource *asset = &mixer->program.resources[resource];
  size_t offset;
  love_wave_info(asset->bytes, asset->length, &source->pcm, &offset);
  return source_value(r, source);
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

static const char *mime_for(const char *path) {
  const char *dot = strrchr(path, '.');
  if (dot && !strcmp(dot, ".wav")) {
    return "audio/wav";
  }
  if (dot && (!strcmp(dot, ".ogg") || !strcmp(dot, ".opus"))) {
    return "audio/ogg";
  }
  return NULL;
}

LOVE_NATIVE(new_source) {
  if (love_guest(r) && love_argument(args, n, 0).type == ZX_OBJECT) {
    ZxValue binding = zx_native(r, zx_utf8(r, "love.audio.newResourceSource"));
    return zx_call(r, binding, args, n);
  }
  if (!love_is_nil(love_argument(args, n, 1))) {
    char *mode = love_string(r, args, n, 1, NULL, "newSource");
    int supported = !strcmp(mode, "static");
    free(mode);
    if (!supported) {
      zx_error("Only static audio sources are supported");
    }
  }
  size_t wave_length;
  unsigned char *wave = love_sound_wave(love_argument(args, n, 0), &wave_length);
  if (wave) {
    return make_source(r, r, zx_resource_append(r, "audio/wav", wave, wave_length));
  }
  char *path = love_string(r, args, n, 0, NULL, "newSource");
  char shown[256];
  snprintf(shown, sizeof shown, "%s", path);
  const char *mime = mime_for(path);
  size_t length;
  unsigned char *bytes = mime ? love_read_for(r, path, &length) : NULL;
  free(path);
  if (!mime) {
    zx_error("Could not decode file '%s': only WAV and Ogg Opus sounds are supported",
             shown);
  }
  if (!bytes) {
    zx_error("Could not open file %s. Does not exist.", shown);
  }
  return make_source(r, r, zx_resource_append(r, mime, bytes, length));
}

LOVE_NATIVE(audio_play) {
  for (size_t i = 0; i < n; i++) {
    LoveSource *s = zx_userdata_data(args[i], &source_class);
    if (s) {
      play(r, s);
    }
  }
  return love_nothing(r);
}

LOVE_NATIVE(audio_stop) {
  if (!n) {
    request(r, r, "{\"op\":\"stopAll\"}");
    return love_nothing(r);
  }
  for (size_t i = 0; i < n; i++) {
    LoveSource *s = zx_userdata_data(args[i], &source_class);
    if (s) {
      voice_op(r, s, "stop");
    }
  }
  return love_nothing(r);
}

LOVE_NATIVE(audio_set_volume) {
  master_volume = love_number(args, n, 0, "setVolume");
  return love_nothing(r);
}

LOVE_NATIVE(audio_get_volume) {
  return zx_number(master_volume);
}

const LoveFunction love_audio_functions[] = {{"audio", "newSource", new_source},
                                             {"audio", "play", audio_play},
                                             {"audio", "stop", audio_stop},
                                             {"audio", "setVolume", audio_set_volume},
                                             {"audio", "getVolume", audio_get_volume},
                                             {NULL, NULL, NULL}};
