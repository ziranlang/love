#include "love.h"

LOVE_NATIVE(registry_state) {
  return self.heap->items[0];
}

/* The native registry traces captures for this runtime and disposes them
 * with it. Guests get independent state on first use, with no process-global
 * runtime map or source-language fields in ZxRuntime. */
static ZxValue registry(ZxRuntime *r) {
  for (size_t i = 0; i < r->native_count; i++) {
    if (r->natives[i].function == registry_state) {
      return r->natives[i].value.heap->items[0];
    }
  }
  ZxValue state = zx_object(r, NULL, NULL, 0);
  ZxRoots roots = {r->roots, &state, 1};
  r->roots = &roots;
  zx_register_native_with_captures(r, "love._state", registry_state, &state, 1);
  r->roots = roots.parent;
  return state;
}

ZxValue love_registry(ZxRuntime *r, const char *key) {
  ZxValue state = registry(r);
  return zx_get(r, state, zx_utf8(r, key));
}

void love_set_registry(ZxRuntime *r, const char *key, ZxValue value) {
  ZxRoots roots = {r->roots, &value, 1};
  r->roots = &roots;
  ZxValue state = registry(r);
  zx_set(r, state, zx_utf8(r, key), value);
  r->roots = roots.parent;
}
