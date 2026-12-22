#include "compressed.h"
#include "file.h"

#include <limits.h>
#include <stdlib.h>
#include <string.h>

/* KTX 1.1 stores OpenGL internal format numbers on disk. Keep the block
   geometry next to the corresponding linear and sRGB encodings. */
const LoveBlockFormat love_block_formats[] = {
    {"DXT1", 0x83f0, 0x8c4c, 4, 4, 8, 1},
    {"DXT1", 0x83f1, 0x8c4d, 4, 4, 8, 1},
    {"DXT3", 0x83f2, 0x8c4e, 4, 4, 16, 1},
    {"DXT5", 0x83f3, 0x8c4f, 4, 4, 16, 1},
    {"BC4", 0x8dbb, 0, 4, 4, 8, 1},
    {"BC4s", 0x8dbc, 0, 4, 4, 8, 1},
    {"BC5", 0x8dbd, 0, 4, 4, 16, 1},
    {"BC5s", 0x8dbe, 0, 4, 4, 16, 1},
    {"BC6h", 0x8e8f, 0, 4, 4, 16, 1},
    {"BC6hs", 0x8e8e, 0, 4, 4, 16, 1},
    {"BC7", 0x8e8c, 0x8e8d, 4, 4, 16, 1},
    {"PVR1rgb4", 0x8c00, 0x8a55, 4, 4, 8, 2},
    {"PVR1rgb2", 0x8c01, 0x8a54, 8, 4, 8, 2},
    {"PVR1rgba4", 0x8c02, 0x8a57, 4, 4, 8, 2},
    {"PVR1rgba2", 0x8c03, 0x8a56, 8, 4, 8, 2},
    {"ETC1", 0x8d64, 0, 4, 4, 8, 1},
    {"EACr", 0x9270, 0, 4, 4, 8, 1},
    {"EACrs", 0x9271, 0, 4, 4, 8, 1},
    {"EACrg", 0x9272, 0, 4, 4, 16, 1},
    {"EACrgs", 0x9273, 0, 4, 4, 16, 1},
    {"ETC2rgb", 0x9274, 0x9275, 4, 4, 8, 1},
    {"ETC2rgba1", 0x9276, 0x9277, 4, 4, 8, 1},
    {"ETC2rgba", 0x9278, 0x9279, 4, 4, 16, 1},
    {"ASTC4x4", 0x93b0, 0x93d0, 4, 4, 16, 1},
    {"ASTC5x4", 0x93b1, 0x93d1, 5, 4, 16, 1},
    {"ASTC5x5", 0x93b2, 0x93d2, 5, 5, 16, 1},
    {"ASTC6x5", 0x93b3, 0x93d3, 6, 5, 16, 1},
    {"ASTC6x6", 0x93b4, 0x93d4, 6, 6, 16, 1},
    {"ASTC8x5", 0x93b5, 0x93d5, 8, 5, 16, 1},
    {"ASTC8x6", 0x93b6, 0x93d6, 8, 6, 16, 1},
    {"ASTC8x8", 0x93b7, 0x93d7, 8, 8, 16, 1},
    {"ASTC10x5", 0x93b8, 0x93d8, 10, 5, 16, 1},
    {"ASTC10x6", 0x93b9, 0x93d9, 10, 6, 16, 1},
    {"ASTC10x8", 0x93ba, 0x93da, 10, 8, 16, 1},
    {"ASTC10x10", 0x93bb, 0x93db, 10, 10, 16, 1},
    {"ASTC12x10", 0x93bc, 0x93dc, 12, 10, 16, 1},
    {"ASTC12x12", 0x93bd, 0x93dd, 12, 12, 16, 1},
    {0}};

static uint32_t word(const unsigned char *p, int big) {
  uint32_t result = 0;
  for (int i = 0; i < 4; i++) {
    result = (result << 8) | p[big ? i : 3 - i];
  }
  return result;
}

int love_ktx_header(const unsigned char *bytes, size_t length) {
  return length >= 64 && !memcmp(bytes, "\xabKTX 11\xbb\r\n\x1a\n", 12) &&
         (word(bytes + 12, 0) == 0x04030201 || word(bytes + 12, 0) == 0x01020304);
}

static uint64_t block_count(unsigned pixels, unsigned extent, unsigned minimum) {
  unsigned count = (pixels + extent - 1) / extent;
  return count < minimum ? minimum : count;
}

LoveCompressedImage *love_parse_ktx(const unsigned char *bytes, size_t length) {
  if (!love_ktx_header(bytes, length)) {
    return NULL;
  }
  int big = bytes[12] == 4;
  uint32_t code = word(bytes + 28, big);
  const LoveBlockFormat *format = love_block_formats;
  while (format->name && format->linear != code && format->srgb != code) {
    format++;
  }
  uint32_t width = word(bytes + 36, big), height = word(bytes + 40, big);
  uint32_t count = word(bytes + 56, big), metadata = word(bytes + 60, big);
  if (!code || !format->name || word(bytes + 16, big) || word(bytes + 20, big) != 1 ||
      word(bytes + 24, big) || !width || width > INT_MAX || !height ||
      height > INT_MAX || word(bytes + 44, big) || word(bytes + 48, big) ||
      word(bytes + 52, big) != 1 || count > 31 || metadata % 4 ||
      metadata > length - 64) {
    return NULL;
  }
  if (!count) {
    count = 1;
  }
  /* Validate every level before allocating. The stored bytes contain only the
     blocks, in level order, with no KTX metadata or length fields. */
  LoveMipLevel mip[31];
  size_t pos = 64 + (size_t)metadata, total = 0;
  for (uint32_t i = 0; i < count; i++) {
    uint64_t columns = block_count(width, format->block_width, format->min_blocks);
    uint64_t rows = block_count(height, format->block_height, format->min_blocks);
    uint64_t size = columns * rows * format->block_size;
    if (size > INT_MAX || length - pos < 4 || word(bytes + pos, big) != size ||
        size > length - pos - 4 || (width == 1 && height == 1 && i + 1 < count)) {
      return NULL;
    }
    mip[i] = (LoveMipLevel){(int)width, (int)height, (int)size, total};
    pos += 4 + (size_t)size;
    total += (size_t)size;
    width = width > 1 ? width / 2 : 1;
    height = height > 1 ? height / 2 : 1;
  }
  if (total > SIZE_MAX - sizeof(LoveCompressedImage)) {
    return NULL;
  }
  LoveCompressedImage *data = malloc(sizeof *data + total);
  if (!data) {
    return NULL;
  }
  data->format = format;
  data->levels = (int)count;
  data->size = total;
  pos = 64 + (size_t)metadata;
  for (uint32_t i = 0; i < count; i++) {
    data->mip[i] = mip[i];
    memcpy(data->bytes + mip[i].offset, bytes + pos + 4, mip[i].size);
    pos += 4 + (size_t)mip[i].size;
  }
  return data;
}

const ZxClass love_compressed_image_class = {.name = "CompressedImageData",
                                             .finalize = free};

static LoveCompressedImage *check_data(const ZxValue *args, size_t n) {
  return love_check(args, n, 0, &love_compressed_image_class, "CompressedImageData");
}

static LoveMipLevel level(ZxRuntime *r, const ZxValue *args, size_t n) {
  LoveCompressedImage *data = check_data(args, n);
  int index = love_is_nil(love_argument(args, n, 1))
                  ? 1
                  : love_image_integer(r, args, n, 1, "mipmap");
  if (index < 1 || index > data->levels) {
    zx_error("Invalid mipmap index");
  }
  return data->mip[index - 1];
}

LOVE_NATIVE(get_width) {
  return zx_number(level(r, args, n).width);
}

LOVE_NATIVE(get_height) {
  return zx_number(level(r, args, n).height);
}

LOVE_NATIVE(get_dimensions) {
  LoveMipLevel mip = level(r, args, n);
  ZxValue pair[] = {zx_number(mip.width), zx_number(mip.height)};
  return love_values(r, pair, 2);
}

LOVE_NATIVE(get_mipmaps) {
  return zx_number(check_data(args, n)->levels);
}

LOVE_NATIVE(get_format) {
  return love_text(r, check_data(args, n)->format->name);
}

LOVE_NATIVE(get_size) {
  return zx_number((double)check_data(args, n)->size);
}

LOVE_NATIVE(get_string) {
  LoveCompressedImage *data = check_data(args, n);
  return zx_byte_string(r, (const char *)data->bytes, data->size);
}

LOVE_NATIVE(get_type) {
  check_data(args, n);
  return love_text(r, love_compressed_image_class.name);
}

LOVE_NATIVE(type_of) {
  check_data(args, n);
  char *name = love_string(r, args, n, 1, NULL, "typeOf");
  int match = !strcmp(name, love_compressed_image_class.name) ||
              !strcmp(name, "Data") || !strcmp(name, "Object");
  free(name);
  return zx_boolean(match);
}

LOVE_NATIVE_VALUES(clone_data);
static const LoveFunction methods[] = {
    {"CompressedImageData", "getWidth", get_width},
    {"CompressedImageData", "getHeight", get_height},
    {"CompressedImageData", "getDimensions", get_dimensions},
    {"CompressedImageData", "getMipmapCount", get_mipmaps},
    {"CompressedImageData", "getFormat", get_format},
    {"CompressedImageData", "getSize", get_size},
    {"CompressedImageData", "getString", get_string},
    {"CompressedImageData", "clone", clone_data},
    {"CompressedImageData", "type", get_type},
    {"CompressedImageData", "typeOf", type_of},
    {NULL, NULL, NULL}};

static ZxValue push_data(ZxRuntime *r, LoveCompressedImage *data) {
  return love_object(r, &love_compressed_image_class, data,
                     love_compressed_image_class.name, methods);
}

LOVE_NATIVE(clone_data) {
  LoveCompressedImage *data = check_data(args, n);
  size_t size = sizeof *data + data->size;
  LoveCompressedImage *copy = malloc(size);
  if (!copy) {
    zx_error("out of memory");
  }
  memcpy(copy, data, size);
  return push_data(r, copy);
}

static ZxValue load_ktx(ZxRuntime *r, const ZxValue *args, size_t n, int probe) {
  size_t length;
  const unsigned char *bytes = love_file_data_bytes(love_argument(args, n, 0), &length);
  unsigned char *owned = NULL;
  if (!bytes) {
    char *path =
        love_string(r, args, n, 0, NULL, probe ? "isCompressed" : "newCompressedData");
    owned = love_read_for(r, path, &length);
    free(path);
    if (!owned) {
      zx_error("Could not open compressed image file");
    }
    bytes = owned;
  }
  if (probe) {
    int recognized = love_ktx_header(bytes, length);
    free(owned);
    return zx_boolean(recognized);
  }
  LoveCompressedImage *data = love_parse_ktx(bytes, length);
  free(owned);
  if (!data) {
    zx_error("Invalid or unsupported compressed KTX image");
  }
  return push_data(r, data);
}

LOVE_NATIVE(is_compressed) {
  return load_ktx(r, args, n, 1);
}

LOVE_NATIVE(new_compressed_data) {
  return load_ktx(r, args, n, 0);
}

const LoveFunction love_compressed_functions[] = {
    {"image", "isCompressed", is_compressed},
    {"image", "newCompressedData", new_compressed_data},
    {NULL, NULL, NULL}};
