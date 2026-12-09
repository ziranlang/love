#include "love.h"

#include <math.h>
#include <stdint.h>

/* love.math.random uses xoshiro256** with LÖVE's seed split into two
   32-bit halves. */

static uint64_t state[4];
static double seed_low = 0xCBBF7A44, seed_high = 0x0139408D;
static int seeded;

static uint64_t splitmix(uint64_t *x) {
  uint64_t z = (*x += 0x9e3779b97f4a7c15ull);
  z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
  z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
  return z ^ (z >> 31);
}

static void seed(double low, double high) {
  seed_low = low;
  seed_high = high;
  uint64_t value = ((uint64_t)high << 32) | (uint64_t)low;
  for (int i = 0; i < 4; i++) {
    state[i] = splitmix(&value);
  }
  seeded = 1;
}

static uint64_t rotate(uint64_t x, int k) {
  return (x << k) | (x >> (64 - k));
}

static double unit(void) {
  if (!seeded) {
    seed(seed_low, seed_high);
  }
  uint64_t result = rotate(state[1] * 5, 7) * 9;
  uint64_t t = state[1] << 17;
  state[2] ^= state[0];
  state[3] ^= state[1];
  state[1] ^= state[2];
  state[0] ^= state[3];
  state[2] ^= t;
  state[3] = rotate(state[3], 45);
  return (double)(result >> 11) * (1.0 / 9007199254740992.0);
}

LOVE_NATIVE(math_random) {
  (void)r;
  (void)self;
  double u = unit();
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
  double a = unit(), b = unit();
  if (a < 1e-300) {
    a = 1e-300;
  }
  return zx_number(sqrt(-2 * log(a)) * cos(2 * M_PI * b) * deviation + mean);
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

static const unsigned char permutation[256] = {
    151, 160, 137, 91,  90,  15,  131, 13,  201, 95,  96,  53,  194, 233, 7,   225,
    140, 36,  103, 30,  69,  142, 8,   99,  37,  240, 21,  10,  23,  190, 6,   148,
    247, 120, 234, 75,  0,   26,  197, 62,  94,  252, 219, 203, 117, 35,  11,  32,
    57,  177, 33,  88,  237, 149, 56,  87,  174, 20,  125, 136, 171, 168, 68,  175,
    74,  165, 71,  134, 139, 48,  27,  166, 77,  146, 158, 231, 83,  111, 229, 122,
    60,  211, 133, 230, 220, 105, 92,  41,  55,  46,  245, 40,  244, 102, 143, 54,
    65,  25,  63,  161, 1,   216, 80,  73,  209, 76,  132, 187, 208, 89,  18,  169,
    200, 196, 135, 130, 116, 188, 159, 86,  164, 100, 109, 198, 173, 186, 3,   64,
    52,  217, 226, 250, 124, 123, 5,   202, 38,  147, 118, 126, 255, 82,  85,  212,
    207, 206, 59,  227, 47,  16,  58,  17,  182, 189, 28,  42,  223, 183, 170, 213,
    119, 248, 152, 2,   44,  154, 163, 70,  221, 153, 101, 155, 167, 43,  172, 9,
    129, 22,  39,  253, 19,  98,  108, 110, 79,  113, 224, 232, 178, 185, 112, 104,
    218, 246, 97,  228, 251, 34,  242, 193, 238, 210, 144, 12,  191, 179, 162, 241,
    81,  51,  145, 235, 249, 14,  239, 107, 49,  192, 214, 31,  181, 199, 106, 157,
    184, 84,  204, 176, 115, 121, 50,  45,  127, 4,   150, 254, 138, 236, 205, 93,
    222, 114, 67,  29,  24,  72,  243, 141, 128, 195, 78,  66,  215, 61,  156, 180};

static int hash(int i) {
  return permutation[i & 255];
}

static double fade(double t) {
  return t * t * t * (t * (t * 6 - 15) + 10);
}

static double gradient(int h, double x, double y, double z) {
  int k = h & 15;
  double u = k < 8 ? x : y, v = k < 4 ? y : (k == 12 || k == 14) ? x : z;
  return ((k & 1) ? -u : u) + ((k & 2) ? -v : v);
}

static double perlin(double x, double y, double z) {
  int X = (int)floor(x), Y = (int)floor(y), Z = (int)floor(z);
  x -= floor(x);
  y -= floor(y);
  z -= floor(z);
  double u = fade(x), v = fade(y), w = fade(z);
  int A = hash(X) + Y, AA = hash(A) + Z, AB = hash(A + 1) + Z;
  int B = hash(X + 1) + Y, BA = hash(B) + Z, BB = hash(B + 1) + Z;
#define LERP(t, a, b) ((a) + (t) * ((b) - (a)))
  double result = LERP(
      w,
      LERP(v, LERP(u, gradient(hash(AA), x, y, z), gradient(hash(BA), x - 1, y, z)),
           LERP(u, gradient(hash(AB), x, y - 1, z),
                gradient(hash(BB), x - 1, y - 1, z))),
      LERP(v,
           LERP(u, gradient(hash(AA + 1), x, y, z - 1),
                gradient(hash(BA + 1), x - 1, y, z - 1)),
           LERP(u, gradient(hash(AB + 1), x, y - 1, z - 1),
                gradient(hash(BB + 1), x - 1, y - 1, z - 1))));
#undef LERP
  return result;
}

LOVE_NATIVE(noise) {
  (void)r;
  (void)self;
  double x = love_number(args, n, 0, "noise");
  double y = love_optional(args, n, 1, 0.5, "noise");
  double z = love_optional(args, n, 2, 0.5, "noise");
  return zx_number(perlin(x, y, z) * 0.5 + 0.5);
}

LOVE_NATIVE(color_from_bytes) {
  (void)self;
  ZxValue values[4];
  size_t count = n < 4 ? n : 4;
  for (size_t i = 0; i < count; i++) {
    values[i] = zx_number(love_number(args, n, i, "colorFromBytes") / 255.0);
  }
  return love_values(r, values, count);
}

LOVE_NATIVE(color_to_bytes) {
  (void)self;
  ZxValue values[4];
  size_t count = n < 4 ? n : 4;
  for (size_t i = 0; i < count; i++) {
    double c = love_number(args, n, i, "colorToBytes");
    values[i] = zx_number(floor((c < 0 ? 0 : c > 1 ? 1 : c) * 255 + 0.5));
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
