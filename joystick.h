#include "controller.h"
#if defined(__EMSCRIPTEN__) || (defined(__linux__) && !defined(__ANDROID__))
#define LOVE_HARDWARE_PADS
#endif

typedef struct {
  ZxController pad;
  unsigned id;
  ZxValue haptics;
} Joystick;

static void joystick_free(void *ptr) {
#ifdef LOVE_HARDWARE_PADS
  Joystick *j = ptr;
  if (!j->pad.software) {
    zx_controller_close(&j->pad);
  }
#endif
  free(ptr);
}

static void joystick_trace(void *ptr, void (*mark)(ZxValue)) {
  mark(((Joystick *)ptr)->haptics);
}

static const ZxClass joystick_class = {"Joystick", joystick_free, joystick_trace};
static const LoveFunction joystick_methods[];
#define JOY ((Joystick *)love_check(args, n, 0, &joystick_class, "Joystick"))
#define PAD (&JOY->pad)

static ZxValue devices(ZxRuntime *r) {
  ZxValue list = love_registry(r, "pad.devices");
  if (list.type != ZX_ARRAY) {
    list = zx_array(r, NULL, 0);
    love_set_registry(r, "pad.devices", list);
  }
  return list;
}

static ZxValue connect_pad(ZxRuntime *r, Joystick *j) {
  j->id = ++database(r)->next_id;
  if (j->pad.software) {
    j->pad.instance = 0x10000 + (int)j->id;
  }
  ZxValue list = devices(r),
          value = love_object(r, &joystick_class, j, "Joystick", joystick_methods);
  zx_array_push(r, list, value);
  love_event_push(r, "joystickadded", &value, 1);
  return value;
}

static ZxPadMapping *pad_map(ZxRuntime *r, ZxController *p) {
  ZxPadMapping key = {0};
  memcpy(key.guid, p->guid, sizeof key.guid);
  ZxPadMapping *mapped = lookup(database(r), &key, 0);
  return mapped ? mapped : p->standard.guid[0] ? &p->standard : NULL;
}

static const char *pad_name(int id) {
  return id == 4 ? "triggerleft" : id == 5 ? "triggerright" : zx_pad_control_name(id);
}

static int pad_control(ZxRuntime *r, const ZxValue *args, size_t n, size_t i) {
  char *name = love_string(r, args, n, i, NULL, "gamepad");
  int id = zx_pad_control(!strcmp(name, "triggerleft")    ? "lefttrigger"
                          : !strcmp(name, "triggerright") ? "righttrigger"
                                                          : name);
  free(name);
  if (id < 0) {
    zx_error("Unknown gamepad control");
  }
  return id;
}

static void transitions(ZxRuntime *r, ZxValue value, ZxController *p,
                        const ZxPadState *before) {
  ZxValue a[] = {value, zx_void(), zx_void()};
  for (unsigned k = 0; k < p->axes; k++) {
    if (before->axes[k] != p->state.axes[k]) {
      a[1] = zx_number(k + 1);
      a[2] = zx_number(p->state.axes[k]);
      love_event_push(r, "joystickaxis", a, 3);
    }
  }
  for (unsigned k = 0; k < p->buttons; k++) {
    if (before->buttons[k] != p->state.buttons[k]) {
      a[1] = zx_number(k + 1);
      love_event_push(r, p->state.buttons[k] ? "joystickpressed" : "joystickreleased",
                      a, 2);
    }
  }
  for (unsigned k = 0; k < p->hats; k++) {
    if (before->hats[k] != p->state.hats[k]) {
      a[1] = zx_number(k + 1);
      a[2] = love_text(r, zx_pad_direction(p->state.hats[k]));
      love_event_push(r, "joystickhat", a, 3);
    }
  }
  ZxPadMapping *m = pad_map(r, p);
  if (m) {
    for (int id = 0; id < ZX_PAD_CONTROLS; id++) {
      double now = zx_controller_read(p, m, id),
             old = zx_pad_read(m, id, before->axes, p->axes, before->buttons,
                               p->buttons, before->hats, p->hats);
      if (id < 6 ? old == now : (old > .5) == (now > .5)) {
        continue;
      }
      a[1] = love_text(r, pad_name(id));
      a[2] = zx_number(now);
      love_event_push(r,
                      id < 6     ? "gamepadaxis"
                      : now > .5 ? "gamepadpressed"
                                 : "gamepadreleased",
                      a, id < 6 ? 3 : 2);
    }
  }
}

static int vibrate(ZxRuntime *r, Joystick *j, double left, double right,
                   double duration) {
  ZxController *p = &j->pad;
  if (!p->connected || !p->rumble) {
    return 0;
  }
  left = fmin(1, fmax(0, left));
  right = fmin(1, fmax(0, right));
  if (duration == 0) {
    left = right = 0;
  }
#ifdef LOVE_HARDWARE_PADS
  if (!p->software &&
      !zx_controller_vibrate(p, left, right,
                             duration < 0
                                 ? UINT32_MAX
                                 : (unsigned)fmin(UINT32_MAX, ceil(duration * 1000)))) {
    return 0;
  }
#endif
  p->low = left;
  p->high = right;
  p->expires = duration > 0 ? love_time() + duration : 0;
  if (p->software) {
    zlua_call(r, 0, j->haptics,
              (ZxValue[]){zx_number(left), zx_number(right), zx_number(duration)}, 3);
  }
  return 1;
}

static void expire(ZxRuntime *r, Joystick *j) {
  if (j->pad.expires > 0 && love_time() >= j->pad.expires) {
    vibrate(r, j, 0, 0, 0);
  }
}

void love_gamepad_step(ZxRuntime *r) {
  ZxValue list = devices(r);
  size_t count = list.heap->length, keep = 0;
#ifdef LOVE_HARDWARE_PADS
  int total = zx_controller_count();
#endif
  for (size_t i = 0; i < count; i++) {
    ZxValue v = list.heap->items[i];
    Joystick *j = zx_userdata_data(v, &joystick_class);
    if (!j) {
      continue;
    }
    ZxController *p = &j->pad;
#ifdef LOVE_HARDWARE_PADS
    if (!p->software) {
      ZxPadState old = p->state;
      if (!zx_controller_update(p)) {
        zx_controller_close(p);
      } else if (memcmp(&old, &p->state, sizeof old)) {
        transitions(r, v, p, &old);
      }
    }
#endif
    if (!p->connected) {
      love_event_push(r, "joystickremoved", &v, 1);
      continue;
    }
    if (keep != i) {
      zx_set(r, list, zx_number(keep), v);
    }
    keep++;
  }
  if (keep < count) {
    zx_set(r, list, zx_utf8(r, "length"), zx_number(keep));
  }
#ifdef LOVE_HARDWARE_PADS
  for (int i = 0; i < total; i++) {
    int instance = zx_controller_instance(i);
    if (instance < 0) {
      continue;
    }
    int found = 0;
    for (size_t k = 0; k < keep; k++) {
      Joystick *j = zx_userdata_data(list.heap->items[k], &joystick_class);
      if (!j->pad.software && j->pad.instance == instance) {
        found = 1;
        break;
      }
    }
    if (found) {
      continue;
    }
    Joystick *j = calloc(1, sizeof *j);
    if (!j) {
      zx_error("out of memory");
    }
    j->haptics = zx_void();
    if (zx_controller_open(&j->pad, i)) {
      connect_pad(r, j);
    } else {
      joystick_free(j);
    }
  }
#endif
  /* A vibration callback can disconnect a pad and reenter this function.
   * Finish compacting first and recheck the list after each callback. */
  for (size_t i = 0; i < list.heap->length; i++) {
    Joystick *j = zx_userdata_data(list.heap->items[i], &joystick_class);
    expire(r, j);
  }
}

LOVE_NATIVE(pads_count) {
  love_gamepad_step(r);
  return zx_number(devices(r).heap->length);
}

LOVE_NATIVE(pads_list) {
  love_gamepad_step(r);
  ZxValue list = devices(r);
  size_t count = list.heap->length;
  ZxValue result = zlua_table(r, count, 0);
  for (size_t i = 0; i < count; i++) {
    zlua_table_set(r, result, zx_number(i + 1), list.heap->items[i]);
  }
  return result;
}

LOVE_NATIVE(joy_name) {
  return love_text(r, PAD->name);
}

LOVE_NATIVE(joy_guid) {
  return love_text(r, PAD->guid);
}

LOVE_NATIVE(joy_connected) {
  return zx_boolean(PAD->connected);
}

LOVE_NATIVE(joy_id) {
  Joystick *j = JOY;
  return love_values(r,
                     (ZxValue[]){zx_number(j->id), j->pad.connected
                                                       ? zx_number(j->pad.instance + 1)
                                                       : zx_void()},
                     2);
}

LOVE_NATIVE(joy_info) {
  ZxController *p = PAD;
  return love_values(
      r,
      (ZxValue[]){zx_number(p->vendor), zx_number(p->product), zx_number(p->version)},
      3);
}

LOVE_NATIVE(joy_axis_count) {
  return zx_number(PAD->axes);
}

LOVE_NATIVE(joy_button_count) {
  return zx_number(PAD->buttons);
}

LOVE_NATIVE(joy_hat_count) {
  return zx_number(PAD->hats);
}

LOVE_NATIVE(joy_axes) {
  ZxController *p = PAD;
  ZxValue out[64];
  for (unsigned i = 0; i < p->axes; i++) {
    out[i] = zx_number(p->state.axes[i]);
  }
  return love_values(r, out, p->axes);
}

static unsigned input_index(ZxRuntime *r, const ZxValue *args, size_t n, size_t at,
                            unsigned limit) {
  double value = love_number(r, args, n, at, "joystick");
  return value >= 1 && value <= limit && floor(value) == value ? (unsigned)value - 1
                                                               : limit;
}

LOVE_NATIVE(joy_axis) {
  ZxController *p = PAD;
  unsigned index = input_index(r, args, n, 1, p->axes);
  return zx_number(index < p->axes ? p->state.axes[index] : 0);
}

LOVE_NATIVE(joy_hat) {
  ZxController *p = PAD;
  unsigned i = input_index(r, args, n, 1, p->hats);
  return love_text(r, i < p->hats ? zx_pad_direction(p->state.hats[i]) : "");
}

LOVE_NATIVE(joy_down) {
  ZxController *p = PAD;
  for (size_t k = 1; k < n; k++) {
    unsigned i = input_index(r, args, n, k, p->buttons);
    if (i < p->buttons && p->state.buttons[i]) {
      return zx_boolean(1);
    }
  }
  return zx_boolean(0);
}

LOVE_NATIVE(joy_gamepad) {
  return zx_boolean(pad_map(r, PAD) != NULL);
}

LOVE_NATIVE(joy_game_axis) {
  ZxController *p = PAD;
  int id = pad_control(r, args, n, 1);
  if (id >= 6) {
    zx_error("Expected gamepad axis");
  }
  return zx_number(zx_controller_read(p, pad_map(r, p), id));
}

LOVE_NATIVE(joy_game_down) {
  ZxController *p = PAD;
  ZxPadMapping *m = pad_map(r, p);
  for (size_t k = 1; k < n; k++) {
    int id = pad_control(r, args, n, k);
    if (id < 6) {
      zx_error("Expected gamepad button");
    }
    if (zx_controller_read(p, m, id) > .5) {
      return zx_boolean(1);
    }
  }
  return zx_boolean(0);
}

LOVE_NATIVE(joy_binding) {
  ZxPadMapping *m = pad_map(r, PAD);
  int id = pad_control(r, args, n, 1);
  if (!m || !m->inputs[id].type) {
    return love_nothing(r);
  }
  ZxPadInput in = m->inputs[id];
  return love_values(r,
                     (ZxValue[]){love_text(r, in.type == ZX_PAD_HAT      ? "hat"
                                              : in.type == ZX_PAD_BUTTON ? "button"
                                                                         : "axis"),
                                 zx_number(in.index + 1),
                                 love_text(r, zx_pad_direction(in.hat))},
                     in.type == ZX_PAD_HAT ? 3 : 2);
}

LOVE_NATIVE(joy_mapping) {
  ZxPadMapping *m = pad_map(r, PAD);
  char text[768];
  return m && zx_pad_format(m, text, sizeof text) ? love_text(r, text) : zx_void();
}

LOVE_NATIVE(joy_haptic) {
  return zx_boolean(PAD->rumble);
}

LOVE_NATIVE(joy_set_vibration) {
  Joystick *j = JOY;
  double left = love_optional(r, args, n, 1, 0, "setVibration");
  return zx_boolean(vibrate(r, j, left,
                            love_optional(r, args, n, 2, left, "setVibration"),
                            love_optional(r, args, n, 3, -1, "setVibration")));
}

LOVE_NATIVE(joy_vibration) {
  Joystick *j = JOY;
  expire(r, j);
  return love_values(r, (ZxValue[]){zx_number(j->pad.low), zx_number(j->pad.high)}, 2);
}

/* Software input for remote controllers, replays, and virtual touch controls. */
LOVE_NATIVE(new_virtual) {
  ZxPadMapping key = mapping_key(r, args, n);
  unsigned sizes[6] = {64, 256, 16, 65535, 65535, 65535};
  for (unsigned i = 0; i < 6; i++) {
    double v = love_optional(r, args, n, 2 + i, 0, "newVirtualJoystick");
    if (!(v >= 0 && v <= sizes[i] && v == floor(v))) {
      zx_error("Invalid joystick descriptor");
    }
    sizes[i] = (unsigned)v;
  }
  ZxValue sink = love_argument(args, n, 8);
  if (!love_is_nil(sink) && sink.type != ZX_FUNCTION) {
    zx_error("Expected a vibration callback");
  }
  char *name = love_string(r, args, n, 1, NULL, "newVirtualJoystick");
  Joystick *j = calloc(1, sizeof *j);
  if (!j) {
    free(name);
    zx_error("out of memory");
  }
  j->haptics = sink;
  ZxController *p = &j->pad;
  p->rumble = sink.type == ZX_FUNCTION;
  p->connected = p->software = 1;
  memcpy(p->guid, key.guid, sizeof p->guid);
  snprintf(p->name, sizeof p->name, "%s", name);
  free(name);
  p->axes = sizes[0];
  p->buttons = sizes[1];
  p->hats = sizes[2];
  p->vendor = sizes[3];
  p->product = sizes[4];
  p->version = sizes[5];
  return connect_pad(r, j);
}

LOVE_NATIVE(virtual_input) {
  ZxController *p = PAD;
  if (!p->software || !p->connected) {
    zx_error("Expected a connected virtual joystick");
  }
  char *kind = love_string(r, args, n, 1, NULL, "setVirtualInput");
  int type = !strcmp(kind, "axis")     ? ZX_PAD_AXIS
             : !strcmp(kind, "button") ? ZX_PAD_BUTTON
             : !strcmp(kind, "hat")    ? ZX_PAD_HAT
                                       : 0;
  free(kind);
  unsigned limit = type == ZX_PAD_AXIS     ? p->axes
                   : type == ZX_PAD_BUTTON ? p->buttons
                   : type == ZX_PAD_HAT    ? p->hats
                                           : 0;
  unsigned i = input_index(r, args, n, 2, limit);
  if (i == limit) {
    zx_error("Unknown input");
  }
  ZxPadState old = p->state;
  if (type == ZX_PAD_HAT) {
    char *s = love_string(r, args, n, 3, NULL, "setVirtualInput");
    int hat = zx_pad_hat(s);
    free(s);
    if (hat < 0) {
      zx_error("Unknown hat direction");
    }
    p->state.hats[i] = hat;
  } else if (type == ZX_PAD_AXIS) {
    double axis = love_number(r, args, n, 3, "setVirtualInput");
    if (!(axis >= -1 && axis <= 1)) {
      zx_error("Axis outside range");
    }
    p->state.axes[i] = axis;
  } else {
    p->state.buttons[i] = zlua_truth(love_argument(args, n, 3));
  }
  transitions(r, args[0], p, &old);
  return love_nothing(r);
}

LOVE_NATIVE(virtual_remove) {
  Joystick *j = JOY;
  if (!j->pad.software) {
    zx_error("Expected a virtual joystick");
  }
  if (j->pad.low || j->pad.high) {
    vibrate(r, j, 0, 0, 0);
  }
  j->pad.connected = 0;
  love_gamepad_step(r);
  return love_nothing(r);
}

static const LoveFunction joystick_methods[] = {
    {"Joystick", "getName", joy_name},
    {"Joystick", "getGUID", joy_guid},
    {"Joystick", "getID", joy_id},
    {"Joystick", "getDeviceInfo", joy_info},
    {"Joystick", "isConnected", joy_connected},
    {"Joystick", "getAxisCount", joy_axis_count},
    {"Joystick", "getButtonCount", joy_button_count},
    {"Joystick", "getHatCount", joy_hat_count},
    {"Joystick", "getAxes", joy_axes},
    {"Joystick", "getAxis", joy_axis},
    {"Joystick", "getHat", joy_hat},
    {"Joystick", "isDown", joy_down},
    {"Joystick", "isGamepad", joy_gamepad},
    {"Joystick", "getGamepadAxis", joy_game_axis},
    {"Joystick", "isGamepadDown", joy_game_down},
    {"Joystick", "getGamepadMapping", joy_binding},
    {"Joystick", "getGamepadMappingString", joy_mapping},
    {"Joystick", "isVibrationSupported", joy_haptic},
    {"Joystick", "getVibration", joy_vibration},
    {"Joystick", "setVibration", joy_set_vibration},
    {"Joystick", "setVirtualInput", virtual_input},
    {"Joystick", "disconnectVirtual", virtual_remove},
    {NULL, NULL, NULL}};
#undef JOY
#undef PAD
