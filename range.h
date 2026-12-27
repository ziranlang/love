/* A method range is a single guarded call from the Lua frontend. Only a
 * registered provider can accept it. Look directly at the methods record so
 * testing a non-native receiver cannot invoke a getter or a metamethod. */
#include "zx/heap.h"
#include "zx/series.h"
#include "../lua/records.h"
#include "../lua/dense.h"

static const ZxNativeEntry *range_native(ZxRuntime *r, ZxValue fn) {
  if (fn.type != ZX_FUNCTION || fn.heap->builtin != ZX_HEAP_NATIVE || fn.heap->length ||
      fn.heap->function >= r->native_count) {
    return NULL;
  }
  return &r->natives[fn.heap->function];
}

static const ZxNativeEntry *range_method(ZxRuntime *r, ZxValue receiver, ZxValue key) {
  if (receiver.type != ZX_USERDATA || receiver.heap->builtin || key.type != ZX_STRING) {
    return NULL;
  }
  ZxValue methods = receiver.heap->items[0];
  if (methods.type != ZX_OBJECT) {
    return NULL;
  }
  for (size_t i = 0; i < methods.heap->length; i++) {
    if (zx_same_value(methods.heap->keys[i], key)) {
      return range_native(r, methods.heap->items[i]);
    }
  }
  return NULL;
}

static int range_uint(ZxValue value) {
  return value.type == ZX_NUMBER && value.number >= 0 && value.number <= UINT32_MAX &&
         (uint32_t)value.number == value.number;
}

/* Each parameter describes op((i + offset) % modulus, operand). A zero
 * modulus leaves the input alone. Prove all integer intermediates fit before
 * passing the span to a provider, including on 32-bit targets. */
static int range_series(ZxSeries *out, const ZxValue *v, uint32_t start, uint32_t end) {
  if (!range_uint(v[0]) || v[0].number < ZX_SERIES_CONSTANT ||
      v[0].number > ZX_SERIES_SCALED_QUOTIENT || v[1].type != ZX_NUMBER ||
      v[1].number < -(double)start || v[1].number > UINT32_MAX - end ||
      v[1].number != trunc(v[1].number) || !range_uint(v[2]) ||
      v[3].type != ZX_NUMBER || !isfinite(v[3].number) ||
      (v[0].number >= ZX_SERIES_QUOTIENT && !v[2].number) ||
      (v[0].number == ZX_SERIES_DIVIDE && v[3].number == 0)) {
    return 0;
  }
  *out = (ZxSeries){(uint32_t)(start + v[1].number), 1, (uint32_t)v[2].number,
                    (unsigned)v[0].number, v[3].number};
  return isfinite(zx_series_at(*out, 0)) && isfinite(zx_series_at(*out, end - start));
}

/* receiver, method, optional reader, reader arity, start, last, seed,
 * result width, then four numbers per argument. Return void on a miss.
 * Writes are always submitted as one transaction. Pure reads may be split
 * because no result is visible until the entire reduction succeeds. */
LOVE_NATIVE_VALUES(love_method_range) {
  enum { BLOCK = 256 };

  if (n < 12 || n > 40 || (n - 8) % 4 || !range_uint(args[3]) ||
      args[3].number > (n - 8) / 4 || !range_uint(args[4]) || !range_uint(args[5]) ||
      args[5].number < args[4].number ||
      args[5].number - args[4].number >= UINT32_MAX || args[6].type != ZX_NUMBER ||
      !range_uint(args[7]) || args[7].number > 2) {
    return zx_void();
  }
  const ZxNativeEntry *method = range_method(r, args[0], args[1]);
  if (!method) {
    return zx_void();
  }
  uint32_t first = args[4].number, last = args[5].number, count = last - first + 1;
  double results[BLOCK][2];
  ZxNumberBatch batch = {.runtime = r,
                         .receiver = args[0],
                         .argc = (n - 8) / 4,
                         .width = args[7].number,
                         .results = results};
  if (args[2].type == ZX_VOID && !batch.width && args[8].type == ZX_NUMBER &&
      args[8].number == ZX_SERIES_CONSTANT && args[11].type == ZX_USERDATA) {
    /* A source object followed by numeric coordinates. The image provider
     * checks both object types and the exact paste method before writing. */
    batch.argc--;
    batch.count = count;
    for (unsigned j = 0; j < batch.argc; j++) {
      if (!range_series(batch.args + j, args + 12 + 4 * j, first, last)) {
        return zx_void();
      }
    }
    return love_paste_images(method->function, args[11], &batch) ? args[6] : zx_void();
  }
  if (!method->batch) {
    return zx_void();
  }
  if (args[2].type != ZX_VOID) {
    const ZxNativeEntry *reader = range_method(r, args[0], args[2]);
    if (!reader || !method->writes || !batch.width || count > BLOCK) {
      return zx_void();
    }
    batch.reader = reader->function;
    batch.reader_argc = args[3].number;
  } else if (method->writes != (batch.width == 0)) {
    return zx_void();
  }
  for (unsigned i = 0; i < batch.argc; i++) {
    if (!range_series(&batch.args[i], args + 8 + i * 4, first, last)) {
      return zx_void();
    }
  }
  double sum = args[6].number;
  while (batch.offset < count) {
    batch.count = count - batch.offset;
    if (!method->writes && batch.count > BLOCK) {
      batch.count = BLOCK;
    }
    if (!method->batch(&batch)) {
      return zx_void();
    }
    for (unsigned i = 0; batch.width && i < batch.count; i++) {
      sum += results[i][0];
      if (batch.width == 2) {
        sum += results[i][1];
      }
    }
    batch.offset += batch.count;
  }
  return zx_number(sum);
}

LOVE_NATIVE_VALUES(love_channel_map) {
  if (n != 14) {
    return zx_boolean(0);
  }
  const ZxNativeEntry *method = range_method(r, args[0], args[1]);
  return zx_boolean(method && love_map_channels(method->function, args[0], args + 2));
}

/* A numeric tolerance check can only consume pure reads. Failures return
 * control to the full loop so the first mismatch observes its exact index. */
static int check_pairs(ZxRuntime *r, const ZxValue *args) {
  if (!range_uint(args[2]) || !range_uint(args[3]) || args[2].number < 1 ||
      args[3].number < args[2].number || args[4].type != ZX_NUMBER ||
      args[5].type != ZX_NUMBER) {
    return 0;
  }
  uint32_t first = args[2].number, last = args[3].number;
  ZxHeap *dense = zlua_dense_items(args[0]);
  ZxSeries x, y;
  if (!dense || last > dense->length || !range_series(&x, args + 6, first, last) ||
      !range_series(&y, args + 10, first, last)) {
    return 0;
  }
  double result[1][2];
  ZxNumberBatch batch = {.runtime = r, .width = 2, .count = 1, .results = result};
  const ZxNativeEntry *method = NULL;
  ZxHeap *methods = NULL;
  for (uint32_t i = first; i <= last; i++) {
    ZxValue value = dense->items[i - 1];
    if (value.type != ZX_USERDATA || value.heap->builtin ||
        value.heap->items[0].type != ZX_OBJECT) {
      return 0;
    }
    /* The method table cannot change during a sequence of pure reads. */
    if (methods != value.heap->items[0].heap) {
      method = range_method(r, value, args[1]);
      if (!method || method->writes || !method->batch) {
        return 0;
      }
      methods = value.heap->items[0].heap;
    }
    batch.receiver = value;
    if (!method->batch(&batch) ||
        fabs(result[0][0] - zx_series_at(x, i - first)) > args[4].number ||
        fabs(result[0][1] - zx_series_at(y, i - first)) > args[5].number) {
      return 0;
    }
  }
  return 1;
}

LOVE_NATIVE_VALUES(love_check_range) {
  if (n == 14) {
    return zx_boolean(check_pairs(r, args));
  }
  if (n < 13 || n > 41 || (n - 9) % 4 || !range_uint(args[2]) || !range_uint(args[3]) ||
      args[3].number < args[2].number ||
      args[3].number - args[2].number >= UINT32_MAX || args[4].type != ZX_NUMBER) {
    return zx_boolean(0);
  }
  const ZxNativeEntry *method = range_method(r, args[0], args[1]);
  if (!method || !method->batch || method->writes) {
    return zx_boolean(0);
  }
  uint32_t first = args[2].number, last = args[3].number, count = last - first + 1;
  ZxSeries expected;
  if (!range_series(&expected, args + 5, first, last)) {
    return zx_boolean(0);
  }

  enum { BLOCK = 256 };

  double results[BLOCK][2];
  ZxNumberBatch batch = {.runtime = r,
                         .receiver = args[0],
                         .argc = (n - 9) / 4,
                         .width = 1,
                         .results = results};
  for (unsigned i = 0; i < batch.argc; i++) {
    if (!range_series(&batch.args[i], args + 9 + i * 4, first, last)) {
      return zx_boolean(0);
    }
  }
  double reference[BLOCK];
  unsigned period = zx_series_period(expected);
  batch.count = count;
  if (period && love_repeating_samples(method->function, &batch, period)) {
    count = period;
  }
  unsigned span = period && period <= BLOCK && BLOCK % period == 0 ? period : 0;
  for (unsigned i = 0; i < span && i < count; i++) {
    reference[i] = zx_series_at(expected, i);
  }
  while (batch.offset < count) {
    batch.count = count - batch.offset < BLOCK ? count - batch.offset : BLOCK;
    if (!method->batch(&batch)) {
      return zx_boolean(0);
    }
    for (unsigned i = 0, j = 0; i < batch.count; i++) {
      double value = span ? reference[j] : zx_series_at(expected, batch.offset + i);
      if (fabs(results[i][0] - value) > args[4].number) {
        return zx_boolean(0);
      }
      if (++j == span) {
        j = 0;
      }
    }
    batch.offset += batch.count;
  }
  return zx_boolean(1);
}

/* A discarded call through a table. Read only present fields so
 * redirected lookups never run during validation. A writer must accept the
 * entire span before drawing, appending sprites or enqueuing events. */
LOVE_NATIVE_VALUES(love_call_range) {
  if (n < 11 || n > 39 || (n - 7) % 4 || !range_uint(args[5]) || !range_uint(args[6]) ||
      args[6].number < args[5].number ||
      args[6].number - args[5].number >= UINT32_MAX) {
    return zx_boolean(0);
  }
  ZxValue owner = args[0];
  for (unsigned i = 1; i < 3; i++) {
    if (!zlua_nil(args[i])) {
      owner = zlua_table_get(owner, args[i]);
    }
  }
  const ZxNativeEntry *entry = range_native(r, zlua_table_get(owner, args[3]));
  if (!entry || !entry->writes || !entry->batch) {
    return zx_boolean(0);
  }
  uint32_t start = args[5].number, end = args[6].number;
  ZxNumberBatch batch = {
      .runtime = r, .receiver = args[4], .argc = (n - 7) / 4, .count = end - start + 1};
  if (batch.argc == 2 && args[7].type == ZX_NUMBER &&
      args[7].number == ZX_SERIES_INVALID) {
    ZxHeap *dense = zlua_dense_items(args[8]);
    if (!dense || !start || end > dense->length || args[9].type != ZX_NUMBER ||
        !isfinite(args[9].number) ||
        !range_series(batch.args + 1, args + 11, start, end)) {
      return zx_boolean(0);
    }
    return zx_boolean(love_draw_positions(entry->function, &batch,
                                          dense->items + (start - 1), args[9].number));
  }
  for (unsigned i = 0; i < batch.argc; i++) {
    if (!range_series(batch.args + i, args + 7 + 4 * i, start, end)) {
      return zx_boolean(0);
    }
  }
  return zx_boolean(entry->batch(&batch));
}

/* Two pure calls exchange a nonescaping string. Each format is interpreted
 * independently by its registered codec. Check actual decoded numbers, including
 * narrowing and the returned position, before committing the loop's success. */
LOVE_NATIVE_VALUES(love_check_rows) {
  if (n < 17 || (n - 9) % 4 || !range_uint(args[3]) || !range_uint(args[4]) ||
      args[4].number < args[3].number ||
      args[4].number - args[3].number >= UINT32_MAX || !range_uint(args[8]) ||
      args[8].number < 1 || args[8].number > 8) {
    return zx_boolean(0);
  }
  unsigned inputs = args[8].number;
  if ((n - 9) / 4 <= inputs || (n - 9) / 4 > inputs + ZX_ROW_FIELDS) {
    return zx_boolean(0);
  }
  const ZxNativeEntry *write = range_native(r, zlua_table_get(args[0], args[1]));
  const ZxNativeEntry *read = range_native(r, zlua_table_get(args[0], args[2]));
  if (!write || !read || !write->rows || !read->rows) {
    return zx_boolean(0);
  }
  for (unsigned i = 5; i <= 7; i++) {
    if (!zx_byte_view(r, args[i])) {
      return zx_boolean(0);
    }
  }
  uint32_t start = args[3].number, end = args[4].number, count = end - start + 1;
  unsigned expected = (n - 9) / 4 - inputs;
  ZxSeries values[8 + ZX_ROW_FIELDS];
  for (unsigned i = 0; i < inputs + expected; i++) {
    if (!range_series(values + i, args + 9 + 4 * i, start, end)) {
      return zx_boolean(0);
    }
  }
  ZxRows block = {0};
  for (unsigned i = 0; i < inputs; i++) {
    block.args[2 + i].series = values[i];
  }
  while (block.offset < count) {
    block.count =
        count - block.offset < ZX_ROW_COUNT ? count - block.offset : ZX_ROW_COUNT;
    block.argc = inputs + 2;
    block.args[0].constant = args[5];
    block.args[1] = (ZxRowInput){.constant = args[6]};
    block.size = block.width = 0;
    if (!write->rows(&block)) {
      return zx_boolean(0);
    }
    block.argc = 2;
    block.args[0].constant = args[7];
    block.args[1] = (ZxRowInput){.previous = 1};
    if (!read->rows(&block) || block.width < expected) {
      return zx_boolean(0);
    }
    for (unsigned i = 0; i < block.count; i++) {
      for (unsigned j = 0; j < expected; j++) {
        if (block.numbers[i][j] != zx_series_at(values[inputs + j], block.offset + i)) {
          return zx_boolean(0);
        }
      }
    }
    block.offset += block.count;
  }
  return zx_boolean(1);
}

LOVE_NATIVE_VALUES(love_record_range) {
  /* New forms carry an operation, table, bounds and either a constructor
   * with its input series or an accumulator followed by the field names. */
  if (n >= 6 && args[0].type == ZX_STRING && zlua_is_table(args[1])) {
    if (!range_uint(args[2]) || args[2].number != 1 || !range_uint(args[3])) {
      return zx_void();
    }
    uint32_t count = args[3].number;
    if (zlua_named(args[0], "sum")) {
      return zlua_sum_fields(args[1], count, args[4], args + 5, n - 5);
    }
    if (!zlua_named(args[0], "fill") || !count || n > 37 || (n - 5) % 4) {
      return zx_void();
    }
    ZxSeries columns[8];
    for (unsigned j = 0; j < (n - 5) / 4; j++) {
      if (!range_series(columns + j, args + 5 + 4 * j, 1, count)) {
        return zx_void();
      }
    }
    return zx_boolean(
        zlua_fill_records(r, args[1], count, args[4], columns, (n - 5) / 4));
  }
  if (n < 5 || !range_uint(args[1]) || !range_uint(args[2]) ||
      args[2].number < args[1].number ||
      args[2].number - args[1].number >= UINT32_MAX) {
    return zx_boolean(0);
  }
  uint32_t passes = (uint32_t)(args[2].number - args[1].number) + 1;
  return zx_boolean(zlua_add_fields(args[0], args + 3, n - 3, passes));
}

/* A full-table operation is requested only after the frontend has verified
 * the actual callee against the function exported by the table library. */
LOVE_NATIVE_VALUES(love_dense_table) {
  if (n != 2) {
    return zx_void();
  }
  if (zlua_named(args[0], "concat")) {
    return zlua_concat_dense(r, args[1]);
  }
  return zlua_named(args[0], "sort") && zlua_sort_dense(args[1]) ? zx_boolean(1)
                                                                 : zx_void();
}

/* table, first, last, four series fields, then (for writes only) an
 * optional outer modulus and an optional literal selection. */
LOVE_NATIVE_VALUES(love_array_range) {
  ZxSeries series;
  if ((n != 7 && n != 11) || !range_uint(args[1]) || args[1].number != 1 ||
      !range_uint(args[2]) || !args[2].number || args[2].number > 1000000 ||
      !range_series(&series, args + 3, 1, (uint32_t)args[2].number)) {
    return zx_boolean(0);
  }
  uint32_t count = (uint32_t)args[2].number;
  if (n == 7) {
    return zx_boolean(zlua_check_series(args[0], count, series));
  }
  return zx_boolean(range_uint(args[7]) &&
                    zlua_fill_series(r, args[0], count, series,
                                     (uint32_t)args[7].number, args[8], args[9],
                                     args[10]));
}

/* Consume only the matching prefix of a registered stateless iterator.
 * Leave the first differing row for Lua, including its possible break,
 * return, callback or error. Each provider owns its contiguous span. */
LOVE_NATIVE_VALUES(love_count_rows) {
  if (n < 2 || (n - 2) % 4 || (n - 2) / 4 > ZX_ROW_FIELDS || !range_uint(args[1])) {
    return zx_void();
  }
  const ZxNativeEntry *entry = range_native(r, args[0]);
  if (!entry || !entry->iterator) {
    return zx_void();
  }
  ZxIteratorSpan next = entry->iterator;
  const ZxValue *rows;
  size_t width = (n - 2) / 4, length = next(r, &rows, 0);
  uint32_t at = (uint32_t)args[1].number, remaining = 1048576;
  while (length && length <= remaining && length <= UINT32_MAX - at) {
    ZxSeries columns[ZX_ROW_FIELDS] = {0};
    for (size_t k = 0; k < width; k++) {
      const ZxValue *v = args + 2 + k * 4;
      if (v[0].type == ZX_NUMBER && v[0].number == ZX_SERIES_INVALID &&
          v[3].type == ZX_STRING) {
        continue;
      }
      if (!range_series(columns + k, v, at, at + (uint32_t)length - 1)) {
        return zx_number(at);
      }
    }
    size_t used = 0;
    for (; used < length; used++) {
      ZxValue row = rows[used];
      if (!zlua_is_pack(row) || !row.heap->length || row.heap->length < width ||
          zlua_nil(row.heap->items[0])) {
        break;
      }
      size_t k = 0;
      for (; k < width; k++) {
        ZxValue want = columns[k].operation == ZX_SERIES_INVALID
                           ? args[5 + k * 4]
                           : zx_number(zx_series_at(columns[k], (uint32_t)used));
        if (!zx_same_value(row.heap->items[k], want)) {
          break;
        }
      }
      if (k != width) {
        break;
      }
    }
    if (!used) {
      break;
    }
    remaining -= (uint32_t)used;
    at += (uint32_t)used;
    size_t more = next(r, &rows, used);
    if (used < length) {
      break;
    }
    length = more;
  }
  return zx_number(at);
}
