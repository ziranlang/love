#ifndef LOVE_PIXEL_GL_H
#define LOVE_PIXEL_GL_H

typedef struct {
  const char *name;
  GLenum internal, external, type, attachment;
  unsigned bytes;
} LovePixelFormat;

#define COLOR(name, internal, external, type, bytes)                                   \
  {name, internal, external, type, GL_COLOR_ATTACHMENT0, bytes}
static const LovePixelFormat canvas_pixel_formats[] = {
    COLOR("rgba8", GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, 4),
    COLOR("rgba16f", GL_RGBA16F, GL_RGBA, GL_HALF_FLOAT, 8),
    COLOR("srgba8", GL_SRGB8_ALPHA8, GL_RGBA, GL_UNSIGNED_BYTE, 4),
    COLOR("r8", GL_R8, GL_RED, GL_UNSIGNED_BYTE, 1),
    COLOR("rg8", GL_RG8, GL_RG, GL_UNSIGNED_BYTE, 2),
    COLOR("r16", 0x822A, GL_RED, GL_UNSIGNED_SHORT, 2),
    COLOR("rg16", 0x822C, GL_RG, GL_UNSIGNED_SHORT, 4),
    COLOR("rgba16", 0x805B, GL_RGBA, GL_UNSIGNED_SHORT, 8),
    COLOR("r16f", GL_R16F, GL_RED, GL_HALF_FLOAT, 2),
    COLOR("rg16f", GL_RG16F, GL_RG, GL_HALF_FLOAT, 4),
    COLOR("r32f", GL_R32F, GL_RED, GL_FLOAT, 4),
    COLOR("rg32f", GL_RG32F, GL_RG, GL_FLOAT, 8),
    COLOR("rgba32f", GL_RGBA32F, GL_RGBA, GL_FLOAT, 16),
    COLOR("rgba4", GL_RGBA4, GL_RGBA, GL_UNSIGNED_SHORT_4_4_4_4, 2),
    COLOR("rgb5a1", GL_RGB5_A1, GL_RGBA, GL_UNSIGNED_SHORT_5_5_5_1, 2),
    COLOR("rgb565", GL_RGB565, GL_RGB, GL_UNSIGNED_SHORT_5_6_5, 2),
    COLOR("rgb10a2", GL_RGB10_A2, GL_RGBA, GL_UNSIGNED_INT_2_10_10_10_REV, 4),
    COLOR("rg11b10f", GL_R11F_G11F_B10F, GL_RGB, GL_UNSIGNED_INT_10F_11F_11F_REV, 4),
    {"stencil8", GL_STENCIL_INDEX8, GL_STENCIL_INDEX, GL_UNSIGNED_BYTE,
     GL_STENCIL_ATTACHMENT, 1},
    {"depth16", GL_DEPTH_COMPONENT16, GL_DEPTH_COMPONENT, GL_UNSIGNED_SHORT,
     GL_DEPTH_ATTACHMENT, 2},
    {"depth24", GL_DEPTH_COMPONENT24, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT,
     GL_DEPTH_ATTACHMENT, 4},
    {"depth32f", GL_DEPTH_COMPONENT32F, GL_DEPTH_COMPONENT, GL_FLOAT,
     GL_DEPTH_ATTACHMENT, 4},
    {"depth24stencil8", GL_DEPTH24_STENCIL8, GL_DEPTH_STENCIL, GL_UNSIGNED_INT_24_8,
     GL_DEPTH_STENCIL_ATTACHMENT, 4},
    {"depth32fstencil8", GL_DEPTH32F_STENCIL8, GL_DEPTH_STENCIL,
     GL_FLOAT_32_UNSIGNED_INT_24_8_REV, GL_DEPTH_STENCIL_ATTACHMENT, 8},
};
#undef COLOR

#define LOVE_PIXEL_FORMATS (sizeof canvas_pixel_formats / sizeof *canvas_pixel_formats)

#endif
