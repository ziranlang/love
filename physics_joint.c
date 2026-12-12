#include "physics_objects.h"
static const char *const names[] = {"distance", "friction",  "gear",   "motor",
                                    "mouse",    "prismatic", "pulley", "revolute",
                                    "rope",     "weld",      "wheel"};

static void trace(void *data, void (*mark)(ZxValue)) {
  Joint *j = data;
  trace_handle(&j->h, mark);
  mark(j->a->h.value);
  mark(j->b->h.value);
  if (j->parents[0]) {
    mark(j->parents[0]->value);
    mark(j->parents[1]->value);
  }
}

#define CLASS(type) {.name = #type "Joint", .trace = trace, .finalize = free}
const ZxClass joint_classes[] = {CLASS(Distance), CLASS(Friction), CLASS(Gear),
                                 CLASS(Motor),    CLASS(Mouse),    CLASS(Prismatic),
                                 CLASS(Pulley),   CLASS(Revolute), CLASS(Rope),
                                 CLASS(Weld),     CLASS(Wheel)};

static Joint *checked(ZxValue v, int allow_dead) {
  for (int i = 0; i <= ZP_WHEEL; i++) {
    Joint *j = zx_userdata_data(v, &joint_classes[i]);
    if (j) {
      if (j->h.dead && !allow_dead) {
        zx_error("Destroyed joint");
      }
      return j;
    }
  }
  zx_error("Joint expected");
}

#define JOINT() checked(love_argument(args, n, 0), 0)
#define J() (&JOINT()->state)
#define LENGTH_SCALE (J()->kind == ZP_PRISMATIC ? UNITS : 1)
static const LoveFunction *const methods[];

static ZxValue construct(ZxRuntime *r, const ZxValue *args, size_t n,
                         ZpJointKind kind) {
  Body *a, *b;
  Joint *first = NULL, *second = NULL;
  ZpVec x = {0}, y = {0}, axis = {1, 0};
  size_t flag = 0;
  if (kind == ZP_GEAR) {
    first = JOINT();
    second = checked(love_argument(args, n, 1), 0);
    if ((first->state.kind != ZP_REVOLUTE && first->state.kind != ZP_PRISMATIC) ||
        (second->state.kind != ZP_REVOLUTE && second->state.kind != ZP_PRISMATIC)) {
      zx_error("Gear requires revolute or prismatic joints");
    }
    a = first->b;
    b = second->b;
    x = zp_anchor_b(&first->state);
    y = zp_anchor_b(&second->state);
    flag = 3;
  } else {
    a = BODY();
    b = kind == ZP_MOUSE ? a : live(args, n, 1, &body_class);
    switch (kind) {
    case ZP_MOUSE:
      x = y = VEC(1);
      flag = n;
      break;
    case ZP_MOTOR:
      x = a->state.pose.p;
      y = b->state.pose.p;
      flag = (n > 2 && args[2].type == ZX_BOOLEAN) ? 2 : 3;
      break;
    case ZP_DISTANCE:
    case ZP_ROPE:
      x = VEC(2);
      y = VEC(4);
      flag = kind == ZP_ROPE ? 7 : 6;
      break;
    case ZP_PULLEY:
      x = VEC(6);
      y = VEC(8);
      flag = 11;
      break;
    case ZP_PRISMATIC:
    case ZP_WHEEL:
      x = VEC(2);
      y = n >= 8 ? VEC(4) : x;
      flag = n >= 8 ? 8 : 6;
      axis = (ZpVec){NUM(flag - 2), NUM(flag - 1)};
      if (!zp_length(axis)) {
        zx_error("Zero joint axis");
      }
      break;
    default:
      x = VEC(2);
      y = n >= 6 ? VEC(4) : x;
      flag = n >= 6 ? 6 : 4;
      break;
    }
  }
  World *w = a->h.world;
  unlocked(w);
  if (w != b->h.world || (a == b && kind != ZP_MOUSE)) {
    zx_error("Expected distinct bodies in the same world");
  }
  ZpJoint z = zp_joint(kind, &a->state, &b->state, x, y);
  z.collide = love_boolean(args, n, flag, kind == ZP_PULLEY);
  z.axis = zp_rotate(zp_unit(axis), -a->state.pose.angle);
  if (kind == ZP_PRISMATIC || kind == ZP_WELD || kind == ZP_REVOLUTE) {
    z.reference = OPT(flag + 1, z.reference);
  }
  if (kind == ZP_MOUSE) {
    z.target = x;
    z.max_force = 1000 * b->state.mass.mass;
    z.frequency = 5;
    z.damping = .7;
  }
  if (kind == ZP_WHEEL) {
    z.frequency = 2;
    z.damping = .7;
  }
  if (kind == ZP_MOTOR) {
    z.correction = flag == 2 ? .3 : OPT(2, .3);
    if (z.correction < 0 || z.correction > 1) {
      zx_error("Invalid correction factor");
    }
    z.max_force = z.max_torque = 1;
  }
  if (kind == ZP_ROPE) {
    z.length = nonnegative(NUM(6)) / UNITS;
  }
  if (kind == ZP_PULLEY) {
    z.ground_a = VEC(2);
    z.ground_b = VEC(4);
    z.ratio = OPT(10, 1);
    if (z.ratio <= 0) {
      zx_error("Invalid pulley ratio");
    }
    z.constant =
        zp_length(zp_sub(x, z.ground_a)) + z.ratio * zp_length(zp_sub(y, z.ground_b));
  }
  if (kind == ZP_PULLEY) {
    z.max_a = z.constant;
    z.max_b = z.constant / z.ratio;
  }
  if (kind == ZP_GEAR) {
    z.driver = &first->state;
    z.driven = &second->state;
    z.ratio = OPT(2, 1);
    z.constant = zp_coordinate(z.driver) + z.ratio * zp_coordinate(z.driven);
  }
  Joint *j =
      make_handle(r, sizeof *j, &joint_classes[kind], methods[kind], w, &w->joints);
  j->a = a;
  j->b = b;
  j->state = z;
  if (first) {
    j->parents[0] = &first->h;
    j->parents[1] = &second->h;
  }
  return j->h.value;
}

#define CONSTRUCTOR(name, kind)                                                        \
  LOVE_NATIVE(name) {                                                                  \
    return construct(r, args, n, kind);                                                \
  }

CONSTRUCTOR(distance, ZP_DISTANCE);
CONSTRUCTOR(friction, ZP_FRICTION);
CONSTRUCTOR(gear, ZP_GEAR);
CONSTRUCTOR(motor, ZP_MOTOR);
CONSTRUCTOR(mouse, ZP_MOUSE);
CONSTRUCTOR(prismatic, ZP_PRISMATIC);
CONSTRUCTOR(pulley, ZP_PULLEY);
CONSTRUCTOR(revolute, ZP_REVOLUTE);
CONSTRUCTOR(rope, ZP_ROPE);
CONSTRUCTOR(weld, ZP_WELD);
CONSTRUCTOR(wheel, ZP_WHEEL);

void destroy_joint(Joint *j) {
  Links *l = &j->h.world->joints;
  for (size_t i = l->count; i--;) {
    Joint *p = (Joint *)l->items[i];
    if (p->parents[0] == &j->h || p->parents[1] == &j->h) {
      detach(l, &p->h);
    }
  }
  detach(l, &j->h);
}

LOVE_NATIVE(destroy) {
  Joint *j = JOINT();
  unlocked(j->h.world);
  destroy_joint(j);
  return love_nothing(r);
}

LOVE_NATIVE(destroyed) {
  return zx_boolean(checked(love_argument(args, n, 0), 1)->h.dead);
}

LOVE_NATIVE(type) {
  return love_text(r, names[J()->kind]);
}

LOVE_NATIVE(bodies) {
  Joint *j = JOINT();
  ZxValue out[] = {j->state.kind == ZP_MOUSE ? zx_void() : j->a->h.value,
                   j->b->h.value};
  return love_values(r, out, 2);
}

LOVE_NATIVE(parents) {
  Joint *j = JOINT();
  if (!j->parents[0]) {
    zx_error("Gear joint expected");
  }
  ZxValue out[] = {j->parents[0]->value, j->parents[1]->value};
  return love_values(r, out, 2);
}

static ZxValue pairs(ZxRuntime *r, ZpVec a, ZpVec b) {
  double scale = UNITS;
  ZxValue v[] = {zx_number(a.x * scale), zx_number(a.y * scale), zx_number(b.x * scale),
                 zx_number(b.y * scale)};
  return love_values(r, v, 4);
}

LOVE_NATIVE(anchors) {
  ZpJoint *j = J();
  return pairs(r, zp_anchor_a(j), zp_anchor_b(j));
}

LOVE_NATIVE(ground) {
  ZpJoint *j = J();
  return pairs(r, j->ground_a, j->ground_b);
}

LOVE_NATIVE(length_a) {
  ZpJoint *j = J();
  return zx_number(zp_length(zp_sub(zp_anchor_a(j), j->ground_a)) * UNITS);
}

LOVE_NATIVE(length_b) {
  ZpJoint *j = J();
  return zx_number(zp_length(zp_sub(zp_anchor_b(j), j->ground_b)) * UNITS);
}

LOVE_NATIVE(collide) {
  return zx_boolean(J()->collide);
}

LOVE_NATIVE(reaction) {
  return vector_value(r, J()->impulse, NUM(1) * UNITS);
}

LOVE_NATIVE(reaction_torque) {
  return zx_number(J()->angular_impulse * NUM(1) * UNITS * UNITS);
}

LOVE_NATIVE(axis) {
  ZpJoint *j = J();
  return vector_value(r, zp_rotate(j->axis, j->a->pose.angle), 1);
}

LOVE_NATIVE(reference) {
  return zx_number(J()->reference);
}

LOVE_NATIVE(coordinate) {
  ZpJoint *j = J();
  return zx_number(zp_coordinate(j) * (j->kind == ZP_REVOLUTE ? 1 : UNITS));
}

LOVE_NATIVE(speed) {
  return zx_number(zp_joint_speed(J()) * LENGTH_SCALE);
}

LOVE_NATIVE(target_get) {
  return VECTOR(J()->target);
}

LOVE_NATIVE(target_set) {
  J()->target = VEC(1);
  JOINT()->b->state.awake = 1;
  return love_nothing(r);
}

LOVE_NATIVE(offset_get) {
  return VECTOR(J()->offset);
}

LOVE_NATIVE(offset_set) {
  J()->offset = VEC(1);
  return love_nothing(r);
}

LOVE_NATIVE(limits_get) {
  ZpJoint *j = J();
  double scale = LENGTH_SCALE;
  return pair_number(r, j->lower * scale, j->upper * scale);
}

LOVE_NATIVE(limits_set) {
  ZpJoint *j = J();
  double scale = LENGTH_SCALE, low = NUM(1) / scale, high = NUM(2) / scale;
  if (low > high) {
    zx_error("Limit order");
  }
  j->lower = low;
  j->upper = high;
  return love_nothing(r);
}

LOVE_NATIVE(motor_force) {
  return zx_number(J()->motor_impulse * NUM(1) * UNITS);
}

LOVE_NATIVE(motor_torque) {
  return zx_number(J()->motor_impulse * NUM(1) * UNITS * UNITS);
}

USER_DATA(JOINT());
FLAG(motor_on, J(), motor);
FLAG(limited, J(), limited);
ACCESSOR(lower, J(), lower, LENGTH_SCALE, ANY);
ACCESSOR(upper, J(), upper, LENGTH_SCALE, ANY);
ACCESSOR(angular_offset, J(), angular_offset, 1, ANY);
ACCESSOR(length, J(), length, UNITS, nonnegative);
ACCESSOR(frequency, J(), frequency, 1, nonnegative);
ACCESSOR(damping, J(), damping, 1, nonnegative);
ACCESSOR(ratio, J(), ratio, 1, ANY);
ACCESSOR(constant, J(), constant, UNITS, nonnegative);

LOVE_NATIVE(pulley_ratio) {
  double value = NUM(1);
  if (value <= 0) {
    zx_error("Expected positive ratio");
  }
  J()->ratio = value;
  return love_nothing(r);
}

LOVE_NATIVE(max_lengths) {
  ZpJoint *j = J();
  return pair_number(r, j->max_a * UNITS, j->max_b * UNITS);
}

LOVE_NATIVE(set_max_lengths) {
  double a = NUM(1), b = NUM(2);
  if (a <= 0 || b <= 0) {
    zx_error("Expected positive lengths");
  }
  ZpJoint *j = J();
  j->max_a = a / UNITS;
  j->max_b = b / UNITS;
  return love_nothing(r);
}

ACCESSOR(max_force, J(), max_force, UNITS, nonnegative);
ACCESSOR(max_torque, J(), max_torque, UNITS *UNITS, nonnegative);
ACCESSOR(max_motor_force, J(), motor_force, UNITS, nonnegative);
ACCESSOR(max_motor_torque, J(), motor_torque, UNITS *UNITS, nonnegative);
ACCESSOR(motor_speed, J(), speed, LENGTH_SCALE, ANY);
#define COMMON                                                                         \
  ENTRY(getType, type), ENTRY(getBodies, bodies), ENTRY(getAnchors, anchors),          \
      ENTRY(getCollideConnected, collide), ENTRY(getReactionForce, reaction),          \
      ENTRY(getReactionTorque, reaction_torque), ENTRY(destroy, destroy),              \
      ENTRY(isDestroyed, destroyed), USER_METHODS
#define SPRING BOTH(Frequency, frequency), BOTH(DampingRatio, damping)
#define MOTOR                                                                          \
  SWITCH(MotorEnabled, motor_on), BOTH(MotorSpeed, motor_speed),                       \
      ENTRY(getJointSpeed, speed)
#define TORQUE                                                                         \
  BOTH(MaxMotorTorque, max_motor_torque), ENTRY(getMotorTorque, motor_torque)
#define LIMITS                                                                         \
  ENTRY(areLimitsEnabled, limited_get), ENTRY(setLimitsEnabled, limited_set),          \
      BOTH(Limits, limits), BOTH(LowerLimit, lower), BOTH(UpperLimit, upper),          \
      ENTRY(getReferenceAngle, reference)

static const LoveFunction distances[] = {COMMON, SPRING, BOTH(Length, length),
                                         END_METHODS};
static const LoveFunction frictions[] = {COMMON, BOTH(MaxForce, max_force),
                                         BOTH(MaxTorque, max_torque), END_METHODS};
static const LoveFunction gears[] = {COMMON, ENTRY(getJoints, parents),
                                     BOTH(Ratio, ratio), END_METHODS};
static const LoveFunction motors[] = {COMMON, BOTH(LinearOffset, offset),
                                      BOTH(AngularOffset, angular_offset), END_METHODS};
static const LoveFunction mice[] = {COMMON, BOTH(Target, target),
                                    BOTH(MaxForce, max_force), SPRING, END_METHODS};
static const LoveFunction sliders[] = {COMMON,
                                       MOTOR,
                                       LIMITS,
                                       ENTRY(getAxis, axis),
                                       ENTRY(getJointTranslation, coordinate),
                                       BOTH(MaxMotorForce, max_motor_force),
                                       ENTRY(getMotorForce, motor_force),
                                       END_METHODS};
static const LoveFunction pulleys[] = {COMMON,
                                       ENTRY(getGroundAnchors, ground),
                                       ENTRY(getLengthA, length_a),
                                       ENTRY(getLengthB, length_b),
                                       ENTRY(getRatio, ratio_get),
                                       ENTRY(setRatio, pulley_ratio),
                                       BOTH(Constant, constant),
                                       ENTRY(getMaxLengths, max_lengths),
                                       ENTRY(setMaxLengths, set_max_lengths),
                                       END_METHODS};
static const LoveFunction hinges[] = {COMMON,
                                      MOTOR,
                                      TORQUE,
                                      LIMITS,
                                      ENTRY(hasLimitsEnabled, limited_get),
                                      ENTRY(getJointAngle, coordinate),
                                      END_METHODS};
static const LoveFunction ropes[] = {COMMON, BOTH(MaxLength, length), END_METHODS};
static const LoveFunction welds[] = {COMMON, SPRING,
                                     ENTRY(getReferenceAngle, reference), END_METHODS};
static const LoveFunction wheels[] = {COMMON,
                                      MOTOR,
                                      TORQUE,
                                      ENTRY(getAxis, axis),
                                      ENTRY(getJointTranslation, coordinate),
                                      BOTH(SpringFrequency, frequency),
                                      BOTH(SpringDampingRatio, damping),
                                      END_METHODS};
static const LoveFunction *const methods[] = {distances, frictions, gears,   motors,
                                              mice,      sliders,   pulleys, hinges,
                                              ropes,     welds,     wheels};
#define NEW(name, fn) {"physics", "new" #name "Joint", fn}
const LoveFunction love_joint_functions[] = {
    NEW(Distance, distance), NEW(Friction, friction), NEW(Gear, gear),
    NEW(Motor, motor),       NEW(Mouse, mouse),       NEW(Prismatic, prismatic),
    NEW(Pulley, pulley),     NEW(Revolute, revolute), NEW(Rope, rope),
    NEW(Weld, weld),         NEW(Wheel, wheel),       END_METHODS};
