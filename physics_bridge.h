#ifndef LOVE_PHYSICS_BRIDGE_H
#define LOVE_PHYSICS_BRIDGE_H
#include "love.h"
#include "ziran_physics.h"
double love_meter(ZxRuntime *);
ZpShape *love_shape(ZxValue);
ZpShape *love_copy_shape(const ZpShape *);
ZxValue love_wrap_shape(ZxRuntime *, ZpShape *);
ZxValue love_bounds(ZxRuntime *, ZpBounds);
ZxValue love_mass(ZxRuntime *, ZpMass);
#endif
