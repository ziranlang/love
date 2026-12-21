#include "love.h"
#include "zx/series.h"
#include "ziran_math.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
  double matrix[16];
} LoveTransform;

typedef struct {
  ZxMathPoint *points;
  size_t count;
} LoveBezier;

static void transform_finalize(void *data) {
  free(data);
}

static void bezier_finalize(void *data) {
  LoveBezier *curve = data;
  free(curve->points);
  free(curve);
}

static const ZxClass transform_class = {.name = "Transform",
                                        .finalize = transform_finalize};
static const ZxClass bezier_class = {.name = "BezierCurve",
                                     .finalize = bezier_finalize};
static const LoveFunction transform_methods[], bezier_methods[];

static ZxValue transform_value(ZxRuntime *r, const double matrix[16]) {
  LoveTransform *transform = malloc(sizeof *transform);
  if (!transform) {
    zx_error("out of memory");
  }
  memcpy(transform->matrix, matrix, sizeof transform->matrix);
  return love_object(r, &transform_class, transform, "love.transform.methods",
                     transform_methods);
}

static void transformation_args(ZxRuntime *r, double matrix[16], const ZxValue *args,
                                size_t n, size_t offset, const char *function) {
  double x = love_optional(r, args, n, offset, 0, function);
  double y = love_optional(r, args, n, offset + 1, 0, function);
  double angle = love_optional(r, args, n, offset + 2, 0, function);
  double sx = love_optional(r, args, n, offset + 3, 1, function);
  double sy = love_optional(r, args, n, offset + 4, sx, function);
  double ox = love_optional(r, args, n, offset + 5, 0, function);
  double oy = love_optional(r, args, n, offset + 6, 0, function);
  double kx = love_optional(r, args, n, offset + 7, 0, function);
  double ky = love_optional(r, args, n, offset + 8, 0, function);
  zx_math_matrix_transform(matrix, x, y, angle, sx, sy, ox, oy, kx, ky);
}

LOVE_NATIVE(new_transform) {
  double matrix[16];
  if (love_is_nil(love_argument(args, n, 0))) {
    zx_math_matrix_identity(matrix);
  } else {
    love_number(r, args, n, 0, "newTransform");
    love_number(r, args, n, 1, "newTransform");
    transformation_args(r, matrix, args, n, 0, "newTransform");
  }
  return transform_value(r, matrix);
}

LoveMatrix love_transform_matrix(const ZxValue *args, size_t n) {
  LoveTransform *transform =
      love_check(args, n, 0, &transform_class, "graphics transform");
  const double *m = transform->matrix;
  if (m[12] != 0 || m[13] != 0 || m[15] != 1) {
    zx_error("Perspective transforms are unsupported");
  }
  return (LoveMatrix){m[0], m[4], m[1], m[5], m[3], m[7]};
}

LOVE_NATIVE(transform_clone) {
  LoveTransform *transform = love_check(args, n, 0, &transform_class, "clone");
  return transform_value(r, transform->matrix);
}

LOVE_NATIVE(transform_inverse) {
  LoveTransform *transform = love_check(args, n, 0, &transform_class, "inverse");
  double inverse[16];
  if (!zx_math_matrix_inverse(inverse, transform->matrix)) {
    zx_error("cannot invert a singular transform");
  }
  return transform_value(r, inverse);
}

LOVE_NATIVE(transform_apply) {
  LoveTransform *transform = love_check(args, n, 0, &transform_class, "apply");
  LoveTransform *other = love_check(args, n, 1, &transform_class, "apply");
  zx_math_matrix_multiply(transform->matrix, transform->matrix, other->matrix);
  return args[0];
}

LOVE_NATIVE(transform_is_affine) {
  LoveTransform *transform =
      love_check(args, n, 0, &transform_class, "isAffine2DTransform");
  const double *m = transform->matrix;
  return zx_boolean(m[2] == 0 && m[6] == 0 && m[8] == 0 && m[9] == 0 && m[10] == 1 &&
                    m[11] == 0 && m[12] == 0 && m[13] == 0 && m[14] == 0 && m[15] == 1);
}

LOVE_NATIVE(transform_reset) {
  LoveTransform *transform = love_check(args, n, 0, &transform_class, "reset");
  zx_math_matrix_identity(transform->matrix);
  return args[0];
}

LOVE_NATIVE(transform_set_transformation) {
  LoveTransform *transform =
      love_check(args, n, 0, &transform_class, "setTransformation");
  double matrix[16];
  transformation_args(r, matrix, args, n, 1, "setTransformation");
  memcpy(transform->matrix, matrix, sizeof matrix);
  return args[0];
}

LOVE_NATIVE(transform_translate) {
  LoveTransform *transform = love_check(args, n, 0, &transform_class, "translate");
  double matrix[16];
  zx_math_matrix_identity(matrix);
  matrix[3] = love_number(r, args, n, 1, "translate");
  matrix[7] = love_number(r, args, n, 2, "translate");
  zx_math_matrix_multiply(transform->matrix, transform->matrix, matrix);
  return args[0];
}

LOVE_NATIVE(transform_rotate) {
  LoveTransform *transform = love_check(args, n, 0, &transform_class, "rotate");
  double matrix[16];
  zx_math_matrix_transform(matrix, 0, 0, love_number(r, args, n, 1, "rotate"), 1, 1, 0,
                           0, 0, 0);
  zx_math_matrix_multiply(transform->matrix, transform->matrix, matrix);
  return args[0];
}

LOVE_NATIVE(transform_scale) {
  LoveTransform *transform = love_check(args, n, 0, &transform_class, "scale");
  double matrix[16];
  zx_math_matrix_identity(matrix);
  matrix[0] = love_number(r, args, n, 1, "scale");
  matrix[5] = love_optional(r, args, n, 2, matrix[0], "scale");
  zx_math_matrix_multiply(transform->matrix, transform->matrix, matrix);
  return args[0];
}

LOVE_NATIVE(transform_shear) {
  LoveTransform *transform = love_check(args, n, 0, &transform_class, "shear");
  double matrix[16];
  zx_math_matrix_identity(matrix);
  matrix[1] = love_number(r, args, n, 1, "shear");
  matrix[4] = love_number(r, args, n, 2, "shear");
  zx_math_matrix_multiply(transform->matrix, transform->matrix, matrix);
  return args[0];
}

LOVE_NATIVE(transform_get_matrix) {
  LoveTransform *transform = love_check(args, n, 0, &transform_class, "getMatrix");
  ZxValue values[16];
  for (size_t i = 0; i < 16; i++) {
    values[i] = zx_number(transform->matrix[i]);
  }
  return love_values(r, values, 16);
}

LOVE_NATIVE(transform_set_matrix) {
  LoveTransform *transform = love_check(args, n, 0, &transform_class, "setMatrix");
  size_t offset = 1;
  int column = 0;
  if (love_argument(args, n, offset).type == ZX_STRING) {
    size_t length;
    char *layout = love_string(r, args, n, offset++, &length, "setMatrix");
    column = !strcmp(layout, "column");
    int valid = column || !strcmp(layout, "row");
    free(layout);
    if (!valid) {
      zx_error("invalid matrix layout");
    }
  }
  ZxValue table = love_argument(args, n, offset);
  int nested =
      zlua_is_table(table) && zlua_is_table(zlua_table_get(table, zx_number(1)));
  double matrix[16];
  for (size_t i = 0; i < 16; i++) {
    ZxValue value;
    if (zlua_is_table(table)) {
      value =
          nested ? zlua_table_get(zlua_table_get(table, zx_number((double)(i / 4) + 1)),
                                  zx_number((double)(i % 4) + 1))
                 : zlua_table_get(table, zx_number((double)i + 1));
    } else {
      value = love_argument(args, n, offset + i);
    }
    double number;
    if (!zlua_tonumber(r, value, &number)) {
      zx_error("setMatrix requires sixteen numbers");
    }
    matrix[column ? (i % 4) * 4 + i / 4 : i] = number;
  }
  memcpy(transform->matrix, matrix, sizeof matrix);
  return args[0];
}

static ZxValue transform_point_value(ZxRuntime *r, const ZxValue *args, size_t n,
                                     int inverse) {
  const char *function = inverse ? "inverseTransformPoint" : "transformPoint";
  LoveTransform *transform = love_check(args, n, 0, &transform_class, function);
  double x = love_number(r, args, n, 1, function);
  double y = love_number(r, args, n, 2, function);
  double matrix[16], out_x, out_y;
  const double *m = transform->matrix;
  if (inverse) {
    if (!zx_math_matrix_inverse(matrix, m)) {
      zx_error("cannot invert a singular transform");
    }
    m = matrix;
  }
  zx_math_matrix_point(m, x, y, &out_x, &out_y);
  ZxValue values[] = {zx_number(out_x), zx_number(out_y)};
  return love_values(r, values, 2);
}

LOVE_NATIVE(transform_point) {
  return transform_point_value(r, args, n, 0);
}

LOVE_NATIVE(transform_inverse_point) {
  return transform_point_value(r, args, n, 1);
}

static ZxValue bezier_value(ZxRuntime *r, ZxMathPoint *points, size_t count) {
  LoveBezier *curve = malloc(sizeof *curve);
  if (!curve) {
    free(points);
    zx_error("out of memory");
  }
  curve->points = points;
  curve->count = count;
  return love_object(r, &bezier_class, curve, "love.bezier.methods", bezier_methods);
}

static ZxMathPoint *bezier_allocate(size_t count) {
  if (count > SIZE_MAX / sizeof(ZxMathPoint)) {
    zx_error("too many control points");
  }
  ZxMathPoint *points = count ? malloc(count * sizeof *points) : NULL;
  if (count && !points) {
    zx_error("out of memory");
  }
  return points;
}

static double bezier_coordinate(ZxRuntime *r, const ZxValue *args, size_t n,
                                ZxValue table, size_t index) {
  if (!zlua_is_table(table)) {
    return love_number(r, args, n, index, "newBezierCurve");
  }
  double value;
  if (!zlua_tonumber(r, zlua_table_get(table, zx_number((double)index + 1)), &value)) {
    zx_error("newBezierCurve requires numeric coordinates");
  }
  return value;
}

LOVE_NATIVE(new_bezier) {
  ZxValue table = love_argument(args, n, 0);
  size_t coordinates = zlua_is_table(table) ? zlua_table_length(table) : n;
  if (coordinates % 2) {
    zx_error("newBezierCurve requires coordinate pairs");
  }
  for (size_t i = 0; i < coordinates; i++) {
    bezier_coordinate(r, args, n, table, i);
  }
  size_t count = coordinates / 2;
  ZxMathPoint *points = bezier_allocate(count);
  for (size_t i = 0; i < count; i++) {
    points[i].x = bezier_coordinate(r, args, n, table, i * 2);
    points[i].y = bezier_coordinate(r, args, n, table, i * 2 + 1);
  }
  return bezier_value(r, points, count);
}

static size_t bezier_index(LoveBezier *curve, double index, int insertion) {
  if (!isfinite(index)) {
    zx_error("control point index must be finite");
  }
  if (!curve->count) {
    if (insertion) {
      return 0;
    }
    zx_error("curve contains no control points");
  }
  index = trunc(index);
  if (index > 0) {
    index--;
  }
  if (insertion && index == (double)curve->count) {
    return curve->count;
  }
  double normalized = fmod(index, (double)curve->count);
  if (normalized < 0) {
    normalized += (double)curve->count;
  }
  if (insertion && index > (double)curve->count && normalized == 0) {
    return curve->count;
  }
  return (size_t)normalized;
}

LOVE_NATIVE(bezier_count) {
  LoveBezier *curve = love_check(args, n, 0, &bezier_class, "getControlPointCount");
  return zx_number((double)curve->count);
}

LOVE_NATIVE(bezier_degree) {
  LoveBezier *curve = love_check(args, n, 0, &bezier_class, "getDegree");
  return zx_number((double)curve->count - 1);
}

LOVE_NATIVE(bezier_get_point) {
  LoveBezier *curve = love_check(args, n, 0, &bezier_class, "getControlPoint");
  size_t index = bezier_index(curve, love_number(r, args, n, 1, "getControlPoint"), 0);
  ZxValue values[] = {zx_number(curve->points[index].x),
                      zx_number(curve->points[index].y)};
  return love_values(r, values, 2);
}

LOVE_NATIVE(bezier_set_point) {
  LoveBezier *curve = love_check(args, n, 0, &bezier_class, "setControlPoint");
  size_t index = bezier_index(curve, love_number(r, args, n, 1, "setControlPoint"), 0);
  double x = love_number(r, args, n, 2, "setControlPoint");
  double y = love_number(r, args, n, 3, "setControlPoint");
  curve->points[index] = (ZxMathPoint){x, y};
  return love_nothing(r);
}

LOVE_NATIVE(bezier_insert_point) {
  LoveBezier *curve = love_check(args, n, 0, &bezier_class, "insertControlPoint");
  double x = love_number(r, args, n, 1, "insertControlPoint");
  double y = love_number(r, args, n, 2, "insertControlPoint");
  size_t index =
      bezier_index(curve, love_optional(r, args, n, 3, -1, "insertControlPoint"), 1);
  if (curve->count == SIZE_MAX / sizeof *curve->points) {
    zx_error("too many control points");
  }
  ZxMathPoint *points = realloc(curve->points, (curve->count + 1) * sizeof *points);
  if (!points) {
    zx_error("out of memory");
  }
  curve->points = points;
  memmove(points + index + 1, points + index, (curve->count - index) * sizeof *points);
  points[index] = (ZxMathPoint){x, y};
  curve->count++;
  return love_nothing(r);
}

LOVE_NATIVE(bezier_remove_point) {
  LoveBezier *curve = love_check(args, n, 0, &bezier_class, "removeControlPoint");
  size_t index =
      bezier_index(curve, love_number(r, args, n, 1, "removeControlPoint"), 0);
  memmove(curve->points + index, curve->points + index + 1,
          (curve->count - index - 1) * sizeof *curve->points);
  curve->count--;
  return love_nothing(r);
}

static ZxValue bezier_transform(ZxRuntime *r, const ZxValue *args, size_t n,
                                int operation) {
  const char *function = operation == 0   ? "translate"
                         : operation == 1 ? "rotate"
                                          : "scale";
  LoveBezier *curve = love_check(args, n, 0, &bezier_class, function);
  double first = love_number(r, args, n, 1, function);
  double second = operation == 0 ? love_number(r, args, n, 2, function) : 0;
  double ox = operation ? love_optional(r, args, n, 2, 0, function) : 0;
  double oy = operation ? love_optional(r, args, n, 3, 0, function) : 0;
  double matrix[16];
  zx_math_matrix_transform(matrix, operation ? ox : first, operation ? oy : second,
                           operation == 1 ? first : 0, operation == 2 ? first : 1,
                           operation == 2 ? first : 1, ox, oy, 0, 0);
  for (size_t i = 0; i < curve->count; i++) {
    zx_math_matrix_point(matrix, curve->points[i].x, curve->points[i].y,
                         &curve->points[i].x, &curve->points[i].y);
  }
  return love_nothing(r);
}

LOVE_NATIVE(bezier_translate) {
  return bezier_transform(r, args, n, 0);
}

LOVE_NATIVE(bezier_rotate) {
  return bezier_transform(r, args, n, 1);
}

LOVE_NATIVE(bezier_scale) {
  return bezier_transform(r, args, n, 2);
}

LOVE_NATIVE(bezier_evaluate) {
  LoveBezier *curve = love_check(args, n, 0, &bezier_class, "evaluate");
  double t = love_number(r, args, n, 1, "evaluate");
  if (curve->count < 2 || !isfinite(t) || t < 0 || t > 1) {
    zx_error("evaluate requires at least two control points and a parameter between "
             "zero and one");
  }
  ZxMathPoint point;
  if (!zx_math_bezier_evaluate(curve->points, curve->count, t, &point)) {
    zx_error("out of memory");
  }
  ZxValue values[] = {zx_number(point.x), zx_number(point.y)};
  return love_values(r, values, 2);
}

LOVE_NATIVE(bezier_derivative) {
  LoveBezier *curve = love_check(args, n, 0, &bezier_class, "getDerivative");
  if (curve->count < 2) {
    zx_error("cannot derive a curve of degree less than one");
  }
  ZxMathPoint *points = bezier_allocate(curve->count - 1);
  zx_math_bezier_derivative(curve->points, curve->count, points);
  return bezier_value(r, points, curve->count - 1);
}

LOVE_NATIVE(bezier_segment) {
  LoveBezier *curve = love_check(args, n, 0, &bezier_class, "getSegment");
  double start = love_number(r, args, n, 1, "getSegment");
  double end = love_number(r, args, n, 2, "getSegment");
  if (!curve->count || !isfinite(start) || !isfinite(end) || start < 0 || end > 1 ||
      start >= end) {
    zx_error("getSegment requires zero <= start < end <= one and control points");
  }
  ZxMathPoint *points = bezier_allocate(curve->count);
  if (!zx_math_bezier_segment(curve->points, curve->count, start, end, points)) {
    free(points);
    zx_error("out of memory");
  }
  return bezier_value(r, points, curve->count);
}

static ZxValue bezier_render_value(ZxRuntime *r, const ZxValue *args, size_t n,
                                   int segment) {
  const char *function = segment ? "renderSegment" : "render";
  LoveBezier *curve = love_check(args, n, 0, &bezier_class, function);
  double start = segment ? love_number(r, args, n, 1, function) : 0;
  double end = segment ? love_number(r, args, n, 2, function) : 1;
  double accuracy = love_optional(r, args, n, segment ? 3 : 1, 5, function);
  if (curve->count < 2 || !isfinite(accuracy) || !isfinite(start) || !isfinite(end) ||
      start < 0 || start > 1 || end < 0 || end > 1 || accuracy >= sizeof(size_t) * 8) {
    zx_error("invalid curve render parameters");
  }
  size_t count;
  ZxMathPoint *points = zx_math_bezier_render(
      curve->points, curve->count, accuracy < 0 ? 0 : (unsigned)accuracy, &count);
  if (!points) {
    zx_error("cannot allocate rendered curve");
  }
  size_t begin = 0, finish = count;
  if (segment && start == end) {
    finish = 0;
  } else if (segment && start < end) {
    begin = (size_t)(start * count);
    finish = (size_t)(end * count + 0.5);
  }
  /* LÖVE 11.5 returns the complete polygon for decreasing intervals. */
  ZxValue table = zlua_table(r, (finish - begin) * 2, 0);
  ZxRoots roots = {r->roots, &table, 1};
  r->roots = &roots;
  for (size_t i = begin; i < finish; i++) {
    zlua_table_set(r, table, zx_number((double)(i - begin) * 2 + 1),
                   zx_number(points[i].x));
    zlua_table_set(r, table, zx_number((double)(i - begin) * 2 + 2),
                   zx_number(points[i].y));
  }
  r->roots = roots.parent;
  free(points);
  return table;
}

LOVE_NATIVE(bezier_render) {
  return bezier_render_value(r, args, n, 0);
}

LOVE_NATIVE(bezier_render_segment) {
  return bezier_render_value(r, args, n, 1);
}

LOVE_NATIVE(math_object_type) {
  return love_text(r, zx_type_name(love_argument(args, n, 0)));
}

LOVE_NATIVE(math_object_type_of) {
  ZxValue value = love_argument(args, n, 0);
  size_t length;
  char *type = love_string(r, args, n, 1, &length, "typeOf");
  int matches = !strcmp(type, "Object") || !strcmp(type, zx_type_name(value));
  free(type);
  return zx_boolean(matches);
}

static const LoveFunction transform_methods[] = {
    {NULL, "clone", transform_clone},
    {NULL, "inverse", transform_inverse},
    {NULL, "apply", transform_apply},
    {NULL, "isAffine2DTransform", transform_is_affine},
    {NULL, "translate", transform_translate},
    {NULL, "rotate", transform_rotate},
    {NULL, "scale", transform_scale},
    {NULL, "shear", transform_shear},
    {NULL, "reset", transform_reset},
    {NULL, "setTransformation", transform_set_transformation},
    {NULL, "setMatrix", transform_set_matrix},
    {NULL, "getMatrix", transform_get_matrix},
    {NULL, "transformPoint", transform_point},
    {NULL, "inverseTransformPoint", transform_inverse_point},
    {NULL, "type", math_object_type},
    {NULL, "typeOf", math_object_type_of},
    {NULL, NULL, NULL}};

static const LoveFunction bezier_methods[] = {
    {NULL, "getDegree", bezier_degree},
    {NULL, "getDerivative", bezier_derivative},
    {NULL, "getControlPointCount", bezier_count},
    {NULL, "getControlPoint", bezier_get_point},
    {NULL, "setControlPoint", bezier_set_point},
    {NULL, "insertControlPoint", bezier_insert_point},
    {NULL, "removeControlPoint", bezier_remove_point},
    {NULL, "translate", bezier_translate},
    {NULL, "rotate", bezier_rotate},
    {NULL, "scale", bezier_scale},
    {NULL, "evaluate", bezier_evaluate},
    {NULL, "getSegment", bezier_segment},
    {NULL, "render", bezier_render},
    {NULL, "renderSegment", bezier_render_segment},
    {NULL, "type", math_object_type},
    {NULL, "typeOf", math_object_type_of},
    {NULL, NULL, NULL}};

const LoveFunction love_math_object_functions[] = {
    {"math", "newTransform", new_transform},
    {"math", "newBezierCurve", new_bezier},
    {NULL, NULL, NULL}};

static int transform_points(const ZxNumberBatch *batch) {
  LoveTransform *transform = zx_userdata_data(batch->receiver, &transform_class);
  if (!transform || batch->argc != 2) {
    return 0;
  }
  for (uint32_t i = 0; i < batch->count; i++) {
    double x = zx_series_at(batch->args[0], batch->offset + i);
    double y = zx_series_at(batch->args[1], batch->offset + i);
    zx_math_matrix_point(transform->matrix, x, y, &batch->results[i][0],
                         &batch->results[i][1]);
  }
  return 1;
}

static int bezier_points(const ZxNumberBatch *batch) {
  LoveBezier *curve = zx_userdata_data(batch->receiver, &bezier_class);
  if (!curve || curve->count < 2 || curve->count > 4 || batch->argc != 1) {
    return 0;
  }
  for (uint32_t i = 0; i < batch->count; i++) {
    double t = zx_series_at(batch->args[0], batch->offset + i);
    ZxMathPoint point;
    if (!(t >= 0 && t <= 1) ||
        !zx_math_bezier_evaluate(curve->points, curve->count, t, &point)) {
      return 0;
    }
    batch->results[i][0] = point.x;
    batch->results[i][1] = point.y;
  }
  return 1;
}

void love_register_math_batches(ZxRuntime *r) {
  zx_register_batch_method(r, transform_point, transform_points, 0);
  zx_register_batch_method(r, bezier_evaluate, bezier_points, 0);
}
