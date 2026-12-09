#include "love_ui.h"
#include "ui/text_input.h"
#include "ui/text_layout.h"

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* Paints a laid-out Tao scene with love's renderer. Rounded shapes and box
   shadows are coverage masks rendered once per size, as the X11 host does,
   so their edges are antialiased without multisampling. */

enum { MASKS = 96, IMAGES = 64, MASK_BYTES = 24 * 1024 * 1024 };

typedef struct {
  int kind, width, height, radius, line, blur, spread, dx, dy, pad;
  LoveTexture texture;
  uint64_t used;
  size_t bytes;
} Mask;

typedef struct {
  const unsigned char *bytes;
  size_t length;
  unsigned long tint;
  int tinted, failed;
  LoveTexture texture;
  uint64_t used;
} Picture;

static Mask masks[MASKS];
static Picture pictures[IMAGES];
static size_t mask_bytes;
static uint64_t clock_value;
static int origin_x, origin_y;

static LoveColor rgb(unsigned long color) {
  float alpha = (float)style_background_alpha(color) / 255.0f;
  return (LoveColor){(float)((color >> 16) & 255) / 255.0f,
                     (float)((color >> 8) & 255) / 255.0f,
                     (float)(color & 255) / 255.0f, alpha};
}

static LoveColor argb(unsigned int color) {
  return (LoveColor){(float)((color >> 16) & 255) / 255.0f,
                     (float)((color >> 8) & 255) / 255.0f,
                     (float)(color & 255) / 255.0f, (float)(color >> 24) / 255.0f};
}

static void quad(const LoveTexture *texture, float x, float y, float w, float h,
                 float u0, float v0, float u1, float v1, LoveColor color) {
  float xy[] = {x, y, x + w, y, x + w, y + h, x, y, x + w, y + h, x, y + h};
  float uv[] = {u0, v0, u1, v0, u1, v1, u0, v0, u1, v1, u0, v1};
  love_graphics_mesh(texture, xy, uv, 6, color);
}

static void fill(int x, int y, int w, int h, LoveColor color) {
  if (w > 0 && h > 0 && color.a > 0) {
    quad(NULL, (float)(origin_x + x), (float)(origin_y + y), (float)w, (float)h, 0, 0,
         0, 0, color);
  }
}

/* Coverage of a rounded rectangle at a point, from four by four samples. */
static float rounded_coverage(float x, float y, float w, float h, float r) {
  if (r > w / 2) {
    r = w / 2;
  }
  if (r > h / 2) {
    r = h / 2;
  }
  int inside = 0;
  for (int sy = 0; sy < 4; sy++) {
    for (int sx = 0; sx < 4; sx++) {
      float px = x + (sx + 0.5f) / 4, py = y + (sy + 0.5f) / 4;
      if (px < 0 || py < 0 || px >= w || py >= h) {
        continue;
      }
      float dx = px < r ? r - px : px > w - r ? px - (w - r) : 0;
      float dy = py < r ? r - py : py > h - r ? py - (h - r) : 0;
      inside += dx * dx + dy * dy <= r * r;
    }
  }
  return (float)inside / 16.0f;
}

static void blur_axis(const unsigned char *in, unsigned char *out, int w, int h,
                      int radius, int vertical) {
  int rows = vertical ? w : h, columns = vertical ? h : w;
  int step = vertical ? w : 1, row_step = vertical ? 1 : w, diameter = 2 * radius + 1;
  for (int row = 0; row < rows; row++) {
    int base = row * row_step, sum = 0;
    for (int x = 0; x <= radius && x < columns; x++) {
      sum += in[base + x * step];
    }
    for (int x = 0; x < columns; x++) {
      out[base + x * step] = (unsigned char)((sum + diameter / 2) / diameter);
      if (x - radius >= 0) {
        sum -= in[base + (x - radius) * step];
      }
      if (x + radius + 1 < columns) {
        sum += in[base + (x + radius + 1) * step];
      }
    }
  }
}

static Mask *mask_slot(size_t size) {
  Mask *slot = NULL;
  for (int i = 0; i < MASKS; i++) {
    if (!masks[i].texture.id) {
      slot = &masks[i];
      break;
    }
  }
  while (!slot || mask_bytes + size > MASK_BYTES) {
    Mask *oldest = NULL;
    for (int i = 0; i < MASKS; i++) {
      if (masks[i].texture.id && (!oldest || masks[i].used < oldest->used)) {
        oldest = &masks[i];
      }
    }
    if (!oldest) {
      zx_error("love.ui: cannot cache a shape mask");
    }
    love_texture_destroy(&oldest->texture);
    mask_bytes -= oldest->bytes;
    *oldest = (Mask){0};
    if (!slot) {
      slot = oldest;
    }
  }
  return slot;
}

static Mask *mask_texture(Mask key, unsigned char *alpha, int mw, int mh) {
  size_t size = (size_t)mw * (size_t)mh;
  unsigned char *rgba = malloc(size * 4);
  if (!rgba) {
    zx_error("out of memory");
  }
  for (size_t i = 0; i < size; i++) {
    rgba[i * 4] = rgba[i * 4 + 1] = rgba[i * 4 + 2] = 255;
    rgba[i * 4 + 3] = alpha[i];
  }
  Mask *slot = mask_slot(size * 4);
  *slot = key;
  slot->texture = love_texture_create(mw, mh, rgba, 1);
  slot->bytes = size * 4;
  slot->used = ++clock_value;
  mask_bytes += slot->bytes;
  free(rgba);
  return slot;
}

static Mask *find_mask(const Mask *key) {
  for (int i = 0; i < MASKS; i++) {
    Mask *m = &masks[i];
    if (m->texture.id && m->kind == key->kind && m->width == key->width &&
        m->height == key->height && m->radius == key->radius && m->line == key->line &&
        m->blur == key->blur && m->spread == key->spread && m->dx == key->dx &&
        m->dy == key->dy) {
      m->used = ++clock_value;
      return m;
    }
  }
  return NULL;
}

/* A filled rounded rectangle, or its border LINE units wide, rendered at the
   display's pixel density so its edges stay sharp. */
static Mask *shape_mask(int w, int h, int radius, int line) {
  Mask key = {
      .kind = line ? 2 : 1, .width = w, .height = h, .radius = radius, .line = line};
  Mask *found = find_mask(&key);
  if (found) {
    return found;
  }
  float dpi = love_graphics_dpi();
  int pw = (int)lroundf((float)w * dpi), ph = (int)lroundf((float)h * dpi);
  float pr = (float)radius * dpi, pl = (float)line * dpi;
  if (pw <= 0 || ph <= 0 || (size_t)pw * (size_t)ph > 4096u * 4096u) {
    zx_error("love.ui: a rounded shape exceeds 4096 by 4096 pixels");
  }
  unsigned char *alpha = malloc((size_t)pw * (size_t)ph);
  if (!alpha) {
    zx_error("out of memory");
  }
  float inner_radius = pr - pl > 0 ? pr - pl : 0;
  for (int y = 0; y < ph; y++) {
    for (int x = 0; x < pw; x++) {
      float cover = rounded_coverage((float)x, (float)y, (float)pw, (float)ph, pr);
      if (line) {
        cover -= rounded_coverage((float)x - pl, (float)y - pl, (float)pw - 2 * pl,
                                  (float)ph - 2 * pl, inner_radius);
        cover = cover < 0 ? 0 : cover;
      }
      alpha[(size_t)y * (size_t)pw + (size_t)x] = (unsigned char)(cover * 255 + 0.5f);
    }
  }
  Mask *made = mask_texture(key, alpha, pw, ph);
  free(alpha);
  return made;
}

static void round_rect(int x, int y, int w, int h, int radius, int line,
                       LoveColor color) {
  if (w <= 0 || h <= 0 || color.a <= 0) {
    return;
  }
  if (radius <= 0 && !line) {
    fill(x, y, w, h, color);
    return;
  }
  if (radius <= 0) {
    fill(x, y, w, line, color);
    fill(x, y + h - line, w, line, color);
    fill(x, y + line, line, h - 2 * line, color);
    fill(x + w - line, y + line, line, h - 2 * line, color);
    return;
  }
  Mask *m = shape_mask(w, h, radius, line);
  quad(&m->texture, (float)(origin_x + x), (float)(origin_y + y), (float)w, (float)h, 0,
       0, 1, 1, color);
}

/* Outer box shadows: a blurred mask with the element's own shape removed,
   three box passes approximating CSS's Gaussian blur of two sigma. */
static Mask *shadow_mask(int w, int h, int radius, const BoxShadow *s) {
  Mask key = {.kind = 3,
              .width = w,
              .height = h,
              .radius = radius,
              .blur = s->blur,
              .spread = s->spread,
              .dx = s->x,
              .dy = s->y};
  Mask *found = find_mask(&key);
  if (found) {
    return found;
  }
  float dpi = love_graphics_dpi();
  int pw = (int)lroundf((float)w * dpi), ph = (int)lroundf((float)h * dpi);
  float pr = (float)radius * dpi, spread = (float)s->spread * dpi;
  int dx = (int)lroundf((float)s->x * dpi), dy = (int)lroundf((float)s->y * dpi);
  int box_radius = (int)ceilf((float)s->blur * dpi * .5f);
  int pad = 3 * box_radius + (int)ceilf(fabsf(spread)) + 2;
  int mw = pw + 2 * pad, mh = ph + 2 * pad;
  if (mw <= 0 || mh <= 0 || (size_t)mw * (size_t)mh > 8u * 1024u * 1024u) {
    zx_error("love.ui: a shadow mask exceeds 8 MiB");
  }
  size_t size = (size_t)mw * (size_t)mh;
  unsigned char *alpha = calloc(size, 1), *scratch = malloc(size);
  if (!alpha || !scratch) {
    zx_error("out of memory");
  }
  float outer = fmaxf(0, pr + spread);
  for (int y = 0; y < mh; y++) {
    for (int x = 0; x < mw; x++) {
      float cover =
          rounded_coverage((float)(x - pad) + spread, (float)(y - pad) + spread,
                           (float)pw + 2 * spread, (float)ph + 2 * spread, outer);
      alpha[(size_t)y * (size_t)mw + (size_t)x] = (unsigned char)(cover * 255 + 0.5f);
    }
  }
  if (box_radius) {
    for (int i = 0; i < 3; i++) {
      blur_axis(alpha, scratch, mw, mh, box_radius, 0);
      blur_axis(scratch, alpha, mw, mh, box_radius, 1);
    }
  }
  for (int y = 0; y < ph; y++) {
    for (int x = 0; x < pw; x++) {
      float cover = rounded_coverage((float)x, (float)y, (float)pw, (float)ph, pr);
      int px = x + pad - dx, py = y + pad - dy;
      if (px >= 0 && py >= 0 && px < mw && py < mh) {
        unsigned char *at = &alpha[(size_t)py * (size_t)mw + (size_t)px];
        *at = (unsigned char)((float)*at * (1 - cover) + 0.5f);
      }
    }
  }
  free(scratch);
  key.pad = pad;
  Mask *made = mask_texture(key, alpha, mw, mh);
  free(alpha);
  return made;
}

static void shadows(const BoxShadows *list, int x, int y, int w, int h, int radius) {
  for (int i = list->count - 1; i >= 0; i--) {
    const BoxShadow *s = &list->layers[i];
    if (!(s->color >> 24) || w <= 0 || h <= 0) {
      continue;
    }
    Mask *m = shadow_mask(w, h, radius, s);
    float dpi = love_graphics_dpi(), pad = (float)m->pad / dpi;
    quad(&m->texture, (float)(origin_x + x + s->x) - pad,
         (float)(origin_y + y + s->y) - pad, (float)m->texture.width / dpi,
         (float)m->texture.height / dpi, 0, 0, 1, 1, argb(s->color));
  }
}

static void box(int x, int y, int w, int h, unsigned long color, int radius, int border,
                unsigned long border_color, const BoxShadows *list) {
  if (list) {
    shadows(list, x, y, w, h, radius);
  }
  if (color != STYLE_TRANSPARENT) {
    round_rect(x, y, w, h, radius, 0, rgb(color));
  }
  if (border && border_color != STYLE_TRANSPARENT) {
    round_rect(x, y, w, h, radius, border, rgb(border_color));
  }
}

/* Native controls follow the scene's own colors: an outlined field, a
   filled or outlined button, and Material check boxes and radio buttons. */
static void appearance(AppAppearance look, int x, int y, int w, int h,
                       unsigned long color, unsigned long border, unsigned long *text) {
  int hovered = look.state & 1, pressed = look.state & 2, focused = look.state & 4;
  int disabled = look.state & 16, checked = look.state & 64;
  LoveColor accent = rgb(border != STYLE_TRANSPARENT ? border : 0x3f51b5);
  LoveColor surface = rgb(color != STYLE_TRANSPARENT ? color : 0xffffff);
  if (disabled) {
    accent.a *= 0.38f;
    surface.a *= 0.38f;
  }
  switch (look.kind) {
  case AppNativePrimaryButton:
    round_rect(x, y, w, h, 4, 0, accent);
    if (hovered || pressed) {
      round_rect(x, y, w, h, 4, 0, (LoveColor){1, 1, 1, pressed ? 0.24f : 0.08f});
    }
    if (text) {
      *text = 0xffffff;
    }
    break;
  case AppNativeButton:
  case AppNativeFlatButton:
    if (look.kind == AppNativeButton) {
      round_rect(x, y, w, h, 4, 1, accent);
    }
    if (hovered || pressed) {
      LoveColor wash = accent;
      wash.a = pressed ? 0.16f : 0.08f;
      round_rect(x, y, w, h, 4, 0, wash);
    }
    break;
  case AppNativeEntry:
  case AppNativeSelect:
    round_rect(x, y, w, h, 4, 0, surface);
    round_rect(x, y, w, h, 4, focused ? 2 : 1,
               focused ? accent : (LoveColor){0, 0, 0, disabled ? 0.12f : 0.38f});
    if (look.kind == AppNativeSelect) {
      float cx = (float)(origin_x + x + w - 16), cy = (float)(origin_y + y + h / 2);
      float xy[] = {cx - 5, cy - 2, cx + 5, cy - 2, cx, cy + 3};
      love_graphics_mesh(NULL, xy, NULL, 3, (LoveColor){0, 0, 0, 0.54f});
    }
    break;
  case AppNativeCheck:
    if (checked) {
      round_rect(x, y, w, h, 2, 0, accent);
      float s = (float)(w < h ? w : h) / 18.0f;
      float ox = (float)(origin_x + x), oy = (float)(origin_y + y);
      float xy[] = {ox + 3.5f * s, oy + 9 * s,     ox + 7 * s,     oy + 12.5f * s,
                    ox + 7 * s,    oy + 15 * s,    ox + 3.5f * s,  oy + 9 * s,
                    ox + 7 * s,    oy + 15 * s,    ox + 2 * s,     oy + 10.5f * s,
                    ox + 7 * s,    oy + 12.5f * s, ox + 14.5f * s, oy + 5 * s,
                    ox + 16 * s,   oy + 6.5f * s,  ox + 7 * s,     oy + 12.5f * s,
                    ox + 16 * s,   oy + 6.5f * s,  ox + 7 * s,     oy + 15 * s};
      love_graphics_mesh(NULL, xy, NULL, 12, (LoveColor){1, 1, 1, 1});
    } else {
      round_rect(x, y, w, h, 2, 2, (LoveColor){0, 0, 0, disabled ? 0.26f : 0.54f});
    }
    break;
  case AppNativeRadio: {
    int d = w < h ? w : h;
    round_rect(x, y, d, d, d / 2, 2,
               checked ? accent : (LoveColor){0, 0, 0, disabled ? 0.26f : 0.54f});
    if (checked) {
      int inset = d / 4;
      round_rect(x + inset, y + inset, d - 2 * inset, d - 2 * inset,
                 (d - 2 * inset) / 2, 0, accent);
    }
    break;
  }
  default:
    break;
  }
}

static void text_at(LoveFont *font, const char *text, float x, float top, float spacing,
                    unsigned long color) {
  love_font_draw(font, text, strlen(text), (float)origin_x + x, (float)origin_y + top,
                 spacing, rgb(color));
}

/* Images decode once per byte source and tint; tinted icons keep their alpha
   and take the tint's color. */
static Picture *picture(const AppImage *source) {
  AppImage image = *source;
  if (!app_load_image(&image)) {
    return NULL;
  }
  unsigned long tint = image.tinted ? image.tint : 0;
  for (int i = 0; i < IMAGES; i++) {
    Picture *p = &pictures[i];
    if ((p->texture.id || p->failed) && p->bytes == image.bytes &&
        p->length == image.length && p->tinted == image.tinted && p->tint == tint) {
      p->used = ++clock_value;
      return p->failed ? NULL : p;
    }
  }
  Picture *slot = &pictures[0];
  for (int i = 0; i < IMAGES; i++) {
    if (!pictures[i].texture.id && !pictures[i].failed) {
      slot = &pictures[i];
      break;
    }
    if (pictures[i].used < slot->used) {
      slot = &pictures[i];
    }
  }
  love_texture_destroy(&slot->texture);
  *slot = (Picture){.bytes = image.bytes,
                    .length = image.length,
                    .tint = tint,
                    .tinted = image.tinted,
                    .used = ++clock_value};
  int width, height;
  unsigned char *pixels = love_image_decode(image.bytes, image.length, &width, &height);
  app_image_result(&image, pixels != NULL);
  if (!pixels) {
    slot->failed = 1;
    return NULL;
  }
  if (image.tinted) {
    for (size_t i = 0; i < (size_t)width * (size_t)height; i++) {
      pixels[i * 4] = (unsigned char)((tint >> 16) & 255);
      pixels[i * 4 + 1] = (unsigned char)((tint >> 8) & 255);
      pixels[i * 4 + 2] = (unsigned char)(tint & 255);
    }
  }
  slot->texture = love_texture_create(width, height, pixels, 0);
  free(pixels);
  return slot;
}

/* Rounded images are drawn as a textured outline with a one-pixel fringe
   fading to transparent, which antialiases the curve. */
static void rounded_image(const LoveTexture *texture, float x, float y, float w,
                          float h, float radius, float u0, float v0, float u1,
                          float v1) {
  radius = fminf(radius, fminf(w, h) / 2);
  float fringe = 0.5f / love_graphics_dpi();
  int steps = radius > 24 ? 16 : 8;
  int count = steps * 4;
  float ring[2][64 * 2];
  for (int corner = 0, at = 0; corner < 4; corner++) {
    float cx = corner == 0 || corner == 3 ? x + radius : x + w - radius;
    float cy = corner < 2 ? y + radius : y + h - radius;
    float start = (float)M_PI * (1.0f + 0.5f * (float)corner);
    for (int i = 0; i < steps; i++, at++) {
      float angle = start + (float)M_PI * 0.5f * (float)i / (float)(steps - 1);
      float dx = cosf(angle), dy = sinf(angle);
      ring[0][at * 2] = cx + dx * (radius - fringe);
      ring[0][at * 2 + 1] = cy + dy * (radius - fringe);
      ring[1][at * 2] = cx + dx * (radius + fringe);
      ring[1][at * 2 + 1] = cy + dy * (radius + fringe);
    }
  }
  float xy[64 * 9 * 2], uv[64 * 9 * 2], alpha[64 * 9];
  int n = 0;
#define POINT(px, py, a)                                                               \
  do {                                                                                 \
    xy[n * 2] = (px);                                                                  \
    xy[n * 2 + 1] = (py);                                                              \
    uv[n * 2] = u0 + (u1 - u0) * (((px) - x) / w);                                     \
    uv[n * 2 + 1] = v0 + (v1 - v0) * (((py) - y) / h);                                 \
    alpha[n++] = (a);                                                                  \
  } while (0)
  for (int i = 0; i < count; i++) {
    int j = (i + 1) % count;
    POINT(x + w / 2, y + h / 2, 1);
    POINT(ring[0][i * 2], ring[0][i * 2 + 1], 1);
    POINT(ring[0][j * 2], ring[0][j * 2 + 1], 1);
    POINT(ring[0][i * 2], ring[0][i * 2 + 1], 1);
    POINT(ring[1][i * 2], ring[1][i * 2 + 1], 0);
    POINT(ring[1][j * 2], ring[1][j * 2 + 1], 0);
    POINT(ring[0][i * 2], ring[0][i * 2 + 1], 1);
    POINT(ring[1][j * 2], ring[1][j * 2 + 1], 0);
    POINT(ring[0][j * 2], ring[0][j * 2 + 1], 1);
  }
#undef POINT
  love_graphics_mesh_alpha(texture, xy, uv, alpha, (size_t)n, (LoveColor){1, 1, 1, 1});
}

static void image(const AppImage *source) {
  if (source->scene3d) {
    zx_error("love.ui: 3D scenes are not supported in love games");
  }
  if (source->svg) {
    zx_error("love.ui: SVG images are not supported in love games");
  }
  Picture *p = picture(source);
  if (!p || source->w <= 0 || source->h <= 0) {
    return;
  }
  float tw = (float)p->texture.width, th = (float)p->texture.height;
  float u0 = 0, v0 = 0, u1 = 1, v1 = 1;
  if (source->sw > 0 && source->sh > 0) {
    u0 = (float)source->sx / tw;
    v0 = (float)source->sy / th;
    u1 = (float)(source->sx + source->sw) / tw;
    v1 = (float)(source->sy + source->sh) / th;
  }
  float x = (float)(origin_x + source->x), y = (float)(origin_y + source->y);
  if (source->radius > 0) {
    rounded_image(&p->texture, x, y, (float)source->w, (float)source->h,
                  (float)source->radius, u0, v0, u1, v1);
  } else {
    quad(&p->texture, x, y, (float)source->w, (float)source->h, u0, v0, u1, v1,
         (LoveColor){1, 1, 1, 1});
  }
}

static void clip_to(AppClip area, int width, int height) {
  int left = area.x > 0 ? area.x : 0, top = area.y > 0 ? area.y : 0;
  int right = area.x + area.w < width ? area.x + area.w : width;
  int bottom = area.y + area.h < height ? area.y + area.h : height;
  int rect[] = {origin_x + left, origin_y + top, right > left ? right - left : 0,
                bottom > top ? bottom - top : 0};
  int saved[4];
  love_graphics_clip(rect, saved);
}

static void editor(const AppEditor *e, int width, int height) {
  LoveFont *font = love_ui_font(e->font, e->size, e->weight, e->italic);
  int ascent, descent;
  love_font_metrics(font, &ascent, &descent);
  int font_height = ascent + descent;
  int inner_w = e->w - e->padding_left - e->padding_right;
  int inner_h = e->h - e->padding_top - e->padding_bottom;
  inner_w = inner_w < 1 ? 1 : inner_w;
  inner_h = inner_h < 1 ? 1 : inner_h;
  int line_height = e->line_height > 0 ? e->line_height : font_height;
  int x = e->x + e->padding_left - e->scroll;
  int y = e->y + e->padding_top;
  y += e->multiline ? -e->scroll_y : (inner_h - font_height) / 2;
  AppClip area = {e->x + e->padding_left, e->y + e->padding_top, inner_w, inner_h};
  if (e->clipped) {
    area = app_clip_intersect(area, e->clip);
  }
  if (area.w <= 0 || area.h <= 0) {
    return;
  }
  clip_to(area, width, height);
  if (*e->text && style_background_alpha(e->bg) == 255) {
    fill(area.x, area.y, area.w, area.h, rgb(e->bg));
  }
  TextLayout layout;
  text_layout_init(
      &layout, e->text, inner_w, e->multiline,
      (TextFont){e->font, e->size, e->weight, e->italic, e->letter_spacing});
  size_t low = e->cursor < e->anchor ? e->cursor : e->anchor;
  size_t high = e->cursor > e->anchor ? e->cursor : e->anchor;
  for (size_t i = 0; i < layout.count; i++) {
    TextLine line = layout.lines[i];
    int top =
        y + (int)i * line_height + (e->multiline ? (line_height - font_height) / 2 : 0);
    if (top + font_height <= area.y || top >= area.y + area.h) {
      continue;
    }
    size_t a = low > line.start ? low : line.start;
    size_t b = high < line.end ? high : line.end;
    int selected = high > line.start && low < line.next;
    if (selected) {
      a = a > line.end ? line.end : a;
      b = b < a ? a : b;
      int left = text_layout_width(&layout, line.start, a);
      int right = text_layout_width(&layout, line.start, b);
      if (high > line.end && line.next > line.end) {
        right += 3;
      }
      if (e->selection_bg != STYLE_TRANSPARENT) {
        fill(x + left, top, right - left, font_height, rgb(e->selection_bg));
      }
    }
    love_font_draw(font, e->text + line.start, line.end - line.start,
                   (float)(origin_x + x), (float)(origin_y + top), e->letter_spacing,
                   rgb(e->color));
    if (selected && b > a) {
      int left = text_layout_width(&layout, line.start, a);
      love_font_draw(font, e->text + a, b - a, (float)(origin_x + x + left),
                     (float)(origin_y + top), e->letter_spacing,
                     rgb(e->selection_color));
    }
  }
  size_t row = text_layout_row(&layout, e->cursor, e->upstream);
  int caret = text_layout_width(&layout, layout.lines[row].start, e->cursor);
  int top =
      y + (int)row * line_height + (e->multiline ? (line_height - font_height) / 2 : 0);
  fill(x + caret, top, 1, font_height, rgb(e->color));
  text_layout_dispose(&layout);
}

void love_ui_paint(const App *a, int x, int y, int width, int height) {
  origin_x = x;
  origin_y = y;
  int saved[4];
  int had_clip = love_graphics_clip(NULL, saved);
  AppClip whole = {0, 0, width, height};
  clip_to(whole, width, height);
  int layers = 0;
  for (int at = 0; at < a->npaint; at++) {
    AppPaint command = a->paint[at];
    if (command.kind == PaintOpacityBegin) {
      love_graphics_layer_begin();
      layers++;
      continue;
    }
    if (command.kind == PaintOpacityEnd) {
      love_graphics_layer_end((float)command.index / 65535.0f);
      layers--;
      continue;
    }
    AppClip area = command.clipped ? app_clip_intersect(whole, command.clip) : whole;
    if (area.w <= 0 || area.h <= 0) {
      continue;
    }
    clip_to(area, width, height);
    int i = command.index;
    if (command.kind == PaintBackdrop) {
      unsigned paint = (unsigned)i;
      fill(0, 0, width, height,
           (LoveColor){(float)((paint >> 24) & 255) / 255.0f,
                       (float)((paint >> 16) & 255) / 255.0f,
                       (float)((paint >> 8) & 255) / 255.0f,
                       (float)(paint & 255) / 255.0f});
    } else if (command.kind == PaintRect) {
      const AppRect *r = &a->rect[i];
      if (r->appearance.kind) {
        appearance(r->appearance, r->x, r->y, r->w, r->h, r->color, r->border_color,
                   NULL);
      } else {
        box(r->x, r->y, r->w, r->h, r->color, r->radius, r->border, r->border_color,
            &r->shadows);
      }
    } else if (command.kind == PaintText) {
      const AppText *line = &a->text[i];
      if (line->clip_w > 0) {
        clip_to(app_clip_intersect(area, (AppClip){line->clip_x, line->clip_y,
                                                   line->clip_w, line->clip_h}),
                width, height);
      }
      char *masked = line->password ? text_input_mask(line->text) : NULL;
      LoveFont *font = love_ui_font(line->font, line->size, line->weight, line->italic);
      text_at(font, masked ? masked : line->text, (float)line->x, (float)line->y,
              line->letter_spacing, line->color);
      free(masked);
    } else if (command.kind == PaintButton) {
      const AppButton *b = &a->button[i];
      unsigned long foreground = b->foreground;
      if (b->appearance.kind) {
        appearance(b->appearance, b->x, b->y, b->w, b->h, b->color, b->border_color,
                   &foreground);
      } else {
        box(b->x, b->y, b->w, b->h, b->color, b->radius, b->border, b->border_color,
            &b->shadows);
      }
      if (b->label) {
        LoveFont *font = love_ui_font(b->font, b->size, b->weight, b->italic);
        int ascent, descent;
        love_font_metrics(font, &ascent, &descent);
        int tw = text_font_width(
            (TextFont){b->font, b->size, b->weight, b->italic, b->letter_spacing},
            b->label);
        int baseline = b->y + (b->h + ascent - descent) / 2;
        text_at(font, b->label, (float)(b->x + (b->w - tw) / 2),
                (float)(baseline - ascent), b->letter_spacing, foreground);
      }
    } else if (command.kind == PaintImage) {
      image(&a->image[i]);
    }
  }
  while (layers-- > 0) {
    love_graphics_layer_end(1);
  }
  if (a->editor.visible) {
    editor(&a->editor, width, height);
  }
  int restore[4], unused[4];
  memcpy(restore, saved, sizeof restore);
  love_graphics_clip(had_clip ? restore : NULL, unused);
}

void love_ui_paint_dispose(void) {
  for (int i = 0; i < MASKS; i++) {
    love_texture_destroy(&masks[i].texture);
    masks[i] = (Mask){0};
  }
  for (int i = 0; i < IMAGES; i++) {
    love_texture_destroy(&pictures[i].texture);
    pictures[i] = (Picture){0};
  }
  mask_bytes = 0;
}
