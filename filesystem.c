#include "love.h"
#include "file.h"
#include "../zip/archive.h"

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
#if !defined(_WIN32) && !defined(__ANDROID__) && !defined(__EMSCRIPTEN__)
#include <sys/file.h>
#endif
#include <unistd.h>

#ifdef _WIN32
#include "platform/windows/host.h"
#include <direct.h>
#include <io.h>

static FILE *path_open(const char *path, const char *mode) {
  WCHAR *wide = zx_windows_wide(path);
  WCHAR *access = zx_windows_wide(mode);
  FILE *file = wide && access ? _wfopen(wide, access) : NULL;
  free(access);
  free(wide);
  return file;
}

static int path_stat(const char *path, struct stat *status) {
  WCHAR *wide = zx_windows_wide(path);
  struct _stat info;
  int result = wide ? _wstat(wide, &info) : -1;
  free(wide);
  if (result == 0) {
    memset(status, 0, sizeof *status);
    status->st_mode = info.st_mode;
    status->st_size = info.st_size;
    status->st_mtime = info.st_mtime;
  }
  return result;
}

static int path_remove(const char *path) {
  WCHAR *wide = zx_windows_wide(path);
  int result = wide ? _wremove(wide) : -1;
  free(wide);
  return result;
}

static void path_mkdir(const char *path) {
  WCHAR *wide = zx_windows_wide(path);
  if (wide) {
    _wmkdir(wide);
    free(wide);
  }
}

static char *path_canonical(const char *path, char out[PATH_MAX]) {
  char *resolved = zx_windows_canonical_path(path);
  size_t length = resolved ? strlen(resolved) : PATH_MAX;
  if (length < PATH_MAX) {
    memcpy(out, resolved, length + 1);
  }
  free(resolved);
  return length < PATH_MAX ? out : NULL;
}

static int absolute(const char *path) {
  return (path[0] && path[1] == ':' && (path[2] == '/' || path[2] == '\\')) ||
         (path[0] == '/' && path[1] == '/') || (path[0] == '\\' && path[1] == '\\');
}

static char *from_wide_path(const WCHAR *wide) {
  char *path = zx_windows_utf8(wide);
  for (char *p = path; p && *p; p++) {
    if (*p == '\\') {
      *p = '/';
    }
  }
  return path;
}
#else
#define path_open fopen
#define path_stat stat
#define path_remove remove
#define path_canonical realpath

static void path_mkdir(const char *path) {
  mkdir(path, 0755);
}

static int absolute(const char *path) {
  return path[0] == '/';
}
#endif

/* Reads look in the save directory first, then in the game's folder, like
   LÖVE. Writes go to the save directory, ~/.local/share/love/<identity>. */

extern const char zx_app_root[];

static char identity[256], save_directory[4096];
#ifdef _WIN32
static HANDLE profile_lock = INVALID_HANDLE_VALUE;
static char profile_lock_path[sizeof save_directory + sizeof "/.profile.lock"];
#endif

#ifndef __ANDROID__
static int fused_path(char path[PATH_MAX]) {
  if (!love_fused()) {
    return 0;
  }
#ifdef _WIN32
  return zx_windows_executable(path, PATH_MAX);
#else
  ssize_t length = readlink("/proc/self/exe", path, PATH_MAX - 1);
  if (length <= 0 || length == PATH_MAX - 1) {
    return 0;
  }
  path[length] = 0;
  return 1;
#endif
}
#endif

enum { MAX_DIRECTORY_MOUNTS = 16 };

static int symlinks_enabled;
static char source_override[PATH_MAX];

typedef struct {
  ZiranZipArchive archive;
  unsigned char *bytes;
  char key[PATH_MAX];
  char directory[PATH_MAX];
  char point[PATH_MAX];
  int append;
} Mount;

static Mount mounts[MAX_DIRECTORY_MOUNTS];

static size_t mount_count;

static const char *app_data(void) {
  static char directory[4096];
#ifdef _WIN32
  if (!directory[0]) {
    char *path = zx_windows_appdata();
    if (!path || strlen(path) >= sizeof directory) {
      free(path);
      zx_error("love: cannot find the Windows application data directory");
    }
    strcpy(directory, path);
    free(path);
  }
#else
  const char *data = getenv("XDG_DATA_HOME");
  if (data && *data) {
    return data;
  }
  const char *home = getenv("HOME");
  snprintf(directory, sizeof directory, "%s/.local/share", home ? home : ".");
#endif
  return directory;
}

const char *love_source_directory(void) {
  if (source_override[0]) {
    return source_override;
  }
#ifdef _WIN32
  static char source[4096];
  if (!source[0]) {
    if (!zx_windows_executable(source, sizeof source)) {
      zx_error("love: cannot find the Windows executable directory");
    }
    char *slash = strrchr(source, '/');
    if (slash) {
      *slash = 0;
    }
  }
  return source;
#else
  return zx_app_root;
#endif
}

static int safe(const char *path) {
#ifdef _WIN32
  if (strchr(path, ':')) {
    return 0;
  }
#endif
  if (!*path || path[0] == '/' || strstr(path, "..") || strchr(path, '\\')) {
    return 0;
  }
  return 1;
}

enum { GUEST_FILE_LIMIT = 64 * 1024 * 1024 };

/* Opens PATH beneath the folder descriptor FOLDER one name at a time,
   following no links, so nothing outside FOLDER can be reached. */
#ifndef _WIN32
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
#endif

/* A guest reads regular files beneath the folder its image came from, at
   most GUEST_FILE_LIMIT bytes, checked and read through one descriptor. */
static unsigned char *guest_read(ZxRuntime *r, const char *path, size_t *length) {
  if (!r->guest_folder || !safe(path)) {
    return NULL;
  }
#ifdef _WIN32
  FILE *file = zx_windows_open_beneath(*r->guest_folder, path);
  int fd = file ? fileno(file) : -1;
#else
  int fd = guest_open(*r->guest_folder, path);
  FILE *file = fd >= 0 ? fdopen(fd, "rb") : NULL;
  if (!file && fd >= 0) {
    close(fd);
  }
#endif
  if (!file) {
    return NULL;
  }
  struct stat status;
  if (fstat(fd, &status) || !S_ISREG(status.st_mode) ||
      status.st_size > GUEST_FILE_LIMIT) {
    fclose(file);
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
  fclose(file);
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

#ifdef LOVE_CANNOT_WAIT
/* The page loads the saves before it starts the program. After that it stores
   changes while the game goes on. The script writes these. */
static struct {
  int loaded;   /* reads may trust what they see */
  int accepted; /* the browser stored the last changes it was given */
  int storing, again;
  int changed; /* something was written since */
} save;

/* clang-format off */
EM_JS(void, browser_save_load, (const char *path, int *state), {
  const mounted = UTF8ToString(path);
  const at = state / 4;
  Module.zxBeforeStart.push(new Promise((resolve) => {
    FS.mkdirTree(mounted);
    FS.mount(IDBFS, {}, mounted);
    FS.syncfs(true, () => {
      HEAP32[at] = 1;
      FS.syncfs(false, (error) => {
        HEAP32[at + 1] = error ? 0 : 1;
        resolve();
      });
    });
  }).catch((error) => console.warn('love save mount failed', error)));
});

EM_JS(void, browser_save_store, (int *state), {
  const [accepted, storing, again, changed] = [1, 2, 3, 4].map((i) => state / 4 + i);
  const store = () => {
    HEAP32[storing] = 1;
    HEAP32[again] = HEAP32[changed] = 0;
    FS.syncfs(false, (error) => {
      HEAP32[accepted] = error ? 0 : 1;
      HEAP32[storing] = 0;
      if (error) HEAP32[changed] = 1;
      else if (HEAP32[again]) store();
    });
  };
  store();
});
/* clang-format on */

void love_save_load(void) {
  browser_save_load("/ziran-save", &save.loaded);
}

void love_save_changed(void) {
  save.changed = 1;
}

static int store_changes(void) {
  if (save.changed && save.storing) {
    save.again = 1;
  } else if (save.changed) {
    browser_save_store(&save.loaded);
  }
  return save.accepted;
}
#else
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
#endif

static const char *save_root(void) {
  if (!identity[0]) {
    const char *base = strrchr(love_source_directory(), '/');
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
#ifdef LOVE_CANNOT_WAIT
    int loaded = save.loaded;
#else
    int loaded = save_hydrated = save_hydrated || browser_save_mount("/ziran-save");
#endif
    if (loaded) {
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
      path_mkdir(partial);
      *p = '/';
    }
  }
  path_mkdir(partial);
}

#if !defined(__ANDROID__) && !defined(__EMSCRIPTEN__)
int love_lock_save_directory(void) {
  const char *root = save_root();
  char path[sizeof save_directory + sizeof "/.profile.lock"];
  snprintf(path, sizeof path, "%s/.profile.lock", root);
  make_directories(root);
#ifdef _WIN32
  WCHAR *wide = zx_windows_wide(path);
  HANDLE lock = wide ? CreateFileW(wide, GENERIC_READ | GENERIC_WRITE, 0, NULL,
                                   OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL)
                     : INVALID_HANDLE_VALUE;
  free(wide);
  if (lock != INVALID_HANDLE_VALUE) {
    /* Retain the exclusive handle so flush can sync this file without reopening it. */
    profile_lock = lock;
    memcpy(profile_lock_path, path, strlen(path) + 1);
  }
  /* The operating system releases the open handle when the process exits. */
  return lock != INVALID_HANDLE_VALUE;
#else
  int lock = open(path, O_RDWR | O_CREAT | O_CLOEXEC, 0600);
  if (lock < 0) {
    return 0;
  }
  if (flock(lock, LOCK_EX | LOCK_NB) == 0) {
    /* Keep the inode and descriptor for the lifetime of the process. */
    return 1;
  }
  close(lock);
  return 0;
#endif
}
#endif

static void full_path(char *out, size_t size, const char *root, const char *path) {
  snprintf(out, size, "%s/%s", root, path);
}

#ifdef __EMSCRIPTEN__
/* The C library learns of a missing file from a JavaScript exception and walks the
   whole path again for each part of it, which takes far longer than this one walk.
   Games ask for files they have not saved yet all the time. Links and parent folders
   are left to the C library: the answer is then neither found nor missing. */
enum { BROWSER_PATH_UNKNOWN, BROWSER_PATH_MISSING, BROWSER_PATH_FOUND };

/* clang-format off */
EM_JS(int, browser_path, (const char *path), {
  let node = FS.root;
  for (const name of UTF8ToString(path).split('/')) {
    if (name === '..') return 0;
    if (!name || name === '.') continue;
    if (node.mounted) node = node.mounted.root;
    if (!FS.isDir(node.mode)) return FS.isLink(node.mode) ? 0 : 1;
    if (!Object.prototype.hasOwnProperty.call(node.contents, name)) return 1;
    node = node.contents[name];
    if (FS.isLink(node.mode)) return 0;
  }
  return 2;
});
/* clang-format on */
#define browser_path_missing(path) (browser_path(path) == BROWSER_PATH_MISSING)
#else
#define browser_path_missing(path) 0
#endif

static unsigned char *read_whole(const char *path, size_t *length) {
  if (browser_path_missing(path)) {
    return NULL;
  }
  FILE *file = path_open(path, "rb");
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

static Mount *archive_path(size_t index, const char *path, const char **relative) {
  if (index == mount_count || index == mount_count + 1) {
    return NULL;
  }
  int append = index > mount_count;
  Mount *m = mounts + (append ? index - mount_count - 2 : index);
  if (!m->bytes || m->append != append) {
    return NULL;
  }
  size_t n = strlen(m->point);
  if (n && (strncmp(path, m->point, n) || (path[n] && path[n] != '/'))) {
    return NULL;
  }
  *relative = path + n;
  if (**relative == '/') {
    (*relative)++;
  }
  return m;
}

static int archive_lookup(Mount *m, const char *relative, struct stat *status,
                          size_t *entry) {
  size_t n = strlen(relative);
  memset(status, 0, sizeof *status);
  status->st_mode = S_IFDIR;
  if (!n) {
    return 1;
  }
  for (size_t i = 0; i < m->archive.count; i++) {
    ZiranZipEntry *e = m->archive.entries + i;
    if (strncmp(e->name, relative, n)) {
      continue;
    }
    if (e->name[n] == '/') {
      return 1;
    }
    if (!e->name[n]) {
      *entry = i;
      status->st_mode = e->directory ? S_IFDIR : S_IFREG;
      status->st_size = e->size;
      return 1;
    }
  }
  return 0;
}

static int allow_links(const char *base, const char *path) {
#ifndef _WIN32
  if (!symlinks_enabled) {
    char full[PATH_MAX];
    int n = snprintf(full, sizeof full, "%s/%s", base, path);
    if (n < 0 || (size_t)n >= sizeof full) {
      return 0;
    }
#ifdef __EMSCRIPTEN__
    if (browser_path(full) != BROWSER_PATH_UNKNOWN) {
      return 1;
    }
#endif
    for (char *at = full + strlen(base) + 1;; at++) {
      if (*at && *at != '/') {
        continue;
      }
      char saved = *at;
      *at = 0;
      struct stat st;
      int link = !lstat(full, &st) && S_ISLNK(st.st_mode);
      *at = saved;
      if (link) {
        return 0;
      }
      if (!saved) {
        break;
      }
    }
  }
#else
  (void)base;
  (void)path;
#endif
  return 1;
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
    const char *base = index == mount_count ? save_root() : love_source_directory();
    if (!allow_links(base, path)) {
      return 0;
    }
    full_path(out, PATH_MAX, base, path);
    return 1;
  }
  size_t mount = index < mount_count ? index : index - mount_count - 2;
  if (mounts[mount].bytes || mounts[mount].append != (index >= mount_count + 2)) {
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
  if (!allow_links(base, relative)) {
    return 0;
  }
  char joined[PATH_MAX];
  int length = snprintf(joined, sizeof joined, "%s/%s", base, relative);
  if (length < 0 || (size_t)length >= sizeof joined || !path_canonical(joined, out)) {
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
    const char *relative;
    Mount *m = archive_path(i, path, &relative);
    if (m) {
      size_t entry = 0;
      struct stat st;
      if (archive_lookup(m, relative, &st, &entry) && S_ISREG(st.st_mode)) {
        if (length) {
          *length = st.st_size;
        }
        return ziran_zip_read(&m->archive, entry);
      }
      continue;
    }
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

static int locate_in(const char *path, char *out, size_t size, struct stat *status,
                     const char **directory) {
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
      if (directory) {
        *directory = "fused:";
      }
      snprintf(out, size, "fused:%s", path);
      return 1;
    }
#endif
    const char *relative;
    Mount *m = archive_path(i, path, &relative);
    size_t entry;
    if (m && archive_lookup(m, relative, status, &entry)) {
      if (directory) {
        *directory = m->key;
      }
      snprintf(out, size, "zip:%s", path);
      return 1;
    }
    if (search_path(i, path, full) && !browser_path_missing(full) &&
        !path_stat(full, status)) {
      if (directory) {
        if (i == mount_count || i == mount_count + 1) {
          *directory = i == mount_count ? save_root() : love_source_directory();
        } else {
          *directory = mounts[i < mount_count ? i : i - mount_count - 2].directory;
        }
      }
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
    if (directory) {
      *directory = "asset:";
    }
    snprintf(out, size, "asset:%s", path);
    return 1;
  }
#endif
  return 0;
}

static int locate(const char *path, char *out, size_t size, struct stat *status) {
  return locate_in(path, out, size, status, NULL);
}

FILE *love_open_read(const char *name, unsigned char **entry, size_t *length) {
  char full[PATH_MAX];
  struct stat status;
  if (!locate(name, full, sizeof full, &status) || !S_ISREG(status.st_mode)) {
    return NULL;
  }
  if (!strncmp(full, "zip:", 4) || !strncmp(full, "fused:", 6) ||
      !strncmp(full, "asset:", 6)) {
    *entry = love_read_file(name, length);
    return NULL;
  }
  return path_open(full, "rb");
}

FILE *love_open_save(const char *name, const char *mode) {
  if (!safe(name)) {
    errno = EINVAL;
    return NULL;
  }
  char full[PATH_MAX];
  int length = snprintf(full, sizeof full, "%s/%s", save_root(), name);
  if (length < 0 || (size_t)length >= sizeof full) {
    errno = ENAMETOOLONG;
    return NULL;
  }
#ifdef LOVE_CANNOT_WAIT
  save.changed = 1;
#endif
  FILE *file = path_open(full, mode);
  char *slash = strrchr(full, '/');
  if (!file && errno == ENOENT && slash) {
    *slash = 0;
    make_directories(full);
    *slash = '/';
    file = path_open(full, mode);
  }
  return file;
}

LOVE_NATIVE(get_info) {
  char *filter = NULL;
  if (love_argument(args, n, 1).type == ZX_STRING) {
    filter = love_string(r, args, n, 1, NULL, "getInfo");
    if (strcmp(filter, "file") && strcmp(filter, "directory") &&
        strcmp(filter, "symlink") && strcmp(filter, "other")) {
      free(filter);
      zx_error("invalid file type in getInfo");
    }
  }
  char *name = love_string(r, args, n, 0, NULL, "getInfo");
  char full[4096];
  struct stat status;
  int found = locate(name, full, sizeof full, &status);
  free(name);
  if (!found) {
    free(filter);
    return zx_void();
  }
#ifndef _WIN32
  if (symlinks_enabled && found) {
    struct stat link;
    if (!lstat(full, &link) && S_ISLNK(link.st_mode)) {
      status = link;
    }
  }
#endif
  const char *type =
#ifndef _WIN32
      S_ISLNK(status.st_mode) ? "symlink" :
#endif
      S_ISDIR(status.st_mode)   ? "directory"
      : S_ISREG(status.st_mode) ? "file"
                                : "other";
  ZxValue info = love_argument(args, n, filter ? 2 : 1);
  int match = !filter || !strcmp(filter, type);
  free(filter);
  if (!match) {
    return zx_void();
  }
  if (!zlua_is_table(info)) {
    info = zlua_table(r, 0, 4);
  }
  zlua_table_set(r, info, love_text(r, "type"), love_text(r, type));
  zlua_table_set(r, info, love_text(r, "size"), zx_number((double)status.st_size));
  zlua_table_set(r, info, love_text(r, "modtime"), zx_number((double)status.st_mtime));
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

/* Expose the search root, even when the virtual name contains subdirectories. */
LOVE_NATIVE(get_real_directory) {
  char *name = love_string(r, args, n, 0, NULL, "getRealDirectory");
  const char *directory = NULL;
  char full[PATH_MAX];
  struct stat status;
  int found = locate_in(name, full, sizeof full, &status, &directory);
  free(name);
  return found ? love_text(r, directory)
               : love_file_error(r, "Could not find the real directory");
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
#ifdef LOVE_CANNOT_WAIT
  save.changed = 1;
#endif
  free(name);
  struct stat status;
  return zx_boolean(!path_stat(full, &status) && S_ISDIR(status.st_mode));
}

LOVE_NATIVE(remove_file) {
  (void)self;
  char *name = love_string(r, args, n, 0, NULL, "remove");
  int ok = 0;
  if (safe(name)) {
    char full[4096];
    full_path(full, sizeof full, save_root(), name);
    ok = path_remove(full) == 0;
#ifdef LOVE_CANNOT_WAIT
    save.changed |= ok;
#endif
  }
  free(name);
  return zx_boolean(ok);
}

#if defined(__EMSCRIPTEN__) && !defined(LOVE_CANNOT_WAIT)
/* clang-format off */
EM_ASYNC_JS(int, browser_save_commit, (), {
  return new Promise((resolve) => {
    FS.syncfs(false, (error) => resolve(error ? 0 : 1));
  });
});
/* clang-format on */
#endif

#ifdef _WIN32
static HANDLE directory_entries(const char *path, WIN32_FIND_DATAW *entry) {
  char pattern[4096];
  int length = snprintf(pattern, sizeof pattern, "%s/*", path);
  WCHAR *wide =
      length > 0 && (size_t)length < sizeof pattern ? zx_windows_wide(pattern) : NULL;
  HANDLE iterator = wide ? FindFirstFileW(wide, entry) : INVALID_HANDLE_VALUE;
  free(wide);
  return iterator;
}

static int sync_tree(const char *path, int depth) {
  if (depth > 8) {
    return 0;
  }
  WIN32_FIND_DATAW item;
  HANDLE iterator = directory_entries(path, &item);
  if (iterator == INVALID_HANDLE_VALUE) {
    return 0;
  }
  int ok = 1;
  do {
    if (!wcscmp(item.cFileName, L".") || !wcscmp(item.cFileName, L"..") ||
        (item.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) {
      continue;
    }
    char *name = zx_windows_utf8(item.cFileName);
    char full[4096];
    int length = name ? snprintf(full, sizeof full, "%s/%s", path, name) : -1;
    free(name);
    if (length < 0 || (size_t)length >= sizeof full) {
      ok = 0;
    } else if (item.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
      ok = sync_tree(full, depth + 1);
    } else if (profile_lock != INVALID_HANDLE_VALUE &&
               !strcmp(full, profile_lock_path)) {
      ok = FlushFileBuffers(profile_lock);
    } else {
      WCHAR *wide = zx_windows_wide(full);
      HANDLE file =
          wide ? CreateFileW(wide, GENERIC_WRITE,
                             FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                             NULL, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, NULL)
               : INVALID_HANDLE_VALUE;
      free(wide);
      ok = file != INVALID_HANDLE_VALUE && FlushFileBuffers(file);
      if (file != INVALID_HANDLE_VALUE) {
        CloseHandle(file);
      }
    }
  } while (ok && FindNextFileW(iterator, &item));
  ok = ok && GetLastError() == ERROR_NO_MORE_FILES;
  FindClose(iterator);
  return ok;
}
#elif !defined(__EMSCRIPTEN__)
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
   in-memory view can never overwrite persisted records. A web build that
   cannot wait starts to store the changes and answers whether the browser
   accepted the ones before. */
LOVE_NATIVE(fs_flush) {
  (void)self;
  (void)args;
  (void)n;
  save_root();
#ifdef LOVE_CANNOT_WAIT
  int ok = save.loaded && store_changes();
#elif defined(__EMSCRIPTEN__)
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
#ifdef LOVE_CANNOT_WAIT
  return zx_boolean(save.loaded);
#elif defined(__EMSCRIPTEN__)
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
#ifdef LOVE_CANNOT_WAIT
  save_root();
  ready = save.loaded;
#elif defined(__EMSCRIPTEN__)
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
    char *copy = malloc(length + 1);
    if (copy) {
      memcpy(copy, name, length);
      copy[length] = 0;
      items->names[items->count++] = copy;
    }
  }
}

LOVE_NATIVE(get_directory_items) {
  (void)self;
  char *name = love_string(r, args, n, 0, NULL, "getDirectoryItems");
  ZxValue items = zlua_table(r, 16, 0);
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
    const char *relative;
    Mount *m = archive_path(i, path, &relative);
    if (m) {
      size_t len = strlen(relative);
      for (size_t j = 0; j < m->archive.count; j++) {
        const char *key = m->archive.entries[j].name;
        if (len && (strncmp(key, relative, len) || key[len] != '/')) {
          continue;
        }
        key += len + (len != 0);
        add_item(&list, key, strcspn(key, "/"));
      }
      continue;
    }
    if (!search_path(i, path, full)) {
      continue;
    }
#ifdef _WIN32
    WIN32_FIND_DATAW entry;
    HANDLE iterator = directory_entries(full, &entry);
    if (iterator != INVALID_HANDLE_VALUE) {
      do {
        char *name = zx_windows_utf8(entry.cFileName);
        if (name) {
          add_item(&list, name, strlen(name));
          free(name);
        }
      } while (FindNextFileW(iterator, &entry));
      FindClose(iterator);
    }
#else
    DIR *dir = opendir(full);
    if (!dir) {
      continue;
    }
    struct dirent *entry;
    while ((entry = readdir(dir))) {
      add_item(&list, entry->d_name, strlen(entry->d_name));
    }
    closedir(dir);
#endif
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
    zlua_table_set(r, items, zx_number((double)k + 1), love_text(r, list.names[k]));
    free(list.names[k]);
  }
  free(list.names);
  free(name);
  r->roots = roots.parent;
  return items;
}

LOVE_NATIVE(set_identity) {
  (void)self;
  char *name = love_string(r, args, n, 0, NULL, "setIdentity");
#if !defined(__ANDROID__) && !defined(__EMSCRIPTEN__)
  if (love_settings.exclusive_save && identity[0] && strcmp(name, identity)) {
    free(name);
    zx_error("love: cannot change an exclusive save directory");
  }
#endif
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
  return love_text(r, love_source_directory());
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
  return love_text(r, love_source_directory());
}

LOVE_NATIVE(get_user_directory) {
  (void)self;
  (void)args;
  (void)n;
#ifdef _WIN32
  const WCHAR *home = _wgetenv(L"USERPROFILE");
  char *path = home ? from_wide_path(home) : NULL;
  ZxValue result = love_text(r, path ? path : "");
  free(path);
  return result;
#else
  const char *home = getenv("HOME");
  return love_text(r, home ? home : "");
#endif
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
           mount_count < MAX_DIRECTORY_MOUNTS && absolute(path) &&
           path_canonical(path, resolved) && !path_stat(resolved, &status) &&
           S_ISDIR(status.st_mode);
  for (size_t i = 0; ok && i < mount_count; i++) {
    if (!strcmp(mounts[i].directory, resolved)) {
      ok = 0;
    }
  }
  if (ok) {
    mounts[mount_count] = (Mount){0};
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
  int ok = path_canonical(path, resolved) != NULL;
  const char *directory = ok ? resolved : path;
  for (size_t i = 0; i < mount_count; i++) {
    if (!mounts[i].bytes && !strcmp(mounts[i].directory, directory)) {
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
#ifdef _WIN32
  WCHAR wide[4096];
  DWORD length = GetCurrentDirectoryW(sizeof wide / sizeof *wide, wide);
  char *path =
      length && length < sizeof wide / sizeof *wide ? from_wide_path(wide) : NULL;
  ZxValue result = love_text(r, path ? path : "");
  free(path);
  return result;
#else
  char path[4096];
  return love_text(r, getcwd(path, sizeof path) ? path : "");
#endif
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

LOVE_NATIVE(mount_virtual) {
  size_t length = 0;
  const uint8_t *data = love_data_bytes(love_argument(args, n, 0), &length);
  size_t offset = data ? 1 : 0;
  char *key = love_string(r, args, n, offset, NULL, "mount"),
       *point = love_string(r, args, n, offset + 1, NULL, "mount");
  if (!strcmp(point, "/")) {
    *point = 0;
  }
  int ok = mount_count < MAX_DIRECTORY_MOUNTS && safe(key) && strlen(key) < PATH_MAX &&
           strlen(point) < PATH_MAX && (!*point || safe(point));
  for (size_t i = 0; ok && i < mount_count; i++) {
    if (!strcmp(mounts[i].key, key)) {
      ok = 0;
    }
  }
  if (ok) {
    Mount *m = mounts + mount_count;
    *m = (Mount){0};
    struct stat st;
    char full[PATH_MAX];
    if (!data && locate(key, full, sizeof full, &st) && S_ISDIR(st.st_mode)) {
      ok = path_canonical(full, m->directory) != NULL;
    } else {
      if (data) {
        m->bytes = malloc(length ? length : 1);
        if (m->bytes) {
          memcpy(m->bytes, data, length);
        }
      } else {
        m->bytes = love_read_file(key, &length);
      }
      ok = m->bytes && ziran_zip_parse(&m->archive, m->bytes, length);
      if (!ok) {
        ziran_zip_clear(&m->archive);
        free(m->bytes);
        *m = (Mount){0};
      }
    }
    if (ok) {
      strcpy(m->key, key);
      strcpy(m->point, point);
      m->append = love_boolean(args, n, offset + 2, 0);
      mount_count++;
    }
  }
  free(key);
  free(point);
  return zx_boolean(ok);
}

LOVE_NATIVE(unmount_virtual) {
  char *key = love_string(r, args, n, 0, NULL, "unmount");
  int ok = 0;
  for (size_t i = 0; *key && i < mount_count; i++) {
    if (!strcmp(mounts[i].key, key)) {
      Mount *m = mounts + i;
      ziran_zip_clear(&m->archive);
      free(m->bytes);
      memmove(m, m + 1, (mount_count - i - 1) * sizeof *m);
      mount_count--;
      ok = 1;
      break;
    }
  }
  free(key);
  return zx_boolean(ok);
}

LOVE_NATIVE(get_links) {
  return zx_boolean(symlinks_enabled);
}

LOVE_NATIVE(set_links) {
  if (!n || args[0].type != ZX_BOOLEAN) {
    zx_error("Expected boolean");
  }
  symlinks_enabled = zlua_truth(args[0]);
  return love_nothing(r);
}

LOVE_NATIVE(set_source_path) {
  char *path = love_string(r, args, n, 0, NULL, "setSource");
  char resolved[PATH_MAX];
  struct stat st;
  int ok = path_canonical(path, resolved) && !path_stat(resolved, &st) &&
           S_ISDIR(st.st_mode);
  if (ok) {
    strcpy(source_override, resolved);
  }
  free(path);
  return zx_boolean(ok);
}

LOVE_NATIVE(init_filesystem) {
  char *name = love_string(r, args, n, 0, NULL, "init");
  if (!*name) {
    free(name);
    zx_error("Expected executable path");
  }
  free(name);
  love_set_registry(r, "love.filesystem.executable", args[0]);
  save_root();
  return love_nothing(r);
}

static ZxValue package_path(ZxRuntime *r, const char *field, ZxValue value) {
  ZxValue package = love_field(r, zlua_globals(r), "package");
  if (!zlua_is_table(package)) {
    zx_error("Lua package library unavailable");
  }
  if (value.type != ZX_VOID) {
    if (value.type != ZX_STRING) {
      zx_error("Expected path string");
    }
    zlua_table_set(r, package, love_text(r, field), value);
    return love_nothing(r);
  }
  return love_field(r, package, field);
}

LOVE_NATIVE(require_path) {
  return package_path(r, "path", zx_void());
}

LOVE_NATIVE(c_require_path) {
  return package_path(r, "cpath", zx_void());
}

LOVE_NATIVE(set_require_path) {
  if (!n) {
    zx_error("Expected path");
  }
  return package_path(r, "path", args[0]);
}

LOVE_NATIVE(set_c_require_path) {
  if (!n) {
    zx_error("Expected path");
  }
  return package_path(r, "cpath", args[0]);
}

/* The compiler identifies each Lua file of the project by its contents. */
static ZxValue chunk_key(ZxRuntime *r, const char *data, size_t length) {
  uint32_t a = 2166136261u, b = 0;
  for (size_t i = 0; i < length; i++) {
    unsigned char c = (unsigned char)data[i];
    a = (a ^ c) * 16777619u;
    b = (b ^ c) * 0x5bd1e995u;
    b ^= b >> 15;
  }
  char key[48];
  snprintf(key, sizeof key, "%zu:%08x%08x", length, a, b);
  return love_text(r, key);
}

/* A new main chunk of a project file, given its text. */
ZxValue love_compile_chunk(ZxRuntime *r, const char *data, size_t length,
                           const char *name, ZxValue environment) {
  ZxValue chunk = zlua_entry(r, "lua", "chunk_new",
                             (ZxValue[]){chunk_key(r, data, length), environment}, 2);
  if (chunk.type != ZX_FUNCTION) {
    zx_error("cannot load %s: Lua files are compiled when the program is built, and "
             "this text was not one of them",
             name);
  }
  return chunk;
}

LOVE_NATIVE(load_chunk) {
  char *name = love_string(r, args, n, 0, NULL, "load");
  size_t size;
  uint8_t *data = love_read_file(name, &size);
  if (!data) {
    free(name);
    return love_file_error(r, "Unable to read Lua file");
  }
  ZxValue result = love_compile_chunk(r, (char *)data, size, name, zlua_globals(r));
  free(data);
  free(name);
  return result;
}

const LoveFunction love_filesystem_functions[] = {
    {"filesystem", "mount", mount_virtual},
    {"filesystem", "unmount", unmount_virtual},
    {"filesystem", "init", init_filesystem},
    {"filesystem", "load", load_chunk},
    {"filesystem", "setSource", set_source_path},
    {"filesystem", "areSymlinksEnabled", get_links},
    {"filesystem", "setSymlinksEnabled", set_links},
    {"filesystem", "getRequirePath", require_path},
    {"filesystem", "getCRequirePath", c_require_path},
    {"filesystem", "setRequirePath", set_require_path},
    {"filesystem", "setCRequirePath", set_c_require_path},
    {"filesystem", "getInfo", get_info},
    {"filesystem", "exists", exists},
    {"filesystem", "isDirectory", is_directory},
    {"filesystem", "isFile", is_file},
    {"filesystem", "getRealDirectory", get_real_directory},
    {"filesystem", "createDirectory", create_directory},
    {"filesystem", "remove", remove_file},
    {"filesystem", "getDirectoryItems", get_directory_items},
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
