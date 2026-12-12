#ifndef ZIRAN_LOVE_SOUND_H
#define ZIRAN_LOVE_SOUND_H
#include "love.h"

typedef struct {
  size_t frames;
  unsigned rate, bits, channels;
} LovePcm;

int love_wave_info(const unsigned char *bytes, size_t length, LovePcm *format,
                   size_t *offset);
unsigned char *love_sound_wave(ZxValue value, size_t *length);
ZxValue love_new_pcm(ZxRuntime *, LovePcm, unsigned char **);
unsigned char *love_decoder_wave(ZxValue, size_t *length);
int love_sound_stream_info(ZxValue, LovePcm *, size_t *cursor);
#endif
