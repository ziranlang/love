#ifndef LOVE_FUSED_H
#define LOVE_FUSED_H

#include <stddef.h>
#include <sys/stat.h>

int love_fused(void);
unsigned char *love_fused_read(const char *path, size_t *length);
int love_fused_stat(const char *path, struct stat *status);
void love_fused_items(const char *path, void (*add)(void *, const char *, size_t),
                      void *list);

#endif
