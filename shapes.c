#include "love.h"
#include "zx/series.h"
#include "stroke.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
  float *data;
  size_t count, capacity;
} Points;

static void add(Points *p, float x, float y) {
  if (p->count + 2 > p->capacity) {
    p->capacity = p->capacity ? p->capacity * 2 : 64;
    p->data = realloc(p->data, p->capacity * sizeof *p->data);
    if (!p->data) {
      zx_error("out of memory");
    }
  }
  p->data[p->count++] = x;
  p->data[p->count++] = y;
}

static int fill_mode(ZxRuntime *r, const ZxValue *args, size_t n,
                     const char *function) {
  char *mode = love_string(r, args, n, 0, NULL, function);
  int fill = !strcmp(mode, "fill");
  if (!fill && strcmp(mode, "line")) {
    zx_error("Invalid draw mode '%s'", mode);
  }
  free(mode);
  return fill;
}

/* Fan triangulation of a convex outline. */
static void fill_polygon(const float *xy, size_t points) {
  if (points < 3) {
    return;
  }
  float *triangles = malloc((points - 2) * 6 * sizeof *triangles);
  if (!triangles) {
    zx_error("out of memory");
  }
  for (size_t i = 1; i + 1 < points; i++) {
    float *t = triangles + (i - 1) * 6;
    t[0] = xy[0];
    t[1] = xy[1];
    t[2] = xy[i * 2];
    t[3] = xy[i * 2 + 1];
    t[4] = xy[(i + 1) * 2];
    t[5] = xy[(i + 1) * 2 + 1];
  }
  love_graphics_triangles(NULL, triangles, (points - 2) * 3, love_graphics_color());
  free(triangles);
}

static void stroke_quad(const float *a, const float *b, int left, int right,
                        float left_alpha, float right_alpha) {
  float corners[] = {a[left * 2],  a[left * 2 + 1],  b[left * 2],  b[left * 2 + 1],
                     b[right * 2], b[right * 2 + 1], a[right * 2], a[right * 2 + 1]};
  static const int order[] = {0, 1, 2, 0, 2, 3};
  float xy[12], alpha[6];
  LoveMatrix matrix = *love_graphics_transform();
  for (int k = 0; k < 6; k++) {
    int corner = order[k];
    love_graphics_point(matrix, corners[corner * 2], corners[corner * 2 + 1],
                        xy + k * 2);
    alpha[k] = corner < 2 ? left_alpha : right_alpha;
  }
  love_graphics_mesh_alpha(NULL, xy, NULL, alpha, 6, love_graphics_color());
}

/* Mitered polylines. Smooth strokes have a one-pixel alpha fringe, shared
   across adjoining segments, instead of depending on host multisampling. */
static void stroke_miter(const float *xy, size_t points, int closed) {
  float half = love_line_width() / 2;
  if (points < 2 || !(half > 0)) {
    return;
  }
  int smooth = love_line_smooth();
  size_t segments = closed ? points : points - 1;
  Points outline = {0};
  for (size_t i = 0; i < points; i++) {
    size_t previous = i == 0 ? (closed ? points - 1 : 0) : i - 1;
    size_t next = i + 1 == points ? (closed ? 0 : i) : i + 1;
    float x = xy[i * 2], y = xy[i * 2 + 1];
    float ax = x - xy[previous * 2], ay = y - xy[previous * 2 + 1];
    float bx = xy[next * 2] - x, by = xy[next * 2 + 1] - y;
    float la = sqrtf(ax * ax + ay * ay), lb = sqrtf(bx * bx + by * by);
    if (la > 0) {
      ax /= la;
      ay /= la;
    }
    if (lb > 0) {
      bx /= lb;
      by /= lb;
    }
    if (la == 0) {
      ax = bx;
      ay = by;
    }
    if (lb == 0) {
      bx = ax;
      by = ay;
    }
    float nx = -(ay + by), ny = ax + bx;
    float length = sqrtf(nx * nx + ny * ny);
    if (length < 1e-6f) {
      nx = -ay;
      ny = ax;
      length = 1;
    }
    nx /= length;
    ny /= length;
    float dot = nx * -ay + ny * ax;
    dot = fmaxf(dot, 0.2f);
    const LoveMatrix *m = love_graphics_transform();
    float scale =
        hypotf(m->a * nx + m->c * ny, m->b * nx + m->d * ny) * love_graphics_dpi();
    float fringe = smooth && scale > 0 ? 0.5f / scale : 0;
    float inner = fmaxf(0, half - fringe) / dot;
    float outer = (half + fringe) / dot;
    add(&outline, x + nx * outer, y + ny * outer);
    add(&outline, x + nx * inner, y + ny * inner);
    add(&outline, x - nx * inner, y - ny * inner);
    add(&outline, x - nx * outer, y - ny * outer);
  }
  for (size_t s = 0; s < segments; s++) {
    const float *a = outline.data + s * 8;
    const float *b = outline.data + ((s + 1) % points) * 8;
    stroke_quad(a, b, 1, 2, 1, 1);
    if (smooth) {
      stroke_quad(a, b, 0, 1, 0, 1);
      stroke_quad(a, b, 2, 3, 1, 0);
    }
  }
  free(outline.data);
}

/* Incoming and outgoing cross sections share their inner corner at a bevel.
   The outer corners meet across a separate fill and antialiasing wedge. */
typedef struct {
  float incoming[8], outgoing[8];
  int outer;
} StrokeCorner;

static void stroke_edge(float edge[8], float x, float y, float nx, float ny, float half,
                        int smooth) {
  const LoveMatrix *m = love_graphics_transform();
  float scale =
      hypotf(m->a * nx + m->c * ny, m->b * nx + m->d * ny) * love_graphics_dpi();
  float fringe = smooth && scale > 0 ? 0.5f / scale : 0;
  float outer = half + fringe, inner = fmaxf(0, half - fringe);
  float offsets[] = {outer, inner, -inner, -outer};
  for (int i = 0; i < 4; i++) {
    edge[2 * i] = x + nx * offsets[i];
    edge[2 * i + 1] = y + ny * offsets[i];
  }
}

static void stroke_segment(const float a[8], const float b[8], int smooth) {
  stroke_quad(a, b, 1, 2, 1, 1);
  if (smooth) {
    stroke_quad(a, b, 0, 1, 0, 1);
    stroke_quad(a, b, 2, 3, 1, 0);
  }
}

static void stroke(const float *xy, size_t points, int closed) {
  float half = love_line_width() / 2;
  if (points < 2 || !(half > 0)) {
    return;
  }
  int join = love_line_join(), smooth = love_line_smooth();
  if (join == LOVE_JOIN_MITER) {
    stroke_miter(xy, points, closed);
    return;
  }
  StrokeCorner *corners = calloc(points, sizeof *corners);
  if (!corners) {
    zx_error("out of memory");
  }
  size_t segments = closed ? points : points - 1;
  for (size_t i = 0; i < segments; i++) {
    size_t next = (i + 1) % points;
    float x = xy[next * 2] - xy[i * 2], y = xy[next * 2 + 1] - xy[i * 2 + 1];
    float length = hypotf(x, y);
    if (length == 0) {
      continue;
    }
    stroke_edge(corners[i].outgoing, xy[i * 2], xy[i * 2 + 1], -y / length, x / length,
                half, smooth);
    stroke_edge(corners[next].incoming, xy[next * 2], xy[next * 2 + 1], -y / length,
                x / length, half, smooth);
  }
  if (join == LOVE_JOIN_BEVEL) {
    for (size_t i = closed ? 0 : 1; i < (closed ? points : points - 1); i++) {
      float x = xy[i * 2], y = xy[i * 2 + 1];
      StrokeCorner *c = &corners[i];
      float ax = c->incoming[0] - x, ay = c->incoming[1] - y;
      float bx = c->outgoing[0] - x, by = c->outgoing[1] - y;
      float cross = ax * by - ay * bx;
      float lengths = hypotf(ax, ay) * hypotf(bx, by);
      if (lengths <= 0 || fabsf(cross) < 1e-5f * lengths) {
        continue;
      }
      int inner = cross > 0 ? 0 : 3;
      int inner_edge = inner == 0 ? 1 : 2;
      c->outer = inner == 0 ? 3 : 1;
      float nx = ax / hypotf(ax, ay) + bx / hypotf(bx, by);
      float ny = ay / hypotf(ax, ay) + by / hypotf(bx, by);
      float dot = fmaxf((nx * ax + ny * ay) / hypotf(ax, ay), 0.2f);
      int ends[] = {inner, inner_edge};
      for (int k = 0; k < 2; k++) {
        int at = 2 * ends[k];
        float distance = hypotf(c->incoming[at] - x, c->incoming[at + 1] - y);
        float direction = inner == 0 ? 1 : -1;
        c->incoming[at] = c->outgoing[at] = x + direction * distance * nx / dot;
        c->incoming[at + 1] = c->outgoing[at + 1] = y + direction * distance * ny / dot;
      }
    }
  }
  for (size_t i = 0; i < segments; i++) {
    size_t next = (i + 1) % points;
    if (xy[i * 2] != xy[next * 2] || xy[i * 2 + 1] != xy[next * 2 + 1]) {
      stroke_segment(corners[i].outgoing, corners[next].incoming, smooth);
    }
    StrokeCorner *c = &corners[next];
    if (c->outer) {
      stroke_quad(c->incoming, c->outgoing, 1, 2, 1, 1);
      if (smooth) {
        if (c->outer == 1) {
          stroke_quad(c->incoming, c->outgoing, 0, 1, 0, 1);
        } else {
          stroke_quad(c->incoming, c->outgoing, 2, 3, 1, 0);
        }
      }
    }
  }
  free(corners);
}

static void shape(int fill, Points *p, int closed) {
  if (fill) {
    fill_polygon(p->data, p->count / 2);
  } else {
    stroke(p->data, p->count / 2, closed);
  }
  free(p->data);
}

static int segments_for(double radius, double angle, ZxValue requested) {
  if (requested.type == ZX_NUMBER && requested.number >= 3) {
    return (int)requested.number;
  }
  const LoveMatrix *m = love_graphics_transform();
  double scale = sqrt(fabs(m->a * m->d - m->b * m->c));
  int count = (int)ceil(sqrt(radius * scale) * 4 * angle / (2 * M_PI));
  return count < 3 ? 3 : count > 512 ? 512 : count;
}

static void arc_points(Points *p, double x, double y, double rx, double ry, double from,
                       double to, int count) {
  for (int i = 0; i <= count; i++) {
    double angle = from + (to - from) * i / count;
    add(p, (float)(x + cos(angle) * rx), (float)(y + sin(angle) * ry));
  }
}

static void fill_rectangle(double x, double y, double w, double h) {
  float a = (float)x, b = (float)y, c = (float)(x + w), d = (float)(y + h);
  const float xy[] = {a, b, c, b, c, d, a, b, c, d, a, d};
  love_graphics_triangles(NULL, xy, 6, love_graphics_color());
}

LOVE_NATIVE(rectangle) {
  (void)self;
  love_boot(r);
  int fill = fill_mode(r, args, n, "rectangle");
  double x = love_number(r, args, n, 1, "rectangle");
  double y = love_number(r, args, n, 2, "rectangle");
  double w = love_number(r, args, n, 3, "rectangle");
  double h = love_number(r, args, n, 4, "rectangle");
  double rx = love_optional(r, args, n, 5, 0, "rectangle");
  double ry = love_optional(r, args, n, 6, rx, "rectangle");
  if (fill && rx <= 0 && ry <= 0) {
    fill_rectangle(x, y, w, h);
    return love_nothing(r);
  }
  Points p = {0};
  if (rx <= 0 && ry <= 0) {
    add(&p, (float)x, (float)y);
    add(&p, (float)(x + w), (float)y);
    add(&p, (float)(x + w), (float)(y + h));
    add(&p, (float)x, (float)(y + h));
  } else {
    rx = fmin(rx, fabs(w) / 2);
    ry = fmin(ry, fabs(h) / 2);
    int count = segments_for(fmax(rx, ry), M_PI / 2, love_argument(args, n, 7));
    arc_points(&p, x + w - rx, y + ry, rx, ry, -M_PI / 2, 0, count);
    arc_points(&p, x + w - rx, y + h - ry, rx, ry, 0, M_PI / 2, count);
    arc_points(&p, x + rx, y + h - ry, rx, ry, M_PI / 2, M_PI, count);
    arc_points(&p, x + rx, y + ry, rx, ry, M_PI, M_PI * 1.5, count);
  }
  shape(fill, &p, 1);
  return love_nothing(r);
}

static int fill_rectangles(const ZxNumberBatch *batch) {
  static const uint16_t mode[] = {'f', 'i', 'l', 'l'};
  if (batch->reader || batch->argc != 4 || batch->receiver.type != ZX_STRING ||
      batch->receiver.heap->length != 4 ||
      memcmp(batch->receiver.heap->text, mode, sizeof mode)) {
    return 0;
  }
  love_boot(batch->runtime);
  for (uint32_t i = 0; i < batch->count; i++) {
    uint32_t at = batch->offset + i;
    fill_rectangle(zx_series_at(batch->args[0], at), zx_series_at(batch->args[1], at),
                   zx_series_at(batch->args[2], at), zx_series_at(batch->args[3], at));
  }
  return 1;
}

void love_register_shape_batches(ZxRuntime *r) {
  zx_register_batch_method(r, rectangle, fill_rectangles, 1);
}

static void ellipse_shape(ZxRuntime *r, const ZxValue *args, size_t n, int fill,
                          double x, double y, double rx, double ry, ZxValue requested) {
  (void)r;
  (void)args;
  (void)n;
  int count = segments_for(fmax(rx, ry), 2 * M_PI, requested);
  Points p = {0};
  for (int i = 0; i < count; i++) {
    double angle = 2 * M_PI * i / count;
    add(&p, (float)(x + cos(angle) * rx), (float)(y + sin(angle) * ry));
  }
  shape(fill, &p, 1);
}

LOVE_NATIVE(circle) {
  (void)self;
  love_boot(r);
  int fill = fill_mode(r, args, n, "circle");
  double radius = love_number(r, args, n, 3, "circle");
  ellipse_shape(r, args, n, fill, love_number(r, args, n, 1, "circle"),
                love_number(r, args, n, 2, "circle"), radius, radius,
                love_argument(args, n, 4));
  return love_nothing(r);
}

LOVE_NATIVE(ellipse) {
  (void)self;
  love_boot(r);
  int fill = fill_mode(r, args, n, "ellipse");
  ellipse_shape(r, args, n, fill, love_number(r, args, n, 1, "ellipse"),
                love_number(r, args, n, 2, "ellipse"),
                love_number(r, args, n, 3, "ellipse"),
                love_number(r, args, n, 4, "ellipse"), love_argument(args, n, 5));
  return love_nothing(r);
}

LOVE_NATIVE(arc) {
  (void)self;
  love_boot(r);
  int fill = fill_mode(r, args, n, "arc");
  size_t at = 1;
  int pie = 1, open = 0;
  if (love_argument(args, n, 1).type == ZX_STRING) {
    char *type = love_string(r, args, n, 1, NULL, "arc");
    pie = !strcmp(type, "pie");
    open = !strcmp(type, "open");
    int valid = pie || open || !strcmp(type, "closed");
    free(type);
    if (!valid) {
      zx_error("Invalid arc type");
    }
    at = 2;
  }
  double x = love_number(r, args, n, at, "arc"),
         y = love_number(r, args, n, at + 1, "arc");
  double radius = love_number(r, args, n, at + 2, "arc");
  double from = love_number(r, args, n, at + 3, "arc"),
         to = love_number(r, args, n, at + 4, "arc");
  int count = segments_for(radius, fabs(to - from), love_argument(args, n, at + 5));
  Points p = {0};
  if (pie) {
    add(&p, (float)x, (float)y);
  }
  arc_points(&p, x, y, radius, radius, from, to, count);
  shape(fill, &p, !open || fill);
  return love_nothing(r);
}

static void collect(ZxRuntime *r, const ZxValue *args, size_t n, size_t from, Points *p,
                    const char *function) {
  ZxValue first = love_argument(args, n, from);
  if (zlua_is_table(first)) {
    size_t length = zlua_table_length(first);
    for (size_t i = 1; i + 1 <= length; i += 2) {
      double x, y;
      if (!zlua_tonumber(r, zlua_table_get(first, zx_number((double)i)), &x) ||
          !zlua_tonumber(r, zlua_table_get(first, zx_number((double)i + 1)), &y)) {
        zx_error("bad coordinates given to '%s'", function);
      }
      add(p, (float)x, (float)y);
    }
    return;
  }
  (void)r;
  for (size_t i = from; i + 1 < n; i += 2) {
    add(p, (float)love_number(r, args, n, i, function),
        (float)love_number(r, args, n, i + 1, function));
  }
}

LOVE_NATIVE(line) {
  (void)self;
  love_boot(r);
  Points p = {0};
  collect(r, args, n, 0, &p, "line");
  if (p.count < 4) {
    free(p.data);
    zx_error("Need at least two vertices to draw a line");
  }
  stroke(p.data, p.count / 2, 0);
  free(p.data);
  return love_nothing(r);
}

LOVE_NATIVE(polygon) {
  (void)self;
  love_boot(r);
  int fill = fill_mode(r, args, n, "polygon");
  Points p = {0};
  collect(r, args, n, 1, &p, "polygon");
  if (p.count < 6) {
    free(p.data);
    zx_error("Need at least three vertices to draw a polygon");
  }
  shape(fill, &p, 1);
  return love_nothing(r);
}

LOVE_NATIVE(points) {
  (void)self;
  love_boot(r);
  Points p = {0};
  collect(r, args, n, 0, &p, "points");
  float half = love_point_size() / 2;
  for (size_t i = 0; i + 1 < p.count; i += 2) {
    float x = p.data[i], y = p.data[i + 1];
    float quad[] = {x - half, y - half, x + half, y - half, x + half, y + half,
                    x - half, y - half, x + half, y + half, x - half, y + half};
    love_graphics_triangles(NULL, quad, 6, love_graphics_color());
  }
  free(p.data);
  return love_nothing(r);
}

const LoveFunction love_shape_functions[] = {
    {"graphics", "rectangle", rectangle}, {"graphics", "circle", circle},
    {"graphics", "ellipse", ellipse},     {"graphics", "arc", arc},
    {"graphics", "line", line},           {"graphics", "polygon", polygon},
    {"graphics", "points", points},       {NULL, NULL, NULL}};
