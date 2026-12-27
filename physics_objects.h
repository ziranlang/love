#ifndef LOVE_PHYSICS_OBJECTS_H
#define LOVE_PHYSICS_OBJECTS_H
#include "physics_bridge.h"
#include <stdlib.h>
#include <string.h>

typedef struct Handle Handle;

typedef struct {
  Handle **items;
  size_t count, capacity;
} Links;
typedef struct World World;

struct Handle {
  ZxValue value, user;
  World *world;
  int dead;
};

struct World {
  Handle h;
  Links bodies, joints, contacts;
  ZpProxy *proxies;
  size_t capacity, proxy_count, exposed_circles;
  int proxies_valid, stable_sensors;
  ZpVec gravity;
  int sleep, locked;
  ZxValue callback[5];
};

typedef struct {
  Handle h;
  ZpBody state;
  ZpPose proxy_pose;
  int proxy_active;
  Links fixtures;
  struct Joint *blocked;
} Body;

typedef struct {
  Handle h;
  Body *body;
  ZxValue shape;
  ZpShape *geometry; /* Owned by the fixture until getShape transfers it to shape. */
  struct Contact *previous;
  double density, friction, restitution;
  int sensor, group, exposed_circle;
  unsigned category, mask;
} Fixture;

typedef struct Joint {
  Handle h;
  struct Joint *next_blocked;
  Body *a, *b;
  ZpJoint state;
  Handle *parents[2];
} Joint;

typedef struct Contact {
  Handle h;
  struct Contact *next_previous;
  Fixture *a, *b;
  size_t ia, ib;
  ZpHit hit;
  double friction, restitution;
  int enabled, touching;
} Contact;

extern const ZxClass world_class, body_class, fixture_class, contact_class,
    joint_classes[];
extern const LoveFunction world_methods[], body_methods[], fixture_methods[],
    contact_methods[];
void *live(const ZxValue *, size_t, size_t, const ZxClass *);
void *make_handle(ZxRuntime *, size_t, const ZxClass *, const LoveFunction *, World *,
                  Links *);
void detach(Links *, Handle *);
void trace_handle(Handle *, void (*)(ZxValue));
void unlocked(World *);
void destroy_joint(Joint *);
ZxValue list_values(ZxRuntime *, Links *, Body *filter, int contacts);
ZxValue vector_value(ZxRuntime *, ZpVec, double);
ZxValue pair_number(ZxRuntime *, double, double);
int option_index(ZxRuntime *, const ZxValue *, size_t, size_t, const char *const *);
double finite_arg(ZxRuntime *r, const ZxValue *, size_t, size_t);
double nonnegative(double);
#define NUM(i) finite_arg(r, args, n, i)
#define OPT(i, d) (love_is_nil(love_argument(args, n, i)) ? (d) : NUM(i))
#define BOOL(i) love_boolean(args, n, i, 0)
#define UNITS love_meter(r)
#define VEC(i) ((ZpVec){NUM(i) / UNITS, NUM((i) + 1) / UNITS})
#define VECTOR(p) vector_value(r, p, UNITS)
#define WORLD() ((World *)live(args, n, 0, &world_class))
#define BODY() ((Body *)live(args, n, 0, &body_class))
#define FIXTURE() ((Fixture *)live(args, n, 0, &fixture_class))
#define CONTACT() ((Contact *)live(args, n, 0, &contact_class))
#define ENTRY(name, fn) {NULL, #name, fn}
#define END_METHODS {NULL, NULL, NULL}
#define ACCESSOR(prefix, receiver, field, scale, check)                                \
  LOVE_NATIVE(prefix##_get) {                                                          \
    return zx_number((receiver)->field * (scale));                                     \
  }                                                                                    \
  LOVE_NATIVE(prefix##_set) {                                                          \
    double value = NUM(1) / (scale);                                                   \
    (receiver)->field = check(value);                                                  \
    return love_nothing(r);                                                            \
  }
#define FLAG(prefix, receiver, field)                                                  \
  LOVE_NATIVE(prefix##_get) {                                                          \
    return zx_boolean((receiver)->field);                                              \
  }                                                                                    \
  LOVE_NATIVE(prefix##_set) {                                                          \
    (receiver)->field = BOOL(1);                                                       \
    return love_nothing(r);                                                            \
  }
#define BOTH(name, fn) ENTRY(get##name, fn##_get), ENTRY(set##name, fn##_set)
#define SWITCH(name, fn) ENTRY(is##name, fn##_get), ENTRY(set##name, fn##_set)
#define ANY(x) (x)
#define USER_DATA(receiver)                                                            \
  LOVE_NATIVE(get_user) {                                                              \
    return (receiver)->h.user;                                                         \
  }                                                                                    \
  LOVE_NATIVE_VALUES(set_user) {                                                       \
    (receiver)->h.user = love_argument(args, n, 1);                                    \
    return love_nothing(r);                                                            \
  }
#define USER_METHODS ENTRY(getUserData, get_user), ENTRY(setUserData, set_user)
#endif
