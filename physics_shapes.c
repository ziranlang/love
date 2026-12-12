#include "love.h"
#include "ziran_math.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

/* Shape coordinates are stored in metres. Conversion belongs at the API boundary. */
typedef ZxMathPoint Point;

enum Kind { CIRCLE, POLYGON, EDGE, CHAIN };

typedef struct {
  enum Kind kind;
  size_t count;
  double radius;
  Point previous, next;
  int has_previous, has_next;
  Point points[];
} Shape;

static const ZxClass classes[] = {{.name = "CircleShape", .finalize = free},
                                  {.name = "PolygonShape", .finalize = free},
                                  {.name = "EdgeShape", .finalize = free},
                                  {.name = "ChainShape", .finalize = free}};
static const char *const names[] = {"circle", "polygon", "edge", "chain"};
static const LoveFunction circles[], polygons[], edges[], chains[];
static const LoveFunction *const methods[] = {circles, polygons, edges, chains};

static double meter(ZxRuntime *r) {
  ZxValue value = love_registry(r, "physics.meter");
  return value.type == ZX_NUMBER ? value.number : 30;
}

LOVE_NATIVE(set_meter) {
  double scale = love_number(args, n, 0, "setMeter");
  if (!(scale > 0) || !isfinite(scale)) {
    zx_error("Invalid physics meter");
  }
  love_set_registry(r, "physics.meter", zx_number(scale));
  return love_nothing(r);
}

LOVE_NATIVE(get_meter) {
  return zx_number(meter(r));
}

static Point sub(Point a, Point b) {
  return (Point){a.x - b.x, a.y - b.y};
}

static double cross(Point a, Point b) {
  return a.x * b.y - b.x * a.y;
}

static double dot(Point a, Point b) {
  return a.x * b.x + a.y * b.y;
}

static Point transform(Point p, Point origin, double angle) {
  return (Point){origin.x + cos(angle) * p.x - sin(angle) * p.y,
                 origin.y + sin(angle) * p.x + cos(angle) * p.y};
}

static Point local(Point p, Point origin, double angle) {
  return transform(sub(p, origin), (Point){0, 0}, -angle);
}

static Shape *check_shape(const ZxValue *args, size_t n) {
  for (int kind = CIRCLE; kind <= CHAIN; kind++) {
    Shape *s = zx_userdata_data(love_argument(args, n, 0), &classes[kind]);
    if (s) {
      return s;
    }
  }
  zx_error("Shape expected");
}

#define SHAPE() check_shape(args, n)
#define REQUIRE(kind) ((Shape *)love_check(args, n, 0, &classes[kind], __func__))
#define NUM(i) love_number(args, n, i, __func__)
#define POINT(i) ((Point){NUM(i) / scale, NUM((i) + 1) / scale})

static ZxValue coordinates(ZxRuntime *r, Point p, double scale) {
  ZxValue pair[] = {zx_number(p.x * scale), zx_number(p.y * scale)};
  return love_values(r, pair, 2);
}

static Shape *allocate(enum Kind kind, size_t count) {
  if (count > (SIZE_MAX - sizeof(Shape)) / sizeof(Point)) {
    zx_error("Too many vertices");
  }
  Shape *s = calloc(1, sizeof(Shape) + count * sizeof(Point));
  if (!s) {
    zx_error("out of memory");
  }
  s->count = count;
  s->kind = kind;
  s->radius = 0.01;
  return s;
}

static ZxValue wrap(ZxRuntime *r, Shape *s) {
  return love_object(r, &classes[s->kind], s, classes[s->kind].name, methods[s->kind]);
}

static double radius(double value, double scale) {
  if (!(value > 0) || !isfinite(value)) {
    zx_error("Invalid circle radius");
  }
  return value / scale;
}

LOVE_NATIVE(new_circle) {
  double scale = meter(r);
  Point center = n == 1 ? (Point){0, 0} : POINT(0);
  double size = radius(NUM(n == 1 ? 0 : 2), scale);
  Shape *s = allocate(CIRCLE, 1);
  s->points[0] = center;
  s->radius = size;
  return wrap(r, s);
}

LOVE_NATIVE(new_rectangle) {
  double scale = meter(r);
  Point center = n == 2 ? (Point){0, 0} : POINT(0);
  Point size = n == 2 ? POINT(0) : POINT(2);
  double angle = love_optional(args, n, 4, 0, "newRectangleShape");
  if (!(size.x > 0 && size.y > 0)) {
    zx_error("Invalid rectangle dimensions");
  }
  Shape *s = allocate(POLYGON, 4);
  for (int i = 0; i < 4; i++) {
    Point corner = {(i == 0 || i == 3 ? -0.5 : 0.5) * size.x,
                    (i < 2 ? -0.5 : 0.5) * size.y};
    s->points[i] = transform(corner, center, angle);
  }
  return wrap(r, s);
}

LOVE_NATIVE(new_edge) {
  double scale = meter(r);
  Point a = POINT(0), b = POINT(2);
  Shape *s = allocate(EDGE, 2);
  s->points[0] = a;
  s->points[1] = b;
  return wrap(r, s);
}

static double coordinate(const ZxValue *args, size_t n, ZxValue table, size_t i) {
  ZxValue value = table.type == ZX_TABLE ? zx_table_get(table, zx_number(i + 1))
                                         : love_argument(args, n, i);
  double x = love_number(&value, 1, 0, "shape vertex");
  if (!isfinite(x)) {
    zx_error("Invalid vertex");
  }
  return x;
}

static int compare_points(const void *left, const void *right) {
  const Point *a = left, *b = right;
  if (a->x != b->x) {
    return a->x > b->x ? 1 : -1;
  }
  return (a->y > b->y) - (a->y < b->y);
}

/* Build the two monotone halves of the convex hull, dropping collinear points. */
static size_t convex_hull(Point *vertices, size_t count) {
  Point hull[16];
  qsort(vertices, count, sizeof(Point), compare_points);
  size_t used = 0;
  for (int pass = 0; pass < 2; pass++) {
    size_t base = used;
    for (size_t j = 0; j < count; j++) {
      Point p = vertices[pass ? count - 1 - j : j];
      while (used >= base + 2 &&
             cross(sub(hull[used - 1], hull[used - 2]), sub(p, hull[used - 1])) <= 0) {
        used--;
      }
      hull[used++] = p;
    }
    used--;
  }
  memcpy(vertices, hull, used * sizeof(Point));
  return used;
}

static ZxValue vertices(ZxRuntime *r, const ZxValue *args, size_t n, enum Kind kind,
                        int loop) {
  ZxValue table = love_argument(args, n, 0);
  size_t length = table.type == ZX_TABLE ? zx_table_length(table) : n;
  size_t count = length / 2;
  if (length % 2 || count < 2 || ((loop || kind == POLYGON) && count < 3) ||
      (kind == POLYGON && count > 8)) {
    zx_error("Invalid shape vertex count");
  }
  double scale = meter(r);
  for (size_t i = 0; i < length; i++) {
    coordinate(args, n, table, i);
  }
  Shape *s = allocate(kind, count + loop);
  for (size_t i = 0; i < count; i++) {
    s->points[i] = (Point){coordinate(args, n, table, i * 2) / scale,
                           coordinate(args, n, table, i * 2 + 1) / scale};
  }
  if (kind == POLYGON) {
    s->count = convex_hull(s->points, count);
    if (s->count < 3) {
      free(s);
      zx_error("Degenerate polygon");
    }
  } else {
    if (loop) {
      s->points[count] = s->points[0];
      s->previous = s->points[count - 1];
      s->next = s->points[1];
      s->has_previous = s->has_next = 1;
    }
    for (size_t i = 1; i < s->count; i++) {
      Point delta = sub(s->points[i], s->points[i - 1]);
      if (dot(delta, delta) <= 0.005 * 0.005) {
        free(s);
        zx_error("Chain vertices too close");
      }
    }
  }
  return wrap(r, s);
}

LOVE_NATIVE(new_polygon) {
  return vertices(r, args, n, POLYGON, 0);
}

LOVE_NATIVE(new_chain) {
  if (!n || args[0].type != ZX_BOOLEAN) {
    zx_error("Expected chain loop flag");
  }
  return vertices(r, args + 1, n - 1, CHAIN, love_boolean(args, n, 0, 0));
}

LOVE_NATIVE(get_type) {
  return love_text(r, names[SHAPE()->kind]);
}

LOVE_NATIVE(get_radius) {
  return zx_number(SHAPE()->radius * meter(r));
}

LOVE_NATIVE(set_radius) {
  REQUIRE(CIRCLE)->radius = radius(NUM(1), meter(r));
  return love_nothing(r);
}

LOVE_NATIVE(set_point) {
  double scale = meter(r);
  REQUIRE(CIRCLE)->points[0] = POINT(1);
  return love_nothing(r);
}

static size_t index_of(double index, size_t count) {
  if (!(index >= 1 && index <= count && floor(index) == index)) {
    zx_error("Shape index out of bounds");
  }
  return (size_t)index - 1;
}

LOVE_NATIVE(get_point) {
  Shape *s = SHAPE();
  size_t i = s->kind == CHAIN ? index_of(NUM(1), s->count) : 0;
  return coordinates(r, s->points[i], meter(r));
}

LOVE_NATIVE(get_points) {
  Shape *s = SHAPE();
  double scale = meter(r);
  ZxValue *values = calloc(s->count, 2 * sizeof(ZxValue));
  if (!values) {
    zx_error("out of memory");
  }
  for (size_t i = 0; i < s->count; i++) {
    values[2 * i] = zx_number(s->points[i].x * scale);
    values[2 * i + 1] = zx_number(s->points[i].y * scale);
  }
  ZxValue result = love_values(r, values, 2 * s->count);
  free(values);
  return result;
}

LOVE_NATIVE(get_count) {
  return zx_number(REQUIRE(CHAIN)->count);
}

static size_t children(Shape *s) {
  return s->kind == CHAIN ? s->count - 1 : 1;
}

LOVE_NATIVE(child_count) {
  return zx_number(children(SHAPE()));
}

LOVE_NATIVE(child_edge) {
  Shape *s = REQUIRE(CHAIN);
  size_t i = index_of(NUM(1), children(s));
  Shape *edge = allocate(EDGE, 2);
  edge->points[0] = s->points[i];
  edge->points[1] = s->points[i + 1];
  edge->has_previous = i > 0 || s->has_previous;
  edge->previous = i > 0 ? s->points[i - 1] : s->previous;
  edge->has_next = i + 2 < s->count || s->has_next;
  edge->next = i + 2 < s->count ? s->points[i + 2] : s->next;
  return wrap(r, edge);
}

#define NEIGHBOR(field)                                                                \
  LOVE_NATIVE(set_##field) {                                                           \
    Shape *s = SHAPE();                                                                \
    double scale = meter(r);                                                           \
    int set = !love_is_nil(love_argument(args, n, 1));                                 \
    if (set) {                                                                         \
      s->field = POINT(1);                                                             \
    }                                                                                  \
    s->has_##field = set;                                                              \
    return love_nothing(r);                                                            \
  }                                                                                    \
  LOVE_NATIVE(get_##field) {                                                           \
    Shape *s = SHAPE();                                                                \
    return s->has_##field ? coordinates(r, s->field, meter(r)) : love_nothing(r);      \
  }
NEIGHBOR(previous)
NEIGHBOR(next)

LOVE_NATIVE(test_point) {
  Shape *s = SHAPE();
  double scale = meter(r);
  Point p = local(POINT(4), POINT(1), NUM(3));
  if (s->kind == CIRCLE) {
    Point v = sub(p, s->points[0]);
    return zx_boolean(dot(v, v) <= s->radius * s->radius);
  }
  if (s->kind != POLYGON) {
    return zx_boolean(0);
  }
  for (size_t i = 0; i < s->count; i++) {
    Point a = s->points[i], b = s->points[(i + 1) % s->count];
    if (cross(sub(b, a), sub(p, a)) < 0) {
      return zx_boolean(0);
    }
  }
  return zx_boolean(1);
}

LOVE_NATIVE(bounds) {
  Shape *s = SHAPE();
  double scale = meter(r), angle = NUM(3);
  Point origin = POINT(1);
  size_t first = index_of(love_optional(args, n, 4, 1, "computeAABB"), children(s));
  size_t end = s->kind == CHAIN ? first + 2 : s->count;
  Point low = transform(s->points[first], origin, angle), high = low;
  for (size_t i = first + 1; i < end; i++) {
    Point v = transform(s->points[i], origin, angle);
    low.x = fmin(low.x, v.x);
    low.y = fmin(low.y, v.y);
    high.x = fmax(high.x, v.x);
    high.y = fmax(high.y, v.y);
  }
  double margin = s->kind == CHAIN ? 0 : s->radius;
  ZxValue values[] = {
      zx_number((low.x - margin) * scale), zx_number((low.y - margin) * scale),
      zx_number((high.x + margin) * scale), zx_number((high.y + margin) * scale)};
  return love_values(r, values, 4);
}

LOVE_NATIVE(mass) {
  Shape *s = SHAPE();
  double scale = meter(r), density = NUM(1), weight = 0, inertia = 0;
  Point center = {0, 0};
  if (s->kind == CIRCLE) {
    center = s->points[0];
    weight = 3.141592653589793 * density * s->radius * s->radius;
    inertia = weight * (dot(center, center) + s->radius * s->radius / 2);
  } else if (s->kind == EDGE) {
    center = (Point){(s->points[0].x + s->points[1].x) / 2,
                     (s->points[0].y + s->points[1].y) / 2};
  } else if (s->kind == POLYGON) {
    /* Signed triangle integrals about the local origin. */
    double area = 0;
    for (size_t i = 0; i < s->count; i++) {
      Point a = s->points[i], b = s->points[(i + 1) % s->count];
      double twice = cross(a, b);
      area += twice / 2;
      center.x += twice * (a.x + b.x) / 6;
      center.y += twice * (a.y + b.y) / 6;
      inertia += density * twice * (dot(a, a) + dot(a, b) + dot(b, b)) / 12;
    }
    center.x /= area;
    center.y /= area;
    weight = density * area;
  }
  ZxValue values[] = {zx_number(center.x * scale), zx_number(center.y * scale),
                      zx_number(weight), zx_number(inertia * scale * scale)};
  return love_values(r, values, 4);
}

LOVE_NATIVE(ray_cast) {
  Shape *s = SHAPE();
  double scale = meter(r), limit = NUM(5), angle = NUM(8);
  Point origin = POINT(6), start = local(POINT(1), origin, angle),
        delta = sub(local(POINT(3), origin, angle), start);
  size_t child = index_of(love_optional(args, n, 9, 1, "rayCast"), children(s));
  Point normal = {0, 0};
  double fraction = limit;
  if (s->kind == CIRCLE) {
    Point v = sub(start, s->points[0]);
    double a = dot(delta, delta), b = dot(v, delta),
           c = dot(v, v) - s->radius * s->radius;
    double discriminant = b * b - a * c;
    if (a == 0 || discriminant < 0) {
      return love_nothing(r);
    }
    fraction = (-b - sqrt(discriminant)) / a;
    if (fraction < 0 || fraction > limit) {
      return love_nothing(r);
    }
    normal = (Point){(v.x + fraction * delta.x) / s->radius,
                     (v.y + fraction * delta.y) / s->radius};
  } else {
    size_t end = s->kind == POLYGON ? s->count : child + 1;
    int hit = 0;
    for (size_t i = child; i < end; i++) {
      Point a = s->points[i], side = sub(s->points[(i + 1) % s->count], a);
      double det = cross(delta, side);
      if (!det || (s->kind == POLYGON && det > 0)) {
        continue;
      }
      double t = cross(sub(a, start), side) / det,
             u = cross(sub(a, start), delta) / det;
      if (t < 0 || t > fraction || u < 0 || u > 1) {
        continue;
      }
      double length = copysign(hypot(side.x, side.y), -det);
      normal = (Point){side.y / length, -side.x / length};
      fraction = t;
      hit = 1;
    }
    if (!hit) {
      return love_nothing(r);
    }
  }
  normal = transform(normal, (Point){0, 0}, angle);
  ZxValue result[] = {zx_number(normal.x), zx_number(normal.y), zx_number(fraction)};
  return love_values(r, result, 3);
}

#define COMMON                                                                         \
  {"Shape", "getType", get_type}, {"Shape", "getRadius", get_radius},                  \
      {"Shape", "getChildCount", child_count}, {"Shape", "testPoint", test_point},     \
      {"Shape", "computeAABB", bounds}, {"Shape", "computeMass", mass}, {              \
    "Shape", "rayCast", ray_cast                                                       \
  }
#define NEIGHBORS                                                                      \
  {"Shape", "getNextVertex", get_next}, {"Shape", "setNextVertex", set_next},          \
      {"Shape", "getPreviousVertex", get_previous}, {                                  \
    "Shape", "setPreviousVertex", set_previous                                         \
  }
static const LoveFunction circles[] = {COMMON,
                                       {"CircleShape", "getPoint", get_point},
                                       {"CircleShape", "setPoint", set_point},
                                       {"CircleShape", "setRadius", set_radius},
                                       {NULL, NULL, NULL}};
static const LoveFunction polygons[] = {
    COMMON, {"PolygonShape", "getPoints", get_points}, {NULL, NULL, NULL}};
static const LoveFunction edges[] = {
    COMMON, NEIGHBORS, {"EdgeShape", "getPoints", get_points}, {NULL, NULL, NULL}};
static const LoveFunction chains[] = {COMMON,
                                      NEIGHBORS,
                                      {"ChainShape", "getPoints", get_points},
                                      {"ChainShape", "getPoint", get_point},
                                      {"ChainShape", "getVertexCount", get_count},
                                      {"ChainShape", "getChildEdge", child_edge},
                                      {NULL, NULL, NULL}};
const LoveFunction love_physics_functions[] = {
    {"physics", "getMeter", get_meter},
    {"physics", "setMeter", set_meter},
    {"physics", "newCircleShape", new_circle},
    {"physics", "newRectangleShape", new_rectangle},
    {"physics", "newPolygonShape", new_polygon},
    {"physics", "newEdgeShape", new_edge},
    {"physics", "newChainShape", new_chain},
    {NULL, NULL, NULL}};
