#include "love.h"

#ifndef __ANDROID__
#include <fontconfig/fontconfig.h>
#endif
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define STB_TRUETYPE_IMPLEMENTATION
#include "vendor/stb_truetype.h"

enum { PAGE_SIZE = 1024, GLYPH_PADDING = 1 };

typedef struct {
  uint32_t codepoint;
  int used, page, x, y, width, height, left, top;
  float advance;
  unsigned index;
} Glyph;

struct LoveFont {
  stbtt_fontinfo face;
  float scale;
  unsigned char *file;
  int size, ascent, descent, height, nearest;
  float line_height;
  LoveTexture *pages;
  int page_count, pen_x, pen_y, row_height;
  Glyph *glyphs;
  size_t glyph_capacity, glyph_count;
};

static void font_finalize(void *data) {
  LoveFont *font = data;
  for (int i = 0; i < font->page_count; i++) {
    love_texture_destroy(&font->pages[i]);
  }
  free(font->pages);
  free(font->glyphs);
  free(font->file);
  free(font);
}

const ZxClass love_font_class = {.name = "Font", .finalize = font_finalize};

#ifdef __ANDROID__
static char *default_font_path(void) {
  static const char *const candidates[] = {"/system/fonts/Roboto-Regular.ttf",
                                           "/system/fonts/DroidSans.ttf", NULL};
  for (int i = 0; candidates[i]; i++) {
    FILE *file = fopen(candidates[i], "rb");
    if (file) {
      fclose(file);
      return strdup(candidates[i]);
    }
  }
  zx_error("love: no default sans-serif font is installed");
}
#else
static char *default_font_path(void) {
  if (!FcInit()) {
    zx_error("love: fontconfig is unavailable");
  }
  FcPattern *pattern = FcNameParse((const FcChar8 *)"sans-serif");
  FcConfigSubstitute(NULL, pattern, FcMatchPattern);
  FcDefaultSubstitute(pattern);
  FcResult result;
  FcPattern *match = FcFontMatch(NULL, pattern, &result);
  char *path = NULL;
  FcChar8 *file;
  if (match && FcPatternGetString(match, FC_FILE, 0, &file) == FcResultMatch) {
    path = strdup((const char *)file);
  }
  if (match) {
    FcPatternDestroy(match);
  }
  FcPatternDestroy(pattern);
  if (!path) {
    zx_error("love: no default sans-serif font is installed");
  }
  return path;
}
#endif

static unsigned char *read_system_file(const char *path, size_t *length) {
  FILE *file = fopen(path, "rb");
  if (!file) {
    return NULL;
  }
  fseek(file, 0, SEEK_END);
  long size = ftell(file);
  fseek(file, 0, SEEK_SET);
  unsigned char *bytes = malloc(size > 0 ? (size_t)size : 1);
  if (bytes && fread(bytes, 1, (size_t)size, file) != (size_t)size) {
    free(bytes);
    bytes = NULL;
  }
  fclose(file);
  *length = (size_t)size;
  return bytes;
}

/* Sizes are em sizes in pixels, as with FreeType's FT_Set_Pixel_Sizes. */
static LoveFont *font_create(unsigned char *file, size_t length, int size) {
  LoveFont *font = calloc(1, sizeof *font);
  if (!font) {
    zx_error("out of memory");
  }
  font->file = file;
  int offset = stbtt_GetFontOffsetForIndex(file, 0);
  if (length < 12 || offset < 0 || !stbtt_InitFont(&font->face, file, offset)) {
    zx_error("love: TrueType font could not be loaded");
  }
  font->scale = stbtt_ScaleForMappingEmToPixels(&font->face, (float)size);
  int ascent, descent, gap;
  stbtt_GetFontVMetrics(&font->face, &ascent, &descent, &gap);
  font->size = size;
  font->ascent = (int)floor(ascent * font->scale + 0.5);
  font->descent = (int)floor(descent * font->scale + 0.5);
  font->height = (int)floor((ascent - descent + gap) * font->scale + 0.5);
  font->line_height = 1;
  font->nearest = love_default_nearest();
  return font;
}

static Glyph *glyph_slot(LoveFont *font, uint32_t codepoint) {
  if (!font->glyph_capacity) {
    font->glyph_capacity = 256;
    font->glyphs = calloc(font->glyph_capacity, sizeof *font->glyphs);
  }
  size_t mask = font->glyph_capacity - 1, i = (codepoint * 2654435761u) & mask;
  while (font->glyphs[i].used && font->glyphs[i].codepoint != codepoint) {
    i = (i + 1) & mask;
  }
  return &font->glyphs[i];
}

static void grow_glyphs(LoveFont *font) {
  Glyph *old = font->glyphs;
  size_t capacity = font->glyph_capacity;
  font->glyph_capacity *= 2;
  font->glyphs = calloc(font->glyph_capacity, sizeof *font->glyphs);
  if (!font->glyphs) {
    zx_error("out of memory");
  }
  for (size_t i = 0; i < capacity; i++) {
    if (old[i].used) {
      *glyph_slot(font, old[i].codepoint) = old[i];
    }
  }
  free(old);
}

static void new_page(LoveFont *font) {
  font->pages =
      realloc(font->pages, (size_t)(font->page_count + 1) * sizeof *font->pages);
  unsigned char *clear = calloc(PAGE_SIZE * PAGE_SIZE, 4);
  if (!font->pages || !clear) {
    zx_error("out of memory");
  }
  font->pages[font->page_count++] =
      love_texture_create(PAGE_SIZE, PAGE_SIZE, clear, font->nearest);
  free(clear);
  font->pen_x = font->pen_y = GLYPH_PADDING;
  font->row_height = 0;
}

static Glyph *glyph(LoveFont *font, uint32_t codepoint) {
  Glyph *slot = glyph_slot(font, codepoint);
  if (slot->used) {
    return slot;
  }
  if ((font->glyph_count + 1) * 2 > font->glyph_capacity) {
    grow_glyphs(font);
    slot = glyph_slot(font, codepoint);
  }
  Glyph g = {.codepoint = codepoint, .used = 1};
  g.index = (unsigned)stbtt_FindGlyphIndex(&font->face, (int)codepoint);
  {
    int advance, bearing, x0, y0, x1, y1;
    stbtt_GetGlyphHMetrics(&font->face, (int)g.index, &advance, &bearing);
    stbtt_GetGlyphBitmapBox(&font->face, (int)g.index, font->scale, font->scale, &x0,
                            &y0, &x1, &y1);
    g.advance = (float)advance * font->scale;
    g.left = x0;
    g.top = -y0;
    g.width = x1 - x0;
    g.height = y1 - y0;
    unsigned char *coverage = NULL;
    if (g.width > 0 && g.height > 0) {
      coverage = malloc((size_t)g.width * (size_t)g.height);
      if (!coverage) {
        zx_error("out of memory");
      }
      stbtt_MakeGlyphBitmap(&font->face, coverage, g.width, g.height, g.width,
                            font->scale, font->scale, (int)g.index);
    }
    if (g.width > 0 && g.height > 0) {
      if (!font->page_count || font->pen_x + g.width + GLYPH_PADDING > PAGE_SIZE) {
        if (font->page_count) {
          font->pen_x = GLYPH_PADDING;
          font->pen_y += font->row_height + GLYPH_PADDING;
          font->row_height = 0;
        }
      }
      if (!font->page_count || font->pen_y + g.height + GLYPH_PADDING > PAGE_SIZE) {
        new_page(font);
      }
      unsigned char *rgba = malloc((size_t)g.width * (size_t)g.height * 4);
      if (!rgba) {
        zx_error("out of memory");
      }
      for (int y = 0; y < g.height; y++) {
        for (int x = 0; x < g.width; x++) {
          unsigned char *p = rgba + ((size_t)y * (size_t)g.width + (size_t)x) * 4;
          p[0] = p[1] = p[2] = 255;
          p[3] = coverage[(size_t)y * (size_t)g.width + (size_t)x];
        }
      }
      g.page = font->page_count - 1;
      g.x = font->pen_x;
      g.y = font->pen_y;
      love_texture_update(&font->pages[g.page], g.x, g.y, g.width, g.height, rgba);
      free(rgba);
      free(coverage);
      font->pen_x += g.width + GLYPH_PADDING;
      if (g.height > font->row_height) {
        font->row_height = g.height;
      }
    }
  }
  *slot = g;
  font->glyph_count++;
  return slot;
}

static uint32_t next_codepoint(const char *text, size_t length, size_t *at) {
  unsigned char c = (unsigned char)text[*at];
  uint32_t code;
  int extra;
  if (c < 0x80) {
    code = c;
    extra = 0;
  } else if ((c & 0xe0) == 0xc0) {
    code = c & 0x1f;
    extra = 1;
  } else if ((c & 0xf0) == 0xe0) {
    code = c & 0x0f;
    extra = 2;
  } else if ((c & 0xf8) == 0xf0) {
    code = c & 0x07;
    extra = 3;
  } else {
    (*at)++;
    return 0xfffd;
  }
  (*at)++;
  for (int i = 0; i < extra; i++) {
    if (*at >= length || (text[*at] & 0xc0) != 0x80) {
      return 0xfffd;
    }
    code = (code << 6) | ((unsigned char)text[*at] & 0x3f);
    (*at)++;
  }
  return code;
}

static float kerning(LoveFont *font, unsigned previous, unsigned index) {
  if (!previous) {
    return 0;
  }
  return (float)stbtt_GetGlyphKernAdvance(&font->face, (int)previous, (int)index) *
         font->scale;
}

static float line_width(LoveFont *font, const char *text, size_t length) {
  float width = 0;
  unsigned previous = 0;
  for (size_t at = 0; at < length;) {
    Glyph *g = glyph(font, next_codepoint(text, length, &at));
    width += kerning(font, previous, g->index) + g->advance;
    previous = g->index;
  }
  return width;
}

static float advance_y(LoveFont *font) {
  return floorf((float)font->height * font->line_height + 0.5f);
}

static void draw_line(LoveFont *font, const char *text, size_t length, float x, float y,
                      LoveMatrix m, LoveColor color) {
  unsigned previous = 0;
  float pen = x;
  for (size_t at = 0; at < length;) {
    Glyph *g = glyph(font, next_codepoint(text, length, &at));
    pen += kerning(font, previous, g->index);
    previous = g->index;
    if (g->width > 0 && g->height > 0) {
      float gx = floorf(pen + 0.5f) + (float)g->left;
      float gy = y + (float)(font->ascent - g->top);
      float corners[] = {gx,
                         gy,
                         gx + (float)g->width,
                         gy,
                         gx + (float)g->width,
                         gy + (float)g->height,
                         gx,
                         gy + (float)g->height};
      float position[8];
      for (int i = 0; i < 4; i++) {
        love_graphics_point(m, corners[i * 2], corners[i * 2 + 1], position + i * 2);
      }
      float u0 = (float)g->x / PAGE_SIZE, v0 = (float)g->y / PAGE_SIZE;
      float u1 = (float)(g->x + g->width) / PAGE_SIZE;
      float v1 = (float)(g->y + g->height) / PAGE_SIZE;
      float uv[] = {u0, v0, u1, v0, u1, v1, u0, v1};
      love_graphics_quad(&font->pages[g->page], position, uv, color);
    }
    pen += g->advance;
  }
}

void love_font_print(LoveFont *font, const char *text, size_t length, LoveMatrix m,
                     LoveColor color) {
  float y = 0;
  size_t start = 0;
  for (size_t i = 0; i <= length; i++) {
    if (i == length || text[i] == '\n') {
      draw_line(font, text + start, i - start, 0, y, m, color);
      y += advance_y(font);
      start = i + 1;
    }
  }
}

typedef struct {
  size_t start, length;
  float width;
} Line;

typedef struct {
  Line *items;
  size_t count, capacity;
} Lines;

static void add_line(Lines *lines, size_t start, size_t length, float width) {
  if (lines->count == lines->capacity) {
    lines->capacity = lines->capacity ? lines->capacity * 2 : 8;
    lines->items = realloc(lines->items, lines->capacity * sizeof *lines->items);
    if (!lines->items) {
      zx_error("out of memory");
    }
  }
  lines->items[lines->count++] = (Line){start, length, width};
}

static int ideographic_break(uint32_t code) {
  return (code >= 0x3040 && code <= 0x30ff) || (code >= 0x3400 && code <= 0x9fff) ||
         (code >= 0xf900 && code <= 0xfaff) || (code >= 0x20000 && code <= 0x323af);
}

/* Break at spaces and between ideographs or kana, even without spaces. */
static Lines wrap(LoveFont *font, const char *text, size_t length, double limit) {
  Lines lines = {0};
  size_t paragraph = 0;
  for (size_t i = 0; i <= length; i++) {
    if (i < length && text[i] != '\n') {
      continue;
    }
    size_t line_start = paragraph, end = i;
    while (line_start <= end) {
      size_t best = line_start, scan = line_start;
      float best_width = 0;
      int fitted = 0;
      while (scan <= end) {
        size_t word_end = scan;
        while (word_end < end && text[word_end] != ' ') {
          size_t next = word_end;
          if (ideographic_break(next_codepoint(text, end, &next))) {
            if (word_end == scan) {
              word_end = next;
            }
            break;
          }
          word_end = next;
        }
        float width = line_width(font, text + line_start, word_end - line_start);
        if (width > limit && fitted) {
          break;
        }
        best = word_end;
        best_width = width;
        fitted = 1;
        if (width > limit || word_end == end) {
          break;
        }
        scan = word_end + (text[word_end] == ' ');
      }
      add_line(&lines, line_start, best - line_start, best_width);
      if (best >= end) {
        break;
      }
      line_start = best + (text[best] == ' ');
    }
    paragraph = i + 1;
  }
  return lines;
}

void love_font_printf(LoveFont *font, const char *text, size_t length, double limit,
                      const char *align, LoveMatrix m, LoveColor color) {
  Lines lines = wrap(font, text, length, limit);
  float y = 0;
  for (size_t i = 0; i < lines.count; i++) {
    Line *line = &lines.items[i];
    float x = 0;
    if (!strcmp(align, "center")) {
      x = floorf((float)(limit - line->width) / 2);
    } else if (!strcmp(align, "right")) {
      x = (float)limit - line->width;
    }
    draw_line(font, text + line->start, line->length, x, y, m, color);
    y += advance_y(font);
  }
  free(lines.items);
}

/* Objects and natives */

static ZxValue font_value(ZxRuntime *r, LoveFont *font);

LoveFont *love_font_default(ZxRuntime *r) {
  ZxValue value = love_registry(r, "default_font");
  LoveFont *font = zx_userdata_data(value, &love_font_class);
  if (!font) {
    char *path = default_font_path();
    size_t length;
    unsigned char *file = read_system_file(path, &length);
    free(path);
    if (!file) {
      zx_error("love: the default font could not be read");
    }
    font = font_create(file, length, 12);
    love_set_registry(r, "default_font", font_value(r, font));
  }
  return font;
}

LoveFont *love_font_current(ZxRuntime *r) {
  LoveFont *font = zx_userdata_data(love_registry(r, "font"), &love_font_class);
  return font ? font : love_font_default(r);
}

static LoveFont *font_argument(const ZxValue *args, size_t n, const char *function) {
  return love_check(args, n, 0, &love_font_class, function);
}

LOVE_NATIVE(font_get_width) {
  (void)self;
  LoveFont *font = font_argument(args, n, "getWidth");
  size_t length;
  char *text = love_string(r, args, n, 1, &length, "getWidth");
  float widest = 0;
  size_t start = 0;
  for (size_t i = 0; i <= length; i++) {
    if (i == length || text[i] == '\n') {
      float w = line_width(font, text + start, i - start);
      widest = w > widest ? w : widest;
      start = i + 1;
    }
  }
  free(text);
  return zx_number(floor(widest + 0.5));
}

LOVE_NATIVE(font_get_height) {
  (void)r;
  (void)self;
  return zx_number(font_argument(args, n, "getHeight")->height);
}

LOVE_NATIVE(font_get_ascent) {
  (void)r;
  (void)self;
  return zx_number(font_argument(args, n, "getAscent")->ascent);
}

LOVE_NATIVE(font_get_descent) {
  (void)r;
  (void)self;
  return zx_number(font_argument(args, n, "getDescent")->descent);
}

LOVE_NATIVE(font_get_baseline) {
  (void)r;
  (void)self;
  return zx_number(font_argument(args, n, "getBaseline")->ascent);
}

LOVE_NATIVE(font_get_line_height) {
  (void)r;
  (void)self;
  return zx_number(font_argument(args, n, "getLineHeight")->line_height);
}

LOVE_NATIVE(font_set_line_height) {
  (void)self;
  font_argument(args, n, "setLineHeight")->line_height =
      (float)love_number(args, n, 1, "setLineHeight");
  return love_nothing(r);
}

LOVE_NATIVE(font_set_filter) {
  (void)self;
  LoveFont *font = font_argument(args, n, "setFilter");
  char *filter = love_string(r, args, n, 1, NULL, "setFilter");
  font->nearest = !strcmp(filter, "nearest");
  free(filter);
  for (int i = 0; i < font->page_count; i++) {
    love_texture_filter(&font->pages[i], font->nearest);
  }
  return love_nothing(r);
}

LOVE_NATIVE(font_get_wrap) {
  (void)self;
  LoveFont *font = font_argument(args, n, "getWrap");
  size_t length;
  char *text = love_string(r, args, n, 1, &length, "getWrap");
  double limit = love_number(args, n, 2, "getWrap");
  Lines lines = wrap(font, text, length, limit);
  ZxValue table = zx_table(r, lines.count, 0);
  float widest = 0;
  ZxRoots roots = {r->roots, &table, 1};
  r->roots = &roots;
  for (size_t i = 0; i < lines.count; i++) {
    Line *line = &lines.items[i];
    widest = line->width > widest ? line->width : widest;
    zx_table_set(r, table, zx_number((double)i + 1),
                 zx_lua_string(r, text + line->start, line->length));
  }
  r->roots = roots.parent;
  free(lines.items);
  free(text);
  ZxValue values[] = {zx_number(floor(widest + 0.5)), table};
  return zx_lua_pack(r, values, 2);
}

LOVE_NATIVE(font_has_glyphs) {
  (void)self;
  LoveFont *font = font_argument(args, n, "hasGlyphs");
  size_t length;
  char *text = love_string(r, args, n, 1, &length, "hasGlyphs");
  int all = 1;
  for (size_t at = 0; at < length;) {
    if (!stbtt_FindGlyphIndex(&font->face, (int)next_codepoint(text, length, &at))) {
      all = 0;
    }
  }
  free(text);
  return zx_boolean(all);
}

static const LoveFunction font_methods[] = {
    {"Font", "getWidth", font_get_width},
    {"Font", "getHeight", font_get_height},
    {"Font", "getAscent", font_get_ascent},
    {"Font", "getDescent", font_get_descent},
    {"Font", "getBaseline", font_get_baseline},
    {"Font", "getLineHeight", font_get_line_height},
    {"Font", "setLineHeight", font_set_line_height},
    {"Font", "setFilter", font_set_filter},
    {"Font", "getWrap", font_get_wrap},
    {"Font", "hasGlyphs", font_has_glyphs},
    {NULL, NULL, NULL}};

static ZxValue font_value(ZxRuntime *r, LoveFont *font) {
  return love_object(r, &love_font_class, font, "Font", font_methods);
}

static LoveFont *load_font(ZxRuntime *r, const ZxValue *args, size_t n,
                           const char *function) {
  love_boot(r);
  ZxValue first = love_argument(args, n, 0);
  if (first.type == ZX_NUMBER || love_is_nil(first)) {
    char *path = default_font_path();
    size_t length;
    unsigned char *file = read_system_file(path, &length);
    free(path);
    if (!file) {
      zx_error("love: the default font could not be read");
    }
    return font_create(file, length, (int)love_optional(args, n, 0, 12, function));
  }
  char *name = love_string(r, args, n, 0, NULL, function);
  size_t length;
  unsigned char *file = love_read_file(name, &length);
  if (!file) {
    zx_error("Could not open file %s. Does not exist.", name);
  }
  free(name);
  return font_create(file, length, (int)love_optional(args, n, 1, 12, function));
}

LOVE_NATIVE(new_font) {
  (void)self;
  return font_value(r, load_font(r, args, n, "newFont"));
}

LOVE_NATIVE(set_font) {
  (void)self;
  font_argument(args, n, "setFont");
  love_set_registry(r, "font", args[0]);
  return love_nothing(r);
}

LOVE_NATIVE(set_new_font) {
  (void)self;
  ZxValue font = font_value(r, load_font(r, args, n, "setNewFont"));
  love_set_registry(r, "font", font);
  return font;
}

LOVE_NATIVE(get_font) {
  (void)self;
  (void)args;
  (void)n;
  love_boot(r);
  love_font_current(r);
  ZxValue font = love_registry(r, "font");
  return zx_userdata_data(font, &love_font_class) ? font
                                                  : love_registry(r, "default_font");
}

/* Text arguments are a string or LÖVE's coloredtext {color, string, ...}. */
static char *text_argument(ZxRuntime *r, const ZxValue *args, size_t n, size_t *length,
                           LoveColor *color, const char *function) {
  ZxValue value = love_argument(args, n, 0);
  if (value.type != ZX_TABLE) {
    return love_string(r, args, n, 0, length, function);
  }
  size_t count = zx_table_length(value), total = 0;
  char *joined = malloc(1);
  for (size_t i = 1; i <= count; i++) {
    ZxValue part = zx_table_get(value, zx_number((double)i));
    if (part.type == ZX_TABLE) {
      double c[4] = {1, 1, 1, 1};
      for (int k = 0; k < 4; k++) {
        zx_lua_tonumber(zx_table_get(part, zx_number(k + 1)), &c[k]);
      }
      *color = (LoveColor){(float)c[0], (float)c[1], (float)c[2], (float)c[3]};
    } else if (part.type == ZX_STRING || part.type == ZX_NUMBER) {
      size_t piece;
      char *bytes = zx_to_utf8_bytes(r, zx_lua_tostring(r, part), &piece);
      joined = realloc(joined, total + piece + 1);
      memcpy(joined + total, bytes, piece);
      total += piece;
      free(bytes);
    }
  }
  *length = total;
  return joined;
}

LOVE_NATIVE(print) {
  (void)self;
  love_boot(r);
  LoveColor color = love_graphics_color();
  size_t length;
  char *text = text_argument(r, args, n, &length, &color, "print");
  size_t at = 1;
  LoveFont *font = zx_userdata_data(love_argument(args, n, 1), &love_font_class);
  if (font) {
    at = 2;
  } else {
    font = love_font_current(r);
  }
  LoveMatrix m = love_matrix_multiply(
      *love_graphics_transform(),
      love_matrix_compose(love_optional(args, n, at, 0, "print"),
                          love_optional(args, n, at + 1, 0, "print"),
                          love_optional(args, n, at + 2, 0, "print"),
                          love_optional(args, n, at + 3, 1, "print"),
                          love_optional(args, n, at + 4,
                                        love_optional(args, n, at + 3, 1, "print"),
                                        "print"),
                          love_optional(args, n, at + 5, 0, "print"),
                          love_optional(args, n, at + 6, 0, "print"),
                          love_optional(args, n, at + 7, 0, "print"),
                          love_optional(args, n, at + 8, 0, "print")));
  love_font_print(font, text, length, m, color);
  free(text);
  return love_nothing(r);
}

LOVE_NATIVE(print_formatted) {
  (void)self;
  love_boot(r);
  LoveColor color = love_graphics_color();
  size_t length;
  char *text = text_argument(r, args, n, &length, &color, "printf");
  size_t at = 1;
  LoveFont *font = zx_userdata_data(love_argument(args, n, 1), &love_font_class);
  if (font) {
    at = 2;
  } else {
    font = love_font_current(r);
  }
  double x = love_number(args, n, at, "printf"),
         y = love_number(args, n, at + 1, "printf");
  double limit = love_number(args, n, at + 2, "printf");
  char *align = love_is_nil(love_argument(args, n, at + 3))
                    ? strdup("left")
                    : love_string(r, args, n, at + 3, NULL, "printf");
  double sx = love_optional(args, n, at + 5, 1, "printf");
  LoveMatrix m = love_matrix_multiply(
      *love_graphics_transform(),
      love_matrix_compose(x, y, love_optional(args, n, at + 4, 0, "printf"), sx,
                          love_optional(args, n, at + 6, sx, "printf"),
                          love_optional(args, n, at + 7, 0, "printf"),
                          love_optional(args, n, at + 8, 0, "printf"),
                          love_optional(args, n, at + 9, 0, "printf"),
                          love_optional(args, n, at + 10, 0, "printf")));
  love_font_printf(font, text, length, limit, align, m, color);
  free(align);
  free(text);
  return love_nothing(r);
}

const LoveFunction love_font_functions[] = {{"graphics", "newFont", new_font},
                                            {"graphics", "setFont", set_font},
                                            {"graphics", "setNewFont", set_new_font},
                                            {"graphics", "getFont", get_font},
                                            {"graphics", "print", print},
                                            {"graphics", "printf", print_formatted},
                                            {"font", "newFont", new_font},
                                            {NULL, NULL, NULL}};
