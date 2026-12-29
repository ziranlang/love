#ifndef LOVE_TEXTURE_GL_H
#define LOVE_TEXTURE_GL_H

/* The renderer and image loader share these sampler and allocation rules. */
enum { LOVE_TEXTURE_2D, LOVE_TEXTURE_ARRAY, LOVE_TEXTURE_CUBE, LOVE_TEXTURE_VOLUME };

enum { LOVE_MIPMAP_NONE, LOVE_MIPMAP_AUTO, LOVE_MIPMAP_MANUAL };

LoveTexture love_texture_slices(int type, int width, int height, int count,
                                const unsigned char *const *pixels, int mipmaps,
                                int linear, int rgba16);
void love_graphics_image_count(int change);
void love_texture_replace(LoveTexture *, int slice, int level, int x, int y, int width,
                          int height, const unsigned char *pixels, int regenerate);

#endif
