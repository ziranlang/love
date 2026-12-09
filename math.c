#include "love.h"
#include "ziran_math.h"

#include <math.h>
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
  double low = 1, high = floor(love_number(args, n, 0, "random"));
  if (n > 1) {
    low = floor(high);
    high = floor(love_number(args, n, 1, "random"));
  }
  return zx_number(floor(u * (high - low + 1)) + low);
}

LOVE_NATIVE(random_normal) {
  (void)r;
  (void)self;
  double deviation = love_optional(args, n, 0, 1, "randomNormal");
  double mean = love_optional(args, n, 1, 0, "randomNormal");
  return zx_number(zx_math_random_normal(random_state(), deviation, mean));
}

LOVE_NATIVE(set_random_seed) {
  (void)self;
  double low = love_number(args, n, 0, "setRandomSeed");
  double high = love_optional(args, n, 1, 0, "setRandomSeed");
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
  return zx_lua_pack(r, values, 2);
}

LOVE_NATIVE(noise) {
  (void)r;
  (void)self;
  double x = love_number(args, n, 0, "noise");
  double y = love_optional(args, n, 1, 0.5, "noise");
  double z = love_optional(args, n, 2, 0.5, "noise");
  return zx_number(zx_math_perlin(x, y, z) * 0.5 + 0.5);
}

LOVE_NATIVE(color_from_bytes) {
  (void)self;
  ZxValue values[4];
  size_t count = n < 4 ? n : 4;
  for (size_t i = 0; i < count; i++) {
    values[i] =
        zx_number(zx_math_color_from_byte(love_number(args, n, i, "colorFromBytes")));
  }
  return love_values(r, values, count);
}

LOVE_NATIVE(color_to_bytes) {
  (void)self;
  ZxValue values[4];
  size_t count = n < 4 ? n : 4;
  for (size_t i = 0; i < count; i++) {
    double c = love_number(args, n, i, "colorToBytes");
    values[i] = zx_number(zx_math_color_to_byte(c));
  }
  return love_values(r, values, count);
}

const LoveFunction love_math_functions[] = {
    {"math", "random", math_random},
    {"math", "randomNormal", random_normal},
    {"math", "setRandomSeed", set_random_seed},
    {"math", "getRandomSeed", get_random_seed},
    {"math", "noise", noise},
    {"math", "colorFromBytes", color_from_bytes},
    {"math", "colorToBytes", color_to_bytes},
    {NULL, NULL, NULL}};
