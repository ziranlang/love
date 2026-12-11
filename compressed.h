#ifndef ZIRAN_LOVE_COMPRESSED_H
#define ZIRAN_LOVE_COMPRESSED_H

#include "love.h"

typedef struct {
  const char *name;
  unsigned linear, srgb;
  unsigned block_width, block_height, block_size, min_blocks;
} LoveBlockFormat;

extern const LoveBlockFormat love_block_formats[];

typedef struct {
  int width, height, size;
  size_t offset;
} LoveMipLevel;

/* With positive signed 32-bit dimensions a complete chain has at most 31 levels. */
typedef struct {
  const LoveBlockFormat *format;
  int levels;
  LoveMipLevel mip[31];
  size_t size;
  unsigned char bytes[];
} LoveCompressedImage;

extern const ZxClass love_compressed_image_class;
int love_ktx_header(const unsigned char *bytes, size_t length);
LoveCompressedImage *love_parse_ktx(const unsigned char *bytes, size_t length);
LoveTexture love_texture_compressed(const LoveCompressedImage *data, int nearest);

#endif
