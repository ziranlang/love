#include "love.h"
#include "zx/series.h"
#include "compressed.h"
#include "file.h"
#include "texture_gl.h"

#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(__has_include)
#if __has_include(<webp/decode.h>)
#define LOVE_WEBP 1
#endif
#endif

#ifdef LOVE_WEBP
#include <webp/decode.h>
#endif

/* stb_image selects its NEON loops by itself only on 64-bit ARM. */
#if defined(__arm__) && defined(__ARM_NEON)
#define STBI_NEON
#endif
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_ONLY_BMP
#define STBI_ONLY_TGA
#define STBI_ONLY_GIF
#include "vendor/stb_image.h"

typedef struct {
  LoveTexture texture;
} LoveImage;

static void image_finalize(void *data) {
  LoveImage *image = data;
  love_graphics_image_count(-1);
  love_texture_destroy(&image->texture);
  free(image);
}

/* A full paste can share the allocation until either image changes. An
 * unshared image needs no counter. Published addresses must stay stable. */
static void release_pixels(LoveImageData *image) {
  if (!image->owners || --*image->owners == 0) {
    free(image->pixels);
    free(image->owners);
  }
}

static unsigned char *writable_pixels(LoveImageData *image) {
  if (image->owners && *image->owners > 1) {
    size_t size = love_image_size(image);
    unsigned char *copy = malloc(size);
    if (!copy) {
      zx_error("out of memory");
    }
    memcpy(copy, image->pixels, size);
    --*image->owners;
    image->owners = NULL;
    image->pixels = copy;
  }
  return image->pixels;
}

void love_image_pin(LoveImageData *image) {
  writable_pixels(image);
  image->pinned = 1;
}

static void image_data_finalize(void *data) {
  LoveImageData *image = data;
  release_pixels(image);
  free(image);
}

static void quad_finalize(void *data) {
  free(data);
}

const ZxClass love_image_class = {.name = "Image", .finalize = image_finalize};
const ZxClass love_image_data_class = {.name = "ImageData",
                                       .finalize = image_data_finalize};
const ZxClass love_quad_class = {.name = "Quad", .finalize = quad_finalize};

LoveTexture *love_drawable_texture(ZxValue value) {
  LoveImage *image = zx_userdata_data(value, &love_image_class);
  if (image) {
    return &image->texture;
  }
  return love_canvas_texture(value);
}

#ifdef LOVE_CANNOT_WAIT
#include <emscripten.h>

/* The browser decodes these pictures in its own time. A view asks each time it paints
   and shows the picture once it is there. */
/* clang-format off */
EM_JS(int, browser_webp, (const unsigned char *bytes, size_t length, int *size, unsigned char **pixels), {
  const pictures = Module.loveWebp = Module.loveWebp || new Map();
  const key = bytes + ':' + length;
  const known = pictures.get(key);
  if (!known) {
    const picture = { state: 0 };
    pictures.set(key, picture);
    createImageBitmap(new Blob([HEAPU8.slice(bytes, bytes + length)], { type: 'image/webp' })).then((bitmap) => {
      const canvas = document.createElement('canvas');
      canvas.width = bitmap.width;
      canvas.height = bitmap.height;
      const context = canvas.getContext('2d', { willReadFrequently: true });
      context.drawImage(bitmap, 0, 0);
      bitmap.close();
      picture.image = context.getImageData(0, 0, canvas.width, canvas.height);
      picture.state = 1;
    }).catch(() => { picture.state = -1; });
    return 0;
  }
  if (!known.state || !pixels) return known.state;
  pictures.delete(key);
  if (known.state < 0) return -1;
  const { width, height, data } = known.image;
  const at = _malloc(data.length);
  if (!at) return -1;
  HEAPU8.set(data, at);
  HEAP32[size / 4] = width;
  HEAP32[size / 4 + 1] = height;
  HEAPU32[pixels / 4] = at;
  return 1;
});
/* clang-format on */
EM_JS_DEPS(love_webp_dependencies, "malloc");

static int is_webp(const unsigned char *bytes, size_t length) {
  return length >= 12 && !memcmp(bytes, "RIFF", 4) && !memcmp(bytes + 8, "WEBP", 4);
}

int love_image_ready(const unsigned char *bytes, size_t length) {
  return !is_webp(bytes, length) || browser_webp(bytes, length, NULL, NULL);
}

static unsigned char *decode_webp(const unsigned char *bytes, size_t length, int *width,
                                  int *height) {
  int size[2] = {0};
  unsigned char *pixels = NULL;
  if (!browser_webp(bytes, length, size, &pixels)) {
    love_cannot_wait("Decoding a WebP picture");
  }
  *width = size[0];
  *height = size[1];
  return pixels;
}
#elif defined(__EMSCRIPTEN__)
#include <emscripten.h>

// clang-format off
EM_ASYNC_JS(unsigned char *, decode_webp_browser,
            (const unsigned char *bytes, size_t length, int *width, int *height), {
  let bitmap;
  try {
    bitmap = await createImageBitmap(new Blob([HEAPU8.slice(bytes, bytes + length)], {type: 'image/webp'}));
    const canvas = new OffscreenCanvas(bitmap.width, bitmap.height);
    const context = canvas.getContext('2d');
    context.drawImage(bitmap, 0, 0);
    const pixels = context.getImageData(0, 0, bitmap.width, bitmap.height).data;
    const result = _malloc(pixels.length);
    if (!result) return 0;
    HEAPU8.set(pixels, result);
    HEAP32[width / 4] = bitmap.width;
    HEAP32[height / 4] = bitmap.height;
    return result;
  } catch (error) {
    return 0;
  } finally {
    if (bitmap) bitmap.close();
  }
});
// clang-format on

static unsigned char *decode_webp(const unsigned char *bytes, size_t length, int *width,
                                  int *height) {
  return decode_webp_browser(bytes, length, width, height);
}
#elif defined(__ANDROID__)
#define decode_webp love_android_decode_webp
#elif defined(LOVE_WEBP)
static unsigned char *decode_webp(const unsigned char *bytes, size_t length, int *width,
                                  int *height) {
  if (!WebPGetInfo(bytes, length, width, height)) {
    return NULL;
  }
  /* libwebp bounds both dimensions at WEBP_MAX_DIMENSION. */
  size_t size = (size_t)*width * (size_t)*height * 4;
  unsigned char *pixels = malloc(size);
  if (pixels && !WebPDecodeRGBAInto(bytes, length, pixels, size, *width * 4)) {
    free(pixels);
    return NULL;
  }
  return pixels;
}
#endif

static unsigned char *decode_bytes(const unsigned char *bytes, size_t length,
                                   int *width, int *height, int *rgba16,
                                   const char **reason) {
  if (rgba16) {
    *rgba16 = 0;
  }
#if defined(LOVE_WEBP) || defined(__EMSCRIPTEN__) || defined(__ANDROID__)
  if (length >= 12 && !memcmp(bytes, "RIFF", 4) && !memcmp(bytes + 8, "WEBP", 4)) {
    *reason = "invalid WebP image";
    return decode_webp(bytes, length, width, height);
  }
#endif
  if (length > INT_MAX) {
    *reason = "image data is too large";
    return NULL;
  }
  unsigned char *pixels;
  if (rgba16 && stbi_is_16_bit_from_memory(bytes, (int)length)) {
    *rgba16 = 1;
    pixels = (unsigned char *)stbi_load_16_from_memory(bytes, (int)length, width,
                                                       height, NULL, 4);
  } else {
    pixels = stbi_load_from_memory(bytes, (int)length, width, height, NULL, 4);
  }
  *reason = stbi_failure_reason();
  return pixels;
}

unsigned char *love_image_decode(const unsigned char *bytes, size_t length, int *width,
                                 int *height) {
  const char *reason;
  return decode_bytes(bytes, length, width, height, NULL, &reason);
}

/* Decodes the file PATH names and frees PATH, also when it fails. */
static unsigned char *decode(ZxRuntime *r, char *path, int *width, int *height,
                             int *rgba16) {
  char shown[256];
  snprintf(shown, sizeof shown, "%s", path);
  size_t length;
  unsigned char *bytes = love_read_for(r, path, &length);
  free(path);
  if (!bytes) {
    zx_error("Could not open file %s. Does not exist.", shown);
  }
  const char *reason;
  unsigned char *pixels = decode_bytes(bytes, length, width, height, rgba16, &reason);
  free(bytes);
  if (!pixels) {
    zx_error("Could not decode file '%s' to ImageData: %s", shown, reason);
  }
  return pixels;
}

static const ZxResource *image_resource(ZxRuntime *r, ZxValue value) {
  if (value.type != ZX_OBJECT) {
    return NULL;
  }
  ZxValue reference = zx_get(r, value, zx_utf8(r, "__ziranResource"));
  if (reference.type != ZX_NUMBER || !(reference.number >= 0) ||
      reference.number >= r->program.resource_count ||
      reference.number != (uint32_t)reference.number) {
    return NULL;
  }
  return &r->program.resources[(uint32_t)reference.number];
}

/* Image */

LOVE_NATIVE(image_replace_pixels) {
  LoveImage *image = love_check(args, n, 0, &love_image_class, "replacePixels");
  LoveImageData *data = love_check(args, n, 1, &love_image_data_class, "replacePixels");
  if (image->texture.compressed_format ||
      data->rgba16 !=
          (image->texture.format && !strcmp(image->texture.format, "rgba16"))) {
    zx_error("Pixel formats must match");
  }
  LoveTexture *texture = &image->texture;
  int level = love_is_nil(love_argument(args, n, 3))
                  ? 1
                  : love_image_integer(r, args, n, 3, "replacePixels");
  if (level < 1 || level > texture->levels) {
    zx_error("Invalid mipmap index for replacePixels");
  }
  int width = texture->width >> (level - 1), height = texture->height >> (level - 1);
  int slices = texture->type == LOVE_TEXTURE_VOLUME ? texture->slices >> (level - 1)
                                                    : texture->slices;
  int slice = love_is_nil(love_argument(args, n, 2))
                  ? 1
                  : love_image_integer(r, args, n, 2, "replacePixels");
  if (slice < 1 || slice > (slices > 0 ? slices : 1)) {
    zx_error("Invalid slice index for replacePixels");
  }
  int x = 0, y = 0;
  if (!love_is_nil(love_argument(args, n, 4))) {
    x = love_image_integer(r, args, n, 4, "replacePixels");
    y = love_image_integer(r, args, n, 5, "replacePixels");
  }
  if (x < 0 || y < 0 || x > (width > 0 ? width : 1) - data->width ||
      y > (height > 0 ? height : 1) - data->height) {
    zx_error("ImageData extends outside the image");
  }
  love_texture_replace(texture, slice - 1, level - 1, x, y, data->width, data->height,
                       data->pixels, level == 1 && love_boolean(args, n, 6, 1));
  return love_nothing(r);
}

LOVE_NATIVE(image_is_compressed) {
  LoveImage *image = love_check(args, n, 0, &love_image_class, "isCompressed");
  return zx_boolean(image->texture.compressed_format != NULL);
}

LOVE_NATIVE(image_is_linear) {
  LoveImage *image = love_check(args, n, 0, &love_image_class, "isFormatLinear");
  return zx_boolean(image->texture.linear);
}

static const LoveFunction image_methods[] = {
    {"Image", "isCompressed", image_is_compressed},
    {"Image", "isFormatLinear", image_is_linear},
    {"Image", "replacePixels", image_replace_pixels},
    {NULL, NULL, NULL}};

LOVE_NATIVE(new_image) {
  (void)self;
  love_boot(r);
  ZxValue source = love_argument(args, n, 0);
  LoveImageData *data = zx_userdata_data(source, &love_image_data_class);
  LoveCompressedImage *compressed =
      zx_userdata_data(source, &love_compressed_image_class);
  LoveCompressedImage *parsed = NULL;
  int width = 0, height = 0, rgba16 = data && data->rgba16;
  unsigned char *pixels = NULL;
  if (data) {
    width = data->width;
    height = data->height;
  } else if (!compressed) {
    const ZxResource *resource = image_resource(r, source);
    size_t length = 0;
    const unsigned char *bytes = love_file_data_bytes(source, &length);
    unsigned char *owned = NULL;
    if (resource) {
      bytes = resource->bytes;
      length = resource->length;
    } else if (!bytes) {
      char *path = love_string(r, args, n, 0, NULL, "newImage");
      owned = love_read_for(r, path, &length);
      if (!owned) {
        char shown[256];
        snprintf(shown, sizeof shown, "%s", path);
        free(path);
        zx_error("Could not open file %s. Does not exist.", shown);
      }
      free(path);
      bytes = owned;
    }
    if (love_ktx_header(bytes, length)) {
      compressed = parsed = love_parse_ktx(bytes, length);
      free(owned);
      if (!compressed) {
        zx_error("Invalid or unsupported compressed KTX image");
      }
    } else {
      const char *reason;
      pixels = decode_bytes(bytes, length, &width, &height, &rgba16, &reason);
      free(owned);
      if (!pixels) {
        zx_error("Could not decode image: %s", reason);
      }
    }
  }
  ZxValue settings = love_argument(args, n, 1);
  int mipmaps = zlua_truth(love_field(r, settings, "mipmaps"));
  int linear = zlua_truth(love_field(r, settings, "linear"));
  LoveImage *image = calloc(1, sizeof *image);
  if (!image) {
    stbi_image_free(pixels);
    free(parsed);
    zx_error("out of memory");
  }
  if (compressed) {
    image->texture = love_texture_compressed(compressed, love_default_nearest());
    free(parsed);
    if (!image->texture.id) {
      free(image);
      zx_error("Unsupported compressed texture or incomplete mipmap chain");
    }
  } else {
    const unsigned char *source_pixels = data ? data->pixels : pixels;
    image->texture = love_texture_slices(LOVE_TEXTURE_2D, width, height, 1,
                                         &source_pixels, mipmaps, linear, rgba16);
    stbi_image_free(pixels);
  }
  if (!image->texture.id) {
    free(image);
    zx_error("Could not allocate image texture");
  }
  image->texture.linear = linear;
  love_graphics_image_count(1);
  return love_object(r, &love_image_class, image, "Image", image_methods);
}

static ZxValue new_layered_image(ZxRuntime *r, const ZxValue *args, size_t n,
                                 int type) {
  love_boot(r);
  ZxValue source = love_argument(args, n, 0);
  ZxValue settings = love_argument(args, n, 1);
  int mipmaps = zlua_truth(love_field(r, settings, "mipmaps"));
  int linear = zlua_truth(love_field(r, settings, "linear"));
  size_t count = zlua_is_table(source) ? zlua_table_length(source) : 0;
  if (!count || count > INT_MAX || (type == LOVE_TEXTURE_CUBE && count != 6)) {
    zx_error("Expected an image slice table");
  }
  unsigned char **decoded = calloc(count, sizeof *decoded);
  const unsigned char **pixels = calloc(count, sizeof *pixels);
  if (!decoded || !pixels) {
    free(decoded);
    free(pixels);
    zx_error("out of memory");
  }
  int width = 0, height = 0, valid = 1, rgba16 = 0;
  for (size_t i = 0; i < count && valid; i++) {
    ZxValue item = zlua_table_get(source, zx_number(i + 1));
    LoveImageData *data = zx_userdata_data(item, &love_image_data_class);
    int w = 0, h = 0, wide = data && data->rgba16;
    if (data) {
      w = data->width;
      h = data->height;
      pixels[i] = data->pixels;
    } else {
      size_t length = 0;
      unsigned char *owned = NULL;
      const unsigned char *bytes = love_file_data_bytes(item, &length);
      const ZxResource *resource = image_resource(r, item);
      if (resource) {
        bytes = resource->bytes;
        length = resource->length;
      } else if (item.type == ZX_STRING) {
        char *path = love_string(r, &item, 1, 0, NULL, "new texture");
        bytes = owned = love_read_for(r, path, &length);
        free(path);
      }
      if (bytes) {
        const char *reason;
        pixels[i] = decoded[i] = decode_bytes(bytes, length, &w, &h, &wide, &reason);
      }
      free(owned);
    }
    if (i == 0) {
      width = w;
      height = h;
      rgba16 = wide;
    }
    valid = pixels[i] && w == width && h == height && rgba16 == wide;
  }
  LoveTexture texture = valid ? love_texture_slices(type, width, height, (int)count,
                                                    pixels, mipmaps, linear, rgba16)
                              : (LoveTexture){0};
  for (size_t i = 0; i < count; i++) {
    stbi_image_free(decoded[i]);
  }
  free(decoded);
  free(pixels);
  if (!texture.id) {
    zx_error("Invalid or unsupported texture slices");
  }
  LoveImage *image = malloc(sizeof *image);
  if (!image) {
    love_texture_destroy(&texture);
    zx_error("out of memory");
  }
  image->texture = texture;
  love_graphics_image_count(1);
  return love_object(r, &love_image_class, image, "Image", image_methods);
}

LOVE_NATIVE(new_array_image) {
  return new_layered_image(r, args, n, LOVE_TEXTURE_ARRAY);
}

LOVE_NATIVE(new_cube_image) {
  return new_layered_image(r, args, n, LOVE_TEXTURE_CUBE);
}

LOVE_NATIVE(new_volume_image) {
  return new_layered_image(r, args, n, LOVE_TEXTURE_VOLUME);
}

/* Quad */

LOVE_NATIVE(quad_get_viewport) {
  (void)self;
  LoveQuad *q = love_check(args, n, 0, &love_quad_class, "getViewport");
  ZxValue values[] = {zx_number(q->x), zx_number(q->y), zx_number(q->width),
                      zx_number(q->height)};
  return zlua_pack(r, values, 4);
}

LOVE_NATIVE(quad_set_viewport) {
  (void)self;
  LoveQuad *q = love_check(args, n, 0, &love_quad_class, "setViewport");
  q->x = love_number(r, args, n, 1, "setViewport");
  q->y = love_number(r, args, n, 2, "setViewport");
  q->width = love_number(r, args, n, 3, "setViewport");
  q->height = love_number(r, args, n, 4, "setViewport");
  q->source_width = love_optional(r, args, n, 5, q->source_width, "setViewport");
  q->source_height = love_optional(r, args, n, 6, q->source_height, "setViewport");
  return love_nothing(r);
}

LOVE_NATIVE(quad_get_texture_dimensions) {
  (void)self;
  LoveQuad *q = love_check(args, n, 0, &love_quad_class, "getTextureDimensions");
  ZxValue values[] = {zx_number(q->source_width), zx_number(q->source_height)};
  return zlua_pack(r, values, 2);
}

static const LoveFunction quad_methods[] = {
    {"Quad", "getViewport", quad_get_viewport},
    {"Quad", "setViewport", quad_set_viewport},
    {"Quad", "getTextureDimensions", quad_get_texture_dimensions},
    {NULL, NULL, NULL}};

LOVE_NATIVE(new_quad) {
  (void)self;
  LoveQuad *q = calloc(1, sizeof *q);
  if (!q) {
    zx_error("out of memory");
  }
  q->x = love_number(r, args, n, 0, "newQuad");
  q->y = love_number(r, args, n, 1, "newQuad");
  q->width = love_number(r, args, n, 2, "newQuad");
  q->height = love_number(r, args, n, 3, "newQuad");
  const LoveTexture *texture = love_drawable_texture(love_argument(args, n, 4));
  if (texture) {
    q->source_width = texture->width;
    q->source_height = texture->height;
  } else {
    q->source_width = love_number(r, args, n, 4, "newQuad");
    q->source_height = love_number(r, args, n, 5, "newQuad");
  }
  return love_object(r, &love_quad_class, q, "Quad", quad_methods);
}

/* ImageData */

static unsigned char *pixel(ZxRuntime *r, LoveImageData *data, const ZxValue *args,
                            size_t n, const char *function) {
  int x = love_image_integer(r, args, n, 1, function),
      y = love_image_integer(r, args, n, 2, function);
  if (x < 0 || y < 0 || x >= data->width || y >= data->height) {
    zx_error("Attempt to access out-of-range pixel!");
  }
  return data->pixels +
         ((size_t)y * (size_t)data->width + (size_t)x) * love_pixel_size(data);
}

static uint16_t read_word(const unsigned char *p) {
  uint16_t value;
  memcpy(&value, p, sizeof value);
  return value;
}

static void read_pixel(const LoveImageData *data, const unsigned char *p,
                       ZxValue *values) {
  for (int i = 0; i < 4; ++i) {
    values[i] = zx_number(data->rgba16 ? read_word(p + 2 * i) / 65535.0 : p[i] / 255.0);
  }
}

LOVE_NATIVE(image_data_get_pixel) {
  (void)self;
  LoveImageData *data = love_check(args, n, 0, &love_image_data_class, "getPixel");
  unsigned char *p = pixel(r, data, args, n, "getPixel");
  ZxValue values[4];
  read_pixel(data, p, values);
  return zlua_pack(r, values, 4);
}

static unsigned char byte_of(double value) {
  return !(value > 0) ? 0 : value >= 1 ? 255 : (unsigned char)(value * 255 + 0.5);
}

static void write_pixel(ZxRuntime *r, LoveImageData *data, size_t offset,
                        const ZxValue *args, size_t n, size_t first,
                        const char *method) {
  unsigned char converted[8];
  for (size_t i = 0; i < 4; ++i) {
    double value = i == 3 ? love_optional(r, args, n, first + i, 1, method)
                          : love_number(r, args, n, first + i, method);
    if (data->rgba16) {
      uint16_t word = !(value > 0) ? 0
                      : value >= 1 ? 65535
                                   : (uint16_t)(value * 65535 + 0.5);
      memcpy(converted + 2 * i, &word, sizeof word);
    } else {
      converted[i] = byte_of(value);
    }
  }
  /* A mapPixel callback can change which allocation the image owns. */
  memcpy(writable_pixels(data) + offset, converted, love_pixel_size(data));
}

/* Validate before converting: a non-finite or out-of-range double cannot be
   converted to a C integer. Rectangle arithmetic below uses 64-bit values. */
int love_image_integer(ZxRuntime *r, const ZxValue *args, size_t n, size_t index,
                       const char *function) {
  double value = love_number(r, args, n, index, function);
  if (!isfinite(value) || value < INT_MIN || value > INT_MAX) {
    zx_error("bad coordinate or dimension given to '%s'", function);
  }
  return (int)value;
}

static int image_optional_integer(ZxRuntime *r, const ZxValue *args, size_t n,
                                  size_t index, int value, const char *function) {
  return love_is_nil(love_argument(args, n, index))
             ? value
             : love_image_integer(r, args, n, index, function);
}

LOVE_NATIVE(image_data_set_pixel) {
  (void)self;
  LoveImageData *data = love_check(args, n, 0, &love_image_data_class, "setPixel");
  size_t offset = pixel(r, data, args, n, "setPixel") - data->pixels;
  write_pixel(r, data, offset, args, n, 3, "setPixel");
  return love_nothing(r);
}

LOVE_NATIVE(image_data_get_width) {
  (void)r;
  (void)self;
  LoveImageData *data = love_check(args, n, 0, &love_image_data_class, "getWidth");
  return zx_number(data->width);
}

LOVE_NATIVE(image_data_get_height) {
  (void)r;
  (void)self;
  LoveImageData *data = love_check(args, n, 0, &love_image_data_class, "getHeight");
  return zx_number(data->height);
}

LOVE_NATIVE(image_data_get_dimensions) {
  (void)self;
  LoveImageData *data = love_check(args, n, 0, &love_image_data_class, "getDimensions");
  ZxValue values[] = {zx_number(data->width), zx_number(data->height)};
  return zlua_pack(r, values, 2);
}

LOVE_NATIVE(image_data_get_format) {
  (void)self;
  LoveImageData *data = love_check(args, n, 0, &love_image_data_class, "getFormat");
  return love_text(r, data->rgba16 ? "rgba16" : "rgba8");
}

LOVE_NATIVE(image_data_get_size) {
  (void)r;
  (void)self;
  LoveImageData *data = love_check(args, n, 0, &love_image_data_class, "getSize");
  return zx_number((double)(love_image_size(data)));
}

LOVE_NATIVE(image_data_get_string) {
  (void)self;
  LoveImageData *data = love_check(args, n, 0, &love_image_data_class, "getString");
  return zx_byte_string(r, (const char *)data->pixels, love_image_size(data));
}

LOVE_NATIVE_VALUES(image_data_clone);

LOVE_NATIVE(image_data_map_pixel) {
  (void)self;
  LoveImageData *data = love_check(args, n, 0, &love_image_data_class, "mapPixel");
  ZxValue fn = love_argument(args, n, 1);
  if (fn.type != ZX_FUNCTION) {
    zx_error("bad argument #1 to 'mapPixel' (function expected)");
  }
  int x = image_optional_integer(r, args, n, 2, 0, "mapPixel");
  int y = image_optional_integer(r, args, n, 3, 0, "mapPixel");
  int width = image_optional_integer(r, args, n, 4, data->width, "mapPixel");
  int height = image_optional_integer(r, args, n, 5, data->height, "mapPixel");
  if (x < 0 || y < 0 || width <= 0 || height <= 0 || (int64_t)x + width > data->width ||
      (int64_t)y + height > data->height) {
    zx_error("Invalid rectangle dimensions");
  }
  for (int row = y; row < y + height; row++) {
    for (int column = x; column < x + width; column++) {
      size_t offset = ((size_t)row * data->width + column) * love_pixel_size(data);
      ZxValue inputs[6] = {zx_number(column), zx_number(row)};
      read_pixel(data, data->pixels + offset, inputs + 2);
      ZxValue result = zlua_call(r, ZLUA_KEEP, fn, inputs, 6);
      ZxValue channels[4];
      for (int i = 0; i < 4; i++) {
        channels[i] = zlua_select(result, (uint32_t)i);
      }
      write_pixel(r, data, offset, channels, 4, 0, "mapPixel");
    }
  }
  return love_nothing(r);
}

/* LÖVE transfers the high byte between normalized integer formats. */
static void narrow_channels(unsigned char *dst, const unsigned char *src,
                            size_t count) {
  for (size_t i = 0; i < count; ++i) {
    dst[i] = read_word(src + 2 * i) >> 8;
  }
}

void love_image_rgba8(unsigned char *out, const LoveImageData *image) {
  size_t channels = (size_t)image->width * image->height * 4;
  if (image->rgba16) {
    narrow_channels(out, image->pixels, channels);
  } else {
    memcpy(out, image->pixels, channels);
  }
}

static void paste_region(LoveImageData *dst, LoveImageData *src, int64_t dx, int64_t dy,
                         int64_t sx, int64_t sy, int64_t width, int64_t height) {
  /* Clip corresponding source/destination coordinates without changing their
     offset. No pixels outside either image participate in the copy. */
  int64_t left = 0, top = 0, right = width, bottom = height;
  if (-dx > left) {
    left = -dx;
  }
  if (-sx > left) {
    left = -sx;
  }
  if (-dy > top) {
    top = -dy;
  }
  if (-sy > top) {
    top = -sy;
  }
  if (dst->width - dx < right) {
    right = dst->width - dx;
  }
  if (src->width - sx < right) {
    right = src->width - sx;
  }
  if (dst->height - dy < bottom) {
    bottom = dst->height - dy;
  }
  if (src->height - sy < bottom) {
    bottom = src->height - sy;
  }
  if (left >= right || top >= bottom) {
    return;
  }
  size_t dst_size = love_pixel_size(dst), src_size = love_pixel_size(src);
  if (dst_size != src_size) {
    writable_pixels(dst);
    size_t channels = (size_t)(right - left) * 4;
    for (int64_t row = top; row < bottom; ++row) {
      unsigned char *to =
          dst->pixels +
          ((size_t)(dy + row) * dst->width + (size_t)(dx + left)) * dst_size;
      const unsigned char *from =
          src->pixels +
          ((size_t)(sy + row) * src->width + (size_t)(sx + left)) * src_size;
      if (src->rgba16) {
        narrow_channels(to, from, channels);
      } else {
        for (size_t i = 0; i < channels; ++i) {
          uint16_t word = (uint16_t)from[i] << 8;
          memcpy(to + 2 * i, &word, sizeof word);
        }
      }
    }
    return;
  }
  int full_width = right - left == dst->width && dst->width == src->width;
  if (full_width && bottom - top == dst->height && dst->height == src->height &&
      !src->pinned && !dst->pinned) {
    if (dst->pixels == src->pixels) {
      return;
    }
    if (!src->owners) {
      src->owners = malloc(sizeof *src->owners);
      if (!src->owners) {
        zx_error("out of memory");
      }
      *src->owners = 1;
    }
    ++*src->owners;
    release_pixels(dst);
    dst->owners = src->owners;
    dst->pixels = src->pixels;
    return;
  }
  writable_pixels(dst);
  size_t bytes = (size_t)(right - left) * dst_size;
  /* With no row padding between clipped spans, the entire transfer is one
   * range. memmove also preserves the source of overlapping self-pastes. */
  if (full_width) {
    memmove(dst->pixels + (size_t)(dy + top) * bytes,
            src->pixels + (size_t)(sy + top) * bytes, (size_t)(bottom - top) * bytes);
    return;
  }
  /* Copy bottom-up for downward self-pastes; memmove handles horizontal overlap. */
  int reverse = src == dst && dy > sy;
  for (int64_t i = 0; i < bottom - top; i++) {
    int64_t row = reverse ? bottom - 1 - i : top + i;
    unsigned char *to =
        dst->pixels +
        ((size_t)(dy + row) * (size_t)dst->width + (size_t)(dx + left)) * dst_size;
    const unsigned char *from =
        src->pixels +
        ((size_t)(sy + row) * (size_t)src->width + (size_t)(sx + left)) * src_size;
    memmove(to, from, bytes);
  }
}

LOVE_NATIVE(image_data_paste) {
  (void)self;
  LoveImageData *dst = love_check(args, n, 0, &love_image_data_class, "paste");
  LoveImageData *src = love_check(args, n, 1, &love_image_data_class, "paste");
  int64_t dx = love_image_integer(r, args, n, 2, "paste");
  int64_t dy = love_image_integer(r, args, n, 3, "paste");
  int64_t sx = image_optional_integer(r, args, n, 4, 0, "paste");
  int64_t sy = image_optional_integer(r, args, n, 5, 0, "paste");
  int64_t width = image_optional_integer(r, args, n, 6, src->width, "paste");
  int64_t height = image_optional_integer(r, args, n, 7, src->height, "paste");
  paste_region(dst, src, dx, dy, sx, sy, width, height);
  return love_nothing(r);
}

/* A complete grid of independent, whole-source transfers has no clipped
 * or overlapping writes. Expand each source row once, then replicate whole
 * bands. Validate the complete grid before touching the destination. */
static int paste_grid(LoveImageData *dst, const LoveImageData *src,
                      const ZxNumberBatch *batch) {
  if (src->rgba16 != dst->rgba16 || src == dst || batch->count < 2 ||
      dst->width % src->width || dst->height % src->height) {
    return 0;
  }
  uint32_t columns = dst->width / src->width;
  uint32_t rows = dst->height / src->height;
  if ((uint64_t)columns * rows != batch->count) {
    return 0;
  }
  for (uint32_t i = 0; i < batch->count; ++i) {
    int tile[] = {(int)(i % columns) * src->width,
                  (int)(i / columns) * src->height,
                  0,
                  0,
                  src->width,
                  src->height};
    for (unsigned j = 0; j < batch->argc; ++j) {
      if (zx_series_at(batch->args[j], i) != tile[j]) {
        return 0;
      }
    }
  }
  size_t stride = (size_t)dst->width * love_pixel_size(dst),
         width = (size_t)src->width * love_pixel_size(src);
  unsigned char *pixels = writable_pixels(dst);
  for (int y = 0; y < src->height; ++y) {
    unsigned char *row = pixels + y * stride;
    memcpy(row, src->pixels + y * width, width);
    for (size_t used = width; used < stride;) {
      size_t n = used < stride - used ? used : stride - used;
      memcpy(row + used, row, n);
      used += n;
    }
  }
  size_t size = stride * dst->height;
  for (size_t used = stride * src->height; used < size;) {
    size_t n = used < size - used ? used : size - used;
    memcpy(pixels + used, pixels, n);
    used += n;
  }
  return 1;
}

int love_paste_images(ZxNative method, ZxValue source, const ZxNumberBatch *batch) {
  if (method != image_data_paste || batch->argc < 2 || batch->argc > 6 ||
      batch->count > 65536) {
    return 0;
  }
  LoveImageData *dst = zx_userdata_data(batch->receiver, &love_image_data_class);
  LoveImageData *src = zx_userdata_data(source, &love_image_data_class);
  if (!dst || !src) {
    return 0;
  }
  if (paste_grid(dst, src, batch)) {
    return 1;
  }
  /* Check every integer conversion before mutating either image. In-place
   * copies must observe the preceding paste, so keep the original order. */
  for (uint32_t i = 0; i < batch->count; i++) {
    for (unsigned j = 0; j < batch->argc; j++) {
      double value = zx_series_at(batch->args[j], i);
      if (!(value >= INT_MIN && value <= INT_MAX)) {
        return 0;
      }
    }
  }
  int args[6] = {0, 0, 0, 0, src->width, src->height};
  for (uint32_t i = 0; i < batch->count; i++) {
    for (unsigned j = 0; j < batch->argc; j++) {
      args[j] = (int)zx_series_at(batch->args[j], i);
    }
    paste_region(dst, src, args[0], args[1], args[2], args[3], args[4], args[5]);
  }
  return 1;
}

static const LoveFunction image_data_methods[] = {
    {"ImageData", "getPixel", image_data_get_pixel},
    {"ImageData", "setPixel", image_data_set_pixel},
    {"ImageData", "getWidth", image_data_get_width},
    {"ImageData", "getHeight", image_data_get_height},
    {"ImageData", "getDimensions", image_data_get_dimensions},
    {"ImageData", "getFormat", image_data_get_format},
    {"ImageData", "getSize", image_data_get_size},
    {"ImageData", "getString", image_data_get_string},
    {"ImageData", "clone", image_data_clone},
    {"ImageData", "mapPixel", image_data_map_pixel},
    {"ImageData", "paste", image_data_paste},
    {NULL, NULL, NULL}};

static ZxValue image_data_format(ZxRuntime *r, int width, int height,
                                 unsigned char *pixels, int rgba16);

LOVE_NATIVE(image_data_clone) {
  (void)self;
  LoveImageData *data = love_check(args, n, 0, &love_image_data_class, "clone");
  size_t bytes = love_image_size(data);
  unsigned char *copy = malloc(bytes);
  if (!copy) {
    zx_error("out of memory");
  }
  memcpy(copy, data->pixels, bytes);
  return image_data_format(r, data->width, data->height, copy, data->rgba16);
}

LOVE_NATIVE(new_image_data) {
  (void)self;
  int width, height, rgba16 = 0;
  unsigned char *pixels;
  if (love_argument(args, n, 0).type == ZX_NUMBER) {
    width = love_image_integer(r, args, n, 0, "newImageData");
    height = love_image_integer(r, args, n, 1, "newImageData");
    if (!love_is_nil(love_argument(args, n, 2))) {
      char *format = love_string(r, args, n, 2, NULL, "newImageData");
      rgba16 = !strcmp(format, "rgba16");
      int supported = rgba16 || !strcmp(format, "rgba8");
      free(format);
      if (!supported) {
        zx_error("Unsupported ImageData pixel format");
      }
    }
    size_t pixel_size = rgba16 ? 8 : 4;
    if (width <= 0 || height <= 0 ||
        (size_t)width > SIZE_MAX / pixel_size / (size_t)height) {
      zx_error("Invalid image dimensions");
    }
    size_t bytes = (size_t)width * (size_t)height * pixel_size;
    if (!love_is_nil(love_argument(args, n, 3))) {
      size_t length;
      char *raw = love_string(r, args, n, 3, &length, "newImageData");
      if (length != bytes) {
        free(raw);
        zx_error("ImageData string size does not match its dimensions");
      }
      pixels = (unsigned char *)raw;
    } else {
      pixels = calloc(bytes, 1);
    }
  } else {
    size_t length;
    const unsigned char *bytes =
        love_file_data_bytes(love_argument(args, n, 0), &length);
    if (bytes) {
      const char *reason;
      pixels = decode_bytes(bytes, length, &width, &height, &rgba16, &reason);
      if (!pixels) {
        zx_error("Could not decode FileData to ImageData: %s", reason);
      }
    } else {
      pixels = decode(r, love_string(r, args, n, 0, NULL, "newImageData"), &width,
                      &height, &rgba16);
    }
  }
  return image_data_format(r, width, height, pixels, rgba16);
}

ZxValue love_image_data(ZxRuntime *r, int width, int height, unsigned char *pixels) {
  return image_data_format(r, width, height, pixels, 0);
}

static ZxValue image_data_format(ZxRuntime *r, int width, int height,
                                 unsigned char *pixels, int rgba16) {
  LoveImageData *data = pixels ? calloc(1, sizeof *data) : NULL;
  if (!data) {
    free(pixels);
    zx_error("out of memory");
  }
  data->width = width;
  data->height = height;
  data->pixels = pixels;
  data->rgba16 = rgba16;
  /* The collector sees the userdata header but owns the pixel allocation
     through its finalizer. Charge the bytes at the next safe point. */
  size_t bytes = love_image_size(data);
  r->allocation_bytes =
      bytes > SIZE_MAX - r->allocation_bytes ? SIZE_MAX : r->allocation_bytes + bytes;
  return love_object(r, &love_image_data_class, data, "ImageData", image_data_methods);
}

const LoveFunction love_image_functions[] = {
    {"graphics", "newImage", new_image},
    {"graphics", "newQuad", new_quad},
    {"graphics", "newArrayImage", new_array_image},
    {"graphics", "newCubeImage", new_cube_image},
    {"graphics", "newVolumeImage", new_volume_image},
    {"image", "newImageData", new_image_data},
    {NULL, NULL, NULL}};

/* Rows of distinct pixels have no loop-carried dependencies. If requested,
 * read the quantized channels back in the same order as the scalar API. */
static int set_pixel_row(const ZxNumberBatch *batch) {
  LoveImageData *image = zx_userdata_data(batch->receiver, &love_image_data_class);
  const ZxSeries *args = batch->args;
  if (!image || image->rgba16 || batch->argc < 5 || batch->argc > 6 ||
      (batch->reader &&
       (batch->reader != image_data_get_pixel || batch->reader_argc != 2)) ||
      args[0].operation != ZX_SERIES_LINEAR || args[0].step != 1 || args[0].modulus ||
      args[1].operation != ZX_SERIES_CONSTANT || args[1].operand < 0 ||
      args[1].operand >= image->height || args[1].operand != floor(args[1].operand)) {
    return 0;
  }
  uint32_t x = args[0].start + batch->offset;
  if ((uint64_t)x + batch->count > (unsigned)image->width) {
    return 0;
  }
  unsigned char *pixels =
      writable_pixels(image) + 4 * ((size_t)args[1].operand * image->width + x);
  for (unsigned c = 0; c < 4; c++) {
    unsigned period = zx_series_period(args[2 + c]);
    unsigned span = period && period < batch->count ? period : batch->count;
    unsigned i = 0;
    for (; i < span; i++) {
      pixels[4 * i + c] = 2 + c < batch->argc
                              ? byte_of(zx_series_at(args[2 + c], batch->offset + i))
                              : 255;
    }
    for (; i < batch->count; i++) {
      pixels[4 * i + c] = pixels[4 * (i - span) + c];
    }
  }
  for (unsigned c = 0; c < batch->width; c++) {
    for (unsigned i = 0; i < batch->count; i++) {
      batch->results[i][c] = pixels[4 * i + c] / 255.0;
    }
  }
  return 1;
}

void love_register_image_batches(ZxRuntime *r) {
  zx_register_batch_method(r, image_data_set_pixel, set_pixel_row, 1);
}

/* Only pure component expressions reach this entry. Validate and compute all
 * four tables before the first store, then read every input before overwriting
 * any of them (channel permutations and repeated inputs are legal). */
int love_map_channels(ZxNative method, ZxValue receiver, const ZxValue *args) {
  LoveImageData *image = zx_userdata_data(receiver, &love_image_data_class);
  if (!image || image->rgba16 || method != image_data_map_pixel) {
    return 0;
  }
  unsigned char table[4][256];
  unsigned source[4];
  for (unsigned c = 0; c < 4; c++) {
    const ZxValue *p = args + 3 * c;
    if (p[0].type != ZX_NUMBER || !(p[0].number >= 2 && p[0].number <= 5) ||
        floor(p[0].number) != p[0].number || p[1].type != ZX_NUMBER ||
        !(p[1].number >= ZX_SERIES_LINEAR && p[1].number <= ZX_SERIES_DIVIDE) ||
        floor(p[1].number) != p[1].number || p[2].type != ZX_NUMBER ||
        !isfinite(p[2].number)) {
      return 0;
    }
    source[c] = (unsigned)p[0].number - 2;
    double k = p[2].number;
    for (unsigned i = 0; i < 256; i++) {
      double v = i / 255.0;
      switch ((unsigned)p[1].number) {
      case ZX_SERIES_LINEAR:
        break;
      case ZX_SERIES_ADD:
        v += k;
        break;
      case ZX_SERIES_SUBTRACT:
        v -= k;
        break;
      case ZX_SERIES_REVERSE:
        v = k - v;
        break;
      case ZX_SERIES_MULTIPLY:
        v *= k;
        break;
      case ZX_SERIES_DIVIDE:
        if (k == 0) {
          return 0;
        }
        v /= k;
        break;
      default:
        return 0;
      }
      table[c][i] = byte_of(v);
    }
  }
  size_t count = (size_t)image->width * image->height;
  unsigned char *p = writable_pixels(image);
  for (size_t i = 0; i < count; i++, p += 4) {
    unsigned char mapped[] = {table[0][p[source[0]]], table[1][p[source[1]]],
                              table[2][p[source[2]]], table[3][p[source[3]]]};
    memcpy(p, mapped, 4);
  }
  return 1;
}
