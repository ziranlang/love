#include "fused.h"

#include <fcntl.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include "platform/windows/host.h"
#else
#include <sys/mman.h>
#endif
#include <unistd.h>

/* A .love file is a ZIP appended to the executable. Packaged game assets
   already use compressed formats, so Ziran's packer uses stored entries. */
enum { END_SIZE = 22, CENTRAL_SIZE = 46, LOCAL_SIZE = 30 };

static const char comment[] = "Ziran love";
static const unsigned char *archive, *central, *archive_end;
static int opened;

static uint32_t word(const unsigned char *p) {
  return (uint32_t)p[0] | (uint32_t)p[1] << 8;
}

static uint32_t dword(const unsigned char *p) {
  return word(p) | word(p + 2) << 16;
}

static const unsigned char *next(const unsigned char *entry, const unsigned char *end) {
  if ((size_t)(end - entry) < CENTRAL_SIZE || dword(entry) != 0x02014b50) {
    return NULL;
  }
  size_t length = CENTRAL_SIZE + word(entry + 28) + word(entry + 30) + word(entry + 32);
  return length <= (size_t)(end - entry) ? entry + length : NULL;
}

int love_fused(void) {
  if (opened) {
    return archive != NULL;
  }
  opened = 1;
  size_t footer = END_SIZE + sizeof comment - 1, length;
#ifdef _WIN32
  char executable[4096];
  const unsigned char *map = zx_windows_executable(executable, sizeof executable)
                                 ? zx_windows_map_file(executable, &length)
                                 : NULL;
  if (!map) {
    return 0;
  }
  if (length < footer) {
    UnmapViewOfFile(map);
    return 0;
  }
#else
  int file = open("/proc/self/exe", O_RDONLY | O_CLOEXEC);
  if (file == -1) {
    return 0;
  }
  struct stat status;
  const unsigned char *map = MAP_FAILED;
  if (!fstat(file, &status) && status.st_size >= (off_t)footer &&
      (uintmax_t)status.st_size <= SIZE_MAX) {
    map = mmap(NULL, status.st_size, PROT_READ, MAP_PRIVATE, file, 0);
  }
  close(file);
  if (map == MAP_FAILED) {
    return 0;
  }
  length = (size_t)status.st_size;
#endif
  const unsigned char *end = map + length - footer;
  size_t size = dword(end + 12), offset = dword(end + 16);
  if (dword(end) == 0x06054b50 && dword(end + 4) == 0 &&
      word(end + 8) == word(end + 10) && word(end + 20) == sizeof comment - 1 &&
      !memcmp(end + END_SIZE, comment, sizeof comment - 1) &&
      size <= (size_t)(end - map) && offset <= (size_t)(end - map) - size) {
    const unsigned char *start = end - size;
    const unsigned char *entry = start;
    for (uint32_t i = 0; i < word(end + 10) && entry; i++) {
      entry = next(entry, end);
    }
    if (entry == end) {
      archive = start - offset;
      central = start;
      archive_end = end;
      return 1;
    }
  }
#ifdef _WIN32
  UnmapViewOfFile(map);
#else
  munmap((void *)map, length);
#endif
  return 0;
}

static const unsigned char *find(const char *path, int directory) {
  size_t length = strlen(path);
  if (directory && length && path[length - 1] == '/') {
    length--;
  }
  for (const unsigned char *entry = central; entry < archive_end;
       entry = next(entry, archive_end)) {
    const char *name = (const char *)entry + CENTRAL_SIZE;
    size_t name_length = word(entry + 28);
    if (name_length >= length && !memcmp(path, name, length) &&
        (directory ? (!length || (name_length > length && name[length] == '/'))
                   : name_length == length)) {
      return entry;
    }
  }
  return NULL;
}

unsigned char *love_fused_read(const char *path, size_t *length) {
  const unsigned char *entry = love_fused() ? find(path, 0) : NULL;
  if (!entry || word(entry + 10) != 0 || (word(entry + 8) & 1)) {
    return NULL;
  }
  size_t size = dword(entry + 24), offset = dword(entry + 42);
  size_t available = (size_t)(central - archive);
  if (size != dword(entry + 20) || offset > available ||
      available - offset < LOCAL_SIZE) {
    return NULL;
  }
  const unsigned char *local = archive + offset;
  size_t header = LOCAL_SIZE + word(local + 26) + word(local + 28);
  if (dword(local) != 0x04034b50 || header > available - offset ||
      size > available - offset - header) {
    return NULL;
  }
  unsigned char *bytes = malloc(size ? size : 1);
  if (bytes) {
    memcpy(bytes, local + header, size);
    if (length) {
      *length = size;
    }
  }
  return bytes;
}

int love_fused_stat(const char *path, struct stat *status) {
  if (!love_fused()) {
    return 0;
  }
  size_t length = strlen(path);
  const unsigned char *entry = length && path[length - 1] != '/' ? find(path, 0) : NULL;
  memset(status, 0, sizeof *status);
  if (entry) {
    status->st_mode = S_IFREG;
    status->st_size = dword(entry + 24);
    return 1;
  }
  if (!length || find(path, 1)) {
    status->st_mode = S_IFDIR;
    return 1;
  }
  return 0;
}

void love_fused_items(const char *path, void (*add)(void *, const char *, size_t),
                      void *list) {
  if (!love_fused()) {
    return;
  }
  size_t prefix = strlen(path);
  if (prefix && path[prefix - 1] == '/') {
    prefix--;
  }
  for (const unsigned char *entry = central; entry < archive_end;
       entry = next(entry, archive_end)) {
    const char *name = (const char *)entry + CENTRAL_SIZE;
    size_t length = word(entry + 28);
    if (prefix) {
      if (length <= prefix + 1 || name[prefix] != '/' || memcmp(name, path, prefix)) {
        continue;
      }
      name += prefix + 1;
      length -= prefix + 1;
    }
    const char *slash = memchr(name, '/', length);
    add(list, name, slash ? (size_t)(slash - name) : length);
  }
}
