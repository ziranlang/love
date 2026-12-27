#include "file.h"
#include "zx/series.h"
#include "compressed.h"
#include "../bytes/binary.h"
#include "../zip/codecs.h"
#include "../crypto/ziran_crypto.h"
#include <limits.h>

typedef struct {
  uint8_t *bytes;
  size_t size;
  int format;
  ZxValue owner;
} Data;

static void finalize(void *p) {
  Data *d = p;
  if (love_is_nil(d->owner)) {
    free(d->bytes);
  }
  free(d);
}

static void trace(void *p, void (*mark)(ZxValue)) {
  mark(((Data *)p)->owner);
}

static const ZxClass bytes_class = {"ByteData", finalize, trace},
                     view_class = {"DataView", finalize, trace},
                     compressed_class = {"CompressedData", finalize, trace},
                     pointer_class = {.name = "lightuserdata"};
static const LoveFunction methods[], compressed_methods[];
static const char *const formats[] = {"deflate", "zlib", "gzip", "lz4", NULL};

static int option(ZxRuntime *r, const ZxValue *args, size_t n, size_t index,
                  const char *const *names) {
  /* The declared names are ASCII. Compare Lua strings in place before
   * running the general coercion and invalid-option diagnostics. */
  if (index < n && args[index].type == ZX_STRING) {
    for (int i = 0; names[i]; i++) {
      if (zlua_named(args[index], names[i])) {
        return i;
      }
    }
  }
  char *name = love_string(r, args, n, index, NULL, "data");
  int i = 0;
  while (names[i] && strcmp(names[i], name)) {
    i++;
  }
  free(name);
  if (!names[i]) {
    zx_error("Invalid data option");
  }
  return i;
}

static int container(ZxRuntime *r, const ZxValue *args, size_t n) {
  return option(r, args, n, 0, (const char *[]){"string", "data", NULL});
}

static size_t count_arg(ZxRuntime *r, const ZxValue *args, size_t n, size_t index,
                        size_t def) {
  double x = love_optional(r, args, n, index, (double)def, "data");
  if (!(x >= 0 && x <= INT_MAX && x == floor(x))) {
    zx_error("Invalid byte count");
  }
  return (size_t)x;
}

static Data *buffer(ZxValue value) {
  Data *data = zx_userdata_data(value, &bytes_class);
  if (!data) {
    data = zx_userdata_data(value, &view_class);
  }
  return data ? data : zx_userdata_data(value, &compressed_class);
}

const unsigned char *love_data_bytes(ZxValue value, size_t *size) {
  Data *data = buffer(value);
  if (data) {
    *size = data->size;
    return data->bytes;
  }
  LoveImageData *image = zx_userdata_data(value, &love_image_data_class);
  if (image) {
    *size = (size_t)image->width * image->height * 4;
    return image->pixels;
  }
  LoveCompressedImage *compressed =
      zx_userdata_data(value, &love_compressed_image_class);
  if (compressed) {
    *size = compressed->size;
    return compressed->bytes;
  }
  const uint8_t *bytes = love_file_data_bytes(value, size);
  if (!bytes) {
    bytes = love_sound_bytes(value, size);
  }
  if (!bytes) {
    bytes = love_glyph_bytes(value, size);
  }
  return bytes;
}

static const uint8_t *input(ZxRuntime *r, const ZxValue *args, size_t n, size_t index,
                            size_t *size, uint8_t **own) {
  *own = NULL;
  ZxValue value = love_argument(args, n, index);
  const char *bytes = zx_byte_view(r, value);
  if (bytes) {
    *size = value.heap->length;
    return (const uint8_t *)bytes;
  }
  const uint8_t *p = love_data_bytes(value, size);
  if (!p) {
    p = *own = (uint8_t *)love_string(r, args, n, index, size, "data");
  }
  return p;
}

static ZxValue data_result(ZxRuntime *r, int object, uint8_t *bytes, size_t length,
                           int format, ZxValue owner) {
  if (!bytes) {
    zx_error("Invalid data or allocation failed");
  }
  if (!object) {
    ZxValue result = zx_byte_string(r, (const char *)bytes, length);
    free(bytes);
    return result;
  }
  Data *d = malloc(sizeof *d);
  if (!d) {
    if (love_is_nil(owner)) {
      free(bytes);
    }
    zx_error("Out of memory");
  }
  *d = (Data){bytes, length, format, owner};
  const ZxClass *cls = format >= 0          ? &compressed_class
                       : love_is_nil(owner) ? &bytes_class
                                            : &view_class;
  return love_object(r, cls, d, cls->name, format >= 0 ? compressed_methods : methods);
}

static uint8_t *copy_range(const uint8_t *p, size_t length) {
  uint8_t *out = malloc(length ? length : 1);
  if (out && length) {
    memcpy(out, p, length);
  }
  return out;
}

LOVE_NATIVE(new_bytes) {
  if (n && args[0].type == ZX_NUMBER) {
    size_t size = count_arg(r, args, n, 0, 0);
    if (!size) {
      zx_error("Expected a positive size");
    }
    return data_result(r, 1, calloc(size, 1), size, -1, zx_void());
  }
  size_t start = count_arg(r, args, n, 1, 0), length = count_arg(r, args, n, 2, 0),
         size;
  uint8_t *own;
  const uint8_t *p = input(r, args, n, 0, &size, &own);
  if (start > size || length > size - start) {
    free(own);
    zx_error("Byte range out of bounds");
  }
  if (!length) {
    length = size - start;
  }
  uint8_t *out = own && !start && length == size ? own : copy_range(p + start, length);
  if (out != own) {
    free(own);
  }
  return data_result(r, 1, out, length, -1, zx_void());
}

/* Views and raw pointers outlive this call, unlike transient byte reads. */
static const uint8_t *stable_bytes(ZxValue value, size_t *size) {
  LoveImageData *image = zx_userdata_data(value, &love_image_data_class);
  if (image) {
    love_image_pin(image);
  }
  return love_data_bytes(value, size);
}

LOVE_NATIVE(new_view) {
  size_t size;
  const uint8_t *p = stable_bytes(love_argument(args, n, 0), &size);
  size_t start = count_arg(r, args, n, 1, 0), length = count_arg(r, args, n, 2, 0);
  if (!p || !length || start > size || length > size - start) {
    zx_error("Invalid data view range");
  }
  return data_result(r, 1, (uint8_t *)p + start, length, -1, args[0]);
}

static Data *check_data(const ZxValue *args, size_t n) {
  Data *d = buffer(love_argument(args, n, 0));
  if (!d) {
    zx_error("Expected Data");
  }
  return d;
}

LOVE_NATIVE(data_size) {
  return zx_number(check_data(args, n)->size);
}

LOVE_NATIVE(data_string) {
  Data *d = check_data(args, n);
  return zx_byte_string(r, (char *)d->bytes, d->size);
}

LOVE_NATIVE(data_clone) {
  Data *d = check_data(args, n);
  return data_result(r, 1,
                     love_is_nil(d->owner) ? copy_range(d->bytes, d->size) : d->bytes,
                     d->size, d->format, d->owner);
}

LOVE_NATIVE(data_type) {
  check_data(args, n);
  return love_text(r, zx_type_name(args[0]));
}

LOVE_NATIVE(type_of) {
  check_data(args, n);
  char *name = love_string(r, args, n, 1, NULL, "typeOf");
  int ok = !strcmp(name, "Data") || !strcmp(name, "Object") ||
           !strcmp(name, zx_type_name(args[0]));
  free(name);
  return zx_boolean(ok);
}

LOVE_NATIVE(get_format) {
  Data *d = love_check(args, n, 0, &compressed_class, "getFormat");
  return love_text(r, formats[d->format]);
}

LOVE_NATIVE(pointer) {
  size_t size;
  const uint8_t *p = stable_bytes(love_argument(args, n, 0), &size);
  if (!p) {
    zx_error("Expected Data");
  }
  return zx_userdata(r, &pointer_class, (void *)p, zx_void());
}

LOVE_NATIVE(ffi_pointer) { /* ZX does not expose LuaJIT's FFI. */
  return zx_void();
}

void love_add_data_methods(ZxRuntime *r, ZxValue table, const ZxClass *cls) {
  if (strstr(cls->name, "Data")) {
    zx_set(r, table, zx_utf8(r, "getPointer"), zx_native_closure(r, pointer, NULL, 0));
    zx_set(r, table, zx_utf8(r, "getFFIPointer"),
           zx_native_closure(r, ffi_pointer, NULL, 0));
  }
}

#define BASE_METHODS                                                                   \
  {NULL, "getSize", data_size}, {NULL, "getString", data_string},                      \
      {NULL, "clone", data_clone}, {NULL, "type", data_type}, {                        \
    NULL, "typeOf", type_of                                                            \
  }
static const LoveFunction methods[] = {BASE_METHODS, {0}};
static const LoveFunction compressed_methods[] = {
    BASE_METHODS, {NULL, "getFormat", get_format}, {0}};

LOVE_NATIVE(hash) {
  int explicit_container = n >= 3;
  int object = explicit_container && container(r, args, n);
  int alg = option(
      r, args, n, explicit_container,
      (const char *[]){"sha1", "sha256", "sha512", "sha224", "sha384", "md5", NULL});
  size_t size;
  uint8_t *own;
  const uint8_t *p = input(r, args, n, explicit_container + 1, &size, &own);
  size_t len = zx_crypto_digest_size(alg);
  uint8_t digest[64];
  zx_crypto_digest(alg, &(ZxCryptoBytes){p, size}, 1, digest);
  free(own);
  if (!object) {
    return zx_byte_string(r, (const char *)digest, len);
  }
  return data_result(r, 1, copy_range(digest, len), len, -1, zx_void());
}

static ZxValue convert(ZxRuntime *r, const ZxValue *args, size_t n, int decode) {
  int object = container(r, args, n),
      hex = option(r, args, n, 1, (const char *[]){"base64", "hex", NULL});
  size_t line = count_arg(r, args, n, 3, 0), size, len = 0;
  uint8_t *own;
  const uint8_t *p = input(r, args, n, 2, &size, &own);
  uint8_t *out =
      decode ? zb_decode(p, size, hex, &len) : zb_encode(p, size, hex, line, &len);
  free(own);
  return data_result(r, object, out, len, -1, zx_void());
}

LOVE_NATIVE(encode) {
  return convert(r, args, n, 0);
}

LOVE_NATIVE(decode) {
  return convert(r, args, n, 1);
}

LOVE_NATIVE(compress_data) {
  int object = container(r, args, n), format = option(r, args, n, 1, formats);
  double level = love_optional(r, args, n, 3, -1, "compress");
  if (!(level >= -1 && level <= 9)) {
    zx_error("Invalid compression level");
  }
  size_t size, len = 0;
  uint8_t *own;
  const uint8_t *p = input(r, args, n, 2, &size, &own);
  uint8_t *out = zc_compress(format, p, size, (int)level, &len);
  free(own);
  return data_result(r, object, out, len, format, zx_void());
}

LOVE_NATIVE(decompress_data) {
  int object = container(r, args, n);
  Data *d = zx_userdata_data(love_argument(args, n, 1), &compressed_class);
  int format = d ? d->format : option(r, args, n, 1, formats);
  size_t size, len = 0;
  uint8_t *own;
  const uint8_t *p = input(r, args, n, d ? 1 : 2, &size, &own);
  uint8_t *out = zc_decompress(format, p, size, INT_MAX, &len);
  free(own);
  return data_result(r, object, out, len, -1, zx_void());
}

static int is_signed(char c) {
  return c == 'b' || c == 'h' || c == 'l' || c == 'i' || c == 'j';
}

static int number_bits(double number, ZbField f, uint64_t *bits) {
  uint64_t word = 0;
  if (f.code == 'f') {
    float value = number;
    uint32_t narrow;
    memcpy(&narrow, &value, 4);
    *bits = narrow;
    return 1;
  }
  if (f.code == 'd' || f.code == 'n') {
    memcpy(&word, &number, 8);
    *bits = word;
    return 1;
  }
  int sign = is_signed(f.code);
  double limit = ldexp(1.0, (f.size < 8 ? f.size : 8) * 8 - sign);
  if (!(number >= (sign ? -limit : 0) && number < limit && number == floor(number))) {
    return 0;
  }
  *bits = number < 0 ? (uint64_t)(int64_t)number : (uint64_t)number;
  return 1;
}

static double bits_number(uint64_t word, ZbField f) {
  if (f.code == 'f') {
    uint32_t narrow = (uint32_t)word;
    float value;
    memcpy(&value, &narrow, 4);
    return value;
  }
  if (f.code == 'd' || f.code == 'n') {
    double value;
    memcpy(&value, &word, 8);
    return value;
  }
  if (is_signed(f.code)) {
    if (f.size < 8) {
      uint64_t sign = UINT64_C(1) << (f.size * 8 - 1);
      word = (word ^ sign) - sign;
    }
    return (double)(int64_t)word;
  }
  return (double)word;
}

/* A sizing pass validates all arguments before mutating an existing ByteData. */
static size_t layout(ZxRuntime *r, const char *spec, const ZxValue *args, size_t n,
                     size_t start, uint8_t *output, int size_only) {
  ZbFormat fmt = {spec, 1, zb_native_big()};
  ZbField f;
  size_t offset = 0;
  int more;
  while ((more = zb_next(&fmt, offset, &f)) > 0) {
    size_t extra = 0;
    char c = f.code;
    size_t len = 0;
    uint8_t *string = NULL;
    uint64_t word = 0;
    int negative = 0;
    if (size_only) {
      if (c == 'z' || c == 's') {
        zx_error("Variable length format");
      }
    } else if (c == 'c' || c == 's' || c == 'z') {
      string = (uint8_t *)love_string(r, args, n, start++, &len, "pack");
      if ((c == 'c' && len > f.size) || (c == 'z' && memchr(string, 0, len)) ||
          (c == 's' && f.size < sizeof(size_t) && len >= ((size_t)1 << (8 * f.size)))) {
        free(string);
        zx_error("Invalid packed string");
      }
      extra = c == 'c' ? 0 : len + (c == 'z');
      word = len;
    } else if (c != 'X' && c != 'x') {
      double x = love_number(r, args, n, start++, "pack");
      if (!number_bits(x, f, &word)) {
        zx_error("Integer overflow in pack");
      }
      negative = x < 0;
    }
    if (extra > INT_MAX || offset + f.padding + f.size > INT_MAX - extra) {
      free(string);
      zx_error("Packed data too large");
    }
    if (output) {
      memset(output + offset, 0, f.padding + f.size);
      uint8_t *dest = output + offset + f.padding;
      if (c != 'c' && c != 'z') {
        zb_store(dest, f.size, fmt.big, word, negative);
      }
      if (string) {
        memcpy(dest + (c == 's' ? f.size : 0), string, len);
        if (c == 'z') {
          dest[len] = 0;
        }
      }
    }
    free(string);
    offset += f.padding + f.size + extra;
  }
  if (more < 0) {
    zx_error("Invalid pack format");
  }
  return offset;
}

LOVE_NATIVE(packed_size) {
  char *spec = love_string(r, args, n, 0, NULL, "getPackedSize");
  size_t size = layout(r, spec, args, n, 1, NULL, 1);
  free(spec);
  return zx_number(size);
}

LOVE_NATIVE(pack) {
  Data *dest = zx_userdata_data(love_argument(args, n, 0), &bytes_class);
  int object = !dest && container(r, args, n);
  size_t start = dest ? count_arg(r, args, n, 1, 0) : 0, index = dest ? 2 : 1;
  char *spec = love_string(r, args, n, index, NULL, "pack");
  size_t size = layout(r, spec, args, n, index + 1, NULL, 0);
  if (dest && (start > dest->size || size > dest->size - start)) {
    free(spec);
    zx_error("Packed data extends past ByteData");
  }
  uint8_t *p = dest ? dest->bytes + start : malloc(size ? size : 1);
  if (!p) {
    free(spec);
    zx_error("Out of memory");
  }
  layout(r, spec, args, n, index + 1, p, 0);
  free(spec);
  return dest ? args[0] : data_result(r, object, p, size, -1, zx_void());
}

LOVE_NATIVE(unpack) {
  double position = love_optional(r, args, n, 2, 1, "unpack");
  char *spec = love_string(r, args, n, 0, NULL, "unpack");
  size_t size;
  uint8_t *own;
  const uint8_t *p = input(r, args, n, 1, &size, &own);
  if (position < 0) {
    position += 1.0 + size;
  }
  ZxValue *values = malloc((strlen(spec) + 1) * sizeof *values);
  size_t count = 0;
  ZbFormat fmt = {spec, 1, zb_native_big()};
  ZbField f;
  int more;
  if (!values ||
      !(position >= 1 && position <= size + 1 && floor(position) == position)) {
    goto invalid;
  }
  size_t off = (size_t)position - 1;
  while ((more = zb_next(&fmt, off, &f)) > 0) {
    if (f.padding > size - off || f.size > size - off - f.padding) {
      goto invalid;
    }
    off += f.padding;
    const uint8_t *item = p + off;
    off += f.size;
    if (f.code == 'X' || f.code == 'x') {
      continue;
    }
    if (f.code == 'c' || f.code == 's' || f.code == 'z') {
      size_t len = f.size;
      if (f.code == 's') {
        uint64_t amt = zb_load(item, f.size, fmt.big);
        if (amt > size - off) {
          goto invalid;
        }
        len = amt;
        item = p + off;
        off += len;
      } else if (f.code == 'z') {
        const uint8_t *zero = memchr(item, 0, size - off);
        if (!zero) {
          goto invalid;
        }
        len = zero - item;
        off += len + 1;
      }
      values[count++] = zx_byte_string(r, (const char *)item, len);
    } else {
      values[count++] = zx_number(bits_number(zb_load(item, f.size, fmt.big), f));
    }
  }
  if (more < 0) {
    goto invalid;
  }
  values[count++] = zx_number(off + 1);
  ZxValue result = love_values(r, values, count);
  free(values);
  free(own);
  free(spec);
  return result;
invalid:
  free(values);
  free(own);
  free(spec);
  zx_error("Invalid unpack format or short input");
}

/* Parse each field once per block. The two formats are independent. Padding,
 * byte order, narrowing and sign extension follow the scalar codec. */
static const char *row_text(ZxRowInput input) {
  if (input.constant.type != ZX_STRING || !input.constant.heap->byte_view) {
    return NULL;
  }
  const char *text = input.constant.heap->byte_view;
  return text && strlen(text) == input.constant.heap->length ? text : NULL;
}

static int pack_rows(ZxRows *rows) {
  if (rows->size || rows->argc < 3) {
    return 0;
  }
  const char *container = row_text(rows->args[0]);
  const char *spec = row_text(rows->args[1]);
  if (!container || strcmp(container, "string") || !spec) {
    return 0;
  }
  ZbFormat fmt = {spec, 1, zb_native_big()};
  ZbField field;
  unsigned arg = 2, offset = 0;
  int more;
  while ((more = zb_next(&fmt, offset, &field)) > 0) {
    if (field.padding + field.size > ZX_ROW_BYTES - offset ||
        strchr("csz", field.code)) {
      return 0;
    }
    int pad = field.code == 'X' || field.code == 'x';
    if (!pad && (arg == rows->argc || !rows->args[arg].series.operation)) {
      return 0;
    }
    for (unsigned i = 0; i < rows->count; i++) {
      uint8_t *out = rows->bytes[i] + offset;
      if (pad || field.padding) {
        memset(out, 0, field.padding + (pad ? field.size : 0));
      }
      if (!pad) {
        double x = zx_series_at(rows->args[arg].series, rows->offset + i);
        uint64_t word;
        if (!number_bits(x, field, &word)) {
          return 0;
        }
        zb_store(out + field.padding, field.size, fmt.big, word, x < 0);
      }
    }
    if (!pad) {
      arg++;
    }
    offset += field.padding + field.size;
  }
  rows->size = offset;
  return more == 0 && arg == rows->argc;
}

static int unpack_rows(ZxRows *rows) {
  if (!rows->size || rows->argc != 2 || !rows->args[1].previous) {
    return 0;
  }
  const char *spec = row_text(rows->args[0]);
  if (!spec) {
    return 0;
  }
  ZbFormat fmt = {spec, 1, zb_native_big()};
  ZbField field;
  unsigned offset = 0, column = 0;
  int more;
  while ((more = zb_next(&fmt, offset, &field)) > 0) {
    if (field.padding + field.size > rows->size - offset || strchr("csz", field.code)) {
      return 0;
    }
    offset += field.padding;
    if (field.code != 'X' && field.code != 'x') {
      if (column == ZX_ROW_FIELDS - 1) {
        return 0;
      }
      for (unsigned i = 0; i < rows->count; i++) {
        uint64_t word = zb_load(rows->bytes[i] + offset, field.size, fmt.big);
        rows->numbers[i][column] = bits_number(word, field);
      }
      column++;
    }
    offset += field.size;
  }
  for (unsigned i = 0; i < rows->count; i++) {
    rows->numbers[i][column] = offset + 1;
  }
  rows->width = column + 1;
  return more == 0;
}

void love_register_data_batches(ZxRuntime *r) {
  zx_register_rows(r, pack, pack_rows);
  zx_register_rows(r, unpack, unpack_rows);
}

const LoveFunction love_data_functions[] = {{"data", "hash", hash},
                                            {"data", "encode", encode},
                                            {"data", "decode", decode},
                                            {"data", "newByteData", new_bytes},
                                            {"data", "newDataView", new_view},
                                            {"data", "compress", compress_data},
                                            {"data", "decompress", decompress_data},
                                            {"data", "getPackedSize", packed_size},
                                            {"data", "pack", pack},
                                            {"data", "unpack", unpack},
                                            {0}};
