#include "love.h"
#include "zx/series.h"
#include "compressed.h"
#include "file.h"
#include "stroke.h"
#include "texture_gl.h"

#ifdef _WIN32
#include <windows.h>
#include <GL/gl.h>
#include <GL/glext.h>
#else
#include <GLES3/gl3.h>
#ifdef __EMSCRIPTEN__
#include <emscripten/html5_webgl.h>
#endif
#endif
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
/* The Windows OpenGL library exports 1.1. Resolve newer operations in the
   current driver's context, where their pixel format and dispatch are known. */
#define LOVE_GL_FUNCTIONS(X)                                                           \
  X(PFNGLACTIVETEXTUREPROC, glActiveTexture)                                           \
  X(PFNGLATTACHSHADERPROC, glAttachShader)                                             \
  X(PFNGLBINDBUFFERPROC, glBindBuffer)                                                 \
  X(PFNGLBINDFRAMEBUFFERPROC, glBindFramebuffer)                                       \
  X(PFNGLBINDVERTEXARRAYPROC, glBindVertexArray)                                       \
  X(PFNGLBLENDEQUATIONPROC, glBlendEquation)                                           \
  X(PFNGLBLENDFUNCSEPARATEPROC, glBlendFuncSeparate)                                   \
  X(PFNGLBUFFERSUBDATAPROC, glBufferSubData)                                           \
  X(PFNGLUNIFORM4FPROC, glUniform4f)                                                   \
  X(PFNGLBUFFERDATAPROC, glBufferData)                                                 \
  X(PFNGLCOMPRESSEDTEXIMAGE2DPROC, glCompressedTexImage2D)                             \
  X(PFNGLCOMPILESHADERPROC, glCompileShader)                                           \
  X(PFNGLCREATEPROGRAMPROC, glCreateProgram)                                           \
  X(PFNGLCREATESHADERPROC, glCreateShader)                                             \
  X(PFNGLDELETEBUFFERSPROC, glDeleteBuffers)                                           \
  X(PFNGLDELETEFRAMEBUFFERSPROC, glDeleteFramebuffers)                                 \
  X(PFNGLDELETEPROGRAMPROC, glDeleteProgram)                                           \
  X(PFNGLDELETESHADERPROC, glDeleteShader)                                             \
  X(PFNGLDELETEVERTEXARRAYSPROC, glDeleteVertexArrays)                                 \
  X(PFNGLENABLEVERTEXATTRIBARRAYPROC, glEnableVertexAttribArray)                       \
  X(PFNGLFRAMEBUFFERTEXTURE2DPROC, glFramebufferTexture2D)                             \
  X(PFNGLGENBUFFERSPROC, glGenBuffers)                                                 \
  X(PFNGLGENFRAMEBUFFERSPROC, glGenFramebuffers)                                       \
  X(PFNGLGENVERTEXARRAYSPROC, glGenVertexArrays)                                       \
  X(PFNGLGETPROGRAMIVPROC, glGetProgramiv)                                             \
  X(PFNGLGETSHADERINFOLOGPROC, glGetShaderInfoLog)                                     \
  X(PFNGLGETSHADERIVPROC, glGetShaderiv)                                               \
  X(PFNGLGETUNIFORMLOCATIONPROC, glGetUniformLocation)                                 \
  X(PFNGLLINKPROGRAMPROC, glLinkProgram)                                               \
  X(PFNGLSHADERSOURCEPROC, glShaderSource)                                             \
  X(PFNGLUNIFORM1IPROC, glUniform1i)                                                   \
  X(PFNGLUNIFORMMATRIX4FVPROC, glUniformMatrix4fv)                                     \
  X(PFNGLUSEPROGRAMPROC, glUseProgram)                                                 \
  X(PFNGLBINDRENDERBUFFERPROC, glBindRenderbuffer)                                     \
  X(PFNGLBLITFRAMEBUFFERPROC, glBlitFramebuffer)                                       \
  X(PFNGLCHECKFRAMEBUFFERSTATUSPROC, glCheckFramebufferStatus)                         \
  X(PFNGLDELETERENDERBUFFERSPROC, glDeleteRenderbuffers)                               \
  X(PFNGLFRAMEBUFFERRENDERBUFFERPROC, glFramebufferRenderbuffer)                       \
  X(PFNGLGENRENDERBUFFERSPROC, glGenRenderbuffers)                                     \
  X(PFNGLRENDERBUFFERSTORAGEPROC, glRenderbufferStorage)                               \
  X(PFNGLRENDERBUFFERSTORAGEMULTISAMPLEPROC, glRenderbufferStorageMultisample)         \
  X(PFNGLGETPROGRAMINFOLOGPROC, glGetProgramInfoLog)                                   \
  X(PFNGLGETACTIVEUNIFORMPROC, glGetActiveUniform)                                     \
  X(PFNGLUNIFORM1FVPROC, glUniform1fv)                                                 \
  X(PFNGLUNIFORM2FVPROC, glUniform2fv)                                                 \
  X(PFNGLUNIFORM3FVPROC, glUniform3fv)                                                 \
  X(PFNGLUNIFORM4FVPROC, glUniform4fv)                                                 \
  X(PFNGLUNIFORM1IVPROC, glUniform1iv)                                                 \
  X(PFNGLUNIFORM2IVPROC, glUniform2iv)                                                 \
  X(PFNGLUNIFORM3IVPROC, glUniform3iv)                                                 \
  X(PFNGLUNIFORM4IVPROC, glUniform4iv)                                                 \
  X(PFNGLUNIFORMMATRIX2FVPROC, glUniformMatrix2fv)                                     \
  X(PFNGLUNIFORMMATRIX3FVPROC, glUniformMatrix3fv)                                     \
  X(PFNGLUNIFORMMATRIX2X3FVPROC, glUniformMatrix2x3fv)                                 \
  X(PFNGLUNIFORMMATRIX3X2FVPROC, glUniformMatrix3x2fv)                                 \
  X(PFNGLUNIFORMMATRIX2X4FVPROC, glUniformMatrix2x4fv)                                 \
  X(PFNGLUNIFORMMATRIX4X2FVPROC, glUniformMatrix4x2fv)                                 \
  X(PFNGLUNIFORMMATRIX3X4FVPROC, glUniformMatrix3x4fv)                                 \
  X(PFNGLUNIFORMMATRIX4X3FVPROC, glUniformMatrix4x3fv)                                 \
  X(PFNGLGETATTRIBLOCATIONPROC, glGetAttribLocation)                                   \
  X(PFNGLBINDATTRIBLOCATIONPROC, glBindAttribLocation)                                 \
  X(PFNGLVERTEXATTRIBDIVISORPROC, glVertexAttribDivisor)                               \
  X(PFNGLDISABLEVERTEXATTRIBARRAYPROC, glDisableVertexAttribArray)                     \
  X(PFNGLVERTEXATTRIB4FPROC, glVertexAttrib4f)                                         \
  X(PFNGLDRAWARRAYSINSTANCEDPROC, glDrawArraysInstanced)                               \
  X(PFNGLTEXIMAGE3DPROC, glTexImage3D)                                                 \
  X(PFNGLTEXSUBIMAGE3DPROC, glTexSubImage3D)                                           \
  X(PFNGLFRAMEBUFFERTEXTURELAYERPROC, glFramebufferTextureLayer)                       \
  X(PFNGLDRAWBUFFERSPROC, glDrawBuffers)                                               \
  X(PFNGLGENERATEMIPMAPPROC, glGenerateMipmap)                                         \
  X(PFNGLGETRENDERBUFFERPARAMETERIVPROC, glGetRenderbufferParameteriv)                 \
  X(PFNGLGETSTRINGIPROC, glGetStringi)                                                 \
  X(PFNGLVERTEXATTRIBPOINTERPROC, glVertexAttribPointer)

#define DECLARE_GL(type, name) static type name;
LOVE_GL_FUNCTIONS(DECLARE_GL)
#undef DECLARE_GL
static PFNGLINVALIDATEFRAMEBUFFERPROC glInvalidateFramebuffer;

static void load_gl(void) {
#define LOAD_GL(type, name)                                                            \
  name = (type)(void (*)(void))wglGetProcAddress(#name);                               \
  if (!name) {                                                                         \
    zx_error("love: missing OpenGL function %s", #name);                               \
  }
  LOVE_GL_FUNCTIONS(LOAD_GL)
#undef LOAD_GL
  glInvalidateFramebuffer = (PFNGLINVALIDATEFRAMEBUFFERPROC)(void (*)(
      void))wglGetProcAddress("glInvalidateFramebuffer");
}

#define LOVE_GLSL_VERSION "#version 330 core\n"
#define LOVE_GLSL_PRECISION ""
#else
#define LOVE_GLSL_VERSION "#version 300 es\n"
#define LOVE_GLSL_PRECISION "precision mediump float; precision highp sampler2D;\n"
#endif

#ifndef GL_STENCIL_INDEX
#define GL_STENCIL_INDEX 0x1901
#endif
#include "pixel_gl.h"

typedef ZmVertex Vertex;

typedef struct {
  LoveMatrix transform;
  LoveColor color;
  float line_width, point_size;
  int mask;
  int compare_depth, write_depth, compare_stencil, reference, cull, clockwise;
  int blend, premultiplied, scissor, scissor_rect[4], pushed_all, rough_line;
  int line_join, wireframe;
} State;

enum {
  BLEND_ALPHA,
  BLEND_ADD,
  BLEND_SUBTRACT,
  BLEND_MULTIPLY,
  BLEND_REPLACE,
  BLEND_SCREEN,
  BLEND_LIGHTEN,
  BLEND_DARKEN
};

static const char *const blend_names[] = {"alpha",    "add",     "subtract",
                                          "multiply", "replace", "screen",
                                          "lighten",  "darken",  NULL};

static GLuint program, vertex_buffer, vertex_array, mesh_array, mesh_buffer;
static GLint point_uniform;
static GLint projection_uniform;
static LoveTexture white;
static Vertex *vertices;
static size_t vertex_count, vertex_capacity;
static GLuint batch_texture;
static int batch_tile_width, batch_tile_height, batch_opaque, layer_depth;
static Vertex *tile_vertices;
static size_t tile_capacity;
static int batch_type, batch_layer;
static int draw_calls, batched_draws, shader_switches, canvas_switches;
static int software_rasterizer;
static int canvas_count, image_count;
static ZxRuntime *screenshot_runtime;
static size_t screenshot_count;
static size_t texture_memory;
static int format_support[LOVE_PIXEL_FORMATS][2];
static GLint tint_uniform;
static float target_projection[16];
static int window_width, window_height;
static float target_width, target_height;
/* Drawing uses density-independent units, as LÖVE's high-DPI mode does.
   The game owns AREA of the window surface; on phones the rest lies
   behind the system bars and stays black. */
static float dpi_scale = 1;
static int surface_width, surface_height, inset_top, inset_bottom;
static int view_x, view_y, view_width, view_height, view_flipped;
static int started, default_nearest, float_color, norm16_color, rgba16_images;
static LoveColor background = {0, 0, 0, 1};
static State states[64];
static int depth;
static GLuint current_framebuffer;

typedef struct {
  LoveTexture texture;
  GLuint framebuffer, depth_stencil, resolve_framebuffer, color_buffer;
  const LovePixelFormat *format;
  int samples, mipmap, dirty;
  float dpi;
} LoveCanvas;

static LoveTexture *canvas_texture;
static LoveCanvas *target_canvas;

enum { LOVE_TARGETS = 8 };

static LoveCanvas *targets[LOVE_TARGETS], *depth_target;
static size_t target_count;
static GLuint targets_framebuffer;

static int texture_is_target(const LoveTexture *texture) {
  if (texture == canvas_texture ||
      (depth_target && texture == &depth_target->texture)) {
    return 1;
  }
  for (size_t i = 0; i < target_count; i++) {
    if (texture == &targets[i]->texture) {
      return 1;
    }
  }
  return 0;
}

#ifdef _WIN32
/* Render the window into a multisample target and resolve onto the swap
   chain. WGL's default window formats do not always expose multisampling. */
static GLuint window_framebuffer, window_buffers[2];
static int window_buffer_width, window_buffer_height, window_buffer_samples;

static void release_window_framebuffer(void) {
  if (window_framebuffer) {
    glDeleteFramebuffers(1, &window_framebuffer);
    glDeleteRenderbuffers(2, window_buffers);
    window_framebuffer = 0;
  }
  window_buffer_width = window_buffer_height = window_buffer_samples = 0;
}

static void bind_window_framebuffer(void) {
  int samples = love_settings.msaa;
  if (surface_width > 0 && surface_height > 0 &&
      (window_buffer_width != surface_width || window_buffer_height != surface_height ||
       window_buffer_samples != samples)) {
    release_window_framebuffer();
    if (samples > 0) {
      GLint maximum;
      glGetIntegerv(GL_MAX_SAMPLES, &maximum);
      if (samples > maximum) {
        zx_error("love: OpenGL supports at most %d samples, requested %d", maximum,
                 samples);
      }
      glGenFramebuffers(1, &window_framebuffer);
      glBindFramebuffer(GL_FRAMEBUFFER, window_framebuffer);
      glGenRenderbuffers(2, window_buffers);
      glBindRenderbuffer(GL_RENDERBUFFER, window_buffers[0]);
      glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, GL_RGBA8,
                                       surface_width, surface_height);
      glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER,
                                window_buffers[0]);
      glBindRenderbuffer(GL_RENDERBUFFER, window_buffers[1]);
      glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, GL_DEPTH24_STENCIL8,
                                       surface_width, surface_height);
      glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT,
                                GL_RENDERBUFFER, window_buffers[1]);
      glBindRenderbuffer(GL_RENDERBUFFER, 0);
      if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        zx_error("love: could not allocate the multisample window framebuffer");
      }
    }
    window_buffer_width = surface_width;
    window_buffer_height = surface_height;
    window_buffer_samples = samples;
  }
  glBindFramebuffer(GL_FRAMEBUFFER, window_framebuffer);
  current_framebuffer = window_framebuffer;
}
#else
static void bind_window_framebuffer(void) {
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  current_framebuffer = 0;
}
#endif

#define STATE (states[depth])

static GLuint compile(GLenum type, const char *source) {
  GLuint shader = glCreateShader(type);
  glShaderSource(shader, 1, &source, NULL);
  glCompileShader(shader);
  GLint ok = 0;
  glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
  if (!ok) {
    char log[1024];
    glGetShaderInfoLog(shader, sizeof log, NULL, log);
    zx_error("love: shader compilation failed: %s", log);
  }
  return shader;
}

static const char *vertex_source =
    LOVE_GLSL_VERSION "uniform mat4 projection;\n"
                      "uniform vec4 modulation;\n"
                      "layout(location = 0) in vec4 position;\n"
                      "uniform float pointSize;\n"
                      "layout(location = 1) in vec2 texcoord;\n"
                      "layout(location = 2) in vec4 color;\n"
                      "out vec2 uv;\n"
                      "out vec4 tint;\n"
                      "void main() {\n"
                      "  uv = texcoord;\n"
                      "  tint = color * modulation;\n"
                      "  gl_Position = projection * position;\n"
                      "  gl_PointSize = pointSize;\n"
                      "}\n";

static const char *fragment_source =
    LOVE_GLSL_VERSION LOVE_GLSL_PRECISION "uniform sampler2D image;\n"
                                          "in vec2 uv;\n"
                                          "in vec4 tint;\n"
                                          "out vec4 fragment;\n"
                                          "void main() {\n"
                                          "  fragment = texture(image, uv) * tint;\n"
                                          "}\n";

/* Maps WIDTH by HEIGHT units onto the target's pixels at X, Y (GL origin). */
static void projection(float width, float height, int flip, int x, int y, int pixels_w,
                       int pixels_h) {
  float m[16] = {0};
  m[0] = 2.0f / width;
  m[5] = flip ? 2.0f / height : -2.0f / height;
  m[10] = -1;
  m[12] = -1;
  m[13] = flip ? -1 : 1;
  m[15] = 1;
  memcpy(target_projection, m, sizeof target_projection);
  glUseProgram(program);
  glUniformMatrix4fv(projection_uniform, 1, GL_FALSE, m);
  glViewport(x, y, pixels_w, pixels_h);
  target_width = width;
  target_height = height;
  view_x = x;
  view_y = y;
  view_width = pixels_w;
  view_height = pixels_h;
  view_flipped = flip;
}

static void window_projection(void) {
  int height = surface_height - inset_top - inset_bottom;
  window_width = (int)floorf((float)surface_width / dpi_scale);
  window_height = (int)floorf((float)height / dpi_scale);
  projection((float)surface_width / dpi_scale, (float)height / dpi_scale, 0, 0,
             inset_bottom, surface_width, height);
}

void love_graphics_set_dpi(float scale) {
  dpi_scale = scale > 0 ? scale : 1;
}

float love_graphics_dpi(void) {
  return dpi_scale;
}

void love_graphics_size(int *width, int *height) {
  *width = (int)floorf((float)surface_width / dpi_scale);
  *height = (int)floorf((float)(surface_height - inset_top - inset_bottom) / dpi_scale);
}

static void apply_blend(int blend) {
  glEnable(GL_BLEND);
  GLenum source = STATE.premultiplied ? GL_ONE : GL_SRC_ALPHA;
  switch (blend) {
  case BLEND_ADD:
    glBlendEquation(GL_FUNC_ADD);
    glBlendFuncSeparate(source, GL_ONE, GL_ZERO, GL_ONE);
    break;
  case BLEND_SUBTRACT:
    glBlendEquation(GL_FUNC_REVERSE_SUBTRACT);
    glBlendFuncSeparate(source, GL_ONE, GL_ZERO, GL_ONE);
    break;
  case BLEND_MULTIPLY:
    glBlendEquation(GL_FUNC_ADD);
    glBlendFuncSeparate(GL_DST_COLOR, GL_ZERO, GL_DST_COLOR, GL_ZERO);
    break;
  case BLEND_REPLACE:
    glBlendEquation(GL_FUNC_ADD);
    glBlendFuncSeparate(source, GL_ZERO, GL_ONE, GL_ZERO);
    break;
  case BLEND_SCREEN:
    glBlendEquation(GL_FUNC_ADD);
    glBlendFuncSeparate(source, GL_ONE_MINUS_SRC_COLOR, GL_ONE, GL_ONE_MINUS_SRC_COLOR);
    break;
  case BLEND_LIGHTEN:
    glBlendEquation(GL_MAX);
    break;
  case BLEND_DARKEN:
    glBlendEquation(GL_MIN);
    break;
  default:
    glBlendEquation(GL_FUNC_ADD);
    glBlendFuncSeparate(source, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    break;
  }
}

static void apply_scissor(void) {
  if (!STATE.scissor) {
    glDisable(GL_SCISSOR_TEST);
    return;
  }
  glEnable(GL_SCISSOR_TEST);
  float scale = (float)view_width / target_width;
  int x = (int)lroundf((float)STATE.scissor_rect[0] * scale);
  int top = (int)lroundf((float)STATE.scissor_rect[1] * scale);
  int right =
      (int)lroundf((float)(STATE.scissor_rect[0] + STATE.scissor_rect[2]) * scale);
  int bottom =
      (int)lroundf((float)(STATE.scissor_rect[1] + STATE.scissor_rect[3]) * scale);
  glScissor(view_x + x, view_flipped ? view_y + top : view_y + view_height - bottom,
            right - x, bottom - top);
}

static const GLenum texture_targets[] = {GL_TEXTURE_2D, GL_TEXTURE_2D_ARRAY,
                                         GL_TEXTURE_CUBE_MAP, GL_TEXTURE_3D};
static const char *const texture_types[] = {"2d", "array", "cube", "volume"};

static int mip_count(int width, int height, int depth) {
  int count = 1;
  while (width > 1 || height > 1 || depth > 1) {
    width >>= 1;
    height >>= 1;
    depth >>= 1;
    count++;
  }
  return count;
}

static int mip_size(int size, int level) {
  size >>= level;
  return size > 0 ? size : 1;
}

static LoveTexture begin_texture(int type, int width, int height, int nearest) {
  love_graphics_flush();
  LoveTexture t = {.type = type,
                   .levels = 1,
                   .slices = 1,
                   .width = width,
                   .height = height,
                   .min_nearest = nearest,
                   .mag_nearest = nearest};
  GLenum target = texture_targets[type];
  glGenTextures(1, &t.id);
  glBindTexture(target, t.id);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
  glTexParameteri(target, GL_TEXTURE_MIN_FILTER, nearest ? GL_NEAREST : GL_LINEAR);
  glTexParameteri(target, GL_TEXTURE_MAG_FILTER, nearest ? GL_NEAREST : GL_LINEAR);
  glTexParameteri(target, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(target, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  if (type != LOVE_TEXTURE_2D) {
    glTexParameteri(target, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
  }
  batch_texture = 0;
  return t;
}

static void texture_bytes(LoveTexture *t, size_t bytes) {
  texture_memory -= t->bytes;
  t->bytes = bytes;
  texture_memory += bytes;
}

LoveTexture love_texture_create(int width, int height, const unsigned char *rgba,
                                int nearest) {
  LoveTexture t = begin_texture(LOVE_TEXTURE_2D, width, height, nearest);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE,
               rgba);
  texture_bytes(&t, (size_t)width * height * 4);
  return t;
}

/* WebGL 2 stores normalized 16-bit image channels in filterable float
   textures. All 65536 input values remain distinguishable to a shader.
   Canvas attachments have separate format and renderability requirements. */
static const LovePixelFormat *image_storage(int rgba16) {
#ifdef __EMSCRIPTEN__
  static const LovePixelFormat wide = {"rgba16", GL_RGBA32F,           GL_RGBA,
                                       GL_FLOAT, GL_COLOR_ATTACHMENT0, 16};
  return rgba16 ? &wide : &canvas_pixel_formats[0];
#else
  return &canvas_pixel_formats[rgba16 ? 7 : 0];
#endif
}

static float *image_buffer(int width, int height) {
  if (width <= 0 || height <= 0 ||
      (size_t)width > SIZE_MAX / sizeof(float) / 4 / height) {
    return NULL;
  }
  return malloc((size_t)width * height * 4 * sizeof(float));
}

static const void *image_channels(const unsigned char *pixels, size_t count,
                                  float *buffer) {
  if (!buffer) {
    return pixels;
  }
  for (size_t i = 0; i < count; i++) {
    uint16_t channel;
    memcpy(&channel, pixels + i * 2, sizeof channel);
    buffer[i] = channel / 65535.0f;
  }
  return buffer;
}

void love_texture_replace(LoveTexture *t, int slice, int level, int x, int y, int width,
                          int height, const unsigned char *pixels, int regenerate) {
  love_graphics_flush();
  t->opaque = 0;
  GLenum target = texture_targets[t->type];
  const LovePixelFormat *format =
      image_storage(t->format && !strcmp(t->format, "rgba16"));
  size_t channels = (size_t)width * height * 4;
  float *buffer = NULL;
  if (format->type == GL_FLOAT && !(buffer = image_buffer(width, height))) {
    zx_error("out of memory");
  }
  const void *source = image_channels(pixels, channels, buffer);
  glBindTexture(target, t->id);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
  if (t->type == LOVE_TEXTURE_2D || t->type == LOVE_TEXTURE_CUBE) {
    GLenum face =
        t->type == LOVE_TEXTURE_CUBE ? GL_TEXTURE_CUBE_MAP_POSITIVE_X + slice : target;
    glTexSubImage2D(face, level, x, y, width, height, GL_RGBA, format->type, source);
  } else {
    glTexSubImage3D(target, level, x, y, slice, width, height, 1, GL_RGBA, format->type,
                    source);
  }
  free(buffer);
  if (regenerate && t->levels > 1) {
    glGenerateMipmap(target);
  }
  batch_texture = 0;
}

LoveTexture love_texture_slices(int type, int width, int height, int count,
                                const unsigned char *const *pixels, int mipmaps,
                                int linear, int rgba16) {
  static const GLenum limits[] = {GL_MAX_TEXTURE_SIZE, GL_MAX_TEXTURE_SIZE,
                                  GL_MAX_CUBE_MAP_TEXTURE_SIZE, GL_MAX_3D_TEXTURE_SIZE};
  GLint limit = 0, layers = 1;
  glGetIntegerv(limits[type], &limit);
  if (type == LOVE_TEXTURE_ARRAY) {
    glGetIntegerv(GL_MAX_ARRAY_TEXTURE_LAYERS, &layers);
  } else if (type == LOVE_TEXTURE_CUBE) {
    layers = 6;
  } else if (type == LOVE_TEXTURE_VOLUME) {
    layers = limit;
  }
  if ((rgba16 && !rgba16_images) || width > limit || height > limit || count > layers ||
      (type == LOVE_TEXTURE_CUBE && (count != 6 || width != height))) {
    return (LoveTexture){0};
  }
  const LovePixelFormat *format = image_storage(rgba16);
  size_t channels = (size_t)width * height * 4;
  float *buffer = NULL;
  if (format->type == GL_FLOAT && !(buffer = image_buffer(width, height))) {
    return (LoveTexture){0};
  }
  LoveTexture t = begin_texture(type, width, height, default_nearest);
  t.slices = count;
  t.format = format->name;
  /* An opaque image needs no destination read under alpha blending. Only
     claim this for a complete, single-level RGBA upload. */
  if (!rgba16 && type == LOVE_TEXTURE_2D && !mipmaps && pixels[0]) {
    t.opaque = 1;
    size_t size = (size_t)width * height * 4;
    for (size_t i = 3; i < size; i += 4) {
      if (pixels[0][i] != 255) {
        t.opaque = 0;
        break;
      }
    }
  }
  t.linear = linear;
  t.mipmap = mipmaps ? LOVE_MIPMAP_AUTO : LOVE_MIPMAP_NONE;
  t.mip_filter = mipmaps ? 1 : 0;
  GLenum target = texture_targets[type];
  if (type == LOVE_TEXTURE_2D || type == LOVE_TEXTURE_CUBE) {
    for (int i = 0; i < count; i++) {
      GLenum face =
          type == LOVE_TEXTURE_CUBE ? GL_TEXTURE_CUBE_MAP_POSITIVE_X + i : target;
      glTexImage2D(face, 0, format->internal, width, height, 0, GL_RGBA, format->type,
                   image_channels(pixels[i], channels, buffer));
    }
  } else {
    glTexImage3D(target, 0, format->internal, width, height, count, 0, GL_RGBA,
                 format->type, NULL);
    for (int i = 0; i < count; i++) {
      glTexSubImage3D(target, 0, 0, 0, i, width, height, 1, GL_RGBA, format->type,
                      image_channels(pixels[i], channels, buffer));
    }
  }
  free(buffer);
  if (mipmaps) {
    t.levels = mip_count(width, height, type == LOVE_TEXTURE_VOLUME ? count : 1);
    glGenerateMipmap(target);
    love_texture_filters(&t, t.min_nearest, t.mag_nearest);
  }
  if (glGetError() != GL_NO_ERROR) {
    love_texture_destroy(&t);
    return (LoveTexture){0};
  }
  size_t bytes = 0;
  for (int level = 0; level < t.levels; level++) {
    int slices = type == LOVE_TEXTURE_VOLUME ? mip_size(count, level) : count;
    bytes += (size_t)mip_size(width, level) * mip_size(height, level) * slices *
             format->bytes;
  }
  texture_bytes(&t, bytes);
  return t;
}

void love_graphics_image_count(int change) {
  image_count += change;
}

/* The active context decides which compressed images can be uploaded. The
   container reader can still inspect data for a different device. */
static GLint *compressed_formats(GLint *count) {
  *count = 0;
  glGetIntegerv(GL_NUM_COMPRESSED_TEXTURE_FORMATS, count);
  if (*count <= 0) {
    return NULL;
  }
  GLint *codes = calloc((size_t)*count, sizeof *codes);
  if (!codes) {
    zx_error("out of memory");
  }
  glGetIntegerv(GL_COMPRESSED_TEXTURE_FORMATS, codes);
  return codes;
}

static int supports_format(const GLint *codes, GLint count, unsigned code) {
  for (GLint i = 0; i < count; i++) {
    if ((unsigned)codes[i] == code) {
      return 1;
    }
  }
  return 0;
}

LOVE_NATIVE(get_image_formats) {
  love_boot(r);
  ZxValue result = love_argument(args, n, 0);
  if (!zlua_is_table(result)) {
    result = zlua_table(r, 0, 64);
  }
  ZxRoots roots = {r->roots, &result, 1};
  r->roots = &roots;
  static const char *const raw[] = {"r8",      "rg8",      "rgba8", "r16",     "rg16",
                                    "rgba16",  "r16f",     "rg16f", "rgba16f", "r32f",
                                    "rg32f",   "rgba32f",  "rgba4", "rgb5a1",  "rgb565",
                                    "rgb10a2", "rg11b10f", NULL};
  for (int i = 0; raw[i]; i++) {
    zlua_table_set(r, result, love_text(r, raw[i]),
                   zx_boolean(!strcmp(raw[i], "rgba8") ||
                              (rgba16_images && !strcmp(raw[i], "rgba16"))));
  }
  GLint count;
  GLint *codes = compressed_formats(&count);
  for (const LoveBlockFormat *format = love_block_formats; format->name; format++) {
    int supported = supports_format(codes, count, format->linear);
    /* DXT1 has both an RGB and a one-bit alpha representation. */
    while (format[1].name && !strcmp(format->name, format[1].name)) {
      format++;
      supported |= supports_format(codes, count, format->linear);
    }
    zlua_table_set(r, result, love_text(r, format->name), zx_boolean(supported));
  }
  free(codes);
  r->roots = roots.parent;
  return result;
}

LoveTexture love_texture_compressed(const LoveCompressedImage *data, int nearest) {
  GLint count, limit = 0;
  glGetIntegerv(GL_MAX_TEXTURE_SIZE, &limit);
  const LoveMipLevel *base = data->mip;
  const LoveMipLevel *last = &data->mip[data->levels - 1];
  if (base->width > limit || base->height > limit ||
      (data->levels > 1 && (last->width != 1 || last->height != 1))) {
    return (LoveTexture){0};
  }
  GLint *codes = compressed_formats(&count);
  int supported = supports_format(codes, count, data->format->linear);
  free(codes);
  if (!supported) {
    return (LoveTexture){0};
  }
  LoveTexture t = begin_texture(LOVE_TEXTURE_2D, base->width, base->height, nearest);
  t.compressed_format = data->format->name;
  t.levels = data->levels;
  for (int i = 0; i < t.levels; i++) {
    const LoveMipLevel *mip = &data->mip[i];
    glCompressedTexImage2D(GL_TEXTURE_2D, i, data->format->linear, mip->width,
                           mip->height, 0, mip->size, data->bytes + mip->offset);
    if (glGetError() != GL_NO_ERROR) {
      love_texture_destroy(&t);
      return (LoveTexture){0};
    }
  }
  size_t bytes = 0;
  for (int level = 0; level < t.levels; level++) {
    bytes += data->mip[level].size;
  }
  texture_bytes(&t, bytes);
  return t;
}

static void upload_pixels(LoveTexture *t, int x, int y, int width, int height,
                          const unsigned char *rgba) {
  t->opaque = 0;
  glBindTexture(GL_TEXTURE_2D, t->id);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
  glTexSubImage2D(GL_TEXTURE_2D, 0, x, y, width, height, GL_RGBA, GL_UNSIGNED_BYTE,
                  rgba);
}

void love_texture_update(LoveTexture *t, int x, int y, int width, int height,
                         const unsigned char *rgba) {
  love_graphics_flush();
  upload_pixels(t, x, y, width, height, rgba);
  batch_texture = 0;
}

void love_texture_filters(LoveTexture *t, int min_nearest, int mag_nearest) {
  love_graphics_flush();
  GLenum target = texture_targets[t->type];
  glBindTexture(target, t->id);
  GLint min = min_nearest ? GL_NEAREST : GL_LINEAR;
  if (t->mip_filter && t->levels > 1) {
    static const GLint modes[2][2] = {
        {GL_LINEAR_MIPMAP_LINEAR, GL_NEAREST_MIPMAP_LINEAR},
        {GL_LINEAR_MIPMAP_NEAREST, GL_NEAREST_MIPMAP_NEAREST}};
    min = modes[t->mip_filter - 1][min_nearest];
  }
  glTexParameteri(target, GL_TEXTURE_MIN_FILTER, min);
  glTexParameteri(target, GL_TEXTURE_MAG_FILTER, mag_nearest ? GL_NEAREST : GL_LINEAR);
  t->min_nearest = min_nearest;
  t->mag_nearest = mag_nearest;
  batch_texture = 0;
}

void love_texture_destroy(LoveTexture *t) {
  if (t->id && started) {
    love_graphics_flush();
    glDeleteTextures(1, &t->id);
  }
  texture_bytes(t, 0);
  t->id = 0;
}

int love_default_nearest(void) {
  return default_nearest;
}

#include "shader_gl.h"

/* Atlas allocation only fills unused, padded rectangles. The standard shader
   cannot sample them from queued glyphs. A custom shader can change UVs, so
   preserve draw order in that case, just as for mutable image updates. */
void love_texture_add_glyph(LoveTexture *t, int x, int y, int width, int height,
                            const unsigned char *rgba) {
  if (active_shader) {
    love_graphics_flush();
  }
  upload_pixels(t, x, y, width, height, rgba);
}

static void create_batch(GLuint *array, GLuint *buffer) {
  glGenVertexArrays(1, array);
  glBindVertexArray(*array);
  glGenBuffers(1, buffer);
  glBindBuffer(GL_ARRAY_BUFFER, *buffer);
  glEnableVertexAttribArray(0);
  glEnableVertexAttribArray(1);
  glEnableVertexAttribArray(2);
  glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void *)0);
  glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex),
                        (void *)offsetof(Vertex, u));
  glVertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(Vertex),
                        (void *)offsetof(Vertex, r));
}

void love_graphics_start(int width, int height) {
  if (started) {
    love_graphics_resize(width, height);
    return;
  }
#ifdef _WIN32
  load_gl();
#endif
#ifdef __EMSCRIPTEN__
  EMSCRIPTEN_WEBGL_CONTEXT_HANDLE context = emscripten_webgl_get_current_context();
  float_color = emscripten_webgl_enable_extension(context, "EXT_color_buffer_float");
  norm16_color = emscripten_webgl_enable_extension(context, "EXT_texture_norm16");
  rgba16_images = float_color && emscripten_webgl_enable_extension(
                                     context, "OES_texture_float_linear");
#else
  rgba16_images = float_color = norm16_color = 1;
#endif
  started = 1;
  const char *renderer = (const char *)glGetString(GL_RENDERER);
  software_rasterizer = renderer && strstr(renderer, "llvmpipe");
  surface_width = width;
  surface_height = height;
  program = glCreateProgram();
  GLuint vertex_shader = compile(GL_VERTEX_SHADER, vertex_source);
  GLuint fragment_shader = compile(GL_FRAGMENT_SHADER, fragment_source);
  glAttachShader(program, vertex_shader);
  glAttachShader(program, fragment_shader);
  glDeleteShader(vertex_shader);
  glDeleteShader(fragment_shader);
  glLinkProgram(program);
  GLint ok = 0;
  glGetProgramiv(program, GL_LINK_STATUS, &ok);
  if (!ok) {
    zx_error("love: shader link failed");
  }
  glUseProgram(program);
  projection_uniform = glGetUniformLocation(program, "projection");
  glUniform1i(glGetUniformLocation(program, "image"), 0);
  tint_uniform = glGetUniformLocation(program, "modulation");
  point_uniform = glGetUniformLocation(program, "pointSize");
#ifdef _WIN32
  glEnable(GL_PROGRAM_POINT_SIZE);
#endif
  glUniform4f(tint_uniform, 1, 1, 1, 1);
  create_batch(&vertex_array, &vertex_buffer);
  unsigned char pixel[] = {255, 255, 255, 255};
  /* Either filter returns the same single white texel. On llvmpipe share
     the linear sampler variant with font atlases. */
  white = love_texture_create(1, 1, pixel, !software_rasterizer);
#ifdef _WIN32
  bind_window_framebuffer();
#endif
  love_graphics_reset();
  window_projection();
}

void love_graphics_resize(int width, int height) {
  surface_width = width;
  surface_height = height;
  if (started && !canvas_texture) {
    love_graphics_flush();
    window_projection();
  }
}

void love_graphics_set_insets(int top, int bottom) {
  inset_top = top > 0 ? top : 0;
  inset_bottom = bottom > 0 ? bottom : 0;
  if (started && !canvas_texture) {
    love_graphics_flush();
    window_projection();
  }
}

static void apply_mask(void);
static const char *const comparisons[] = {"always",   "never",  "equal",
                                          "notequal", "less",   "lequal",
                                          "greater",  "gequal", NULL};
static const GLenum depth_ops[] = {GL_ALWAYS, GL_NEVER,  GL_EQUAL,   GL_NOTEQUAL,
                                   GL_LESS,   GL_LEQUAL, GL_GREATER, GL_GEQUAL};
/* GL compares reference against stored stencil. The API compares stored against
 * reference. */
static const GLenum stencil_ops[] = {GL_ALWAYS,  GL_NEVER,  GL_EQUAL, GL_NOTEQUAL,
                                     GL_GREATER, GL_GEQUAL, GL_LESS,  GL_LEQUAL};
static const char *const actions[] = {
    "replace",       "increment", "decrement", "incrementwrap",
    "decrementwrap", "invert",    NULL};
static const GLenum writes[] = {GL_REPLACE,   GL_INCR,      GL_DECR,
                                GL_INCR_WRAP, GL_DECR_WRAP, GL_INVERT};
static const char *const faces[] = {"none", "back", "front", NULL};
static const char *const windings[] = {"ccw", "cw", NULL};
static int writing_stencil;

static int option(ZxRuntime *r, const ZxValue *args, size_t n, size_t at,
                  const char *const *names, const char *fn) {
  char *s = love_string(r, args, n, at, NULL, fn);
  int i = 0;
  while (names[i] && strcmp(names[i], s)) {
    i++;
  }
  free(s);
  if (!names[i]) {
    zx_error("Invalid option for %s", fn);
  }
  return i;
}

/* Color-only canvases pay no depth/stencil storage cost. Attach once, on
 * first use, while the requested framebuffer is bound. */
static void attach_tests(LoveCanvas *canvas) {
  if (!canvas || canvas->depth_stencil ||
      canvas->format->attachment != GL_COLOR_ATTACHMENT0) {
    return;
  }
  glGenRenderbuffers(1, &canvas->depth_stencil);
  glBindRenderbuffer(GL_RENDERBUFFER, canvas->depth_stencil);
  if (canvas->samples) {
    glRenderbufferStorageMultisample(GL_RENDERBUFFER, canvas->samples,
                                     GL_DEPTH24_STENCIL8, canvas->texture.width,
                                     canvas->texture.height);
  } else {
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, canvas->texture.width,
                          canvas->texture.height);
  }
  glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT,
                            GL_RENDERBUFFER, canvas->depth_stencil);
  glBindRenderbuffer(GL_RENDERBUFFER, 0);

  if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT,
                              GL_RENDERBUFFER, 0);
    glDeleteRenderbuffers(1, &canvas->depth_stencil);
    canvas->depth_stencil = 0;
    glBindFramebuffer(GL_FRAMEBUFFER, current_framebuffer);
    zx_error("Could not allocate depth and stencil buffers");
  }
  glDisable(GL_SCISSOR_TEST);
  glDepthMask(GL_TRUE);
  glClear(GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
  glDepthMask(STATE.write_depth);
  apply_scissor();
}

static int needs_tests(void) {
  return STATE.compare_depth || STATE.write_depth || STATE.compare_stencil ||
         writing_stencil;
}

static void apply_tests(void) {
  if (needs_tests() && !depth_target && target_canvas &&
      canvas_texture == &target_canvas->texture) {
    attach_tests(target_canvas);
    if (current_framebuffer == targets_framebuffer) {
      glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT,
                                GL_RENDERBUFFER, target_canvas->depth_stencil);
    }
  }
  glDepthMask(STATE.write_depth);
  if (STATE.compare_depth || STATE.write_depth) {
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(depth_ops[STATE.compare_depth]);
  } else {
    glDisable(GL_DEPTH_TEST);
  }
  if (writing_stencil) {
    return;
  }
  glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
  if (STATE.compare_stencil) {
    glEnable(GL_STENCIL_TEST);
    glStencilFunc(stencil_ops[STATE.compare_stencil], STATE.reference, 255);
  } else {
    glDisable(GL_STENCIL_TEST);
  }
}

static void clear_buffers(void) {
  glDepthMask(GL_TRUE);
  glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
  glDepthMask(STATE.write_depth);
}

LOVE_NATIVE(set_depth) {
  int mode = love_is_nil(love_argument(args, n, 0))
                 ? 0
                 : option(r, args, n, 0, comparisons, "setDepthMode");
  int write = love_boolean(args, n, 1, 0);
  love_graphics_flush();
  STATE.compare_depth = mode;
  STATE.write_depth = write;
  apply_tests();
  return love_nothing(r);
}

LOVE_NATIVE(get_depth) {
  return love_values(r,
                     (ZxValue[]){love_text(r, comparisons[STATE.compare_depth]),
                                 zx_boolean(STATE.write_depth)},
                     2);
}

LOVE_NATIVE(set_cull) {
  STATE.cull = option(r, args, n, 0, faces, "setMeshCullMode");
  return love_nothing(r);
}

LOVE_NATIVE(get_cull) {
  return love_text(r, faces[STATE.cull]);
}

LOVE_NATIVE(set_front) {
  STATE.clockwise = option(r, args, n, 0, windings, "setFrontFaceWinding");
  return love_nothing(r);
}

LOVE_NATIVE(get_front) {
  return love_text(r, windings[STATE.clockwise]);
}

static int stencil_ref(ZxRuntime *r, const ZxValue *args, size_t n, size_t i, int def) {
  double x = love_optional(r, args, n, i, def, "stencil");
  if (!(x >= 0 && x <= 255)) {
    zx_error("Invalid stencil reference");
  }
  return (int)x;
}

LOVE_NATIVE(set_stencil) {
  if (writing_stencil) {
    zx_error("Cannot change test while writing stencil");
  }
  int mode = love_is_nil(love_argument(args, n, 0))
                 ? 0
                 : option(r, args, n, 0, comparisons, "setStencilTest");
  int ref = stencil_ref(r, args, n, 1, 0);
  love_graphics_flush();
  STATE.compare_stencil = mode;
  STATE.reference = ref;
  apply_tests();
  return love_nothing(r);
}

LOVE_NATIVE(get_stencil) {
  return love_values(r,
                     (ZxValue[]){love_text(r, comparisons[STATE.compare_stencil]),
                                 zx_number(STATE.reference)},
                     2);
}

LOVE_NATIVE(stencil) {
  if (writing_stencil || love_argument(args, n, 0).type != ZX_FUNCTION) {
    zx_error("Expected a non-nested stencil function");
  }
  int action = love_is_nil(love_argument(args, n, 1))
                   ? 0
                   : option(r, args, n, 1, actions, "stencil");
  int ref = stencil_ref(r, args, n, 2, 1);
  int numeric = love_argument(args, n, 3).type == ZX_NUMBER;
  int initial = numeric ? stencil_ref(r, args, n, 3, 0) : 0;
  int clear = numeric || !love_boolean(args, n, 3, 0);
  love_graphics_flush();
  if (target_canvas && canvas_texture == &target_canvas->texture) {
    attach_tests(target_canvas);
  }
  glStencilMask(255);
  if (clear) {
    glClearStencil(initial);
    glClear(GL_STENCIL_BUFFER_BIT);
    glClearStencil(0);
  }
  writing_stencil = 1;
  glEnable(GL_STENCIL_TEST);
  glStencilFunc(GL_ALWAYS, ref, 255);
  glStencilOp(GL_KEEP, GL_KEEP, writes[action]);
  apply_mask();
  ZxValue result = zx_void();
  int ok = zx_protected_call(r, args[0], NULL, 0, &result);
  love_graphics_flush();
  writing_stencil = 0;
  apply_mask();
  apply_tests();
  if (!ok) {
    zx_throw(r, result);
  }
  return love_nothing(r);
}

static void apply_mask(void) {
  if (writing_stencil) {
    glColorMask(0, 0, 0, 0);
    return;
  }
  glColorMask((STATE.mask & 1) != 0, (STATE.mask & 2) != 0, (STATE.mask & 4) != 0,
              (STATE.mask & 8) != 0);
}

void love_graphics_reset(void) {
  depth = 0;
  active_shader = NULL;
  STATE.transform = (LoveMatrix){1, 0, 0, 1, 0, 0};
  STATE.color = (LoveColor){1, 1, 1, 1};
  STATE.mask = 15;
  STATE.compare_depth = STATE.write_depth = STATE.compare_stencil = STATE.reference =
      STATE.cull = STATE.clockwise = 0;
  STATE.line_width = 1;
  STATE.rough_line = 0;
  STATE.line_join = LOVE_JOIN_MITER;
  STATE.wireframe = 0;
  STATE.point_size = 1;
  STATE.blend = BLEND_ALPHA;
  STATE.premultiplied = 0;
  STATE.scissor = 0;
  STATE.pushed_all = 0;
  background = (LoveColor){0, 0, 0, 1};
  if (started) {
    apply_mask();
    apply_tests();
    apply_blend(BLEND_ALPHA);
    apply_scissor();
  }
}

/* With the standard shader, touching, pixel-aligned tiles of the same
 * tint can share a rectangular region. At 1:1 scale the fragment centers
 * sample precisely the same texels in each repetition. Preserve the
 * original vertices for other transforms, shaders and later batch edits. */
static int repeatable_tile(const LoveTexture *texture) {
  return texture && texture->type == LOVE_TEXTURE_2D && !texture->wrap_s &&
         !texture->wrap_t && texture->levels == 1 && !texture->depth_compare &&
         texture->width > 0 && !(texture->width & (texture->width - 1)) &&
         texture->height > 0 && !(texture->height & (texture->height - 1));
}

static int same_tint(Vertex a, Vertex b) {
  return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
}

static int tile_quad(const Vertex *v, int width, int height) {
  float left = v[0].x, top = v[0].y, right = v[2].x, bottom = v[2].y;
  if (!(left < right && top < bottom && left == floorf(left) && top == floorf(top) &&
        right == floorf(right) && bottom == floorf(bottom) && left >= -32768 &&
        top >= -32768 && right <= 32768 && bottom <= 32768)) {
    return 0;
  }
  if (width && (right - left != width || bottom - top != height)) {
    return 0;
  }
  static const unsigned char x[] = {0, 1, 1, 0, 1, 0}, y[] = {0, 0, 1, 0, 1, 1};
  for (int i = 0; i < 6; i++) {
    if (v[i].x != (x[i] ? right : left) || v[i].y != (y[i] ? bottom : top) ||
        v[i].u != (width ? x[i] : 0.5f) || v[i].v != (width ? y[i] : 0.5f) ||
        !same_tint(v[0], v[i])) {
      return 0;
    }
  }
  return 1;
}

/* Join only consecutive strips, preserving the order of overlapping draws. */
static size_t join_tile_rows(size_t used, int textured) {
  size_t out = 0;
  for (size_t i = 0; i < used; i += 6) {
    Vertex *row = tile_vertices + i;
    Vertex *last = out ? tile_vertices + out - 6 : NULL;
    if (last && last[0].x == row[0].x && last[2].x == row[2].x &&
        last[2].y == row[0].y && same_tint(last[0], row[0]) &&
        (!textured || row[2].y - last[0].y <= 512)) {
      last[2].y = last[4].y = last[5].y = row[2].y;
      if (textured) {
        float repeats = last[2].v + 1;
        last[2].v = last[4].v = last[5].v = repeats;
      }
    } else {
      if (out != i) {
        memcpy(tile_vertices + out, row, 6 * sizeof *row);
      }
      out += 6;
    }
  }
  return out;
}

#ifdef __ANDROID__
/* Android drivers allocate and release memory for every buffer they are given. Put
 * the batches one after another in a single buffer and ask for a new one only when it
 * is full, so nothing still being drawn is overwritten. */
enum { STREAM_VERTICES = 65536 };

static size_t stream_used = STREAM_VERTICES;

static GLint upload_batch(const Vertex *data, size_t count) {
  const GLsizeiptr size = (GLsizeiptr)(count * sizeof(Vertex));
  if (count > STREAM_VERTICES) {
    stream_used = STREAM_VERTICES;
    glBufferData(GL_ARRAY_BUFFER, size, data, GL_STREAM_DRAW);
    return 0;
  }
  if (stream_used + count > STREAM_VERTICES) {
    glBufferData(GL_ARRAY_BUFFER, STREAM_VERTICES * sizeof(Vertex), NULL,
                 GL_STREAM_DRAW);
    stream_used = 0;
  }
  void *to = glMapBufferRange(
      GL_ARRAY_BUFFER, (GLintptr)(stream_used * sizeof(Vertex)), size,
      GL_MAP_WRITE_BIT | GL_MAP_UNSYNCHRONIZED_BIT | GL_MAP_INVALIDATE_RANGE_BIT);
  if (to) {
    memcpy(to, data, (size_t)size);
  }
  if (!to || !glUnmapBuffer(GL_ARRAY_BUFFER)) {
    stream_used = STREAM_VERTICES;
    glBufferData(GL_ARRAY_BUFFER, size, data, GL_STREAM_DRAW);
    return 0;
  }
  GLint first = (GLint)stream_used;
  stream_used += count;
  return first;
}
#else
static GLint upload_batch(const Vertex *data, size_t count) {
  glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(count * sizeof(Vertex)), data,
               GL_STREAM_DRAW);
  return 0;
}
#endif

static int draw_tile_runs(const Vertex *input, size_t count, int width, int height,
                          int opaque) {
  if (count < 12 || count % 6 || active_shader || STATE.wireframe || !target_canvas ||
      target_canvas->samples || target_count || layer_depth ||
      target_width != view_width || target_height != view_height ||
      STATE.compare_stencil || STATE.write_depth || STATE.compare_depth) {
    return 0;
  }
  size_t used = 0;
  Vertex *run = NULL;
  for (size_t i = 0; i < count; i += 6) {
    const Vertex *v = input + i;
    if (!tile_quad(v, width, height)) {
      return 0;
    }
    opaque &= v[0].a == 255;
    /* Bound the UV range even on mediump fragment implementations. */
    if (run && run[2].x == v[0].x && run[0].y == v[0].y && run[2].y == v[2].y &&
        same_tint(run[0], v[0]) && (!width || v[2].x - run[0].x <= 512)) {
      run[1].x = run[2].x = run[4].x = v[2].x;
      if (width) {
        float repeats = run[2].u + 1;
        run[1].u = run[2].u = run[4].u = repeats;
      }
    } else {
      if (used + 6 > tile_capacity) {
        Vertex *grown =
            zm_reserve(tile_vertices, &tile_capacity, used + 6, sizeof *tile_vertices);
        if (!grown) {
          zx_error("out of memory");
        }
        tile_vertices = grown;
      }
      run = tile_vertices + used;
      memcpy(run, v, 6 * sizeof *run);
      used += 6;
    }
  }
  used = join_tile_rows(used, width != 0);
  if (used == count) {
    return 0;
  }
  if (width) {
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
  }
  int replace = opaque && STATE.blend == BLEND_ALPHA;
  if (replace) {
    glDisable(GL_BLEND);
  }
  glBindVertexArray(vertex_array);
  glBindBuffer(GL_ARRAY_BUFFER, vertex_buffer);
  GLint first = upload_batch(tile_vertices, used);
  glDrawArrays(GL_TRIANGLES, first, (GLsizei)used);
  if (replace) {
    glEnable(GL_BLEND);
  }
  if (width) {
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  }
  draw_calls++;
  return 1;
}

#include "damage_gl.h"

void love_graphics_flush(void) {
  submit_window_frame(0);
  if (!vertex_count || !started) {
    vertex_count = 0;
    return;
  }
  size_t count = vertex_count;
  vertex_count = 0;
  glActiveTexture(GL_TEXTURE0);
  use_draw_shader(batch_type, (float)batch_layer, target_projection,
                  (LoveColor){1, 1, 1, 1});
  glBindTexture(texture_targets[batch_type], batch_texture);
  if (batch_type == LOVE_TEXTURE_2D &&
      (batch_texture == white.id || batch_tile_width) &&
      draw_tile_runs(vertices, count, batch_tile_width, batch_tile_height,
                     batch_opaque)) {
    return;
  }
  GLint first = upload_batch(vertices, count);
  if (STATE.wireframe) {
    for (size_t i = 0; i + 2 < count; i += 3) {
      glDrawArrays(GL_LINE_LOOP, first + (GLint)i, 3);
      draw_calls++;
    }
  } else {
    glDrawArrays(GL_TRIANGLES, first, (GLsizei)count);
    draw_calls++;
    /* llvmpipe queues triangles until submission. Start its raster workers
       once on busy frames while the game prepares the remaining batches.
       Flushing every batch instead serializes too much of the work. */
    if (software_rasterizer && draw_calls == 16 && !canvas_texture && !layer_depth) {
      glFlush();
    }
  }
  glUseProgram(program);
}

static void reserve_layer(size_t count, GLuint texture, int type, int layer) {
  if (texture != batch_texture || batch_type != type || batch_layer != layer) {
    if (!record_window_batch()) {
      love_graphics_flush();
    }
    batch_texture = texture;
    batch_tile_width = batch_tile_height = 0;
    batch_opaque = texture == white.id;
    batch_type = type;
    batch_layer = layer;
  }
  if (vertex_count && count) {
    batched_draws++;
  }
  if (vertex_count + count > vertex_capacity) {
    size_t capacity = vertex_capacity ? vertex_capacity * 2 : 4096;
    while (capacity < vertex_count + count) {
      capacity *= 2;
    }
    vertices = realloc(vertices, capacity * sizeof *vertices);
    if (!vertices) {
      zx_error("out of memory");
    }
    vertex_capacity = capacity;
  }
}

static void reserve(size_t count, GLuint texture) {
  reserve_layer(count, texture, LOVE_TEXTURE_2D, 0);
}

static void vertex(float x, float y, float u, float v, LoveColor c) {
  vertices[vertex_count++] = (Vertex){
      x, y, u, v, zm_channel(c.r), zm_channel(c.g), zm_channel(c.b), zm_channel(c.a)};
}

void love_graphics_point(LoveMatrix m, float x, float y, float *out) {
  out[0] = m.a * x + m.c * y + m.e;
  out[1] = m.b * x + m.d * y + m.f;
}

/* POSITION holds four corners (top-left, top-right, bottom-right,
   bottom-left) already transformed; UV the matching texture coordinates. */
void love_graphics_quad(const LoveTexture *texture, const float position[8],
                        const float uv[8], LoveColor color) {
  reserve(6, texture ? texture->id : white.id);
  if (repeatable_tile(texture)) {
    batch_opaque = texture->opaque;
    batch_tile_width = texture->width;
    batch_tile_height = texture->height;
  }
  static const int order[] = {0, 1, 2, 0, 2, 3};
  for (int i = 0; i < 6; i++) {
    int k = order[i];
    vertex(position[k * 2], position[k * 2 + 1], uv[k * 2], uv[k * 2 + 1], color);
  }
}

/* Untextured triangles in local coordinates, transformed here. */
void love_graphics_triangles(const LoveTexture *texture, const float *xy, size_t count,
                             LoveColor color) {
  (void)texture;
  reserve(count, white.id);
  const LoveMatrix *m = &STATE.transform;
  for (size_t i = 0; i < count; i++) {
    float x = xy[i * 2], y = xy[i * 2 + 1];
    vertex(m->a * x + m->c * y + m->e, m->b * x + m->d * y + m->f, 0.5f, 0.5f, color);
  }
}

void love_graphics_mesh(const LoveTexture *texture, const float *xy, const float *uv,
                        size_t count, LoveColor color) {
  reserve(count, texture ? texture->id : white.id);
  for (size_t i = 0; i < count; i++) {
    vertex(xy[i * 2], xy[i * 2 + 1], texture ? uv[i * 2] : 0.5f,
           texture ? uv[i * 2 + 1] : 0.5f, color);
  }
}

void love_graphics_colored_mesh(const LoveTexture *texture, const float *xy,
                                const float *uv, const LoveColor *colors,
                                size_t count) {
  reserve(count, texture ? texture->id : white.id);
  for (size_t i = 0; i < count; i++) {
    vertex(xy[i * 2], xy[i * 2 + 1], texture ? uv[i * 2] : 0.5f,
           texture ? uv[i * 2 + 1] : 0.5f, colors[i]);
  }
}

void love_graphics_mesh_alpha(const LoveTexture *texture, const float *xy,
                              const float *uv, const float *alpha, size_t count,
                              LoveColor color) {
  reserve(count, texture ? texture->id : white.id);
  for (size_t i = 0; i < count; i++) {
    LoveColor c = color;
    c.a *= alpha[i];
    vertex(xy[i * 2], xy[i * 2 + 1], texture ? uv[i * 2] : 0.5f,
           texture ? uv[i * 2 + 1] : 0.5f, c);
  }
}

int love_graphics_clip(const int *rect, int saved[4]) {
  love_graphics_flush();
  int had = STATE.scissor;
  memcpy(saved, STATE.scissor_rect, sizeof STATE.scissor_rect);
  STATE.scissor = rect != NULL;
  if (rect) {
    STATE.scissor_rect[0] = rect[0];
    STATE.scissor_rect[1] = rect[1];
    STATE.scissor_rect[2] = rect[2] > 0 ? rect[2] : 0;
    STATE.scissor_rect[3] = rect[3] > 0 ? rect[3] : 0;
  }
  apply_scissor();
  return had;
}

void love_graphics_target_size(int *width, int *height) {
  *width = (int)ceilf(target_width);
  *height = (int)ceilf(target_height);
}

/* Opacity layers render into framebuffer textures the size of the target. */

typedef struct {
  LoveTexture texture;
  GLuint framebuffer, previous_framebuffer;
  LoveTexture *previous_canvas;
  float units_w, units_h;
  int x, y, flipped;
} Layer;

static Layer layers[16];

void love_graphics_stop(void) {
  release_frames();
  vertex_count = 0;
  if (started) {
#ifdef _WIN32
    release_window_framebuffer();
#endif
    for (size_t i = 0; i < sizeof layers / sizeof *layers; i++) {
      glDeleteFramebuffers(1, &layers[i].framebuffer);
      love_texture_destroy(&layers[i].texture);
    }
    love_texture_destroy(&white);
    glDeleteBuffers(1, &vertex_buffer);
    glDeleteVertexArrays(1, &vertex_array);
    glDeleteVertexArrays(1, &mesh_array);
    glDeleteBuffers(1, &mesh_buffer);
    mesh_array = mesh_buffer = 0;
    glDeleteProgram(program);
    if (array_shader.id) {
      glDeleteProgram(array_shader.id);
    }
    glDeleteFramebuffers(1, &targets_framebuffer);
    targets_framebuffer = 0;
  }
  free(tile_vertices);
  tile_vertices = NULL;
  tile_capacity = 0;
  free(vertices);
  vertices = NULL;
  vertex_capacity = 0;
  batch_texture = current_framebuffer = 0;
  vertex_buffer = vertex_array = program = 0;
#ifdef __ANDROID__
  stream_used = STREAM_VERTICES;
#endif
  target_canvas = depth_target = NULL;
  target_count = 0;
  canvas_texture = NULL;
  memset(layers, 0, sizeof layers);
  layer_depth = 0;
  memset(format_support, 0, sizeof format_support);
  screenshot_runtime = NULL;
  screenshot_count = 0;
  active_shader = NULL;
  memset(&array_shader, 0, sizeof array_shader);
  started = 0;
}

void love_graphics_layer_begin(void) {
  if (layer_depth == (int)(sizeof layers / sizeof *layers)) {
    zx_error("love: too many nested opacity layers");
  }
  love_graphics_flush();
  Layer *layer = &layers[layer_depth++];
  if (layer->texture.id &&
      (layer->texture.width != view_width || layer->texture.height != view_height)) {
    glDeleteFramebuffers(1, &layer->framebuffer);
    love_texture_destroy(&layer->texture);
  }
  if (!layer->texture.id) {
    layer->texture = love_texture_create(view_width, view_height, NULL, 1);
    glGenFramebuffers(1, &layer->framebuffer);
    glBindFramebuffer(GL_FRAMEBUFFER, layer->framebuffer);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                           layer->texture.id, 0);
  }
  layer->previous_framebuffer = current_framebuffer;
  layer->previous_canvas = canvas_texture;
  layer->units_w = target_width;
  layer->units_h = target_height;
  layer->x = view_x;
  layer->y = view_y;
  layer->flipped = view_flipped;
  glBindFramebuffer(GL_FRAMEBUFFER, layer->framebuffer);
  current_framebuffer = layer->framebuffer;
  canvas_texture = &layer->texture;
  projection(layer->units_w, layer->units_h, 1, 0, 0, view_width, view_height);
  glDisable(GL_SCISSOR_TEST);
  glClearColor(0, 0, 0, 0);
  glClear(GL_COLOR_BUFFER_BIT);
  apply_scissor();
}

void love_graphics_layer_end(float alpha) {
  if (!layer_depth) {
    zx_error("love: opacity layer ended without a beginning");
  }
  love_graphics_flush();
  Layer *layer = &layers[--layer_depth];
  glBindFramebuffer(GL_FRAMEBUFFER, layer->previous_framebuffer);
  current_framebuffer = layer->previous_framebuffer;
  canvas_texture = layer->previous_canvas;
  projection(layer->units_w, layer->units_h, layer->flipped, layer->x, layer->y,
             layer->texture.width, layer->texture.height);
  apply_scissor();
  float w = layer->units_w, h = layer->units_h;
  float xy[] = {0, 0, w, 0, w, h, 0, 0, w, h, 0, h};
  float uv[] = {0, 0, 1, 0, 1, 1, 0, 0, 1, 1, 0, 1};
  int previous_premultiplied = STATE.premultiplied;
  STATE.premultiplied = 1;
  apply_blend(BLEND_ALPHA);
  love_graphics_mesh(&layer->texture, xy, uv, 6,
                     (LoveColor){alpha, alpha, alpha, alpha});
  love_graphics_flush();
  STATE.premultiplied = previous_premultiplied;
  apply_blend(STATE.blend);
}

LoveColor love_graphics_color(void) {
  return STATE.color;
}

const LoveMatrix *love_graphics_transform(void) {
  return &STATE.transform;
}

float love_line_width(void) {
  return STATE.line_width;
}

int love_line_smooth(void) {
  return !STATE.rough_line;
}

LoveMatrix love_matrix_multiply(LoveMatrix p, LoveMatrix q) {
  return zm_concat(p, q);
}

/* LÖVE's draw transform: translate, rotate, scale, shear, then origin. */
LoveMatrix love_matrix_compose(double x, double y, double angle, double sx, double sy,
                               double ox, double oy, double kx, double ky) {
  double c = cos(angle), s = sin(angle);
  LoveMatrix m;
  m.a = (float)(c * sx - ky * s * sy);
  m.b = (float)(s * sx + ky * c * sy);
  m.c = (float)(kx * c * sx - s * sy);
  m.d = (float)(kx * s * sx + c * sy);
  m.e = (float)(x - ox * m.a - oy * m.c);
  m.f = (float)(y - ox * m.b - oy * m.d);
  return m;
}

void love_graphics_begin_frame(void) {
  if (vertex_count || recording_frame) {
    love_graphics_flush();
  }
#ifdef _WIN32
  if (!canvas_texture && !layer_depth) {
    bind_window_framebuffer();
  }
#endif
  STATE.transform = (LoveMatrix){1, 0, 0, 1, 0, 0};
  glDisable(GL_SCISSOR_TEST);
  if (inset_top || inset_bottom) {
    glClearColor(0, 0, 0, 1);
    clear_buffers();
    glEnable(GL_SCISSOR_TEST);
    glScissor(view_x, view_y, view_width, view_height);
  }
  glClearColor(background.r, background.g, background.b, background.a);
  if (!record_window_frame()) {
    clear_buffers();
  }
  apply_scissor();
}

static const char *screenshot_format(ZxRuntime *r, ZxValue filename) {
  char *path = love_string(r, &filename, 1, 0, NULL, "captureScreenshot");
  char *extension = strrchr(path, '.');
  const char *format = NULL;
  if (extension) {
    extension++;
    for (char *p = extension; *p; p++) {
      *p = (char)tolower((unsigned char)*p);
    }
    static const char *const formats[] = {"png", "bmp", "tga", "jpg"};
    for (size_t i = 0; i < sizeof formats / sizeof *formats; i++) {
      if (!strcmp(formats[i], extension)) {
        format = formats[i];
      }
    }
  }
  free(path);
  if (!format) {
    zx_error("Unsupported screenshot filename extension");
  }
  return format;
}

LOVE_NATIVE(capture_screenshot) {
  love_boot(r);
  ZxValue destination = love_argument(args, n, 0);
  if (destination.type != ZX_FUNCTION && destination.type != ZX_STRING) {
    zx_error("Expected a filename or screenshot callback");
  }
  if (destination.type == ZX_STRING) {
    screenshot_format(r, destination);
  }
  if (screenshot_runtime && screenshot_runtime != r) {
    zx_error("A screenshot is pending in another runtime");
  }
  ZxValue queue = love_registry(r, "graphics.screenshots");
  if (!screenshot_count) {
    queue = zlua_table(r, 0, 0);
    love_set_registry(r, "graphics.screenshots", queue);
  }
  screenshot_runtime = r;
  zlua_table_set(r, queue, zx_number(++screenshot_count), destination);
  return love_nothing(r);
}

static void deliver_screenshots(int x, int y, int width, int height) {
  if (!screenshot_count) {
    return;
  }
  ZxRuntime *r = screenshot_runtime;
  size_t count = screenshot_count;
  ZxValue values[] = {love_registry(r, "graphics.screenshots"), zx_void(), zx_void(),
                      zx_void()};
  ZxRoots roots = {r->roots, values, sizeof values / sizeof *values};
  r->roots = &roots;
  screenshot_runtime = NULL;
  screenshot_count = 0;
  love_set_registry(r, "graphics.screenshots", zx_void());
  if (width <= 0 || height <= 0 || (size_t)width > SIZE_MAX / 4 / (size_t)height) {
    zx_error("Invalid screenshot dimensions");
  }
  size_t stride = (size_t)width * 4;
  unsigned char *pixels = malloc(stride * height);
  unsigned char *row = malloc(stride);
  if (!pixels || !row) {
    free(pixels);
    free(row);
    zx_error("out of memory");
  }
  glReadPixels(x, y, width, height, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
  if (glGetError() != GL_NO_ERROR) {
    free(pixels);
    free(row);
    zx_error("Could not read screenshot pixels");
  }
  for (int i = 0; i < height / 2; i++) {
    unsigned char *top = pixels + stride * i;
    unsigned char *bottom = pixels + stride * (height - 1 - i);
    memcpy(row, top, stride);
    memcpy(top, bottom, stride);
    memcpy(bottom, row, stride);
  }
  free(row);
  for (int i = 0; i < height; i++) {
    for (size_t j = 3; j < stride; j += 4) {
      pixels[stride * i + j] = 255;
    }
  }
  values[1] = love_image_data(r, width, height, pixels);
  for (size_t i = 1; i <= count; i++) {
    ZxValue destination = zlua_table_get(values[0], zx_number(i));
    int ok;
    if (destination.type == ZX_FUNCTION) {
      ok = zx_protected_call(r, destination, values + 1, 1, &values[3]);
    } else {
      values[2] = love_text(r, screenshot_format(r, destination));
      ZxValue encoder = zlua_index(r, values[1], love_text(r, "encode"));
      ZxValue encode_args[] = {values[1], values[2], destination};
      ok = zx_protected_call(r, encoder, encode_args, 3, &values[3]);
    }
    if (!ok) {
      r->roots = roots.parent;
      zx_throw(r, values[3]);
    }
  }
  r->roots = roots.parent;
}

void love_graphics_present(void) {
  if (canvas_texture) {
    zx_error("Cannot present while a Canvas is active");
  }
  if (record_window_batch()) {
    submit_window_frame(1);
  } else {
    love_graphics_flush();
  }
#ifdef _WIN32
  if (window_framebuffer && surface_width > 0 && surface_height > 0) {
    glDisable(GL_SCISSOR_TEST);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, window_framebuffer);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
    glBlitFramebuffer(0, 0, surface_width, surface_height, 0, 0, surface_width,
                      surface_height, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glBindFramebuffer(GL_FRAMEBUFFER, current_framebuffer);
    apply_scissor();
  }
#endif
  if (screenshot_count) {
#ifdef _WIN32
    glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
#endif
    deliver_screenshots(view_x, view_y, view_width, view_height);
#ifdef _WIN32
    glBindFramebuffer(GL_READ_FRAMEBUFFER, current_framebuffer);
#endif
  }
  love_window_present();
  draw_calls = batched_draws = shader_switches = canvas_switches = 0;
}

/* Drawing parameters */

static LoveColor color_arguments(ZxRuntime *r, const ZxValue *args, size_t n,
                                 const char *function) {
  ZxValue first = love_argument(args, n, 0);
  if (zlua_is_table(first)) {
    double c[4] = {1, 1, 1, 1};
    for (int i = 0; i < 4; i++) {
      double number;
      if (zlua_tonumber(r, zlua_table_get(first, zx_number(i + 1)), &number)) {
        c[i] = number;
      } else if (i < 3) {
        zx_error("bad argument #1 to '%s' (expected four numbers)", function);
      }
    }
    return (LoveColor){(float)c[0], (float)c[1], (float)c[2], (float)c[3]};
  }
  return (LoveColor){(float)love_number(r, args, n, 0, function),
                     (float)love_number(r, args, n, 1, function),
                     (float)love_number(r, args, n, 2, function),
                     (float)love_optional(r, args, n, 3, 1, function)};
}

static ZxValue color_values(ZxRuntime *r, LoveColor c) {
  ZxValue values[] = {zx_number(c.r), zx_number(c.g), zx_number(c.b), zx_number(c.a)};
  return zlua_pack(r, values, 4);
}

LOVE_NATIVE(set_color) {
  (void)self;
  STATE.color = color_arguments(r, args, n, "setColor");
  return love_nothing(r);
}

LOVE_NATIVE(get_color) {
  (void)self;
  (void)args;
  (void)n;
  return color_values(r, STATE.color);
}

LOVE_NATIVE(set_background_color) {
  (void)self;
  background = color_arguments(r, args, n, "setBackgroundColor");
  return love_nothing(r);
}

LOVE_NATIVE(get_background_color) {
  (void)self;
  (void)args;
  (void)n;
  return color_values(r, background);
}

LOVE_NATIVE(clear) {
  (void)self;
  love_boot(r);
  love_graphics_flush();
  LoveColor c = background;
  int has_color = n && !love_is_nil(args[0]) && args[0].type != ZX_BOOLEAN;
  if (has_color) {
    c = color_arguments(r, args, n, "clear");
  }
  size_t tests_at = has_color && !zlua_is_table(args[0]) ? 4 : 1;
  ZxValue stencil = love_argument(args, n, tests_at);
  ZxValue clear_depth = love_argument(args, n, tests_at + 1);
  int stencil_value = stencil.type == ZX_NUMBER
                          ? love_image_integer(r, &stencil, 1, 0, "clear stencil")
                          : 0;
  double depth_value = clear_depth.type == ZX_NUMBER ? clear_depth.number : 1;
  if (!isfinite(depth_value)) {
    zx_error("Invalid depth clear value");
  }
  GLbitfield mask =
      !n || args[0].type != ZX_BOOLEAN || zlua_truth(args[0]) ? GL_COLOR_BUFFER_BIT : 0;
  mask |= stencil.type != ZX_BOOLEAN || zlua_truth(stencil) ? GL_STENCIL_BUFFER_BIT : 0;
  mask |= clear_depth.type != ZX_BOOLEAN || zlua_truth(clear_depth)
              ? GL_DEPTH_BUFFER_BIT
              : 0;
  glClearColor(c.r, c.g, c.b, c.a);
  glClearStencil(stencil_value);
#ifdef _WIN32
  glClearDepth(depth_value);
#else
  glClearDepthf((GLfloat)depth_value);
#endif
  glDepthMask(GL_TRUE);
  glClear(mask);
  glDepthMask(STATE.write_depth);
  glClearStencil(0);
#ifdef _WIN32
  glClearDepth(1);
#else
  glClearDepthf(1);
#endif
  return love_nothing(r);
}

LOVE_NATIVE(present) {
  (void)self;
  (void)args;
  (void)n;
  love_graphics_present();
  return love_nothing(r);
}

LOVE_NATIVE(origin) {
  (void)self;
  (void)args;
  (void)n;
  STATE.transform = (LoveMatrix){1, 0, 0, 1, 0, 0};
  return love_nothing(r);
}

LOVE_NATIVE(translate) {
  (void)self;
  LoveMatrix t = {1,
                  0,
                  0,
                  1,
                  (float)love_number(r, args, n, 0, "translate"),
                  (float)love_number(r, args, n, 1, "translate")};
  STATE.transform = love_matrix_multiply(STATE.transform, t);
  return love_nothing(r);
}

LOVE_NATIVE(rotate) {
  (void)self;
  double angle = love_number(r, args, n, 0, "rotate");
  float c = (float)cos(angle), s = (float)sin(angle);
  STATE.transform =
      love_matrix_multiply(STATE.transform, (LoveMatrix){c, s, -s, c, 0, 0});
  return love_nothing(r);
}

LOVE_NATIVE(scale) {
  (void)self;
  double sx = love_number(r, args, n, 0, "scale");
  double sy = love_optional(r, args, n, 1, sx, "scale");
  STATE.transform = love_matrix_multiply(
      STATE.transform, (LoveMatrix){(float)sx, 0, 0, (float)sy, 0, 0});
  return love_nothing(r);
}

LOVE_NATIVE(shear) {
  (void)self;
  float kx = (float)love_number(r, args, n, 0, "shear");
  float ky = (float)love_number(r, args, n, 1, "shear");
  STATE.transform =
      love_matrix_multiply(STATE.transform, (LoveMatrix){1, ky, kx, 1, 0, 0});
  return love_nothing(r);
}

LOVE_NATIVE(push) {
  (void)self;
  if (depth + 1 >= (int)(sizeof states / sizeof *states)) {
    zx_error("Maximum stack depth reached (more pushes than pops?)");
  }
  int all = 0;
  if (!love_is_nil(love_argument(args, n, 0))) {
    char *kind = love_string(r, args, n, 0, NULL, "push");
    all = !strcmp(kind, "all");
    int valid = all || !strcmp(kind, "transform");
    free(kind);
    if (!valid) {
      zx_error("Invalid graphics stack type");
    }
  }
  states[depth + 1] = states[depth];
  depth++;
  STATE.pushed_all = all;
  if (all) {
    love_set_registry(r, "pushed_font", love_registry(r, "font"));
    char key[40];
    snprintf(key, sizeof key, "graphics.pushed_shader.%d", depth);
    love_set_registry(r, key, love_registry(r, "graphics.shader"));
  }
  return love_nothing(r);
}

LOVE_NATIVE(pop) {
  (void)self;
  (void)args;
  (void)n;
  if (depth == 0) {
    zx_error("Minimum stack depth reached (more pops than pushes?)");
  }
  int mask = STATE.mask;
  int blend = STATE.blend, scissor = STATE.scissor;
  int premultiplied = STATE.premultiplied;
  if (!STATE.pushed_all) {
    State current = STATE;
    depth--;
    current.transform = STATE.transform;
    current.pushed_all = STATE.pushed_all;
    STATE = current;
    return love_nothing(r);
  }
  love_set_registry(r, "font", love_registry(r, "pushed_font"));
  char key[40];
  snprintf(key, sizeof key, "graphics.pushed_shader.%d", depth);
  ZxValue shader = love_registry(r, key);
  set_shader(r, self, &shader, 1);
  love_set_registry(r, key, zx_void());
  love_graphics_flush();
  depth--;
  apply_tests();
  if (mask != STATE.mask) {
    love_graphics_flush();
    apply_mask();
  }
  if (blend != STATE.blend || premultiplied != STATE.premultiplied) {
    love_graphics_flush();
    apply_blend(STATE.blend);
  }
  if (scissor || STATE.scissor) {
    love_graphics_flush();
    apply_scissor();
  }
  return love_nothing(r);
}

LOVE_NATIVE(transform_point) {
  (void)self;
  float out[2];
  love_graphics_point(STATE.transform,
                      (float)love_number(r, args, n, 0, "transformPoint"),
                      (float)love_number(r, args, n, 1, "transformPoint"), out);
  ZxValue values[] = {zx_number(out[0]), zx_number(out[1])};
  return zlua_pack(r, values, 2);
}

LOVE_NATIVE(inverse_transform_point) {
  (void)self;
  LoveMatrix m = STATE.transform;
  double det = m.a * m.d - m.b * m.c;
  double x = love_number(r, args, n, 0, "inverseTransformPoint") - m.e;
  double y = love_number(r, args, n, 1, "inverseTransformPoint") - m.f;
  ZxValue values[] = {zx_number((m.d * x - m.c * y) / det),
                      zx_number((-m.b * x + m.a * y) / det)};
  return zlua_pack(r, values, 2);
}

LOVE_NATIVE(set_line_width) {
  (void)self;
  STATE.line_width = (float)love_number(r, args, n, 0, "setLineWidth");
  return love_nothing(r);
}

LOVE_NATIVE(get_line_width) {
  (void)r;
  (void)self;
  (void)args;
  (void)n;
  return zx_number(STATE.line_width);
}

LOVE_NATIVE(set_point_size) {
  (void)self;
  STATE.point_size = (float)love_number(r, args, n, 0, "setPointSize");
  return love_nothing(r);
}

float love_point_size(void) {
  return STATE.point_size;
}

LOVE_NATIVE(get_point_size) {
  (void)r;
  (void)self;
  (void)args;
  (void)n;
  return zx_number(STATE.point_size);
}

LOVE_NATIVE(set_line_style) {
  (void)self;
  char *name = love_string(r, args, n, 0, NULL, "setLineStyle");
  int rough = !strcmp(name, "rough");
  int valid = rough || !strcmp(name, "smooth");
  free(name);
  if (!valid) {
    zx_error("Invalid line style (expected 'rough' or 'smooth')");
  }
  STATE.rough_line = rough;
  return love_nothing(r);
}

static const char *const line_joins[] = {"miter", "bevel", "none", NULL};

LOVE_NATIVE(set_line_join) {
  STATE.line_join = option(r, args, n, 0, line_joins, "setLineJoin");
  return love_nothing(r);
}

LOVE_NATIVE(get_line_join) {
  return love_text(r, line_joins[STATE.line_join]);
}

int love_line_join(void) {
  return STATE.line_join;
}

LOVE_NATIVE(set_wireframe) {
  love_graphics_flush();
  STATE.wireframe = love_boolean(args, n, 0, 0);
  return love_nothing(r);
}

LOVE_NATIVE(is_wireframe) {
  return zx_boolean(STATE.wireframe);
}

LOVE_NATIVE(get_line_style) {
  (void)self;
  (void)args;
  (void)n;
  return love_text(r, STATE.rough_line ? "rough" : "smooth");
}

LOVE_NATIVE(set_blend_mode) {
  (void)self;
  char *name = love_string(r, args, n, 0, NULL, "setBlendMode");
  int mode = -1;
  int legacy_premultiplied = 0;
  if (!strcmp(name, "additive")) {
    mode = BLEND_ADD;
  } else if (!strcmp(name, "subtractive")) {
    mode = BLEND_SUBTRACT;
  } else if (!strcmp(name, "multiplicative")) {
    mode = BLEND_MULTIPLY;
    legacy_premultiplied = 1;
  } else if (!strcmp(name, "premultiplied")) {
    mode = BLEND_ALPHA;
    legacy_premultiplied = 1;
  }
  for (int i = 0; blend_names[i]; i++) {
    if (!strcmp(name, blend_names[i])) {
      mode = i;
    }
  }
  free(name);
  if (mode < 0) {
    zx_error("Invalid blend mode");
  }
  char *alpha = love_is_nil(love_argument(args, n, 1))
                    ? NULL
                    : love_string(r, args, n, 1, NULL, "setBlendMode");
  int premultiplied = alpha ? !strcmp(alpha, "premultiplied") : legacy_premultiplied;
  int valid = !alpha || premultiplied || !strcmp(alpha, "alphamultiply");
  free(alpha);
  if (!valid) {
    zx_error("Invalid blend alpha mode");
  }
  if (!premultiplied &&
      (mode == BLEND_MULTIPLY || mode == BLEND_LIGHTEN || mode == BLEND_DARKEN)) {
    zx_error("This blend mode requires premultiplied alpha");
  }
  if (STATE.premultiplied == premultiplied && STATE.blend == mode) {
    return love_nothing(r);
  }
  love_graphics_flush();
  STATE.premultiplied = premultiplied;
  STATE.blend = mode;
  apply_blend(mode);
  return love_nothing(r);
}

LOVE_NATIVE(get_blend_mode) {
  (void)self;
  (void)args;
  (void)n;
  ZxValue values[] = {
      love_text(r, blend_names[STATE.blend]),
      love_text(r, STATE.premultiplied ? "premultiplied" : "alphamultiply")};
  return zlua_pack(r, values, 2);
}

/* Recorded batches keep the clip they were drawn with. Close the current one
   instead of drawing the whole frame when only the clip changes. */
static void close_batch(void) {
  if (!record_window_batch()) {
    love_graphics_flush();
  }
}

LOVE_NATIVE(set_scissor) {
  (void)self;
  if (!STATE.scissor && love_is_nil(love_argument(args, n, 0))) {
    return love_nothing(r);
  }
  close_batch();
  if (love_is_nil(love_argument(args, n, 0))) {
    STATE.scissor = 0;
  } else {
    STATE.scissor = 1;
    for (int i = 0; i < 4; i++) {
      STATE.scissor_rect[i] =
          (int)floor(love_number(r, args, n, (size_t)i, "setScissor"));
    }
    if (STATE.scissor_rect[2] < 0) {
      STATE.scissor_rect[2] = 0;
    }
    if (STATE.scissor_rect[3] < 0) {
      STATE.scissor_rect[3] = 0;
    }
  }
  apply_scissor();
  return love_nothing(r);
}

LOVE_NATIVE(intersect_scissor) {
  (void)self;
  int x = (int)love_number(r, args, n, 0, "intersectScissor");
  int y = (int)love_number(r, args, n, 1, "intersectScissor");
  int w = (int)love_number(r, args, n, 2, "intersectScissor");
  int h = (int)love_number(r, args, n, 3, "intersectScissor");
  if (STATE.scissor) {
    int x2 = fmin(x + w, STATE.scissor_rect[0] + STATE.scissor_rect[2]);
    int y2 = fmin(y + h, STATE.scissor_rect[1] + STATE.scissor_rect[3]);
    x = fmax(x, STATE.scissor_rect[0]);
    y = fmax(y, STATE.scissor_rect[1]);
    w = x2 - x;
    h = y2 - y;
  }
  close_batch();
  STATE.scissor = 1;
  STATE.scissor_rect[0] = x;
  STATE.scissor_rect[1] = y;
  STATE.scissor_rect[2] = w > 0 ? w : 0;
  STATE.scissor_rect[3] = h > 0 ? h : 0;
  apply_scissor();
  return love_nothing(r);
}

LOVE_NATIVE(get_scissor) {
  (void)self;
  (void)args;
  (void)n;
  if (!STATE.scissor) {
    return zx_void();
  }
  ZxValue values[] = {
      zx_number(STATE.scissor_rect[0]), zx_number(STATE.scissor_rect[1]),
      zx_number(STATE.scissor_rect[2]), zx_number(STATE.scissor_rect[3])};
  return zlua_pack(r, values, 4);
}

/* The drawing area: a canvas while one is set; for a guest, the area its
   host gave it; otherwise the window. */
static void area(ZxRuntime *r, double *width, double *height) {
  love_boot(r);
  if (canvas_texture) {
    *width = floorf(target_width);
    *height = floorf(target_height);
  } else if (love_guest(r)) {
    ZxValue given = r->viewport ? r->viewport(r) : zx_void();
    ZxValue w =
        given.type == ZX_OBJECT ? zx_get(r, given, zx_utf8(r, "width")) : zx_void();
    ZxValue h =
        given.type == ZX_OBJECT ? zx_get(r, given, zx_utf8(r, "height")) : zx_void();
    *width = w.type == ZX_NUMBER ? w.number : 0;
    *height = h.type == ZX_NUMBER ? h.number : 0;
  } else {
    *width = window_width;
    *height = window_height;
  }
}

LOVE_NATIVE(get_width) {
  (void)self;
  (void)args;
  (void)n;
  double width, height;
  area(r, &width, &height);
  return zx_number(width);
}

LOVE_NATIVE(get_height) {
  (void)self;
  (void)args;
  (void)n;
  double width, height;
  area(r, &width, &height);
  return zx_number(height);
}

LOVE_NATIVE(get_dimensions) {
  (void)self;
  (void)args;
  (void)n;
  double width, height;
  area(r, &width, &height);
  ZxValue values[] = {zx_number(width), zx_number(height)};
  return zlua_pack(r, values, 2);
}

LOVE_NATIVE(get_pixel_width) {
  love_boot(r);
  return zx_number(view_width);
}

LOVE_NATIVE(get_pixel_height) {
  love_boot(r);
  return zx_number(view_height);
}

LOVE_NATIVE(get_pixel_dimensions) {
  love_boot(r);
  ZxValue values[] = {zx_number(view_width), zx_number(view_height)};
  return zlua_pack(r, values, 2);
}

LOVE_NATIVE(get_stack_depth) {
  return zx_number(depth);
}

LOVE_NATIVE(flush_batch) {
  love_graphics_flush();
  return love_nothing(r);
}

LOVE_NATIVE(get_dpi_scale) {
  (void)r;
  (void)self;
  (void)args;
  (void)n;
  return zx_number(dpi_scale);
}

LOVE_NATIVE(set_default_filter) {
  (void)self;
  char *filter = love_string(r, args, n, 0, NULL, "setDefaultFilter");
  default_nearest = !strcmp(filter, "nearest");
  free(filter);
  return love_nothing(r);
}

LOVE_NATIVE(get_default_filter) {
  (void)self;
  (void)args;
  (void)n;
  ZxValue name = love_text(r, default_nearest ? "nearest" : "linear");
  ZxValue values[] = {name, name, zx_number(1)};
  return zlua_pack(r, values, 3);
}

LOVE_NATIVE(is_active) {
  (void)r;
  (void)self;
  (void)args;
  (void)n;
  return zx_boolean(started && love_window_is_open());
}

LOVE_NATIVE(reset) {
  (void)self;
  (void)args;
  (void)n;
  love_graphics_flush();
  for (int i = 1; i <= depth; i++) {
    char key[40];
    snprintf(key, sizeof key, "graphics.pushed_shader.%d", i);
    love_set_registry(r, key, zx_void());
  }
  love_set_registry(r, "graphics.shader", zx_void());
  love_graphics_reset();
  return love_nothing(r);
}

/* love.graphics.draw(drawable, [quad], x, y, r, sx, sy, ox, oy, kx, ky) */
/* Meshes: polygons from vertex tables {x, y, u, v, r, g, b, a}, drawn as a
   fan, a strip or separate triangles, textured by an Image or Canvas. */

enum { LOVE_MAX_ATTRIBUTES = 16 };

typedef struct {
  char *name;
  unsigned char components, kind;
} MeshAttribute;

typedef struct {
  ZxValue mesh;
  int attribute, per_instance, disabled;
  char *name;
} AttachedAttribute;

typedef struct {
  AttachedAttribute values[LOVE_MAX_ATTRIBUTES];
  int count;
} MeshAttachments;

static const char *const attribute_kinds[] = {"float", "byte", "unorm16", NULL};
static const char *const attribute_steps[] = {"pervertex", "perinstance", NULL};
static const char *const attributes[] = {"VertexPosition", "VertexTexCoord",
                                         "VertexColor", NULL};

static void attachments_free(MeshAttachments *attachments) {
  for (int i = 0; i < attachments->count; i++) {
    free(attachments->values[i].name);
  }
}

static void attachments_trace(MeshAttachments *attachments, void (*mark)(ZxValue)) {
  for (int i = 0; i < attachments->count; i++) {
    mark(attachments->values[i].mesh);
  }
}

static AttachedAttribute *attached_attribute(MeshAttachments *attachments,
                                             const char *name) {
  for (int i = 0; i < attachments->count; i++) {
    if (!strcmp(attachments->values[i].name, name)) {
      return &attachments->values[i];
    }
  }
  return NULL;
}

typedef struct {
  float *xy, *uv;
  LoveColor *colors;
  size_t count;
  int mode, disabled;
  size_t *indices, mapped;
  ZmRange range;
  ZxValue texture;
  MeshAttribute format[LOVE_MAX_ATTRIBUTES];
  int attributes;
  float *custom;
  MeshAttachments attached;
} LoveMesh;

static void mesh_finalize(void *data) {
  LoveMesh *mesh = data;
  free(mesh->indices);
  free(mesh->xy);
  free(mesh->uv);
  free(mesh->colors);
  for (int i = 0; i < mesh->attributes; i++) {
    free(mesh->format[i].name);
  }
  free(mesh->custom);
  attachments_free(&mesh->attached);
  free(mesh);
}

static void mesh_trace(void *data, void (*mark)(ZxValue)) {
  LoveMesh *mesh = data;
  mark(mesh->texture);
  attachments_trace(&mesh->attached, mark);
}

const ZxClass love_mesh_class = {
    .name = "Mesh", .finalize = mesh_finalize, .trace = mesh_trace};

static double mesh_component(ZxRuntime *r, ZxValue vertex, int index, double fallback) {
  double number;
  ZxValue value = zlua_table_get(vertex, zx_number(index));
  if (love_is_nil(value)) {
    return fallback;
  }
  if (!zlua_tonumber(r, value, &number)) {
    zx_error("bad argument #1 to 'newMesh' (vertex component %d must be a number)",
             index);
  }
  return number;
}

LOVE_NATIVE(mesh_set_texture) {
  (void)self;
  LoveMesh *mesh = love_check(args, n, 0, &love_mesh_class, "setTexture");
  ZxValue texture = love_argument(args, n, 1);
  if (!love_is_nil(texture) && !love_drawable_texture(texture)) {
    zx_error("bad argument #1 to 'setTexture' (Texture expected, got %s)",
             zx_type_name(texture));
  }
  mesh->texture = love_is_nil(texture) ? zx_null() : texture;
  return love_nothing(r);
}

LOVE_NATIVE(mesh_get_texture) {
  (void)r;
  (void)self;
  LoveMesh *mesh = love_check(args, n, 0, &love_mesh_class, "getTexture");
  return mesh->texture;
}

LOVE_NATIVE(mesh_get_vertex_count) {
  (void)r;
  (void)self;
  LoveMesh *mesh = love_check(args, n, 0, &love_mesh_class, "getVertexCount");
  return zx_number((double)mesh->count);
}

static const char *const topologies[] = {"fan", "strip", "triangles", "points", NULL};

static size_t checked_index(double x, size_t count) {
  if (!(x >= 1 && x <= (double)count && x == floor(x))) {
    zx_error("Index out of range");
  }
  return (size_t)x - 1;
}

static ZmRange draw_range(ZxRuntime *r, const ZxValue *args, size_t n) {
  if (love_is_nil(love_argument(args, n, 1))) {
    return (ZmRange){0};
  }
  return (ZmRange){
      checked_index(love_number(r, args, n, 1, "setDrawRange"), INT32_MAX),
      checked_index(love_number(r, args, n, 2, "setDrawRange"), INT32_MAX) + 1};
}

static void set_components(ZxRuntime *r, LoveMesh *m, size_t i, int a, const ZxValue *v,
                           size_t n) {
  if (m->attributes) {
    int first = a ? a - 1 : 0, end = a ? a : m->attributes;
    float *destination = m->custom + (i * m->attributes + first) * 4;
    int input = 0;
    for (int attr = first; attr < end; attr++, destination += 4) {
      const MeshAttribute *entry = &m->format[attr];
      destination[3] = 1;
      for (int component = 0; component < entry->components; component++, input++) {
        double default_value = entry->kind ? 1 : 0;
        double value = n && zlua_is_table(*v)
                           ? mesh_component(r, v[0], input + 1, default_value)
                           : love_optional(r, v, n, input, default_value, "setVertex");
        if (entry->kind) {
          double units = entry->kind == 1 ? 255 : 65535;
          value = floor(fmin(1, fmax(0, value)) * units) / units;
        }
        destination[component] = (float)value;
      }
    }
    return;
  }
  int start = a == 2   ? 2
              : a == 3 ? 4
                       : 0,
      end = a == 0   ? 8
            : a == 1 ? 2
            : a == 2 ? 4
                     : 8;
  float data[8] = {0};
  for (int j = start; j < end; j++) {
    double d = j >= 4 ? 1 : 0;
    int k = j - start;
    if (n && zlua_is_table(*v)) {
      d = mesh_component(r, v[0], k + 1, d);
    } else {
      d = love_optional(r, v, n, k, d, "setVertex");
    }
    data[j] = j >= 4 ? zm_channel((float)d) / 255.f : (float)d;
  }
  if (!a || a == 1) {
    m->xy[i * 2] = data[0];
    m->xy[i * 2 + 1] = data[1];
  }
  if (!a || a == 2) {
    m->uv[i * 2] = data[2];
    m->uv[i * 2 + 1] = data[3];
  }
  if (!a || a == 3) {
    m->colors[i] = (LoveColor){data[4], data[5], data[6], data[7]};
  }
}

static ZxValue get_components(ZxRuntime *r, LoveMesh *m, size_t i, int a) {
  if (m->attributes) {
    ZxValue values[LOVE_MAX_ATTRIBUTES * 4];
    size_t count = 0;
    int first = a ? a - 1 : 0, end = a ? a : m->attributes;
    for (int index = first; index < end; index++) {
      const float *source = m->custom + (i * m->attributes + index) * 4;
      for (int j = 0; j < m->format[index].components; j++) {
        values[count++] = zx_number(source[j]);
      }
    }
    return love_values(r, values, count);
  }
  LoveColor c = m->colors[i];
  ZxValue v[] = {zx_number(m->xy[2 * i]), zx_number(m->xy[2 * i + 1]),
                 zx_number(m->uv[2 * i]), zx_number(m->uv[2 * i + 1]),
                 zx_number(c.r),          zx_number(c.g),
                 zx_number(c.b),          zx_number(c.a)};
  return love_values(r, v + (a == 2 ? 2 : a == 3 ? 4 : 0), !a ? 8 : a == 3 ? 4 : 2);
}

#define MESH LoveMesh *m = love_check(args, n, 0, &love_mesh_class, "Mesh")
#define VERTEX checked_index(love_number(r, args, n, 1, "Mesh"), m->count)
#define ATTRIBUTE                                                                      \
  (int)checked_index(love_number(r, args, n, 2, "Mesh"),                               \
                     m->attributes ? m->attributes : 3) +                              \
      1

LOVE_NATIVE(mesh_mode) {
  MESH;
  return love_text(r, topologies[m->mode]);
}

LOVE_NATIVE(mesh_set_mode) {
  MESH;
  m->mode = option(r, args, n, 1, topologies, "setDrawMode");
  return love_nothing(r);
}

LOVE_NATIVE(mesh_range) {
  MESH;
  if (!m->range.count) {
    return zx_null();
  }
  return love_values(
      r, (ZxValue[]){zx_number(m->range.first + 1), zx_number(m->range.count)}, 2);
}

LOVE_NATIVE(mesh_set_range) {
  MESH;
  m->range = draw_range(r, args, n);
  return love_nothing(r);
}

LOVE_NATIVE(mesh_vertex) {
  MESH;
  return get_components(r, m, VERTEX, 0);
}

LOVE_NATIVE(mesh_attribute) {
  MESH;
  return get_components(r, m, VERTEX, ATTRIBUTE);
}

LOVE_NATIVE(mesh_set_vertex) {
  MESH;
  size_t i = VERTEX;
  if (n < 3) {
    zx_error("Expected vertex");
  }
  set_components(r, m, i, 0, args + 2, n - 2);
  return love_nothing(r);
}

LOVE_NATIVE(mesh_set_attribute) {
  MESH;
  size_t i = VERTEX;
  int a = ATTRIBUTE;
  if (n < 4) {
    zx_error("Expected attribute");
  }
  set_components(r, m, i, a, args + 3, n - 3);
  return love_nothing(r);
}

LOVE_NATIVE(mesh_set_vertices) {
  MESH;
  if (!zlua_is_table(love_argument(args, n, 1))) {
    zx_error("Expected vertices");
  }
  size_t first =
             checked_index(love_optional(r, args, n, 2, 1, "setVertices"), m->count),
         count = zlua_table_length(args[1]);
  if (count > m->count - first) {
    zx_error("Too many vertices");
  }
  for (size_t i = 0; i < count; i++) {
    ZxValue v = zlua_table_get(args[1], zx_number(i + 1));
    if (!zlua_is_table(v)) {
      zx_error("Expected vertex");
    }
    set_components(r, m, i + first, 0, &v, 1);
  }
  return love_nothing(r);
}

static int mesh_attribute_index(const LoveMesh *m, const char *name) {
  int count = m->attributes ? m->attributes : 3;
  for (int i = 0; i < count; i++) {
    const char *attribute = m->attributes ? m->format[i].name : attributes[i];
    if (!strcmp(attribute, name)) {
      return i;
    }
  }
  return -1;
}

static void attach_attribute(ZxRuntime *r, MeshAttachments *attachments,
                             const ZxValue *args, size_t n, const char *method,
                             int sprite) {
  LoveMesh *source = love_check(args, n, 2, &love_mesh_class, method);
  int per_instance = !sprite && !love_is_nil(love_argument(args, n, 3))
                         ? option(r, args, n, 3, attribute_steps, method)
                         : 0;
  char *name = love_string(r, args, n, 1, NULL, method);
  char *source_name = !sprite && !love_is_nil(love_argument(args, n, 4))
                          ? love_string(r, args, n, 4, NULL, method)
                          : NULL;
  int attribute = mesh_attribute_index(source, source_name ? source_name : name);
  free(source_name);
  AttachedAttribute *previous = attached_attribute(attachments, name);
  if (attribute < 0 || (!previous && attachments->count == LOVE_MAX_ATTRIBUTES)) {
    free(name);
    zx_error("Invalid or unavailable source mesh attribute");
  }
  if (previous) {
    free(previous->name);
  } else {
    previous = &attachments->values[attachments->count++];
  }
  *previous = (AttachedAttribute){args[2], attribute, per_instance, 0, name};
}

LOVE_NATIVE(mesh_attach) {
  MESH;
  attach_attribute(r, &m->attached, args, n, "attachAttribute", 0);
  return love_nothing(r);
}

LOVE_NATIVE(mesh_detach) {
  MESH;
  char *name = love_string(r, args, n, 1, NULL, "detachAttribute");
  AttachedAttribute *attribute = attached_attribute(&m->attached, name);
  free(name);
  if (attribute) {
    free(attribute->name);
    memmove(attribute, attribute + 1,
            (size_t)(&m->attached.values[--m->attached.count] - attribute) *
                sizeof *attribute);
  }
  return zx_boolean(attribute != NULL);
}

static int mesh_attribute_bit(ZxRuntime *r, LoveMesh *m, const ZxValue *args, size_t n,
                              AttachedAttribute **link) {
  char *name = love_string(r, args, n, 1, NULL, "Mesh attribute");
  *link = attached_attribute(&m->attached, name);
  int index = mesh_attribute_index(m, name);
  free(name);
  if (!*link && index < 0) {
    zx_error("Unknown mesh attribute");
  }
  return index < 0 ? 0 : 1 << index;
}

LOVE_NATIVE(mesh_enabled) {
  MESH;
  AttachedAttribute *link;
  int bit = mesh_attribute_bit(r, m, args, n, &link);
  return zx_boolean(link ? !link->disabled : !(m->disabled & bit));
}

LOVE_NATIVE(mesh_enable) {
  MESH;
  AttachedAttribute *link;
  int bit = mesh_attribute_bit(r, m, args, n, &link);
  int enabled = love_boolean(args, n, 2, 1);
  if (link) {
    link->disabled = !enabled;
  } else if (enabled) {
    m->disabled &= ~bit;
  } else {
    m->disabled |= bit;
  }
  return love_nothing(r);
}

LOVE_NATIVE(mesh_format) {
  MESH;
  int count = m->attributes ? m->attributes : 3;
  ZxValue values[] = {zlua_table(r, count, 0), zx_void()};
  ZxRoots roots = {r->roots, values, 2};
  r->roots = &roots;
  for (int i = 0; i < count; i++) {
    const MeshAttribute *entry = &m->format[i];
    values[1] = zlua_table(r, 3, 0);
    zlua_table_set(r, values[1], zx_number(1),
                   love_text(r, m->attributes ? entry->name : attributes[i]));
    zlua_table_set(r, values[1], zx_number(2),
                   love_text(r, attribute_kinds[m->attributes ? entry->kind : i == 2]));
    zlua_table_set(r, values[1], zx_number(3),
                   zx_number(m->attributes ? entry->components
                             : i == 2      ? 4
                                           : 2));
    zlua_table_set(r, values[0], zx_number(i + 1), values[1]);
  }
  r->roots = roots.parent;
  return values[0];
}

LOVE_NATIVE(mesh_map) {
  MESH;
  if (!m->indices) {
    return zx_null();
  }
  ZxValue t = zlua_table(r, m->mapped, 0);
  for (size_t i = 0; i < m->mapped; i++) {
    zlua_table_set(r, t, zx_number(i + 1), zx_number(m->indices[i] + 1));
  }
  return t;
}

LOVE_NATIVE(mesh_set_map) {
  MESH;
  ZxValue v = love_argument(args, n, 1);
  if (v.type == ZX_STRING || v.type == ZX_USERDATA) {
    static const char *const types[] = {"uint16", "uint32", NULL};
    int size = option(r, args, n, 2, types, "setVertexMap") ? 4 : 2;
    size_t bytes = 0;
    char *owned =
        v.type == ZX_STRING ? love_string(r, &v, 1, 0, &bytes, "setVertexMap") : NULL;
    const unsigned char *raw =
        owned ? (const unsigned char *)owned : love_data_bytes(v, &bytes);
    if (!raw || !bytes || bytes % size || bytes / size > INT_MAX / 6) {
      free(owned);
      zx_error("Invalid vertex map byte length");
    }
    size_t count = bytes / size;
    size_t *indices = malloc(count * sizeof *indices);
    if (!indices) {
      free(owned);
      zx_error("out of memory");
    }
    for (size_t i = 0; i < count; i++) {
      uint32_t index = 0;
      for (int j = 0; j < size; j++) {
        index |= (uint32_t)raw[i * size + j] << (j * 8);
      }
      if (index >= m->count) {
        free(owned);
        free(indices);
        zx_error("Vertex map index out of range");
      }
      indices[i] = index;
    }
    free(owned);
    free(m->indices);
    m->indices = indices;
    m->mapped = count;
    return love_nothing(r);
  }
  int table = zlua_is_table(v);
  size_t count = love_is_nil(v) ? 0 : table ? zlua_table_length(v) : n - 1;
  for (size_t i = 0; i < count; i++) {
    ZxValue x = table ? zlua_table_get(v, zx_number(i + 1)) : args[i + 1];
    checked_index(love_number(r, &x, 1, 0, "setVertexMap"), m->count);
  }
  size_t *indices = count ? calloc(count, sizeof(*indices)) : NULL;
  if (count && !indices) {
    zx_error("out of memory");
  }
  for (size_t i = 0; i < count; i++) {
    ZxValue x = table ? zlua_table_get(v, zx_number(i + 1)) : args[i + 1];
    indices[i] = checked_index(love_number(r, &x, 1, 0, "setVertexMap"), m->count);
  }
  free(m->indices);
  m->indices = indices;
  m->mapped = count;
  return love_nothing(r);
}

LOVE_NATIVE(mesh_flush) {
  love_check(args, n, 0, &love_mesh_class, "flush");
  love_graphics_flush();
  return love_nothing(r);
}

#undef MESH
#undef VERTEX
#undef ATTRIBUTE

static const LoveFunction mesh_methods[] = {
    {"Mesh", "attachAttribute", mesh_attach},
    {"Mesh", "detachAttribute", mesh_detach},
    {"Mesh", "getDrawMode", mesh_mode},
    {"Mesh", "setDrawMode", mesh_set_mode},
    {"Mesh", "getDrawRange", mesh_range},
    {"Mesh", "setDrawRange", mesh_set_range},
    {"Mesh", "getVertex", mesh_vertex},
    {"Mesh", "getVertexAttribute", mesh_attribute},
    {"Mesh", "setVertex", mesh_set_vertex},
    {"Mesh", "setVertexAttribute", mesh_set_attribute},
    {"Mesh", "setVertices", mesh_set_vertices},
    {"Mesh", "isAttributeEnabled", mesh_enabled},
    {"Mesh", "setAttributeEnabled", mesh_enable},
    {"Mesh", "getVertexFormat", mesh_format},
    {"Mesh", "getVertexMap", mesh_map},
    {"Mesh", "setVertexMap", mesh_set_map},
    {"Mesh", "flush", mesh_flush},
    {"Mesh", "setTexture", mesh_set_texture},
    {"Mesh", "getTexture", mesh_get_texture},
    {"Mesh", "getVertexCount", mesh_get_vertex_count},
    {NULL, NULL, NULL}};

LOVE_NATIVE(new_mesh) {
  (void)self;
  love_boot(r);
  ZxValue format = love_argument(args, n, 0);
  ZxValue head =
      zlua_is_table(format) ? zlua_table_get(format, zx_number(1)) : zx_void();
  int custom =
      zlua_is_table(head) && zlua_table_get(head, zx_number(1)).type == ZX_STRING;
  ZxValue vertices = love_argument(args, n, custom);
  if (!zlua_is_table(vertices) && vertices.type != ZX_NUMBER) {
    zx_error("bad argument to 'newMesh' (table or vertex count expected)");
  }
  int mode = love_is_nil(love_argument(args, n, 1 + custom))
                 ? 0
                 : option(r, args, n, 1 + custom, topologies, "newMesh");
  size_t count = vertices.type == ZX_NUMBER
                     ? checked_index(vertices.number, INT32_MAX / 6) + 1
                     : zlua_table_length(vertices);
  size_t attribute_count = custom ? zlua_table_length(format) : 0;
  if (!count || count > INT32_MAX / 6 || attribute_count > LOVE_MAX_ATTRIBUTES ||
      (attribute_count && count > SIZE_MAX / sizeof(float) / 4 / attribute_count)) {
    zx_error("Invalid mesh size or vertex format");
  }
  LoveMesh *mesh = calloc(1, sizeof *mesh);
  if (!mesh) {
    zx_error("out of memory");
  }
  ZxValue object = love_object(r, &love_mesh_class, mesh, "Mesh", mesh_methods);
  ZxRoots roots = {r->roots, &object, 1};
  r->roots = &roots;
  mesh->attributes = (int)attribute_count;
  if (custom) {
    mesh->custom = calloc(count * attribute_count * 4, sizeof *mesh->custom);
    if (!mesh->custom) {
      zx_error("out of memory");
    }
    for (size_t i = 0; i < attribute_count; i++) {
      ZxValue entry = zlua_table_get(format, zx_number(i + 1));
      ZxValue fields[] = {zlua_table_get(entry, zx_number(1)),
                          zlua_table_get(entry, zx_number(2)),
                          zlua_table_get(entry, zx_number(3))};
      MeshAttribute *attr = &mesh->format[i];
      attr->kind = (unsigned char)option(r, fields, 3, 1, attribute_kinds,
                                         "newMesh vertex format");
      attr->components =
          (unsigned char)(checked_index(love_number(r, fields, 3, 2, "newMesh"), 4) +
                          1);
      attr->name = love_string(r, fields, 3, 0, NULL, "newMesh attribute name");
    }
  } else {
    mesh->xy = malloc(count * 2 * sizeof *mesh->xy);
    mesh->uv = malloc(count * 2 * sizeof *mesh->uv);
    mesh->colors = malloc(count * sizeof *mesh->colors);
    if (!mesh->xy || !mesh->uv || !mesh->colors) {
      zx_error("out of memory");
    }
  }
  for (size_t i = 0; i < count; i++) {
    if (vertices.type == ZX_NUMBER) {
      set_components(r, mesh, i, 0, NULL, 0);
      continue;
    }
    ZxValue vertex = zlua_table_get(vertices, zx_number((double)(i + 1)));
    if (!zlua_is_table(vertex)) {
      zx_error("bad argument #1 to 'newMesh' (vertex %zu must be a table)", i + 1);
    }
    set_components(r, mesh, i, 0, &vertex, 1);
  }
  mesh->count = count;
  mesh->mode = mode;
  mesh->texture = zx_null();
  r->roots = roots.parent;
  return object;
}

static int attribute_location(const char *name) {
  for (int i = 0; i < 3; i++) {
    if (!strcmp(name, attributes[i])) {
      return i;
    }
  }
  return active_shader ? glGetAttribLocation(active_shader->id, name) : -1;
}

static void read_mesh_attribute(const LoveMesh *m, int attribute, size_t index,
                                float out[4]) {
  if (m->attributes) {
    memcpy(out, m->custom + (index * m->attributes + attribute) * 4, 4 * sizeof *out);
  } else if (attribute == 2) {
    LoveColor color = m->colors[index];
    out[0] = color.r;
    out[1] = color.g;
    out[2] = color.b;
    out[3] = color.a;
  } else {
    const float *pair = (attribute == 0 ? m->xy : m->uv) + index * 2;
    out[0] = pair[0];
    out[1] = pair[1];
    out[2] = 0;
    out[3] = 1;
  }
}

typedef struct {
  const LoveMesh *mesh;
  int attribute, per_instance, location;
} MeshBinding;

static void mesh_matrix(float output[16], LoveMatrix matrix) {
  const float *p = target_projection;
  const float composed[] = {p[0] * matrix.a,
                            p[5] * matrix.b,
                            0,
                            0,
                            p[0] * matrix.c,
                            p[5] * matrix.d,
                            0,
                            0,
                            0,
                            0,
                            p[10],
                            0,
                            p[0] * matrix.e + p[12],
                            p[5] * matrix.f + p[13],
                            0,
                            1};
  memcpy(output, composed, sizeof composed);
}

static void begin_culling(void) {
  if (STATE.cull) {
    glEnable(GL_CULL_FACE);
    glCullFace(STATE.cull == 1 ? GL_BACK : GL_FRONT);
    glFrontFace(STATE.clockwise != view_flipped ? GL_CW : GL_CCW);
  }
}

static void draw_mesh_instanced(const LoveMesh *mesh, LoveMatrix matrix,
                                const LoveTexture *texture, size_t count,
                                int instances) {
  MeshBinding bindings[LOVE_MAX_ATTRIBUTES * 2];
  int size = 0;
  for (int i = 0; i < (mesh->attributes ? mesh->attributes : 3); i++) {
    const char *name = mesh->attributes ? mesh->format[i].name : attributes[i];
    int location = attribute_location(name);
    if (location >= 0 && !(mesh->disabled & (1 << i)) &&
        !attached_attribute((MeshAttachments *)&mesh->attached, name)) {
      bindings[size++] = (MeshBinding){mesh, i, 0, location};
    }
  }
  size_t required = mesh->range.first + count;
  if (mesh->indices) {
    required = 0;
    for (size_t i = 0; i < count; i++) {
      size_t index = mesh->indices[mesh->range.first + i];
      required = index >= required ? index + 1 : required;
    }
  }
  for (int i = 0; i < mesh->attached.count; i++) {
    const AttachedAttribute *link = &mesh->attached.values[i];
    int location = attribute_location(link->name);
    if (location < 0 || link->disabled) {
      continue;
    }
    LoveMesh *source = zx_userdata_data(link->mesh, &love_mesh_class);
    if (source->count < (link->per_instance ? (size_t)instances : required)) {
      zx_error("Attached mesh attribute has too few vertices");
    }
    bindings[size++] =
        (MeshBinding){source, link->attribute, link->per_instance, location};
  }
  size_t total = 0;
  for (int i = 0; i < size; i++) {
    size_t length = bindings[i].per_instance ? (size_t)instances : count;
    if (length > SIZE_MAX / 4 / sizeof(float) - total) {
      zx_error("Mesh draw is too large");
    }
    total += length;
  }
  GLenum target = texture_targets[texture->type];
  float projection[16];
  mesh_matrix(projection, matrix);
  love_graphics_flush();
  use_draw_shader(texture->type, 0, projection, STATE.color);
  float *values = total ? malloc(total * 4 * sizeof *values) : NULL;
  if (total && !values) {
    glUseProgram(program);
    zx_error("out of memory");
  }
  glBindTexture(target, texture->id);
  if (!mesh_array) {
    glGenVertexArrays(1, &mesh_array);
  }
  if (!mesh_buffer) {
    glGenBuffers(1, &mesh_buffer);
  }
  glBindVertexArray(mesh_array);
  glBindBuffer(GL_ARRAY_BUFFER, mesh_buffer);
  glVertexAttrib4f(0, 0, 0, 0, 1);
  glVertexAttrib4f(1, 0, 0, 0, 1);
  glVertexAttrib4f(2, 1, 1, 1, 1);
  float *next = values;
  for (int i = 0; i < size; i++) {
    MeshBinding binding = bindings[i];
    size_t length = binding.per_instance ? (size_t)instances : count;
    for (size_t j = 0; j < length; j++) {
      size_t index = binding.per_instance ? j : mesh->range.first + j;
      if (!binding.per_instance && mesh->indices) {
        index = mesh->indices[index];
      }
      read_mesh_attribute(binding.mesh, binding.attribute, index, next + j * 4);
    }
    glEnableVertexAttribArray(binding.location);
    glVertexAttribPointer(binding.location, 4, GL_FLOAT, GL_FALSE, 0,
                          (void *)(uintptr_t)((next - values) * sizeof *values));
    glVertexAttribDivisor(binding.location, binding.per_instance ? 1 : 0);
    next += length * 4;
  }
  glBufferData(GL_ARRAY_BUFFER, total * 4 * sizeof *values, values, GL_STREAM_DRAW);
  free(values);
  static const GLenum modes[] = {GL_TRIANGLE_FAN, GL_TRIANGLE_STRIP, GL_TRIANGLES,
                                 GL_POINTS};
  if (mesh->mode != ZM_POINTS) {
    begin_culling();
  }
  if (STATE.wireframe && mesh->mode != ZM_POINTS && mesh->mode == ZM_TRIANGLES) {
    for (size_t i = 0; i + 2 < count; i += 3) {
      glDrawArraysInstanced(GL_LINE_LOOP, (GLint)i, 3, instances);
      draw_calls++;
    }
  } else {
    glDrawArraysInstanced(modes[mesh->mode], 0, (GLsizei)count, instances);
    draw_calls++;
  }
  glDisable(GL_CULL_FACE);
  for (int i = 0; i < size; i++) {
    glVertexAttribDivisor(bindings[i].location, 0);
    glDisableVertexAttribArray(bindings[i].location);
  }
  glBindVertexArray(vertex_array);
  glBindBuffer(GL_ARRAY_BUFFER, vertex_buffer);
  glUseProgram(program);
}

static ZxValue draw_mesh(ZxRuntime *r, const LoveMesh *mesh, const ZxValue *args,
                         size_t n, size_t at, int instances) {
  LoveMatrix m = zm_concat(STATE.transform, love_local_matrix(r, args, n, at));
  size_t count = zm_visible(mesh->range, mesh->indices ? mesh->mapped : mesh->count);
  if (!count || !instances) {
    return love_nothing(r);
  }
  const LoveTexture *texture = love_drawable_texture(mesh->texture);
  if (texture && (texture_is_target(texture) || texture->unreadable)) {
    zx_error("Cannot draw this Canvas");
  }
  if (mesh->attributes || mesh->attached.count || instances != 1 || active_shader) {
    draw_mesh_instanced(mesh, m, texture ? texture : &white, count, instances);
    return love_nothing(r);
  }
  if (mesh->disabled & 1) {
    return love_nothing(r);
  }
  int points = mesh->mode == ZM_POINTS;
  size_t total = points                       ? count * 6
                 : mesh->mode == ZM_TRIANGLES ? count / 3 * 3
                 : count >= 3                 ? (count - 2) * 3
                                              : 0;
  if (STATE.cull && !points) {
    love_graphics_flush();
    glEnable(GL_CULL_FACE);
    glCullFace(STATE.cull == 1 ? GL_BACK : GL_FRONT);
    glFrontFace(STATE.clockwise != view_flipped ? GL_CW : GL_CCW);
  }
  reserve(total, texture ? texture->id : white.id);
  for (size_t k = 0; k < total; k += points ? 6 : 1) {
    size_t i = mesh->range.first + (points ? k / 6 : zm_corner(mesh->mode, k));
    if (mesh->indices) {
      i = mesh->indices[i];
    }
    float xy[2];
    love_graphics_point(m, mesh->xy[i * 2], mesh->xy[i * 2 + 1], xy);
    float u = mesh->disabled & 2 ? 0 : mesh->uv[i * 2],
          v = mesh->disabled & 2 ? 0 : mesh->uv[i * 2 + 1];
    LoveColor color =
        mesh->disabled & 4 ? STATE.color : zm_tint(STATE.color, mesh->colors[i]);
    if (points) {
      static const int offsets[] = {-1, -1, 1, -1, 1, 1, -1, -1, 1, 1, -1, 1};
      float h = STATE.point_size * .5f;
      for (int j = 0; j < 12; j += 2) {
        vertex(xy[0] + h * offsets[j], xy[1] + h * offsets[j + 1], u, v, color);
      }
    } else {
      vertex(xy[0], xy[1], u, v, color);
    }
  }
  if (STATE.cull && !points) {
    love_graphics_flush();
    glDisable(GL_CULL_FACE);
  }
  return love_nothing(r);
}

LOVE_NATIVE(draw_instanced) {
  love_boot(r);
  LoveMesh *mesh = love_check(args, n, 0, &love_mesh_class, "drawInstanced");
  int instances = love_image_integer(r, args, n, 1, "drawInstanced");
  if (instances < 0) {
    zx_error("Invalid number of mesh instances");
  }
  return draw_mesh(r, mesh, args, n, 2, instances);
}

LoveMatrix love_local_matrix(ZxRuntime *r, const ZxValue *args, size_t n, size_t at) {
  if (love_argument(args, n, at).type == ZX_USERDATA) {
    return love_transform_matrix(args + at, n - at);
  }
  double sx = love_optional(r, args, n, at + 3, 1, "draw");
  return love_matrix_compose(love_optional(r, args, n, at, 0, "draw"),
                             love_optional(r, args, n, at + 1, 0, "draw"),
                             love_optional(r, args, n, at + 2, 0, "draw"), sx,
                             love_optional(r, args, n, at + 4, sx, "draw"),
                             love_optional(r, args, n, at + 5, 0, "draw"),
                             love_optional(r, args, n, at + 6, 0, "draw"),
                             love_optional(r, args, n, at + 7, 0, "draw"),
                             love_optional(r, args, n, at + 8, 0, "draw"));
}

typedef struct {
  ZxValue texture;
  Vertex *items;
  int *layers;
  MeshAttachments attached;
  GLuint array, buffer;
  size_t allocated, dirty_first, dirty_end;
  size_t count, capacity;
  ZmRange range;
  LoveColor color;
  int usage;
} Sprites;

static void sprite_trace(void *p, void (*mark)(ZxValue)) {
  Sprites *s = p;
  mark(s->texture);
  attachments_trace(&s->attached, mark);
}

static void sprite_free(void *p) {
  Sprites *s = p;
  if (started && s->array) {
    glDeleteVertexArrays(1, &s->array);
    glDeleteBuffers(1, &s->buffer);
  }
  free(s->items);
  free(s->layers);
  attachments_free(&s->attached);
  free(p);
}

static const ZxClass sprite_class = {
    .name = "SpriteBatch", .finalize = sprite_free, .trace = sprite_trace};

static void sprite_reserve(Sprites *s, size_t count) {
  if (count > INT32_MAX / 6) {
    zx_error("Too many sprites");
  }
  size_t previous = s->capacity;
  Vertex *items = zm_reserve(s->items, &s->capacity, count, 6 * sizeof(*items));
  if (!items) {
    zx_error("out of memory");
  }
  s->items = items;
  if (s->capacity != previous) {
    int *layers = realloc(s->layers, s->capacity * sizeof *layers);
    if (!layers) {
      s->capacity = previous;
      zx_error("out of memory");
    }
    s->layers = layers;
  }
}

#define SPRITES Sprites *s = love_check(args, n, 0, &sprite_class, "SpriteBatch")

static ZxValue sprite_store(ZxRuntime *r, const ZxValue *args, size_t n, int update,
                            int layered) {
  SPRITES;
  size_t i =
      update ? checked_index(love_number(r, args, n, 1, "set"), s->count) : s->count;
  size_t at = update ? 2 : 1;
  const LoveTexture *t = love_drawable_texture(s->texture);
  int layer = 0;
  if (layered) {
    if (t->type != LOVE_TEXTURE_ARRAY) {
      zx_error("SpriteBatch does not use an array texture");
    }
    layer = (int)checked_index(love_number(r, args, n, at++, "SpriteBatch layer"),
                               t->slices);
  }
  LoveQuad *q = zx_userdata_data(love_argument(args, n, at), &love_quad_class);
  ZmSprite item = {love_local_matrix(r, args, n, at + !!q), s->color,
                   q ? *q : (LoveQuad){0, 0, t->width, t->height, t->width, t->height}};
  if (!update) {
    sprite_reserve(s, i + 1);
    s->count++;
  }
  zm_sprite_vertices(&item, s->items + i * 6);
  s->layers[i] = layer;
  if (!s->dirty_end || i < s->dirty_first) {
    s->dirty_first = i;
  }
  if (i >= s->dirty_end) {
    s->dirty_end = i + 1;
  }
  return update ? love_nothing(r) : zx_number(i + 1);
}

LOVE_NATIVE(sprite_add) {
  return sprite_store(r, args, n, 0, 0);
}

LOVE_NATIVE(sprite_set) {
  return sprite_store(r, args, n, 1, 0);
}

LOVE_NATIVE(sprite_add_layer) {
  return sprite_store(r, args, n, 0, 1);
}

LOVE_NATIVE(sprite_set_layer) {
  return sprite_store(r, args, n, 1, 1);
}

LOVE_NATIVE(sprite_attach) {
  SPRITES;
  attach_attribute(r, &s->attached, args, n, "SpriteBatch attachAttribute", 1);
  return love_nothing(r);
}

LOVE_NATIVE(sprite_clear) {
  SPRITES;
  s->count = s->dirty_first = s->dirty_end = 0;
  return love_nothing(r);
}

LOVE_NATIVE(sprite_count) {
  SPRITES;
  return zx_number(s->count);
}

LOVE_NATIVE(sprite_size) {
  SPRITES;
  return zx_number(s->capacity);
}

LOVE_NATIVE(sprite_range) {
  SPRITES;
  s->range = draw_range(r, args, n);
  return love_nothing(r);
}

LOVE_NATIVE(sprite_color) {
  SPRITES;
  return color_values(r, s->color);
}

LOVE_NATIVE(sprite_set_color) {
  SPRITES;
  s->color = love_is_nil(love_argument(args, n, 1))
                 ? (LoveColor){1, 1, 1, 1}
                 : color_arguments(r, args + 1, n - 1, "setColor");
  return love_nothing(r);
}

LOVE_NATIVE(sprite_texture) {
  SPRITES;
  return s->texture;
}

LOVE_NATIVE(sprite_set_texture) {
  SPRITES;
  const LoveTexture *texture = love_drawable_texture(love_argument(args, n, 1));
  const LoveTexture *before = love_drawable_texture(s->texture);
  if (!texture || texture->unreadable || texture->type != before->type) {
    zx_error("Expected a texture of the same type");
  }
  for (size_t i = 0; i < s->count; i++) {
    if (s->layers[i] >= texture->slices) {
      zx_error("Texture has too few layers for the SpriteBatch");
    }
  }
  s->texture = args[1];
  return love_nothing(r);
}

static void sprite_upload(Sprites *s) {
  if (!s->dirty_end) {
    return;
  }
  if (!s->array) {
    create_batch(&s->array, &s->buffer);
  } else {
    glBindBuffer(GL_ARRAY_BUFFER, s->buffer);
  }
  size_t stride = sizeof(Vertex) * 6;
  if (s->allocated < s->capacity || s->usage == 2) {
    GLenum usage = s->usage == 2   ? GL_STREAM_DRAW
                   : s->usage == 1 ? GL_STATIC_DRAW
                                   : GL_DYNAMIC_DRAW;
    glBufferData(GL_ARRAY_BUFFER, s->capacity * stride, NULL, usage);
    s->allocated = s->capacity;
    s->dirty_first = 0;
    s->dirty_end = s->count;
  }
  glBufferSubData(GL_ARRAY_BUFFER, s->dirty_first * stride,
                  (s->dirty_end - s->dirty_first) * stride,
                  s->items + 6 * s->dirty_first);
  s->dirty_first = s->dirty_end = 0;
  glBindVertexArray(vertex_array);
  glBindBuffer(GL_ARRAY_BUFFER, vertex_buffer);
}

LOVE_NATIVE(sprite_flush) {
  SPRITES;
  sprite_upload(s);
  return love_nothing(r);
}

#undef SPRITES
static const LoveFunction sprite_methods[] = {
    {"SpriteBatch", "add", sprite_add},
    {"SpriteBatch", "addLayer", sprite_add_layer},
    {"SpriteBatch", "setLayer", sprite_set_layer},
    {"SpriteBatch", "attachAttribute", sprite_attach},
    {"SpriteBatch", "set", sprite_set},
    {"SpriteBatch", "getBufferSize", sprite_size},
    {"SpriteBatch", "getCount", sprite_count},
    {"SpriteBatch", "setDrawRange", sprite_range},
    {"SpriteBatch", "clear", sprite_clear},
    {"SpriteBatch", "flush", sprite_flush},
    {"SpriteBatch", "getTexture", sprite_texture},
    {"SpriteBatch", "setTexture", sprite_set_texture},
    {"SpriteBatch", "setColor", sprite_set_color},
    {"SpriteBatch", "getColor", sprite_color},
    {NULL, NULL, NULL}};

LOVE_NATIVE(new_batch) {
  static const char *const hints[] = {"dynamic", "static", "stream", NULL};
  const LoveTexture *texture = love_drawable_texture(love_argument(args, n, 0));
  if (!texture || texture->unreadable ||
      (texture->type != LOVE_TEXTURE_2D && texture->type != LOVE_TEXTURE_ARRAY)) {
    zx_error("Expected a texture");
  }
  size_t capacity =
      checked_index(love_optional(r, args, n, 1, 1000, "newSpriteBatch"), INT32_MAX) +
      1;
  int hint = love_is_nil(love_argument(args, n, 2))
                 ? 0
                 : option(r, args, n, 2, hints, "newSpriteBatch");
  Sprites *s = calloc(1, sizeof(*s));
  if (!s) {
    zx_error("out of memory");
  }
  s->texture = args[0];
  s->color = (LoveColor){1, 1, 1, 1};
  s->usage = hint;
  sprite_reserve(s, capacity);
  return love_object(r, &sprite_class, s, "SpriteBatch", sprite_methods);
}

static int draw_sprites(ZxValue value, LoveMatrix m, LoveColor color) {
  Sprites *s = zx_userdata_data(value, &sprite_class);
  if (!s) {
    return 0;
  }
  const LoveTexture *texture = love_drawable_texture(s->texture);
  if (texture_is_target(texture) || texture->unreadable) {
    zx_error("Cannot draw this Canvas");
  }
  size_t count = zm_visible(s->range, s->count);
  if (!count) {
    return 1;
  }
  size_t first = s->range.first, end = first + count;
  /* The software window recorder accepts ordinary triangles. An untinted
   * identity draw has exactly the same projection and vertex format. Copy
   * now so changing the SpriteBatch later cannot change this draw. */
  if (recording_frame && !s->attached.count && texture->type == LOVE_TEXTURE_2D &&
      count <= 65536 / 6 && m.a == 1 && m.b == 0 && m.c == 0 && m.d == 1 && m.e == 0 &&
      m.f == 0 && color.r == 1 && color.g == 1 && color.b == 1 && color.a == 1) {
    reserve(count * 6, texture->id);
    memcpy(vertices + vertex_count, s->items + first * 6, count * 6 * sizeof(Vertex));
    vertex_count += count * 6;
    return 1;
  }
  int locations[LOVE_MAX_ATTRIBUTES], slots[LOVE_MAX_ATTRIBUTES], bindings = 0;
  for (int i = 0; i < s->attached.count; i++) {
    AttachedAttribute *link = &s->attached.values[i];
    int location = attribute_location(link->name);
    if (location < 0) {
      continue;
    }
    LoveMesh *source = zx_userdata_data(link->mesh, &love_mesh_class);
    if (source->count < end * 4 || location < 3) {
      zx_error("Invalid SpriteBatch mesh attribute");
    }
    slots[bindings] = i;
    locations[bindings++] = location;
  }
  love_graphics_flush();
  float matrix[16];
  mesh_matrix(matrix, m);
  use_draw_shader(texture->type, (float)s->layers[first], matrix, color);
  glActiveTexture(GL_TEXTURE0);
  glBindTexture(texture_targets[texture->type], texture->id);
  if (!bindings && m.a == 1 && m.b == 0 && m.c == 0 && m.d == 1 && m.e == floorf(m.e) &&
      m.f == floorf(m.f) && fabsf(m.e) <= 32768 && fabsf(m.f) <= 32768 &&
      repeatable_tile(texture) &&
      draw_tile_runs(s->items + first * 6, count * 6, texture->width, texture->height,
                     texture->opaque && color.a == 1)) {
    return 1;
  }
  sprite_upload(s);
  glBindVertexArray(s->array);
  if (bindings) {
    static const unsigned char corners[] = {0, 1, 2, 0, 2, 3};
    if (end > SIZE_MAX / (size_t)bindings / 24 / sizeof(float)) {
      zx_error("SpriteBatch attributes are too large");
    }
    size_t stride = end * 24;
    float *values = calloc(stride * bindings, sizeof *values);
    if (!values) {
      zx_error("out of memory");
    }
    if (!mesh_buffer) {
      glGenBuffers(1, &mesh_buffer);
    }
    glBindBuffer(GL_ARRAY_BUFFER, mesh_buffer);
    for (int i = 0; i < bindings; i++) {
      AttachedAttribute *link = &s->attached.values[slots[i]];
      LoveMesh *source = zx_userdata_data(link->mesh, &love_mesh_class);
      for (size_t sprite = first; sprite < end; sprite++) {
        for (size_t j = 0; j < sizeof corners; j++) {
          read_mesh_attribute(source, link->attribute, sprite * 4 + corners[j],
                              values + stride * i + sprite * 24 + 4 * j);
        }
      }
      glEnableVertexAttribArray(locations[i]);
      glVertexAttribPointer(locations[i], 4, GL_FLOAT, GL_FALSE, 0,
                            (void *)(uintptr_t)(stride * i * sizeof *values));
    }
    glBufferData(GL_ARRAY_BUFFER, stride * bindings * sizeof *values, values,
                 GL_STREAM_DRAW);
    free(values);
  }
  for (size_t i = first; i < end;) {
    int layer = s->layers[i];
    size_t run = i + 1;
    while (run < end && s->layers[run] == layer) {
      run++;
    }
    if (i != first) {
      use_draw_shader(texture->type, (float)layer, matrix, color);
    }
    if (STATE.wireframe) {
      for (size_t vertex = i * 6; vertex < run * 6; vertex += 3) {
        glDrawArrays(GL_LINE_LOOP, (GLint)vertex, 3);
        draw_calls++;
      }
    } else {
      glDrawArrays(GL_TRIANGLES, (GLint)(6 * i), (GLsizei)(6 * (run - i)));
      draw_calls++;
    }
    i = run;
  }
  for (int i = 0; i < bindings; i++) {
    glDisableVertexAttribArray(locations[i]);
  }
  glBindVertexArray(vertex_array);
  glBindBuffer(GL_ARRAY_BUFFER, vertex_buffer);
  glUseProgram(program);
  return 1;
}

LOVE_NATIVE(draw) {
  (void)self;
  love_boot(r);
  ZxValue drawable = love_argument(args, n, 0);
  LoveMesh *mesh = zx_userdata_data(drawable, &love_mesh_class);
  if (mesh) {
    return draw_mesh(r, mesh, args, n, 1, 1);
  }
  const LoveTexture *texture = love_drawable_texture(drawable);
  LoveQuad *quad =
      texture ? zx_userdata_data(love_argument(args, n, 1), &love_quad_class) : NULL;
  size_t at = quad ? 2 : 1;
  LoveMatrix m = zm_concat(STATE.transform, love_local_matrix(r, args, n, at));
  if (texture) {
    love_draw_quad(texture, quad, m, STATE.color);
  } else if (!draw_sprites(drawable, m, STATE.color) &&
             !love_draw_text(drawable, m, STATE.color) &&
             !love_draw_particles(drawable, m, STATE.color)
#if !defined(__ANDROID__) && !defined(_WIN32)
             && !love_draw_video(drawable, m, STATE.color)
#endif
  ) {
    zx_error("bad argument #1 to 'draw' (Drawable expected, got %s)",
             zx_type_name(drawable));
  }
  return love_nothing(r);
}

static LoveMatrix batch_translation(const ZxNumberBatch *batch, uint32_t i) {
  double x = zx_series_at(batch->args[0], batch->offset + i);
  double y = zx_series_at(batch->args[1], batch->offset + i);
  return love_matrix_compose(x, y, 0, 1, 1, 0, 0, 0, 0);
}

static const LoveTexture *checked_draw_texture(const ZxNumberBatch *batch) {
  if (batch->reader || batch->argc != 2) {
    return NULL;
  }
  const LoveTexture *texture = love_drawable_texture(batch->receiver);
  if (!texture || !texture->id || texture->unreadable || texture_is_target(texture) ||
      texture->type == LOVE_TEXTURE_CUBE || texture->type == LOVE_TEXTURE_VOLUME) {
    return NULL;
  }
  return texture;
}

/* Only a plain texture draw can use the prevalidated position array.
 * Keep the write immediately before its draw, including on renderer errors. */
int love_draw_positions(ZxNative method, ZxNumberBatch *batch, ZxValue *positions,
                        double delta) {
  if (method != draw) {
    return 0;
  }
  const LoveTexture *texture = checked_draw_texture(batch);
  if (!texture) {
    return 0;
  }
  for (uint32_t i = 0; i < batch->count; i++) {
    if (positions[i].type != ZX_NUMBER || !isfinite(positions[i].number + delta)) {
      return 0;
    }
  }
  love_boot(batch->runtime);
  batch->args[0].operation = ZX_SERIES_CONSTANT;
  for (uint32_t i = 0; i < batch->count; i++) {
    positions[i].number += delta;
    batch->args[0].operand = positions[i].number;
    LoveMatrix m = zm_concat(STATE.transform, batch_translation(batch, i));
    love_draw_quad(texture, NULL, m, STATE.color);
  }
  return 1;
}

static int draw_textures(const ZxNumberBatch *batch) {
  const LoveTexture *texture = checked_draw_texture(batch);
  if (!texture) {
    return 0;
  }
  love_boot(batch->runtime);
  for (uint32_t i = 0; i < batch->count; i++) {
    LoveMatrix m = zm_concat(STATE.transform, batch_translation(batch, i));
    love_draw_quad(texture, NULL, m, STATE.color);
  }
  return 1;
}

static int append_sprites(const ZxNumberBatch *batch) {
  if (batch->reader || batch->argc != 2) {
    return 0;
  }
  Sprites *s = zx_userdata_data(batch->receiver, &sprite_class);
  if (!s || batch->count > INT32_MAX / 6 - s->count) {
    return 0;
  }
  const LoveTexture *t = love_drawable_texture(s->texture);
  if (!t) {
    return 0;
  }
  ZmSprite item = {.tint = s->color,
                   .region = {0, 0, t->width, t->height, t->width, t->height}};
  size_t first = s->count;
  for (uint32_t i = 0; i < batch->count; i++) {
    /* Grow at the same boundaries as add(), since getBufferSize exposes capacity. */
    if (s->count == s->capacity) {
      sprite_reserve(s, s->count + 1);
    }
    item.matrix = batch_translation(batch, i);
    zm_sprite_vertices(&item, s->items + s->count * 6);
    s->layers[s->count++] = 0;
  }
  if (!s->dirty_end || first < s->dirty_first) {
    s->dirty_first = first;
  }
  s->dirty_end = s->count;
  return 1;
}

void love_register_graphics_batches(ZxRuntime *r) {
  zx_register_batch_method(r, draw, draw_textures, 1);
  zx_register_batch_method(r, sprite_add, append_sprites, 1);
}

static void draw_texture_layer(const LoveTexture *, const LoveQuad *, LoveMatrix,
                               LoveColor, int);

LOVE_NATIVE(draw_layer) {
  love_boot(r);
  const LoveTexture *texture = love_drawable_texture(love_argument(args, n, 0));
  if (!texture || texture->type != LOVE_TEXTURE_ARRAY) {
    zx_error("drawLayer requires an array texture");
  }
  int layer =
      (int)checked_index(love_number(r, args, n, 1, "drawLayer"), texture->slices);
  LoveQuad *quad = zx_userdata_data(love_argument(args, n, 2), &love_quad_class);
  LoveMatrix matrix =
      zm_concat(STATE.transform, love_local_matrix(r, args, n, 2 + !!quad));
  draw_texture_layer(texture, quad, matrix, STATE.color, layer);
  return love_nothing(r);
}

static void draw_texture_layer(const LoveTexture *texture, const LoveQuad *quad,
                               LoveMatrix m, LoveColor color, int layer) {
  if (!texture->id || texture->unreadable || texture_is_target(texture)) {
    zx_error("Cannot draw a Canvas into itself");
  }
  LoveQuad full = {
      0, 0, texture->width, texture->height, texture->width, texture->height};
  if (!quad) {
    quad = &full;
  }
  float dpi = texture->dpi > 0 ? texture->dpi : 1;
  float w = (float)quad->width / dpi, h = (float)quad->height / dpi;
  float corners[] = {0, 0, w, 0, w, h, 0, h};
  float position[8];
  for (int i = 0; i < 4; i++) {
    love_graphics_point(m, corners[i * 2], corners[i * 2 + 1], position + i * 2);
  }
  float u0 = (float)(quad->x / quad->source_width);
  float v0 = (float)(quad->y / quad->source_height);
  float u1 = (float)((quad->x + quad->width) / quad->source_width);
  float v1 = (float)((quad->y + quad->height) / quad->source_height);
  float uv[] = {u0, v0, u1, v0, u1, v1, u0, v1};
  if (texture->type == LOVE_TEXTURE_2D) {
    love_graphics_quad(texture, position, uv, color);
  } else {
    static const int order[] = {0, 1, 2, 0, 2, 3};
    reserve_layer(6, texture->id, texture->type, layer);
    for (int i = 0; i < 6; i++) {
      int index = order[i] * 2;
      vertex(position[index], position[index + 1], uv[index], uv[index + 1], color);
    }
  }
}

void love_draw_quad(const LoveTexture *texture, const LoveQuad *quad, LoveMatrix matrix,
                    LoveColor color) {
  if (texture->type == LOVE_TEXTURE_CUBE || texture->type == LOVE_TEXTURE_VOLUME) {
    zx_error("Cube and volume textures are sampled by shaders");
  }
  draw_texture_layer(texture, quad, matrix, color, 0);
}

/* Canvases render into a framebuffer-backed texture. */

static void canvas_finalize(void *data) {
  LoveCanvas *canvas = data;
  if (started) {
    glDeleteFramebuffers(1, &canvas->framebuffer);
    glDeleteFramebuffers(1, &canvas->resolve_framebuffer);
    glDeleteRenderbuffers(1, &canvas->depth_stencil);
    glDeleteRenderbuffers(1, &canvas->color_buffer);
  }
  love_texture_destroy(&canvas->texture);
  canvas_count--;
  free(canvas);
}

static void configure_attachment(GLenum attachment) {
  if (attachment != GL_COLOR_ATTACHMENT0) {
    GLenum none = GL_NONE;
    glDrawBuffers(1, &none);
    glReadBuffer(GL_NONE);
  }
}

static int canvas_format_supported(size_t index, int readable) {
  int *cached = &format_support[index][readable];
  if (*cached) {
    return *cached > 0;
  }
  const LovePixelFormat *format = &canvas_pixel_formats[index];
  if ((!float_color &&
       (format->type == GL_FLOAT || format->type == GL_HALF_FLOAT ||
        format->internal == GL_R11F_G11F_B10F) &&
       format->attachment == GL_COLOR_ATTACHMENT0) ||
      (!norm16_color && format->type == GL_UNSIGNED_SHORT && index >= 5 &&
       index <= 7)) {
    *cached = -1;
    return 0;
  }
#ifdef __EMSCRIPTEN__
  if (readable && format->attachment == GL_STENCIL_ATTACHMENT) {
    *cached = -1;
    return 0;
  }
#endif
  love_graphics_flush();
  GLuint id, framebuffer;
  glGenFramebuffers(1, &framebuffer);
  glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
  if (readable) {
    glGenTextures(1, &id);
    glBindTexture(GL_TEXTURE_2D, id);
    glTexImage2D(GL_TEXTURE_2D, 0, format->internal, 1, 1, 0, format->external,
                 format->type, NULL);
    glFramebufferTexture2D(GL_FRAMEBUFFER, format->attachment, GL_TEXTURE_2D, id, 0);
  } else {
    glGenRenderbuffers(1, &id);
    glBindRenderbuffer(GL_RENDERBUFFER, id);
    glRenderbufferStorage(GL_RENDERBUFFER, format->internal, 1, 1);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, format->attachment, GL_RENDERBUFFER, id);
  }
  configure_attachment(format->attachment);
  int supported = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
  while (glGetError() != GL_NO_ERROR) {
    supported = 0;
  }
  glBindFramebuffer(GL_FRAMEBUFFER, current_framebuffer);
  glDeleteFramebuffers(1, &framebuffer);
  if (readable) {
    glDeleteTextures(1, &id);
  } else {
    glDeleteRenderbuffers(1, &id);
  }
  *cached = supported ? 1 : -1;
  return supported;
}

LOVE_NATIVE(get_canvas_formats) {
  love_boot(r);
  ZxValue first = love_argument(args, n, 0);
  int readable = first.type == ZX_BOOLEAN ? zlua_truth(first) : -1;
  ZxValue table = love_argument(args, n, readable >= 0 ? 1 : 0);
  if (!zlua_is_table(table)) {
    table = zlua_table(r, 0, LOVE_PIXEL_FORMATS + 2);
  }
  ZxRoots roots = {r->roots, &table, 1};
  r->roots = &roots;
  for (size_t i = 0; i < LOVE_PIXEL_FORMATS; i++) {
    int test_readable = readable < 0
                            ? canvas_pixel_formats[i].attachment == GL_COLOR_ATTACHMENT0
                            : readable;
    int supported = canvas_format_supported(i, test_readable);
    zlua_table_set(r, table, love_text(r, canvas_pixel_formats[i].name),
                   zx_boolean(supported));
  }
  zlua_table_set(r, table, love_text(r, "normal"),
                 zx_boolean(canvas_format_supported(0, readable != 0)));
  zlua_table_set(r, table, love_text(r, "hdr"),
                 zx_boolean(canvas_format_supported(1, readable != 0)));
  r->roots = roots.parent;
  return table;
}

static void canvas_finish(LoveCanvas *canvas) {
  if (!canvas || !canvas->dirty) {
    return;
  }
  if (canvas->resolve_framebuffer) {
    int w = canvas->texture.width, h = canvas->texture.height;
    glDisable(GL_SCISSOR_TEST);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, canvas->framebuffer);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, canvas->resolve_framebuffer);
    glBlitFramebuffer(0, 0, w, h, 0, 0, w, h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glBindFramebuffer(GL_FRAMEBUFFER, current_framebuffer);
    apply_scissor();
  }
  if (canvas->mipmap == LOVE_MIPMAP_AUTO) {
    glBindTexture(GL_TEXTURE_2D, canvas->texture.id);
    glGenerateMipmap(GL_TEXTURE_2D);
  }
  canvas->dirty = 0;
}

const ZxClass love_canvas_class = {.name = "Canvas", .finalize = canvas_finalize};

/* Image and Canvas Lua methods share mip and sampler validation. */
static LoveTexture *check_texture(ZxRuntime *r, const ZxValue *args, size_t n,
                                  int check_level) {
  LoveTexture *t = love_drawable_texture(love_argument(args, n, 0));
  if (!t) {
    zx_error("Texture expected");
  }
  if (check_level) {
    double level = love_optional(r, args, n, 1, 1, "Texture");
    if (!(level >= 1 && level <= t->levels && level == floor(level))) {
      zx_error("Invalid mipmap index");
    }
  }
  return t;
}

static int mip_dimension(ZxRuntime *r, int value, const ZxValue *args, size_t n) {
  int index = (int)love_optional(r, args, n, 1, 1, "Texture") - 1;
  return (value >> index) ? value >> index : 1;
}

LOVE_NATIVE(texture_width) {
  return zx_number(mip_dimension(r, check_texture(r, args, n, 1)->width, args, n));
}

LOVE_NATIVE(texture_height) {
  return zx_number(mip_dimension(r, check_texture(r, args, n, 1)->height, args, n));
}

LOVE_NATIVE(texture_dimensions) {
  LoveTexture *t = check_texture(r, args, n, 1);
  ZxValue result[] = {zx_number(mip_dimension(r, t->width, args, n)),
                      zx_number(mip_dimension(r, t->height, args, n))};
  return zlua_pack(r, result, 2);
}

LOVE_NATIVE(texture_format) {
  LoveTexture *t = check_texture(r, args, n, 0);
  return love_text(r, t->compressed_format ? t->compressed_format
                      : t->format          ? t->format
                                           : "rgba8");
}

LOVE_NATIVE(texture_level_count) {
  return zx_number(check_texture(r, args, n, 0)->levels);
}

LOVE_NATIVE(texture_type) {
  return love_text(r, texture_types[check_texture(r, args, n, 0)->type]);
}

LOVE_NATIVE(texture_readable) {
  return zx_boolean(!check_texture(r, args, n, 0)->unreadable);
}

LOVE_NATIVE(texture_depth) {
  LoveTexture *t = check_texture(r, args, n, 1);
  return zx_number(t->type == LOVE_TEXTURE_VOLUME ? mip_dimension(r, t->slices, args, n)
                                                  : 1);
}

LOVE_NATIVE(texture_layers) {
  LoveTexture *t = check_texture(r, args, n, 0);
  return zx_number(t->type == LOVE_TEXTURE_ARRAY ? t->slices : 1);
}

LOVE_NATIVE(texture_dpi) {
  float dpi = check_texture(r, args, n, 0)->dpi;
  return zx_number(dpi > 0 ? dpi : 1);
}

static int texture_mode(ZxRuntime *r, const ZxValue *args, size_t n, size_t at,
                        const char *const *names, const char *method) {
  char *value = love_string(r, args, n, at, NULL, method);
  int index = 0;
  while (names[index] && strcmp(names[index], value)) {
    index++;
  }
  free(value);
  if (!names[index]) {
    zx_error("Unsupported mode for %s", method);
  }
  return index;
}

static const char *const filters[] = {"linear", "nearest", NULL};
static const char *const wraps[] = {"clamp", "repeat", "mirroredrepeat", "clampzero",
                                    NULL};
static int clamp_zero_supported(void);

void love_filter_arguments(ZxRuntime *r, const ZxValue *args, size_t n, int *min,
                           int *mag) {
  *min = texture_mode(r, args, n, 1, filters, "setFilter");
  *mag = love_is_nil(love_argument(args, n, 2))
             ? *min
             : texture_mode(r, args, n, 2, filters, "setFilter");
  if (love_optional(r, args, n, 3, 1, "setFilter") != 1) {
    zx_error("Anisotropic texture filtering is unsupported");
  }
}

LOVE_NATIVE(texture_set_filter) {
  LoveTexture *t = check_texture(r, args, n, 0);
  int min, mag;
  love_filter_arguments(r, args, n, &min, &mag);
  love_texture_filters(t, min, mag);
  return love_nothing(r);
}

LOVE_NATIVE(texture_get_filter) {
  LoveTexture *t = check_texture(r, args, n, 0);
  ZxValue result[] = {love_text(r, filters[t->min_nearest]),
                      love_text(r, filters[t->mag_nearest]), zx_number(1)};
  return zlua_pack(r, result, 3);
}

LOVE_NATIVE(texture_set_mipmap_filter) {
  LoveTexture *t = check_texture(r, args, n, 0);
  int mode = love_is_nil(love_argument(args, n, 1))
                 ? 0
                 : 1 + texture_mode(r, args, n, 1, filters, "setMipmapFilter");
  float sharpness = love_optional(r, args, n, 2, 0, "setMipmapFilter");
  if ((mode && t->levels < 2) || t->unreadable) {
    zx_error("Texture has no mipmap chain");
  }
  if (!isfinite(sharpness)) {
    zx_error("Invalid mipmap sharpness");
  }
  t->mip_filter = mode;
  love_texture_filters(t, t->min_nearest, t->mag_nearest);
#ifdef _WIN32
  GLfloat max_bias;
  glGetFloatv(GL_MAX_TEXTURE_LOD_BIAS, &max_bias);
  sharpness = fminf(max_bias, fmaxf(-max_bias, sharpness));
  glTexParameterf(texture_targets[t->type], GL_TEXTURE_LOD_BIAS, -sharpness);
  t->mip_sharpness = sharpness;
#endif
  return love_nothing(r);
}

LOVE_NATIVE(texture_get_mipmap_filter) {
  LoveTexture *t = check_texture(r, args, n, 0);
  ZxValue result[] = {t->mip_filter ? love_text(r, filters[t->mip_filter - 1])
                                    : zx_void(),
                      zx_number(t->mip_sharpness)};
  return zlua_pack(r, result, 2);
}

LOVE_NATIVE(texture_set_depth_sample_mode) {
  LoveTexture *t = check_texture(r, args, n, 0);
  int mode = love_is_nil(love_argument(args, n, 1))
                 ? 0
                 : 1 + texture_mode(r, args, n, 1, comparisons, "setDepthSampleMode");
  if (!t->id || !t->format || strncmp(t->format, "depth", 5)) {
    if (mode) {
      zx_error("Depth sampling requires a readable depth texture");
    }
    return love_nothing(r);
  }
  love_graphics_flush();
  GLenum target = texture_targets[t->type];
  glBindTexture(target, t->id);
  glTexParameteri(target, GL_TEXTURE_COMPARE_MODE,
                  mode ? GL_COMPARE_REF_TO_TEXTURE : GL_NONE);
  if (mode) {
    glTexParameteri(target, GL_TEXTURE_COMPARE_FUNC, stencil_ops[mode - 1]);
  }
  t->depth_compare = mode;
  batch_texture = 0;
  return love_nothing(r);
}

LOVE_NATIVE(texture_get_depth_sample_mode) {
  LoveTexture *t = check_texture(r, args, n, 0);
  return t->depth_compare ? love_text(r, comparisons[t->depth_compare - 1]) : zx_void();
}

LOVE_NATIVE(texture_set_wrap) {
  static const GLint mode[] = {GL_CLAMP_TO_EDGE, GL_REPEAT, GL_MIRRORED_REPEAT, 0x812D};
  LoveTexture *t = check_texture(r, args, n, 0);
  int x = texture_mode(r, args, n, 1, wraps, "setWrap");
  int y = love_is_nil(love_argument(args, n, 2))
              ? x
              : texture_mode(r, args, n, 2, wraps, "setWrap");
  int z = love_is_nil(love_argument(args, n, 3))
              ? x
              : texture_mode(r, args, n, 3, wraps, "setWrap");
  if ((x == 3 || y == 3 || (t->type != LOVE_TEXTURE_2D && z == 3)) &&
      !clamp_zero_supported()) {
    return zx_boolean(0);
  }
  love_graphics_flush();
  GLenum target = texture_targets[t->type];
  glBindTexture(target, t->id);
  glTexParameteri(target, GL_TEXTURE_WRAP_S, mode[x]);
  glTexParameteri(target, GL_TEXTURE_WRAP_T, mode[y]);
  if (t->type != LOVE_TEXTURE_2D) {
    glTexParameteri(target, GL_TEXTURE_WRAP_R, mode[z]);
  }
  batch_texture = 0;
  t->wrap_s = x;
  t->wrap_t = y;
  t->wrap_r = z;
  return zx_boolean(1);
}

LOVE_NATIVE(texture_get_wrap) {
  LoveTexture *t = check_texture(r, args, n, 0);
  ZxValue result[] = {love_text(r, wraps[t->wrap_s]), love_text(r, wraps[t->wrap_t]),
                      love_text(r, wraps[t->wrap_r])};
  return zlua_pack(r, result, 3);
}

const LoveFunction love_texture_methods[] = {
    {"Texture", "getWidth", texture_width},
    {"Texture", "getHeight", texture_height},
    {"Texture", "getDimensions", texture_dimensions},
    {"Texture", "getPixelWidth", texture_width},
    {"Texture", "getPixelHeight", texture_height},
    {"Texture", "getPixelDimensions", texture_dimensions},
    {"Texture", "getFormat", texture_format},
    {"Texture", "getTextureType", texture_type},
    {"Texture", "isReadable", texture_readable},
    {"Texture", "getDepth", texture_depth},
    {"Texture", "getLayerCount", texture_layers},
    {"Texture", "getDPIScale", texture_dpi},
    {"Texture", "getMipmapCount", texture_level_count},
    {"Texture", "setFilter", texture_set_filter},
    {"Texture", "getFilter", texture_get_filter},
    {"Texture", "setMipmapFilter", texture_set_mipmap_filter},
    {"Texture", "getMipmapFilter", texture_get_mipmap_filter},
    {"Texture", "setDepthSampleMode", texture_set_depth_sample_mode},
    {"Texture", "getDepthSampleMode", texture_get_depth_sample_mode},
    {"Texture", "setWrap", texture_set_wrap},
    {"Texture", "getWrap", texture_get_wrap},
    {NULL, NULL, NULL}};

LOVE_NATIVE(canvas_new_image_data) {
  LoveCanvas *canvas = love_check(args, n, 0, &love_canvas_class, "newImageData");
  if (texture_is_target(&canvas->texture)) {
    zx_error("Cannot read pixels from the active Canvas");
  }
  double level = love_optional(r, args, n, 2, 1, "newImageData");
  if (!(level >= 1 && level <= canvas->texture.levels && level == floor(level))) {
    zx_error("Invalid mipmap index");
  }
  if (canvas->texture.unreadable ||
      canvas->format->attachment != GL_COLOR_ATTACHMENT0 ||
      love_optional(r, args, n, 1, 1, "newImageData") != 1) {
    zx_error("Canvas pixels cannot be read from this slice");
  }
  int mip = (int)level;
  int full_width = mip_size(canvas->texture.width, mip - 1);
  int full_height = mip_size(canvas->texture.height, mip - 1);
  int x = 0, y = 0, width = full_width, height = full_height;
  if (!love_is_nil(love_argument(args, n, 3))) {
    x = love_image_integer(r, args, n, 3, "newImageData");
    y = love_image_integer(r, args, n, 4, "newImageData");
    width = love_image_integer(r, args, n, 5, "newImageData");
    height = love_image_integer(r, args, n, 6, "newImageData");
  }
  if (x < 0 || y < 0 || width <= 0 || height <= 0 || x > full_width - width ||
      y > full_height - height || (size_t)width > SIZE_MAX / 4 / (size_t)height) {
    zx_error("Invalid Canvas rectangle");
  }
  unsigned char *pixels = malloc((size_t)width * (size_t)height * 4);
  if (!pixels) {
    zx_error("out of memory");
  }
  love_graphics_flush();
  canvas_finish(canvas);
  /* The base texture is already attached, including the resolve target of
     a multisampled canvas. Other levels need a temporary attachment. */
  GLuint framebuffer =
      canvas->resolve_framebuffer ? canvas->resolve_framebuffer : canvas->framebuffer;
  if (mip != 1) {
    glGenFramebuffers(1, &framebuffer);
  }
  glBindFramebuffer(GL_READ_FRAMEBUFFER, framebuffer);
  if (mip != 1) {
    glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                           canvas->texture.id, mip - 1);
  }
  /* Canvas projection maps the first logical row to GL row zero. */
  glReadPixels(x, y, width, height, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
  GLenum error = glGetError();
  if (error != GL_NO_ERROR &&
      (canvas->format->type == GL_FLOAT || canvas->format->type == GL_HALF_FLOAT ||
       canvas->format->internal == GL_R11F_G11F_B10F)) {
    size_t count = (size_t)width * height * 4;
    float *values =
        count <= SIZE_MAX / sizeof *values ? malloc(count * sizeof *values) : NULL;
    if (values) {
      glReadPixels(x, y, width, height, GL_RGBA, GL_FLOAT, values);
      error = glGetError();
      if (error == GL_NO_ERROR) {
        for (size_t i = 0; i < count; i++) {
          pixels[i] = (unsigned char)lroundf(255 * fminf(1, fmaxf(0, values[i])));
        }
      }
      free(values);
    }
  }
  glBindFramebuffer(GL_READ_FRAMEBUFFER, current_framebuffer);
  if (mip != 1) {
    glDeleteFramebuffers(1, &framebuffer);
  }
  if (error != GL_NO_ERROR) {
    free(pixels);
    zx_error("Could not read Canvas pixels");
  }
  return love_image_data(r, width, height, pixels);
}

LOVE_NATIVE(canvas_get_msaa) {
  LoveCanvas *canvas = love_check(args, n, 0, &love_canvas_class, "getMSAA");
  return zx_number(canvas->samples);
}

static const char *const mipmap_modes[] = {"none", "auto", "manual", NULL};

LOVE_NATIVE(canvas_get_mipmap_mode) {
  LoveCanvas *canvas = love_check(args, n, 0, &love_canvas_class, "getMipmapMode");
  return love_text(r, mipmap_modes[canvas->mipmap]);
}

LOVE_NATIVE(canvas_generate_mipmaps) {
  LoveCanvas *canvas = love_check(args, n, 0, &love_canvas_class, "generateMipmaps");
  if (texture_is_target(&canvas->texture) || !canvas->mipmap ||
      canvas->texture.unreadable) {
    zx_error("Cannot generate mipmaps for this Canvas");
  }
  love_graphics_flush();
  canvas_finish(canvas);
  glBindTexture(GL_TEXTURE_2D, canvas->texture.id);
  glGenerateMipmap(GL_TEXTURE_2D);
  if (glGetError() != GL_NO_ERROR) {
    zx_error("Could not generate Canvas mipmaps");
  }
  return love_nothing(r);
}

static void set_target(LoveCanvas *canvas) {
  love_graphics_flush();
  canvas_finish(target_canvas);
  for (size_t i = 1; i < target_count; i++) {
    canvas_finish(targets[i]);
  }
  depth_target = NULL;
  target_count = 0;
  if (target_canvas != canvas) {
    canvas_switches++;
  }
  if (canvas) {
    glBindFramebuffer(GL_FRAMEBUFFER, canvas->framebuffer);
    if (needs_tests()) {
      attach_tests(canvas);
    }
    target_canvas = canvas;
    canvas->dirty = 1;
    canvas_texture = &canvas->texture;
    current_framebuffer = canvas->framebuffer;
    projection(canvas->texture.width / canvas->dpi,
               canvas->texture.height / canvas->dpi, 1, 0, 0, canvas->texture.width,
               canvas->texture.height);
  } else {
    target_canvas = NULL;
    canvas_texture = NULL;
    bind_window_framebuffer();
    window_projection();
  }
  apply_scissor();
}

static void set_target_list(LoveCanvas *const *canvases, size_t count,
                            LoveCanvas *depth_canvas) {
  if (!depth_canvas && count <= 1) {
    set_target(count ? canvases[0] : NULL);
    return;
  }
  LoveCanvas *first = count ? canvases[0] : depth_canvas;
  int width = first->texture.width, height = first->texture.height;
  GLint limit = 0;
  glGetIntegerv(GL_MAX_DRAW_BUFFERS, &limit);
  if (count > (size_t)limit) {
    zx_error("Too many Canvas render targets");
  }
  for (size_t i = 0; i < count; i++) {
    LoveCanvas *canvas = canvases[i];
    if (canvas->samples || canvas->format->attachment != GL_COLOR_ATTACHMENT0 ||
        canvas->texture.width != width || canvas->texture.height != height) {
      zx_error(
          "Canvas color targets must have matching dimensions and no multisampling");
    }
    for (size_t j = 0; j < i; j++) {
      if (canvas == canvases[j]) {
        zx_error("Canvas render targets must be distinct");
      }
    }
  }
  if (depth_canvas && (depth_canvas->format->attachment == GL_COLOR_ATTACHMENT0 ||
                       depth_canvas->samples || depth_canvas->texture.width != width ||
                       depth_canvas->texture.height != height)) {
    zx_error("Invalid depth/stencil Canvas attachment");
  }
  love_graphics_flush();
  GLuint framebuffer = 0;
  glGenFramebuffers(1, &framebuffer);
  glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
  GLenum draw_buffers[LOVE_TARGETS] = {GL_NONE};
  for (size_t i = 0; i < count; i++) {
    LoveCanvas *canvas = canvases[i];
    GLenum attachment = (GLenum)(GL_COLOR_ATTACHMENT0 + i);
    if (canvas->texture.unreadable) {
      glFramebufferRenderbuffer(GL_FRAMEBUFFER, attachment, GL_RENDERBUFFER,
                                canvas->color_buffer);
    } else {
      glFramebufferTexture2D(GL_FRAMEBUFFER, attachment, GL_TEXTURE_2D,
                             canvas->texture.id, 0);
    }
    draw_buffers[i] = attachment;
  }
  if (depth_canvas) {
    GLenum attachment = depth_canvas->format->attachment;
    if (depth_canvas->texture.unreadable) {
      glFramebufferRenderbuffer(GL_FRAMEBUFFER, attachment, GL_RENDERBUFFER,
                                depth_canvas->color_buffer);
    } else {
      glFramebufferTexture2D(GL_FRAMEBUFFER, attachment, GL_TEXTURE_2D,
                             depth_canvas->texture.id, 0);
    }
  }
  glDrawBuffers(count ? (GLsizei)count : 1, draw_buffers);
  glReadBuffer(count ? GL_COLOR_ATTACHMENT0 : GL_NONE);
  if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
    glBindFramebuffer(GL_FRAMEBUFFER, current_framebuffer);
    glDeleteFramebuffers(1, &framebuffer);
    zx_error("Unsupported combination of Canvas targets");
  }
  canvas_finish(target_canvas);
  for (size_t i = 1; i < target_count; i++) {
    canvas_finish(targets[i]);
  }
  glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
  glDeleteFramebuffers(1, &targets_framebuffer);
  current_framebuffer = targets_framebuffer = framebuffer;
  target_count = count;
  memcpy(targets, canvases, count * sizeof *targets);
  depth_target = depth_canvas;
  target_canvas = first;
  canvas_texture = &first->texture;
  for (size_t i = 0; i < count; i++) {
    canvases[i]->dirty = 1;
  }
  projection(width / first->dpi, height / first->dpi, 1, 0, 0, width, height);
  apply_tests();
  apply_scissor();
  canvas_switches++;
}

static void set_target_table(ZxRuntime *r, ZxValue table) {
  LoveCanvas *canvases[LOVE_TARGETS];
  size_t count = zlua_table_length(table);
  if (count > LOVE_TARGETS) {
    zx_error("Too many Canvas render targets");
  }
  for (size_t i = 0; i < count; i++) {
    ZxValue item = zlua_table_get(table, zx_number(i + 1));
    canvases[i] = love_check(&item, 1, 0, &love_canvas_class, "setCanvas");
  }
  ZxValue depth_value = love_field(r, table, "depthstencil");
  LoveCanvas *depth_canvas = NULL;
  if (!love_is_nil(depth_value) && depth_value.type != ZX_BOOLEAN) {
    depth_canvas =
        love_check(&depth_value, 1, 0, &love_canvas_class, "setCanvas depthstencil");
  }
  set_target_list(canvases, count, depth_canvas);
  if (!depth_canvas && target_canvas &&
      (zlua_truth(depth_value) || zlua_truth(love_field(r, table, "depth")) ||
       zlua_truth(love_field(r, table, "stencil")))) {
    attach_tests(target_canvas);
    if (current_framebuffer == targets_framebuffer) {
      glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT,
                                GL_RENDERBUFFER, target_canvas->depth_stencil);
    }
  }
}

LOVE_NATIVE_VALUES(canvas_render_to) {
  LoveCanvas *c = love_check(args, n, 0, &love_canvas_class, "renderTo");
  ZxValue callback = love_argument(args, n, 1);
  if (callback.type != ZX_FUNCTION) {
    zx_error("renderTo requires a function");
  }
  ZxValue saved[] = {love_registry(r, "canvas"), zx_void()};
  ZxRoots roots = {r->roots, saved, 2};
  r->roots = &roots;
  set_target(c);
  love_set_registry(r, "canvas", args[0]);
  int ok = zx_protected_call(r, callback, args + 2, n - 2, &saved[1]);
  if (zlua_is_table(saved[0])) {
    set_target_table(r, saved[0]);
  } else {
    set_target(zx_userdata_data(saved[0], &love_canvas_class));
  }
  love_set_registry(r, "canvas", saved[0]);
  r->roots = roots.parent;
  if (!ok) {
    zx_throw(r, saved[1]);
  }
  return love_nothing(r);
}

static const LoveFunction canvas_methods[] = {
    {"Canvas", "newImageData", canvas_new_image_data},
    {"Canvas", "getMSAA", canvas_get_msaa},
    {"Canvas", "getMipmapMode", canvas_get_mipmap_mode},
    {"Canvas", "generateMipmaps", canvas_generate_mipmaps},
    {"Canvas", "renderTo", canvas_render_to},
    {NULL, NULL, NULL}};

LOVE_NATIVE(new_canvas) {
  (void)self;
  love_boot(r);
  int width = love_is_nil(love_argument(args, n, 0))
                  ? window_width
                  : love_image_integer(r, args, n, 0, "newCanvas");
  int height = love_is_nil(love_argument(args, n, 1))
                   ? window_height
                   : love_image_integer(r, args, n, 1, "newCanvas");
  ZxValue settings = love_argument(args, n, 2);
  if (!love_is_nil(settings) && !zlua_is_table(settings) &&
      settings.type != ZX_OBJECT) {
    zx_error("Expected a Canvas settings table");
  }
  ZxValue requested_type = love_field(r, settings, "type");
  if (!love_is_nil(requested_type)) {
    char *type = love_string(r, &requested_type, 1, 0, NULL, "newCanvas type");
    int supported = !strcmp(type, "2d");
    free(type);
    if (!supported) {
      zx_error("Only 2d Canvas targets are supported");
    }
  }
  ZxValue requested_format = love_field(r, settings, "format");
  ZxValue requested_dpi = love_field(r, settings, "dpiscale");
  ZxValue requested_mipmap = love_field(r, settings, "mipmaps");
  ZxValue requested_samples = love_field(r, settings, "msaa");
  ZxValue requested_readable = love_field(r, settings, "readable");
  size_t index = 0;
  if (!love_is_nil(requested_format)) {
    char *name = love_string(r, &requested_format, 1, 0, NULL, "newCanvas format");
    if (!strcmp(name, "hdr")) {
      index = 1;
    } else if (strcmp(name, "normal")) {
      for (index = 0;
           index < LOVE_PIXEL_FORMATS && strcmp(name, canvas_pixel_formats[index].name);
           index++) {
      }
    }
    free(name);
  }
  if (index == LOVE_PIXEL_FORMATS) {
    zx_error("Invalid Canvas pixel format");
  }
  const LovePixelFormat *format = &canvas_pixel_formats[index];
  int color = format->attachment == GL_COLOR_ATTACHMENT0;
  int readable = love_boolean(&requested_readable, 1, 0, color);
  float dpi =
      (float)love_optional(r, &requested_dpi, 1, 0, dpi_scale, "newCanvas dpiscale");
  int mipmap =
      love_is_nil(requested_mipmap)
          ? LOVE_MIPMAP_NONE
          : option(r, &requested_mipmap, 1, 0, mipmap_modes, "newCanvas mipmaps");
  int samples = love_is_nil(requested_samples)
                    ? 0
                    : love_image_integer(r, &requested_samples, 1, 0, "newCanvas msaa");
  GLint limit = 0, max_samples = 0;
  glGetIntegerv(GL_MAX_TEXTURE_SIZE, &limit);
  glGetIntegerv(GL_MAX_SAMPLES, &max_samples);
  if (width <= 0 || height <= 0 || !(dpi > 0) || width * dpi > limit ||
      height * dpi > limit) {
    zx_error("Invalid canvas dimensions");
  }
  if (samples < 0 || samples > max_samples || (samples > 1 && readable && !color) ||
      (mipmap && (!readable || !color)) || !canvas_format_supported(index, readable)) {
    zx_error("Unsupported Canvas format or settings");
  }
  width = (int)lroundf(width * dpi);
  height = (int)lroundf(height * dpi);
  if (width <= 0 || height <= 0) {
    zx_error("Canvas pixel dimensions must be positive");
  }
  LoveCanvas *canvas = calloc(1, sizeof *canvas);
  if (!canvas) {
    zx_error("out of memory");
  }
  canvas_count++;
  canvas->format = format;
  canvas->mipmap = mipmap;
  canvas->dpi = dpi;
  love_graphics_flush();
  glGenFramebuffers(1, &canvas->framebuffer);
  glBindFramebuffer(GL_FRAMEBUFFER, canvas->framebuffer);
  if (readable) {
    canvas->texture = begin_texture(LOVE_TEXTURE_2D, width, height, default_nearest);
    canvas->texture.levels = mipmap ? mip_count(width, height, 1) : 1;
    size_t bytes = 0;
#ifdef __ANDROID__
    /* ES 3 canvases have a fixed sized format and never redefine their levels. */
    glTexStorage2D(GL_TEXTURE_2D, canvas->texture.levels, format->internal, width,
                   height);
#endif
    for (int level = 0; level < canvas->texture.levels; level++) {
      int w = mip_size(width, level), h = mip_size(height, level);
#ifndef __ANDROID__
      glTexImage2D(GL_TEXTURE_2D, level, format->internal, w, h, 0, format->external,
                   format->type, NULL);
#endif
      bytes += (size_t)w * h * format->bytes;
    }
    texture_bytes(&canvas->texture, bytes);
    canvas->texture.mipmap = mipmap;
    canvas->texture.mip_filter = mipmap ? 1 : 0;
    love_texture_filters(&canvas->texture, default_nearest, default_nearest);
    glFramebufferTexture2D(GL_FRAMEBUFFER, format->attachment, GL_TEXTURE_2D,
                           canvas->texture.id, 0);
    if (samples > 1) {
      canvas->resolve_framebuffer = canvas->framebuffer;
      glGenFramebuffers(1, &canvas->framebuffer);
      glBindFramebuffer(GL_FRAMEBUFFER, canvas->framebuffer);
    }
  }
  if (!readable || samples > 1) {
    glGenRenderbuffers(1, &canvas->color_buffer);
    glBindRenderbuffer(GL_RENDERBUFFER, canvas->color_buffer);
    if (samples > 1) {
      glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, format->internal,
                                       width, height);
      glGetRenderbufferParameteriv(GL_RENDERBUFFER, GL_RENDERBUFFER_SAMPLES,
                                   &canvas->samples);
    } else {
      glRenderbufferStorage(GL_RENDERBUFFER, format->internal, width, height);
    }
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, format->attachment, GL_RENDERBUFFER,
                              canvas->color_buffer);
  }
  canvas->texture.width = width;
  canvas->texture.height = height;
  canvas->texture.dpi = dpi;
  canvas->texture.format = format->name;
  canvas->texture.unreadable = !readable;
  if (!readable) {
    canvas->texture.levels = canvas->texture.slices = 1;
  }
  configure_attachment(format->attachment);
  if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE ||
      glGetError() != GL_NO_ERROR) {
    glBindFramebuffer(GL_FRAMEBUFFER, current_framebuffer);
    canvas_finalize(canvas);
    zx_error("Could not create canvas framebuffer");
  }
  glDisable(GL_SCISSOR_TEST);
  glClearColor(0, 0, 0, 0);
  clear_buffers();
  glBindFramebuffer(GL_FRAMEBUFFER, current_framebuffer);
  apply_scissor();
  return love_object(r, &love_canvas_class, canvas, "Canvas", canvas_methods);
}

LOVE_NATIVE(set_canvas) {
  love_boot(r);
  ZxValue value = love_argument(args, n, 0);
  if (zlua_is_table(value)) {
    set_target_table(r, value);
  } else if (n > 1) {
    if (n > LOVE_TARGETS) {
      zx_error("Too many Canvas render targets");
    }
    LoveCanvas *canvases[LOVE_TARGETS];
    for (size_t i = 0; i < n; i++) {
      canvases[i] = love_check(args, n, i, &love_canvas_class, "setCanvas");
    }
    value = zlua_table(r, n, 0);
    ZxRoots roots = {r->roots, &value, 1};
    r->roots = &roots;
    for (size_t i = 0; i < n; i++) {
      zlua_table_set(r, value, zx_number(i + 1), args[i]);
    }
    set_target_list(canvases, n, NULL);
    love_set_registry(r, "canvas", value);
    r->roots = roots.parent;
    return love_nothing(r);
  } else {
    LoveCanvas *canvas = zx_userdata_data(value, &love_canvas_class);
    if (!love_is_nil(value) && !canvas) {
      zx_error("bad argument #1 to 'setCanvas' (Canvas expected)");
    }
    set_target(canvas);
  }
  love_set_registry(r, "canvas", value);
  return love_nothing(r);
}

LOVE_NATIVE(get_canvas) {
  ZxValue value = love_registry(r, "canvas");
  if (!zlua_is_table(value) || depth_target) {
    return value;
  }
  ZxValue canvases[LOVE_TARGETS];
  size_t count = zlua_table_length(value);
  count = count > LOVE_TARGETS ? LOVE_TARGETS : count;
  for (size_t i = 0; i < count; i++) {
    canvases[i] = zlua_table_get(value, zx_number(i + 1));
  }
  return count ? love_values(r, canvases, count) : zx_null();
}

LoveTexture *love_canvas_texture(ZxValue value) {
  LoveCanvas *canvas = zx_userdata_data(value, &love_canvas_class);
  return canvas ? &canvas->texture : NULL;
}

LOVE_NATIVE(apply_transform) {
  STATE.transform =
      love_matrix_multiply(STATE.transform, love_transform_matrix(args, n));
  return love_nothing(r);
}

LOVE_NATIVE(replace_transform) {
  STATE.transform = love_transform_matrix(args, n);
  return love_nothing(r);
}

LOVE_NATIVE(set_mask) {
  love_boot(r);
  int mask = 0;
  for (size_t i = 0; i < 4; i++) {
    if (n && love_argument(args, n, i).type != ZX_BOOLEAN) {
      zx_error("Expected four color mask booleans");
    }
    if (love_boolean(args, n, i, 1)) {
      mask |= 1 << i;
    }
  }
  love_graphics_flush();
  STATE.mask = mask;
  apply_mask();
  return love_nothing(r);
}

LOVE_NATIVE(get_mask) {
  love_boot(r);
  ZxValue values[4];
  for (int i = 0; i < 4; i++) {
    values[i] = zx_boolean((STATE.mask & (1 << i)) != 0);
  }
  return love_values(r, values, 4);
}

static int clamp_zero_supported(void) {
#ifdef _WIN32
  return 1;
#elif defined(__EMSCRIPTEN__)
  return 0;
#else
  GLint count = 0;
  glGetIntegerv(GL_NUM_EXTENSIONS, &count);
  for (GLint i = 0; i < count; i++) {
    const char *name = (const char *)glGetStringi(GL_EXTENSIONS, i);
    if (name && (!strcmp(name, "GL_EXT_texture_border_clamp") ||
                 !strcmp(name, "GL_OES_texture_border_clamp"))) {
      return 1;
    }
  }
  return 0;
#endif
}

LOVE_NATIVE(get_supported) {
  love_boot(r);
  ZxValue table = love_argument(args, n, 0);
  if (!zlua_is_table(table)) {
    table = zlua_table(r, 0, 8);
  }
  ZxRoots roots = {r->roots, &table, 1};
  r->roots = &roots;
  const char *core[] = {"fullnpot",         "glsl3",
                        "instancing",       "lighten",
                        "pixelshaderhighp", "shaderderivatives"};
  for (size_t i = 0; i < sizeof core / sizeof *core; i++) {
    zlua_table_set(r, table, love_text(r, core[i]), zx_boolean(1));
  }
  zlua_table_set(r, table, love_text(r, "clampzero"),
                 zx_boolean(clamp_zero_supported()));
  GLint targets = 0;
  glGetIntegerv(GL_MAX_DRAW_BUFFERS, &targets);
  zlua_table_set(r, table, love_text(r, "multicanvasformats"), zx_boolean(targets > 1));
  r->roots = roots.parent;
  return table;
}

LOVE_NATIVE(get_texture_types) {
  love_boot(r);
  ZxValue table = love_argument(args, n, 0);
  if (!zlua_is_table(table)) {
    table = zlua_table(r, 0, 4);
  }
  ZxRoots roots = {r->roots, &table, 1};
  r->roots = &roots;
  const GLenum keys[] = {GL_MAX_TEXTURE_SIZE, GL_MAX_ARRAY_TEXTURE_LAYERS,
                         GL_MAX_CUBE_MAP_TEXTURE_SIZE, GL_MAX_3D_TEXTURE_SIZE};
  for (size_t i = 0; i < sizeof keys / sizeof *keys; i++) {
    GLint limit = 0;
    glGetIntegerv(keys[i], &limit);
    zlua_table_set(r, table, love_text(r, texture_types[i]), zx_boolean(limit > 0));
  }
  r->roots = roots.parent;
  return table;
}

LOVE_NATIVE(get_stats) {
  love_boot(r);
  ZxValue table = love_argument(args, n, 0);
  if (!zlua_is_table(table)) {
    table = zlua_table(r, 0, 8);
  }
  ZxRoots roots = {r->roots, &table, 1};
  r->roots = &roots;
  const char *names[] = {"drawcalls",      "drawcallsbatched", "shaderswitches",
                         "canvasswitches", "canvases",         "images",
                         "texturememory"};
  double values[] = {
      draw_calls,   batched_draws, shader_switches,       canvas_switches,
      canvas_count, image_count,   (double)texture_memory};
  for (size_t i = 0; i < sizeof names / sizeof *names; i++) {
    zlua_table_set(r, table, love_text(r, names[i]), zx_number(values[i]));
  }
  r->roots = roots.parent;
  return table;
}

LOVE_NATIVE(is_gamma_correct) {
  /* The window and default textures use a linear RGBA8 framebuffer. */
  return zx_boolean(0);
}

LOVE_NATIVE(discard) {
  love_boot(r);
#ifdef _WIN32
  if (!glInvalidateFramebuffer) {
    zx_error("Framebuffer discard is unsupported by this OpenGL context");
  }
#endif
  love_graphics_flush();
  GLenum attachments[LOVE_TARGETS + 2];
  size_t count = 0;
  ZxValue color = love_argument(args, n, 0);
  GLenum attachment = depth_target    ? depth_target->format->attachment
                      : target_canvas ? target_canvas->format->attachment
                                      : GL_COLOR_ATTACHMENT0;
  size_t colors = target_count ? target_count : attachment == GL_COLOR_ATTACHMENT0;
  for (size_t i = 0; i < colors; i++) {
    int selected = zlua_is_table(color)
                       ? zlua_truth(zlua_table_get(color, zx_number(i + 1)))
                       : love_boolean(args, n, 0, 1);
    if (selected) {
      attachments[count++] =
          current_framebuffer ? GL_COLOR_ATTACHMENT0 + (GLenum)i : GL_COLOR;
    }
  }
  if (love_boolean(args, n, 1, 1)) {
    if (attachment != GL_STENCIL_ATTACHMENT) {
      attachments[count++] = current_framebuffer ? GL_DEPTH_ATTACHMENT : GL_DEPTH;
    }
    if (attachment != GL_DEPTH_ATTACHMENT) {
      attachments[count++] = current_framebuffer ? GL_STENCIL_ATTACHMENT : GL_STENCIL;
    }
  }
  if (count) {
    glInvalidateFramebuffer(GL_FRAMEBUFFER, (GLsizei)count, attachments);
  }
  return love_nothing(r);
}

LOVE_NATIVE(system_limits) {
  love_boot(r);

  static const struct {
    const char *name;
    GLenum key;
  } limits[] = {{"texturesize", GL_MAX_TEXTURE_SIZE},
                {"cubetexturesize", GL_MAX_CUBE_MAP_TEXTURE_SIZE},
                {"volumetexturesize", GL_MAX_3D_TEXTURE_SIZE},
                {"texturelayers", GL_MAX_ARRAY_TEXTURE_LAYERS},
                {"canvasmsaa", GL_MAX_SAMPLES},
                {"multicanvas", GL_MAX_DRAW_BUFFERS}};

  ZxValue table = zlua_table(r, 0, 8);
  ZxRoots roots = {r->roots, &table, 1};
  r->roots = &roots;
  for (size_t i = 0; i < sizeof limits / sizeof limits[0]; i++) {
    GLint value = 0;
    glGetIntegerv(limits[i].key, &value);
    zlua_table_set(r, table, love_text(r, limits[i].name), zx_number(value));
  }
  GLfloat points[2] = {0};
  glGetFloatv(GL_ALIASED_POINT_SIZE_RANGE, points);
  zlua_table_set(r, table, love_text(r, "pointsize"), zx_number(points[1]));
  /* The sampler API currently accepts only isotropic filtering. */
  zlua_table_set(r, table, love_text(r, "anisotropy"), zx_number(1));
  r->roots = roots.parent;
  return table;
}

LOVE_NATIVE(renderer_info) {
  love_boot(r);
#ifdef _WIN32
  const char *name = "OpenGL";
#else
  const char *name = "OpenGL ES";
#endif
  ZxValue values[] = {love_text(r, name),
                      love_text(r, (const char *)glGetString(GL_VERSION)),
                      love_text(r, (const char *)glGetString(GL_VENDOR)),
                      love_text(r, (const char *)glGetString(GL_RENDERER))};
  return love_values(r, values, 4);
}

const LoveFunction love_graphics_functions[] = {
    {"graphics", "getSystemLimits", system_limits},
    {"graphics", "getSupported", get_supported},
    {"graphics", "getTextureTypes", get_texture_types},
    {"graphics", "getStats", get_stats},
    {"graphics", "getCanvasFormats", get_canvas_formats},
    {"graphics", "isGammaCorrect", is_gamma_correct},
    {"graphics", "captureScreenshot", capture_screenshot},
    {"graphics", "discard", discard},
    {"graphics", "newShader", new_shader},
    {"graphics", "validateShader", validate_shader},
    {"graphics", "setShader", set_shader},
    {"graphics", "getShader", get_shader},
    {"graphics", "setWireframe", set_wireframe},
    {"graphics", "isWireframe", is_wireframe},
    {"graphics", "getLineJoin", get_line_join},
    {"graphics", "getRendererInfo", renderer_info},
    {"graphics", "applyTransform", apply_transform},
    {"graphics", "replaceTransform", replace_transform},
    {"graphics", "setColorMask", set_mask},
    {"graphics", "getColorMask", get_mask},
    {"graphics", "getImageFormats", get_image_formats},
    {"graphics", "setColor", set_color},
    {"graphics", "getColor", get_color},
    {"graphics", "setBackgroundColor", set_background_color},
    {"graphics", "getBackgroundColor", get_background_color},
    {"graphics", "clear", clear},
    {"graphics", "setDepthMode", set_depth},
    {"graphics", "getDepthMode", get_depth},
    {"graphics", "setMeshCullMode", set_cull},
    {"graphics", "getMeshCullMode", get_cull},
    {"graphics", "setFrontFaceWinding", set_front},
    {"graphics", "getFrontFaceWinding", get_front},
    {"graphics", "setStencilTest", set_stencil},
    {"graphics", "getStencilTest", get_stencil},
    {"graphics", "stencil", stencil},
    {"graphics", "present", present},

    {"graphics", "origin", origin},
    {"graphics", "translate", translate},
    {"graphics", "rotate", rotate},
    {"graphics", "scale", scale},
    {"graphics", "shear", shear},
    {"graphics", "push", push},
    {"graphics", "pop", pop},
    {"graphics", "transformPoint", transform_point},
    {"graphics", "inverseTransformPoint", inverse_transform_point},
    {"graphics", "setLineWidth", set_line_width},
    {"graphics", "getLineWidth", get_line_width},
    {"graphics", "setPointSize", set_point_size},
    {"graphics", "getPointSize", get_point_size},
    {"graphics", "setLineStyle", set_line_style},
    {"graphics", "getLineStyle", get_line_style},
    {"graphics", "setLineJoin", set_line_join},
    {"graphics", "setBlendMode", set_blend_mode},
    {"graphics", "getBlendMode", get_blend_mode},
    {"graphics", "setScissor", set_scissor},
    {"graphics", "intersectScissor", intersect_scissor},
    {"graphics", "getScissor", get_scissor},
    {"graphics", "getWidth", get_width},
    {"graphics", "getHeight", get_height},
    {"graphics", "getDimensions", get_dimensions},
    {"graphics", "getDPIScale", get_dpi_scale},
    {"graphics", "getPixelWidth", get_pixel_width},
    {"graphics", "getPixelHeight", get_pixel_height},
    {"graphics", "getPixelDimensions", get_pixel_dimensions},
    {"graphics", "getStackDepth", get_stack_depth},
    {"graphics", "flushBatch", flush_batch},
    {"graphics", "setDefaultFilter", set_default_filter},
    {"graphics", "getDefaultFilter", get_default_filter},
    {"graphics", "isActive", is_active},
    {"graphics", "reset", reset},
    {"graphics", "draw", draw},
    {"graphics", "drawInstanced", draw_instanced},
    {"graphics", "drawLayer", draw_layer},
    {"graphics", "newCanvas", new_canvas},
    {"graphics", "newMesh", new_mesh},
    {"graphics", "newSpriteBatch", new_batch},
    {"graphics", "setCanvas", set_canvas},
    {"graphics", "getCanvas", get_canvas},
    {NULL, NULL, NULL}};
