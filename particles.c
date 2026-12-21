#include "love.h"
#include "ziran_math.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
  double x, y;
} Vector;

typedef struct {
  double min, max;
} Range;

typedef struct {
  Vector position, origin, velocity, acceleration;
  double age, lifetime, damping, radial, tangential, rotation, spin_start, spin_end;
  double size_start, size_end;
} Particle;

typedef struct {
  ZxValue texture, *quads;
  size_t quad_count, count, capacity;
  Particle *items;
  int active, insert, distribution, relative_direction, relative_rotation,
      custom_offset;
  double rate, accumulated, lifetime, elapsed, direction, spread, angle;
  Vector position, previous, area, offset, acceleration_min, acceleration_max;
  Range life, speed, damping, radial, tangential, rotation, spin;
  double spin_variation, size_variation, sizes[8], colors[8][4];
  size_t size_count, color_count;
} Emitter;

static const char *const modes[] = {"top", "bottom", "random", NULL};
static const char *const areas[] = {
    "none", "uniform", "normal", "ellipse", "borderellipse", "borderrectangle", NULL};
static const LoveFunction methods[];

static void finalize(void *data) {
  Emitter *e = data;
  free(e->items);
  free(e->quads);
  free(e);
}

static void trace(void *data, void (*mark)(ZxValue)) {
  Emitter *e = data;
  mark(e->texture);
  for (size_t i = 0; i < e->quad_count; i++) {
    mark(e->quads[i]);
  }
}

static const ZxClass emitter_class = {
    .name = "ParticleSystem", .trace = trace, .finalize = finalize};
#define EMITTER() ((Emitter *)love_check(args, n, 0, &emitter_class, __func__))
#define NUMBER(i) love_number(r, args, n, i, __func__)
#define OPTIONAL(i, v) love_optional(r, args, n, i, v, __func__)

static size_t capacity(double value) {
  if (!(value >= 1 && value <= 16777215)) {
    zx_error("Invalid particle buffer size");
  }
  return (size_t)value;
}

static void offset(Emitter *e) {
  if (e->custom_offset) {
    return;
  }
  LoveTexture *t = love_drawable_texture(e->texture);
  LoveQuad *q = e->quad_count ? zx_userdata_data(e->quads[0], &love_quad_class) : NULL;
  e->offset = (Vector){(q ? q->width : t->width) / 2, (q ? q->height : t->height) / 2};
}

static ZxValue create(ZxRuntime *r, Emitter settings) {
  Emitter *e = malloc(sizeof *e);
  if (!e) {
    zx_error("out of memory");
  }
  *e = settings;
  e->count = 0;
  e->elapsed = e->accumulated = 0;
  e->items = calloc(e->capacity, sizeof(Particle));
  e->quads = e->quad_count ? malloc(e->quad_count * sizeof(ZxValue)) : NULL;
  if (!e->items || (e->quad_count && !e->quads)) {
    finalize(e);
    zx_error("out of memory");
  }
  if (e->quads) {
    memcpy(e->quads, settings.quads, e->quad_count * sizeof(ZxValue));
  }
  offset(e);
  return love_object(r, &emitter_class, e, "ParticleSystem", methods);
}

LOVE_NATIVE(new_particles) {
  if (!love_drawable_texture(love_argument(args, n, 0))) {
    zx_error("Texture expected");
  }
  return create(r, (Emitter){.texture = args[0],
                             .capacity = capacity(OPTIONAL(1, 1000)),
                             .active = 1,
                             .lifetime = -1,
                             .sizes = {1},
                             .colors = {{1, 1, 1, 1}},
                             .size_count = 1,
                             .color_count = 1});
}

LOVE_NATIVE(copy_particles) {
  return create(r, *EMITTER());
}

LOVE_NATIVE(set_buffer) {
  Emitter *e = EMITTER();
  size_t size = capacity(NUMBER(1));
  Particle *items = calloc(size, sizeof *items);
  if (!items) {
    zx_error("out of memory");
  }
  free(e->items);
  e->items = items;
  e->capacity = size;
  e->count = 0;
  e->elapsed = e->accumulated = 0;
  return love_nothing(r);
}

LOVE_NATIVE(get_buffer) {
  return zx_number(EMITTER()->capacity);
}

LOVE_NATIVE(get_count) {
  return zx_number(EMITTER()->count);
}

LOVE_NATIVE(get_texture) {
  return EMITTER()->texture;
}

LOVE_NATIVE(set_texture) {
  Emitter *e = EMITTER();
  if (!love_drawable_texture(love_argument(args, n, 1))) {
    zx_error("Texture expected");
  }
  e->texture = args[1];
  offset(e);
  return love_nothing(r);
}

static int option(ZxRuntime *r, const ZxValue *args, size_t n,
                  const char *const names[]) {
  char *name = love_string(r, args, n, 1, NULL, "ParticleSystem");
  for (int i = 0; names[i]; i++) {
    if (!strcmp(name, names[i])) {
      free(name);
      return i;
    }
  }
  free(name);
  zx_error("Invalid particle mode");
}

LOVE_NATIVE(set_insert) {
  EMITTER()->insert = option(r, args, n, modes);
  return love_nothing(r);
}

LOVE_NATIVE(get_insert) {
  return love_text(r, modes[EMITTER()->insert]);
}

LOVE_NATIVE(set_area) {
  Emitter *e = EMITTER();
  int distribution = option(r, args, n, areas);
  Vector area = {distribution ? NUMBER(2) : 0, distribution ? NUMBER(3) : 0};
  double angle = OPTIONAL(4, 0);
  if (area.x < 0 || area.y < 0) {
    zx_error("Invalid emission area");
  }
  e->distribution = distribution;
  e->area = area;
  e->angle = angle;
  e->relative_direction = love_boolean(args, n, 5, 0);
  return love_nothing(r);
}

LOVE_NATIVE(get_area) {
  Emitter *e = EMITTER();
  ZxValue result[] = {love_text(r, areas[e->distribution]), zx_number(e->area.x),
                      zx_number(e->area.y), zx_number(e->angle),
                      zx_boolean(e->relative_direction)};
  return love_values(r, result, 5);
}

static ZxValue pair(ZxRuntime *r, double x, double y) {
  ZxValue values[] = {zx_number(x), zx_number(y)};
  return love_values(r, values, 2);
}

#define RANGE(field)                                                                   \
  LOVE_NATIVE(set_##field) {                                                           \
    Emitter *e = EMITTER();                                                            \
    double low = NUMBER(1);                                                            \
    e->field = (Range){low, OPTIONAL(2, low)};                                         \
    return love_nothing(r);                                                            \
  }                                                                                    \
  LOVE_NATIVE(get_##field) {                                                           \
    Range a = EMITTER()->field;                                                        \
    return pair(r, a.min, a.max);                                                      \
  }
RANGE(speed)
RANGE(life)
RANGE(rotation)
RANGE(spin)
RANGE(damping)
RANGE(radial)
RANGE(tangential)

#define SCALAR(field, valid)                                                           \
  LOVE_NATIVE(set_##field) {                                                           \
    Emitter *e = EMITTER();                                                            \
    double value = NUMBER(1);                                                          \
    if (!isfinite(value) || !(valid)) {                                                \
      zx_error("Invalid particle " #field);                                            \
    }                                                                                  \
    e->field = value;                                                                  \
    return love_nothing(r);                                                            \
  }                                                                                    \
  LOVE_NATIVE(get_##field) {                                                           \
    return zx_number(EMITTER()->field);                                                \
  }
SCALAR(direction, 1)
SCALAR(spread, 1)
SCALAR(rate, value >= 0)
SCALAR(size_variation, value >= 0 && value <= 1)
SCALAR(spin_variation, value >= 0 && value <= 1)

LOVE_NATIVE(set_lifetime) {
  Emitter *e = EMITTER();
  e->lifetime = NUMBER(1);
  e->elapsed = 0;
  return love_nothing(r);
}

LOVE_NATIVE(get_lifetime) {
  return zx_number(EMITTER()->lifetime);
}

LOVE_NATIVE(set_position) {
  Emitter *e = EMITTER();
  e->previous = e->position = (Vector){NUMBER(1), NUMBER(2)};
  return love_nothing(r);
}

LOVE_NATIVE(move_to) {
  EMITTER()->position = (Vector){NUMBER(1), NUMBER(2)};
  return love_nothing(r);
}

LOVE_NATIVE(get_position) {
  Vector v = EMITTER()->position;
  return pair(r, v.x, v.y);
}

LOVE_NATIVE(set_offset) {
  Emitter *e = EMITTER();
  e->offset = (Vector){NUMBER(1), NUMBER(2)};
  e->custom_offset = 1;
  return love_nothing(r);
}

LOVE_NATIVE(get_offset) {
  Vector v = EMITTER()->offset;
  return pair(r, v.x, v.y);
}

LOVE_NATIVE(set_relative) {
  EMITTER()->relative_rotation = love_boolean(args, n, 1, 0);
  return love_nothing(r);
}

LOVE_NATIVE(get_relative) {
  return zx_boolean(EMITTER()->relative_rotation);
}

LOVE_NATIVE(set_acceleration) {
  Emitter *e = EMITTER();
  Vector low = {NUMBER(1), NUMBER(2)}, high = {OPTIONAL(3, low.x), OPTIONAL(4, low.y)};
  e->acceleration_min = low;
  e->acceleration_max = high;
  return love_nothing(r);
}

LOVE_NATIVE(get_acceleration) {
  Emitter *e = EMITTER();
  Vector a = e->acceleration_min, b = e->acceleration_max;
  ZxValue values[] = {zx_number(a.x), zx_number(a.y), zx_number(b.x), zx_number(b.y)};
  return love_values(r, values, 4);
}

LOVE_NATIVE(set_sizes) {
  Emitter *e = EMITTER();
  if (n < 2 || n > 9) {
    zx_error("Expected 1 to 8 particle sizes");
  }
  double sizes[8];
  for (size_t i = 1; i < n; i++) {
    sizes[i - 1] = NUMBER(i);
  }
  e->size_count = n - 1;
  memcpy(e->sizes, sizes, (n - 1) * sizeof(double));
  return love_nothing(r);
}

LOVE_NATIVE(get_sizes) {
  Emitter *e = EMITTER();
  ZxValue result[8];
  for (size_t i = 0; i < e->size_count; i++) {
    result[i] = zx_number(e->sizes[i]);
  }
  return love_values(r, result, e->size_count);
}

LOVE_NATIVE(set_colors) {
  Emitter *e = EMITTER();
  int tables = n > 1 && zlua_is_table(args[1]);
  size_t count = tables ? n - 1 : (n - 1) / 4;
  if (!count || count > 8 || (!tables && (n - 1) % 4)) {
    zx_error("Expected 1 to 8 RGBA colors");
  }
  double colors[8][4];
  for (size_t i = 0; i < count; i++) {
    if (tables && !zlua_is_table(args[i + 1])) {
      zx_error("Expected a color table");
    }
    for (size_t j = 0; j < 4; j++) {
      ZxValue channel =
          tables ? zlua_table_get(args[i + 1], zx_number(j + 1)) : args[1 + 4 * i + j];
      colors[i][j] = j == 3 ? love_optional(r, &channel, 1, 0, 1, "setColors")
                            : love_number(r, &channel, 1, 0, "setColors");
    }
  }
  memcpy(e->colors, colors, count * sizeof colors[0]);
  e->color_count = count;
  return love_nothing(r);
}

LOVE_NATIVE(get_colors) {
  Emitter *e = EMITTER();
  ZxValue result[8] = {0};
  ZxRoots roots = {r->roots, result, 8};
  r->roots = &roots;
  for (size_t i = 0; i < e->color_count; i++) {
    result[i] = zlua_table(r, 4, 0);
    for (size_t j = 0; j < 4; j++) {
      zlua_table_set(r, result[i], zx_number(j + 1), zx_number(e->colors[i][j]));
    }
  }
  ZxValue packed = love_values(r, result, e->color_count);
  r->roots = roots.parent;
  return packed;
}

LOVE_NATIVE(set_quads) {
  Emitter *e = EMITTER();
  int table = n > 1 && zlua_is_table(args[1]);
  size_t count = table ? zlua_table_length(args[1]) : n - 1;
  for (size_t i = 0; i < count; i++) {
    ZxValue q = table ? zlua_table_get(args[1], zx_number(i + 1)) : args[i + 1];
    love_check(&q, 1, 0, &love_quad_class, "setQuads");
  }
  ZxValue *quads = count ? calloc(count, sizeof *quads) : NULL;
  if (count && !quads) {
    zx_error("out of memory");
  }
  for (size_t i = 0; i < count; i++) {
    quads[i] = table ? zlua_table_get(args[1], zx_number(i + 1)) : args[i + 1];
  }
  free(e->quads);
  e->quads = quads;
  e->quad_count = count;
  offset(e);
  return love_nothing(r);
}

LOVE_NATIVE(get_quads) {
  Emitter *e = EMITTER();
  ZxValue table = zlua_table(r, e->quad_count, 0);
  for (size_t i = 0; i < e->quad_count; i++) {
    zlua_table_set(r, table, zx_number(i + 1), e->quads[i]);
  }
  return table;
}

static ZxMathRandom random_state;

static double unit(void) {
  static int initialized;
  if (!initialized) {
    zx_math_random_seed(&random_state, 0x50415254);
    initialized = 1;
  }
  return zx_math_random_unit(&random_state);
}

static double mix(double a, double b, double t) {
  return a + (b - a) * t;
}

static double sample(Range range) {
  return mix(range.min, range.max, unit());
}

static Vector scatter(const Emitter *e) {
  double x = 0, y = 0, w = e->area.x, h = e->area.y;
  switch (e->distribution) {
  case 1:
    x = mix(-w, w, unit());
    y = mix(-h, h, unit());
    break;
  case 2:
    x = zx_math_random_normal(&random_state, w, 0);
    y = zx_math_random_normal(&random_state, h, 0);
    break;
  case 3:
  case 4: {
    double a = unit() * 6.283185307179586,
           radius = e->distribution == 3 ? sqrt(unit()) : 1;
    x = w * radius * cos(a);
    y = h * radius * sin(a);
    break;
  }
  case 5:
    if (unit() * (w + h) < w) {
      x = mix(-w, w, unit());
      y = unit() < 0.5 ? h : -h;
    } else {
      x = unit() < 0.5 ? w : -w;
      y = mix(-h, h, unit());
    }
    break;
  }
  return (Vector){x * cos(e->angle) - y * sin(e->angle),
                  x * sin(e->angle) + y * cos(e->angle)};
}

static void spawn(Emitter *e, double t) {
  size_t index = e->insert == 1   ? 0
                 : e->insert == 2 ? (size_t)(unit() * (e->count + 1))
                                  : e->count;
  if (index < e->count) {
    memmove(e->items + index + 1, e->items + index,
            (e->count - index) * sizeof(Particle));
  }
  e->count++;
  Particle *p = &e->items[index];
  *p = (Particle){.lifetime = sample(e->life),
                  .damping = sample(e->damping),
                  .rotation = sample(e->rotation),
                  .radial = sample(e->radial),
                  .tangential = sample(e->tangential)};
  p->origin = (Vector){mix(e->previous.x, e->position.x, t),
                       mix(e->previous.y, e->position.y, t)};
  Vector v = scatter(e);
  p->position = (Vector){p->origin.x + v.x, p->origin.y + v.y};
  double angle = e->direction + (unit() - 0.5) * e->spread, speed = sample(e->speed);
  if (e->relative_direction) {
    angle += atan2(v.y, v.x);
  }
  p->velocity = (Vector){speed * cos(angle), speed * sin(angle)};
  p->acceleration = (Vector){mix(e->acceleration_min.x, e->acceleration_max.x, unit()),
                             mix(e->acceleration_min.y, e->acceleration_max.y, unit())};
  p->spin_start = e->spin.min + (unit() - 0.5) * e->spin_variation * e->spin.max;
  p->spin_end = e->spin.max + (unit() - 0.5) * e->spin_variation * e->spin.min;
  p->size_start = unit() * e->size_variation;
  p->size_end = 1 - unit() * e->size_variation;
}

LOVE_NATIVE(emit) {
  Emitter *e = EMITTER();
  double count = NUMBER(1);
  if (!(count >= 0)) {
    zx_error("Invalid particle count");
  }
  if (e->active) {
    size_t available = (size_t)fmin(count, e->capacity - e->count);
    for (size_t i = 0; i < available; i++) {
      spawn(e, 1);
    }
  }
  return love_nothing(r);
}

LOVE_NATIVE(start) {
  EMITTER()->active = 1;
  return love_nothing(r);
}

LOVE_NATIVE(pause_emitter) {
  EMITTER()->active = 0;
  return love_nothing(r);
}

static void stop_emitter(Emitter *e) {
  e->active = 0;
  e->elapsed = e->accumulated = 0;
}

LOVE_NATIVE(stop) {
  stop_emitter(EMITTER());
  return love_nothing(r);
}

LOVE_NATIVE(reset) {
  Emitter *e = EMITTER();
  e->count = 0;
  e->elapsed = e->accumulated = 0;
  return love_nothing(r);
}

LOVE_NATIVE(is_active) {
  return zx_boolean(EMITTER()->active);
}

LOVE_NATIVE(is_paused) {
  Emitter *e = EMITTER();
  return zx_boolean(!e->active && e->elapsed > 0);
}

LOVE_NATIVE(is_stopped) {
  Emitter *e = EMITTER();
  return zx_boolean(!e->active && e->elapsed == 0);
}

static void advance(Particle *p, double dt) {
  double x = p->position.x - p->origin.x, y = p->position.y - p->origin.y;
  double distance = hypot(x, y);
  if (distance > 0) {
    x /= distance;
    y /= distance;
  }
  double factor = 1 / (1 + fmax(0, p->damping) * dt);
  p->velocity.x =
      (p->velocity.x + dt * (p->acceleration.x + x * p->radial - y * p->tangential)) *
      factor;
  p->velocity.y =
      (p->velocity.y + dt * (p->acceleration.y + y * p->radial + x * p->tangential)) *
      factor;
  p->position.x += p->velocity.x * dt;
  p->position.y += p->velocity.y * dt;
  p->rotation += dt * mix(p->spin_start, p->spin_end, p->age / p->lifetime);
}

LOVE_NATIVE(update) {
  Emitter *e = EMITTER();
  double dt = NUMBER(1);
  if (!(dt >= 0) || !isfinite(dt) || !isfinite(dt * e->rate)) {
    zx_error("Invalid particle time step");
  }
  if (dt == 0) {
    return love_nothing(r);
  }
  size_t alive = 0;
  for (size_t i = 0; i < e->count; i++) {
    Particle *p = &e->items[i];
    p->age += dt;
    if (p->age < p->lifetime) {
      advance(p, dt);
      e->items[alive++] = *p;
    }
  }
  e->count = alive;
  if (e->active) {
    double amount = dt * e->rate;
    double total = e->accumulated + amount;
    size_t births = (size_t)fmin(floor(total), e->capacity - e->count);
    for (size_t i = 0; i < births; i++) {
      spawn(e, (i + 1 - e->accumulated) / amount);
    }
    e->accumulated = total - floor(total);
    e->elapsed += dt;
    if (e->lifetime >= 0 && e->elapsed > e->lifetime) {
      stop_emitter(e);
    }
  }
  e->previous = e->position;
  return love_nothing(r);
}

int love_draw_particles(ZxValue drawable, LoveMatrix transform, LoveColor tint) {
  Emitter *e = zx_userdata_data(drawable, &emitter_class);
  if (!e) {
    return 0;
  }
  LoveTexture *texture = love_drawable_texture(e->texture);
  for (size_t i = 0; i < e->count; i++) {
    Particle *p = &e->items[i];
    double t = p->lifetime > 0 ? p->age / p->lifetime : 0;
    double scale_time = mix(p->size_start, p->size_end, t) * (e->size_count - 1);
    size_t k = (size_t)scale_time;
    double scale =
        mix(e->sizes[k], e->sizes[k + 1 < e->size_count ? k + 1 : k], scale_time - k);
    double angle = p->rotation;
    if (e->relative_rotation) {
      angle += atan2(p->velocity.y, p->velocity.x);
    }
    LoveMatrix local = love_matrix_compose(p->position.x, p->position.y, angle, scale,
                                           scale, e->offset.x, e->offset.y, 0, 0);
    double color_time = t * (e->color_count - 1);
    size_t j = (size_t)color_time;
    double *a = e->colors[j], *b = e->colors[j + 1 < e->color_count ? j + 1 : j];
    double f = color_time - j;
    LoveColor color = {tint.r * mix(a[0], b[0], f), tint.g * mix(a[1], b[1], f),
                       tint.b * mix(a[2], b[2], f), tint.a * mix(a[3], b[3], f)};
    LoveQuad *quad =
        e->quad_count
            ? zx_userdata_data(e->quads[(size_t)(t * e->quad_count)], &love_quad_class)
            : NULL;
    love_draw_quad(texture, quad, love_matrix_multiply(transform, local), color);
  }
  return 1;
}

#define PROPERTY(name, field)                                                          \
  {"ParticleSystem", "set" name, set_##field}, {                                       \
    "ParticleSystem", "get" name, get_##field                                          \
  }
static const LoveFunction methods[] = {
    PROPERTY("BufferSize", buffer),
    PROPERTY("Texture", texture),
    PROPERTY("InsertMode", insert),
    PROPERTY("EmissionArea", area),
    PROPERTY("EmissionRate", rate),
    PROPERTY("EmitterLifetime", lifetime),
    PROPERTY("Position", position),
    PROPERTY("Offset", offset),
    PROPERTY("Direction", direction),
    PROPERTY("Spread", spread),
    PROPERTY("Speed", speed),
    PROPERTY("ParticleLifetime", life),
    PROPERTY("LinearAcceleration", acceleration),
    PROPERTY("RadialAcceleration", radial),
    PROPERTY("TangentialAcceleration", tangential),
    PROPERTY("LinearDamping", damping),
    PROPERTY("Rotation", rotation),
    PROPERTY("Spin", spin),
    PROPERTY("SpinVariation", spin_variation),
    PROPERTY("Sizes", sizes),
    PROPERTY("SizeVariation", size_variation),
    PROPERTY("Colors", colors),
    PROPERTY("Quads", quads),
    {"ParticleSystem", "setRelativeRotation", set_relative},
    {"ParticleSystem", "hasRelativeRotation", get_relative},
    {"ParticleSystem", "clone", copy_particles},
    {"ParticleSystem", "getCount", get_count},
    {"ParticleSystem", "moveTo", move_to},
    {"ParticleSystem", "emit", emit},
    {"ParticleSystem", "update", update},
    {"ParticleSystem", "start", start},
    {"ParticleSystem", "stop", stop},
    {"ParticleSystem", "pause", pause_emitter},
    {"ParticleSystem", "reset", reset},
    {"ParticleSystem", "isActive", is_active},
    {"ParticleSystem", "isPaused", is_paused},
    {"ParticleSystem", "isStopped", is_stopped},
    {NULL, NULL, NULL}};
const LoveFunction love_particle_functions[] = {
    {"graphics", "newParticleSystem", new_particles}, {NULL, NULL, NULL}};
