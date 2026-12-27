#include "physics_objects.h"
#include "zx/series.h"

double finite_arg(ZxRuntime *r, const ZxValue *args, size_t n, size_t i) {
  double x = love_number(r, args, n, i, "physics");
  if (!isfinite(x)) {
    zx_error("Expected a finite number");
  }
  return x;
}

double nonnegative(double x) {
  if (x < 0) {
    zx_error("Expected a non-negative number");
  }
  return x;
}

int option_index(ZxRuntime *r, const ZxValue *args, size_t n, size_t index,
                 const char *const *names) {
  for (int i = 0; names[i]; i++) {
    if (zlua_named(love_argument(args, n, index), names[i])) {
      return i;
    }
  }
  char *s = love_string(r, args, n, index, NULL, "physics");
  int i = 0;
  while (names[i] && strcmp(s, names[i])) {
    i++;
  }
  free(s);
  if (!names[i]) {
    zx_error("Invalid physics option");
  }
  return i;
}

ZxValue pair_number(ZxRuntime *r, double a, double b) {
  ZxValue v[] = {zx_number(a), zx_number(b)};
  return love_values(r, v, 2);
}

ZxValue vector_value(ZxRuntime *r, ZpVec p, double scale) {
  return pair_number(r, p.x * scale, p.y * scale);
}

void unlocked(World *w) {
  if (w->locked) {
    zx_error("World is locked during update or query");
  }
}

void *live(const ZxValue *args, size_t n, size_t index, const ZxClass *cls) {
  Handle *h = love_check(args, n, index, cls, "physics");
  if (h->dead) {
    zx_error("Destroyed %s", cls->name);
  }
  return h;
}

void *make_handle(ZxRuntime *r, size_t size, const ZxClass *cls,
                  const LoveFunction *methods, World *w, Links *list) {
  if (list && list->count == list->capacity) {
    size_t capacity = list->capacity ? 2 * list->capacity : 4;
    Handle **items = realloc(list->items, capacity * sizeof *items);
    if (!items) {
      zx_error("out of memory");
    }
    list->items = items;
    list->capacity = capacity;
  }
  Handle *h = calloc(1, size);
  if (!h) {
    zx_error("out of memory");
  }
  h->world = w;
  h->user = zx_void();
  h->value = love_object(r, cls, h, cls->name, methods);
  if (list) {
    list->items[list->count++] = h;
  }
  return h;
}

void detach(Links *list, Handle *h) {
  for (size_t i = 0; i < list->count; i++) {
    if (list->items[i] == h) {
      list->count--;
      /* The sweep orders contacts by body index. Keep surviving pairs in
       * order to avoid a false end/begin when an unrelated body leaves. */
      if (h->world && list == &h->world->bodies) {
        memmove(list->items + i, list->items + i + 1,
                (list->count - i) * sizeof *list->items);
      } else {
        list->items[i] = list->items[list->count];
      }
      break;
    }
  }
  h->dead = 1;
  h->user = zx_void();
}

void trace_handle(Handle *h, void (*mark)(ZxValue)) {
  mark(h->user);
  if (h->world) {
    mark(h->world->h.value);
  }
}

static void trace_list(Links *l, void (*mark)(ZxValue)) {
  for (size_t i = 0; i < l->count; i++) {
    mark(l->items[i]->value);
  }
}

static void trace_world(void *data, void (*mark)(ZxValue)) {
  World *w = data;
  trace_list(&w->bodies, mark);
  trace_list(&w->joints, mark);
  trace_list(&w->contacts, mark);
  for (int i = 0; i < 5; i++) {
    mark(w->callback[i]);
  }
}

static void free_world(void *data) {
  World *w = data;
  free(w->proxies);
  free(w->bodies.items);
  free(w->contacts.items);
  free(w->joints.items);
  free(w);
}

static void trace_body(void *data, void (*mark)(ZxValue)) {
  Body *b = data;
  trace_handle(&b->h, mark);
  trace_list(&b->fixtures, mark);
}

static void free_body(void *data) {
  Body *b = data;
  free(b->fixtures.items);
  free(b);
}

static void trace_fixture(void *data, void (*mark)(ZxValue)) {
  Fixture *f = data;
  trace_handle(&f->h, mark);
  mark(f->body->h.value);
  mark(f->shape);
}

static void free_fixture(void *data) {
  Fixture *f = data;
  if (f->shape.type == ZX_VOID) {
    free(f->geometry);
  }
  free(f);
}

const ZxClass world_class = {
    .name = "World", .trace = trace_world, .finalize = free_world};
const ZxClass body_class = {.name = "Body", .trace = trace_body, .finalize = free_body};
const ZxClass fixture_class = {
    .name = "Fixture", .trace = trace_fixture, .finalize = free_fixture};

ZxValue list_values(ZxRuntime *r, Links *list, Body *filter, int contacts) {
  ZxValue out = zlua_table(r, list->count, 0);
  size_t count = 0;
  for (size_t i = 0; i < list->count; i++) {
    Handle *h = list->items[i];
    if (filter) {
      if (contacts) {
        Contact *c = (Contact *)h;
        if (c->a->body != filter && c->b->body != filter) {
          continue;
        }
      } else {
        Joint *j = (Joint *)h;
        if (j->a != filter && j->b != filter) {
          continue;
        }
      }
    }
    zlua_table_set(r, out, zx_number(++count), h->value);
  }
  return out;
}

static const char *const types[] = {"static", "kinematic", "dynamic", NULL};

LOVE_NATIVE(new_world) {
  ZpVec gravity = {OPT(0, 0) / UNITS, OPT(1, 0) / UNITS};
  World *w = make_handle(r, sizeof *w, &world_class, world_methods, NULL, NULL);
  w->gravity = gravity;
  w->sleep = love_boolean(args, n, 2, 1);
  for (int i = 0; i < 5; i++) {
    w->callback[i] = zx_void();
  }
  return w->h.value;
}

LOVE_NATIVE(new_body) {
  World *w = WORLD();
  unlocked(w);
  ZpVec p = {OPT(1, 0) / UNITS, OPT(2, 0) / UNITS};
  int type = love_is_nil(love_argument(args, n, 3))
                 ? ZP_STATIC
                 : option_index(r, args, n, 3, types);
  Body *b = make_handle(r, sizeof *b, &body_class, body_methods, w, &w->bodies);
  b->state = zp_body(type, p);
  w->proxies_valid = 0;
  return b->h.value;
}

static void reset_mass(Body *b) {
  ZpBody *s = &b->state;
  ZpMass sum = {0};
  if (s->motion == ZP_DYNAMIC) {
    for (size_t i = 0; i < b->fixtures.count; i++) {
      Fixture *f = (Fixture *)b->fixtures.items[i];
      ZpMass m = zp_mass(f->geometry, f->density);
      sum.center = zp_add(sum.center, zp_mul(m.center, m.mass));
      sum.mass += m.mass;
      sum.inertia += m.inertia;
    }
    if (sum.mass > 0) {
      sum.center = zp_mul(sum.center, 1 / sum.mass);
    } else {
      sum.mass = 1;
    }
    if (s->fixed) {
      sum.inertia = sum.mass * zp_dot(sum.center, sum.center);
    }
  }
  s->mass = sum;
}

LOVE_NATIVE(new_fixture) {
  Body *b = BODY();
  World *w = b->h.world;
  unlocked(w);
  double density = nonnegative(OPT(2, 1));
  /* Snapshot coordinates immediately. Most fixtures never expose a Lua shape,
   * so create its object only when the caller first asks for one. */
  ZpShape *geometry = love_copy_shape(love_shape(love_argument(args, n, 1)));
  Fixture *f =
      make_handle(r, sizeof *f, &fixture_class, fixture_methods, w, &b->fixtures);
  w->proxies_valid = 0;
  f->shape = zx_void();
  f->geometry = geometry;
  f->body = b;
  f->density = density;
  f->friction = .2;
  f->mask = 65535;
  f->category = 1;
  reset_mass(b);
  return f->h.value;
}

static void destroy_fixture(Fixture *f) {
  World *w = f->h.world;
  w->proxies_valid = 0;
  w->exposed_circles -= f->exposed_circle;
  for (size_t i = w->contacts.count; i--;) {
    Contact *c = (Contact *)w->contacts.items[i];
    if (c->a == f || c->b == f) {
      c->touching = 0;
      detach(&w->contacts, &c->h);
    }
  }
  detach(&f->body->fixtures, &f->h);
  reset_mass(f->body);
}

static void destroy_body(Body *b) {
  World *w = b->h.world;
  while (b->fixtures.count) {
    destroy_fixture((Fixture *)b->fixtures.items[b->fixtures.count - 1]);
  }
  for (size_t i = 0; i < w->joints.count;) {
    Joint *j = (Joint *)w->joints.items[i];
    if (j->a == b || j->b == b) {
      destroy_joint(j);
      i = 0;
    } else {
      i++;
    }
  }
  w->proxies_valid = 0;
  detach(&w->bodies, &b->h);
}

/* No survivors need mass, joint dependencies or index order repaired when
 * the entire world goes away. Retained handles must still report destruction. */
static void destroy_all(Links *list) {
  while (list->count) {
    Handle *h = list->items[--list->count];
    h->dead = 1;
    h->user = zx_void();
  }
}

LOVE_NATIVE(world_destroy) {
  World *w = WORLD();
  unlocked(w);
  for (size_t i = 0; i < w->contacts.count; ++i) {
    ((Contact *)w->contacts.items[i])->touching = 0;
  }
  destroy_all(&w->contacts);
  destroy_all(&w->joints);
  for (size_t i = 0; i < w->bodies.count; ++i) {
    destroy_all(&((Body *)w->bodies.items[i])->fixtures);
  }
  destroy_all(&w->bodies);
  w->h.dead = 1;
  return love_nothing(r);
}

LOVE_NATIVE(body_destroy) {
  Body *b = BODY();
  unlocked(b->h.world);
  destroy_body(b);
  return love_nothing(r);
}

LOVE_NATIVE(fixture_destroy) {
  Fixture *f = FIXTURE();
  unlocked(f->h.world);
  destroy_fixture(f);
  return love_nothing(r);
}

LOVE_NATIVE(destroyed) {
  const ZxClass *classes[] = {&world_class, &body_class, &fixture_class};
  for (int i = 0; i < 3; i++) {
    Handle *h = zx_userdata_data(love_argument(args, n, 0), classes[i]);
    if (h) {
      return zx_boolean(h->dead);
    }
  }
  zx_error("Expected a physics object");
}

LOVE_NATIVE(gravity_get) {
  return VECTOR(WORLD()->gravity);
}

LOVE_NATIVE(gravity_set) {
  WORLD()->gravity = VEC(1);
  return love_nothing(r);
}

LOVE_NATIVE(world_locked) {
  return zx_boolean(WORLD()->locked);
}

LOVE_NATIVE(world_sleep_get) {
  return zx_boolean(WORLD()->sleep);
}

LOVE_NATIVE(world_sleep_set) {
  World *w = WORLD();
  w->sleep = BOOL(1);
  if (!w->sleep) {
    for (size_t i = 0; i < w->bodies.count; i++) {
      ((Body *)w->bodies.items[i])->state.awake = 1;
    }
  }
  return love_nothing(r);
}

LOVE_NATIVE(translate_origin) {
  World *w = WORLD();
  unlocked(w);
  ZpVec v = VEC(1);
  for (size_t i = 0; i < w->bodies.count; i++) {
    Body *b = (Body *)w->bodies.items[i];
    b->state.pose.p = zp_sub(b->state.pose.p, v);
  }
  for (size_t i = 0; i < w->joints.count; i++) {
    ZpJoint *j = &((Joint *)w->joints.items[i])->state;
    j->target = zp_sub(j->target, v);
    j->ground_a = zp_sub(j->ground_a, v);
    j->ground_b = zp_sub(j->ground_b, v);
  }
  return love_nothing(r);
}

#define COLLECTION(field)                                                              \
  LOVE_NATIVE(field##_count) {                                                         \
    return zx_number(WORLD()->field.count);                                            \
  }                                                                                    \
  LOVE_NATIVE(field##_list) {                                                          \
    return list_values(r, &WORLD()->field, NULL, 0);                                   \
  }

COLLECTION(bodies);
COLLECTION(joints);
COLLECTION(contacts);

LOVE_NATIVE(body_world) {
  return BODY()->h.world->h.value;
}

LOVE_NATIVE(body_fixtures) {
  return list_values(r, &BODY()->fixtures, NULL, 0);
}

LOVE_NATIVE(body_joints) {
  Body *b = BODY();
  return list_values(r, &b->h.world->joints, b, 0);
}

LOVE_NATIVE(body_contacts) {
  Body *b = BODY();
  return list_values(r, &b->h.world->contacts, b, 1);
}

LOVE_NATIVE(touching) {
  Body *a = BODY(), *b = live(args, n, 1, &body_class);
  Links *l = &a->h.world->contacts;
  for (size_t i = 0; i < l->count; i++) {
    Contact *c = (Contact *)l->items[i];
    if (c->touching && ((c->a->body == a && c->b->body == b) ||
                        (c->b->body == a && c->a->body == b))) {
      return zx_boolean(1);
    }
  }
  return zx_boolean(0);
}

LOVE_NATIVE(type_get) {
  return love_text(r, types[BODY()->state.motion]);
}

LOVE_NATIVE(type_set) {
  Body *b = BODY();
  unlocked(b->h.world);
  b->state.motion = option_index(r, args, n, 1, types);
  b->h.world->stable_sensors = 0;
  if (b->state.motion == ZP_STATIC) {
    b->state.velocity = (ZpVec){0};
    b->state.omega = 0;
  }
  reset_mass(b);
  return love_nothing(r);
}

LOVE_NATIVE(mass_data_get) {
  return love_mass(r, BODY()->state.mass);
}

LOVE_NATIVE(mass_data_set) {
  Body *b = BODY();
  ZpMass m = {VEC(1), nonnegative(NUM(3)), nonnegative(NUM(4)) / (UNITS * UNITS)};
  if (m.mass <= 0 ||
      (m.inertia > 0 && m.inertia <= m.mass * zp_dot(m.center, m.center))) {
    zx_error("Invalid mass data");
  }
  if (b->state.motion == ZP_DYNAMIC) {
    b->state.mass = m;
  }
  return love_nothing(r);
}

LOVE_NATIVE(reset_data) {
  reset_mass(BODY());
  return love_nothing(r);
}

LOVE_NATIVE(local_center) {
  return VECTOR(BODY()->state.mass.center);
}

LOVE_NATIVE(world_center) {
  ZpBody *s = &BODY()->state;
  return VECTOR(zp_world(s->pose, s->mass.center));
}

LOVE_NATIVE(transform_get) {
  ZpPose p = BODY()->state.pose;
  ZxValue v[] = {zx_number(p.p.x * UNITS), zx_number(p.p.y * UNITS),
                 zx_number(p.angle)};
  return love_values(r, v, 3);
}

LOVE_NATIVE(transform_set) {
  Body *b = BODY();
  unlocked(b->h.world);
  b->state.pose = (ZpPose){VEC(1), NUM(3)};
  return love_nothing(r);
}

LOVE_NATIVE(position_get) {
  return VECTOR(BODY()->state.pose.p);
}

LOVE_NATIVE(position_set) {
  Body *b = BODY();
  unlocked(b->h.world);
  b->state.pose.p = VEC(1);
  return love_nothing(r);
}

LOVE_NATIVE(velocity_get) {
  return VECTOR(BODY()->state.velocity);
}

LOVE_NATIVE(velocity_set) {
  ZpBody *s = &BODY()->state;
  ZpVec v = VEC(1);
  if (s->motion != ZP_STATIC) {
    s->velocity = v;
    s->awake = 1;
  }
  return love_nothing(r);
}

LOVE_NATIVE(speed_world) {
  return VECTOR(zp_velocity(&BODY()->state, VEC(1)));
}

LOVE_NATIVE(speed_local) {
  ZpBody *s = &BODY()->state;
  return VECTOR(zp_velocity(s, zp_world(s->pose, VEC(1))));
}

static ZxValue transform_points(ZxRuntime *r, const ZxValue *args, size_t n,
                                int inverse, int vector) {
  ZpPose pose = BODY()->state.pose;
  double scale = UNITS;
  if (vector) {
    pose.p = (ZpVec){0};
  }
  if (inverse) {
    pose.angle = -pose.angle;
    pose.p = zp_mul(zp_rotate(pose.p, pose.angle), -1);
  }
  if (n < 3 || n % 2 == 0) {
    zx_error("Expected coordinate pairs");
  }
  size_t count = (n - 1) / 2;
  for (size_t i = 1; i < n; i++) {
    NUM(i);
  }
  ZpVec small[8], *p = count <= 8 ? small : malloc(count * sizeof *p);
  ZxValue local[16], *out = count <= 8 ? local : malloc(count * 2 * sizeof *out);
  if (!p || !out) {
    if (count > 8) {
      free(p);
      free(out);
    }
    zx_error("out of memory");
  }
  for (size_t i = 0; i < count; i++) {
    p[i] = (ZpVec){NUM(1 + 2 * i) / scale, NUM(2 + 2 * i) / scale};
  }
  zp_transform(pose, p, p, count);
  for (size_t i = 0; i < count; i++) {
    out[2 * i] = zx_number(p[i].x * scale);
    out[2 * i + 1] = zx_number(p[i].y * scale);
  }
  ZxValue result = love_values(r, out, count * 2);
  if (count > 8) {
    free(p);
    free(out);
  }
  return result;
}

#define POINTS(name, inv, vec)                                                         \
  LOVE_NATIVE(name) {                                                                  \
    return transform_points(r, args, n, inv, vec);                                     \
  }

POINTS(local_point, 1, 0)

POINTS(world_point, 0, 0)

POINTS(local_vector, 1, 1)

POINTS(world_vector, 0, 1)

static ZxValue apply(ZxRuntime *r, const ZxValue *args, size_t n, int impulse,
                     int angular) {
  ZpBody *b = &BODY()->state;
  ZpVec v = {0}, at = zp_world(b->pose, b->mass.center);
  double torque = 0;
  size_t i = angular ? 2 : 3;
  if (angular) {
    torque = NUM(1) / (UNITS * UNITS);
  } else {
    v = VEC(1);
    if (n >= 5) {
      at = VEC(3);
      i = 5;
    }
  }
  zp_apply(b, v, at, torque, impulse, love_boolean(args, n, i, 1));
  return love_nothing(r);
}

#define APPLY(name, imp, ang)                                                          \
  LOVE_NATIVE(name) {                                                                  \
    return apply(r, args, n, imp, ang);                                                \
  }

APPLY(force, 0, 0)

APPLY(torque, 0, 1)

APPLY(linear_impulse, 1, 0) APPLY(angular_impulse, 1, 1) LOVE_NATIVE(awake_get) {
  return zx_boolean(BODY()->state.awake);
}

LOVE_NATIVE(awake_set) {
  ZpBody *s = &BODY()->state;
  s->awake = BOOL(1);
  s->idle = 0;
  if (!s->awake) {
    s->velocity = s->force = (ZpVec){0};
    s->omega = s->torque = 0;
  }
  return love_nothing(r);
}

LOVE_NATIVE(fixed_get) {
  return zx_boolean(BODY()->state.fixed);
}

LOVE_NATIVE(fixed_set) {
  Body *b = BODY();
  b->state.fixed = BOOL(1);
  b->state.omega = 0;
  reset_mass(b);
  return love_nothing(r);
}

LOVE_NATIVE(sleep_get) {
  return zx_boolean(BODY()->state.sleeping_allowed);
}

LOVE_NATIVE(sleep_set) {
  ZpBody *b = &BODY()->state;
  b->sleeping_allowed = BOOL(1);
  if (!b->sleeping_allowed) {
    b->awake = 1;
  }
  return love_nothing(r);
}

FLAG(active, BODY(), state.active);
FLAG(bullet, BODY(), state.bullet);
ACCESSOR(xpos, BODY(), state.pose.p.x, UNITS, ANY);
ACCESSOR(ypos, BODY(), state.pose.p.y, UNITS, ANY);
ACCESSOR(angle, BODY(), state.pose.angle, 1, ANY);
ACCESSOR(gravity_scale, BODY(), state.gravity_scale, 1, ANY);
ACCESSOR(damping, BODY(), state.damping, 1, nonnegative);
ACCESSOR(angular_damping, BODY(), state.angular_damping, 1, nonnegative);
ACCESSOR(omega, BODY(), state.omega, 1, ANY);
ACCESSOR(inertia, BODY(), state.mass.inertia, UNITS *UNITS, nonnegative);
ACCESSOR(mass, BODY(), state.mass.mass, 1, nonnegative);
USER_DATA(BODY());
const LoveFunction body_methods[] = {
    ENTRY(destroy, body_destroy),
    ENTRY(isDestroyed, destroyed),
    USER_METHODS,
    ENTRY(getWorld, body_world),
    ENTRY(getFixtures, body_fixtures),
    ENTRY(getJoints, body_joints),
    ENTRY(getContacts, body_contacts),
    ENTRY(isTouching, touching),
    BOTH(Type, type),
    BOTH(Transform, transform),
    BOTH(Position, position),
    BOTH(X, xpos),
    BOTH(Y, ypos),
    BOTH(Angle, angle),
    BOTH(Mass, mass),
    BOTH(Inertia, inertia),
    BOTH(MassData, mass_data),
    ENTRY(resetMassData, reset_data),
    ENTRY(getWorldCenter, world_center),
    ENTRY(getLocalCenter, local_center),
    BOTH(LinearVelocity, velocity),
    BOTH(AngularVelocity, omega),
    BOTH(LinearDamping, damping),
    BOTH(AngularDamping, angular_damping),
    BOTH(GravityScale, gravity_scale),
    SWITCH(Active, active),
    SWITCH(Awake, awake),
    SWITCH(SleepingAllowed, sleep),
    SWITCH(Bullet, bullet),
    SWITCH(FixedRotation, fixed),
    ENTRY(getWorldVector, world_vector),
    ENTRY(getLocalVector, local_vector),
    ENTRY(getWorldPoint, world_point),
    ENTRY(getWorldPoints, world_point),
    ENTRY(getLocalPoint, local_point),
    ENTRY(getLocalPoints, local_point),
    ENTRY(getLinearVelocityFromLocalPoint, speed_local),
    ENTRY(getLinearVelocityFromWorldPoint, speed_world),
    ENTRY(applyLinearImpulse, linear_impulse),
    ENTRY(applyAngularImpulse, angular_impulse),
    ENTRY(applyForce, force),
    ENTRY(applyTorque, torque),
    END_METHODS};

LOVE_NATIVE(f_user_get) {
  return FIXTURE()->h.user;
}

LOVE_NATIVE_VALUES(f_user_set) {
  FIXTURE()->h.user = love_argument(args, n, 1);
  return love_nothing(r);
}

LOVE_NATIVE(f_body) {
  return FIXTURE()->body->h.value;
}

LOVE_NATIVE(f_shape) {
  Fixture *f = FIXTURE();
  if (f->shape.type == ZX_VOID) {
    f->shape = love_wrap_shape(r, f->geometry);
  }
  /* getShape exposes the fixture's own copy. A retained circle can change
   * its radius or center without going through the world. */
  if (f->geometry->kind == ZP_CIRCLE && !f->exposed_circle) {
    f->exposed_circle = 1;
    f->h.world->exposed_circles++;
  }
  return f->shape;
}

LOVE_NATIVE(f_mass) {
  Fixture *f = FIXTURE();
  return love_mass(r, zp_mass(f->geometry, f->density));
}

static size_t child_index(ZpShape *s, double index) {
  size_t count = s->kind == ZP_CHAIN ? s->count - 1 : 1;
  if (!(index >= 1 && index <= count && floor(index) == index)) {
    zx_error("Invalid child index");
  }
  return (size_t)index - 1;
}

LOVE_NATIVE(f_box) {
  Fixture *f = FIXTURE();
  ZpShape *s = f->geometry;
  return love_bounds(r, zp_bounds(s, f->body->state.pose, child_index(s, OPT(1, 1))));
}

LOVE_NATIVE(f_test) {
  Fixture *f = FIXTURE();
  return zx_boolean(zp_contains(f->geometry, f->body->state.pose, VEC(1)));
}

LOVE_NATIVE(f_ray) {
  Fixture *f = FIXTURE();
  ZpShape *s = f->geometry;
  double fraction = OPT(5, 1);
  ZpVec normal;
  if (!zp_ray(s, f->body->state.pose, child_index(s, OPT(6, 1)), VEC(1), VEC(3),
              &fraction, &normal)) {
    return love_nothing(r);
  }
  ZxValue out[] = {zx_number(normal.x), zx_number(normal.y), zx_number(fraction)};
  return love_values(r, out, 3);
}

static int integer(double x, int low, int high) {
  if (!(x >= low && x <= high && floor(x) == x)) {
    zx_error("Invalid filter value");
  }
  return (int)x;
}

LOVE_NATIVE(filter_get) {
  Fixture *f = FIXTURE();
  ZxValue v[] = {zx_number(f->category), zx_number(f->mask), zx_number(f->group)};
  return love_values(r, v, 3);
}

LOVE_NATIVE(filter_set) {
  Fixture *f = FIXTURE();
  int cat = integer(NUM(1), 0, 65535), mask = integer(NUM(2), 0, 65535),
      group = integer(NUM(3), -32768, 32767);
  f->h.world->stable_sensors = 0;
  f->category = cat;
  f->mask = mask;
  f->group = group;
  return love_nothing(r);
}

LOVE_NATIVE(group_get) {
  return zx_number(FIXTURE()->group);
}

LOVE_NATIVE(group_set) {
  Fixture *f = FIXTURE();
  f->group = integer(NUM(1), -32768, 32767);
  f->h.world->stable_sensors = 0;
  return love_nothing(r);
}

static unsigned bits(ZxRuntime *r, const ZxValue *args, size_t n) {
  unsigned mask = 0;
  for (size_t i = 1; i < n; i++) {
    mask |= 1u << (integer(NUM(i), 1, 16) - 1);
  }
  return mask;
}

static ZxValue categories(ZxRuntime *r, unsigned bits) {
  ZxValue v[16];
  int count = 0;
  for (int i = 0; i < 16; i++) {
    if (bits & (1u << i)) {
      v[count++] = zx_number(i + 1);
    }
  }
  return love_values(r, v, count);
}

LOVE_NATIVE(category_get) {
  return categories(r, FIXTURE()->category);
}

LOVE_NATIVE(category_set) {
  Fixture *f = FIXTURE();
  f->category = bits(r, args, n);
  f->h.world->stable_sensors = 0;
  return love_nothing(r);
}

LOVE_NATIVE(mask_get) {
  return categories(r, 65535 ^ FIXTURE()->mask);
}

LOVE_NATIVE(mask_set) {
  Fixture *f = FIXTURE();
  f->mask = 65535 ^ bits(r, args, n);
  f->h.world->stable_sensors = 0;
  return love_nothing(r);
}

LOVE_NATIVE(sensor_get) {
  return zx_boolean(FIXTURE()->sensor);
}

LOVE_NATIVE(sensor_set) {
  Fixture *f = FIXTURE();
  f->sensor = BOOL(1);
  f->h.world->stable_sensors = 0;
  return love_nothing(r);
}

ACCESSOR(density, FIXTURE(), density, 1, nonnegative);
ACCESSOR(friction, FIXTURE(), friction, 1, nonnegative);
ACCESSOR(restitution, FIXTURE(), restitution, 1, nonnegative);
const LoveFunction fixture_methods[] = {ENTRY(destroy, fixture_destroy),
                                        ENTRY(isDestroyed, destroyed),
                                        BOTH(UserData, f_user),
                                        ENTRY(getBody, f_body),
                                        ENTRY(getShape, f_shape),
                                        ENTRY(getMassData, f_mass),
                                        ENTRY(getBoundingBox, f_box),
                                        ENTRY(testPoint, f_test),
                                        ENTRY(rayCast, f_ray),
                                        BOTH(Density, density),
                                        BOTH(Friction, friction),
                                        BOTH(Restitution, restitution),
                                        SWITCH(Sensor, sensor),
                                        BOTH(FilterData, filter),
                                        BOTH(Mask, mask),
                                        BOTH(Category, category),
                                        BOTH(GroupIndex, group),
                                        END_METHODS};

static void trace_contact(void *data, void (*mark)(ZxValue)) {
  Contact *c = data;
  trace_handle(&c->h, mark);
  mark(c->a->h.value);
  mark(c->b->h.value);
}

const ZxClass contact_class = {
    .name = "Contact", .trace = trace_contact, .finalize = free};

LOVE_NATIVE(c_fixtures) {
  Contact *c = CONTACT();
  ZxValue v[] = {c->a->h.value, c->b->h.value};
  return love_values(r, v, 2);
}

LOVE_NATIVE(c_children) {
  Contact *c = CONTACT();
  return pair_number(r, c->ia + 1, c->ib + 1);
}

LOVE_NATIVE(c_normal) {
  return vector_value(r, CONTACT()->hit.normal, 1);
}

LOVE_NATIVE(c_positions) {
  return VECTOR(CONTACT()->hit.point);
}

LOVE_NATIVE(c_touch) {
  return zx_boolean(
      ((Contact *)love_check(args, n, 0, &contact_class, "isTouching"))->touching);
}

static double mixed_friction(Contact *c) {
  return sqrt(c->a->friction * c->b->friction);
}

static double mixed_restitution(Contact *c) {
  return fmax(c->a->restitution, c->b->restitution);
}

LOVE_NATIVE(reset_friction) {
  Contact *c = CONTACT();
  c->friction = mixed_friction(c);
  return love_nothing(r);
}

LOVE_NATIVE(reset_restitution) {
  Contact *c = CONTACT();
  c->restitution = mixed_restitution(c);
  return love_nothing(r);
}

ACCESSOR(c_friction, CONTACT(), friction, 1, nonnegative);
ACCESSOR(c_restitution, CONTACT(), restitution, 1, nonnegative);
FLAG(enabled, CONTACT(), enabled);
const LoveFunction contact_methods[] = {ENTRY(getFixtures, c_fixtures),
                                        ENTRY(getChildren, c_children),
                                        ENTRY(getNormal, c_normal),
                                        ENTRY(getPositions, c_positions),
                                        ENTRY(isTouching, c_touch),
                                        BOTH(Friction, c_friction),
                                        BOTH(Restitution, c_restitution),
                                        ENTRY(resetFriction, reset_friction),
                                        ENTRY(resetRestitution, reset_restitution),
                                        SWITCH(Enabled, enabled),
                                        END_METHODS};

static ZxValue callback(ZxRuntime *r, World *w, ZxValue fn, const ZxValue *values,
                        size_t count) {
  ZxValue result;
  if (!zx_protected_call(r, fn, values, count, &result)) {
    w->locked = 0;
    zx_throw(r, result);
  }
  return zlua_first(result);
}

static void notify(ZxRuntime *r, World *w, int phase, Contact *c) {
  ZxValue fn = w->callback[phase];
  if (fn.type != ZX_FUNCTION) {
    return;
  }
  ZxValue args[] = {c->a->h.value, c->b->h.value, c->h.value,
                    zx_number(c->hit.normal_impulse * UNITS),
                    zx_number(c->hit.tangent_impulse * UNITS)};
  callback(r, w, fn, args, phase == 3 ? 5 : 3);
}

static int accepts(ZxRuntime *r, World *w, Fixture *a, Fixture *b) {
  if (a->group && a->group == b->group) {
    if (a->group < 0) {
      return 0;
    }
  } else if (!(a->category & b->mask) || !(b->category & a->mask)) {
    return 0;
  }
  if (w->callback[4].type == ZX_FUNCTION) {
    ZxValue pair[] = {a->h.value, b->h.value};
    return zlua_truth(callback(r, w, w->callback[4], pair, 2));
  }
  return 1;
}

static size_t children(const ZpShape *s) {
  return s->kind == ZP_CHAIN ? s->count - 1 : 1;
}

/* Per-step adjacency is valid while the world is locked. Links are rebuilt
 * before the next sweep so detach and destruction need no secondary index. */
static int connected(Body *a, Body *b) {
  for (Joint *j = a->blocked; j; j = j->next_blocked) {
    if (j->b == b) {
      return 1;
    }
  }
  for (Joint *j = b->blocked; j; j = j->next_blocked) {
    if (j->b == a) {
      return 1;
    }
  }
  return 0;
}

typedef struct {
  ZxRuntime *runtime;
  World *world;
  int sensors_only;
} CollisionContext;

static void collide(void *context, const ZpProxy *first, const ZpProxy *second) {
  CollisionContext *ctx = context;
  World *w = ctx->world;
  ZxRuntime *r = ctx->runtime;
  Fixture *a = first->data, *b = second->data;
  size_t i = first->child, j = second->child;
  ZpBody *x = &a->body->state, *y = &b->body->state;
  if ((x->motion != ZP_DYNAMIC && y->motion != ZP_DYNAMIC) ||
      connected(a->body, b->body) || !accepts(r, w, a, b)) {
    return;
  }
  ZpShape *sa = a->geometry, *sb = b->geometry;
  ZpHit hit;
  if (!zp_intersect(sa, x->pose, i, sb, y->pose, j, &hit)) {
    return;
  }
  Contact *c = NULL;
  for (Contact *p = a->previous; p; p = p->next_previous) {
    if (p->b == b && p->ia == i && p->ib == j) {
      c = p;
      break;
    }
  }
  int begin = !c;
  if (begin) {
    c = make_handle(r, sizeof *c, &contact_class, contact_methods, w, &w->contacts);
    c->a = a;
    c->b = b;
    c->ia = i;
    c->ib = j;
    c->friction = mixed_friction(c);
    c->restitution = mixed_restitution(c);
  }
  c->touching = c->enabled = 1;
  c->hit = hit;
  if (begin) {
    notify(r, w, 0, c);
  }
  if (a->sensor || b->sensor) {
    return;
  }
  ctx->sensors_only = 0;
  notify(r, w, 2, c);
  if (c->enabled) {
    zp_collide(x, y, &c->hit, c->restitution, c->friction);
    notify(r, w, 3, c);
  }
}

static void rebuild_proxies(World *w) {
  w->proxies_valid = 0;
  size_t count = 0;
  for (size_t i = 0; i < w->bodies.count; i++) {
    Body *b = (Body *)w->bodies.items[i];
    b->proxy_pose = b->state.pose;
    b->proxy_active = b->state.active;
    if (!b->state.active) {
      continue;
    }
    for (size_t k = 0; k < b->fixtures.count; k++) {
      Fixture *f = (Fixture *)b->fixtures.items[k];
      f->previous = NULL;
      ZpShape *shape = f->geometry;
      size_t parts = children(shape);
      ZpProxy *items =
          zm_reserve(w->proxies, &w->capacity, count + parts, sizeof(*items));
      if (!items) {
        w->locked = 0;
        zx_error("out of memory");
      }
      w->proxies = items;
      for (size_t child = 0; child < parts; child++) {
        items[count++] = (ZpProxy){zp_bounds(shape, b->state.pose, child), i, child, f};
      }
    }
  }
  w->proxy_count = count;
  w->proxies_valid = 1;
}

static void step(ZxRuntime *r, World *w, double dt) {
  int reuse = w->proxies_valid && !w->exposed_circles && !w->joints.count;
  for (size_t i = 0; i < w->bodies.count; i++) {
    Body *body = (Body *)w->bodies.items[i];
    body->blocked = NULL;
    zp_integrate(&body->state, w->gravity, dt, w->sleep);
    if (reuse && (body->state.active != body->proxy_active ||
                  memcmp(&body->state.pose, &body->proxy_pose, sizeof(ZpPose)))) {
      reuse = 0;
    }
  }
  for (size_t i = 0; i < w->joints.count; i++) {
    Joint *j = (Joint *)w->joints.items[i];
    if (!j->state.collide) {
      j->next_blocked = j->a->blocked;
      j->a->blocked = j;
    }
    zp_solve(&j->state, dt);
  }
  /* Integration above must always run (including sleeping and forces). An
   * unchanged, callback-free sensor world has identical intersections and
   * no response to solve. Contact:setEnabled lasts only until the next step. */
  if (reuse && w->stable_sensors) {
    for (size_t i = 0; i < w->contacts.count; ++i) {
      ((Contact *)w->contacts.items[i])->enabled = 1;
    }
    return;
  }
  w->stable_sensors = 0;
  if (reuse) {
    for (size_t i = 0; i < w->proxy_count; i++) {
      ((Fixture *)w->proxies[i].data)->previous = NULL;
    }
  } else {
    rebuild_proxies(w);
  }
  for (size_t i = 0; i < w->contacts.count; i++) {
    Contact *c = (Contact *)w->contacts.items[i];
    c->touching = 0;
    if (c->a->body->state.active) {
      c->next_previous = c->a->previous;
      c->a->previous = c;
    }
  }
  CollisionContext ctx = {r, w, !w->joints.count && !w->exposed_circles};
  for (int i = 0; i < 5; ++i) {
    if (w->callback[i].type == ZX_FUNCTION) {
      ctx.sensors_only = 0;
    }
  }
  zp_sweep(w->proxies, w->proxy_count, collide, &ctx);
  for (size_t i = w->contacts.count; i--;) {
    Contact *c = (Contact *)w->contacts.items[i];
    if (!c->touching) {
      notify(r, w, 1, c);
      detach(&w->contacts, &c->h);
    }
  }
  w->stable_sensors = ctx.sensors_only;
}

static void advance_world(ZxRuntime *r, World *w, double dt) {
  int steps = 1;
  for (size_t i = 0; i < w->bodies.count; i++) {
    Body *b = (Body *)w->bodies.items[i];
    if (b->state.bullet && b->state.active) {
      double size = 1;
      for (size_t j = 0; j < b->fixtures.count; j++) {
        Fixture *f = (Fixture *)b->fixtures.items[j];
        ZpBounds box = zp_bounds(f->geometry, b->state.pose, 0);
        size = fmin(size, .5 * fmin(box.high.x - box.low.x, box.high.y - box.low.y));
      }
      steps = (int)fmax(
          steps, fmin(128, ceil(dt * zp_length(b->state.velocity) / fmax(size, .001))));
    }
  }
  w->locked = 1;
  for (int i = 0; i < steps; i++) {
    step(r, w, dt / steps);
  }
  w->locked = 0;
  for (size_t i = 0; i < w->bodies.count; i++) {
    ZpBody *b = &((Body *)w->bodies.items[i])->state;
    b->force = (ZpVec){0};
    b->torque = 0;
  }
}

LOVE_NATIVE(update) {
  World *w = WORLD();
  unlocked(w);
  advance_world(r, w, nonnegative(NUM(1)));
  return love_nothing(r);
}

static void mark_overlap(void *flag, const ZpProxy *a, const ZpProxy *b) {
  (void)a;
  (void)b;
  *(int *)flag = 1;
}

/* After one ordinary tick, forces have been cleared and the contact cache is
 * current. If every body translates at constant speed, the union of its two
 * endpoint boxes contains every intermediate box. Test those unions before
 * committing any positions. Even a possible overlap needs the normal solver. */
static int translate_world(World *w, double dt, uint32_t count) {
  if (!w->stable_sensors || !w->proxies_valid || w->joints.count ||
      w->exposed_circles || !w->bodies.count || w->bodies.count > 4096 ||
      w->proxy_count > 8192) {
    return 0;
  }
  ZpVec *end = malloc(w->bodies.count * sizeof *end);
  if (!end) {
    return 0;
  }
  int moving = 0;
  for (size_t i = 0; i < w->bodies.count; i++) {
    Body *b = (Body *)w->bodies.items[i];
    if (!zp_translation(&b->state, w->gravity, dt, w->sleep, count, end + i)) {
      free(end);
      return 0;
    }
    moving |= memcmp(end + i, &b->state.pose.p, sizeof *end) != 0;
  }
  if (!moving || w->contacts.count) {
    free(end);
    return !moving;
  }
  if (w->proxy_count) {
    ZpProxy *span = malloc(w->proxy_count * sizeof *span);
    if (!span) {
      free(end);
      return 0;
    }
    int overlap = 0;
    for (size_t i = 0; i < w->proxy_count; i++) {
      span[i] = w->proxies[i];
      Fixture *f = span[i].data;
      ZpPose pose = f->body->state.pose;
      pose.p = end[span[i].body];
      ZpBounds last = zp_bounds(f->geometry, pose, span[i].child);
      ZpBounds *box = &span[i].bounds;
      if (!isfinite(last.low.x) || !isfinite(last.low.y) || !isfinite(last.high.x) ||
          !isfinite(last.high.y) || !isfinite(box->low.x) || !isfinite(box->low.y) ||
          !isfinite(box->high.x) || !isfinite(box->high.y)) {
        overlap = 1;
        break;
      }
      box->low.x = fmin(box->low.x, last.low.x);
      box->low.y = fmin(box->low.y, last.low.y);
      box->high.x = fmax(box->high.x, last.high.x);
      box->high.y = fmax(box->high.y, last.high.y);
    }
    if (!overlap) {
      zp_sweep(span, w->proxy_count, mark_overlap, &overlap);
    }
    free(span);
    if (overlap) {
      free(end);
      return 0;
    }
  }
  for (size_t i = 0; i < w->bodies.count; i++) {
    ((Body *)w->bodies.items[i])->state.pose.p = end[i];
  }
  free(end);
  w->proxies_valid = 0;
  return 1;
}

/* The scalar method has no result. A bounded, fixed-step span can skip
 * dispatch and empty return packs when no user code can observe the loop.
 * Keep the same substeps, contact transitions and force reset on every tick. */
static int advance_world_range(const ZxNumberBatch *batch) {
  if (batch->argc != 1 || batch->reader || batch->width || batch->count > 256 ||
      batch->args[0].operation != ZX_SERIES_CONSTANT) {
    return 0;
  }
  World *w = zx_userdata_data(batch->receiver, &world_class);
  double dt = batch->args[0].operand;
  if (!w || w->h.dead || w->locked || !isfinite(dt) || dt < 0) {
    return 0;
  }
  for (size_t i = 0; i < 5; i++) {
    if (w->callback[i].type == ZX_FUNCTION) {
      return 0;
    }
  }
  for (uint32_t i = 0; i < batch->count; i++) {
    advance_world(batch->runtime, w, dt);
    if (i == 0 && batch->count > 3 && translate_world(w, dt, batch->count - 1)) {
      break;
    }
  }
  return 1;
}

static int body_vectors(const ZxNumberBatch *batch, int velocity) {
  Body *body = zx_userdata_data(batch->receiver, &body_class);
  if (!body || body->h.dead || batch->argc || batch->reader || batch->width != 2) {
    return 0;
  }
  ZpVec vector = velocity ? body->state.velocity : body->state.pose.p;
  double scale = love_meter(batch->runtime);
  for (uint32_t i = 0; i < batch->count; i++) {
    batch->results[i][0] = vector.x * scale;
    batch->results[i][1] = vector.y * scale;
  }
  return 1;
}

static int read_positions(const ZxNumberBatch *batch) {
  return body_vectors(batch, 0);
}

static int read_velocities(const ZxNumberBatch *batch) {
  return body_vectors(batch, 1);
}

void love_register_physics_batches(ZxRuntime *r) {
  zx_register_batch_method(r, position_get, read_positions, 0);
  zx_register_batch_method(r, velocity_get, read_velocities, 0);
  zx_register_batch_method(r, update, advance_world_range, 1);
}

LOVE_NATIVE(callbacks_set) {
  World *w = WORLD();
  for (int i = 0; i < 4; i++) {
    ZxValue v = love_argument(args, n, i + 1);
    if (!love_is_nil(v) && v.type != ZX_FUNCTION) {
      zx_error("Callback must be a function");
    }
  }
  for (int i = 0; i < 4; i++) {
    w->callback[i] = love_argument(args, n, i + 1);
    w->stable_sensors = 0;
  }
  return love_nothing(r);
}

LOVE_NATIVE(callbacks_get) {
  return love_values(r, WORLD()->callback, 4);
}

LOVE_NATIVE(contact_filter_set) {
  World *w = WORLD();
  ZxValue fn = love_argument(args, n, 1);
  if (!love_is_nil(fn) && fn.type != ZX_FUNCTION) {
    zx_error("Invalid filter");
  }
  w->callback[4] = fn;
  w->stable_sensors = 0;
  return love_nothing(r);
}

LOVE_NATIVE(contact_filter_get) {
  return WORLD()->callback[4];
}

static ZxValue query(ZxRuntime *r, const ZxValue *args, size_t n, int ray) {
  World *w = WORLD();
  unlocked(w);
  ZpVec a = VEC(1), b = VEC(3);
  ZxValue fn = love_argument(args, n, 5);
  if (fn.type != ZX_FUNCTION) {
    zx_error("Expected callback");
  }
  double limit = 1, scale = UNITS;
  w->locked = 1;
  for (size_t i = 0; i < w->bodies.count && limit > 0; i++) {
    Body *body = (Body *)w->bodies.items[i];
    if (!body->state.active) {
      continue;
    }
    for (size_t j = 0; j < body->fixtures.count && limit > 0; j++) {
      Fixture *f = (Fixture *)body->fixtures.items[j];
      ZpShape *s = f->geometry;
      for (size_t k = 0; k < children(s) && limit > 0; k++) {
        if (ray) {
          ZpVec normal;
          double t = limit;
          if (!zp_ray(s, body->state.pose, k, a, b, &t, &normal)) {
            continue;
          }
          ZpVec p = zp_add(a, zp_mul(zp_sub(b, a), t));
          ZxValue v[] = {
              f->h.value,          zx_number(p.x * scale), zx_number(p.y * scale),
              zx_number(normal.x), zx_number(normal.y),    zx_number(t)};
          ZxValue out = callback(r, w, fn, v, 6);
          if (out.type == ZX_NUMBER && out.number >= 0) {
            limit = out.number;
          }
        } else if (zp_overlap((ZpBounds){a, b}, zp_bounds(s, body->state.pose, k)) &&
                   !zlua_truth(callback(r, w, fn, &f->h.value, 1))) {
          limit = 0;
        }
      }
    }
  }
  w->locked = 0;
  return love_nothing(r);
}

LOVE_NATIVE(query_box) {
  return query(r, args, n, 0);
}

LOVE_NATIVE(query_ray) {
  return query(r, args, n, 1);
}

const LoveFunction world_methods[] = {ENTRY(destroy, world_destroy),
                                      ENTRY(isDestroyed, destroyed),
                                      ENTRY(isLocked, world_locked),
                                      BOTH(Gravity, gravity),
                                      SWITCH(SleepingAllowed, world_sleep),
                                      ENTRY(translateOrigin, translate_origin),
                                      ENTRY(getBodyCount, bodies_count),
                                      ENTRY(getBodies, bodies_list),
                                      ENTRY(getJointCount, joints_count),
                                      ENTRY(getJoints, joints_list),
                                      ENTRY(getContacts, contacts_list),
                                      ENTRY(getContactCount, contacts_count),
                                      BOTH(Callbacks, callbacks),
                                      BOTH(ContactFilter, contact_filter),
                                      ENTRY(update, update),
                                      ENTRY(queryBoundingBox, query_box),
                                      ENTRY(rayCast, query_ray),
                                      END_METHODS};

LOVE_NATIVE(distance_between) {
  Fixture *a = FIXTURE(), *b = live(args, n, 1, &fixture_class);
  ZpVec x, y;
  double d = zp_distance(a->geometry, a->body->state.pose, b->geometry,
                         b->body->state.pose, &x, &y);
  if (d < 0) {
    zx_error("Invalid fixture geometry");
  }
  double units = UNITS;
  return love_values(r,
                     (ZxValue[]){zx_number(d * units), zx_number(x.x * units),
                                 zx_number(x.y * units), zx_number(y.x * units),
                                 zx_number(y.y * units)},
                     5);
}

const LoveFunction love_dynamics_functions[] = {
    {"physics", "getDistance", distance_between},
    {"physics", "newWorld", new_world},
    {"physics", "newBody", new_body},
    {"physics", "newFixture", new_fixture},
    END_METHODS};
