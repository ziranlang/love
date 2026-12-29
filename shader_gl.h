#ifndef LOVE_SHADER_GL_H
#define LOVE_SHADER_GL_H

#include <ctype.h>
#include <limits.h>

typedef struct {
  char *name;
  GLint location, count, unit;
  GLenum type;
  int texture_type;
  ZxValue *textures;
} LoveUniform;

typedef struct {
  GLuint id;
  GLint projection, modulation, screen, layer, main_texture, point_size;
  GLenum sampler;
  LoveUniform *uniforms;
  size_t count;
  char warnings[2048];
} LoveShader;

static LoveShader *active_shader;
static LoveShader array_shader;

static void shader_finalize(void *data) {
  LoveShader *shader = data;
  if (started) {
    glDeleteProgram(shader->id);
  }
  for (size_t i = 0; i < shader->count; i++) {
    free(shader->uniforms[i].name);
    free(shader->uniforms[i].textures);
  }
  free(shader->uniforms);
  free(shader);
}

static void shader_trace(void *data, void (*mark)(ZxValue)) {
  LoveShader *shader = data;
  for (size_t i = 0; i < shader->count; i++) {
    const LoveUniform *uniform = &shader->uniforms[i];
    if (uniform->textures) {
      for (GLint j = 0; j < uniform->count; j++) {
        mark(uniform->textures[j]);
      }
    }
  }
}

static const ZxClass shader_class = {
    .name = "Shader", .finalize = shader_finalize, .trace = shader_trace};

static const char shader_common[] =
    "#define extern uniform\n"
    "#define number float\n"
    "#define Image sampler2D\n"
    "#define DepthImage sampler2DShadow\n"
    "#define ArrayImage sampler2DArray\n"
    "#define CubeImage samplerCube\n"
    "#define VolumeImage sampler3D\n"
    "#define Texel texture\n"
    "uniform mat4 TransformProjectionMatrix;\n"
    "#define love_TransformProjectionMatrix TransformProjectionMatrix\n"
    "#define ProjectionMatrix TransformProjectionMatrix\n"
    "#define TransformMatrix mat4(1.0)\n";

static const char shader_vertex_header[] =
    "#define VERTEX 1\n#define attribute in\n#define varying out\n"
    "#define love_InstanceID gl_InstanceID\n"
    "#define love_VertexID gl_VertexID\n"
    "#define love_Position gl_Position\n"
    "layout(location=0) in vec4 VertexPosition;\n"
    "layout(location=1) in vec4 VertexTexCoord;\n"
    "layout(location=2) in vec4 VertexColor;\n"
    "uniform vec4 ConstantColor;\n"
    "uniform float love_PointSize;\n"
    "out vec4 VaryingTexCoord;\n"
    "out vec4 VaryingColor;\n";

static const char shader_pixel_header[] =
    "#define PIXEL 1\n#define varying in\n"
    "uniform sampler2D MainTex;\n"
    "uniform vec4 love_ScreenSize;\n"
    "in vec4 VaryingTexCoord;\n"
    "in vec4 VaryingColor;\n"
    "layout(location=0) out vec4 love_Canvases[LOVE_OUTPUTS];\n"
    "#define love_PixelColor love_Canvases[0]\n"
    "#define love_PixelCoord vec2(gl_FragCoord.x, gl_FragCoord.y * love_ScreenSize.z + "
    "love_ScreenSize.w)\n";

static const char shader_default_vertex[] =
    "vec4 position(mat4 transform_projection, vec4 vertex_position) {\n"
    "  return transform_projection * vertex_position;\n"
    "}\n";

static const char shader_default_pixel[] =
    "vec4 effect(vec4 color, Image tex, vec2 uv, vec2 screen) {\n"
    "  return Texel(tex, uv) * color;\n"
    "}\n";

static int shader_function(const char *source, const char *return_type,
                           const char *name) {
  size_t length = strlen(name), type_length = strlen(return_type);
  const char *cursor = source;
  while ((cursor = strstr(cursor, return_type))) {
    int boundary =
        cursor == source || (!isalnum((unsigned char)cursor[-1]) && cursor[-1] != '_');
    cursor += type_length;
    if (!boundary || !isspace((unsigned char)*cursor)) {
      continue;
    }
    while (isspace((unsigned char)*cursor)) {
      cursor++;
    }
    if (strncmp(cursor, name, length)) {
      continue;
    }
    const char *end = cursor + length;
    while (isspace((unsigned char)*end)) {
      end++;
    }
    if (*end == '(') {
      return 1;
    }
  }
  return 0;
}

static GLuint shader_stage(GLenum type, const char *source, int void_effect, char *log,
                           size_t size) {
  int vertex = type == GL_VERTEX_SHADER;
  const char *entry =
      vertex        ? "\nvoid main() { VaryingTexCoord = VertexTexCoord; "
                      "VaryingColor = VertexColor * ConstantColor; "
                      "gl_Position = position(TransformProjectionMatrix, VertexPosition); "
                      "gl_PointSize = love_PointSize; }\n"
      : void_effect ? "\nvoid main() { effect(); }\n"
                    : "\nvoid main() { love_PixelColor = effect(VaryingColor, MainTex, "
                      "VaryingTexCoord.xy, love_PixelCoord); }\n";
  GLint outputs = 1;
  if (void_effect && strstr(source, "love_Canvases")) {
    glGetIntegerv(GL_MAX_DRAW_BUFFERS, &outputs);
    outputs = outputs > LOVE_TARGETS ? LOVE_TARGETS : outputs;
  }
  char output_define[48];
  snprintf(output_define, sizeof output_define, "#define LOVE_OUTPUTS %d\n", outputs);
  const char *parts[] = {LOVE_GLSL_VERSION,
#ifdef _WIN32
                         "",
#else
                         "precision highp float; precision highp int;\n"
                         "precision highp sampler2DArray; precision highp sampler3D;\n"
                         "precision highp sampler2D; precision highp samplerCube;\n"
                         "precision highp sampler2DShadow;\n",
#endif
                         output_define,
                         shader_common,
                         vertex ? shader_vertex_header : shader_pixel_header,
                         "#line 1\n",
                         source,
                         entry};
  GLuint stage = glCreateShader(type);
  glShaderSource(stage, sizeof parts / sizeof *parts, parts, NULL);
  glCompileShader(stage);
  GLint ok = 0;
  glGetShaderiv(stage, GL_COMPILE_STATUS, &ok);
  glGetShaderInfoLog(stage, (GLsizei)size, NULL, log);
  if (!ok) {
    glDeleteShader(stage);
    return 0;
  }
  return stage;
}

static GLuint shader_link(const char *first, const char *second, char log[2048]) {
  const char *vertex = NULL, *pixel = NULL;
  int void_effect = 0;
  const char *sources[] = {first, second};
  for (int i = 0; i < 2 && sources[i]; i++) {
    const char *source = sources[i];
    if (!vertex && shader_function(source, "vec4", "position")) {
      vertex = source;
    }
    if (!pixel && (shader_function(source, "vec4", "effect") ||
                   (void_effect = shader_function(source, "void", "effect")))) {
      pixel = source;
    }
  }
  if (!vertex && !pixel) {
    snprintf(log, 2048, "Shader source has no position or effect function");
    return 0;
  }
  GLuint vs = shader_stage(GL_VERTEX_SHADER, vertex ? vertex : shader_default_vertex, 0,
                           log, 1024);
  if (!vs) {
    return 0;
  }
  GLuint fs = shader_stage(GL_FRAGMENT_SHADER, pixel ? pixel : shader_default_pixel,
                           void_effect, log + strlen(log), 1024);
  if (!fs) {
    glDeleteShader(vs);
    return 0;
  }
  GLuint id = glCreateProgram();
  glAttachShader(id, vs);
  glAttachShader(id, fs);
  glDeleteShader(vs);
  glDeleteShader(fs);
  glLinkProgram(id);
  GLint ok = 0;
  glGetProgramiv(id, GL_LINK_STATUS, &ok);
  if (!ok) {
    glGetProgramInfoLog(id, 2048, NULL, log);
    glDeleteProgram(id);
    return 0;
  }
  return id;
}

static int shader_texture_type(GLenum type) {
  switch (type) {
  case GL_SAMPLER_2D:
  case GL_SAMPLER_2D_SHADOW:
    return LOVE_TEXTURE_2D;
  case GL_SAMPLER_2D_ARRAY:
    return LOVE_TEXTURE_ARRAY;
  case GL_SAMPLER_CUBE:
    return LOVE_TEXTURE_CUBE;
  case GL_SAMPLER_3D:
    return LOVE_TEXTURE_VOLUME;
  default:
    return -1;
  }
}

static void shader_reflect(LoveShader *shader) {
  GLint count = 0, length = 0, max_units = 0;
  glGetProgramiv(shader->id, GL_ACTIVE_UNIFORMS, &count);
  glGetProgramiv(shader->id, GL_ACTIVE_UNIFORM_MAX_LENGTH, &length);
  glGetIntegerv(GL_MAX_COMBINED_TEXTURE_IMAGE_UNITS, &max_units);
  shader->projection = glGetUniformLocation(shader->id, "TransformProjectionMatrix");
  shader->modulation = glGetUniformLocation(shader->id, "ConstantColor");
  shader->screen = glGetUniformLocation(shader->id, "love_ScreenSize");
  shader->layer = glGetUniformLocation(shader->id, "love_Layer");
  shader->main_texture = glGetUniformLocation(shader->id, "MainTex");
  shader->point_size = glGetUniformLocation(shader->id, "love_PointSize");
  if (!count) {
    return;
  }
  shader->uniforms = calloc((size_t)count, sizeof *shader->uniforms);
  char *name = malloc((size_t)length);
  if (!name || !shader->uniforms) {
    free(name);
    zx_error("out of memory");
  }
  int unit = 1;
  for (GLint i = 0; i < count; i++) {
    GLsizei written = 0;
    LoveUniform *uniform = &shader->uniforms[shader->count++];
    glGetActiveUniform(shader->id, (GLuint)i, length, &written, &uniform->count,
                       &uniform->type, name);
    if (written > 3 && !strcmp(name + written - 3, "[0]")) {
      name[written -= 3] = 0;
    }
    uniform->name = malloc((size_t)written + 1);
    if (!uniform->name) {
      free(name);
      zx_error("out of memory");
    }
    memcpy(uniform->name, name, (size_t)written + 1);
    uniform->location = glGetUniformLocation(shader->id, name);
    uniform->texture_type = shader_texture_type(uniform->type);
    if (!strcmp(name, "MainTex")) {
      shader->sampler = uniform->type;
    } else if (uniform->texture_type >= 0 && uniform->count <= max_units - unit) {
      uniform->unit = unit;
      uniform->textures = calloc((size_t)uniform->count, sizeof *uniform->textures);
      if (!uniform->textures) {
        free(name);
        zx_error("out of memory");
      }
      unit += uniform->count;
    }
  }
  free(name);
}

static LoveUniform *shader_uniform(ZxRuntime *r, LoveShader *shader,
                                   const ZxValue *args, size_t n, const char *method) {
  char *name = love_string(r, args, n, 1, NULL, method);
  LoveUniform *uniform = NULL;
  for (size_t i = 0; i < shader->count; i++) {
    if (!strcmp(name, shader->uniforms[i].name)) {
      uniform = &shader->uniforms[i];
      break;
    }
  }
  free(name);
  return uniform;
}

LOVE_NATIVE(shader_has_uniform) {
  LoveShader *shader = love_check(args, n, 0, &shader_class, "hasUniform");
  return zx_boolean(shader_uniform(r, shader, args, n, "hasUniform") != NULL);
}

LOVE_NATIVE(shader_warnings) {
  LoveShader *shader = love_check(args, n, 0, &shader_class, "getWarnings");
  return love_text(r, shader->warnings);
}

static int shader_layout(GLenum type, int *columns, int *rows, int *integer) {
  *columns = *rows = 1;
  *integer = 0;
  switch (type) {
  case GL_FLOAT:
    break;
  case GL_FLOAT_VEC2:
    *rows = 2;
    break;
  case GL_FLOAT_VEC3:
    *rows = 3;
    break;
  case GL_FLOAT_VEC4:
    *rows = 4;
    break;
  case GL_BOOL:
  case GL_INT:
    *integer = 1;
    break;
  case GL_BOOL_VEC2:
  case GL_INT_VEC2:
    *integer = 1;
    *rows = 2;
    break;
  case GL_BOOL_VEC3:
  case GL_INT_VEC3:
    *integer = 1;
    *rows = 3;
    break;
  case GL_BOOL_VEC4:
  case GL_INT_VEC4:
    *integer = 1;
    *rows = 4;
    break;
  case GL_FLOAT_MAT2:
    *columns = *rows = 2;
    break;
  case GL_FLOAT_MAT3:
    *columns = *rows = 3;
    break;
  case GL_FLOAT_MAT4:
    *columns = *rows = 4;
    break;
  case GL_FLOAT_MAT2x3:
    *columns = 2;
    *rows = 3;
    break;
  case GL_FLOAT_MAT3x2:
    *columns = 3;
    *rows = 2;
    break;
  case GL_FLOAT_MAT2x4:
    *columns = 2;
    *rows = 4;
    break;
  case GL_FLOAT_MAT4x2:
    *columns = 4;
    *rows = 2;
    break;
  case GL_FLOAT_MAT3x4:
    *columns = 3;
    *rows = 4;
    break;
  case GL_FLOAT_MAT4x3:
    *columns = 4;
    *rows = 3;
    break;
  default:
    return 0;
  }
  return 1;
}

static void upload_uniform(GLint location, GLenum type, GLsizei count, int columns,
                           int rows, int integer, const GLfloat *floats,
                           const GLint *ints) {
  if (integer) {
    switch (rows) {
    case 1:
      glUniform1iv(location, count, ints);
      break;
    case 2:
      glUniform2iv(location, count, ints);
      break;
    case 3:
      glUniform3iv(location, count, ints);
      break;
    case 4:
      glUniform4iv(location, count, ints);
      break;
    }
  } else if (columns == 1) {
    switch (rows) {
    case 1:
      glUniform1fv(location, count, floats);
      break;
    case 2:
      glUniform2fv(location, count, floats);
      break;
    case 3:
      glUniform3fv(location, count, floats);
      break;
    case 4:
      glUniform4fv(location, count, floats);
      break;
    }
  } else {
    switch (type) {
    case GL_FLOAT_MAT2:
      glUniformMatrix2fv(location, count, GL_FALSE, floats);
      break;
    case GL_FLOAT_MAT3:
      glUniformMatrix3fv(location, count, GL_FALSE, floats);
      break;
    case GL_FLOAT_MAT4:
      glUniformMatrix4fv(location, count, GL_FALSE, floats);
      break;
    case GL_FLOAT_MAT2x3:
      glUniformMatrix2x3fv(location, count, GL_FALSE, floats);
      break;
    case GL_FLOAT_MAT3x2:
      glUniformMatrix3x2fv(location, count, GL_FALSE, floats);
      break;
    case GL_FLOAT_MAT2x4:
      glUniformMatrix2x4fv(location, count, GL_FALSE, floats);
      break;
    case GL_FLOAT_MAT4x2:
      glUniformMatrix4x2fv(location, count, GL_FALSE, floats);
      break;
    case GL_FLOAT_MAT3x4:
      glUniformMatrix3x4fv(location, count, GL_FALSE, floats);
      break;
    case GL_FLOAT_MAT4x3:
      glUniformMatrix4x3fv(location, count, GL_FALSE, floats);
      break;
    }
  }
}

static ZxValue shader_send_values(ZxRuntime *r, const ZxValue *args, size_t n,
                                  int color) {
  const char *method = color ? "sendColor" : "send";
  LoveShader *shader = love_check(args, n, 0, &shader_class, method);
  LoveUniform *uniform = shader_uniform(r, shader, args, n, method);
  if (!uniform || uniform->location < 0 || n < 3) {
    zx_error("Unknown shader uniform or missing uniform value");
  }
  if (uniform->texture_type >= 0) {
    if (color || !uniform->textures || n - 2 > (size_t)uniform->count) {
      zx_error("Invalid shader sampler argument");
    }
    for (size_t i = 2; i < n; i++) {
      const LoveTexture *texture = love_drawable_texture(args[i]);
      if (!texture || texture->unreadable || texture->type != uniform->texture_type) {
        zx_error("Texture does not match the shader sampler type");
      }
    }
    love_graphics_flush();
    glUseProgram(shader->id);
    for (size_t i = 2; i < n; i++) {
      uniform->textures[i - 2] = args[i];
    }
    GLint *units = malloc((size_t)uniform->count * sizeof *units);
    if (!units) {
      glUseProgram(program);
      zx_error("out of memory");
    }
    for (GLint i = 0; i < uniform->count; i++) {
      units[i] = uniform->unit + i;
    }
    glUniform1iv(uniform->location, uniform->count, units);
    free(units);
    glUseProgram(program);
    return love_nothing(r);
  }
  int columns, rows, integer;
  if (!shader_layout(uniform->type, &columns, &rows, &integer) ||
      (color && (integer || columns != 1 || rows < 3))) {
    zx_error("Unsupported shader uniform type");
  }
  size_t start = 2;
  int row_major = 1;
  if (columns > 1 && args[start].type == ZX_STRING) {
    char *layout = love_string(r, args, n, start++, NULL, method);
    row_major = !strcmp(layout, "row");
    int valid = row_major || !strcmp(layout, "column");
    free(layout);
    if (!valid) {
      zx_error("Invalid matrix layout");
    }
  }
  size_t count = n - start;
  if (!count || count > (size_t)uniform->count || count > INT_MAX / 16) {
    zx_error("Invalid shader uniform value count");
  }
  size_t total = count * (size_t)columns * rows;
  GLfloat *floats = integer ? NULL : malloc(total * sizeof *floats);
  GLint *ints = integer ? malloc(total * sizeof *ints) : NULL;
  if (!floats && !ints) {
    zx_error("out of memory");
  }
  for (size_t i = 0; i < count; i++) {
    ZxValue value = args[start + i];
    for (int column = 0; column < columns; column++) {
      for (int row = 0; row < rows; row++) {
        int index = row_major ? row * columns + column : column * rows + row;
        ZxValue item = value;
        if (columns > 1 || rows > 1) {
          item = zlua_table_get(value, zx_number(index + 1));
          if (columns > 1 && zlua_is_table(zlua_table_get(value, zx_number(1)))) {
            ZxValue group =
                zlua_table_get(value, zx_number((row_major ? row : column) + 1));
            item = zlua_table_get(group, zx_number((row_major ? column : row) + 1));
          }
        }
        double number;
        if (integer && item.type == ZX_BOOLEAN) {
          number = zlua_truth(item);
        } else if (!zlua_tonumber(r, item, &number) &&
                   !(color && row == 3 && love_is_nil(item))) {
          free(floats);
          free(ints);
          zx_error("Invalid shader uniform component");
        } else if (color && row == 3 && love_is_nil(item)) {
          number = 1;
        }
        size_t output = i * (size_t)columns * rows + column * rows + row;
        if (integer) {
          if (!(number >= INT_MIN && number <= INT_MAX)) {
            free(ints);
            zx_error("Shader uniform integer is out of range");
          }
          ints[output] = (GLint)number;
        } else {
          floats[output] = (GLfloat)(color ? fmin(1, fmax(0, number)) : number);
        }
      }
    }
  }
  love_graphics_flush();
  glUseProgram(shader->id);
  upload_uniform(uniform->location, uniform->type, (GLsizei)count, columns, rows,
                 integer, floats, ints);
  glUseProgram(program);
  free(floats);
  free(ints);
  return love_nothing(r);
}

LOVE_NATIVE(shader_send) {
  return shader_send_values(r, args, n, 0);
}

LOVE_NATIVE(shader_send_color) {
  return shader_send_values(r, args, n, 1);
}

static const LoveFunction shader_methods[] = {
    {"Shader", "hasUniform", shader_has_uniform},
    {"Shader", "getWarnings", shader_warnings},
    {"Shader", "send", shader_send},
    {"Shader", "sendColor", shader_send_color},
    {NULL, NULL, NULL}};

static char *shader_source(ZxRuntime *r, const ZxValue *args, size_t n, size_t index) {
  char *source = love_string(r, args, n, index, NULL, "shader source");
  if (!strchr(source, '\n') && !strchr(source, '(') && !strchr(source, '{')) {
    size_t length = 0;
    unsigned char *bytes = love_read_for(r, source, &length);
    if (bytes) {
      char *text = malloc(length + 1);
      if (!text) {
        free(bytes);
        free(source);
        zx_error("out of memory");
      }
      memcpy(text, bytes, length);
      text[length] = 0;
      free(bytes);
      free(source);
      source = text;
    }
  }
  return source;
}

static GLuint shader_from_args(ZxRuntime *r, const ZxValue *args, size_t n, size_t at,
                               char log[2048]) {
  char *first = shader_source(r, args, n, at);
  char *second = love_is_nil(love_argument(args, n, at + 1))
                     ? NULL
                     : shader_source(r, args, n, at + 1);
  GLuint id = shader_link(first, second, log);
  free(first);
  free(second);
  return id;
}

LOVE_NATIVE(new_shader) {
  love_boot(r);
  char log[2048] = {0};
  GLuint id = shader_from_args(r, args, n, 0, log);
  if (!id) {
    zx_error("Shader compilation failed: %s", log);
  }
  LoveShader *shader = calloc(1, sizeof *shader);
  if (!shader) {
    glDeleteProgram(id);
    zx_error("out of memory");
  }
  shader->id = id;
  memcpy(shader->warnings, log, sizeof log);
  ZxValue object = love_object(r, &shader_class, shader, "Shader", shader_methods);
  ZxRoots roots = {r->roots, &object, 1};
  r->roots = &roots;
  shader_reflect(shader);
  r->roots = roots.parent;
  return object;
}

LOVE_NATIVE(validate_shader) {
  love_boot(r);
  char log[2048] = {0};
  GLuint id = shader_from_args(r, args, n, 1, log);
  if (id) {
    glDeleteProgram(id);
    return zx_boolean(1);
  }
  ZxValue result[] = {zx_boolean(0), love_text(r, log)};
  return love_values(r, result, 2);
}

LOVE_NATIVE(set_shader) {
  love_boot(r);
  ZxValue value = love_argument(args, n, 0);
  LoveShader *shader =
      love_is_nil(value) ? NULL : love_check(args, n, 0, &shader_class, "setShader");
  if (shader != active_shader) {
    love_graphics_flush();
    shader_switches++;
    active_shader = shader;
  }
  love_set_registry(r, "graphics.shader", value);
  return love_nothing(r);
}

LOVE_NATIVE(get_shader) {
  return love_registry(r, "graphics.shader");
}

/* A 2D-only game never needs an array sampler program. */
static void prepare_array_shader(void) {
  static const char array_effect[] =
      "uniform ArrayImage LayeredTex; uniform float love_Layer;\n"
      "void effect() { love_PixelColor = Texel(LayeredTex, "
      "vec3(VaryingTexCoord.xy, love_Layer)) * VaryingColor; }\n";
  array_shader.id = shader_link(array_effect, NULL, array_shader.warnings);
  if (!array_shader.id) {
    zx_error("love: array shader failed: %s", array_shader.warnings);
  }
  array_shader.projection =
      glGetUniformLocation(array_shader.id, "TransformProjectionMatrix");
  array_shader.modulation = glGetUniformLocation(array_shader.id, "ConstantColor");
  array_shader.layer = glGetUniformLocation(array_shader.id, "love_Layer");
  array_shader.screen = -1;
  array_shader.point_size = -1;
  array_shader.main_texture = glGetUniformLocation(array_shader.id, "LayeredTex");
}

static void use_draw_shader(int type, float layer, const float matrix[16],
                            LoveColor tint) {
  LoveShader *shader = active_shader;
  if (!shader && type == LOVE_TEXTURE_ARRAY) {
    if (!array_shader.id) {
      prepare_array_shader();
    }
    shader = &array_shader;
  }
  if (!shader) {
    glUseProgram(program);
    glUniformMatrix4fv(projection_uniform, 1, GL_FALSE, matrix);
    glUniform4f(tint_uniform, tint.r, tint.g, tint.b, tint.a);
    glUniform1fv(point_uniform, 1, &STATE.point_size);
    return;
  }
  if (shader->sampler && shader_texture_type(shader->sampler) != type) {
    zx_error("Drawable texture does not match the shader's main sampler");
  }
  glUseProgram(shader->id);
  glUniformMatrix4fv(shader->projection, 1, GL_FALSE, matrix);
  glUniform4f(shader->modulation, tint.r, tint.g, tint.b, tint.a);
  glUniform4f(shader->screen, (float)view_width, (float)view_height,
              view_flipped ? 1 : -1, view_flipped ? 0 : (float)(view_y + view_height));
  glUniform1fv(shader->layer, 1, &layer);
  glUniform1fv(shader->point_size, 1, &STATE.point_size);
  glUniform1i(shader->main_texture, 0);
  for (size_t i = 0; i < shader->count; i++) {
    const LoveUniform *uniform = &shader->uniforms[i];
    if (!uniform->textures) {
      continue;
    }
    for (GLint j = 0; j < uniform->count; j++) {
      const LoveTexture *texture = love_drawable_texture(uniform->textures[j]);
      if (texture && texture_is_target(texture)) {
        glActiveTexture(GL_TEXTURE0);
        glUseProgram(program);
        zx_error("Cannot sample an active Canvas");
      }
      glActiveTexture(GL_TEXTURE0 + uniform->unit + j);
      glBindTexture(texture_targets[uniform->texture_type], texture ? texture->id : 0);
    }
  }
  glActiveTexture(GL_TEXTURE0);
}

#endif
