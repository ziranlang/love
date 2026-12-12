#include "love.h"
#include "compressed.h"
#include "stroke.h"

#ifdef _WIN32
#include <windows.h>
#include <GL/gl.h>
#include <GL/glext.h>
#else
#include <GLES3/gl3.h>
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
  X(PFNGLVERTEXATTRIBPOINTERPROC, glVertexAttribPointer)

#define DECLARE_GL(type, name) static type name;
LOVE_GL_FUNCTIONS(DECLARE_GL)
#undef DECLARE_GL

static void load_gl(void) {
#define LOAD_GL(type, name)                                                            \
  name = (type)(void (*)(void))wglGetProcAddress(#name);                               \
  if (!name) {                                                                         \
    zx_error("love: missing OpenGL function %s", #name);                               \
  }
  LOVE_GL_FUNCTIONS(LOAD_GL)
#undef LOAD_GL
}

#define LOVE_GLSL_VERSION "#version 330 core\n"
#define LOVE_GLSL_PRECISION ""
#else
#define LOVE_GLSL_VERSION "#version 300 es\n"
#define LOVE_GLSL_PRECISION "precision mediump float;\n"
#endif

/* A batched 2D renderer: one shader, vertices with position, texture
   coordinate and color, flushed when the texture or render state changes. */

typedef ZmVertex Vertex;

typedef struct {
  LoveMatrix transform;
  LoveColor color;
  float line_width, point_size;
  int mask;
  int compare_depth, write_depth, compare_stencil, reference, cull, clockwise;
  int blend, premultiplied, scissor, scissor_rect[4], pushed_all, rough_line;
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

static GLuint program, vertex_buffer, vertex_array;
static GLint projection_uniform;
static LoveTexture white;
static Vertex *vertices;
static size_t vertex_count, vertex_capacity;
static GLuint batch_texture;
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
static int started, default_nearest;
static LoveColor background = {0, 0, 0, 1};
static State states[64];
static int depth;
static GLuint current_framebuffer;

typedef struct {
  LoveTexture texture;
  GLuint framebuffer, depth_stencil;
} LoveCanvas;

static LoveTexture *canvas_texture;
static LoveCanvas *target_canvas;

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
                      "layout(location = 0) in vec2 position;\n"
                      "layout(location = 1) in vec2 texcoord;\n"
                      "layout(location = 2) in vec4 color;\n"
                      "out vec2 uv;\n"
                      "out vec4 tint;\n"
                      "void main() {\n"
                      "  uv = texcoord;\n"
                      "  tint = color * modulation;\n"
                      "  gl_Position = projection * vec4(position, 0.0, 1.0);\n"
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

static LoveTexture begin_texture(int width, int height, int nearest) {
  love_graphics_flush();
  LoveTexture t = {.levels = 1,
                   .width = width,
                   .height = height,
                   .min_nearest = nearest,
                   .mag_nearest = nearest};
  glGenTextures(1, &t.id);
  glBindTexture(GL_TEXTURE_2D, t.id);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER,
                  nearest ? GL_NEAREST : GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER,
                  nearest ? GL_NEAREST : GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  batch_texture = 0;
  return t;
}

LoveTexture love_texture_create(int width, int height, const unsigned char *rgba,
                                int nearest) {
  LoveTexture t = begin_texture(width, height, nearest);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE,
               rgba);
  return t;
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
  if (result.type != ZX_TABLE) {
    result = zx_table(r, 0, 64);
  }
  ZxRoots roots = {r->roots, &result, 1};
  r->roots = &roots;
  static const char *const raw[] = {"r8",      "rg8",      "rgba8", "r16",     "rg16",
                                    "rgba16",  "r16f",     "rg16f", "rgba16f", "r32f",
                                    "rg32f",   "rgba32f",  "rgba4", "rgb5a1",  "rgb565",
                                    "rgb10a2", "rg11b10f", NULL};
  for (int i = 0; raw[i]; i++) {
    zx_table_set(r, result, love_text(r, raw[i]), zx_boolean(!strcmp(raw[i], "rgba8")));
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
    zx_table_set(r, result, love_text(r, format->name), zx_boolean(supported));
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
  LoveTexture t = begin_texture(base->width, base->height, nearest);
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
  return t;
}

void love_texture_update(LoveTexture *t, int x, int y, int width, int height,
                         const unsigned char *rgba) {
  love_graphics_flush();
  glBindTexture(GL_TEXTURE_2D, t->id);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
  glTexSubImage2D(GL_TEXTURE_2D, 0, x, y, width, height, GL_RGBA, GL_UNSIGNED_BYTE,
                  rgba);
  batch_texture = 0;
}

void love_texture_filters(LoveTexture *t, int min_nearest, int mag_nearest) {
  love_graphics_flush();
  glBindTexture(GL_TEXTURE_2D, t->id);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER,
                  min_nearest ? GL_NEAREST : GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER,
                  mag_nearest ? GL_NEAREST : GL_LINEAR);
  t->min_nearest = min_nearest;
  t->mag_nearest = mag_nearest;
  batch_texture = 0;
}

void love_texture_destroy(LoveTexture *t) {
  if (t->id && started) {
    love_graphics_flush();
    glDeleteTextures(1, &t->id);
  }
  t->id = 0;
}

int love_default_nearest(void) {
  return default_nearest;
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
  started = 1;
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
  glUniform4f(tint_uniform, 1, 1, 1, 1);
  create_batch(&vertex_array, &vertex_buffer);
  unsigned char pixel[] = {255, 255, 255, 255};
  white = love_texture_create(1, 1, pixel, 1);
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
  if (!canvas || canvas->depth_stencil) {
    return;
  }
  glGenRenderbuffers(1, &canvas->depth_stencil);
  glBindRenderbuffer(GL_RENDERBUFFER, canvas->depth_stencil);
  glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, canvas->texture.width,
                        canvas->texture.height);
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
  if (needs_tests() && target_canvas && canvas_texture == &target_canvas->texture) {
    attach_tests(target_canvas);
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

static int stencil_ref(const ZxValue *args, size_t n, size_t i, int def) {
  double x = love_optional(args, n, i, def, "stencil");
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
  int ref = stencil_ref(args, n, 1, 0);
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
  int ref = stencil_ref(args, n, 2, 1);
  int numeric = love_argument(args, n, 3).type == ZX_NUMBER;
  int initial = numeric ? stencil_ref(args, n, 3, 0) : 0;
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
  STATE.transform = (LoveMatrix){1, 0, 0, 1, 0, 0};
  STATE.color = (LoveColor){1, 1, 1, 1};
  STATE.mask = 15;
  STATE.compare_depth = STATE.write_depth = STATE.compare_stencil = STATE.reference =
      STATE.cull = STATE.clockwise = 0;
  STATE.line_width = 1;
  STATE.rough_line = 0;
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

void love_graphics_flush(void) {
  if (!vertex_count || !started) {
    vertex_count = 0;
    return;
  }
  glActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_2D, batch_texture);
  glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(vertex_count * sizeof(Vertex)), vertices,
               GL_STREAM_DRAW);
  glDrawArrays(GL_TRIANGLES, 0, (GLsizei)vertex_count);
  vertex_count = 0;
}

static void reserve(size_t count, GLuint texture) {
  if (texture != batch_texture) {
    love_graphics_flush();
    batch_texture = texture;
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
static int layer_depth;

void love_graphics_stop(void) {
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
    glDeleteProgram(program);
  }
  free(vertices);
  vertices = NULL;
  vertex_capacity = 0;
  batch_texture = current_framebuffer = 0;
  vertex_buffer = vertex_array = program = 0;
  target_canvas = NULL;
  canvas_texture = NULL;
  memset(layers, 0, sizeof layers);
  layer_depth = 0;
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
  float uv[] = {0, 1, 1, 1, 1, 0, 0, 1, 1, 0, 0, 0};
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
  love_graphics_flush();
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
  clear_buffers();
  apply_scissor();
}

void love_graphics_present(void) {
  love_graphics_flush();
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
  love_window_present();
}

/* Drawing parameters */

static LoveColor color_arguments(const ZxValue *args, size_t n, const char *function) {
  ZxValue first = love_argument(args, n, 0);
  if (first.type == ZX_TABLE) {
    double c[4] = {1, 1, 1, 1};
    for (int i = 0; i < 4; i++) {
      double number;
      if (zx_lua_tonumber(zx_table_get(first, zx_number(i + 1)), &number)) {
        c[i] = number;
      } else if (i < 3) {
        zx_error("bad argument #1 to '%s' (expected four numbers)", function);
      }
    }
    return (LoveColor){(float)c[0], (float)c[1], (float)c[2], (float)c[3]};
  }
  return (LoveColor){(float)love_number(args, n, 0, function),
                     (float)love_number(args, n, 1, function),
                     (float)love_number(args, n, 2, function),
                     (float)love_optional(args, n, 3, 1, function)};
}

static ZxValue color_values(ZxRuntime *r, LoveColor c) {
  ZxValue values[] = {zx_number(c.r), zx_number(c.g), zx_number(c.b), zx_number(c.a)};
  return zx_lua_pack(r, values, 4);
}

LOVE_NATIVE(set_color) {
  (void)self;
  STATE.color = color_arguments(args, n, "setColor");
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
  background = color_arguments(args, n, "setBackgroundColor");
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
  if (n && !love_is_nil(args[0]) && args[0].type != ZX_BOOLEAN) {
    c = color_arguments(args, n, "clear");
  }
  glClearColor(c.r, c.g, c.b, c.a);
  clear_buffers();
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
                  (float)love_number(args, n, 0, "translate"),
                  (float)love_number(args, n, 1, "translate")};
  STATE.transform = love_matrix_multiply(STATE.transform, t);
  return love_nothing(r);
}

LOVE_NATIVE(rotate) {
  (void)self;
  double angle = love_number(args, n, 0, "rotate");
  float c = (float)cos(angle), s = (float)sin(angle);
  STATE.transform =
      love_matrix_multiply(STATE.transform, (LoveMatrix){c, s, -s, c, 0, 0});
  return love_nothing(r);
}

LOVE_NATIVE(scale) {
  (void)self;
  double sx = love_number(args, n, 0, "scale");
  double sy = love_optional(args, n, 1, sx, "scale");
  STATE.transform = love_matrix_multiply(
      STATE.transform, (LoveMatrix){(float)sx, 0, 0, (float)sy, 0, 0});
  return love_nothing(r);
}

LOVE_NATIVE(shear) {
  (void)self;
  float kx = (float)love_number(args, n, 0, "shear");
  float ky = (float)love_number(args, n, 1, "shear");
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
  love_graphics_point(STATE.transform, (float)love_number(args, n, 0, "transformPoint"),
                      (float)love_number(args, n, 1, "transformPoint"), out);
  ZxValue values[] = {zx_number(out[0]), zx_number(out[1])};
  return zx_lua_pack(r, values, 2);
}

LOVE_NATIVE(inverse_transform_point) {
  (void)self;
  LoveMatrix m = STATE.transform;
  double det = m.a * m.d - m.b * m.c;
  double x = love_number(args, n, 0, "inverseTransformPoint") - m.e;
  double y = love_number(args, n, 1, "inverseTransformPoint") - m.f;
  ZxValue values[] = {zx_number((m.d * x - m.c * y) / det),
                      zx_number((-m.b * x + m.a * y) / det)};
  return zx_lua_pack(r, values, 2);
}

LOVE_NATIVE(set_line_width) {
  (void)self;
  STATE.line_width = (float)love_number(args, n, 0, "setLineWidth");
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
  STATE.point_size = (float)love_number(args, n, 0, "setPointSize");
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

LOVE_NATIVE(set_line_join) {
  (void)self;
  (void)args;
  (void)n;
  return love_nothing(r);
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
  int premultiplied = alpha && !strcmp(alpha, "premultiplied");
  int valid = !alpha || premultiplied || !strcmp(alpha, "alphamultiply");
  free(alpha);
  if (!valid) {
    zx_error("Invalid blend alpha mode");
  }
  if (!premultiplied &&
      (mode == BLEND_MULTIPLY || mode == BLEND_LIGHTEN || mode == BLEND_DARKEN)) {
    zx_error("This blend mode requires premultiplied alpha");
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
  return zx_lua_pack(r, values, 2);
}

LOVE_NATIVE(set_scissor) {
  (void)self;
  love_graphics_flush();
  if (love_is_nil(love_argument(args, n, 0))) {
    STATE.scissor = 0;
  } else {
    STATE.scissor = 1;
    for (int i = 0; i < 4; i++) {
      STATE.scissor_rect[i] = (int)floor(love_number(args, n, (size_t)i, "setScissor"));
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
  int x = (int)love_number(args, n, 0, "intersectScissor");
  int y = (int)love_number(args, n, 1, "intersectScissor");
  int w = (int)love_number(args, n, 2, "intersectScissor");
  int h = (int)love_number(args, n, 3, "intersectScissor");
  if (STATE.scissor) {
    int x2 = fmin(x + w, STATE.scissor_rect[0] + STATE.scissor_rect[2]);
    int y2 = fmin(y + h, STATE.scissor_rect[1] + STATE.scissor_rect[3]);
    x = fmax(x, STATE.scissor_rect[0]);
    y = fmax(y, STATE.scissor_rect[1]);
    w = x2 - x;
    h = y2 - y;
  }
  love_graphics_flush();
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
  return zx_lua_pack(r, values, 4);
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
  return zx_lua_pack(r, values, 2);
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
  return zx_lua_pack(r, values, 2);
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
  return zx_lua_pack(r, values, 3);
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
  love_graphics_reset();
  return love_nothing(r);
}

/* love.graphics.draw(drawable, [quad], x, y, r, sx, sy, ox, oy, kx, ky) */
/* Meshes: polygons from vertex tables {x, y, u, v, r, g, b, a}, drawn as a
   fan, a strip or separate triangles, textured by an Image or Canvas. */

typedef struct {
  float *xy, *uv;
  LoveColor *colors;
  size_t count;
  int mode, disabled;
  size_t *indices, mapped;
  ZmRange range;
  ZxValue texture;
} LoveMesh;

static void mesh_finalize(void *data) {
  LoveMesh *mesh = data;
  free(mesh->indices);
  free(mesh->xy);
  free(mesh->uv);
  free(mesh->colors);
  free(mesh);
}

static void mesh_trace(void *data, void (*mark)(ZxValue)) {
  mark(((LoveMesh *)data)->texture);
}

const ZxClass love_mesh_class = {
    .name = "Mesh", .finalize = mesh_finalize, .trace = mesh_trace};

static double mesh_component(ZxValue vertex, int index, double fallback) {
  double number;
  ZxValue value = zx_table_get(vertex, zx_number(index));
  if (love_is_nil(value)) {
    return fallback;
  }
  if (!zx_lua_tonumber(value, &number)) {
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
static const char *const attributes[] = {"VertexPosition", "VertexTexCoord",
                                         "VertexColor", NULL};

static size_t checked_index(double x, size_t count) {
  if (!(x >= 1 && x <= (double)count && x == floor(x))) {
    zx_error("Index out of range");
  }
  return (size_t)x - 1;
}

static ZmRange draw_range(const ZxValue *args, size_t n) {
  if (love_is_nil(love_argument(args, n, 1))) {
    return (ZmRange){0};
  }
  return (ZmRange){checked_index(love_number(args, n, 1, "setDrawRange"), INT32_MAX),
                   checked_index(love_number(args, n, 2, "setDrawRange"), INT32_MAX) +
                       1};
}

static void set_components(LoveMesh *m, size_t i, int a, const ZxValue *v, size_t n) {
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
    if (n && v->type == ZX_TABLE) {
      d = mesh_component(v[0], k + 1, d);
    } else {
      d = love_optional(v, n, k, d, "setVertex");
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
  LoveColor c = m->colors[i];
  ZxValue v[] = {zx_number(m->xy[2 * i]), zx_number(m->xy[2 * i + 1]),
                 zx_number(m->uv[2 * i]), zx_number(m->uv[2 * i + 1]),
                 zx_number(c.r),          zx_number(c.g),
                 zx_number(c.b),          zx_number(c.a)};
  return love_values(r, v + (a == 2 ? 2 : a == 3 ? 4 : 0), !a ? 8 : a == 3 ? 4 : 2);
}

#define MESH LoveMesh *m = love_check(args, n, 0, &love_mesh_class, "Mesh")
#define VERTEX checked_index(love_number(args, n, 1, "Mesh"), m->count)
#define ATTRIBUTE (int)checked_index(love_number(args, n, 2, "Mesh"), 3) + 1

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
  m->range = draw_range(args, n);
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
  set_components(m, i, 0, args + 2, n - 2);
  return love_nothing(r);
}

LOVE_NATIVE(mesh_set_attribute) {
  MESH;
  size_t i = VERTEX;
  int a = ATTRIBUTE;
  if (n < 4) {
    zx_error("Expected attribute");
  }
  set_components(m, i, a, args + 3, n - 3);
  return love_nothing(r);
}

LOVE_NATIVE(mesh_set_vertices) {
  MESH;
  if (love_argument(args, n, 1).type != ZX_TABLE) {
    zx_error("Expected vertices");
  }
  size_t first = checked_index(love_optional(args, n, 2, 1, "setVertices"), m->count),
         count = zx_table_length(args[1]);
  if (count > m->count - first) {
    zx_error("Too many vertices");
  }
  for (size_t i = 0; i < count; i++) {
    ZxValue v = zx_table_get(args[1], zx_number(i + 1));
    if (v.type != ZX_TABLE) {
      zx_error("Expected vertex");
    }
    set_components(m, i + first, 0, &v, 1);
  }
  return love_nothing(r);
}

LOVE_NATIVE(mesh_enabled) {
  MESH;
  int a = option(r, args, n, 1, attributes, "isAttributeEnabled");
  return zx_boolean(!(m->disabled & (1 << a)));
}

LOVE_NATIVE(mesh_enable) {
  MESH;
  int bit = 1 << option(r, args, n, 1, attributes, "setAttributeEnabled");
  if (love_boolean(args, n, 2, 1)) {
    m->disabled &= ~bit;
  } else {
    m->disabled |= bit;
  }
  return love_nothing(r);
}

LOVE_NATIVE(mesh_format) {
  love_check(args, n, 0, &love_mesh_class, "getVertexFormat");
  ZxValue out = zx_table(r, 3, 0);
  ZxRoots roots = {r->roots, &out, 1};
  r->roots = &roots;
  for (int i = 0; i < 3; i++) {
    ZxValue t = zx_table(r, 3, 0);
    zx_table_set(r, out, zx_number(i + 1), t);
    zx_table_set(r, t, zx_number(1), love_text(r, attributes[i]));
    zx_table_set(r, t, zx_number(2), love_text(r, i == 2 ? "byte" : "float"));
    zx_table_set(r, t, zx_number(3), zx_number(i == 2 ? 4 : 2));
  }
  r->roots = roots.parent;
  return out;
}

LOVE_NATIVE(mesh_map) {
  MESH;
  if (!m->indices) {
    return zx_null();
  }
  ZxValue t = zx_table(r, m->mapped, 0);
  for (size_t i = 0; i < m->mapped; i++) {
    zx_table_set(r, t, zx_number(i + 1), zx_number(m->indices[i] + 1));
  }
  return t;
}

LOVE_NATIVE(mesh_set_map) {
  MESH;
  ZxValue v = love_argument(args, n, 1);
  int table = v.type == ZX_TABLE;
  size_t count = love_is_nil(v) ? 0 : table ? zx_table_length(v) : n - 1;
  for (size_t i = 0; i < count; i++) {
    ZxValue x = table ? zx_table_get(v, zx_number(i + 1)) : args[i + 1];
    checked_index(love_number(&x, 1, 0, "setVertexMap"), m->count);
  }
  size_t *indices = count ? calloc(count, sizeof(*indices)) : NULL;
  if (count && !indices) {
    zx_error("out of memory");
  }
  for (size_t i = 0; i < count; i++) {
    ZxValue x = table ? zx_table_get(v, zx_number(i + 1)) : args[i + 1];
    indices[i] = checked_index(love_number(&x, 1, 0, "setVertexMap"), m->count);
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
  ZxValue vertices = love_argument(args, n, 0);
  if (vertices.type != ZX_TABLE && vertices.type != ZX_NUMBER) {
    zx_error("bad argument #1 to 'newMesh' (table expected, got %s)",
             zx_type_name(vertices));
  }
  int mode = love_is_nil(love_argument(args, n, 1))
                 ? 0
                 : option(r, args, n, 1, topologies, "newMesh");
  size_t count = vertices.type == ZX_NUMBER
                     ? checked_index(vertices.number, INT32_MAX / 6) + 1
                     : zx_table_length(vertices);
  if (!count || count > INT32_MAX / 6) {
    zx_error("Invalid mesh size");
  }
  LoveMesh *mesh = calloc(1, sizeof *mesh);
  if (mesh) {
    mesh->xy = malloc(count * 2 * sizeof *mesh->xy);
    mesh->uv = malloc(count * 2 * sizeof *mesh->uv);
    mesh->colors = malloc(count * sizeof *mesh->colors);
  }
  if (!mesh || !mesh->xy || !mesh->uv || !mesh->colors) {
    zx_error("out of memory");
  }
  for (size_t i = 0; i < count; i++) {
    if (vertices.type == ZX_NUMBER) {
      set_components(mesh, i, 0, NULL, 0);
      continue;
    }
    ZxValue vertex = zx_table_get(vertices, zx_number((double)(i + 1)));
    if (vertex.type != ZX_TABLE) {
      zx_error("bad argument #1 to 'newMesh' (vertex %zu must be a table)", i + 1);
    }
    set_components(mesh, i, 0, &vertex, 1);
  }
  mesh->count = count;
  mesh->mode = mode;
  mesh->texture = zx_null();
  return love_object(r, &love_mesh_class, mesh, "Mesh", mesh_methods);
}

static ZxValue draw_mesh(ZxRuntime *r, const LoveMesh *mesh, const ZxValue *args,
                         size_t n) {
  LoveMatrix m = zm_concat(STATE.transform, love_local_matrix(args, n, 1));
  size_t count = zm_visible(mesh->range, mesh->indices ? mesh->mapped : mesh->count);
  if (!count || (mesh->disabled & 1)) {
    return love_nothing(r);
  }
  const LoveTexture *texture = love_drawable_texture(mesh->texture);
  if (texture && texture == canvas_texture) {
    zx_error("Cannot draw a Canvas into itself");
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

LoveMatrix love_local_matrix(const ZxValue *args, size_t n, size_t at) {
  if (love_argument(args, n, at).type == ZX_USERDATA) {
    return love_transform_matrix(args + at, n - at);
  }
  double sx = love_optional(args, n, at + 3, 1, "draw");
  return love_matrix_compose(love_optional(args, n, at, 0, "draw"),
                             love_optional(args, n, at + 1, 0, "draw"),
                             love_optional(args, n, at + 2, 0, "draw"), sx,
                             love_optional(args, n, at + 4, sx, "draw"),
                             love_optional(args, n, at + 5, 0, "draw"),
                             love_optional(args, n, at + 6, 0, "draw"),
                             love_optional(args, n, at + 7, 0, "draw"),
                             love_optional(args, n, at + 8, 0, "draw"));
}

typedef struct {
  ZxValue texture;
  Vertex *items;
  GLuint array, buffer;
  size_t allocated, dirty_first, dirty_end;
  size_t count, capacity;
  ZmRange range;
  LoveColor color;
  int usage;
} Sprites;

static void sprite_trace(void *p, void (*mark)(ZxValue)) {
  mark(((Sprites *)p)->texture);
}

static void sprite_free(void *p) {
  Sprites *s = p;
  if (started && s->array) {
    glDeleteVertexArrays(1, &s->array);
    glDeleteBuffers(1, &s->buffer);
  }
  free(s->items);
  free(p);
}

static const ZxClass sprite_class = {
    .name = "SpriteBatch", .finalize = sprite_free, .trace = sprite_trace};

static void sprite_reserve(Sprites *s, size_t count) {
  if (count > INT32_MAX / 6) {
    zx_error("Too many sprites");
  }
  Vertex *items = zm_reserve(s->items, &s->capacity, count, 6 * sizeof(*items));
  if (!items) {
    zx_error("out of memory");
  }
  s->items = items;
}

#define SPRITES Sprites *s = love_check(args, n, 0, &sprite_class, "SpriteBatch")

static ZxValue sprite_store(ZxRuntime *r, const ZxValue *args, size_t n, int update) {
  SPRITES;
  size_t i =
      update ? checked_index(love_number(args, n, 1, "set"), s->count) : s->count;
  size_t at = update ? 2 : 1;
  LoveQuad *q = zx_userdata_data(love_argument(args, n, at), &love_quad_class);
  const LoveTexture *t = love_drawable_texture(s->texture);
  ZmSprite item = {love_local_matrix(args, n, at + !!q), s->color,
                   q ? *q : (LoveQuad){0, 0, t->width, t->height, t->width, t->height}};
  if (!update) {
    sprite_reserve(s, i + 1);
    s->count++;
  }
  zm_sprite_vertices(&item, s->items + i * 6);
  if (!s->dirty_end || i < s->dirty_first) {
    s->dirty_first = i;
  }
  if (i >= s->dirty_end) {
    s->dirty_end = i + 1;
  }
  return update ? love_nothing(r) : zx_number(i + 1);
}

LOVE_NATIVE(sprite_add) {
  return sprite_store(r, args, n, 0);
}

LOVE_NATIVE(sprite_set) {
  return sprite_store(r, args, n, 1);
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
  s->range = draw_range(args, n);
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
                 : color_arguments(args + 1, n - 1, "setColor");
  return love_nothing(r);
}

LOVE_NATIVE(sprite_texture) {
  SPRITES;
  return s->texture;
}

LOVE_NATIVE(sprite_set_texture) {
  SPRITES;
  if (!love_drawable_texture(love_argument(args, n, 1))) {
    zx_error("Expected a texture");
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
  if (!love_drawable_texture(love_argument(args, n, 0))) {
    zx_error("Expected a texture");
  }
  size_t capacity =
      checked_index(love_optional(args, n, 1, 1000, "newSpriteBatch"), INT32_MAX) + 1;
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
  if (texture == canvas_texture) {
    zx_error("Cannot draw a Canvas into itself");
  }
  size_t count = zm_visible(s->range, s->count);
  if (!count) {
    return 1;
  }
  love_graphics_flush();
  sprite_upload(s);
  glActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_2D, texture->id);
  glBindVertexArray(s->array);
  float *p = target_projection;
  float matrix[16] = {
      p[0] * m.a, p[5] * m.b, 0,     0, p[0] * m.c,         p[5] * m.d,         0, 0,
      0,          0,          p[10], 0, p[0] * m.e + p[12], p[5] * m.f + p[13], 0, 1};
  glUniformMatrix4fv(projection_uniform, 1, GL_FALSE, matrix);
  int tint = color.r != 1 || color.g != 1 || color.b != 1 || color.a != 1;
  if (tint) {
    glUniform4f(tint_uniform, color.r, color.g, color.b, color.a);
  }
  glDrawArrays(GL_TRIANGLES, (GLint)(6 * s->range.first), (GLsizei)(6 * count));
  glUniformMatrix4fv(projection_uniform, 1, GL_FALSE, target_projection);
  if (tint) {
    glUniform4f(tint_uniform, 1, 1, 1, 1);
  }
  glBindVertexArray(vertex_array);
  return 1;
}

LOVE_NATIVE(draw) {
  (void)self;
  love_boot(r);
  ZxValue drawable = love_argument(args, n, 0);
  LoveMesh *mesh = zx_userdata_data(drawable, &love_mesh_class);
  if (mesh) {
    return draw_mesh(r, mesh, args, n);
  }
  const LoveTexture *texture = love_drawable_texture(drawable);
  LoveQuad *quad =
      texture ? zx_userdata_data(love_argument(args, n, 1), &love_quad_class) : NULL;
  size_t at = quad ? 2 : 1;
  LoveMatrix m = zm_concat(STATE.transform, love_local_matrix(args, n, at));
  if (texture) {
    love_draw_quad(texture, quad, m, STATE.color);
  } else if (!draw_sprites(drawable, m, STATE.color) &&
             !love_draw_text(drawable, m, STATE.color) &&
             !love_draw_particles(drawable, m, STATE.color)) {
    zx_error("bad argument #1 to 'draw' (Drawable expected, got %s)",
             zx_type_name(drawable));
  }
  return love_nothing(r);
}

void love_draw_quad(const LoveTexture *texture, const LoveQuad *quad, LoveMatrix m,
                    LoveColor color) {
  if (texture == canvas_texture) {
    zx_error("Cannot draw a Canvas into itself");
  }
  LoveQuad full = {
      0, 0, texture->width, texture->height, texture->width, texture->height};
  if (!quad) {
    quad = &full;
  }
  float w = (float)quad->width, h = (float)quad->height;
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
  love_graphics_quad(texture, position, uv, color);
}

/* Canvases render into a framebuffer-backed texture. */

static void canvas_finalize(void *data) {
  LoveCanvas *canvas = data;
  if (started) {
    glDeleteFramebuffers(1, &canvas->framebuffer);
    glDeleteRenderbuffers(1, &canvas->depth_stencil);
  }
  love_texture_destroy(&canvas->texture);
  free(canvas);
}

const ZxClass love_canvas_class = {.name = "Canvas", .finalize = canvas_finalize};

/* Both Image and Canvas are single-level 2D RGBA8 textures. Their Lua
   methods share the same validation and manipulate the same GL sampler. */
static LoveTexture *check_texture(const ZxValue *args, size_t n, int check_level) {
  LoveTexture *t = love_drawable_texture(love_argument(args, n, 0));
  if (!t) {
    zx_error("Texture expected");
  }
  if (check_level) {
    double level = love_optional(args, n, 1, 1, "Texture");
    if (!(level >= 1 && level <= t->levels && level == floor(level))) {
      zx_error("Invalid mipmap index");
    }
  }
  return t;
}

static int mip_dimension(int value, const ZxValue *args, size_t n) {
  int index = (int)love_optional(args, n, 1, 1, "Texture") - 1;
  return (value >> index) ? value >> index : 1;
}

LOVE_NATIVE(texture_width) {
  return zx_number(mip_dimension(check_texture(args, n, 1)->width, args, n));
}

LOVE_NATIVE(texture_height) {
  return zx_number(mip_dimension(check_texture(args, n, 1)->height, args, n));
}

LOVE_NATIVE(texture_dimensions) {
  LoveTexture *t = check_texture(args, n, 1);
  ZxValue result[] = {zx_number(mip_dimension(t->width, args, n)),
                      zx_number(mip_dimension(t->height, args, n))};
  return zx_lua_pack(r, result, 2);
}

LOVE_NATIVE(texture_format) {
  LoveTexture *t = check_texture(args, n, 0);
  return love_text(r, t->compressed_format ? t->compressed_format : "rgba8");
}

LOVE_NATIVE(texture_level_count) {
  return zx_number(check_texture(args, n, 0)->levels);
}

LOVE_NATIVE(texture_type) {
  check_texture(args, n, 0);
  return love_text(r, "2d");
}

LOVE_NATIVE(texture_readable) {
  check_texture(args, n, 0);
  return zx_boolean(1);
}

LOVE_NATIVE(texture_depth) {
  check_texture(args, n, 1);
  return zx_number(1);
}

LOVE_NATIVE(texture_unit) {
  check_texture(args, n, 0);
  return zx_number(1);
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
static const char *const wraps[] = {"clamp", "repeat", "mirroredrepeat", NULL};

void love_filter_arguments(ZxRuntime *r, const ZxValue *args, size_t n, int *min,
                           int *mag) {
  *min = texture_mode(r, args, n, 1, filters, "setFilter");
  *mag = love_is_nil(love_argument(args, n, 2))
             ? *min
             : texture_mode(r, args, n, 2, filters, "setFilter");
  if (love_optional(args, n, 3, 1, "setFilter") != 1) {
    zx_error("Anisotropic texture filtering is unsupported");
  }
}

LOVE_NATIVE(texture_set_filter) {
  LoveTexture *t = check_texture(args, n, 0);
  int min, mag;
  love_filter_arguments(r, args, n, &min, &mag);
  love_texture_filters(t, min, mag);
  return love_nothing(r);
}

LOVE_NATIVE(texture_get_filter) {
  LoveTexture *t = check_texture(args, n, 0);
  ZxValue result[] = {love_text(r, filters[t->min_nearest]),
                      love_text(r, filters[t->mag_nearest]), zx_number(1)};
  return zx_lua_pack(r, result, 3);
}

LOVE_NATIVE(texture_set_wrap) {
  static const GLint mode[] = {GL_CLAMP_TO_EDGE, GL_REPEAT, GL_MIRRORED_REPEAT};
  LoveTexture *t = check_texture(args, n, 0);
  int x = texture_mode(r, args, n, 1, wraps, "setWrap");
  int y = love_is_nil(love_argument(args, n, 2))
              ? x
              : texture_mode(r, args, n, 2, wraps, "setWrap");
  int z = love_is_nil(love_argument(args, n, 3))
              ? x
              : texture_mode(r, args, n, 3, wraps, "setWrap");
  love_graphics_flush();
  glBindTexture(GL_TEXTURE_2D, t->id);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, mode[x]);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, mode[y]);
  batch_texture = 0;
  t->wrap_s = x;
  t->wrap_t = y;
  t->wrap_r = z;
  return zx_boolean(1);
}

LOVE_NATIVE(texture_get_wrap) {
  LoveTexture *t = check_texture(args, n, 0);
  ZxValue result[] = {love_text(r, wraps[t->wrap_s]), love_text(r, wraps[t->wrap_t]),
                      love_text(r, wraps[t->wrap_r])};
  return zx_lua_pack(r, result, 3);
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
    {"Texture", "getLayerCount", texture_unit},
    {"Texture", "getDPIScale", texture_unit},
    {"Texture", "getMipmapCount", texture_level_count},
    {"Texture", "setFilter", texture_set_filter},
    {"Texture", "getFilter", texture_get_filter},
    {"Texture", "setWrap", texture_set_wrap},
    {"Texture", "getWrap", texture_get_wrap},
    {NULL, NULL, NULL}};

LOVE_NATIVE(canvas_new_image_data) {
  LoveCanvas *canvas = love_check(args, n, 0, &love_canvas_class, "newImageData");
  if (canvas_texture == &canvas->texture) {
    zx_error("Cannot read pixels from the active Canvas");
  }
  if (love_optional(args, n, 2, 1, "newImageData") != 1) {
    zx_error("Invalid mipmap index");
  }
  int x = 0, y = 0, width = canvas->texture.width, height = canvas->texture.height;
  if (!love_is_nil(love_argument(args, n, 3))) {
    x = love_image_integer(args, n, 3, "newImageData");
    y = love_image_integer(args, n, 4, "newImageData");
    width = love_image_integer(args, n, 5, "newImageData");
    height = love_image_integer(args, n, 6, "newImageData");
  }
  if (x < 0 || y < 0 || width <= 0 || height <= 0 ||
      x > canvas->texture.width - width || y > canvas->texture.height - height ||
      (size_t)width > SIZE_MAX / 4 / (size_t)height) {
    zx_error("Invalid Canvas rectangle");
  }
  unsigned char *pixels = malloc((size_t)width * (size_t)height * 4);
  if (!pixels) {
    zx_error("out of memory");
  }
  love_graphics_flush();
  glBindFramebuffer(GL_FRAMEBUFFER, canvas->framebuffer);
  /* Canvas projection maps the first logical row to GL row zero. */
  glReadPixels(x, y, width, height, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
  glBindFramebuffer(GL_FRAMEBUFFER, current_framebuffer);
  if (glGetError() != GL_NO_ERROR) {
    free(pixels);
    zx_error("Could not read Canvas pixels");
  }
  return love_image_data(r, width, height, pixels);
}

LOVE_NATIVE(canvas_get_msaa) {
  love_check(args, n, 0, &love_canvas_class, "getMSAA");
  return zx_number(0);
}

LOVE_NATIVE(canvas_get_mipmap_mode) {
  love_check(args, n, 0, &love_canvas_class, "getMipmapMode");
  return love_text(r, "none");
}

static void set_target(LoveCanvas *canvas) {
  love_graphics_flush();
  if (canvas) {
    glBindFramebuffer(GL_FRAMEBUFFER, canvas->framebuffer);
    if (needs_tests()) {
      attach_tests(canvas);
    }
    target_canvas = canvas;
    canvas_texture = &canvas->texture;
    current_framebuffer = canvas->framebuffer;
    projection((float)canvas->texture.width, (float)canvas->texture.height, 1, 0, 0,
               canvas->texture.width, canvas->texture.height);
  } else {
    target_canvas = NULL;
    canvas_texture = NULL;
    bind_window_framebuffer();
    window_projection();
  }
  apply_scissor();
}

LOVE_NATIVE(canvas_render_to) {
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
  set_target(zx_userdata_data(saved[0], &love_canvas_class));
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
    {"Canvas", "renderTo", canvas_render_to},
    {NULL, NULL, NULL}};

LOVE_NATIVE(new_canvas) {
  (void)self;
  love_boot(r);
  int width = love_is_nil(love_argument(args, n, 0))
                  ? window_width
                  : love_image_integer(args, n, 0, "newCanvas");
  int height = love_is_nil(love_argument(args, n, 1))
                   ? window_height
                   : love_image_integer(args, n, 1, "newCanvas");
  GLint limit = 0;
  glGetIntegerv(GL_MAX_TEXTURE_SIZE, &limit);
  if (width <= 0 || height <= 0 || width > limit || height > limit) {
    zx_error("Invalid canvas dimensions");
  }
  LoveCanvas *canvas = calloc(1, sizeof *canvas);
  if (!canvas) {
    zx_error("out of memory");
  }
  love_graphics_flush();
  canvas->texture = love_texture_create(width, height, NULL, default_nearest);
  glGenFramebuffers(1, &canvas->framebuffer);
  glBindFramebuffer(GL_FRAMEBUFFER, canvas->framebuffer);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                         canvas->texture.id, 0);
  if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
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
  (void)self;
  ZxValue value = love_argument(args, n, 0);
  if (value.type == ZX_TABLE) {
    value = zx_table_get(value, zx_number(1));
  }
  LoveCanvas *canvas = zx_userdata_data(value, &love_canvas_class);
  if (!love_is_nil(value) && !canvas) {
    zx_error("bad argument #1 to 'setCanvas' (Canvas expected)");
  }
  set_target(canvas);
  love_set_registry(r, "canvas", canvas ? value : zx_void());
  return love_nothing(r);
}

LOVE_NATIVE(get_canvas) {
  (void)self;
  (void)args;
  (void)n;
  return love_registry(r, "canvas");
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

  ZxValue table = zx_table(r, 0, 8);
  ZxRoots roots = {r->roots, &table, 1};
  r->roots = &roots;
  for (size_t i = 0; i < sizeof limits / sizeof limits[0]; i++) {
    GLint value = 0;
    glGetIntegerv(limits[i].key, &value);
    zx_table_set(r, table, love_text(r, limits[i].name), zx_number(value));
  }
  GLfloat points[2] = {0};
  glGetFloatv(GL_ALIASED_POINT_SIZE_RANGE, points);
  zx_table_set(r, table, love_text(r, "pointsize"), zx_number(points[1]));
  /* The sampler API currently accepts only isotropic filtering. */
  zx_table_set(r, table, love_text(r, "anisotropy"), zx_number(1));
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
    {"graphics", "newCanvas", new_canvas},
    {"graphics", "newMesh", new_mesh},
    {"graphics", "newSpriteBatch", new_batch},
    {"graphics", "setCanvas", set_canvas},
    {"graphics", "getCanvas", get_canvas},
    {NULL, NULL, NULL}};
