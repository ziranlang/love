#include "love.h"
#include "gamepad.h"
#include "file.h"
#include <stdlib.h>
#include <string.h>

typedef struct {
  ZxPadMapping *maps;
  size_t count, capacity;
  unsigned next_id;
} Database;

static void release(void *p) {
  Database *d = p;
  free(d->maps);
  free(d);
}

static const ZxClass db_class = {.name = "ControllerMappings", .finalize = release};

static Database *database(ZxRuntime *r) {
  ZxValue value = love_registry(r, "pad.maps");
  Database *d = zx_userdata_data(value, &db_class);
  if (!d) {
    d = calloc(1, sizeof *d);
    if (!d) {
      zx_error("out of memory");
    }
    love_set_registry(r, "pad.maps", zx_userdata(r, &db_class, d, zx_void()));
  }
  return d;
}

static ZxPadMapping *lookup(Database *d, const ZxPadMapping *key, int insert) {
  for (size_t i = 0; i < d->count; i++) {
    if (!strcmp(d->maps[i].guid, key->guid)) {
      return &d->maps[i];
    }
  }
  if (!insert) {
    return NULL;
  }
  if (d->count == d->capacity) {
    size_t cap = d->capacity ? d->capacity * 2 : 4;
    ZxPadMapping *next = realloc(d->maps, cap * sizeof *next);
    if (!next) {
      zx_error("out of memory");
    }
    d->maps = next;
    d->capacity = cap;
  }
  d->maps[d->count] = *key;
  return &d->maps[d->count++];
}

static ZxPadMapping mapping_key(ZxRuntime *r, const ZxValue *args, size_t n) {
  ZxPadMapping key;
  char *guid = love_string(r, args, n, 0, NULL, "mapping");
  int ok = zx_pad_init(&key, guid, "Controller");
  free(guid);
  if (!ok) {
    zx_error("Expected a 32 digit controller GUID");
  }
  return key;
}

LOVE_NATIVE(set_mapping) {
  ZxPadMapping key = mapping_key(r, args, n);
  double index = love_number(r, args, n, 3, "setGamepadMapping");
  if (!(index >= 1 && index <= 256 && index == (int)index)) {
    zx_error("Invalid input index");
  }
  char *control = love_string(r, args, n, 1, NULL, "setGamepadMapping");
  int id = zx_pad_control(!strcmp(control, "triggerleft")    ? "lefttrigger"
                          : !strcmp(control, "triggerright") ? "righttrigger"
                                                             : control);
  free(control);
  char *s = love_string(r, args, n, 2, NULL, "setGamepadMapping");
  int type = !strcmp(s, "axis")     ? ZX_PAD_AXIS
             : !strcmp(s, "button") ? ZX_PAD_BUTTON
             : !strcmp(s, "hat")    ? ZX_PAD_HAT
                                    : 0;
  free(s);
  int hat = 0;
  if (type == ZX_PAD_HAT) {
    s = love_string(r, args, n, 4, NULL, "setGamepadMapping");
    hat = zx_pad_hat(s);
    free(s);
  }
  if (id < 0 || !type || hat < 0) {
    zx_error("Invalid controller mapping");
  }
  return zx_boolean(zx_pad_bind(lookup(database(r), &key, 1), id,
                                (ZxPadInput){type, (int)index - 1, hat}));
}

LOVE_NATIVE(get_mapping) {
  ZxPadMapping key = mapping_key(r, args, n);
  ZxPadMapping *m = lookup(database(r), &key, 0);
  char text[768];
  if (!m) {
    return zx_void();
  }
  if (!zx_pad_format(m, text, sizeof text)) {
    zx_error("Mapping too long");
  }
  return love_text(r, text);
}

LOVE_NATIVE(load_mappings) {
  size_t size;
  char *text = love_string(r, args, n, 0, &size, "loadGamepadMappings");
  if (!strchr(text, ',')) {
    unsigned char *data = love_read_for(r, text, &size);
    free(text);
    if (!data) {
      zx_error("Cannot read mapping file");
    }
    text = malloc(size + 1);
    if (!text) {
      free(data);
      zx_error("out of memory");
    }
    memcpy(text, data, size);
    text[size] = 0;
    free(data);
  }
  Database *d = database(r);
  char *save = NULL;
  for (char *line = strtok_r(text, "\r\n", &save); line;
       line = strtok_r(NULL, "\r\n", &save)) {
    if (*line == '#') {
      continue;
    }
    ZxPadMapping m;
    if (!zx_pad_parse(&m, line)) {
      free(text);
      zx_error("Invalid controller mapping");
    }
    *lookup(d, &m, 1) = m;
  }
  free(text);
  return love_nothing(r);
}

LOVE_NATIVE(save_mappings) {
  Database *d = database(r);
  size_t capacity = d->count * 768 + 1;
  char *out = malloc(capacity);
  if (!out) {
    zx_error("out of memory");
  }
  size_t used = 0;
  for (size_t i = 0; i < d->count; i++) {
    size_t len = zx_pad_format(&d->maps[i], out + used, capacity - used);
    if (!len) {
      free(out);
      zx_error("Mapping too long");
    }
    used += len;
    out[used++] = '\n';
  }
  if (!love_is_nil(love_argument(args, n, 0))) {
    char *path = love_string(r, args, n, 0, NULL, "saveGamepadMappings");
    FILE *f = love_open_save(path, "wb");
    free(path);
    int ok = f && fwrite(out, 1, used, f) == used;
    if (f && fclose(f)) {
      ok = 0;
    }
    if (!ok) {
      free(out);
      zx_error("Cannot save mappings");
    }
  }
  ZxValue result = zx_byte_string(r, out, used);
  free(out);
  return result;
}

#include "joystick.h"
const LoveFunction love_gamepad_functions[] = {
    {"joystick", "getJoysticks", pads_list},
    {"joystick", "getJoystickCount", pads_count},
    {"joystick", "newVirtualJoystick", new_virtual},
    {"joystick", "setGamepadMapping", set_mapping},
    {"joystick", "getGamepadMappingString", get_mapping},
    {"joystick", "loadGamepadMappings", load_mappings},
    {"joystick", "saveGamepadMappings", save_mappings},
    {NULL, NULL, NULL}};
