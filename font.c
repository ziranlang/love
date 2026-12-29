#include "love.h"

#if !defined(__ANDROID__) && !defined(__EMSCRIPTEN__)
#include <fontconfig/fontconfig.h>
#elif defined(__ANDROID__)
#include <dirent.h>
#endif
#include <fcntl.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#ifdef _WIN32
#include "platform/windows/host.h"
#else
#include <sys/mman.h>
#endif
#include <sys/stat.h>
#include <unistd.h>

#define STB_TRUETYPE_IMPLEMENTATION
#include "raster.h"
#if !defined(__ANDROID__) && !defined(_WIN32)
#include "../raster/hinted_font.h"
#endif

enum { ATLAS_SIZE = 1024, GLYPH_PADDING = 1 };

typedef struct LoveFont LoveFont;

typedef struct {
  uint32_t codepoint;
  int used, page, x, y, width, height, left, top;
  float advance;
  unsigned index;
  LoveFont *source;
} Glyph;

struct LoveFont {
  stbtt_fontinfo face;
  float scale;
  unsigned char *file;
  float size;
  int ascent, descent, height, nearest, mag_nearest;
  float line_height;
  LoveTexture *pages;
  int page_count, pen_x, pen_y, row_height;
  Glyph *glyphs;
  size_t glyph_capacity, glyph_count;
  /* System fonts share mapped files, draw missing glyphs from other system
     fonts and synthesize bold and italic styles the family lacks. */
  int shared_file, system, embolden, oblique;
  /* Glyphs are rasterized at the display density; UNIT converts their
     pixels back to drawing units. */
  int pixels;
  float unit;
  LoveFont **fallbacks;
  int fallback_count;
  ZxValue *custom;
  size_t custom_count, file_length;
  ZrBitmapFont bitmap;
#if !defined(__ANDROID__) && !defined(_WIN32)
  ZrHintedFont hinted;
#endif
};

static void font_finalize(void *data) {
  LoveFont *font = data;
  for (int i = 0; i < font->page_count; i++) {
    love_texture_destroy(&font->pages[i]);
  }
  free(font->pages);
  free(font->glyphs);
  for (int i = 0; i < font->fallback_count; i++) {
    font_finalize(font->fallbacks[i]);
  }
  free(font->fallbacks);
  free(font->custom);
  zr_bitmap_free(&font->bitmap);
#if !defined(__ANDROID__) && !defined(_WIN32)
  zr_hinted_free(&font->hinted);
#endif
  if (!font->shared_file) {
    free(font->file);
  }
  free(font);
}

static void font_trace(void *data, void (*mark)(ZxValue)) {
  LoveFont *font = data;
  for (size_t i = 0; i < font->custom_count; i++) {
    mark(font->custom[i]);
  }
}

const ZxClass love_font_class = {
    .name = "Font", .finalize = font_finalize, .trace = font_trace};

#ifdef __EMSCRIPTEN__
static char *default_font_path(void) {
  return strdup("/ziran/love/Vera.ttf");
}
#elif defined(__ANDROID__)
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

#if !defined(__linux__) || defined(__ANDROID__)
static unsigned char *read_system_file(const char *path, size_t *length) {
#ifdef _WIN32
  FILE *file = zx_windows_open_regular(path);
#else
  FILE *file = fopen(path, "rb");
#endif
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
#endif

/* Sizes are em sizes in drawing units, as with FreeType's FT_Set_Pixel_Sizes
   at one pixel per unit. */
static LoveFont *font_create_index(unsigned char *file, size_t length, int index,
                                   float size, int shared) {
  LoveFont *font = calloc(1, sizeof *font);
  if (!font) {
    zx_error("out of memory");
  }
  font->file = file;
  font->file_length = length;
  font->shared_file = shared;
  int offset = length >= 12 ? stbtt_GetFontOffsetForIndex(file, index) : -1;
  if (offset < 0 || (size_t)offset > length - 12 ||
      !stbtt_InitFont(&font->face, file, offset)) {
    if (!shared) {
      free(file);
    }
    free(font);
    zx_error("love: TrueType font could not be loaded");
  }
  font->pixels = (int)lroundf(size * love_graphics_dpi());
  font->pixels = font->pixels > 0 ? font->pixels : 1;
  font->unit = size / (float)font->pixels;
  font->scale = stbtt_ScaleForMappingEmToPixels(&font->face, (float)font->pixels);
  int ascent, descent, gap;
  stbtt_GetFontVMetrics(&font->face, &ascent, &descent, &gap);
  font->size = size;
  font->ascent = (int)floor(ascent * font->scale + 0.5);
  font->descent = (int)floor(descent * font->scale + 0.5);
  font->height = (int)floor((ascent - descent + gap) * font->scale + 0.5);
  font->line_height = 1;
  font->mag_nearest = font->nearest = love_default_nearest();
  return font;
}

static LoveFont *font_create(unsigned char *file, size_t length, int size) {
  return font_create_index(file, length, 0, size, 0);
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

static void new_page(LoveFont *font, int glyph_height) {
  /* Many sizes only draw a few labels. Keep the first page short and
     power-of-two so its UVs stay exact. Never resize a page with live quads. */
  int height = font->page_count ? ATLAS_SIZE : 128;
  while (height < ATLAS_SIZE &&
         (height < glyph_height + 2 * GLYPH_PADDING || height / 4 < font->pixels)) {
    height *= 2;
  }
  font->pages =
      realloc(font->pages, (size_t)(font->page_count + 1) * sizeof *font->pages);
  unsigned char *clear = calloc(ATLAS_SIZE * height, 4);
  if (!font->pages || !clear) {
    zx_error("out of memory");
  }
  font->pages[font->page_count++] =
      love_texture_create(ATLAS_SIZE, height, clear, font->nearest);
  if (font->mag_nearest != font->nearest) {
    love_texture_filters(&font->pages[font->page_count - 1], font->nearest,
                         font->mag_nearest);
  }
  free(clear);
  font->pen_x = font->pen_y = GLYPH_PADDING;
  font->row_height = 0;
}

/* System font files are mapped once and shared by every size. */

typedef struct {
  char *path;
  int index;
  unsigned char *bytes;
  size_t length;
  stbtt_fontinfo face;
  int tested;
} SystemFile;

static SystemFile *system_files;
static size_t system_file_count, system_file_capacity;
static size_t default_file;

static void release_system_file(unsigned char *bytes, size_t length) {
#ifdef _WIN32
  (void)length;
  UnmapViewOfFile(bytes);
#else
  munmap(bytes, length);
#endif
}

static SystemFile *system_file(const char *path, int index) {
  for (size_t i = 0; i < system_file_count; i++) {
    if (system_files[i].index == index && !strcmp(system_files[i].path, path)) {
      return system_files[i].bytes ? &system_files[i] : NULL;
    }
  }
  if (system_file_count == system_file_capacity) {
    system_file_capacity = system_file_capacity ? system_file_capacity * 2 : 16;
    system_files = realloc(system_files, system_file_capacity * sizeof *system_files);
    if (!system_files) {
      zx_error("out of memory");
    }
  }
  SystemFile *file = &system_files[system_file_count++];
  *file = (SystemFile){.path = strdup(path), .index = index};
  if (!file->path) {
    zx_error("out of memory");
  }
  size_t length = 0;
#ifdef _WIN32
  unsigned char *mapped = (unsigned char *)zx_windows_map_file(path, &length);
#else
  int descriptor = open(path, O_RDONLY | O_CLOEXEC);
  struct stat status;
  if (descriptor < 0) {
    return NULL;
  }
  unsigned char *mapped = NULL;
  if (!fstat(descriptor, &status) && status.st_size >= 12) {
    length = (size_t)status.st_size;
    void *view = mmap(NULL, length, PROT_READ, MAP_PRIVATE, descriptor, 0);
    mapped = view == MAP_FAILED ? NULL : view;
  }
  close(descriptor);
#endif
  if (mapped) {
    int offset = length >= 12 ? stbtt_GetFontOffsetForIndex(mapped, index) : -1;
    if (offset >= 0 && (size_t)offset < length &&
        stbtt_InitFont(&file->face, mapped, offset)) {
      file->bytes = mapped;
      file->length = length;
    } else {
      release_system_file(mapped, length);
    }
  }
  return file->bytes ? file : NULL;
}

static LoveFont *system_font_from(SystemFile *file, float size) {
  LoveFont *font = font_create_index(file->bytes, file->length, file->index, size, 1);
  font->system = 1;
  return font;
}

static void add_fallback(LoveFont *font, LoveFont *fallback) {
  LoveFont **list = realloc(font->fallbacks, (size_t)(font->fallback_count + 1) *
                                                 sizeof *font->fallbacks);
  if (!list) {
    zx_error("out of memory");
  }
  font->fallbacks = list;
  font->fallbacks[font->fallback_count++] = fallback;
}

#if !defined(__ANDROID__) && !defined(__EMSCRIPTEN__)
static SystemFile *covering_file(uint32_t codepoint) {
  FcPattern *pattern = FcPatternCreate();
  FcCharSet *charset = FcCharSetCreate();
  FcCharSetAddChar(charset, codepoint);
  FcPatternAddCharSet(pattern, FC_CHARSET, charset);
  FcPatternAddString(pattern, FC_FAMILY, (const FcChar8 *)"sans-serif");
  FcConfigSubstitute(NULL, pattern, FcMatchPattern);
  FcDefaultSubstitute(pattern);
  FcResult result;
  FcPattern *match = FcFontMatch(NULL, pattern, &result);
  SystemFile *file = NULL;
  FcChar8 *path;
  int index = 0;
  if (match && FcPatternGetString(match, FC_FILE, 0, &path) == FcResultMatch) {
    FcPatternGetInteger(match, FC_INDEX, 0, &index);
    file = system_file((const char *)path, index);
  }
  if (match) {
    FcPatternDestroy(match);
  }
  FcCharSetDestroy(charset);
  FcPatternDestroy(pattern);
  return file && stbtt_FindGlyphIndex(&file->face, (int)codepoint) ? file : NULL;
}
#elif defined(__ANDROID__)
static char **android_fonts;
static size_t android_font_count;

static int font_name(const char *name) {
  size_t length = strlen(name);
  return length > 4 &&
         (!strcmp(name + length - 4, ".ttf") || !strcmp(name + length - 4, ".otf") ||
          !strcmp(name + length - 4, ".ttc"));
}

/* Noto families first, so scripts resolve to the faces Android itself uses. */
static void list_android_fonts(void) {
  DIR *directory = opendir("/system/fonts");
  if (!directory) {
    return;
  }
  size_t capacity = 0;
  for (int pass = 0; pass < 2; pass++) {
    rewinddir(directory);
    struct dirent *entry;
    while ((entry = readdir(directory))) {
      int noto = !strncmp(entry->d_name, "Noto", 4) ||
                 !strncmp(entry->d_name, "DroidSansFallback", 17);
      if (!font_name(entry->d_name) || noto != !pass ||
          strstr(entry->d_name, "Emoji")) {
        continue;
      }
      if (android_font_count == capacity) {
        capacity = capacity ? capacity * 2 : 64;
        android_fonts = realloc(android_fonts, capacity * sizeof *android_fonts);
        if (!android_fonts) {
          zx_error("out of memory");
        }
      }
      char path[512];
      snprintf(path, sizeof path, "/system/fonts/%s", entry->d_name);
      android_fonts[android_font_count] = strdup(path);
      if (!android_fonts[android_font_count]) {
        zx_error("out of memory");
      }
      android_font_count++;
    }
  }
  closedir(directory);
}

static SystemFile *covering_file(uint32_t codepoint) {
  static int listed;
  if (!listed) {
    listed = 1;
    list_android_fonts();
  }
  for (size_t i = 0; i < android_font_count; i++) {
    SystemFile *file = system_file(android_fonts[i], 0);
    if (file && stbtt_FindGlyphIndex(&file->face, (int)codepoint)) {
      return file;
    }
  }
  return NULL;
}
#else
static SystemFile *covering_file(uint32_t codepoint) {
  SystemFile *file = system_file("/ziran/love/Vera.ttf", 0);
  return file && stbtt_FindGlyphIndex(&file->face, (int)codepoint) ? file : NULL;
}
#endif

static unsigned font_index(LoveFont *f, uint32_t code) {
  return f->bitmap.count ? zr_bitmap_find(&f->bitmap, code)
                         : (unsigned)stbtt_FindGlyphIndex(&f->face, (int)code);
}

static LoveFont *font_fallback(LoveFont *font, uint32_t codepoint) {
  for (size_t i = 0; i < font->custom_count; i++) {
    LoveFont *candidate = zx_userdata_data(font->custom[i], &love_font_class);
    if (candidate && font_index(candidate, codepoint)) {
      return candidate;
    }
  }
  for (int i = 0; i < font->fallback_count; i++) {
    if (stbtt_FindGlyphIndex(&font->fallbacks[i]->face, (int)codepoint)) {
      return font->fallbacks[i];
    }
  }
  if (!font->system) {
    return NULL;
  }
  SystemFile *file = covering_file(codepoint);
  if (!file) {
    return NULL;
  }
  LoveFont *fallback = system_font_from(file, font->size);
  add_fallback(font, fallback);
  return fallback;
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
  Glyph g = {.codepoint = codepoint, .used = 1, .source = font};
  g.index = font_index(font, codepoint);
  if (!g.index && (codepoint > 0x20 || font->custom_count)) {
    LoveFont *fallback = font_fallback(font, codepoint);
    if (fallback) {
      g.source = fallback;
      g.index = font_index(fallback, codepoint);
    }
  }
  {
    LoveFont *source = g.source;
    unsigned char *coverage = NULL;
    const ZrGlyph *bitmap = NULL;
    if (source->bitmap.count) {
      if (g.index) {
        bitmap = source->bitmap.glyphs[g.index - 1];
        g.width = bitmap->width;
        g.height = bitmap->height;
        g.advance = bitmap->advance;
        g.left = bitmap->x;
        g.top = bitmap->y;
      }
    } else {
      int advance, bearing, x0, y0, x1, y1;
      stbtt_GetGlyphHMetrics(&source->face, (int)g.index, &advance, &bearing);
      stbtt_GetGlyphBitmapBox(&source->face, (int)g.index, source->scale, source->scale,
                              &x0, &y0, &x1, &y1);
      g.advance = (float)advance * source->scale;
      g.left = x0;
      g.top = -y0;
      g.width = x1 - x0;
      g.height = y1 - y0;
      if (g.width > 0 && g.height > 0) {
        int bold = font->embolden ? (font->pixels + 11) / 12 : 0;
        int stride = g.width + bold;
        coverage = calloc((size_t)stride * (size_t)g.height, 1);
        if (!coverage) {
          zx_error("out of memory");
        }
        stbtt_MakeGlyphBitmap(&source->face, coverage, g.width, g.height, stride,
                              source->scale, source->scale, (int)g.index);
        if (bold) {
          for (int y = 0; y < g.height; y++) {
            unsigned char *row = coverage + (size_t)y * (size_t)stride;
            for (int x = stride - 1; x >= 0; x--) {
              for (int k = 1; k <= bold && x - k >= 0; k++) {
                row[x] = row[x - k] > row[x] ? row[x - k] : row[x];
              }
            }
          }
          g.width = stride;
          g.advance += (float)bold;
        }
      }
    }
    if (g.width > 0 && g.height > 0) {
      if (g.width > ATLAS_SIZE - 2 * GLYPH_PADDING ||
          g.height > ATLAS_SIZE - 2 * GLYPH_PADDING) {
        free(coverage);
        zx_error("Glyph exceeds font atlas size");
      }
      if (!font->page_count || font->pen_x + g.width + GLYPH_PADDING > ATLAS_SIZE) {
        if (font->page_count) {
          font->pen_x = GLYPH_PADDING;
          font->pen_y += font->row_height + GLYPH_PADDING;
          font->row_height = 0;
        }
      }
      if (!font->page_count || font->pen_y + g.height + GLYPH_PADDING >
                                   font->pages[font->page_count - 1].height) {
        new_page(font, g.height);
      }
      unsigned char *rgba = NULL;
      if (!bitmap) {
        rgba = malloc((size_t)g.width * (size_t)g.height * 4);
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
      }
      g.page = font->page_count - 1;
      g.x = font->pen_x;
      g.y = font->pen_y;
      love_texture_add_glyph(&font->pages[g.page], g.x, g.y, g.width, g.height,
                             bitmap ? bitmap->pixels : rgba);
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

static float kerning(const Glyph *previous, const Glyph *next) {
  if (!previous || previous->source != next->source || !previous->index) {
    return 0;
  }
  LoveFont *face = next->source;
  if (face->bitmap.count) {
    return 0;
  }
  return (float)stbtt_GetGlyphKernAdvance(&face->face, (int)previous->index,
                                          (int)next->index) *
         face->scale;
}

static float spaced_width(LoveFont *font, const char *text, size_t length,
                          float spacing) {
  float width = 0;
  Glyph previous = {0};
  int first = 1;
  for (size_t at = 0; at < length;) {
    Glyph *g = glyph(font, next_codepoint(text, length, &at));
    width += (kerning(first ? NULL : &previous, g) + g->advance) * font->unit + spacing;
    previous = *g;
    first = 0;
  }
  return width;
}

static float line_width(LoveFont *font, const char *text, size_t length) {
  return spaced_width(font, text, length, 0);
}

static float advance_y(LoveFont *font) {
  return floorf((float)font->height * font->unit * font->line_height + 0.5f);
}

static void draw_spaced(LoveFont *font, const char *text, size_t length, float x,
                        float y, float spacing, float word_spacing, LoveMatrix m,
                        LoveColor color) {
  Glyph previous = {0};
  int first = 1;
  float unit = font->unit;
  /* Glyph pixels land on whole device pixels at the line's origin. */
  float top_pixel = floorf(y / unit + 0.5f);
  float pen = x, baseline = (top_pixel + (float)font->ascent) * unit;
  for (size_t at = 0; at < length;) {
    Glyph *g = glyph(font, next_codepoint(text, length, &at));
    pen += kerning(first ? NULL : &previous, g) * unit;
    previous = *g;
    first = 0;
    if (g->width > 0 && g->height > 0) {
      float gx = (floorf(pen / unit + 0.5f) + (float)g->left) * unit;
      float gy = (top_pixel + (float)(font->ascent - g->top)) * unit;
      float w = (float)g->width * unit, h = (float)g->height * unit;
      float top = font->oblique ? (baseline - gy) * 0.2f : 0;
      float bottom = font->oblique ? (baseline - gy - h) * 0.2f : 0;
      float corners[] = {gx + top,        gy,     gx + w + top, gy,
                         gx + w + bottom, gy + h, gx + bottom,  gy + h};
      float position[8];
      for (int i = 0; i < 4; i++) {
        love_graphics_point(m, corners[i * 2], corners[i * 2 + 1], position + i * 2);
      }
      LoveTexture *page = &font->pages[g->page];
      float u0 = (float)g->x / ATLAS_SIZE, v0 = (float)g->y / (float)page->height;
      float u1 = (float)(g->x + g->width) / ATLAS_SIZE;
      float v1 = (float)(g->y + g->height) / (float)page->height;
      float uv[] = {u0, v0, u1, v0, u1, v1, u0, v1};
      love_graphics_quad(page, position, uv, color);
    }
    pen +=
        (float)g->advance * unit + spacing + (g->codepoint == ' ' ? word_spacing : 0);
  }
}

static void draw_line(LoveFont *font, const char *text, size_t length, float x, float y,
                      LoveMatrix m, LoveColor color) {
  draw_spaced(font, text, length, x, y, 0, 0, m, color);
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
      /* Carry kerning and advance across candidate breaks. Only the word that
         overflows the line needs remeasurement at the next line origin. */
      float width = 0;
      Glyph previous = {0};
      size_t measured = line_start;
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
        while (measured < word_end) {
          int first = measured == line_start;
          Glyph *g = glyph(font, next_codepoint(text, word_end, &measured));
          width += (kerning(first ? NULL : &previous, g) + g->advance) * font->unit;
          previous = *g;
        }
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

static void draw_layout(LoveFont *font, const char *text, Lines lines, double limit,
                        const char *align, LoveMatrix m, LoveColor color) {
  float y = 0;
  for (size_t i = 0; i < lines.count; i++) {
    Line *line = &lines.items[i];
    float x = 0;
    if (!strcmp(align, "center")) {
      x = floorf((float)(limit - line->width) / 2);
    } else if (!strcmp(align, "right")) {
      x = (float)limit - line->width;
    }
    float extra = 0;
    if (!strcmp(align, "justify") && i + 1 < lines.count &&
        text[line->start + line->length] != '\n') {
      size_t spaces = 0;
      for (size_t j = 0; j < line->length; j++) {
        spaces += text[line->start + j] == ' ';
      }
      if (spaces && limit > line->width) {
        extra = (float)((limit - line->width) / spaces);
      }
    }
    draw_spaced(font, text + line->start, line->length, x, y, 0, extra, m, color);
    y += advance_y(font);
  }
}

void love_font_printf(LoveFont *font, const char *text, size_t length, double limit,
                      const char *align, LoveMatrix m, LoveColor color) {
  Lines lines = wrap(font, text, length, limit);
  draw_layout(font, text, lines, limit, align, m, color);
  free(lines.items);
}

/* System fonts for Ziran views painted by love.ui. FAMILIES is a CSS font
   family list; WEIGHT is a CSS weight from 100 to 900. */

typedef struct {
  char *families;
  float size;
  int weight, italic;
  LoveFont *font;
} SystemFont;

static SystemFont *system_fonts;
static size_t system_font_count, system_font_capacity;
static unsigned char *ui_face;
static size_t ui_face_length;

static void clear_ui_fonts(void) {
  for (size_t i = 0; i < system_font_count; i++) {
    font_finalize(system_fonts[i].font);
    free(system_fonts[i].families);
  }
  free(system_fonts);
  system_fonts = NULL;
  system_font_count = system_font_capacity = 0;
  free(ui_face);
  ui_face = NULL;
  ui_face_length = 0;
}

void love_font_set_ui_face(unsigned char *bytes, size_t length) {
  if (!bytes && !ui_face) {
    return;
  }
  clear_ui_fonts();
  ui_face = bytes;
  ui_face_length = length;
}

void love_font_stop(void) {
  clear_ui_fonts();
  for (size_t i = 0; i < system_file_count; i++) {
    SystemFile *file = &system_files[i];
    if (file->bytes) {
      release_system_file(file->bytes, file->length);
    }
    free(file->path);
  }
  free(system_files);
  system_files = NULL;
  system_file_count = system_file_capacity = default_file = 0;
}

#if !defined(__ANDROID__) && !defined(__EMSCRIPTEN__)
static const char *generic_family(const char *name) {
  if (!strcmp(name, "system-ui") || !strcmp(name, "ui-sans-serif") ||
      !strcmp(name, "-apple-system") || !strcmp(name, "BlinkMacSystemFont")) {
    return "sans-serif";
  }
  if (!strcmp(name, "ui-monospace")) {
    return "monospace";
  }
  if (!strcmp(name, "ui-serif")) {
    return "serif";
  }
  return name;
}

static LoveFont *open_system_font(const char *families, float size, int weight,
                                  int italic) {
  if (!FcInit()) {
    zx_error("love: fontconfig is unavailable");
  }
  FcPattern *pattern = FcPatternCreate();
  char *list = strdup(families ? families : "");
  if (!list) {
    zx_error("out of memory");
  }
  for (char *name = strtok(list, ","); name; name = strtok(NULL, ",")) {
    while (*name == ' ' || *name == '"' || *name == '\'') {
      name++;
    }
    char *end = name + strlen(name);
    while (end > name && (end[-1] == ' ' || end[-1] == '"' || end[-1] == '\'')) {
      *--end = 0;
    }
    if (*name) {
      FcPatternAddString(pattern, FC_FAMILY, (const FcChar8 *)generic_family(name));
    }
  }
  free(list);
  FcPatternAddString(pattern, FC_FAMILY, (const FcChar8 *)"sans-serif");
  FcPatternAddInteger(pattern, FC_WEIGHT, FcWeightFromOpenType(weight));
  FcPatternAddInteger(pattern, FC_SLANT, italic ? FC_SLANT_ITALIC : FC_SLANT_ROMAN);
  FcConfigSubstitute(NULL, pattern, FcMatchPattern);
  FcDefaultSubstitute(pattern);
  FcResult result;
  FcPattern *match = FcFontMatch(NULL, pattern, &result);
  FcPatternDestroy(pattern);
  FcChar8 *path;
  if (!match || FcPatternGetString(match, FC_FILE, 0, &path) != FcResultMatch) {
    zx_error("love: no system font matches %s", families);
  }
  int index = 0, matched_weight = FC_WEIGHT_REGULAR, slant = FC_SLANT_ROMAN;
  FcPatternGetInteger(match, FC_INDEX, 0, &index);
  FcPatternGetInteger(match, FC_WEIGHT, 0, &matched_weight);
  FcPatternGetInteger(match, FC_SLANT, 0, &slant);
  SystemFile *file = system_file((const char *)path, index);
  if (!file) {
    zx_error("love: the system font %s could not be read", (const char *)path);
  }
  FcPatternDestroy(match);
  LoveFont *font = system_font_from(file, size);
  font->embolden = weight >= 600 && matched_weight < FC_WEIGHT_DEMIBOLD;
  font->oblique = italic && slant == FC_SLANT_ROMAN;
  return font;
}
#elif defined(__ANDROID__)
static LoveFont *open_system_font(const char *families, float size, int weight,
                                  int italic) {
  (void)families;
  int bold = weight >= 600;
  const char *styled = bold ? (italic ? "/system/fonts/Roboto-BoldItalic.ttf"
                                      : "/system/fonts/Roboto-Bold.ttf")
                            : (italic ? "/system/fonts/Roboto-Italic.ttf"
                                      : "/system/fonts/Roboto-Regular.ttf");
  SystemFile *file = system_file(styled, 0);
  int exact = file != NULL;
  if (!file) {
    file = system_file("/system/fonts/Roboto-Regular.ttf", 0);
  }
  if (!file) {
    file = system_file("/system/fonts/DroidSans.ttf", 0);
  }
  if (!file) {
    zx_error("love: no system sans-serif font is installed");
  }
  LoveFont *font = system_font_from(file, size);
  font->embolden = bold && !exact;
  font->oblique = italic && !exact;
  return font;
}
#else
static LoveFont *open_system_font(const char *families, float size, int weight,
                                  int italic) {
  /* Browsers do not expose system font bytes to the C rasterizer. */
  const char *path = !families || !*families ? "/ziran/love/Vera.ttf" : NULL;
  char *list = strdup(families ? families : "");
  if (!list) {
    zx_error("out of memory");
  }
  char *next;
  for (char *name = strtok_r(list, ",", &next); name;
       name = strtok_r(NULL, ",", &next)) {
    while (*name == ' ' || *name == '\"' || *name == '\'') {
      name++;
    }
    char *end = name + strlen(name);
    while (end > name && (end[-1] == ' ' || end[-1] == '\"' || end[-1] == '\'')) {
      *--end = 0;
    }
    if (!strcasecmp(name, "sans-serif") || !strcasecmp(name, "system-ui") ||
        !strcasecmp(name, "Bitstream Vera Sans")) {
      path = "/ziran/love/Vera.ttf";
      break;
    }
    if (!strcasecmp(name, "monospace") || !strcasecmp(name, "ui-monospace") ||
        !strcasecmp(name, "Bitstream Vera Sans Mono")) {
      path = "/ziran/love/VeraMono.ttf";
      break;
    }
  }
  free(list);
  if (!path) {
    zx_error("love: browser font bytes are unavailable for %s", families);
  }
  SystemFile *file = system_file(path, 0);
  if (!file) {
    zx_error("love: the bundled browser font %s could not be loaded", path);
  }
  LoveFont *font = system_font_from(file, size);
  font->embolden = weight >= 600;
  font->oblique = italic;
  return font;
}
#endif

LoveFont *love_font_system(const char *families, float size, int weight, int italic) {
  if (ui_face) {
    families = "";
  }
  if (size < 1) {
    size = 1;
  }
  for (size_t i = 0; i < system_font_count; i++) {
    SystemFont *entry = &system_fonts[i];
    if (entry->size == size && entry->weight == weight && entry->italic == italic &&
        !strcmp(entry->families, families ? families : "")) {
      return entry->font;
    }
  }
  if (system_font_count == system_font_capacity) {
    system_font_capacity = system_font_capacity ? system_font_capacity * 2 : 16;
    system_fonts = realloc(system_fonts, system_font_capacity * sizeof *system_fonts);
    if (!system_fonts) {
      zx_error("out of memory");
    }
  }
  LoveFont *font;
  if (ui_face) {
    font = font_create_index(ui_face, ui_face_length, 0, size, 1);
    font->embolden = weight >= 600;
    font->oblique = italic;
  } else {
    font = open_system_font(families, size, weight, italic);
  }
  char *key = strdup(families ? families : "");
  if (!key) {
    zx_error("out of memory");
  }
  system_fonts[system_font_count++] = (SystemFont){key, size, weight, italic, font};
  return font;
}

float love_font_width(LoveFont *font, const char *text, size_t length, float spacing) {
  return spaced_width(font, text, length, spacing);
}

void love_font_draw(LoveFont *font, const char *text, size_t length, float x, float top,
                    float spacing, LoveColor color) {
  draw_spaced(font, text, length, x, top, spacing, 0, (LoveMatrix){1, 0, 0, 1, 0, 0},
              color);
}

void love_font_metrics(LoveFont *font, int *ascent, int *descent) {
  *ascent = (int)ceilf((float)font->ascent * font->unit);
  *descent = (int)ceilf((float)-font->descent * font->unit);
}

/* Objects and natives */

static ZxValue font_value(ZxRuntime *r, LoveFont *font);

static LoveFont *default_font_at_size(int size) {
#if defined(__linux__) && !defined(__ANDROID__)
  /* Cache the file index, since adding a fallback can move system_files.
     Each size still owns its metrics, glyph atlas and rendering settings. */
  if (!default_file) {
    char *path = default_font_path();
    SystemFile *file = system_file(path, 0);
    free(path);
    if (!file) {
      zx_error("love: the default font could not be read");
    }
    default_file = (size_t)(file - system_files) + 1;
  }
  return system_font_from(&system_files[default_file - 1], size);
#else
  char *path = default_font_path();
  size_t length;
  unsigned char *file = read_system_file(path, &length);
  free(path);
  if (!file) {
    zx_error("love: the default font could not be read");
  }
  LoveFont *font = font_create(file, length, size);
  font->system = 1;
  return font;
#endif
}

LoveFont *love_font_default(ZxRuntime *r) {
  ZxValue value = love_registry(r, "default_font");
  LoveFont *font = zx_userdata_data(value, &love_font_class);
  if (!font) {
    font = default_font_at_size(12);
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
  LoveFont *font = font_argument(args, n, "getHeight");
  return zx_number(floorf((float)font->height * font->unit + 0.5f));
}

LOVE_NATIVE(font_get_ascent) {
  (void)r;
  (void)self;
  LoveFont *font = font_argument(args, n, "getAscent");
  return zx_number(floorf((float)font->ascent * font->unit + 0.5f));
}

LOVE_NATIVE(font_get_descent) {
  (void)r;
  (void)self;
  LoveFont *font = font_argument(args, n, "getDescent");
  return zx_number(floorf((float)font->descent * font->unit + 0.5f));
}

LOVE_NATIVE(font_get_baseline) {
  (void)r;
  (void)self;
  LoveFont *font = font_argument(args, n, "getBaseline");
  return zx_number(floorf((float)font->ascent * font->unit + 0.5f));
}

LOVE_NATIVE(font_get_line_height) {
  (void)r;
  (void)self;
  return zx_number(font_argument(args, n, "getLineHeight")->line_height);
}

LOVE_NATIVE(font_set_line_height) {
  (void)self;
  font_argument(args, n, "setLineHeight")->line_height =
      (float)love_number(r, args, n, 1, "setLineHeight");
  return love_nothing(r);
}

LOVE_NATIVE(font_set_filter) {
  (void)self;
  LoveFont *font = font_argument(args, n, "setFilter");
  int min, mag;
  love_filter_arguments(r, args, n, &min, &mag);
  font->nearest = min;
  font->mag_nearest = mag;
  for (int i = 0; i < font->page_count; i++) {
    love_texture_filters(&font->pages[i], min, mag);
  }
  return love_nothing(r);
}

LOVE_NATIVE(font_get_filter) {
  LoveFont *font = font_argument(args, n, "getFilter");
  ZxValue values[] = {love_text(r, font->nearest ? "nearest" : "linear"),
                      love_text(r, font->mag_nearest ? "nearest" : "linear"),
                      zx_number(1)};
  return love_values(r, values, 3);
}

LOVE_NATIVE(font_get_dpi) {
  return zx_number(1.0 / font_argument(args, n, "getDPIScale")->unit);
}

static int codepoint_argument(ZxRuntime *r, const ZxValue *args, size_t n, size_t i) {
  ZxValue value = love_argument(args, n, i);
  if (value.type == ZX_NUMBER) {
    if (!(value.number >= 0 && value.number <= 0x10ffff)) {
      zx_error("Invalid codepoint");
    }
    return (int)value.number;
  }
  size_t length, at = 0;
  char *text = love_string(r, args, n, i, &length, "getKerning");
  int code = length ? (int)next_codepoint(text, length, &at) : 0;
  free(text);
  if (!length) {
    zx_error("Expected a character");
  }
  return code;
}

LOVE_NATIVE(font_get_kerning) {
  LoveFont *font = font_argument(args, n, "getKerning");
  int a = codepoint_argument(r, args, n, 1), b = codepoint_argument(r, args, n, 2);
  if (font->bitmap.count) {
    return zx_number(0);
  }
  return zx_number(stbtt_GetCodepointKernAdvance(&font->face, a, b) * font->scale *
                   font->unit);
}

LOVE_NATIVE(font_get_wrap) {
  (void)self;
  LoveFont *font = font_argument(args, n, "getWrap");
  size_t length;
  char *text = love_string(r, args, n, 1, &length, "getWrap");
  double limit = love_number(r, args, n, 2, "getWrap");
  Lines lines = wrap(font, text, length, limit);
  ZxValue table = zlua_table(r, lines.count, 0);
  float widest = 0;
  ZxRoots roots = {r->roots, &table, 1};
  r->roots = &roots;
  for (size_t i = 0; i < lines.count; i++) {
    Line *line = &lines.items[i];
    widest = line->width > widest ? line->width : widest;
    zlua_table_set(r, table, zx_number((double)i + 1),
                   zx_byte_string(r, text + line->start, line->length));
  }
  r->roots = roots.parent;
  free(lines.items);
  free(text);
  ZxValue values[] = {zx_number(floor(widest + 0.5)), table};
  return zlua_pack(r, values, 2);
}

LOVE_NATIVE(font_has_glyphs) {
  (void)self;
  LoveFont *font = font_argument(args, n, "hasGlyphs");
  size_t length;
  char *text = love_string(r, args, n, 1, &length, "hasGlyphs");
  int all = 1;
  for (size_t at = 0; at < length;) {
    uint32_t cp = next_codepoint(text, length, &at);
    if (!font_index(font, cp) && !font_fallback(font, cp)) {
      all = 0;
    }
  }
  free(text);
  return zx_boolean(all);
}

LOVE_NATIVE(font_set_fallbacks) {
  LoveFont *f = font_argument(args, n, "setFallbacks");
  for (size_t i = 1; i < n; i++) {
    LoveFont *other = love_check(args, n, i, &love_font_class, "setFallbacks");
    if (other == f) {
      zx_error("A Font cannot be its own fallback");
    }
  }
  ZxValue *list = n > 1 ? malloc((n - 1) * sizeof *list) : NULL;
  if (n > 1) {
    if (!list) {
      zx_error("out of memory");
    }
    memcpy(list, args + 1, (n - 1) * sizeof *list);
  }
  free(f->custom);
  f->custom = list;
  f->custom_count = n - 1;
  for (int i = 0; i < f->page_count; i++) {
    love_texture_destroy(&f->pages[i]);
  }
  free(f->pages);
  f->pages = NULL;
  f->page_count = 0;
  free(f->glyphs);
  f->glyphs = NULL;
  f->glyph_count = f->glyph_capacity = 0;
  return love_nothing(r);
}

static const LoveFunction font_methods[] = {
    {"Font", "setFallbacks", font_set_fallbacks},
    {"Font", "getFilter", font_get_filter},
    {"Font", "getDPIScale", font_get_dpi},
    {"Font", "getKerning", font_get_kerning},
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

static uint32_t font_be32(const unsigned char *bytes) {
  return (uint32_t)bytes[0] << 24 | (uint32_t)bytes[1] << 16 | (uint32_t)bytes[2] << 8 |
         bytes[3];
}

static int font_resource_directory(const unsigned char *bytes, size_t length) {
  if (length < 12) {
    return 0;
  }
  size_t offset = 0;
  if (!memcmp(bytes, "ttcf", 4)) {
    if (length < 16 || !font_be32(bytes + 8)) {
      return 0;
    }
    offset = font_be32(bytes + 12);
  }
  if (offset > length - 12 || !stbtt__isfont((unsigned char *)bytes + offset)) {
    return 0;
  }
  size_t tables = (size_t)bytes[offset + 4] * 256 + bytes[offset + 5];
  if (tables > (length - offset - 12) / 16) {
    return 0;
  }
  const unsigned char *entry = bytes + offset + 12;
  for (size_t i = 0; i < tables; i++, entry += 16) {
    size_t start = font_be32(entry + 8), size = font_be32(entry + 12);
    if (start > length || size > length - start) {
      return 0;
    }
  }
  return 1;
}

static LoveFont *load_font_resource(ZxRuntime *r, ZxValue value, int size) {
  ZxValue index = zx_get(r, value, zx_utf8(r, "__ziranResource"));
  if (index.type != ZX_NUMBER || !(index.number >= 0) ||
      index.number >= r->program.resource_count ||
      index.number != (uint32_t)index.number) {
    zx_error("love: expected a registered font resource");
  }
  const ZxResource *resource = &r->program.resources[(uint32_t)index.number];
  if (resource->value.heap != value.heap ||
      !font_resource_directory(resource->bytes, resource->length)) {
    zx_error("love: invalid font resource");
  }
  unsigned char *file = malloc(resource->length);
  if (!file) {
    zx_error("out of memory");
  }
  memcpy(file, resource->bytes, resource->length);
  return font_create(file, resource->length, size);
}

static LoveFont *load_font(ZxRuntime *r, const ZxValue *args, size_t n,
                           const char *function) {
  love_boot(r);
  ZxValue first = love_argument(args, n, 0);
  if (first.type == ZX_NUMBER || love_is_nil(first)) {
    return default_font_at_size((int)love_optional(r, args, n, 0, 12, function));
  }
  if (first.type == ZX_OBJECT) {
    return load_font_resource(r, first,
                              (int)love_optional(r, args, n, 1, 12, function));
  }
  char *name = love_string(r, args, n, 0, NULL, function);
  char shown[256];
  snprintf(shown, sizeof shown, "%s", name);
  size_t length;
  unsigned char *file = love_read_for(r, name, &length);
  free(name);
  if (!file) {
    zx_error("Could not open file %s. Does not exist.", shown);
  }
  return font_create(file, length, (int)love_optional(r, args, n, 1, 12, function));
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
  if (!zlua_is_table(value)) {
    return love_string(r, args, n, 0, length, function);
  }
  size_t count = zlua_table_length(value), total = 0;
  char *joined = malloc(1);
  for (size_t i = 1; i <= count; i++) {
    ZxValue part = zlua_table_get(value, zx_number((double)i));
    if (zlua_is_table(part)) {
      double c[4] = {1, 1, 1, 1};
      for (int k = 0; k < 4; k++) {
        zlua_tonumber(r, zlua_table_get(part, zx_number(k + 1)), &c[k]);
      }
      *color = (LoveColor){(float)c[0], (float)c[1], (float)c[2], (float)c[3]};
    } else if (part.type == ZX_STRING || part.type == ZX_NUMBER) {
      size_t piece;
      char *bytes = zx_to_utf8_bytes(r, zlua_tostring(r, part), &piece);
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
      love_matrix_compose(love_optional(r, args, n, at, 0, "print"),
                          love_optional(r, args, n, at + 1, 0, "print"),
                          love_optional(r, args, n, at + 2, 0, "print"),
                          love_optional(r, args, n, at + 3, 1, "print"),
                          love_optional(r, args, n, at + 4,
                                        love_optional(r, args, n, at + 3, 1, "print"),
                                        "print"),
                          love_optional(r, args, n, at + 5, 0, "print"),
                          love_optional(r, args, n, at + 6, 0, "print"),
                          love_optional(r, args, n, at + 7, 0, "print"),
                          love_optional(r, args, n, at + 8, 0, "print")));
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
  double x = love_number(r, args, n, at, "printf"),
         y = love_number(r, args, n, at + 1, "printf");
  double limit = love_number(r, args, n, at + 2, "printf");
  char *align = love_is_nil(love_argument(args, n, at + 3))
                    ? strdup("left")
                    : love_string(r, args, n, at + 3, NULL, "printf");
  double sx = love_optional(r, args, n, at + 5, 1, "printf");
  LoveMatrix m = love_matrix_multiply(
      *love_graphics_transform(),
      love_matrix_compose(x, y, love_optional(r, args, n, at + 4, 0, "printf"), sx,
                          love_optional(r, args, n, at + 6, sx, "printf"),
                          love_optional(r, args, n, at + 7, 0, "printf"),
                          love_optional(r, args, n, at + 8, 0, "printf"),
                          love_optional(r, args, n, at + 9, 0, "printf"),
                          love_optional(r, args, n, at + 10, 0, "printf")));
  love_font_printf(font, text, length, limit, align, m, color);
  free(align);
  free(text);
  return love_nothing(r);
}

static const ZxClass raster_class = {.name = "Rasterizer", .finalize = font_finalize};
static const ZxClass bitmap_class = {.name = "GlyphData", .finalize = free};
#define BITMAP ((ZrGlyph *)love_check(args, n, 0, &bitmap_class, "GlyphData"))
#define RASTER ((LoveFont *)love_check(args, n, 0, &raster_class, "Rasterizer"))

LOVE_NATIVE(bitmap_advance) {
  return zx_number(BITMAP->advance);
}

LOVE_NATIVE(bitmap_width) {
  return zx_number(BITMAP->width);
}

LOVE_NATIVE(bitmap_height) {
  return zx_number(BITMAP->height);
}

LOVE_NATIVE(bitmap_code) {
  return zx_number(BITMAP->code);
}

LOVE_NATIVE(bitmap_char) {
  char text[4];
  size_t length = zr_utf8(BITMAP->code, text);
  return zx_byte_string(r, text, length);
}

LOVE_NATIVE(bitmap_size) {
  return zx_number(BITMAP->length);
}

LOVE_NATIVE(bitmap_format) {
  return love_text(r, BITMAP->rgba ? "rgba8" : "la8");
}

const unsigned char *love_glyph_bytes(ZxValue value, size_t *size) {
  ZrGlyph *g = zx_userdata_data(value, &bitmap_class);
  if (!g) {
    return NULL;
  }
  *size = g->length;
  return g->pixels;
}

LOVE_NATIVE(bitmap_bytes) {
  ZrGlyph *g = BITMAP;
  return zx_byte_string(r, (const char *)g->pixels, g->length);
}

LOVE_NATIVE(bitmap_metrics) {
  ZrGlyph *g = BITMAP;
  return love_values(r, (ZxValue[]){zx_number(g->width), zx_number(g->height)}, 2);
}

LOVE_NATIVE(bitmap_bearing) {
  ZrGlyph *g = BITMAP;
  return love_values(r, (ZxValue[]){zx_number(g->x), zx_number(g->y)}, 2);
}

LOVE_NATIVE(bitmap_bounds) {
  ZrGlyph *g = BITMAP;
  return love_values(r,
                     (ZxValue[]){zx_number(g->x), zx_number(g->y - g->height),
                                 zx_number(g->width), zx_number(g->height)},
                     4);
}

static ZrGlyph *copy_glyph(const ZrGlyph *source) {
  size_t size = sizeof *source + source->length;
  ZrGlyph *copy = malloc(size);
  if (!copy) {
    zx_error("out of memory");
  }
  return memcpy(copy, source, size);
}

LOVE_NATIVE_VALUES(bitmap_clone);
static const LoveFunction bitmap_methods[] = {
    {"GlyphData", "clone", bitmap_clone},
    {"GlyphData", "getAdvance", bitmap_advance},
    {"GlyphData", "getWidth", bitmap_width},
    {"GlyphData", "getHeight", bitmap_height},
    {"GlyphData", "getDimensions", bitmap_metrics},
    {"GlyphData", "getGlyph", bitmap_code},
    {"GlyphData", "getGlyphString", bitmap_char},
    {"GlyphData", "getFormat", bitmap_format},
    {"GlyphData", "getSize", bitmap_size},
    {"GlyphData", "getString", bitmap_bytes},
    {"GlyphData", "getBearing", bitmap_bearing},
    {"GlyphData", "getBoundingBox", bitmap_bounds},
    {NULL, NULL, NULL}};

LOVE_NATIVE(bitmap_clone) {
  return love_object(r, &bitmap_class, copy_glyph(BITMAP), "GlyphData", bitmap_methods);
}

LOVE_NATIVE(new_bitmap) {
  LoveFont *f = RASTER;
  int code = codepoint_argument(r, args, n, 1);
  if (code >= 0xd800 && code <= 0xdfff) {
    zx_error("Invalid codepoint");
  }
  ZrGlyph *g = NULL;
  if (f->bitmap.count) {
    unsigned index = font_index(f, code);
    if (index) {
      g = copy_glyph(f->bitmap.glyphs[index - 1]);
    } else {
      g = calloc(1, sizeof *g);
      if (g) {
        g->code = code;
        g->rgba = 1;
      }
    }
  } else {
#if !defined(__ANDROID__) && !defined(_WIN32)
    if (f->hinted.face) {
      g = zr_hinted_glyph(&f->hinted, code);
    } else
#endif
      g = zr_glyph(&f->face, f->scale, code);
  }
  if (!g) {
    zx_error("Could not rasterize glyph");
  }
  return love_object(r, &bitmap_class, g, "GlyphData", bitmap_methods);
}

LOVE_NATIVE(raster_count) {
  LoveFont *f = RASTER;
  return zx_number(f->bitmap.count ? (int)f->bitmap.count : f->face.numGlyphs);
}

LOVE_NATIVE(raster_height) {
  return zx_number(RASTER->height);
}

LOVE_NATIVE(raster_ascent) {
  return zx_number(RASTER->ascent);
}

LOVE_NATIVE(raster_descent) {
  return zx_number(RASTER->descent);
}

LOVE_NATIVE(raster_advance) {
  LoveFont *f = RASTER;
  if (f->bitmap.count) {
    return zx_number(f->bitmap.advance);
  }
  const unsigned char *p = f->face.data + f->face.hhea + 10;
  return zx_number(lroundf((p[0] * 256 + p[1]) * f->scale));
}

LOVE_NATIVE(raster_has) {
  LoveFont *f = RASTER;
  for (size_t i = 1; i < n; i++) {
    if (args[i].type == ZX_NUMBER) {
      if (!font_index(f, codepoint_argument(r, args, n, i))) {
        return zx_boolean(0);
      }
      continue;
    }
    size_t length;
    char *text = love_string(r, args, n, i, &length, "hasGlyphs");
    for (size_t at = 0; at < length;) {
      if (!font_index(f, (int)next_codepoint(text, length, &at))) {
        free(text);
        return zx_boolean(0);
      }
    }
    free(text);
  }
  return zx_boolean(n > 1);
}

static const LoveFunction raster_methods[] = {
    {"Rasterizer", "getAdvance", raster_advance},
    {"Rasterizer", "getHeight", raster_height},
    {"Rasterizer", "getLineHeight", raster_height},
    {"Rasterizer", "getAscent", raster_ascent},
    {"Rasterizer", "getDescent", raster_descent},
    {"Rasterizer", "getGlyphCount", raster_count},
    {"Rasterizer", "getGlyphData", new_bitmap},
    {"Rasterizer", "hasGlyphs", raster_has},
    {NULL, NULL, NULL}};

LOVE_NATIVE(new_raster) {
  size_t at = love_argument(args, n, 0).type == ZX_NUMBER ? 1 : 2;
#if defined(__ANDROID__) || defined(_WIN32)
  if (!love_is_nil(love_argument(args, n, at))) {
    zx_error("Font hinting unavailable on this host");
  }
  LoveFont *f = load_font(r, args, n, "newRasterizer");
#else
  int hint = FT_LOAD_TARGET_NORMAL;
  if (!love_is_nil(love_argument(args, n, at))) {
    char *mode = love_string(r, args, n, at, NULL, "hinting mode");
    if (!strcmp(mode, "mono")) {
      hint = FT_LOAD_TARGET_MONO | FT_LOAD_MONOCHROME;
    } else if (!strcmp(mode, "light")) {
      hint = FT_LOAD_TARGET_LIGHT;
    } else if (!strcmp(mode, "none")) {
      hint = FT_LOAD_NO_HINTING;
    } else if (strcmp(mode, "normal")) {
      free(mode);
      zx_error("Invalid font hinting mode");
    }
    free(mode);
  }
  double scale =
      love_optional(r, args, n, at + 1, love_graphics_dpi(), "newRasterizer");
  if (!(scale > 0 && scale < 65536)) {
    zx_error("Invalid DPI scale");
  }
  LoveFont *f = load_font(r, args, n, "newRasterizer");
  if (!zr_hinted_init(&f->hinted, f->file, f->file_length,
                      (unsigned)fmax(1, round(f->size * scale)), hint)) {
    font_finalize(f);
    zx_error("Cannot initialize font face");
  }
#endif
  return love_object(r, &raster_class, f, "Rasterizer", raster_methods);
}

#include "bitmap_loader.h"
#undef BITMAP
#undef RASTER

/* Retained text keeps layout and glyph references independent of GPU batches. */
typedef struct {
  char *bytes;
  size_t length;
  double limit;
  LoveColor color;
  LoveMatrix transform;
  int align;
  Lines lines;
  float width, height;
} TextRun;

typedef struct {
  ZxValue font;
  TextRun *runs;
  size_t count, capacity;
} Text;

static const char *const alignments[] = {"left", "center", "right", "justify"};

static void layout_run(TextRun *run, LoveFont *f) {
  free(run->lines.items);
  run->width = 0;
  run->lines = wrap(f, run->bytes, run->length, run->limit);
  for (size_t i = 0; i < run->lines.count; i++) {
    run->width = fmaxf(run->width, run->lines.items[i].width);
  }
  run->width = roundf(run->width);
  run->height = roundf(run->lines.count * advance_y(f));
}

static void text_clear(Text *t) {
  while (t->count) {
    TextRun *run = &t->runs[--t->count];
    free(run->bytes);
    free(run->lines.items);
  }
}

static void text_free(void *data) {
  Text *t = data;
  text_clear(t);
  free(t->runs);
  free(t);
}

static void text_trace(void *data, void (*mark)(ZxValue)) {
  mark(((Text *)data)->font);
}

static const ZxClass text_class = {
    .name = "Text", .finalize = text_free, .trace = text_trace};
#define TEXT ((Text *)love_check(args, n, 0, &text_class, "Text"))

static ZxValue store_run(ZxRuntime *r, Text *t, const ZxValue *args, size_t n,
                         int append, int formatted) {
  TextRun run = {
      .limit = INFINITY, .color = {1, 1, 1, 1}, .transform = {1, 0, 0, 1, 0, 0}};
  if (formatted) {
    run.limit = love_number(r, args, n, 1, "Text");
    char *align = love_string(r, args, n, 2, NULL, "Text");
    while (run.align < 4 && strcmp(alignments[run.align], align)) {
      run.align++;
    }
    free(align);
    if (run.align == 4) {
      zx_error("Unknown alignment");
    }
  }
  if (append) {
    run.transform = love_local_matrix(r, args, n, formatted ? 3 : 1);
  }
  run.bytes = text_argument(r, args, n, &run.length, &run.color, "Text");
  if (!append) {
    text_clear(t);
  }
  TextRun *runs = zm_reserve(t->runs, &t->capacity, t->count + 1, sizeof(*runs));
  if (!runs) {
    free(run.bytes);
    zx_error("out of memory");
  }
  t->runs = runs;
  t->runs[t->count++] = run;
  layout_run(&t->runs[t->count - 1], zx_userdata_data(t->font, &love_font_class));
  return append ? zx_number(t->count) : love_nothing(r);
}

LOVE_NATIVE(text_add) {
  Text *t = TEXT;
  return store_run(r, t, args + 1, n - 1, 1, 0);
}

LOVE_NATIVE(text_addf) {
  Text *t = TEXT;
  return store_run(r, t, args + 1, n - 1, 1, 1);
}

LOVE_NATIVE(text_set) {
  Text *t = TEXT;
  return store_run(r, t, args + 1, n - 1, 0, 0);
}

LOVE_NATIVE(text_setf) {
  Text *t = TEXT;
  return store_run(r, t, args + 1, n - 1, 0, 1);
}

LOVE_NATIVE(clear_text) {
  text_clear(TEXT);
  return love_nothing(r);
}

LOVE_NATIVE(text_font) {
  return TEXT->font;
}

LOVE_NATIVE(text_set_font) {
  Text *t = TEXT;
  LoveFont *font = love_check(args, n, 1, &love_font_class, "setFont");
  t->font = args[1];
  for (size_t i = 0; i < t->count; i++) {
    layout_run(t->runs + i, font);
  }
  return love_nothing(r);
}

static TextRun *text_run(ZxRuntime *r, const ZxValue *args, size_t n) {
  Text *t = TEXT;
  double index = love_optional(r, args, n, 1, t->count, "Text");
  if (!t->count) {
    return NULL;
  }
  if (!(index >= 1 && index <= t->count && floor(index) == index)) {
    zx_error("Invalid text index");
  }
  return &t->runs[(size_t)index - 1];
}

LOVE_NATIVE(text_width) {
  TextRun *run = text_run(r, args, n);
  return zx_number(run ? run->width : 0);
}

LOVE_NATIVE(text_height) {
  TextRun *run = text_run(r, args, n);
  return zx_number(run ? run->height : 0);
}

LOVE_NATIVE(text_dimensions) {
  TextRun *run = text_run(r, args, n);
  return love_values(
      r, (ZxValue[]){zx_number(run ? run->width : 0), zx_number(run ? run->height : 0)},
      2);
}

#undef TEXT
static const LoveFunction text_methods[] = {{"Text", "add", text_add},
                                            {"Text", "addf", text_addf},
                                            {"Text", "set", text_set},
                                            {"Text", "setf", text_setf},
                                            {"Text", "clear", clear_text},
                                            {"Text", "getWidth", text_width},
                                            {"Text", "getHeight", text_height},
                                            {"Text", "getDimensions", text_dimensions},
                                            {"Text", "getFont", text_font},
                                            {"Text", "setFont", text_set_font},
                                            {NULL, NULL, NULL}};

LOVE_NATIVE(new_text) {
  love_check(args, n, 0, &love_font_class, "newText");
  Text *t = calloc(1, sizeof(*t));
  if (!t) {
    zx_error("out of memory");
  }
  t->font = args[0];
  ZxValue value = love_object(r, &text_class, t, "Text", text_methods);
  if (!love_is_nil(love_argument(args, n, 1))) {
    ZxRoots roots = {r->roots, &value, 1};
    r->roots = &roots;
    store_run(r, t, args + 1, n - 1, 0, 0);
    r->roots = roots.parent;
  }
  return value;
}

int love_draw_text(ZxValue value, LoveMatrix matrix, LoveColor tint) {
  Text *t = zx_userdata_data(value, &text_class);
  if (!t) {
    return 0;
  }
  LoveFont *f = zx_userdata_data(t->font, &love_font_class);
  for (size_t i = 0; i < t->count; i++) {
    TextRun *run = &t->runs[i];
    draw_layout(f, run->bytes, run->lines, run->limit, alignments[run->align],
                zm_concat(matrix, run->transform), zm_tint(tint, run->color));
  }
  return 1;
}

const LoveFunction love_font_functions[] = {
    {"graphics", "newText", new_text},
    {"font", "newImageRasterizer", new_image_raster},
    {"font", "newBMFontRasterizer", new_bm_raster},
    {"graphics", "newImageFont", new_image_font},
    {"font", "newRasterizer", new_raster},
    {"font", "newTrueTypeRasterizer", new_raster},
    {"font", "newGlyphData", new_bitmap},
    {"graphics", "newFont", new_font},
    {"graphics", "setFont", set_font},
    {"graphics", "setNewFont", set_new_font},
    {"graphics", "getFont", get_font},
    {"graphics", "print", print},
    {"graphics", "printf", print_formatted},
    {"font", "newFont", new_font},
    {NULL, NULL, NULL}};
