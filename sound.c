#include "sound.h"
#include "zx/series.h"
#include "file.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

/* Keep source-rate PCM intact. Conversion to mixer format happens at playback. */
typedef struct {
  LovePcm format;
  size_t cursor, block;
  unsigned char samples[];
} Sound;

static const ZxClass data_class = {.name = "SoundData", .finalize = free};
static const ZxClass decoder_class = {.name = "Decoder", .finalize = free};
static const LoveFunction data_methods[], decoder_methods[];

static size_t stride(LovePcm f) {
  return f.channels * (f.bits / 8);
}

static size_t byte_count(LovePcm f) {
  return f.frames * stride(f);
}

const unsigned char *love_sound_bytes(ZxValue value, size_t *size) {
  Sound *sound = zx_userdata_data(value, &data_class);
  if (!sound) {
    return NULL;
  }
  *size = byte_count(sound->format);
  return sound->samples;
}

static unsigned read16(const unsigned char *p) {
  return p[0] + 256u * p[1];
}

static unsigned read32(const unsigned char *p) {
  return read16(p) + (read16(p + 2) << 16);
}

static void write16(unsigned char *p, unsigned v) {
  p[0] = v;
  p[1] = v >> 8;
}

static void write32(unsigned char *p, unsigned v) {
  write16(p, v);
  write16(p + 2, v >> 16);
}

int love_wave_info(const unsigned char *bytes, size_t length, LovePcm *format,
                   size_t *offset) {
  if (length < 12 || memcmp(bytes, "RIFF", 4) || memcmp(bytes + 8, "WAVE", 4) ||
      read32(bytes + 4) > length - 8) {
    return 0;
  }
  length = (size_t)read32(bytes + 4) + 8;
  LovePcm f = {0};
  for (size_t pos = 12; pos <= length && length - pos >= 8;) {
    const unsigned char *chunk = bytes + pos, *p = chunk + 8;
    size_t size = read32(chunk + 4);
    pos += 8;
    if (size > length - pos) {
      return 0;
    }
    if (!memcmp(chunk, "fmt ", 4)) {
      if (size < 16 || read16(p) != 1) {
        return 0;
      }
      f.channels = read16(p + 2);
      f.rate = read32(p + 4);
      f.bits = read16(p + 14);
      if (!f.rate || !f.channels || f.channels > 8 || (f.bits != 8 && f.bits != 16) ||
          read16(p + 12) != stride(f)) {
        return 0;
      }
    } else if (!memcmp(chunk, "data", 4)) {
      if (!f.rate || !size || size % stride(f)) {
        return 0;
      }
      f.frames = size / stride(f);
      *format = f;
      *offset = pos;
      return 1;
    }
    pos += size;
    if (pos == length) {
      break;
    }
    pos += size % 2;
  }
  return 0;
}

static unsigned char *wave_bytes(Sound *data, size_t *length) {
  if (!data) {
    return NULL;
  }
  LovePcm f = data->format;
  size_t size = byte_count(f);
  *length = 44 + size + size % 2;
  unsigned char *bytes = calloc(1, *length);
  if (!bytes) {
    zx_error("out of memory");
  }
  memcpy(bytes, "RIFF", 4);
  write32(bytes + 4, *length - 8);
  memcpy(bytes + 8, "WAVEfmt ", 8);
  write32(bytes + 16, 16);
  write16(bytes + 20, 1);
  write16(bytes + 22, f.channels);
  write32(bytes + 24, f.rate);
  write32(bytes + 28, f.rate * stride(f));
  write16(bytes + 32, stride(f));
  write16(bytes + 34, f.bits);
  memcpy(bytes + 36, "data", 4);
  write32(bytes + 40, size);
  memcpy(bytes + 44, data->samples, size);
  return bytes;
}

unsigned char *love_sound_wave(ZxValue value, size_t *length) {
  return wave_bytes(zx_userdata_data(value, &data_class), length);
}

unsigned char *love_decoder_wave(ZxValue value, size_t *length) {
  return wave_bytes(zx_userdata_data(value, &decoder_class), length);
}

int love_sound_stream_info(ZxValue value, LovePcm *format, size_t *cursor) {
  Sound *s = zx_userdata_data(value, &decoder_class);
  if (!s) {
    return 0;
  }
  if (format) {
    *format = s->format;
  }
  if (cursor) {
    *cursor = s->cursor;
  }
  return 1;
}

static Sound *sound(LovePcm f, const unsigned char *samples, size_t block) {
  size_t size = byte_count(f);
  if (size > UINT32_MAX - 64 || size > SIZE_MAX - sizeof(Sound)) {
    zx_error("Sound too large");
  }
  Sound *s = malloc(sizeof *s + size);
  if (!s) {
    zx_error("out of memory");
  }
  *s = (Sound){.format = f, .block = block};
  if (samples) {
    memcpy(s->samples, samples, size);
  } else {
    memset(s->samples, f.bits == 8 ? 128 : 0, size);
  }
  return s;
}

static ZxValue wrap(ZxRuntime *r, Sound *s) {
  if (s->block) {
    return love_object(r, &decoder_class, s, "Decoder", decoder_methods);
  }
  return love_object(r, &data_class, s, "SoundData", data_methods);
}

ZxValue love_new_pcm(ZxRuntime *r, LovePcm format, unsigned char **buffer) {
  Sound *s = sound(format, NULL, 0);
  *buffer = s->samples;
  return wrap(r, s);
}

static ZxValue load(ZxRuntime *r, const ZxValue *args, size_t n, size_t block) {
  size_t length = 0, offset = 0;
  const unsigned char *bytes = love_file_data_bytes(love_argument(args, n, 0), &length);
  unsigned char *owned = NULL;
  if (!bytes) {
    char *path = love_string(r, args, n, 0, NULL, "sound");
    bytes = owned = love_read_for(r, path, &length);
    free(path);
  }
  LovePcm format;
  if (!bytes || !love_wave_info(bytes, length, &format, &offset) ||
      (block && block < stride(format))) {
    free(owned);
    zx_error("Expected 8 or 16 bit PCM WAV with a complete sample frame");
  }
  Sound *s = sound(format, bytes + offset, block);
  free(owned);
  return wrap(r, s);
}

LOVE_NATIVE(new_decoder) {
  double block = love_optional(r, args, n, 1, 16384, "newDecoder");
  if (!(block >= 1 && block <= INT32_MAX)) {
    zx_error("Invalid decoder buffer size");
  }
  return load(r, args, n, (size_t)block);
}

LOVE_NATIVE(new_data) {
  ZxValue first = love_argument(args, n, 0);
  Sound *decoder = zx_userdata_data(first, &decoder_class);
  if (decoder) {
    LovePcm f = decoder->format;
    f.frames -= decoder->cursor;
    Sound *copy = sound(f, decoder->samples + decoder->cursor * stride(f), 0);
    decoder->cursor = decoder->format.frames;
    return wrap(r, copy);
  }
  if (first.type != ZX_NUMBER) {
    return load(r, args, n, 0);
  }
  double rate = love_optional(r, args, n, 1, 44100, "newSoundData"),
         bits = love_optional(r, args, n, 2, 16, "newSoundData"),
         channels = love_optional(r, args, n, 3, 1, "newSoundData");
  if (!(rate >= 1 && rate <= UINT32_MAX / 16 && channels >= 1 && channels <= 8 &&
        (bits == 8 || bits == 16) && first.number >= 1 &&
        first.number <= (UINT32_MAX - 64) / (channels * (bits / 8)))) {
    zx_error("Invalid PCM format or sample count");
  }
  return wrap(r, sound((LovePcm){first.number, rate, bits, channels}, NULL, 0));
}

#define DATA() ((Sound *)love_check(args, n, 0, &data_class, __func__))
#define DECODER() ((Sound *)love_check(args, n, 0, &decoder_class, __func__))

static LovePcm format(const ZxValue *args, size_t n) {
  Sound *data = zx_userdata_data(love_argument(args, n, 0), &data_class);
  return data ? data->format : DECODER()->format;
}

LOVE_NATIVE(rate) {
  return zx_number(format(args, n).rate);
}

LOVE_NATIVE(depth) {
  return zx_number(format(args, n).bits);
}

LOVE_NATIVE(channels) {
  return zx_number(format(args, n).channels);
}

LOVE_NATIVE(duration) {
  LovePcm f = format(args, n);
  return zx_number((double)f.frames / f.rate);
}

LOVE_NATIVE(count) {
  return zx_number(DATA()->format.frames);
}

LOVE_NATIVE(size) {
  return zx_number(byte_count(DATA()->format));
}

LOVE_NATIVE(bytes) {
  Sound *s = DATA();
  return zx_byte_string(r, (const char *)s->samples, byte_count(s->format));
}

LOVE_NATIVE(copy_data) {
  Sound *s = DATA();
  return wrap(r, sound(s->format, s->samples, 0));
}

LOVE_NATIVE(copy_decoder) {
  Sound *s = DECODER();
  return wrap(r, sound(s->format, s->samples, s->block));
}

LOVE_NATIVE(seek) {
  Sound *s = DECODER();
  double seconds = love_number(r, args, n, 1, "seek");
  if (!(seconds >= 0 && seconds <= (double)s->format.frames / s->format.rate)) {
    zx_error("Seek outside audio data");
  }
  s->cursor = (size_t)(seconds * s->format.rate);
  return love_nothing(r);
}

LOVE_NATIVE(decode) {
  Sound *s = DECODER();
  LovePcm f = s->format;
  if (s->cursor >= f.frames) {
    return zx_null();
  }
  f.frames -= s->cursor;
  if (f.frames > s->block / stride(f)) {
    f.frames = s->block / stride(f);
  }
  Sound *out = sound(f, s->samples + s->cursor * stride(f), 0);
  s->cursor += f.frames;
  return wrap(r, out);
}

static unsigned char *sample(ZxRuntime *r, Sound *s, const ZxValue *args, size_t n,
                             int channel) {
  double index = love_number(r, args, n, 1, "sample");
  LovePcm f = s->format;
  if (channel) {
    double c = love_number(r, args, n, 2, "sample");
    if (!(c >= 1 && c <= f.channels && floor(c) == c)) {
      zx_error("Invalid channel");
    }
    if (floor(index) != index) {
      zx_error("Expected integer sample index");
    }
    index = index * f.channels + c - 1;
  }
  if (!(index >= 0 && index < f.frames * f.channels && floor(index) == index)) {
    zx_error("Sample out of range");
  }
  return s->samples + (size_t)index * (f.bits / 8);
}

LOVE_NATIVE(get_sample) {
  Sound *s = DATA();
  unsigned char *p = sample(r, s, args, n, n > 2);
  return zx_number(s->format.bits == 8 ? ((int)*p - 128) / 127.0
                                       : (int16_t)read16(p) / 32767.0);
}

LOVE_NATIVE(set_sample) {
  Sound *s = DATA();
  unsigned char *p = sample(r, s, args, n, n > 3);
  double v = love_number(r, args, n, n > 3 ? 3 : 2, "setSample");
  v = fmin(1, fmax(-1, v));
  if (s->format.bits == 8) {
    *p = (unsigned char)(128 + (int)(127 * v));
  } else {
    write16(p, (uint16_t)(int16_t)(32767 * v));
  }
  return love_nothing(r);
}

#define FORMAT(type)                                                                   \
  {type, "getSampleRate", rate}, {type, "getChannelCount", channels},                  \
      {type, "getBitDepth", depth}, {                                                  \
    type, "getDuration", duration                                                      \
  }
static const LoveFunction data_methods[] = {FORMAT("SoundData"),
                                            {"SoundData", "clone", copy_data},
                                            {"SoundData", "getSampleCount", count},
                                            {"SoundData", "getSample", get_sample},
                                            {"SoundData", "setSample", set_sample},
                                            {"SoundData", "getSize", size},
                                            {"SoundData", "getString", bytes},
                                            {NULL, NULL, NULL}};
static const LoveFunction decoder_methods[] = {FORMAT("Decoder"),
                                               {"Decoder", "decode", decode},
                                               {"Decoder", "seek", seek},
                                               {"Decoder", "clone", copy_decoder},
                                               {NULL, NULL, NULL}};
const LoveFunction love_sound_functions[] = {{"sound", "newSoundData", new_data},
                                             {"sound", "newDecoder", new_decoder},
                                             {NULL, NULL, NULL}};

static unsigned char *sample_span(const ZxNumberBatch *batch, Sound *sound) {
  ZxSeries index = batch->args[0];
  if (!sound || index.operation != ZX_SERIES_LINEAR || index.modulus ||
      index.step != 1) {
    return NULL;
  }
  size_t start = index.start + batch->offset;
  if ((uint64_t)start + batch->count >
      (uint64_t)sound->format.frames * sound->format.channels) {
    return NULL;
  }
  return sound->samples + start * (sound->format.bits / 8);
}

/* Prove the whole read span repeats byte-for-byte before comparing only
 * its first period. The caller still checks the decoded sample values. */
int love_repeating_samples(ZxNative method, const ZxNumberBatch *batch,
                           uint32_t period) {
  if (method != get_sample || batch->argc != 1 || !period || period >= batch->count) {
    return 0;
  }
  Sound *sound = zx_userdata_data(batch->receiver, &data_class);
  const unsigned char *p = sample_span(batch, sound);
  if (!p) {
    return 0;
  }
  size_t width = sound->format.bits / 8;
  return !memcmp(p, p + period * width, (batch->count - period) * width);
}

static int get_samples(const ZxNumberBatch *batch) {
  Sound *sound = zx_userdata_data(batch->receiver, &data_class);
  const unsigned char *p = sample_span(batch, sound);
  if (!p || batch->argc != 1 || batch->width != 1) {
    return 0;
  }
  if (sound->format.bits == 8) {
    for (uint32_t i = 0; i < batch->count; i++) {
      batch->results[i][0] = ((int)p[i] - 128) / 127.0;
    }
  } else {
    for (uint32_t i = 0; i < batch->count; i++) {
      batch->results[i][0] = (int16_t)read16(p + 2 * i) / 32767.0;
    }
  }
  return 1;
}

static int set_samples(const ZxNumberBatch *batch) {
  Sound *sound = zx_userdata_data(batch->receiver, &data_class);
  unsigned char *p = sample_span(batch, sound);
  if (!p || batch->argc != 2 || batch->reader) {
    return 0;
  }
  ZxSeries values = batch->args[1];
  size_t period = zx_series_period(values);
  size_t span = period && period < batch->count ? period : batch->count;
  size_t width = sound->format.bits / 8;
  for (size_t i = 0; i < span; i++) {
    double v = fmin(1, fmax(-1, zx_series_at(values, batch->offset + i)));
    if (width == 1) {
      p[i] = (unsigned char)(128 + (int)(127 * v));
    } else {
      write16(p + 2 * i, (uint16_t)(int16_t)(32767 * v));
    }
  }
  /* Copy only complete, already encoded periods. */
  while (span < batch->count) {
    size_t remaining = batch->count - span;
    size_t take = remaining < span ? remaining : span;
    memcpy(p + span * width, p, take * width);
    span += take;
  }
  return 1;
}

void love_register_sound_batches(ZxRuntime *r) {
  zx_register_batch_method(r, get_sample, get_samples, 0);
  zx_register_batch_method(r, set_sample, set_samples, 1);
}
