#include "love.h"

LOVE_NATIVE_VALUES(registry_state) {
  return self.heap->items[0];
}

/* The native registry traces captures for this runtime and disposes them
 * with it. Guests get independent state on first use, with no process-global
 * runtime map or source-language fields in ZxRuntime. */
static const ZxValue *kept_values(ZxRuntime *r) {
  /* Keep only an index hint. Verify it in this runtime on every access, so
   * switching guests or growing the native array cannot retain a pointer. */
  static _Thread_local size_t hint;
  if (hint < r->native_count && r->natives[hint].function == registry_state) {
    return r->natives[hint].value.heap->items;
  }
  for (size_t i = 0; i < r->native_count; i++) {
    if (r->natives[i].function == registry_state) {
      hint = i;
      return r->natives[i].value.heap->items;
    }
  }
  ZxValue values[] = {zx_object(r, NULL, NULL, 0), zx_void()};
  ZxRoots roots = {r->roots, values, 2};
  r->roots = &roots;
  values[1] = zlua_pack(r, NULL, 0);
  zx_register_native_with_captures(r, "love._state", registry_state, values, 2);
  hint = r->native_count - 1;
  r->roots = roots.parent;
  return r->natives[hint].value.heap->items;
}

static ZxValue registry(ZxRuntime *r) {
  return kept_values(r)[0];
}

/* Most drawing calls return no values. Nobody changes a result pack, so one serves
   them all. */
ZxValue love_nothing(ZxRuntime *r) {
  return kept_values(r)[1];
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
