/* Link with real ZX core and a compiled test-native-values.c image. */
#include "registry.c"
#include "../lua/records.h"
#include "../lua/dense.h"
#include <assert.h>

LOVE_NATIVE_VALUES(received_bytes) {
  assert(n == 1 && args[0].type == ZX_STRING);
  return zx_boolean(zx_byte_view(r, args[0]) != NULL);
}

static void check_byte_arguments(ZxRuntime *r) {
  ZxValue live[4] = {0};
  ZxRoots roots = {r->roots, live, 4};
  r->roots = &roots;
  live[0] = zx_native_closure(r, received_bytes, NULL, 0);
  live[1] = zx_native_closure(r, received_bytes, NULL, 0);
  live[2] = zx_byte_string(r, "\0\xc3\xa9", 3);
  live[3] = zx_byte_string(r, "\0\xff", 2);
  /* Ordinary foreign calls see decoded text, except for invalid UTF-8. */
  assert(!zx_truth(zlua_call(r, 0, live[0], live + 2, 1)));
  assert(zx_truth(zlua_call(r, 0, live[0], live + 3, 1)));
  zlua_entry(r, "lua", "accept_bytes", live, 1);
  zx_collect(r);
  assert(zx_truth(zlua_call(r, 0, live[0], live + 2, 1)));
  assert(zx_truth(zlua_call(r, 0, live[0], live + 3, 1)));
  /* A different closure backed by the same C routine still expects text. */
  assert(!zx_truth(zlua_call(r, 0, live[1], live + 2, 1)));
  r->roots = roots.parent;
}

static ZxValue fixture(ZxRuntime *r, const char *name) {
  char *id = zx_to_utf8(r, r->program.strings[r->program.modules[r->program.root].id]);
  ZxValue result = zx_export(r, id, name);
  free(id);
  return result;
}

int main(int argc, char **argv) {
  assert(argc == 2);
  FILE *file = fopen(argv[1], "rb");
  assert(file && !fseek(file, 0, SEEK_END));
  long size = ftell(file);
  assert(size > 0 && !fseek(file, 0, SEEK_SET));
  unsigned char *bytes = malloc((size_t)size);
  assert(bytes && fread(bytes, 1, (size_t)size, file) == (size_t)size);
  fclose(file);
  ZxRuntime runtime = {0}, other = {0};
  ZxRuntime *r = &runtime;
  char message[256];
  assert(zx_protected_load(r, bytes, (size_t)size, message, sizeof message));
  free(bytes);
  zx_initialize(r);
  check_byte_arguments(r);
  ZxValue live[10] = {0};
  ZxRoots roots = {r->roots, live, 10};
  r->roots = &roots;
  live[0] = zlua_table(r, 3, 2);
  assert(zlua_is_table(live[0]) && !zlua_is_pack(live[0]));
  for (unsigned i = 1; i <= 120; i++) {
    zlua_table_set(r, live[0], zx_number(i), zx_number(i * 2));
  }
  for (unsigned i = 0; i < 90; i++) {
    zlua_table_set(r, live[0], zx_number(i + 0.5), zx_number(i));
  }
  assert(zlua_table_length(live[0]) == 120);
  zlua_table_set(r, live[0], zx_number(120), zx_void());
  assert(zlua_table_length(live[0]) == 119);
  ZxValue key = zx_void(), item;
  unsigned count = 0;
  while (zlua_table_next(live[0], &key, &item)) {
    zlua_table_set(r, live[0], key, zx_void());
    count++;
  }
  assert(count == 209 && zlua_table_length(live[0]) == 0);
  live[1] = fixture(r, "sparse");
  zlua_table_set(r, live[1], zx_number(5999), zx_number(23));
  assert(zlua_table_get(live[1], zx_number(5999)).number == 23);
  live[2] = fixture(r, "echo");
  zlua_table_set(r, live[1], live[2], zx_number(45));
  assert(zlua_table_get(live[1], live[2]).number == 45);
  live[3] = zlua_table(r, 0, 0);
  zlua_table_set(r, live[1], live[3], zx_number(67));
  assert(zlua_table_get(live[1], live[3]).number == 67);
  key = zx_void();
  count = 0;
  while (zlua_table_next(live[1], &key, &item)) {
    count++;
  }
  assert(count == 3);
  live[4] = zlua_table(r, 0, 1);
  zlua_table_set(r, live[4], zx_utf8(r, "__index"), fixture(r, "missing"));
  zlua_table_set_meta(live[0], live[4]);
  assert(zlua_index(r, live[0], zx_utf8(r, "absent")).number == 99);
  live[5] = zlua_call(r, ZLUA_KEEP, fixture(r, "results"), &live[3], 1);
  assert(zlua_is_pack(live[5]) && live[5].heap->length == 3);
  assert(zlua_first(live[5]).heap == live[3].heap);
  assert(zlua_select(live[5], 1).type == ZX_VOID);
  assert(zlua_select(live[5], 2).number == 7);
  assert(zlua_call(r, 0, live[2], &live[3], 1).heap == live[3].heap);
  live[6] = zlua_pack(r, NULL, 0);
  assert(zlua_is_pack(live[6]) && zlua_first(live[6]).type == ZX_VOID);
  /* A plain array has no result-pack contract. */
  live[7] = zx_array(r, NULL, 0);
  assert(!zlua_is_pack(live[7]));
  double number;
  assert(zlua_tonumber(r, zx_utf8(r, " 0x10 "), &number) && number == 16);
  assert(!zlua_tonumber(r, zx_utf8(r, "not a number"), &number));
  live[8] = zlua_tostring(r, zx_number(17));
  assert(zlua_named(live[8], "17"));
  ZxValue parts[] = {zx_utf8(r, "x"), zx_number(17)};
  live[9] = zlua_concat(r, parts, 2);
  assert(zlua_named(live[9], "x17"));
  live[9] = zlua_table(r, 0, 0);
  zlua_table_set(r, live[9], zx_number(1), zx_number(123));
  love_set_registry(r, "retained", live[9]);
  live[9] = zx_void();
  zx_collect(r);
  assert(zlua_table_get(love_registry(r, "retained"), zx_number(1)).number == 123);
  assert(love_registry(&other, "retained").type == ZX_VOID);
  love_set_registry(&other, "retained", zx_number(88));
  assert(love_registry(&other, "retained").number == 88);
  live[0] = zlua_table(r, 2, 0);
  live[1] = zlua_table(r, 0, 2);
  live[2] = zx_byte_string(r, "a", 1);
  live[3] = zx_byte_string(r, "b", 1);
  zlua_table_set(r, live[1], live[2], zx_number(1));
  zlua_table_set(r, live[1], live[3], zx_number(2));
  zlua_table_set(r, live[0], zx_number(1), live[1]);
  zlua_table_set(r, live[0], zx_number(2), live[1]);
  ZxValue fields[] = {live[2], live[3], live[3], live[2]};
  assert(zlua_add_fields(live[0], fields, 4, 2));
  assert(zlua_table_get(live[1], live[2]).number == 55);
  assert(zlua_table_get(live[1], live[3]).number == 89);
  assert(zlua_add_fields(live[0], fields, 2, 3));
  assert(zlua_table_get(live[1], live[2]).number == 55 + 6 * 89);
  zlua_table_set(r, live[1], live[2], zx_number(0x1p53));
  zlua_table_set(r, live[1], live[3], zx_number(1));
  assert(zlua_add_fields(live[0], fields, 2, 3));
  assert(zlua_table_get(live[1], live[2]).number == 0x1p53);
  zlua_table_set(r, live[1], live[2], zx_number(55));
  zlua_table_set(r, live[1], live[3], zx_number(89));
  live[4] = zlua_table(r, 0, 0);
  zlua_table_set(r, live[0], zx_number(2), live[4]);
  assert(!zlua_add_fields(live[0], fields, 4, 2));
  assert(zlua_table_get(live[1], live[2]).number == 55);
  assert(zlua_table_get(live[1], live[3]).number == 89);
  zlua_table_set(r, live[0], zx_number(2), live[1]);
  zlua_table_set_meta(live[1], live[4]);
  assert(!zlua_add_fields(live[0], fields, 4, 2));
  zlua_table_set_meta(live[1], zx_void());
  zlua_table_set(r, live[1], live[2], zx_boolean(0));
  assert(!zlua_add_fields(live[0], fields, 4, 2));
  assert(zlua_table_get(live[1], live[3]).number == 89);
  live[0] = zlua_table(r, 0, 0);
  ZxSeries columns[] = {{1, 1, 0, ZX_SERIES_LINEAR, 0},
                        {1, 1, 0, ZX_SERIES_CONSTANT, 2}};
  assert(!zlua_fill_records(r, live[0], 11, live[1], columns, 2));
  assert(!zlua_table_length(live[0]));
  zlua_table_set(r, live[1], live[2], zx_number(1));
  zlua_table_set(r, live[1], live[3], zx_number(2));
  assert(zlua_fill_records(r, live[0], 11, live[1], columns, 2));
  zx_collect(r);
  assert(zlua_sum_fields(live[0], 11, zx_number(5), fields, 2).number == 93);
  assert(zlua_nil(zlua_sum_fields(live[0], 12, zx_number(5), fields, 2)));
  assert(!zlua_fill_records(r, live[0], 11, live[1], columns, 2));
  live[0] = zlua_table(r, 0, 0);
  ZxSeries sequence = {1, 1, 0, ZX_SERIES_MULTIPLY, 31};
  assert(zlua_fill_series(r, live[0], 127, sequence, 127, zx_void(), zx_void(),
                          zx_void()));
  assert(
      !zlua_fill_series(r, live[0], 1, sequence, 0, zx_void(), zx_void(), zx_void()));
  sequence = (ZxSeries){1, 1, 0, ZX_SERIES_SUBTRACT, 1};
  assert(!zlua_check_series(live[0], 127, sequence));
  assert(zlua_sort_dense(live[0]));
  assert(zlua_check_series(live[0], 127, sequence));
  assert(!zlua_check_series(live[0], 128, sequence));
  zlua_table_set(r, live[0], zx_number(127), zx_number(NAN));
  assert(!zlua_sort_dense(live[0]));
  live[0] = zlua_table(r, 0, 0);
  live[1] = zx_byte_string(r, "\xff\0", 2);
  live[2] = zx_utf8(r, "a");
  sequence = (ZxSeries){1, 1, 2, ZX_SERIES_LINEAR, 0};
  assert(zlua_fill_series(r, live[0], 4, sequence, 0, zx_number(1), live[1], live[2]));
  live[3] = zlua_concat_dense(r, live[0]);
  assert(live[3].heap->length == 6 &&
         !memcmp(zx_byte_view(r, live[3]), "\xff\0a\xff\0a", 6));
  /* An interrupted repeat and a partial final period both preserve bytes. */
  zlua_table_set(r, live[0], zx_number(4), live[1]);
  live[3] = zlua_concat_dense(r, live[0]);
  assert(live[3].heap->length == 7 &&
         !memcmp(zx_byte_view(r, live[3]), "\xff\0a\xff\0\xff\0", 7));
  zlua_table_set(r, live[0], zx_number(2), zx_number(3));
  assert(zlua_nil(zlua_concat_dense(r, live[0])));
  live[0] = zlua_table(r, 0, 0);
  zlua_table_set(r, live[0], zx_number(12345), zx_number(8));
  assert(
      !zlua_fill_series(r, live[0], 4, sequence, 0, zx_void(), zx_void(), zx_void()));
  assert(zlua_table_get(live[0], zx_number(12345)).number == 8);
  r->roots = roots.parent;
  zx_dispose(r);
  zx_dispose(&other);
  puts(
      "PASS Love Lua module tables, sparse spans, deleted-key iteration, packs, "
      "calls, indexing, coercion, record updates, dense tables and registry isolation");
  return 0;
}
