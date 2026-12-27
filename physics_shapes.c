#include "love.h"
#include "ziran_math.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

/* Shape coordinates are stored in metres. Conversion belongs at the API boundary. */
#include "physics_bridge.h"
typedef ZpVec Point;
typedef ZpShape Shape;
#define CIRCLE ZP_CIRCLE
#define POLYGON ZP_POLYGON
#define EDGE ZP_EDGE
#define CHAIN ZP_CHAIN
static const ZxClass classes[] = {{.name = "CircleShape", .finalize = free},
                                  {.name = "PolygonShape", .finalize = free},
                                  {.name = "EdgeShape", .finalize = free},
                                  {.name = "ChainShape", .finalize = free}};
static const char *const names[] = {"circle", "polygon", "edge", "chain"};
static const LoveFunction circles[], polygons[], edges[], chains[];
static const LoveFunction *const methods[] = {circles, polygons, edges, chains};

double love_meter(ZxRuntime *r) {
  ZxValue value = love_registry(r, "physics.meter");
  return value.type == ZX_NUMBER ? value.number : 30;
}

LOVE_NATIVE(set_meter) {
  double scale = love_number(r, args, n, 0, "setMeter");
  if (!(scale > 0) || !isfinite(scale)) {
    zx_error("Invalid physics meter");
  }
  love_set_registry(r, "physics.meter", zx_number(scale));
  return love_nothing(r);
}

LOVE_NATIVE(get_meter) {
  return zx_number(love_meter(r));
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
#define NUM(i) love_number(r, args, n, i, __func__)
#define POINT(i) ((Point){NUM(i) / scale, NUM((i) + 1) / scale})

static ZxValue coordinates(ZxRuntime *r, Point p, double scale) {
  ZxValue pair[] = {zx_number(p.x * scale), zx_number(p.y * scale)};
  return love_values(r, pair, 2);
}

static Shape *allocate(ZpKind kind, size_t count) {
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

ZxValue love_wrap_shape(ZxRuntime *r, Shape *s) {
  return love_object(r, &classes[s->kind], s, classes[s->kind].name, methods[s->kind]);
}

static double radius(double value, double scale) {
  if (!(value > 0) || !isfinite(value)) {
    zx_error("Invalid circle radius");
  }
  return value / scale;
}

LOVE_NATIVE(new_circle) {
  double scale = love_meter(r);
  Point center = n == 1 ? (Point){0, 0} : POINT(0);
  double size = radius(NUM(n == 1 ? 0 : 2), scale);
  Shape *s = allocate(CIRCLE, 1);
  s->points[0] = center;
  s->radius = size;
  return love_wrap_shape(r, s);
}

LOVE_NATIVE(new_rectangle) {
  double scale = love_meter(r);
  Point center = n == 2 ? (Point){0, 0} : POINT(0);
  Point size = n == 2 ? POINT(0) : POINT(2);
  double angle = love_optional(r, args, n, 4, 0, "newRectangleShape");
  if (!(size.x > 0 && size.y > 0)) {
    zx_error("Invalid rectangle dimensions");
  }
  Shape *s = allocate(POLYGON, 4);
  for (int i = 0; i < 4; i++) {
    Point corner = {(i == 0 || i == 3 ? -0.5 : 0.5) * size.x,
                    (i < 2 ? -0.5 : 0.5) * size.y};
    s->points[i] = zp_world((ZpPose){center, angle}, corner);
  }
  return love_wrap_shape(r, s);
}

LOVE_NATIVE(new_edge) {
  double scale = love_meter(r);
  Point a = POINT(0), b = POINT(2);
  Shape *s = allocate(EDGE, 2);
  s->points[0] = a;
  s->points[1] = b;
  return love_wrap_shape(r, s);
}

static double coordinate(ZxRuntime *r, const ZxValue *args, size_t n, ZxValue table,
                         size_t i) {
  ZxValue value = zlua_is_table(table) ? zlua_table_get(table, zx_number(i + 1))
                                       : love_argument(args, n, i);
  double x = love_number(r, &value, 1, 0, "shape vertex");
  if (!isfinite(x)) {
    zx_error("Invalid vertex");
  }
  return x;
}

static ZxValue vertices(ZxRuntime *r, const ZxValue *args, size_t n, ZpKind kind,
                        int loop) {
  ZxValue table = love_argument(args, n, 0);
  size_t length = zlua_is_table(table) ? zlua_table_length(table) : n;
  size_t count = length / 2;
  if (length % 2 || count < 2 || ((loop || kind == POLYGON) && count < 3) ||
      (kind == POLYGON && count > 8)) {
    zx_error("Invalid shape vertex count");
  }
  double scale = love_meter(r);
  for (size_t i = 0; i < length; i++) {
    coordinate(r, args, n, table, i);
  }
  Shape *s = allocate(kind, count + loop);
  for (size_t i = 0; i < count; i++) {
    s->points[i] = (Point){coordinate(r, args, n, table, i * 2) / scale,
                           coordinate(r, args, n, table, i * 2 + 1) / scale};
  }
  if (kind == POLYGON) {
    s->count = zp_hull(s->points, count);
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
      Point delta = zp_sub(s->points[i], s->points[i - 1]);
      if (zp_dot(delta, delta) <= 0.005 * 0.005) {
        free(s);
        zx_error("Chain vertices too close");
      }
    }
  }
  return love_wrap_shape(r, s);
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
  return zx_number(SHAPE()->radius * love_meter(r));
}

LOVE_NATIVE(set_radius) {
  REQUIRE(CIRCLE)->radius = radius(NUM(1), love_meter(r));
  return love_nothing(r);
}

LOVE_NATIVE(set_point) {
  double scale = love_meter(r);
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
  return coordinates(r, s->points[i], love_meter(r));
}

LOVE_NATIVE(get_points) {
  Shape *s = SHAPE();
  double scale = love_meter(r);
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
  return love_wrap_shape(r, edge);
}

#define NEIGHBOR(field)                                                                \
  LOVE_NATIVE(set_##field) {                                                           \
    Shape *s = SHAPE();                                                                \
    double scale = love_meter(r);                                                      \
    int set = !love_is_nil(love_argument(args, n, 1));                                 \
    if (set) {                                                                         \
      s->field = POINT(1);                                                             \
    }                                                                                  \
    s->has_##field = set;                                                              \
    return love_nothing(r);                                                            \
  }                                                                                    \
  LOVE_NATIVE(get_##field) {                                                           \
    Shape *s = SHAPE();                                                                \
    return s->has_##field ? coordinates(r, s->field, love_meter(r)) : love_nothing(r); \
  }
NEIGHBOR(previous)
NEIGHBOR(next)

ZpShape *love_shape(ZxValue value) {
  return check_shape(&value, 1);
}

ZpShape *love_copy_shape(const ZpShape *shape) {
  Shape *copy = allocate(shape->kind, shape->count);
  memcpy(copy, shape, sizeof *shape + shape->count * sizeof(Point));
  return copy;
}

LOVE_NATIVE(test_point) {
  Shape *s = SHAPE();
  double scale = love_meter(r);
  return zx_boolean(zp_contains(s, (ZpPose){POINT(1), NUM(3)}, POINT(4)));
}

ZxValue love_bounds(ZxRuntime *r, ZpBounds box) {
  double scale = love_meter(r);
  ZxValue v[] = {zx_number(box.low.x * scale), zx_number(box.low.y * scale),
                 zx_number(box.high.x * scale), zx_number(box.high.y * scale)};
  return love_values(r, v, 4);
}

LOVE_NATIVE(bounds) {
  Shape *s = SHAPE();
  double scale = love_meter(r);
  size_t child = index_of(love_optional(r, args, n, 4, 1, "computeAABB"), children(s));
  return love_bounds(r, zp_bounds(s, (ZpPose){POINT(1), NUM(3)}, child));
}

ZxValue love_mass(ZxRuntime *r, ZpMass m) {
  double scale = love_meter(r);
  ZxValue v[] = {zx_number(m.center.x * scale), zx_number(m.center.y * scale),
                 zx_number(m.mass), zx_number(m.inertia * scale * scale)};
  return love_values(r, v, 4);
}

LOVE_NATIVE(mass) {
  return love_mass(r, zp_mass(SHAPE(), NUM(1)));
}

LOVE_NATIVE(ray_cast) {
  Shape *s = SHAPE();
  double scale = love_meter(r), fraction = NUM(5);
  size_t child = index_of(love_optional(r, args, n, 9, 1, "rayCast"), children(s));
  Point normal;
  if (!zp_ray(s, (ZpPose){POINT(6), NUM(8)}, child, POINT(1), POINT(3), &fraction,
              &normal)) {
    return love_nothing(r);
  }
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
