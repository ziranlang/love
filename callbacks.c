/* The game loop reads the same fields in every language. A typed caller
 * writes ordinary properties, so expose them on the actual module table.
 * Never keep a second copy of a callback or snapshot it when run starts. */
#include <zx.h>

static zx_value opened;

static zx_value read_callback(zx_value name, zx_value args) {
  (void)args;
  return zxv_call2(zx_import("ziran/lua/lua.c", "foreign_get"), opened, name);
}

static zx_value write_callback(zx_value name, zx_value args) {
  return zxv_call3(zx_import("ziran/lua/lua.c", "foreign_set"), opened, name,
                   zx_get(args, 0));
}

static zx_value open_callbacks(void) {
  zx_value globals = zxv_call0(zx_import("ziran/lua/base.c", "globals"));
  zx_value table = zxv_call2(zxv_native("love.open"), globals,
                             zx_import("ziran/lua/lua.c", "accept_bytes"));
  if (!zxv_same(table, opened)) {
    static const char *const names[] = {
        "load",      "update",       "draw",          "keypressed", "keyreleased",
        "textinput", "mousepressed", "mousereleased", "mousemoved", "wheelmoved",
        "resize",    "focus",        "mousefocus",    "quit"};
    for (unsigned i = 0; i < sizeof names / sizeof names[0]; i++) {
      zx_value name = zxv_string(names[i]);
      zx_value descriptor =
          zxv_record("get", zxv_bind(read_callback, name), "set",
                     zxv_bind(write_callback, name), "enumerable", zxv_boolean(1));
      if (!zxv_truth(zxv_define_property(table, name, descriptor))) {
        zxv_throw(zxv_string("Could not expose LÖVE callback"));
      }
    }
    opened = table;
  }
  return table;
}

static void zx_module_init(void) {
  zxv_type_source("export declare function open(): any;\n"
                  "export declare function run(): void;\n");
  zxv_export("open", zxv_callback(open_callbacks));
  zxv_export("run", zxv_native("love.run"));
}
