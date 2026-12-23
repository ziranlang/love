#include "love_ui.h"
#include "ui/css/border.h"
#include "ui/css/gradient.h"
#include "ui/masks.h"
#include "ui/svg.h"
#include "vendor/stb_truetype.h"
#include "ui/text_input.h"
#include "ui/text_layout.h"

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* Paints a laid-out Ziran scene with love's renderer. Rounded shapes and box
   shadows are coverage masks rendered once per size, as the X11 host does,
   so their edges are antialiased without multisampling. */

enum {
  MASKS = 96,
  BOXES = 48,
  IMAGES = 64,
  SVG_IMAGES = 12,
  LAYERS = 16,
  MASK_BYTES = 24 * 1024 * 1024,
  BOX_BYTES = 24 * 1024 * 1024
};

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

typedef struct {
  LoveTexture texture;
  uint64_t key, used;
} SvgPicture;

/* A box whose edges differ or that has a gradient, in its own colors. */
typedef struct {
  int width, height, gradient_set;
  float scale;
  unsigned long color;
  CssBorderPaint paint;
  CssGradient gradient;
} BoxKey;

typedef struct {
  BoxKey key;
  LoveTexture texture;
  uint64_t used;
  size_t bytes;
} BoxPicture;

static Mask masks[MASKS];
static BoxPicture boxes[BOXES];
static size_t box_bytes;
static SvgPicture svg_pictures[SVG_IMAGES];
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
  if (pw <= 0 || ph <= 0 || (size_t)pw * (size_t)ph > 4096u * 4096u) {
    zx_error("love.ui: a rounded shape exceeds 4096 by 4096 pixels");
  }
  unsigned char *alpha =
      ui_mask_shape_scaled(w, h, radius, line, dpi, UI_MASK_SAMPLES_16);
  if (!alpha) {
    zx_error("out of memory");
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
  int pw = (int)lroundf((float)w * dpi), mw, mh;
  unsigned char *alpha =
      ui_mask_shadow_scaled(w, h, radius, s, dpi, UI_MASK_SAMPLES_16, &mw, &mh);
  if (mw <= 0 || mh <= 0 || (size_t)mw * (size_t)mh > 8u * 1024u * 1024u) {
    zx_error("love.ui: a shadow mask exceeds 8 MiB");
  }
  if (!alpha) {
    zx_error("out of memory");
  }
  key.pad = (mw - pw) / 2;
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

static void drop_box(BoxPicture *box) {
  love_texture_destroy(&box->texture);
  box_bytes -= box->bytes;
  *box = (BoxPicture){0};
}

static const LoveTexture *box_picture(const AppRect *r) {
  BoxKey key;
  memset(&key, 0, sizeof key);
  key.width = r->w;
  key.height = r->h;
  key.scale = love_graphics_dpi();
  key.color = r->color;
  memcpy(&key.paint, &r->css_box, sizeof key.paint);
  if (r->background_gradient) {
    key.gradient_set = 1;
    memcpy(&key.gradient, r->background_gradient, sizeof key.gradient);
  }
  for (int i = 0; i < BOXES; i++) {
    if (boxes[i].texture.id && !memcmp(&boxes[i].key, &key, sizeof key)) {
      boxes[i].used = ++clock_value;
      return &boxes[i].texture;
    }
  }
  int w = (int)lroundf((float)r->w * key.scale);
  int h = (int)lroundf((float)r->h * key.scale);
  if (w <= 0 || h <= 0 || w > 4096 || h > 4096) {
    zx_error("love.ui: a box exceeds 4096 by 4096 pixels");
  }
  AppRect local = {.w = w, .h = h, .color = r->color, .css_box = key.paint};
  CssGradient gradient = key.gradient;
  css_border_scale(&local.css_box, &gradient, key.scale);
  local.background_gradient = key.gradient_set ? &gradient : NULL;
  size_t count = (size_t)w * (size_t)h, bytes = count * 4;
  uint32_t *words = malloc(bytes);
  if (!words) {
    zx_error("out of memory");
  }
  if (!css_border_raster(&local, 0, 0, (unsigned)w, (unsigned)h, words, (unsigned)w,
                         0)) {
    free(words);
    zx_error("love.ui: cannot draw a box");
  }
  unsigned char *rgba = (unsigned char *)words;
  for (size_t i = 0; i < count; i++) {
    uint32_t p = words[i];
    rgba[i * 4] = (unsigned char)(p >> 16);
    rgba[i * 4 + 1] = (unsigned char)(p >> 8);
    rgba[i * 4 + 2] = (unsigned char)p;
    rgba[i * 4 + 3] = (unsigned char)(p >> 24);
  }
  BoxPicture *slot;
  do {
    slot = NULL;
    BoxPicture *oldest = NULL;
    for (int i = 0; i < BOXES; i++) {
      if (!boxes[i].texture.id) {
        slot = &boxes[i];
      } else if (!oldest || boxes[i].used < oldest->used) {
        oldest = &boxes[i];
      }
    }
    if (oldest && (!slot || box_bytes + bytes > BOX_BYTES)) {
      drop_box(oldest);
      slot = NULL;
    }
  } while (!slot);
  slot->key = key;
  slot->texture = love_texture_create(w, h, rgba, 1);
  slot->bytes = bytes;
  slot->used = ++clock_value;
  box_bytes += bytes;
  free(words);
  return &slot->texture;
}

/* Whether one mask in one color draws the whole edge. */
static int even_edge(const AppRect *r) {
  const CssBorderPaint *p = &r->css_box;
  if (r->background_gradient || p->inset.count ||
      p->radius[0] != floorf(p->radius[0]) || p->width[0] != floorf(p->width[0]) ||
      p->color[0] >> 24 != 255) {
    return 0;
  }
  for (int i = 0; i < 4; i++) {
    if (p->radius[2 * i] != p->radius[0] || p->radius[2 * i + 1] != p->radius[0] ||
        p->shape[i] != 1 || p->width[i] != p->width[0] || p->color[i] != p->color[0] ||
        (p->width[i] > 0 && p->style[i] != CSS_BORDER_SOLID) ||
        p->background.clip[i] != 0) {
      return 0;
    }
  }
  return 1;
}

static void box(const AppRect *r) {
  int radius = r->radius, border = r->border;
  unsigned long edge = r->border_color;
  shadows(&r->shadows, r->x, r->y, r->w, r->h, radius);
  if (r->w <= 0 || r->h <= 0) {
    return;
  }
  if (r->css_box.active) {
    int even = even_edge(r);
    if (!even &&
        (r->css_box.width[0] > 0 || r->css_box.width[1] > 0 ||
         r->css_box.width[2] > 0 || r->css_box.width[3] > 0 || r->css_box.inset.count ||
         r->color != STYLE_TRANSPARENT || r->background_gradient)) {
      quad(box_picture(r), (float)(origin_x + r->x), (float)(origin_y + r->y),
           (float)r->w, (float)r->h, 0, 0, 1, 1, (LoveColor){1, 1, 1, 1});
    }
    if (!even) {
      return;
    }
    radius = (int)r->css_box.radius[0];
    border = (int)r->css_box.width[0];
    edge = r->css_box.color[0] & 0xffffff;
  }
  if (r->color != STYLE_TRANSPARENT) {
    round_rect(r->x, r->y, r->w, r->h, radius, 0, rgb(r->color));
  }
  if (border && edge != STYLE_TRANSPARENT) {
    round_rect(r->x, r->y, r->w, r->h, radius, border, rgb(edge));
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
               focused ? accent : (LoveColor){0, 0, 0, disabled ? 0.12f : 0.54f});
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

typedef struct {
  stbtt_vertex *vertices;
  size_t size, capacity;
  float scale;
} SvgOutline;

typedef struct {
  float x, y;
} SvgPosition;

static void svg_vertex(SvgOutline *outline, float x, float y, int type) {
  if (outline->size == outline->capacity) {
    size_t capacity = outline->capacity ? outline->capacity * 2 : 64;
    stbtt_vertex *vertices = realloc(outline->vertices, capacity * sizeof *vertices);
    if (!vertices) {
      zx_error("out of memory");
    }
    outline->vertices = vertices;
    outline->capacity = capacity;
  }
  outline->vertices[outline->size++] = (stbtt_vertex){
      .x = (short)lroundf(fmaxf(-32767, fminf(32767, x * outline->scale))),
      .y = (short)lroundf(fmaxf(-32767, fminf(32767, y * outline->scale))),
      .type = (unsigned char)type};
}

static void svg_polygon(SvgOutline *outline, const SvgPosition *points, size_t count) {
  float winding = 0;
  for (size_t i = 0; i < count; i++) {
    SvgPosition a = points[i], b = points[(i + 1) % count];
    winding += a.x * b.y - a.y * b.x;
  }
  for (size_t i = 0; i < count; i++) {
    SvgPosition at = points[winding < 0 ? count - 1 - i : i];
    svg_vertex(outline, at.x, at.y, i ? STBTT_vline : STBTT_vmove);
  }
}

static void svg_ellipse(SvgOutline *outline, float x, float y, float rx, float ry,
                        int inner) {
  int steps = (int)fminf(256, fmaxf(16, ceilf(14 * sqrtf(fmaxf(rx, ry)))));
  for (int i = 0; i < steps; i++) {
    float angle = (inner ? -1 : 1) * i * 6.28318530718f / steps;
    svg_vertex(outline, x + rx * cosf(angle), y + ry * sinf(angle),
               i ? STBTT_vline : STBTT_vmove);
  }
}

static void svg_fill(SvgOutline *outline, const SvgPath *path) {
  if (path->ellipse) {
    svg_ellipse(outline, path->points[0].x, path->points[0].y, path->points[1].x,
                path->points[1].y, 0);
    return;
  }
  for (size_t i = 0; i < path->count; i++) {
    SvgPoint p = path->points[i];
    svg_vertex(outline, p.x, p.y, !i || p.move ? STBTT_vmove : STBTT_vline);
  }
}

static SvgPosition svg_direction(SvgPoint a, SvgPoint b) {
  float x = b.x - a.x, y = b.y - a.y, length = hypotf(x, y);
  return length > 0 ? (SvgPosition){x / length, y / length} : (SvgPosition){0, 0};
}

static void svg_join(SvgOutline *outline, SvgPoint point, SvgPosition before,
                     SvgPosition after, float radius, int join) {
  float cross = before.x * after.y - before.y * after.x;
  if (fabsf(cross) < 1e-6f) {
    return;
  }
  if (join == 1) {
    svg_ellipse(outline, point.x, point.y, radius, radius, 0);
    return;
  }
  float side = cross > 0 ? radius : -radius;
  SvgPosition a = {point.x + side * before.y, point.y - side * before.x};
  SvgPosition b = {point.x + side * after.y, point.y - side * after.x};
  float dot = before.x * after.x + before.y * after.y;
  if (join == 0 && dot > -0.875f) {
    SvgPosition corner = {point.x + side * (before.y + after.y) / (1 + dot),
                          point.y - side * (before.x + after.x) / (1 + dot)};
    const SvgPosition points[] = {{point.x, point.y}, a, corner, b};
    svg_polygon(outline, points, 4);
  } else {
    const SvgPosition points[] = {{point.x, point.y}, a, b};
    svg_polygon(outline, points, 3);
  }
}

static void svg_subpath(SvgOutline *outline, const SvgPath *path, size_t first,
                        size_t end, float radius) {
  const SvgPoint *points = path->points + first;
  size_t count = end - first;
  int closed = path->closed;
  if (count > 1 && points[0].x == points[count - 1].x &&
      points[0].y == points[count - 1].y) {
    closed = 1;
    count--;
  }
  if (count < 2) {
    return;
  }
  size_t segments = closed ? count : count - 1;
  for (size_t i = 0; i < segments; i++) {
    SvgPoint a = points[i], b = points[(i + 1) % count];
    SvgPosition dir = svg_direction(a, b);
    if (i || closed) {
      svg_join(outline, a, svg_direction(points[(i + count - 1) % count], a), dir,
               radius, path->join);
    }
    if (!closed && path->cap == 2) {
      if (!i) {
        a.x -= radius * dir.x;
        a.y -= radius * dir.y;
      }
      if (i + 1 == segments) {
        b.x += radius * dir.x;
        b.y += radius * dir.y;
      }
    }
    float x = radius * dir.y, y = -radius * dir.x;
    const SvgPosition box[] = {
        {a.x + x, a.y + y}, {b.x + x, b.y + y}, {b.x - x, b.y - y}, {a.x - x, a.y - y}};
    svg_polygon(outline, box, 4);
  }
  if (!closed && path->cap == 1) {
    svg_ellipse(outline, points[0].x, points[0].y, radius, radius, 0);
    svg_ellipse(outline, points[count - 1].x, points[count - 1].y, radius, radius, 0);
  }
}

static void svg_stroke(SvgOutline *outline, const SvgPath *path) {
  float radius = path->stroke_width / 2;
  if (path->ellipse) {
    SvgPoint center = path->points[0], axes = path->points[1];
    svg_ellipse(outline, center.x, center.y, axes.x + radius, axes.y + radius, 0);
    if (axes.x > radius && axes.y > radius) {
      svg_ellipse(outline, center.x, center.y, axes.x - radius, axes.y - radius, 1);
    }
    return;
  }
  size_t start = 0;
  for (size_t end = 1; end <= path->count; end++) {
    if (end == path->count || path->points[end].move) {
      svg_subpath(outline, path, start, end, radius);
      start = end;
    }
  }
}

static void svg_paint_outline(SvgOutline *outline, stbtt__bitmap *coverage,
                              unsigned char *rgba, uint32_t color) {
  if (!outline->size) {
    return;
  }
  size_t pixels = (size_t)coverage->w * coverage->h;
  memset(coverage->pixels, 0, pixels);
  float scale = 1 / outline->scale;
  stbtt_Rasterize(coverage, 0.35f, outline->vertices, (int)outline->size, scale, scale,
                  0, 0, 0, 0, 0, NULL);
  for (size_t i = 0; i < pixels; i++) {
    unsigned src = coverage->pixels[i] * (color >> 24);
    if (!src) {
      continue;
    }
    unsigned char *dst = rgba + i * 4;
    unsigned back = (dst[3] * (65025 - src) + 127) / 255;
    unsigned alpha = src + back;
    for (int channel = 0; channel < 3; channel++) {
      unsigned paint = (color >> (16 - channel * 8)) & 255;
      dst[channel] =
          (unsigned char)((paint * src + dst[channel] * back + alpha / 2) / alpha);
    }
    dst[3] = (unsigned char)((alpha + 127) / 255);
  }
  outline->size = 0;
}

static uint64_t svg_hash(uint64_t hash, const void *bytes, size_t size) {
  const unsigned char *data = bytes;
  for (size_t i = 0; i < size; i++) {
    hash = (hash ^ data[i]) * UINT64_C(1099511628211);
  }
  return hash;
}

static const LoveTexture *svg_texture(const AppImage *source) {
  int dimensions[] = {source->w, source->h};
  uint64_t key =
      svg_hash(UINT64_C(14695981039346656037), dimensions, sizeof dimensions);
  for (size_t i = 0; i < source->svg->count; i++) {
    const SvgPath *p = &source->svg->paths[i];
    unsigned paint[] = {p->fill, p->stroke, p->cap, p->join, p->ellipse, p->closed};
    key = svg_hash(key, paint, sizeof paint);
    key = svg_hash(key, &p->stroke_width, sizeof p->stroke_width);
    key = svg_hash(key, &p->count, sizeof p->count);
    key = svg_hash(key, p->points, p->count * sizeof *p->points);
  }
  SvgPicture *slot = svg_pictures;
  for (int i = 0; i < SVG_IMAGES; i++) {
    SvgPicture *p = &svg_pictures[i];
    if (p->texture.id && p->key == key) {
      p->used = ++clock_value;
      return &p->texture;
    }
    if (p->used < slot->used) {
      slot = p;
    }
  }
  size_t pixels = (size_t)source->w * source->h;
  if (pixels > 4 * 1024 * 1024) {
    zx_error("love.ui: SVG surface is too large");
  }
  unsigned char *rgba = calloc(pixels, 4), *mask = malloc(pixels);
  if (!rgba || !mask) {
    zx_error("out of memory");
  }
  stbtt__bitmap coverage = {source->w, source->h, source->w, mask};
  SvgOutline outline = {.scale = fminf(32, 30000.0f / fmaxf(source->w, source->h))};
  for (size_t i = 0; i < source->svg->count; i++) {
    const SvgPath *path = &source->svg->paths[i];
    if (path->fill >> 24) {
      svg_fill(&outline, path);
      svg_paint_outline(&outline, &coverage, rgba, path->fill);
    }
    if ((path->stroke >> 24) && path->stroke_width > 0) {
      svg_stroke(&outline, path);
      svg_paint_outline(&outline, &coverage, rgba, path->stroke);
    }
  }
  love_texture_destroy(&slot->texture);
  *slot = (SvgPicture){love_texture_create(source->w, source->h, rgba, 1), key,
                       ++clock_value};
  free(outline.vertices);
  free(mask);
  free(rgba);
  return &slot->texture;
}

static void image(const AppImage *source) {
  if (source->scene3d) {
    zx_error("love.ui: 3D scenes are not supported in love games");
  }
  if (source->w <= 0 || source->h <= 0) {
    return;
  }
  if (source->svg) {
    quad(svg_texture(source), (float)(origin_x + source->x),
         (float)(origin_y + source->y), (float)source->w, (float)source->h, 0, 0, 1, 1,
         (LoveColor){1, 1, 1, 1});
    return;
  }
  Picture *p = picture(source);
  if (!p) {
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
  float opacity[LAYERS];
  int layers = 0;
  for (int at = 0; at < a->npaint; at++) {
    AppPaint command = a->paint[at];
    if (command.kind == PaintOpacityBegin) {
      if (layers == LAYERS) {
        zx_error("love.ui: too many translucent boxes inside each other");
      }
      love_graphics_layer_begin();
      opacity[layers++] = (float)command.index / 65535.0f;
      continue;
    }
    if (command.kind == PaintOpacityEnd) {
      love_graphics_layer_end(opacity[--layers]);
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
        box(r);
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
        box(&(AppRect){.x = b->x,
                       .y = b->y,
                       .w = b->w,
                       .h = b->h,
                       .color = b->color,
                       .radius = b->radius,
                       .border = b->border,
                       .border_color = b->border_color,
                       .shadows = b->shadows,
                       .background_gradient = b->background_gradient,
                       .css_box = b->css_box});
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
  while (layers > 0) {
    love_graphics_layer_end(opacity[--layers]);
  }
  if (a->editor.visible) {
    editor(&a->editor, width, height);
  }
  int restore[4], unused[4];
  memcpy(restore, saved, sizeof restore);
  love_graphics_clip(had_clip ? restore : NULL, unused);
}

void love_ui_paint_dispose(void) {
  for (int i = 0; i < BOXES; i++) {
    if (boxes[i].texture.id) {
      drop_box(&boxes[i]);
    }
  }
  for (int i = 0; i < MASKS; i++) {
    love_texture_destroy(&masks[i].texture);
    masks[i] = (Mask){0};
  }
  for (int i = 0; i < IMAGES; i++) {
    love_texture_destroy(&pictures[i].texture);
    pictures[i] = (Picture){0};
  }
  for (int i = 0; i < SVG_IMAGES; i++) {
    love_texture_destroy(&svg_pictures[i].texture);
    svg_pictures[i] = (SvgPicture){0};
  }
  mask_bytes = 0;
}
