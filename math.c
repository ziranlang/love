#include "love.h"
#include "ziran_math.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

/* love.math.random uses xoshiro256** with LÖVE's seed split into two
   32-bit halves. */

static ZxMathRandom state;
static double seed_low = 0xCBBF7A44, seed_high = 0x0139408D;
static int seeded;

static void seed(double low, double high) {
  seed_low = low;
  seed_high = high;
  zx_math_random_seed(&state, ((uint64_t)high << 32) | (uint64_t)low);
  seeded = 1;
}

static ZxMathRandom *random_state(void) {
  if (!seeded) {
    seed(seed_low, seed_high);
  }
  return &state;
}

LOVE_NATIVE(math_random) {
  (void)r;
  (void)self;
  double u = zx_math_random_unit(random_state());
  if (!n) {
    return zx_number(u);
  }
  double low = 1, high = floor(love_number(r, args, n, 0, "random"));
  if (n > 1) {
    low = floor(high);
    high = floor(love_number(r, args, n, 1, "random"));
  }
  return zx_number(floor(u * (high - low + 1)) + low);
}

LOVE_NATIVE(random_normal) {
  (void)r;
  (void)self;
  double deviation = love_optional(r, args, n, 0, 1, "randomNormal");
  double mean = love_optional(r, args, n, 1, 0, "randomNormal");
  return zx_number(zx_math_random_normal(random_state(), deviation, mean));
}

LOVE_NATIVE(set_random_seed) {
  (void)self;
  double low = love_number(r, args, n, 0, "setRandomSeed");
  double high = love_optional(r, args, n, 1, 0, "setRandomSeed");
  if (n < 2) {
    high = floor(low / 4294967296.0);
    low = fmod(low, 4294967296.0);
  }
  seed(low, high);
  return love_nothing(r);
}

LOVE_NATIVE(get_random_seed) {
  (void)self;
  (void)args;
  (void)n;
  ZxValue values[] = {zx_number(seed_low), zx_number(seed_high)};
  return zlua_pack(r, values, 2);
}

LOVE_NATIVE(noise) {
  (void)r;
  (void)self;
  double x = love_number(r, args, n, 0, "noise");
  double y = love_optional(r, args, n, 1, 0.5, "noise");
  double z = love_optional(r, args, n, 2, 0.5, "noise");
  return zx_number(zx_math_perlin(x, y, z) * 0.5 + 0.5);
}

LOVE_NATIVE(color_from_bytes) {
  (void)self;
  ZxValue values[4];
  size_t count = n < 4 ? n : 4;
  for (size_t i = 0; i < count; i++) {
    values[i] = zx_number(
        zx_math_color_from_byte(love_number(r, args, n, i, "colorFromBytes")));
  }
  return love_values(r, values, count);
}

LOVE_NATIVE(color_to_bytes) {
  (void)self;
  ZxValue values[4];
  size_t count = n < 4 ? n : 4;
  for (size_t i = 0; i < count; i++) {
    double c = love_number(r, args, n, i, "colorToBytes");
    values[i] = zx_number(zx_math_color_to_byte(c));
  }
  return love_values(r, values, count);
}

/* Random objects run independent xoshiro256** streams with LÖVE's seed
   split and a hex state string matching LÖVE's Random:getState. */

typedef struct {
  ZxMathRandom state;
  double seed_low, seed_high;
} LoveRandom;

static void random_finalize(void *data) {
  free(data);
}

const ZxClass love_random_class = {.name = "Random", .finalize = random_finalize};

static void random_seed(LoveRandom *random, double low, double high) {
  random->seed_low = low;
  random->seed_high = high;
  zx_math_random_seed(&random->state, ((uint64_t)high << 32) | (uint64_t)low);
}

LOVE_NATIVE(random_object_set_seed) {
  LoveRandom *random = love_check(args, n, 0, &love_random_class, "setSeed");
  double low = love_number(r, args, n, 1, "setSeed");
  double high = love_optional(r, args, n, 2, 0, "setSeed");
  if (n < 3) {
    high = floor(low / 4294967296.0);
    low = fmod(low, 4294967296.0);
  }
  random_seed(random, low, high);
  return love_nothing(r);
}

LOVE_NATIVE(random_object_get_seed) {
  LoveRandom *random = love_check(args, n, 0, &love_random_class, "getSeed");
  ZxValue values[] = {zx_number(random->seed_low), zx_number(random->seed_high)};
  return zlua_pack(r, values, 2);
}

static ZxValue random_state_text(ZxRuntime *r, const ZxMathRandom *random) {
  char text[sizeof random->words * 2 + 1];
  for (size_t i = 0; i < 4; i++) {
    snprintf(text + i * 16, 17, "%016llx", (unsigned long long)random->words[i]);
  }
  return love_text(r, text);
}

static void random_state_parse(ZxRuntime *r, ZxMathRandom *random, const ZxValue *args,
                               size_t n, size_t index, const char *function) {
  size_t length;
  char *text = love_string(r, args, n, index, &length, function);
  ZxMathRandom parsed = {{0}};
  int valid = length == 64;
  uint64_t nonzero = 0;
  for (size_t i = 0; valid && i < length; i++) {
    unsigned char c = (unsigned char)text[i];
    int digit = c >= '0' && c <= '9'   ? c - '0'
                : c >= 'a' && c <= 'f' ? c - 'a' + 10
                : c >= 'A' && c <= 'F' ? c - 'A' + 10
                                       : -1;
    if (digit < 0) {
      valid = 0;
      break;
    }
    parsed.words[i / 16] = (parsed.words[i / 16] << 4) | (uint64_t)digit;
  }
  free(text);
  for (size_t i = 0; i < 4; i++) {
    nonzero |= parsed.words[i];
  }
  if (!valid || !nonzero) {
    zx_error("bad random state string");
  }
  *random = parsed;
}

LOVE_NATIVE(get_random_state) {
  return random_state_text(r, random_state());
}

LOVE_NATIVE(set_random_state) {
  random_state_parse(r, random_state(), args, n, 0, "setRandomState");
  return love_nothing(r);
}

LOVE_NATIVE(random_object_get_state) {
  LoveRandom *random = love_check(args, n, 0, &love_random_class, "getState");
  return random_state_text(r, &random->state);
}

LOVE_NATIVE(random_object_set_state) {
  LoveRandom *random = love_check(args, n, 0, &love_random_class, "setState");
  random_state_parse(r, &random->state, args, n, 1, "setState");
  return love_nothing(r);
}

LOVE_NATIVE(random_object_random) {
  LoveRandom *random = love_check(args, n, 0, &love_random_class, "random");
  double u = zx_math_random_unit(&random->state);
  if (n < 2) {
    return zx_number(u);
  }
  double low = 1, high = floor(love_number(r, args, n, 1, "random"));
  if (n > 2) {
    low = floor(high);
    high = floor(love_number(r, args, n, 2, "random"));
  }
  return zx_number(floor(u * (high - low + 1)) + low);
}

LOVE_NATIVE(random_object_normal) {
  LoveRandom *random = love_check(args, n, 0, &love_random_class, "randomNormal");
  double deviation = love_optional(r, args, n, 1, 1, "randomNormal");
  double mean = love_optional(r, args, n, 2, 0, "randomNormal");
  return zx_number(zx_math_random_normal(&random->state, deviation, mean));
}

const LoveFunction random_methods[] = {{NULL, "random", random_object_random},
                                       {NULL, "randomNormal", random_object_normal},
                                       {NULL, "setSeed", random_object_set_seed},
                                       {NULL, "getSeed", random_object_get_seed},
                                       {NULL, "getState", random_object_get_state},
                                       {NULL, "setState", random_object_set_state},
                                       {NULL, NULL, NULL}};

LOVE_NATIVE(new_random) {
  (void)self;
  LoveRandom *random = malloc(sizeof *random);
  if (!random) {
    zx_error("out of memory");
  }
  double low = love_optional(r, args, n, 0, 0xCBBF7A44, "newRandom");
  double high = love_optional(r, args, n, 1, 0, "newRandom");
  if (n == 1) {
    high = floor(low / 4294967296.0);
    low = fmod(low, 4294967296.0);
  }
  random_seed(random, low, high);
  return love_object(r, &love_random_class, random, "love.random.methods",
                     random_methods);
}

/* Polygon helpers share LÖVE's argument shapes: numbers, one flat table,
   or one table of {x, y} vertices. */

typedef struct {
  double *xy;
  /* Vertex count; xy always holds twice as many coordinates. */
  size_t points, capacity;
} Outline;

static void outline_add(Outline *o, double x, double y) {
  if (o->points + 1 > o->capacity) {
    o->capacity = o->capacity ? o->capacity * 2 : 32;
    o->xy = realloc(o->xy, o->capacity * 2 * sizeof *o->xy);
    if (!o->xy) {
      zx_error("out of memory");
    }
  }
  o->xy[o->points * 2] = x;
  o->xy[o->points * 2 + 1] = y;
  o->points++;
}

static void outline_collect(ZxRuntime *r, const ZxValue *args, size_t n, Outline *o,
                            const char *function) {
  ZxValue first = love_argument(args, n, 0);
  if (zlua_is_table(first)) {
    ZxValue vertex = zlua_table_get(first, zx_number(1));
    if (zlua_is_table(vertex)) {
      size_t count = zlua_table_length(first);
      for (size_t i = 1; i <= count; i++) {
        ZxValue point = zlua_table_get(first, zx_number((double)i));
        double x, y;
        if (!zlua_tonumber(r, zlua_table_get(point, zx_number(1)), &x) ||
            !zlua_tonumber(r, zlua_table_get(point, zx_number(2)), &y)) {
          zx_error("bad coordinates given to '%s'", function);
        }
        outline_add(o, x, y);
      }
      return;
    }
    size_t length = zlua_table_length(first);
    for (size_t i = 1; i + 1 <= length; i += 2) {
      double x, y;
      if (!zlua_tonumber(r, zlua_table_get(first, zx_number((double)i)), &x) ||
          !zlua_tonumber(r, zlua_table_get(first, zx_number((double)i + 1)), &y)) {
        zx_error("bad coordinates given to '%s'", function);
      }
      outline_add(o, x, y);
    }
    return;
  }
  (void)r;
  for (size_t i = 0; i + 1 < n; i += 2) {
    outline_add(o, love_number(r, args, n, i, function),
                love_number(r, args, n, i + 1, function));
  }
}

static double outline_area(const double *xy, size_t points) {
  double area = 0;
  for (size_t i = 0; i < points; i++) {
    size_t next = i + 1 == points ? 0 : i + 1;
    area += xy[i * 2] * xy[next * 2 + 1] - xy[next * 2] * xy[i * 2 + 1];
  }
  return area;
}

/* Convex polygons turn left at every vertex, ignoring collinear edges. */
static int outline_convex(const double *xy, size_t points) {
  int sign = 0;
  for (size_t i = 0; i < points; i++) {
    size_t previous = i == 0 ? points - 1 : i - 1;
    size_t next = i + 1 == points ? 0 : i + 1;
    double cross = (xy[i * 2] - xy[previous * 2]) * (xy[next * 2 + 1] - xy[i * 2 + 1]) -
                   (xy[i * 2 + 1] - xy[previous * 2 + 1]) * (xy[next * 2] - xy[i * 2]);
    if (cross > 1e-12) {
      if (sign < 0) {
        return 0;
      }
      sign = 1;
    } else if (cross < -1e-12) {
      if (sign > 0) {
        return 0;
      }
      sign = -1;
    }
  }
  return 1;
}

LOVE_NATIVE(is_convex) {
  (void)r;
  (void)self;
  Outline o = {0};
  outline_collect(r, args, n, &o, "isConvex");
  int convex = o.points >= 3 && outline_convex(o.xy, o.points);
  free(o.xy);
  return zx_boolean(convex);
}

/* Ear clipping: repeatedly cuts a convex ear whose triangle covers no
   other vertex, so concave outlines decompose correctly too. */
LOVE_NATIVE(triangulate) {
  (void)self;
  Outline o = {0};
  outline_collect(r, args, n, &o, "triangulate");
  if (o.points < 3) {
    free(o.xy);
    zx_error("Need at least three vertices to triangulate a polygon");
  }
  int ccw = outline_area(o.xy, o.points) > 0;
  size_t count = o.points;
  size_t *index = malloc(count * sizeof *index);
  double *triangles = malloc((count - 2) * 6 * sizeof *triangles);
  if (!index || !triangles) {
    free(index);
    free(triangles);
    free(o.xy);
    zx_error("out of memory");
  }
  for (size_t i = 0; i < count; i++) {
    index[i] = i;
  }
  size_t used = count, out = 0, guard = 0;
  while (used > 3 && guard++ <= count * count) {
    int cut = 0;
    for (size_t i = 0; i < used; i++) {
      size_t a = index[(i + used - 1) % used], b = index[i], c = index[(i + 1) % used];
      double ax = o.xy[a * 2], ay = o.xy[a * 2 + 1];
      double bx = o.xy[b * 2], by = o.xy[b * 2 + 1];
      double cx = o.xy[c * 2], cy = o.xy[c * 2 + 1];
      double cross = (bx - ax) * (cy - ay) - (by - ay) * (cx - ax);
      double turn = ccw ? cross : -cross;
      if (turn <= 1e-12) {
        continue;
      }
      int contains = 0;
      for (size_t k = 0; k < used && !contains; k++) {
        size_t v = index[k];
        if (v == a || v == b || v == c) {
          continue;
        }
        double px = o.xy[v * 2], py = o.xy[v * 2 + 1];
        double d1 = (bx - ax) * (py - ay) - (by - ay) * (px - ax);
        double d2 = (cx - bx) * (py - by) - (cy - by) * (px - bx);
        double d3 = (ax - cx) * (py - cy) - (ay - cy) * (px - cx);
        contains = ccw ? d1 >= -1e-12 && d2 >= -1e-12 && d3 >= -1e-12
                       : d1 <= 1e-12 && d2 <= 1e-12 && d3 <= 1e-12;
      }
      if (contains) {
        continue;
      }
      double *t = triangles + out * 6;
      t[0] = ax;
      t[1] = ay;
      t[2] = bx;
      t[3] = by;
      t[4] = cx;
      t[5] = cy;
      out++;
      memmove(index + i, index + i + 1, (used - i - 1) * sizeof *index);
      used--;
      cut = 1;
      break;
    }
    if (!cut) {
      break;
    }
  }
  if (used == 3) {
    double *t = triangles + out * 6;
    for (int k = 0; k < 3; k++) {
      t[k * 2] = o.xy[index[k] * 2];
      t[k * 2 + 1] = o.xy[index[k] * 2 + 1];
    }
    out++;
  }
  free(index);
  free(o.xy);
  if (!out) {
    free(triangles);
    zx_error("polygon is degenerate");
  }
  ZxValue values[] = {zlua_table(r, out, 0), zx_void()};
  ZxRoots roots = {r->roots, values, 2};
  r->roots = &roots;
  for (size_t i = 0; i < out; i++) {
    values[1] = zlua_table(r, 6, 0);
    for (size_t j = 0; j < 6; j++) {
      zlua_table_set(r, values[1], zx_number((double)j + 1),
                     zx_number(triangles[i * 6 + j]));
    }
    zlua_table_set(r, values[0], zx_number((double)i + 1), values[1]);
  }
  r->roots = roots.parent;
  free(triangles);
  return values[0];
}

/* LÖVE 11 uses the piecewise sRGB transfer function; alpha stays linear. */
static double gamma_transfer(double value, int to_linear) {
  if (to_linear) {
    return value <= 0.04045 ? value / 12.92 : pow((value + 0.055) / 1.055, 2.4);
  }
  return value <= 0.0031308 ? value * 12.92 : 1.055 * pow(value, 1.0 / 2.4) - 0.055;
}

static ZxValue gamma_convert(ZxRuntime *r, const ZxValue *args, size_t n, int to_linear,
                             const char *function) {
  ZxValue first = love_argument(args, n, 0);
  int table = zlua_is_table(first);
  size_t channels = table ? zlua_table_length(first) : n;
  if (!channels) {
    zx_error("bad argument #1 to '%s' (number expected)", function);
  }
  if (channels > 4) {
    channels = 4;
  }
  ZxValue values[4];
  for (size_t i = 0; i < channels; i++) {
    double channel;
    ZxValue value = table ? zlua_table_get(first, zx_number((double)i + 1)) : args[i];
    if (!zlua_tonumber(r, value, &channel)) {
      zx_error("bad color given to '%s'", function);
    }
    channel = fmin(1, fmax(0, channel));
    values[i] = zx_number(i < 3 ? gamma_transfer(channel, to_linear) : channel);
  }
  return love_values(r, values, channels);
}

LOVE_NATIVE(gamma_to_linear) {
  (void)self;
  return gamma_convert(r, args, n, 1, "gammaToLinear");
}

LOVE_NATIVE(linear_to_gamma) {
  (void)self;
  return gamma_convert(r, args, n, 0, "linearToGamma");
}

const LoveFunction love_math_functions[] = {
    {"math", "random", math_random},
    {"math", "randomNormal", random_normal},
    {"math", "setRandomSeed", set_random_seed},
    {"math", "getRandomSeed", get_random_seed},
    {"math", "getRandomState", get_random_state},
    {"math", "setRandomState", set_random_state},
    {"math", "noise", noise},
    {"math", "colorFromBytes", color_from_bytes},
    {"math", "colorToBytes", color_to_bytes},
    {"math", "isConvex", is_convex},
    {"math", "triangulate", triangulate},
    {"math", "gammaToLinear", gamma_to_linear},
    {"math", "linearToGamma", linear_to_gamma},
    {"math", "newRandom", new_random},
    {"math", "newRandomGenerator", new_random},
    /* The Random methods belong to instances; these rows keep the class
       discoverable and reserve the names. */
    {NULL, NULL, NULL}};
