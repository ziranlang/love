#include "love.h"

#include <limits.h>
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

typedef struct {
  int width, height;
  unsigned char *pixels;
} LoveImageData;

static void image_finalize(void *data) {
  LoveImage *image = data;
  love_texture_destroy(&image->texture);
  free(image);
}

static void image_data_finalize(void *data) {
  LoveImageData *image = data;
  free(image->pixels);
  free(image);
}

static void quad_finalize(void *data) {
  free(data);
}

const ZxClass love_image_class = {.name = "Image", .finalize = image_finalize};
const ZxClass love_image_data_class = {.name = "ImageData",
                                       .finalize = image_data_finalize};
const ZxClass love_quad_class = {.name = "Quad", .finalize = quad_finalize};

const LoveTexture *love_drawable_texture(ZxValue value) {
  LoveImage *image = zx_userdata_data(value, &love_image_class);
  if (image) {
    return &image->texture;
  }
  return love_canvas_texture(value);
}

#ifdef __EMSCRIPTEN__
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
                                   int *width, int *height, const char **reason) {
#if defined(LOVE_WEBP) || defined(__EMSCRIPTEN__)
  if (length >= 12 && !memcmp(bytes, "RIFF", 4) && !memcmp(bytes + 8, "WEBP", 4)) {
    *reason = "invalid WebP image";
    return decode_webp(bytes, length, width, height);
  }
#endif
  if (length > INT_MAX) {
    *reason = "image data is too large";
    return NULL;
  }
  unsigned char *pixels =
      stbi_load_from_memory(bytes, (int)length, width, height, NULL, 4);
  *reason = stbi_failure_reason();
  return pixels;
}

unsigned char *love_image_decode(const unsigned char *bytes, size_t length, int *width,
                                 int *height) {
  const char *reason;
  return decode_bytes(bytes, length, width, height, &reason);
}

/* Decodes the file PATH names and frees PATH, also when it fails. */
static unsigned char *decode(ZxRuntime *r, char *path, int *width, int *height) {
  char shown[256];
  snprintf(shown, sizeof shown, "%s", path);
  size_t length;
  unsigned char *bytes = love_read_for(r, path, &length);
  free(path);
  if (!bytes) {
    zx_error("Could not open file %s. Does not exist.", shown);
  }
  const char *reason;
  unsigned char *pixels = decode_bytes(bytes, length, width, height, &reason);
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

LOVE_NATIVE(image_get_width) {
  (void)r;
  (void)self;
  LoveImage *image = love_check(args, n, 0, &love_image_class, "getWidth");
  return zx_number(image->texture.width);
}

LOVE_NATIVE(image_get_height) {
  (void)r;
  (void)self;
  LoveImage *image = love_check(args, n, 0, &love_image_class, "getHeight");
  return zx_number(image->texture.height);
}

LOVE_NATIVE(image_get_dimensions) {
  (void)self;
  LoveImage *image = love_check(args, n, 0, &love_image_class, "getDimensions");
  ZxValue values[] = {zx_number(image->texture.width),
                      zx_number(image->texture.height)};
  return zx_lua_pack(r, values, 2);
}

LOVE_NATIVE(image_set_filter) {
  (void)self;
  LoveImage *image = love_check(args, n, 0, &love_image_class, "setFilter");
  char *filter = love_string(r, args, n, 1, NULL, "setFilter");
  love_texture_filter(&image->texture, !strcmp(filter, "nearest"));
  free(filter);
  return love_nothing(r);
}

LOVE_NATIVE(image_get_filter) {
  (void)self;
  LoveImage *image = love_check(args, n, 0, &love_image_class, "getFilter");
  ZxValue name = love_text(r, image->texture.nearest ? "nearest" : "linear");
  ZxValue values[] = {name, name};
  return zx_lua_pack(r, values, 2);
}

LOVE_NATIVE(image_set_wrap) {
  (void)self;
  love_check(args, n, 0, &love_image_class, "setWrap");
  return love_nothing(r);
}

LOVE_NATIVE(object_type) {
  (void)self;
  ZxValue value = love_argument(args, n, 0);
  return love_text(r, value.type == ZX_USERDATA ? zx_type_name(value) : "Object");
}

LOVE_NATIVE(object_type_of) {
  (void)self;
  ZxValue value = love_argument(args, n, 0);
  size_t length;
  char *name = love_string(r, args, n, 1, &length, "typeOf");
  const char *own = value.type == ZX_USERDATA ? zx_type_name(value) : "";
  int match =
      !strcmp(name, own) || !strcmp(name, "Object") ||
      (!strcmp(name, "Drawable") &&
       (!strcmp(own, "Image") || !strcmp(own, "Canvas"))) ||
      (!strcmp(name, "Texture") && (!strcmp(own, "Image") || !strcmp(own, "Canvas")));
  free(name);
  return zx_boolean(match);
}

LOVE_NATIVE(object_release) {
  (void)self;
  (void)args;
  (void)n;
  return zx_boolean(1);
}

static const LoveFunction image_methods[] = {
    {"Image", "getWidth", image_get_width},
    {"Image", "getHeight", image_get_height},
    {"Image", "getDimensions", image_get_dimensions},
    {"Image", "setFilter", image_set_filter},
    {"Image", "getFilter", image_get_filter},
    {"Image", "setWrap", image_set_wrap},
    {"Image", "type", object_type},
    {"Image", "typeOf", object_type_of},
    {"Image", "release", object_release},
    {NULL, NULL, NULL}};

LOVE_NATIVE(new_image) {
  (void)self;
  love_boot(r);
  ZxValue source = love_argument(args, n, 0);
  LoveImageData *data = zx_userdata_data(source, &love_image_data_class);
  const ZxResource *resource = image_resource(r, source);
  int width, height;
  unsigned char *pixels = NULL;
  if (data) {
    width = data->width;
    height = data->height;
  } else if (resource) {
    const char *reason;
    pixels = decode_bytes(resource->bytes, resource->length, &width, &height, &reason);
    if (!pixels) {
      zx_error("Could not decode image resource: %s", reason);
    }
  } else {
    pixels = decode(r, love_string(r, args, n, 0, NULL, "newImage"), &width, &height);
  }
  LoveImage *image = calloc(1, sizeof *image);
  if (!image) {
    stbi_image_free(pixels);
    zx_error("out of memory");
  }
  image->texture = love_texture_create(width, height, data ? data->pixels : pixels,
                                       love_default_nearest());
  stbi_image_free(pixels);
  return love_object(r, &love_image_class, image, "Image", image_methods);
}

/* Quad */

LOVE_NATIVE(quad_get_viewport) {
  (void)self;
  LoveQuad *q = love_check(args, n, 0, &love_quad_class, "getViewport");
  ZxValue values[] = {zx_number(q->x), zx_number(q->y), zx_number(q->width),
                      zx_number(q->height)};
  return zx_lua_pack(r, values, 4);
}

LOVE_NATIVE(quad_set_viewport) {
  (void)self;
  LoveQuad *q = love_check(args, n, 0, &love_quad_class, "setViewport");
  q->x = love_number(args, n, 1, "setViewport");
  q->y = love_number(args, n, 2, "setViewport");
  q->width = love_number(args, n, 3, "setViewport");
  q->height = love_number(args, n, 4, "setViewport");
  q->source_width = love_optional(args, n, 5, q->source_width, "setViewport");
  q->source_height = love_optional(args, n, 6, q->source_height, "setViewport");
  return love_nothing(r);
}

LOVE_NATIVE(quad_get_texture_dimensions) {
  (void)self;
  LoveQuad *q = love_check(args, n, 0, &love_quad_class, "getTextureDimensions");
  ZxValue values[] = {zx_number(q->source_width), zx_number(q->source_height)};
  return zx_lua_pack(r, values, 2);
}

static const LoveFunction quad_methods[] = {
    {"Quad", "getViewport", quad_get_viewport},
    {"Quad", "setViewport", quad_set_viewport},
    {"Quad", "getTextureDimensions", quad_get_texture_dimensions},
    {"Quad", "type", object_type},
    {"Quad", "typeOf", object_type_of},
    {"Quad", "release", object_release},
    {NULL, NULL, NULL}};

LOVE_NATIVE(new_quad) {
  (void)self;
  LoveQuad *q = calloc(1, sizeof *q);
  if (!q) {
    zx_error("out of memory");
  }
  q->x = love_number(args, n, 0, "newQuad");
  q->y = love_number(args, n, 1, "newQuad");
  q->width = love_number(args, n, 2, "newQuad");
  q->height = love_number(args, n, 3, "newQuad");
  const LoveTexture *texture = love_drawable_texture(love_argument(args, n, 4));
  if (texture) {
    q->source_width = texture->width;
    q->source_height = texture->height;
  } else {
    q->source_width = love_number(args, n, 4, "newQuad");
    q->source_height = love_number(args, n, 5, "newQuad");
  }
  return love_object(r, &love_quad_class, q, "Quad", quad_methods);
}

/* ImageData */

static unsigned char *pixel(LoveImageData *data, const ZxValue *args, size_t n,
                            const char *function) {
  int x = (int)love_number(args, n, 1, function),
      y = (int)love_number(args, n, 2, function);
  if (x < 0 || y < 0 || x >= data->width || y >= data->height) {
    zx_error("Attempt to access out-of-range pixel!");
  }
  return data->pixels + ((size_t)y * (size_t)data->width + (size_t)x) * 4;
}

LOVE_NATIVE(image_data_get_pixel) {
  (void)self;
  LoveImageData *data = love_check(args, n, 0, &love_image_data_class, "getPixel");
  unsigned char *p = pixel(data, args, n, "getPixel");
  ZxValue values[] = {zx_number(p[0] / 255.0), zx_number(p[1] / 255.0),
                      zx_number(p[2] / 255.0), zx_number(p[3] / 255.0)};
  return zx_lua_pack(r, values, 4);
}

static unsigned char byte_of(double value) {
  return value <= 0 ? 0 : value >= 1 ? 255 : (unsigned char)(value * 255 + 0.5);
}

LOVE_NATIVE(image_data_set_pixel) {
  (void)self;
  LoveImageData *data = love_check(args, n, 0, &love_image_data_class, "setPixel");
  unsigned char *p = pixel(data, args, n, "setPixel");
  p[0] = byte_of(love_number(args, n, 3, "setPixel"));
  p[1] = byte_of(love_number(args, n, 4, "setPixel"));
  p[2] = byte_of(love_number(args, n, 5, "setPixel"));
  p[3] = byte_of(love_optional(args, n, 6, 1, "setPixel"));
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
  return zx_lua_pack(r, values, 2);
}

static const LoveFunction image_data_methods[] = {
    {"ImageData", "getPixel", image_data_get_pixel},
    {"ImageData", "setPixel", image_data_set_pixel},
    {"ImageData", "getWidth", image_data_get_width},
    {"ImageData", "getHeight", image_data_get_height},
    {"ImageData", "getDimensions", image_data_get_dimensions},
    {"ImageData", "type", object_type},
    {"ImageData", "typeOf", object_type_of},
    {"ImageData", "release", object_release},
    {NULL, NULL, NULL}};

LOVE_NATIVE(new_image_data) {
  (void)self;
  int width, height;
  unsigned char *pixels;
  if (love_argument(args, n, 0).type == ZX_NUMBER) {
    width = (int)love_number(args, n, 0, "newImageData");
    height = (int)love_number(args, n, 1, "newImageData");
    pixels = calloc((size_t)width * (size_t)height, 4);
  } else {
    unsigned char *decoded =
        decode(r, love_string(r, args, n, 0, NULL, "newImageData"), &width, &height);
    pixels = malloc((size_t)width * (size_t)height * 4);
    if (pixels) {
      memcpy(pixels, decoded, (size_t)width * (size_t)height * 4);
    }
    stbi_image_free(decoded);
  }
  LoveImageData *data = pixels ? calloc(1, sizeof *data) : NULL;
  if (!data) {
    free(pixels);
    zx_error("out of memory");
  }
  data->width = width;
  data->height = height;
  data->pixels = pixels;
  return love_object(r, &love_image_data_class, data, "ImageData", image_data_methods);
}

const LoveFunction love_image_functions[] = {{"graphics", "newImage", new_image},
                                             {"graphics", "newQuad", new_quad},
                                             {"image", "newImageData", new_image_data},
                                             {NULL, NULL, NULL}};
