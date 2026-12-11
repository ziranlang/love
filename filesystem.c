#include "love.h"

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

#ifndef __ANDROID__
#include "fused.h"
#endif

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

/* Reads look in the save directory first, then in the game's folder, like
   LÖVE. Writes go to the save directory, ~/.local/share/love/<identity>. */

extern const char zx_app_root[];

static char identity[256], save_directory[4096];

#ifndef __ANDROID__
static int fused_path(char path[PATH_MAX]) {
  if (!love_fused()) {
    return 0;
  }
  ssize_t length = readlink("/proc/self/exe", path, PATH_MAX - 1);
  if (length <= 0 || length == PATH_MAX - 1) {
    return 0;
  }
  path[length] = 0;
  return 1;
}
#endif

enum { MAX_DIRECTORY_MOUNTS = 16 };

static struct {
  char directory[PATH_MAX];
  char point[PATH_MAX];
  int append;
} mounts[MAX_DIRECTORY_MOUNTS];

static size_t mount_count;

static const char *app_data(void) {
  static char directory[4096];
  const char *data = getenv("XDG_DATA_HOME");
  if (data && *data) {
    return data;
  }
  const char *home = getenv("HOME");
  snprintf(directory, sizeof directory, "%s/.local/share", home ? home : ".");
  return directory;
}

const char *love_source_directory(void) {
  return zx_app_root;
}

static int safe(const char *path) {
  if (!*path || path[0] == '/' || strstr(path, "..") || strchr(path, '\\')) {
    return 0;
  }
  return 1;
}

enum { GUEST_FILE_LIMIT = 64 * 1024 * 1024 };

/* Opens PATH beneath the folder descriptor FOLDER one name at a time,
   following no links, so nothing outside FOLDER can be reached. */
static int guest_open(int folder, const char *path) {
  char name[PATH_MAX];
  int at = folder;
  const char *part = path;
  for (;;) {
    const char *slash = strchr(part, '/');
    size_t length = slash ? (size_t)(slash - part) : strlen(part);
    if (length >= sizeof name) {
      break;
    }
    memcpy(name, part, length);
    name[length] = 0;
    if (!slash) {
      struct stat entry;
      int fd = length && !fstatat(at, name, &entry, AT_SYMLINK_NOFOLLOW) &&
                       S_ISREG(entry.st_mode)
                   ? openat(at, name,
                            O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_NOCTTY | O_CLOEXEC)
                   : -1;
      if (at != folder) {
        close(at);
      }
      return fd;
    }
    if (length && strcmp(name, ".") && strcmp(name, "..")) {
      int next = openat(at, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
      if (at != folder) {
        close(at);
      }
      if (next < 0) {
        return -1;
      }
      at = next;
    }
    part = slash + 1;
  }
  if (at != folder) {
    close(at);
  }
  return -1;
}

/* A guest reads regular files beneath the folder its image came from, at
   most GUEST_FILE_LIMIT bytes, checked and read through one descriptor. */
static unsigned char *guest_read(ZxRuntime *r, const char *path, size_t *length) {
  if (!r->guest_folder || !safe(path)) {
    return NULL;
  }
  int fd = guest_open(*r->guest_folder, path);
  if (fd < 0) {
    return NULL;
  }
  struct stat status;
  if (fstat(fd, &status) || !S_ISREG(status.st_mode) ||
      status.st_size > GUEST_FILE_LIMIT) {
    close(fd);
    return NULL;
  }
  size_t size = (size_t)status.st_size, used = 0;
  unsigned char *bytes = malloc(size + 1);
  while (bytes) {
    ssize_t count = read(fd, bytes + used, size + 1 - used);
    if (count < 0 && errno == EINTR) {
      continue;
    }
    if (count <= 0 || (used += (size_t)count) > size) {
      break;
    }
  }
  close(fd);
  if (!bytes || used != size) {
    free(bytes);
    return NULL;
  }
  if (length) {
    *length = size;
  }
  return bytes;
}

unsigned char *love_read_for(ZxRuntime *r, const char *path, size_t *length) {
  return love_guest(r) ? guest_read(r, path, length) : love_read_file(path, length);
}

#ifdef __EMSCRIPTEN__
EM_JS_DEPS(love_fs_dependencies, "$UTF8ToString");

/* Set once the save directory is mounted on IDBFS and its persisted
   contents have loaded; reads may then trust what they see. */
static int save_hydrated;

/* clang-format off */
EM_ASYNC_JS(int, browser_save_mount, (const char *path), {
  try {
    const mounted = UTF8ToString(path);
    FS.mkdirTree(mounted);
    FS.mount(IDBFS, {}, mounted);
    await new Promise((resolve) => FS.syncfs(true, () => resolve()));
    return 1;
  } catch (error) {
    console.warn('love save mount failed', error);
    return 0;
  }
});
/* clang-format on */
#endif

static const char *save_root(void) {
  if (!identity[0]) {
    const char *base = strrchr(zx_app_root, '/');
    snprintf(identity, sizeof identity, "%s",
             love_settings.identity[0] ? love_settings.identity
             : base && base[1]         ? base + 1
                                       : "game");
  }
  if (!save_directory[0]) {
#ifdef __EMSCRIPTEN__
    /* The save directory lives on IDBFS so flush() can commit it to the
       browser database; games keep working in memory when storage is
       blocked, and flush() then reports that commits fail. */
    if (browser_save_mount("/ziran-save")) {
      save_hydrated = 1;
      snprintf(save_directory, sizeof save_directory, "/ziran-save/love/%s", identity);
    } else {
      snprintf(save_directory, sizeof save_directory, "/ziran-mem/love/%s", identity);
    }
#else
    snprintf(save_directory, sizeof save_directory, "%s/love/%s", app_data(), identity);
#endif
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

static int search_path(size_t index, const char *path, char out[PATH_MAX]) {
#ifndef __ANDROID__
  if (index == mount_count + 1 && love_fused()) {
    return 0;
  }
#else
  /* The game's own files are APK assets, read after the save directory. */
  if (index == mount_count + 1) {
    return 0;
  }
#endif
  if (index == mount_count || index == mount_count + 1) {
    const char *base = index == mount_count ? save_root() : zx_app_root;
    full_path(out, PATH_MAX, base, path);
    return 1;
  }
  size_t mount = index < mount_count ? index : index - mount_count - 2;
  if (mounts[mount].append != (index >= mount_count + 2)) {
    return 0;
  }
  const char *base = mounts[mount].directory;
  const char *point = mounts[mount].point;
  size_t prefix = strlen(point);
  if (prefix &&
      (strncmp(path, point, prefix) || (path[prefix] && path[prefix] != '/'))) {
    return 0;
  }
  const char *relative = path + prefix;
  char joined[PATH_MAX];
  int length = snprintf(joined, sizeof joined, "%s/%s", base, relative);
  if (length < 0 || (size_t)length >= sizeof joined || !realpath(joined, out)) {
    return 0;
  }
  size_t base_length = strlen(base);
  return !strncmp(out, base, base_length) &&
         (base_length == 1 || out[base_length] == 0 || out[base_length] == '/');
}

unsigned char *love_read_file(const char *path, size_t *length) {
  if (!safe(path)) {
    return NULL;
  }
  for (size_t i = 0; i < mount_count * 2 + 2; i++) {
    char full[PATH_MAX];
    unsigned char *bytes = NULL;
#ifndef __ANDROID__
    if (i == mount_count + 1 && love_fused()) {
      bytes = love_fused_read(path, length);
    }
#endif
    if (search_path(i, path, full)) {
      bytes = read_whole(full, length);
    }
    if (bytes) {
      return bytes;
    }
  }
#ifdef __ANDROID__
  /* Games packaged in the APK are not on the filesystem. */
  {
    size_t asset_length = 0;
    unsigned char *bytes = love_android_asset_read(path, &asset_length);
    if (bytes) {
      if (length) {
        *length = asset_length;
      }
      return bytes;
    }
  }
#endif
  return NULL;
}

static int locate(const char *path, char *out, size_t size, struct stat *status) {
  if (!strcmp(path, "/")) {
    path = "";
  }
  if (*path && !safe(path)) {
    return 0;
  }
  for (size_t i = 0; i < mount_count * 2 + 2; i++) {
    char full[PATH_MAX];
#ifndef __ANDROID__
    if (i == mount_count + 1 && love_fused_stat(path, status)) {
      snprintf(out, size, "fused:%s", path);
      return 1;
    }
#endif
    if (search_path(i, path, full) && !stat(full, status)) {
      snprintf(out, size, "%s", full);
      return 1;
    }
  }
#ifdef __ANDROID__
  size_t asset_size;
  if (love_android_asset_info(path, &asset_size)) {
    memset(status, 0, sizeof *status);
    status->st_size = (off_t)asset_size;
    status->st_mode = S_IFREG;
    snprintf(out, size, "asset:%s", path);
    return 1;
  }
#endif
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

LOVE_NATIVE(is_directory) {
  (void)self;
  char *name = love_string(r, args, n, 0, NULL, "isDirectory");
  char full[4096];
  struct stat status;
  int found = locate(name, full, sizeof full, &status) && S_ISDIR(status.st_mode);
  free(name);
  return zx_boolean(found);
}

LOVE_NATIVE(is_file) {
  (void)self;
  char *name = love_string(r, args, n, 0, NULL, "isFile");
  char full[4096];
  struct stat status;
  int found = locate(name, full, sizeof full, &status) && S_ISREG(status.st_mode);
  free(name);
  return zx_boolean(found);
}

/* getRealDirectory reports where the search found the path. Bundle reads
   keep their fused/asset prefix so callers can tell them apart. */
LOVE_NATIVE(get_real_directory) {
  (void)self;
  char *name = love_string(r, args, n, 0, NULL, "getRealDirectory");
  char full[4096];
  struct stat status;
  int found = locate(name, full, sizeof full, &status);
  free(name);
  if (!found) {
    zx_error("could not find the real directory");
  }
  if (!strncmp(full, "fused:", 6) || !strncmp(full, "asset:", 6)) {
    /* Bundle entries live inside the executable or APK, not on disk. */
    char *colon = strchr(full, ':');
    char *slash = strrchr(colon, '/');
    if (slash && slash > colon) {
      *slash = 0;
    } else {
      colon[1] = 0;
    }
    return love_text(r, full);
  }
  char *slash = strrchr(full, '/');
  if (slash == full) {
    return love_text(r, "/");
  }
  if (slash) {
    *slash = 0;
  }
  return love_text(r, full);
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

#ifdef __EMSCRIPTEN__
/* clang-format off */
EM_ASYNC_JS(int, browser_save_commit, (), {
  return new Promise((resolve) => {
    FS.syncfs(false, (error) => resolve(error ? 0 : 1));
  });
});
/* clang-format on */
#endif

#ifndef __EMSCRIPTEN__
/* Native writes are already closed; durability means fsyncing every file
   below the save root and the directories that hold them. */
static int sync_tree(const char *path, int depth) {
  if (depth > 8) {
    return 0;
  }
  DIR *directory = opendir(path);
  if (!directory) {
    return 0;
  }
  struct dirent *entry;
  int ok = 1;
  while (ok && (entry = readdir(directory))) {
    if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, "..")) {
      continue;
    }
    char full[4096];
    if ((size_t)snprintf(full, sizeof full, "%s/%s", path, entry->d_name) >=
        sizeof full) {
      ok = 0;
      break;
    }
    struct stat status;
    if (lstat(full, &status) || S_ISLNK(status.st_mode)) {
      continue;
    }
    if (S_ISDIR(status.st_mode)) {
      ok = sync_tree(full, depth + 1);
    } else if (S_ISREG(status.st_mode)) {
      int file = open(full, O_RDONLY);
      ok = file >= 0 && fsync(file) == 0;
      if (file >= 0) {
        close(file);
      }
    }
  }
  closedir(directory);
  if (ok) {
    int handle = open(path, O_RDONLY | O_DIRECTORY);
    ok = handle >= 0 && fsync(handle) == 0;
    if (handle >= 0) {
      close(handle);
    }
  }
  return ok;
}
#endif

/* flush() returns true only after the storage layer proves the save
   directory is durable: the browser IndexedDB commit or native fsync of
   the save tree. The commit refuses to run before hydration so an empty
   in-memory view can never overwrite persisted records. */
LOVE_NATIVE(fs_flush) {
  (void)self;
  (void)args;
  (void)n;
  save_root();
#ifdef __EMSCRIPTEN__
  int ok = save_hydrated && browser_save_commit();
#else
  int ok = sync_tree(save_root(), 0);
#endif
  return zx_boolean(ok);
}

/* Hydration status: on desktops the filesystem is always current; in the
   browser reads may only trust persisted data after the IDBFS load, and
   it never completes when browser storage is blocked. */
LOVE_NATIVE(fs_is_ready) {
  (void)r;
  (void)self;
  (void)args;
  (void)n;
  save_root();
#ifdef __EMSCRIPTEN__
  return zx_boolean(save_hydrated);
#else
  return zx_boolean(1);
#endif
}

/* A record is missing only when reads are trustworthy and the search
   still finds nothing; not-ready storage answers false so callers cannot
   confuse an unloaded database with an absent record. */
LOVE_NATIVE(fs_is_missing) {
  (void)self;
  char *name = love_string(r, args, n, 0, NULL, "isMissing");
  char full[4096];
  struct stat status;
  int ready;
#ifdef __EMSCRIPTEN__
  save_root();
  ready = save_hydrated;
#else
  ready = 1;
#endif
  int found = ready && locate(name, full, sizeof full, &status);
  free(name);
  return zx_boolean(ready && !found);
}

static int compare_names(const void *a, const void *b) {
  return strcmp(*(char *const *)a, *(char *const *)b);
}

typedef struct {
  char **names;
  size_t count;
} DirectoryItems;

static void add_item(void *opaque, const char *name, size_t length) {
  DirectoryItems *items = opaque;
  if (!length || name[0] == '.') {
    return;
  }
  for (size_t i = 0; i < items->count; i++) {
    if (strlen(items->names[i]) == length && !memcmp(items->names[i], name, length)) {
      return;
    }
  }
  char **grown = realloc(items->names, (items->count + 1) * sizeof *grown);
  if (grown) {
    items->names = grown;
    char *copy = strndup(name, length);
    if (copy) {
      items->names[items->count++] = copy;
    }
  }
}

LOVE_NATIVE(get_directory_items) {
  (void)self;
  char *name = love_string(r, args, n, 0, NULL, "getDirectoryItems");
  ZxValue items = zx_table(r, 16, 0);
  ZxRoots roots = {r->roots, &items, 1};
  r->roots = &roots;
  DirectoryItems list = {0};
  const char *path = strcmp(name, "/") ? name : "";
  for (size_t i = 0; (!*path || safe(path)) && i < mount_count * 2 + 2; i++) {
    char full[PATH_MAX];
#ifndef __ANDROID__
    if (i == mount_count + 1) {
      love_fused_items(path, add_item, &list);
    }
#endif
    DIR *dir = search_path(i, path, full) ? opendir(full) : NULL;
    if (!dir) {
      continue;
    }
    struct dirent *entry;
    while ((entry = readdir(dir))) {
      add_item(&list, entry->d_name, strlen(entry->d_name));
    }
    closedir(dir);
  }
#ifdef __ANDROID__
  size_t asset_count = 0;
  char **asset_names = love_android_asset_items(path, &asset_count);
  for (size_t k = 0; k < asset_count; k++) {
    add_item(&list, asset_names[k], strlen(asset_names[k]));
    free(asset_names[k]);
  }
  free(asset_names);
#endif
  qsort(list.names, list.count, sizeof *list.names, compare_names);
  for (size_t k = 0; k < list.count; k++) {
    zx_table_set(r, items, zx_number((double)k + 1), love_text(r, list.names[k]));
    free(list.names[k]);
  }
  free(list.names);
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
#ifndef __ANDROID__
  char path[PATH_MAX];
  if (fused_path(path)) {
    return love_text(r, path);
  }
#endif
  return love_text(r, zx_app_root);
}

LOVE_NATIVE(get_source_base_directory) {
  (void)self;
  (void)args;
  (void)n;
#ifndef __ANDROID__
  char path[PATH_MAX];
  if (fused_path(path)) {
    char *slash = strrchr(path, '/');
    if (slash) {
      slash[slash == path ? 1 : 0] = 0;
      return love_text(r, path);
    }
  }
#endif
  return love_text(r, zx_app_root);
}

LOVE_NATIVE(get_user_directory) {
  (void)self;
  (void)args;
  (void)n;
  const char *home = getenv("HOME");
  return love_text(r, home ? home : "");
}

LOVE_NATIVE(get_appdata_directory) {
  (void)self;
  (void)args;
  (void)n;
  return love_text(r, app_data());
}

LOVE_NATIVE(mount_full_path) {
  (void)self;
  char *path = love_string(r, args, n, 0, NULL, "mountFullPath");
  char *point = love_string(r, args, n, 1, NULL, "mountFullPath");
  ZxValue permission = love_argument(args, n, 2);
  char *mode = love_is_nil(permission)
                   ? NULL
                   : love_string(r, args, n, 2, NULL, "mountFullPath");
  char resolved[PATH_MAX];
  const char *target = strcmp(point, "/") ? point : "";
  size_t target_length = strlen(target);
  struct stat status;
  int ok = (!mode || !strcmp(mode, "read")) && (!*target || safe(target)) &&
           target_length < PATH_MAX &&
           (!target_length || target[target_length - 1] != '/') &&
           mount_count < MAX_DIRECTORY_MOUNTS && path[0] == '/' &&
           realpath(path, resolved) && !stat(resolved, &status) &&
           S_ISDIR(status.st_mode);
  for (size_t i = 0; ok && i < mount_count; i++) {
    if (!strcmp(mounts[i].directory, resolved)) {
      ok = 0;
    }
  }
  if (ok) {
    strcpy(mounts[mount_count].directory, resolved);
    strcpy(mounts[mount_count].point, target);
    mounts[mount_count].append = love_boolean(args, n, 3, 0);
    mount_count++;
  }
  free(path);
  free(point);
  free(mode);
  return zx_boolean(ok);
}

LOVE_NATIVE(unmount_full_path) {
  (void)self;
  char *path = love_string(r, args, n, 0, NULL, "unmountFullPath");
  char resolved[PATH_MAX];
  int ok = realpath(path, resolved) != NULL;
  const char *directory = ok ? resolved : path;
  for (size_t i = 0; i < mount_count; i++) {
    if (!strcmp(mounts[i].directory, directory)) {
      memmove(&mounts[i], &mounts[i + 1], (mount_count - i - 1) * sizeof mounts[0]);
      mount_count--;
      free(path);
      return zx_boolean(1);
    }
  }
  free(path);
  return zx_boolean(0);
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
#ifdef __ANDROID__
  return zx_boolean(0);
#else
  return zx_boolean(love_fused());
#endif
}

const LoveFunction love_filesystem_functions[] = {
    {"filesystem", "read", read_file},
    {"filesystem", "write", write_whole},
    {"filesystem", "append", append},
    {"filesystem", "getInfo", get_info},
    {"filesystem", "exists", exists},
    {"filesystem", "isDirectory", is_directory},
    {"filesystem", "isFile", is_file},
    {"filesystem", "getRealDirectory", get_real_directory},
    {"filesystem", "createDirectory", create_directory},
    {"filesystem", "remove", remove_file},
    {"filesystem", "getDirectoryItems", get_directory_items},
    {"filesystem", "lines", lines},
    {"filesystem", "setIdentity", set_identity},
    {"filesystem", "getIdentity", get_identity},
    {"filesystem", "getSaveDirectory", get_save_directory},
    {"filesystem", "flush", fs_flush},
    {"filesystem", "isReady", fs_is_ready},
    {"filesystem", "isMissing", fs_is_missing},
    {"filesystem", "getSource", get_source},
    {"filesystem", "getSourceBaseDirectory", get_source_base_directory},
    {"filesystem", "getUserDirectory", get_user_directory},
    {"filesystem", "getAppdataDirectory", get_appdata_directory},
    {"filesystem", "mountFullPath", mount_full_path},
    {"filesystem", "unmountFullPath", unmount_full_path},
    {"filesystem", "getWorkingDirectory", get_working_directory},
    {"filesystem", "isFused", is_fused},
    {NULL, NULL, NULL}};
