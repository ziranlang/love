#ifndef ZIRAN_LOVE_FILE_H
#define ZIRAN_LOVE_FILE_H

#include "love.h"
#include <stdio.h>

/* The host transfers one open read stream or one owned browser byte buffer. */
void love_drop_file(ZxRuntime *, const char *name, FILE *stream, unsigned char *bytes,
                    size_t length);
void love_release_drop(ZxValue value);
ZxValue love_file_data(ZxRuntime *, char *, unsigned char *, size_t);
const unsigned char *love_file_data_bytes(ZxValue value, size_t *length);

/* A package read supplies an owned byte range instead of a stdio stream. */
ZxValue love_compile_chunk(ZxRuntime *, const char *data, size_t, const char *name,
                           ZxValue environment);
FILE *love_open_read(const char *name, unsigned char **entry, size_t *length);
FILE *love_open_save(const char *name, const char *mode);
ZxValue love_file_error(ZxRuntime *r, const char *message);

#endif
