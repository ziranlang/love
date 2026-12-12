#ifndef ZIRAN_RASTER_H
#define ZIRAN_RASTER_H
/* Standalone TrueType glyph extraction. The caller owns the returned LA8 buffer
 * and may release it with free(), independently of the original font. */
#include "vendor/stb_truetype.h"
#include <math.h>
#include <stdint.h>
#include <stdlib.h>

typedef struct {
  int code, advance, x, y, width, height;
  size_t length;
  unsigned char pixels[];
} ZrGlyph;

static inline ZrGlyph *zr_glyph(const stbtt_fontinfo *face, float scale, int code) {
  int index = stbtt_FindGlyphIndex(face, code), advance, x0, x1, y0, y1;
  stbtt_GetGlyphHMetrics(face, index, &advance, NULL);
  stbtt_GetGlyphBitmapBox(face, index, scale, scale, &x0, &y0, &x1, &y1);
  int width = x1 - x0, height = y1 - y0;
  if (width < 0 || height < 0 ||
      (height && (size_t)width > (SIZE_MAX - sizeof(ZrGlyph)) / 2 / (size_t)height)) {
    return NULL;
  }
  size_t count = (size_t)width * height;
  ZrGlyph *g = malloc(sizeof(*g) + 2 * count);
  if (!g) {
    return NULL;
  }
  *g =
      (ZrGlyph){code, (int)lroundf(advance * scale), x0, -y0, width, height, 2 * count};
  if (count) {
    stbtt_MakeGlyphBitmap(face, g->pixels, width, height, width, scale, scale, index);
    /* Expand in place from the end so no second bitmap allocation is needed. */
    for (size_t i = count; i--;) {
      g->pixels[2 * i + 1] = g->pixels[i];
      g->pixels[2 * i] = 255;
    }
  }
  return g;
}

static inline size_t zr_utf8(uint32_t c, char out[4]) {
  if (c < 128) {
    out[0] = (char)c;
    return 1;
  }
  size_t n = c < 2048 ? 2 : c < 65536 ? 3 : 4;
  for (size_t i = n - 1; i; i--) {
    out[i] = (char)(128 | (c & 63));
    c >>= 6;
  }
  out[0] = (char)((n == 2 ? 192 : n == 3 ? 224 : 240) | c);
  return n;
}
#endif
