/* Portable module bodies exercised by test-native-bridge.c. */
#include <zx.h>
#include "../lua/value.h"

static zx_value echo(zx_value value) {
  return value;
}

static zx_value results(zx_value context, zx_value arguments) {
  (void)context;
  zx_value fields[] = {lua_slot(arguments, 0), undefined(), zxv_number(7)};
  return lua_pack(zxv_array_from(fields, 3));
}

static zx_value missing(zx_value table, zx_value key) {
  (void)table;
  (void)key;
  return zxv_number(99);
}

static void zx_module_init(void) {
  zxv_export("semantics", zx_import("../lua/lua.c", "call"));
  zxv_export("base", zx_import("../lua/base.c", "globals"));
  zxv_export("echo", zxv_callback(echo));
  zxv_export("results", zxv_bind(results, undefined()));
  zxv_export("missing", zxv_callback(missing));
  /* Distant initial slots use ordinary sparse array storage. */
  zxv_export("sparse", lua_table_new(zxv_number(6000), zxv_number(6000)));
}
