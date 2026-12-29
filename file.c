#include "file.h"
#include <errno.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>

ZxValue love_file_error(ZxRuntime *r, const char *message) {
  ZxValue result[] = {zx_void(), love_text(r, message)};
  return love_values(r, result, 2);
}

typedef struct {
  char *name;
  unsigned char *bytes;
  size_t size;
} FileData;

static void free_file_data(void *opaque) {
  FileData *data = opaque;
  free(data->name);
  free(data->bytes);
  free(data);
}

static const ZxClass file_data_class = {.name = "FileData", .finalize = free_file_data};

const unsigned char *love_file_data_bytes(ZxValue value, size_t *length) {
  FileData *file = zx_userdata_data(value, &file_data_class);
  if (!file) {
    return NULL;
  }
  *length = file->size;
  return file->bytes;
}

LOVE_NATIVE(data_filename) {
  FileData *data = love_check(args, n, 0, &file_data_class, "getFilename");
  return love_text(r, data->name);
}

LOVE_NATIVE(data_extension) {
  FileData *data = love_check(args, n, 0, &file_data_class, "getExtension");
  const char *dot = strrchr(data->name, '.');
  return love_text(r, dot ? dot + 1 : "");
}

LOVE_NATIVE(data_string) {
  FileData *data = love_check(args, n, 0, &file_data_class, "getString");
  return zx_byte_string(r, (const char *)data->bytes, data->size);
}

LOVE_NATIVE(data_size) {
  FileData *data = love_check(args, n, 0, &file_data_class, "getSize");
  return zx_number((double)data->size);
}

LOVE_NATIVE(file_type) {
  return love_text(r, zx_type_name(love_argument(args, n, 0)));
}

LOVE_NATIVE(file_type_of) {
  ZxValue object = love_argument(args, n, 0);
  char *type = love_string(r, args, n, 1, NULL, "typeOf");
  int match = !strcmp(type, "Object") || !strcmp(type, zx_type_name(object)) ||
              (!strcmp(type, "File") && !strcmp(zx_type_name(object), "DroppedFile")) ||
              (!strcmp(type, "Data") && zx_userdata_data(object, &file_data_class));
  free(type);
  return zx_boolean(match);
}

LOVE_NATIVE_VALUES(data_clone);
static const LoveFunction data_methods[] = {
    {"FileData", "getFilename", data_filename},
    {"FileData", "getExtension", data_extension},
    {"FileData", "getString", data_string},
    {"FileData", "getSize", data_size},
    {"FileData", "clone", data_clone},
    {"FileData", "type", file_type},
    {"FileData", "typeOf", file_type_of},
    {NULL, NULL, NULL}};

/* Takes ownership of both the virtual filename and the binary payload. */
ZxValue love_file_data(ZxRuntime *r, char *name, unsigned char *bytes, size_t size) {
  FileData *data = malloc(sizeof *data);
  if (!data || !name || !bytes) {
    free(name);
    free(bytes);
    free(data);
    zx_error("out of memory");
  }
  *data = (FileData){name, bytes, size};
  return love_object(r, &file_data_class, data, "FileData", data_methods);
}

LOVE_NATIVE(data_clone) {
  FileData *data = love_check(args, n, 0, &file_data_class, "clone");
  unsigned char *copy = malloc(data->size ? data->size : 1);
  if (copy) {
    memcpy(copy, data->bytes, data->size);
  }
  return love_file_data(r, strdup(data->name), copy, data->size);
}

static int data_container(ZxRuntime *r, const ZxValue *args, size_t n, size_t index) {
  char *type = love_string(r, args, n, index, NULL, "read");
  int data = !strcmp(type, "data");
  int valid = data || !strcmp(type, "string");
  free(type);
  if (!valid) {
    zx_error("invalid file read container type");
  }
  return data;
}

static ZxValue read_result(ZxRuntime *r, int data, char *name, unsigned char *bytes,
                           size_t length) {
  ZxValue value;
  if (data) {
    value = love_file_data(r, name, bytes, length);
  } else {
    value = zx_byte_string(r, (const char *)bytes, length);
    free(name);
    free(bytes);
  }
  ZxValue values[] = {value, zx_number((double)length)};
  return love_values(r, values, 2);
}

LOVE_NATIVE(read_file) {
  size_t at = love_argument(args, n, 1).type == ZX_STRING ? 1 : 0;
  int data = at && data_container(r, args, n, 0);
  double limit = love_optional(r, args, n, at + 1, -1, "read");
  if (!(limit >= 0 || limit == -1)) {
    return love_file_error(r, "Invalid read size");
  }
  char *name = love_string(r, args, n, at, NULL, "read");
  size_t length;
  unsigned char *bytes = love_read_file(name, &length);
  if (!bytes) {
    char message[512];
    snprintf(message, sizeof message, "Could not open file %s. Does not exist.", name);
    free(name);
    return love_file_error(r, message);
  }
  if (limit >= 0 && limit < (double)length) {
    length = (size_t)limit;
  }
  return read_result(r, data, name, bytes, length);
}

/* FileData and Lua byte strings lend their storage for the synchronous write. */
static const unsigned char *write_bytes(ZxRuntime *r, const ZxValue *args, size_t n,
                                        size_t *length, char **owned,
                                        const char *function) {
  double limit = love_optional(r, args, n, 2, -1, function);
  ZxValue source = love_argument(args, n, 1);
  const uint8_t *data = (const uint8_t *)zx_byte_view(r, source);
  if (data) {
    *length = source.heap->length;
  } else {
    data = love_data_bytes(source, length);
  }
  *owned = NULL;
  if (!data) {
    *owned = love_string(r, args, n, 1, length, function);
  }
  if (limit >= 0 && limit < (double)*length) {
    *length = (size_t)limit;
  }
  return data ? data : (const unsigned char *)*owned;
}

static ZxValue write_file(ZxRuntime *r, const ZxValue *args, size_t n, const char *mode,
                          const char *function) {
  size_t length;
  char *owned;
  const unsigned char *data = write_bytes(r, args, n, &length, &owned, function);
  char *name = love_string(r, args, n, 0, NULL, function);
  FILE *file = love_open_save(name, mode);
  int ok = file && fwrite(data, 1, length, file) == length;
  if (file && fclose(file)) {
    ok = 0;
  }
  free(name);
  free(owned);
  if (!ok) {
    ZxValue values[] = {zx_boolean(0), love_text(r, strerror(errno))};
    return zlua_pack(r, values, 2);
  }
  return zx_boolean(1);
}

LOVE_NATIVE(write_whole) {
  (void)self;
  return write_file(r, args, n, "wb", "write");
}

LOVE_NATIVE(append) {
  (void)self;
  return write_file(r, args, n, "ab", "append");
}

/* Regular files use a live stream. Package entries have no stdio path, so
   reads and seeks operate on the bytes owned by the opened entry. */
typedef struct {
  char *name;
  char mode;
  FILE *stream;
  unsigned char *entry;
  size_t length, position;
  const char *buffer_mode;
  unsigned char *buffer;
  size_t capacity, used;
  /* A drop grants access to one host object, never to a caller-supplied path. */
  FILE *drop_stream;
  unsigned char *drop_bytes;
  size_t drop_length;
} LoveFile;

static int drain(LoveFile *file) {
  if (!file->used) {
    return 1;
  }
  size_t written = fwrite(file->buffer, 1, file->used, file->stream);
  file->used -= written;
  if (file->used) {
    memmove(file->buffer, file->buffer + written, file->used);
    return 0;
  }
  return 1;
}

static int close_file(LoveFile *file) {
  if (file->mode == 'c') {
    return 0;
  }
#ifdef LOVE_CANNOT_WAIT
  if (file->mode != 'r') {
    love_save_changed();
  }
#endif
  int ok = drain(file);
  if (file->stream && !file->drop_stream && fclose(file->stream)) {
    ok = 0;
  }
  if (!file->drop_bytes) {
    free(file->entry);
  }
  file->stream = NULL;
  file->entry = NULL;
  file->used = file->length = file->position = 0;
  file->mode = 'c';
  return ok;
}

static void release_file(LoveFile *file) {
  close_file(file);
  if (file->drop_stream) {
    fclose(file->drop_stream);
  }
  free(file->drop_bytes);
  file->drop_stream = NULL;
  file->drop_bytes = NULL;
}

static void free_file(void *opaque) {
  LoveFile *file = opaque;
  release_file(file);
  free(file->buffer);
  free(file->name);
  free(file);
}

static const ZxClass file_class = {.name = "File", .finalize = free_file};

static const ZxClass dropped_class = {.name = "DroppedFile", .finalize = free_file};

void love_release_drop(ZxValue value) {
  LoveFile *file = zx_userdata_data(value, &dropped_class);
  if (file) {
    release_file(file);
  }
}

static LoveFile *file_value(ZxValue value) {
  LoveFile *file = zx_userdata_data(value, &dropped_class);
  if (file && !file->drop_bytes && !file->drop_stream) {
    zx_error("Cannot use object after it has been released");
  }
  return file ? file : zx_userdata_data(value, &file_class);
}

static LoveFile *check_file(const ZxValue *args, size_t n, const char *method) {
  LoveFile *file = file_value(love_argument(args, n, 0));
  if (!file) {
    zx_error("bad argument #1 to '%s' (File expected)", method);
  }
  return file;
}

static char open_mode(ZxRuntime *r, const ZxValue *args, size_t n,
                      const char *function) {
  char *mode = love_string(r, args, n, 1, NULL, function);
  char result = mode[0] && !mode[1] && strchr("crwa", mode[0]) ? mode[0] : 0;
  free(mode);
  if (!result) {
    zx_error("invalid file open mode");
  }
  return result;
}

static int open_file(LoveFile *file, char mode) {
  if (mode == 'c') {
    return 1;
  }
  if (file->mode != 'c') {
    return 0;
  }
  if (file->drop_bytes || file->drop_stream) {
    if (mode != 'r' || (file->drop_stream && fseek(file->drop_stream, 0, SEEK_SET))) {
      return 0;
    }
    file->stream = file->drop_stream;
    file->entry = file->drop_bytes;
    file->length = file->drop_length;
  } else if (mode == 'r') {
    file->stream = love_open_read(file->name, &file->entry, &file->length);
  } else {
    file->stream = love_open_save(file->name, mode == 'a' ? "ab" : "wb");
  }
  if (!file->stream && !file->entry) {
    return 0;
  }
  if (file->stream && mode != 'r') {
    /* The buffer may change mid-stream. stdio only permits setvbuf before
       the first operation, so track the requested write buffer ourselves. */
    if (setvbuf(file->stream, NULL, _IONBF, 0) ||
        (mode == 'a' && fseek(file->stream, 0, SEEK_END))) {
      fclose(file->stream);
      file->stream = NULL;
      return 0;
    }
  }
  file->mode = mode;
  return 1;
}

static long position(LoveFile *file) {
  if (file->entry) {
    return file->position <= LONG_MAX ? (long)file->position : -1;
  }
  long offset = file->stream ? ftell(file->stream) : -1;
  if (offset < 0 || file->used > (size_t)(LONG_MAX - offset)) {
    return -1;
  }
  return offset + (long)file->used;
}

static long stream_size(LoveFile *file) {
  if (file->entry) {
    return file->length <= LONG_MAX ? (long)file->length : -1;
  }
  if (!file->stream || !drain(file)) {
    return -1;
  }
  long offset = ftell(file->stream);
  if (offset < 0 || fseek(file->stream, 0, SEEK_END)) {
    return -1;
  }
  long size = ftell(file->stream);
  return fseek(file->stream, offset, SEEK_SET) ? -1 : size;
}

static int seek_file(LoveFile *file, long offset) {
  if (file->entry) {
    if ((size_t)offset > file->length) {
      return 0;
    }
    file->position = (size_t)offset;
    return 1;
  }
  return file->stream && drain(file) && !fseek(file->stream, offset, SEEK_SET);
}

LOVE_NATIVE(stream_open) {
  LoveFile *file = check_file(args, n, "open");
  char mode = open_mode(r, args, n, "open");
  if (file->mode != 'c' && mode != 'c') {
    return zx_boolean(0);
  }
  return open_file(file, mode) ? zx_boolean(1)
                               : love_file_error(r, "Could not open file");
}

LOVE_NATIVE(stream_close) {
  return zx_boolean(close_file(check_file(args, n, "close")));
}

LOVE_NATIVE(stream_is_open) {
  LoveFile *file = check_file(args, n, "isOpen");
  return zx_boolean(file->mode != 'c');
}

LOVE_NATIVE(stream_filename) {
  LoveFile *file = check_file(args, n, "getFilename");
  return love_text(r, file->name);
}

LOVE_NATIVE(stream_mode) {
  LoveFile *file = check_file(args, n, "getMode");
  return zx_byte_string(r, &file->mode, 1);
}

LOVE_NATIVE(stream_get_size) {
  LoveFile *file = check_file(args, n, "getSize");
  int temporary = file->mode == 'c';
  if (temporary && !open_file(file, 'r')) {
    return love_file_error(r, "Could not open file");
  }
  long size = stream_size(file);
  if (temporary) {
    close_file(file);
  }
  return size < 0 ? love_file_error(r, "Could not determine file size")
                  : zx_number((double)size);
}

LOVE_NATIVE(stream_eof) {
  LoveFile *file = check_file(args, n, "isEOF");
  long offset = position(file);
  return zx_boolean(offset < 0 || offset >= stream_size(file));
}

LOVE_NATIVE(stream_seek) {
  LoveFile *file = check_file(args, n, "seek");
  double offset = love_number(r, args, n, 1, "seek");
  return zx_boolean(offset >= 0 && offset < 9007199254740992.0 &&
                    offset <= (double)LONG_MAX && seek_file(file, (long)offset));
}

LOVE_NATIVE(stream_tell) {
  LoveFile *file = check_file(args, n, "tell");
  long offset = position(file);
  return offset < 0 || (double)offset >= 9007199254740992.0
             ? love_file_error(r, "Invalid position")
             : zx_number((double)offset);
}

static ZxValue read_stream(ZxRuntime *r, LoveFile *file, double limit, int data,
                           int single) {
  int temporary = file->mode == 'c';
  if (temporary && !open_file(file, 'r')) {
    return love_file_error(r, "Could not open file");
  }
  if (file->mode != 'r') {
    return love_file_error(r, "File is not opened for reading");
  }
  long size = stream_size(file), offset = position(file);
  size_t length = size > offset && offset >= 0 ? (size_t)(size - offset) : 0;
  if (limit >= 0 && limit < (double)length) {
    length = (size_t)limit;
  }
  unsigned char *bytes = malloc(length ? length : 1);
  int ok = bytes && size >= 0 && offset >= 0;
  if (ok && file->entry) {
    memcpy(bytes, file->entry + file->position, length);
    file->position += length;
  } else if (ok) {
    length = fread(bytes, 1, length, file->stream);
    ok = !ferror(file->stream);
  }
  if (temporary) {
    close_file(file);
  }
  if (!ok) {
    free(bytes);
    return love_file_error(r, "Could not read file");
  }
  if (single) {
    return love_file_data(r, strdup(file->name), bytes, length);
  }
  return read_result(r, data, strdup(file->name), bytes, length);
}

LOVE_NATIVE(stream_read) {
  LoveFile *file = check_file(args, n, "read");
  int container = love_argument(args, n, 1).type == ZX_STRING;
  int data = container && data_container(r, args, n, 1);
  double limit = love_optional(r, args, n, container ? 2 : 1, -1, "read");
  if (!(limit >= 0 || limit == -1)) {
    return love_file_error(r, "Invalid read size");
  }
  return read_stream(r, file, limit, data, 0);
}

static int buffered_write(LoveFile *file, const unsigned char *bytes, size_t size) {
  if (!file->capacity) {
    return fwrite(bytes, 1, size, file->stream) == size;
  }
  int line = !strcmp(file->buffer_mode, "line") && memchr(bytes, '\n', size);
  while (size) {
    size_t count = file->capacity - file->used;
    if (count > size) {
      count = size;
    }
    memcpy(file->buffer + file->used, bytes, count);
    file->used += count;
    bytes += count;
    size -= count;
    if (file->used == file->capacity && !drain(file)) {
      return 0;
    }
  }
  return !line || drain(file);
}

LOVE_NATIVE(stream_write) {
  LoveFile *file = check_file(args, n, "write");
  if (file->mode != 'w' && file->mode != 'a') {
    return love_file_error(r, "File is not opened for writing");
  }
  char *owned;
  size_t length;
  const unsigned char *data = write_bytes(r, args, n, &length, &owned, "write");
  int ok = buffered_write(file, data, length);
  free(owned);
#ifdef LOVE_CANNOT_WAIT
  love_save_changed();
#endif
  return zx_boolean(ok);
}

LOVE_NATIVE(stream_flush) {
  LoveFile *file = check_file(args, n, "flush");
  if (file->mode != 'w' && file->mode != 'a') {
    return love_file_error(r, "File is not opened for writing");
  }
  return zx_boolean(drain(file) && !fflush(file->stream));
}

LOVE_NATIVE(stream_set_buffer) {
  LoveFile *file = check_file(args, n, "setBuffer");
  double size = love_optional(r, args, n, 2, 0, "setBuffer");
  char *value = love_string(r, args, n, 1, NULL, "setBuffer");
  const char *mode = !strcmp(value, "none")   ? "none"
                     : !strcmp(value, "line") ? "line"
                     : !strcmp(value, "full") ? "full"
                                              : NULL;
  free(value);
  if (!mode) {
    zx_error("invalid file buffer mode");
  }
  if (!(size >= 0 && size < (double)SIZE_MAX) || !drain(file)) {
    return zx_boolean(0);
  }
  size_t capacity = !strcmp(mode, "none") ? 0 : (size_t)size;
  unsigned char *buffer = capacity ? malloc(capacity) : NULL;
  if (capacity && !buffer) {
    return zx_boolean(0);
  }
  free(file->buffer);
  file->buffer = buffer;
  file->capacity = capacity;
  file->buffer_mode = mode;
  return zx_boolean(1);
}

LOVE_NATIVE(stream_get_buffer) {
  LoveFile *file = check_file(args, n, "getBuffer");
  ZxValue result[] = {love_text(r, file->buffer_mode),
                      zx_number((double)file->capacity)};
  return love_values(r, result, 2);
}

/* The iterator owns its offset. An already open reader retains its user's
   position, while an iterator that opened the file closes it at the end. */
LOVE_NATIVE(stream_line_step) {
  ZxValue *state = self.heap->items;
  LoveFile *file = check_file(state, 1, "lines");
  if (state[1].number < 0) {
    return zx_void();
  }
  if (file->mode != 'r') {
    zx_error("File needs to stay in read mode");
  }
  long saved = position(file);
  if (saved < 0 || !seek_file(file, (long)state[1].number)) {
    zx_error("Could not seek while reading lines");
  }
  size_t capacity = 128, count = 0;
  char *line = malloc(capacity);
  if (!line) {
    zx_error("out of memory");
  }
  int byte;
  for (;;) {
    byte = file->entry
               ? (file->position < file->length ? file->entry[file->position++] : EOF)
               : fgetc(file->stream);
    if (byte == EOF || byte == '\n') {
      break;
    }
    if (count == capacity) {
      char *larger = capacity > SIZE_MAX / 2 ? NULL : realloc(line, capacity * 2);
      if (!larger) {
        free(line);
        zx_error("out of memory");
      }
      line = larger;
      capacity *= 2;
    }
    line[count++] = (char)byte;
  }
  long next = position(file);
  int finished = byte == EOF && !count;
  if (next < 0 || (file->stream && ferror(file->stream)) ||
      (zlua_truth(state[2]) && !seek_file(file, saved))) {
    free(line);
    zx_error("Could not read file lines");
  }
  state[1] = zx_number(finished ? -1 : (double)next);
  if (finished && !zlua_truth(state[2])) {
    close_file(file);
  }
  if (count && line[count - 1] == '\r' && byte == '\n') {
    count--;
  }
  ZxValue value = finished ? zx_void() : zx_byte_string(r, line, count);
  free(line);
  return value;
}

LOVE_NATIVE(stream_lines) {
  LoveFile *file = check_file(args, n, "lines");
  int was_open = file->mode != 'c';
  if (file->mode != 'r') {
    if (was_open) {
      close_file(file);
    }
    if (!open_file(file, 'r')) {
      zx_error("Could not open file for reading lines");
    }
  }
  ZxValue state[] = {args[0], zx_number(0), zx_boolean(was_open)};
  return zx_native_closure(r, stream_line_step, state, 3);
}

static const LoveFunction file_methods[] = {{"File", "type", file_type},
                                            {"File", "typeOf", file_type_of},
                                            {"File", "open", stream_open},
                                            {"File", "close", stream_close},
                                            {"File", "getMode", stream_mode},
                                            {"File", "getFilename", stream_filename},
                                            {"File", "isOpen", stream_is_open},
                                            {"File", "isEOF", stream_eof},
                                            {"File", "getSize", stream_get_size},
                                            {"File", "getBuffer", stream_get_buffer},
                                            {"File", "setBuffer", stream_set_buffer},
                                            {"File", "read", stream_read},
                                            {"File", "write", stream_write},
                                            {"File", "flush", stream_flush},
                                            {"File", "tell", stream_tell},
                                            {"File", "seek", stream_seek},
                                            {"File", "lines", stream_lines},
                                            {NULL, NULL, NULL}};

void love_drop_file(ZxRuntime *r, const char *name, FILE *stream, unsigned char *bytes,
                    size_t length) {
  LoveFile *file = calloc(1, sizeof *file);
  if (!file || !(file->name = strdup(name))) {
    if (stream) {
      fclose(stream);
    }
    free(bytes);
    free(file);
    zx_error("out of memory");
  }
  file->mode = 'c';
  file->buffer_mode = "none";
  file->drop_stream = stream;
  file->drop_bytes = bytes;
  file->drop_length = length;
  r->allocation_bytes =
      length > SIZE_MAX - r->allocation_bytes ? SIZE_MAX : r->allocation_bytes + length;
  ZxValue value = love_object(r, &dropped_class, file, "DroppedFile", file_methods);
  love_event_push(r, "filedropped", &value, 1);
}

LOVE_NATIVE(new_file) {
  char mode =
      love_is_nil(love_argument(args, n, 1)) ? 'c' : open_mode(r, args, n, "newFile");
  char *name = love_string(r, args, n, 0, NULL, "newFile");
  LoveFile *file = calloc(1, sizeof *file);
  if (!file) {
    free(name);
    zx_error("out of memory");
  }
  file->name = name;
  file->mode = 'c';
  file->buffer_mode = "none";
  if (!open_file(file, mode)) {
    free_file(file);
    return love_file_error(r, "Could not open file");
  }
  return love_object(r, &file_class, file, "File", file_methods);
}

LOVE_NATIVE(new_file_data) {
  size_t length;
  if (n < 2) {
    LoveFile *file = file_value(love_argument(args, n, 0));
    if (file) {
      return read_stream(r, file, -1, 1, 1);
    }
    char *path = love_string(r, args, n, 0, NULL, "newFileData");
    unsigned char *bytes = love_read_file(path, &length);
    if (!bytes) {
      free(path);
      return love_file_error(r, "Could not open file");
    }
    return love_file_data(r, path, bytes, length);
  }
  const uint8_t *source = love_data_bytes(love_argument(args, n, 0), &length);
  unsigned char *bytes;
  if (source) {
    bytes = malloc(length ? length : 1);
    if (bytes) {
      memcpy(bytes, source, length);
    }
  } else {
    bytes = (unsigned char *)love_string(r, args, n, 0, &length, "newFileData");
  }
  /* LÖVE 11.5 takes raw bytes and a name. Legacy decoder arguments are ignored. */
  if (!bytes) {
    zx_error("out of memory");
  }
  char *name = love_string(r, args, n, 1, NULL, "newFileData");
  return love_file_data(r, name, bytes, length);
}

LOVE_NATIVE(lines) {
  ZxValue file = new_file(r, self, args, n ? 1 : 0);
  return stream_lines(r, self, &file, 1);
}

const LoveFunction love_file_functions[] = {
    {"filesystem", "newFile", new_file},
    {"filesystem", "newFileData", new_file_data},
    {"filesystem", "read", read_file},
    {"filesystem", "write", write_whole},
    {"filesystem", "append", append},
    {"filesystem", "lines", lines},
    {NULL, NULL, NULL}};
