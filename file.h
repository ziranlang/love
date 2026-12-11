#ifndef ZIRAN_LOVE_FILE_H
#define ZIRAN_LOVE_FILE_H

#include "love.h"
#include <stdio.h>

const unsigned char *love_file_data_bytes(ZxValue value, size_t *length);

/* A package read supplies an owned byte range instead of a stdio stream. */
FILE *love_open_read(const char *name, unsigned char **entry, size_t *length);
FILE *love_open_save(const char *name, const char *mode);
ZxValue love_file_error(ZxRuntime *r, const char *message);

#endif
