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
#endif
