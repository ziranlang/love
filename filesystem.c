#include "love.h"

#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

/* Reads look in the save directory first, then in the game's folder, like
   LÖVE. Writes go to the save directory, ~/.local/share/love/<identity>. */

extern const char zx_app_root[];

static char identity[256], save_directory[4096];

const char *love_source_directory(void) {
  return zx_app_root;
}

static int safe(const char *path) {
  if (!*path || path[0] == '/' || strstr(path, "..") || strchr(path, '\\')) {
    return 0;
  }
  return 1;
}

static const char *save_root(void) {
  if (!identity[0]) {
    const char *base = strrchr(zx_app_root, '/');
    snprintf(identity, sizeof identity, "%s",
             love_settings.identity[0] ? love_settings.identity
             : base && base[1]         ? base + 1
                                       : "game");
  }
  if (!save_directory[0]) {
    const char *data = getenv("XDG_DATA_HOME");
    const char *home = getenv("HOME");
    if (data && *data) {
      snprintf(save_directory, sizeof save_directory, "%s/love/%s", data, identity);
    } else {
      snprintf(save_directory, sizeof save_directory, "%s/.local/share/love/%s",
               home ? home : ".", identity);
    }
  }
  return save_directory;
}

static void make_directories(const char *path) {
  char partial[4096];
  snprintf(partial, sizeof partial, "%s", path);
  for (char *p = partial + 1; *p; p++) {
    if (*p == '/') {
      *p = 0;
      mkdir(partial, 0755);
      *p = '/';
    }
  }
  mkdir(partial, 0755);
}

static void full_path(char *out, size_t size, const char *root, const char *path) {
  snprintf(out, size, "%s/%s", root, path);
}

static unsigned char *read_whole(const char *path, size_t *length) {
  FILE *file = fopen(path, "rb");
  if (!file) {
    return NULL;
  }
  struct stat status;
  if (fstat(fileno(file), &status) || !S_ISREG(status.st_mode)) {
    fclose(file);
    return NULL;
  }
  size_t size = (size_t)status.st_size;
  unsigned char *bytes = malloc(size ? size : 1);
  if (bytes && fread(bytes, 1, size, file) != size) {
    free(bytes);
    bytes = NULL;
  }
  fclose(file);
  if (length) {
    *length = size;
  }
  return bytes;
}

unsigned char *love_read_file(const char *path, size_t *length) {
  if (!safe(path)) {
    return NULL;
  }
  char full[4096];
  full_path(full, sizeof full, save_root(), path);
  unsigned char *bytes = read_whole(full, length);
  if (!bytes) {
    full_path(full, sizeof full, zx_app_root, path);
    bytes = read_whole(full, length);
  }
  return bytes;
}

static int locate(const char *path, char *out, size_t size, struct stat *status) {
  if (!safe(path) && strcmp(path, "") && strcmp(path, "/")) {
    return 0;
  }
  const char *roots[] = {save_root(), zx_app_root};
  for (int i = 0; i < 2; i++) {
    full_path(out, size, roots[i], path);
    if (!stat(out, status)) {
      return 1;
    }
  }
  return 0;
}

LOVE_NATIVE(read_file) {
  (void)self;
  ZxValue first = love_argument(args, n, 0);
  size_t at = 0;
  if (first.type == ZX_STRING && n > 1 && love_argument(args, n, 1).type == ZX_STRING) {
    at = 1;
  }
  char *name = love_string(r, args, n, at, NULL, "read");
  size_t length;
  unsigned char *bytes = love_read_file(name, &length);
  if (!bytes) {
    char message[512];
    snprintf(message, sizeof message, "Could not open file %s. Does not exist.", name);
    free(name);
    ZxValue values[] = {zx_void(), love_text(r, message)};
    return zx_lua_pack(r, values, 2);
  }
  free(name);
  double limit = love_optional(args, n, at + 1, (double)length, "read");
  if (limit < (double)length) {
    length = (size_t)limit;
  }
  ZxValue values[] = {zx_lua_string(r, (const char *)bytes, length),
                      zx_number((double)length)};
  free(bytes);
  return zx_lua_pack(r, values, 2);
}

static ZxValue write_file(ZxRuntime *r, const ZxValue *args, size_t n, const char *mode,
                          const char *function) {
  char *name = love_string(r, args, n, 0, NULL, function);
  size_t length;
  char *data = love_string(r, args, n, 1, &length, function);
  if (!love_is_nil(love_argument(args, n, 2))) {
    double limit = love_number(args, n, 2, function);
    if (limit < (double)length) {
      length = (size_t)limit;
    }
  }
  if (!safe(name)) {
    free(data);
    zx_error("Could not set write directory or invalid path '%s'", name);
  }
  char full[4096];
  full_path(full, sizeof full, save_root(), name);
  char *slash = strrchr(full, '/');
  if (slash) {
    *slash = 0;
    make_directories(full);
    *slash = '/';
  }
  FILE *file = fopen(full, mode);
  int ok = file && fwrite(data, 1, length, file) == length;
  if (file && fclose(file)) {
    ok = 0;
  }
  free(name);
  free(data);
  if (!ok) {
    ZxValue values[] = {zx_boolean(0), love_text(r, strerror(errno))};
    return zx_lua_pack(r, values, 2);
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

LOVE_NATIVE(get_info) {
  (void)self;
  char *name = love_string(r, args, n, 0, NULL, "getInfo");
  char full[4096];
  struct stat status;
  int found = locate(name, full, sizeof full, &status);
  free(name);
  if (!found) {
    return zx_void();
  }
  ZxValue info =
      love_argument(args, n, 1).type == ZX_TABLE ? args[1] : zx_table(r, 0, 4);
  const char *type = S_ISDIR(status.st_mode)   ? "directory"
                     : S_ISREG(status.st_mode) ? "file"
                                               : "other";
  if (love_argument(args, n, 1).type == ZX_STRING) {
    char *filter = love_string(r, args, n, 1, NULL, "getInfo");
    int match = !strcmp(filter, type);
    free(filter);
    if (!match) {
      return zx_void();
    }
    info = zx_table(r, 0, 4);
  }
  zx_table_set(r, info, love_text(r, "type"), love_text(r, type));
  zx_table_set(r, info, love_text(r, "size"), zx_number((double)status.st_size));
  zx_table_set(r, info, love_text(r, "modtime"), zx_number((double)status.st_mtime));
  return info;
}

LOVE_NATIVE(exists) {
  (void)self;
  char *name = love_string(r, args, n, 0, NULL, "exists");
  char full[4096];
  struct stat status;
  int found = locate(name, full, sizeof full, &status);
  free(name);
  return zx_boolean(found);
}

LOVE_NATIVE(create_directory) {
  (void)self;
  char *name = love_string(r, args, n, 0, NULL, "createDirectory");
  if (!safe(name)) {
    free(name);
    return zx_boolean(0);
  }
  char full[4096];
  full_path(full, sizeof full, save_root(), name);
  make_directories(full);
  free(name);
  return zx_boolean(1);
}

LOVE_NATIVE(remove_file) {
  (void)self;
  char *name = love_string(r, args, n, 0, NULL, "remove");
  int ok = 0;
  if (safe(name)) {
    char full[4096];
    full_path(full, sizeof full, save_root(), name);
    ok = remove(full) == 0;
  }
  free(name);
  return zx_boolean(ok);
}

static int compare_names(const void *a, const void *b) {
  return strcmp(*(char *const *)a, *(char *const *)b);
}

LOVE_NATIVE(get_directory_items) {
  (void)self;
  char *name = love_string(r, args, n, 0, NULL, "getDirectoryItems");
  ZxValue items = zx_table(r, 16, 0);
  ZxRoots roots = {r->roots, &items, 1};
  r->roots = &roots;
  char **names = NULL;
  size_t count = 0;
  const char *bases[] = {save_root(), zx_app_root};
  for (int i = 0; i < 2; i++) {
    char full[4096];
    snprintf(full, sizeof full, "%s/%s", bases[i], name);
    DIR *dir = opendir(full);
    if (!dir) {
      continue;
    }
    struct dirent *entry;
    while ((entry = readdir(dir))) {
      if (entry->d_name[0] == '.') {
        continue;
      }
      int duplicate = 0;
      for (size_t k = 0; k < count && !duplicate; k++) {
        duplicate = !strcmp(names[k], entry->d_name);
      }
      if (!duplicate) {
        names = realloc(names, (count + 1) * sizeof *names);
        names[count++] = strdup(entry->d_name);
      }
    }
    closedir(dir);
  }
  qsort(names, count, sizeof *names, compare_names);
  for (size_t k = 0; k < count; k++) {
    zx_table_set(r, items, zx_number((double)k + 1), love_text(r, names[k]));
    free(names[k]);
  }
  free(names);
  free(name);
  r->roots = roots.parent;
  return items;
}

static ZxValue lines_step(ZxRuntime *r, ZxValue self, const ZxValue *args, size_t n) {
  (void)args;
  (void)n;
  ZxValue text = self.heap->items[0];
  size_t at = (size_t)self.heap->items[1].number;
  size_t length = text.heap->length;
  if (at >= length) {
    return zx_void();
  }
  size_t end = at;
  while (end < length && text.heap->text[end] != '\n') {
    end++;
  }
  size_t stop = end > at && text.heap->text[end - 1] == '\r' ? end - 1 : end;
  char *line = malloc(stop - at + 1);
  for (size_t i = at; i < stop; i++) {
    line[i - at] = (char)text.heap->text[i];
  }
  ZxValue result = zx_lua_string(r, line, stop - at);
  free(line);
  self.heap->items[1] = zx_number((double)end + 1);
  return result;
}

LOVE_NATIVE(lines) {
  (void)self;
  char *name = love_string(r, args, n, 0, NULL, "lines");
  size_t length;
  unsigned char *bytes = love_read_file(name, &length);
  if (!bytes) {
    zx_error("Could not open file %s. Does not exist.", name);
  }
  free(name);
  ZxValue state[] = {zx_lua_string(r, (const char *)bytes, length), zx_number(0)};
  free(bytes);
  return zx_native_closure(r, lines_step, state, 2);
}

LOVE_NATIVE(set_identity) {
  (void)self;
  char *name = love_string(r, args, n, 0, NULL, "setIdentity");
  snprintf(identity, sizeof identity, "%s", name);
  save_directory[0] = 0;
  free(name);
  return love_nothing(r);
}

LOVE_NATIVE(get_identity) {
  (void)self;
  (void)args;
  (void)n;
  save_root();
  return love_text(r, identity);
}

LOVE_NATIVE(get_save_directory) {
  (void)self;
  (void)args;
  (void)n;
  return love_text(r, save_root());
}

LOVE_NATIVE(get_source) {
  (void)self;
  (void)args;
  (void)n;
  return love_text(r, zx_app_root);
}

LOVE_NATIVE(get_user_directory) {
  (void)self;
  (void)args;
  (void)n;
  const char *home = getenv("HOME");
  return love_text(r, home ? home : "");
}

LOVE_NATIVE(get_working_directory) {
  (void)self;
  (void)args;
  (void)n;
  char path[4096];
  return love_text(r, getcwd(path, sizeof path) ? path : "");
}

LOVE_NATIVE(is_fused) {
  (void)r;
  (void)self;
  (void)args;
  (void)n;
  return zx_boolean(0);
}

const LoveFunction love_filesystem_functions[] = {
    {"filesystem", "read", read_file},
    {"filesystem", "write", write_whole},
    {"filesystem", "append", append},
    {"filesystem", "getInfo", get_info},
    {"filesystem", "exists", exists},
    {"filesystem", "createDirectory", create_directory},
    {"filesystem", "remove", remove_file},
    {"filesystem", "getDirectoryItems", get_directory_items},
    {"filesystem", "lines", lines},
    {"filesystem", "setIdentity", set_identity},
    {"filesystem", "getIdentity", get_identity},
    {"filesystem", "getSaveDirectory", get_save_directory},
    {"filesystem", "getSource", get_source},
    {"filesystem", "getSourceBaseDirectory", get_source},
    {"filesystem", "getUserDirectory", get_user_directory},
    {"filesystem", "getWorkingDirectory", get_working_directory},
    {"filesystem", "isFused", is_fused},
    {NULL, NULL, NULL}};
