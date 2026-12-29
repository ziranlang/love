/* LÖVE value conversion for the standalone RGBA font readers. */
static unsigned char *font_input(ZxRuntime *r, ZxValue value, size_t *size) {
  const unsigned char *data = love_data_bytes(value, size);
  if (data) {
    unsigned char *copy = malloc(*size + 1);
    if (!copy) {
      zx_error("out of memory");
    }
    memcpy(copy, data, *size);
    copy[*size] = 0;
    return copy;
  }
  char *path = love_string(r, &value, 1, 0, NULL, "font");
  unsigned char *file = love_read_for(r, path, size);
  free(path);
  if (!file) {
    return NULL;
  }
  unsigned char *text = realloc(file, *size + 1);
  if (!text) {
    free(file);
    zx_error("out of memory");
  }
  text[*size] = 0;
  return text;
}

static ZrFontPage font_page(ZxRuntime *r, ZxValue value, unsigned char **owned) {
  LoveImageData *image = zx_userdata_data(value, &love_image_data_class);
  if (image) {
    if (image->rgba16) {
      *owned = malloc((size_t)image->width * image->height * 4);
      if (!*owned) {
        zx_error("out of memory");
      }
      love_image_rgba8(*owned, image);
      return (ZrFontPage){*owned, image->width, image->height};
    }
    return (ZrFontPage){image->pixels, image->width, image->height};
  }
  size_t size;
  unsigned char *bytes = font_input(r, value, &size);
  ZrFontPage page = {0};
  if (bytes) {
    page.pixels = *owned = love_image_decode(bytes, size, &page.width, &page.height);
    free(bytes);
  }
  return page;
}

static ZxValue bitmap_result(ZxRuntime *r, ZrBitmapFont bitmap, int loaded,
                             double scale, int raster) {
  if (!loaded || !(scale > 0 && scale < 65536)) {
    zr_bitmap_free(&bitmap);
    zx_error("Invalid bitmap font");
  }
  LoveFont *font = calloc(1, sizeof *font);
  if (!font) {
    zr_bitmap_free(&bitmap);
    zx_error("out of memory");
  }
  font->bitmap = bitmap;
  font->size = font->height = font->pixels = bitmap.height;
  font->ascent = bitmap.baseline;
  font->descent = bitmap.baseline - bitmap.height;
  font->unit = 1.0f / scale;
  font->line_height = 1;
  font->nearest = font->mag_nearest = love_default_nearest();
  return raster ? love_object(r, &raster_class, font, "Rasterizer", raster_methods)
                : font_value(r, font);
}

static ZxValue load_strip(ZxRuntime *r, const ZxValue *args, size_t n, int raster) {
  love_boot(r);
  double spacing = love_optional(r, args, n, 2, 0, "image font");
  double scale = love_optional(r, args, n, 3, 1, "image font");
  if (!(spacing >= -65536 && spacing <= 65536)) {
    zx_error("Invalid glyph spacing");
  }
  size_t length;
  char *text = love_string(r, args, n, 1, &length, "image font");
  uint32_t *codes = calloc(length, sizeof *codes);
  if (!codes) {
    free(text);
    zx_error("Empty glyph list or allocation failed");
  }
  size_t count = 0;
  for (size_t at = 0; at < length;) {
    codes[count++] = next_codepoint(text, length, &at);
  }
  free(text);
  unsigned char *owned = NULL;
  ZrFontPage page = font_page(r, args[0], &owned);
  ZrBitmapFont bitmap = {0};
  int ok = page.pixels && zr_bitmap_strip(&bitmap, page, codes, count, (int)spacing);
  free(codes);
  free(owned);
  return bitmap_result(r, bitmap, ok, scale, raster);
}

LOVE_NATIVE(new_image_font) {
  return load_strip(r, args, n, 0);
}

LOVE_NATIVE(new_image_raster) {
  return load_strip(r, args, n, 1);
}

LOVE_NATIVE(new_bm_raster) {
  love_boot(r);
  double scale = love_optional(r, args, n, 2, 1, "BMFont");
  ZxValue source = love_argument(args, n, 0), images = love_argument(args, n, 1);
  size_t size;
  char *text = (char *)font_input(r, source, &size);
  if (!text) {
    zx_error("Cannot read BMFont descriptor");
  }
  size_t count = zlua_is_table(images) ? zlua_table_length(images) : 1;
  if (!count || count > 256) {
    free(text);
    zx_error("Invalid BMFont page count");
  }
  ZrFontPage pages[256] = {0};
  unsigned char *owned[256] = {0};
  if (love_is_nil(images)) {
    /* Relative BMFont page names resolve beside the source descriptor. */
    char *path =
        source.type == ZX_STRING ? love_string(r, args, n, 0, NULL, "BMFont") : NULL;
    char *slash = path ? strrchr(path, '/') : NULL;
    size_t prefix = slash ? (size_t)(slash - path) + 1 : 0;
    count = 0;
    for (char *record = text; (record = strstr(record, "page id=")); record += 8) {
      char *name = strstr(record, "file=\"");
      if (!name) {
        break;
      }
      name += 6;
      char *end = strchr(name, '"');
      if (!end) {
        break;
      }
      int id = zr_bitmap_field(record, "id", -1);
      if (id < 0 || id >= 256 || owned[id]) {
        break;
      }
      size_t len = (size_t)(end - name);
      char *filename = malloc(prefix + len + 1);
      if (!filename) {
        break;
      }
      if (prefix) {
        memcpy(filename, path, prefix);
      }
      memcpy(filename + prefix, name, len);
      filename[prefix + len] = 0;
      unsigned char *bytes = love_read_for(r, filename, &size);
      free(filename);
      if (!bytes) {
        break;
      }
      pages[id].pixels = owned[id] =
          love_image_decode(bytes, size, &pages[id].width, &pages[id].height);
      free(bytes);
      if ((size_t)id >= count) {
        count = (size_t)id + 1;
      }
    }
    free(path);
  } else {
    for (size_t i = 0; i < count; i++) {
      pages[i] = font_page(
          r, zlua_is_table(images) ? zlua_table_get(images, zx_number(i + 1)) : images,
          &owned[i]);
    }
  }
  ZrBitmapFont bitmap = {0};
  int ok = zr_bitmap_bmfont(&bitmap, text, pages, count);
  free(text);
  for (size_t i = 0; i < count; i++) {
    free(owned[i]);
  }
  return bitmap_result(r, bitmap, ok, scale, 1);
}
