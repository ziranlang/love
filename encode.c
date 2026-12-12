#include "file.h"
#include "../raster/encode.h"
#include "../zip/codecs.h"
#include "../zip/deflate.h"

static uint8_t *compress_png(const uint8_t *bytes, size_t length, size_t *size) {
  return zc_compress(ZC_ZLIB, bytes, length, 6, size);
}

ZxValue love_encode_image(ZxRuntime *r, ZxValue self, const ZxValue *args, size_t n) {
  (void)self;
  LoveImageData *image = love_check(args, n, 0, &love_image_data_class, "encode");
  char *format = love_string(r, args, n, 1, NULL, "encode");
  uint8_t *bytes = NULL;
  size_t size = 0;
  unsigned w = image->width, h = image->height;
  if (!strcmp(format, "png")) {
    bytes = zr_png(image->pixels, w, h, compress_png, ziran_zip_crc32, &size);
  } else if (!strcmp(format, "bmp") || !strcmp(format, "tga")) {
    bytes = zr_bgra(image->pixels, w, h, *format == 'b', &size);
  }
#if !defined(__ANDROID__) && !defined(_WIN32)
  else if (!strcmp(format, "jpg")) {
    bytes = zr_jpeg(image->pixels, w, h, &size);
  }
#endif
  int save = !love_is_nil(love_argument(args, n, 2));
  char filename[64];
  snprintf(filename, sizeof filename, "Image.%s", format);
  free(format);
  if (!bytes) {
    zx_error("Cannot encode image in requested format");
  }
  char *name = save ? love_string(r, args, n, 2, NULL, "encode") : strdup(filename);
  if (save) {
    FILE *file = love_open_save(name, "wb");
    int ok = file && fwrite(bytes, 1, size, file) == size;
    if (file && fclose(file)) {
      ok = 0;
    }
    if (!ok) {
      free(bytes);
      free(name);
      zx_error("Could not write image");
    }
  }
  return love_file_data(r, name, bytes, size);
}
