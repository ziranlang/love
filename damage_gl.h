#ifndef LOVE_DAMAGE_GL_H
#define LOVE_DAMAGE_GL_H

/* On software GL, shade only pixels that can differ from the previous
   presentation. Record exactly the default, unscaled window pipeline. Every
   explicit flush, texture mutation, render target or pipeline change drains
   the pending commands in full before the operation takes effect. */
#if defined(__linux__) && !defined(__ANDROID__) && !defined(__EMSCRIPTEN__)

typedef struct {
  int left, top, right, bottom;
} WindowDamage;

typedef struct {
  GLuint texture;
  size_t first, count;
  WindowDamage clip;
} WindowBatch;

typedef struct {
  Vertex *vertices;
  WindowBatch *batches;
  size_t used, count, vertex_capacity, batch_capacity;
  LoveColor clear;
  int width, height;
} WindowFrame;

static WindowFrame previous_frame, pending_frame;
static int recording_frame, preserved_frame;

static void release_frames(void) {
  free(previous_frame.vertices);
  free(previous_frame.batches);
  free(pending_frame.vertices);
  free(pending_frame.batches);
  previous_frame = pending_frame = (WindowFrame){0};
  recording_frame = preserved_frame = 0;
}

static int record_window_frame(void) {
  if (!software_rasterizer || current_framebuffer || target_canvas || canvas_texture ||
      target_count || layer_depth || active_shader || view_flipped || view_x ||
      view_y || view_width != surface_width || view_height != surface_height ||
      target_width != view_width || target_height != view_height || view_width <= 0 ||
      view_height <= 0 || view_width > 32768 || view_height > 32768 ||
      STATE.mask != 15 || STATE.blend != BLEND_ALPHA || STATE.premultiplied ||
      STATE.scissor || STATE.compare_depth || STATE.write_depth ||
      STATE.compare_stencil || writing_stencil || STATE.wireframe ||
      !love_window_preserved()) {
    preserved_frame = 0;
    return 0;
  }
  pending_frame.used = pending_frame.count = 0;
  pending_frame.clear = background;
  pending_frame.width = view_width;
  pending_frame.height = view_height;
  recording_frame = 1;
  return 1;
}

static WindowDamage damage_overlap(WindowDamage a, WindowDamage b) {
  return (WindowDamage){
      a.left > b.left ? a.left : b.left, a.top > b.top ? a.top : b.top,
      a.right < b.right ? a.right : b.right, a.bottom < b.bottom ? a.bottom : b.bottom};
}

static int damage_empty(WindowDamage box) {
  return box.left >= box.right || box.top >= box.bottom;
}

static int same_clip(WindowDamage a, WindowDamage b) {
  return a.left == b.left && a.top == b.top && a.right == b.right &&
         a.bottom == b.bottom;
}

static int record_window_batch(void) {
  if (!recording_frame) {
    return 0;
  }
  if (!vertex_count) {
    return 1;
  }
  /* The scissor closes the batch before it changes, so the current one covers
     every vertex here. The recorded pipeline is unscaled. */
  WindowDamage clip = {0, 0, view_width, view_height};
  if (STATE.scissor) {
    const int *rect = STATE.scissor_rect;
    clip = damage_overlap(
        clip, (WindowDamage){rect[0], rect[1], rect[0] + rect[2], rect[1] + rect[3]});
    if (damage_empty(clip)) {
      vertex_count = 0;
      return 1;
    }
  }
  WindowFrame *frame = &pending_frame;
  if (batch_type != LOVE_TEXTURE_2D || vertex_count % 3 ||
      vertex_count > 65536 - frame->used || frame->count == 4096) {
    return 0;
  }
  if (frame->count == frame->batch_capacity) {
    size_t cap = frame->count ? frame->count * 2 : 64;
    WindowBatch *batches = realloc(frame->batches, cap * sizeof *batches);
    if (!batches) {
      zx_error("out of memory");
    }
    frame->batches = batches;
    frame->batch_capacity = cap;
  }
  if (frame->used + vertex_count > frame->vertex_capacity) {
    size_t cap = frame->vertex_capacity ? frame->vertex_capacity : 4096;
    while (cap < frame->used + vertex_count) {
      cap *= 2;
    }
    Vertex *data = realloc(frame->vertices, cap * sizeof *data);
    if (!data) {
      zx_error("out of memory");
    }
    frame->vertices = data;
    frame->vertex_capacity = cap;
  }
  frame->batches[frame->count++] =
      (WindowBatch){batch_texture, frame->used, vertex_count, clip};
  memcpy(frame->vertices + frame->used, vertices, vertex_count * sizeof *vertices);
  frame->used += vertex_count;
  vertex_count = 0;
  draw_calls++;
  return 1;
}

/* Bound both the old and new triangle, including a pixel for projection
   rounding. Nonfinite or extreme coordinates require a full redraw. */
static void include_vertices(WindowDamage *box, const Vertex *v, size_t n) {
  for (size_t i = 0; i < n; ++i) {
    float x = v[i].x, y = v[i].y;
    if (!(x >= -65536 && x <= 65536 && y >= -65536 && y <= 65536)) {
      *box = (WindowDamage){0, 0, view_width, view_height};
      return;
    }
    if (x - 1 < box->left) {
      box->left = (int)floorf(x) - 1;
    }
    if (x + 1 > box->right) {
      box->right = (int)ceilf(x) + 1;
    }
    if (y - 1 < box->top) {
      box->top = (int)floorf(y) - 1;
    }
    if (y + 1 > box->bottom) {
      box->bottom = (int)ceilf(y) + 1;
    }
  }
}

/* Keep two distant changes separate. Drawing their bounding rectangle can
   otherwise redraw the entire background between two small moving sprites.
   Every changed triangle is included, even if there are more than two groups.
   Nothing outside the clip was or will be visible. */
static void include_change(WindowDamage *boxes, WindowDamage clip, const Vertex *v,
                           size_t n) {
  WindowDamage part = {view_width, view_height, 0, 0};
  include_vertices(&part, v, n);
  part = damage_overlap(part, clip);
  if (damage_empty(part)) {
    return;
  }
  WindowDamage *box = boxes;
  if (box->right > box->left && (part.left > box->right || part.right < box->left ||
                                 part.top > box->bottom || part.bottom < box->top)) {
    box++;
  }
  if (part.left < box->left) {
    box->left = part.left;
  }
  if (part.top < box->top) {
    box->top = part.top;
  }
  if (part.right > box->right) {
    box->right = part.right;
  }
  if (part.bottom > box->bottom) {
    box->bottom = part.bottom;
  }
}

static int same_batch(const WindowFrame *old, size_t a, const WindowFrame *now,
                      size_t b) {
  const WindowBatch *x = old->batches + a, *y = now->batches + b;
  return x->texture == y->texture && x->count == y->count &&
         same_clip(x->clip, y->clip) &&
         !memcmp(old->vertices + x->first, now->vertices + y->first,
                 x->count * sizeof(Vertex));
}

static int window_damage(WindowDamage *boxes) {
  const WindowFrame *old = &previous_frame, *now = &pending_frame;
  WindowDamage full = {0, 0, view_width, view_height};
  if (!preserved_frame || old->width != now->width || old->height != now->height ||
      memcmp(&old->clear, &now->clear, sizeof old->clear)) {
    boxes[0] = full;
    return 1;
  }
  boxes[0] = boxes[1] = (WindowDamage){view_width, view_height, 0, 0};
  size_t start = 0, before = old->count, after = now->count;
  /* A label or sprite may insert or remove a batch. Matching leading and
   * trailing draws still have the same stacking order. Redraw all changed
   * draws between them, including those that disappeared. */
  if (before != after) {
    while (start < before && start < after && same_batch(old, start, now, start)) {
      ++start;
    }
    while (before > start && after > start &&
           same_batch(old, before - 1, now, after - 1)) {
      --before;
      --after;
    }
    while (before > after) {
      const WindowBatch *b = &old->batches[--before];
      include_change(boxes, b->clip, old->vertices + b->first, b->count);
    }
    while (after > before) {
      const WindowBatch *b = &now->batches[--after];
      include_change(boxes, b->clip, now->vertices + b->first, b->count);
    }
  }
  for (size_t i = start; i < after; ++i) {
    const WindowBatch *a = &old->batches[i], *b = &now->batches[i];
    const Vertex *p = old->vertices + a->first, *q = now->vertices + b->first;
    if (a->texture != b->texture || a->count != b->count ||
        !same_clip(a->clip, b->clip)) {
      include_change(boxes, a->clip, p, a->count);
      include_change(boxes, b->clip, q, b->count);
    } else if (memcmp(p, q, a->count * sizeof *p)) {
      for (size_t j = 0; j < a->count; j += 3) {
        if (memcmp(p + j, q + j, 3 * sizeof *p)) {
          include_change(boxes, a->clip, p + j, 3);
          include_change(boxes, b->clip, q + j, 3);
        }
      }
    }
  }
  int count = 0;
  for (int i = 0; i < 2; ++i) {
    WindowDamage box = boxes[i];
    if (box.left < 0) {
      box.left = 0;
    }
    if (box.top < 0) {
      box.top = 0;
    }
    if (box.right > view_width) {
      box.right = view_width;
    }
    if (box.bottom > view_height) {
      box.bottom = view_height;
    }
    if (box.left < box.right && box.top < box.bottom) {
      boxes[count++] = box;
    }
  }
  if (count == 2) {
    WindowDamage a = boxes[0], b = boxes[1];
    WindowDamage both = {a.left < b.left ? a.left : b.left,
                         a.top < b.top ? a.top : b.top,
                         a.right > b.right ? a.right : b.right,
                         a.bottom > b.bottom ? a.bottom : b.bottom};
    /* Use one pass for overlapping or nearby damage. Charge the second
       vertex scan and submission against the saved pixel work. */
    if ((both.right - both.left) * (both.bottom - both.top) -
                (a.right - a.left) * (a.bottom - a.top) -
                (b.right - b.left) * (b.bottom - b.top) <
            16384 ||
        (a.left < b.right && a.right > b.left && a.top < b.bottom &&
         a.bottom > b.top)) {
      boxes[0] = both;
      return 1;
    }
  }
  return count;
}

/* After comparison the old frame is spare storage. Preserve the complete new
   frame for the next comparison, but upload only triangles that can reach the
   scissor rectangle. Keep submission order, including transparent overlaps. */
static WindowFrame *visible_triangles(WindowDamage box) {
  WindowFrame *src = &pending_frame, *out = &previous_frame;
  if (src->used > out->vertex_capacity || src->count > out->batch_capacity) {
    return src;
  }
  out->used = out->count = 0;
  for (size_t i = 0; i < src->count; ++i) {
    const WindowBatch *b = &src->batches[i];
    WindowDamage area = damage_overlap(box, b->clip);
    if (damage_empty(area)) {
      continue;
    }
    float left = area.left - 1, top = area.top - 1, right = area.right + 1,
          bottom = area.bottom + 1;
    size_t first = out->used;
    for (size_t j = b->first; j < b->first + b->count; j += 3) {
      const Vertex *v = src->vertices + j;
      if ((v[0].x < left && v[1].x < left && v[2].x < left) ||
          (v[0].x > right && v[1].x > right && v[2].x > right) ||
          (v[0].y < top && v[1].y < top && v[2].y < top) ||
          (v[0].y > bottom && v[1].y > bottom && v[2].y > bottom)) {
        continue;
      }
      memcpy(out->vertices + out->used, v, 3 * sizeof *v);
      out->used += 3;
    }
    if (out->used != first) {
      /* Culling may expose adjacent runs of the same texture. */
      if (out->count && out->batches[out->count - 1].texture == b->texture &&
          same_clip(out->batches[out->count - 1].clip, b->clip)) {
        out->batches[out->count - 1].count += out->used - first;
      } else {
        out->batches[out->count++] =
            (WindowBatch){b->texture, first, out->used - first, b->clip};
      }
    }
  }
  return out;
}

static void draw_inside(WindowDamage area) {
  if (same_clip(area, (WindowDamage){0, 0, view_width, view_height})) {
    glDisable(GL_SCISSOR_TEST);
    return;
  }
  glEnable(GL_SCISSOR_TEST);
  glScissor(area.left, view_height - area.bottom, area.right - area.left,
            area.bottom - area.top);
}

static void submit_window_frame(int complete) {
  if (!recording_frame) {
    preserved_frame = 0;
    return;
  }
  recording_frame = 0;
  WindowDamage boxes[2] = {{0, 0, view_width, view_height}};
  draw_inside(boxes[0]);
  int count = complete ? window_damage(boxes) : 1;
  /* Recorded draws never use depth or stencil and EGL discards both on
     swap. An explicit flush or a screenshot callback can still draw before
     the swap, so those paths need the full clear. */
  if (!complete || screenshot_runtime) {
    glDepthMask(GL_TRUE);
    glClear(GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    glDepthMask(GL_FALSE);
  }
  for (int pass = 0; pass < count; ++pass) {
    WindowDamage box = boxes[pass];
    int clipped = !same_clip(box, (WindowDamage){0, 0, view_width, view_height});
    draw_inside(box);
    glClear(GL_COLOR_BUFFER_BIT);
    const WindowFrame *draw = clipped ? visible_triangles(box) : &pending_frame;
    if (draw->count) {
      glActiveTexture(GL_TEXTURE0);
      use_draw_shader(LOVE_TEXTURE_2D, 0, target_projection, (LoveColor){1, 1, 1, 1});
      glBindVertexArray(vertex_array);
      glBindBuffer(GL_ARRAY_BUFFER, vertex_buffer);
      glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(draw->used * sizeof(Vertex)),
                   draw->vertices, GL_STREAM_DRAW);
      WindowDamage current = box;
      for (size_t i = 0; i < draw->count; ++i) {
        const WindowBatch *b = &draw->batches[i];
        WindowDamage area = damage_overlap(box, b->clip);
        if (damage_empty(area)) {
          continue;
        }
        if (!same_clip(area, current)) {
          draw_inside(area);
          current = area;
        }
        glBindTexture(GL_TEXTURE_2D, b->texture);
        glDrawArrays(GL_TRIANGLES, (GLint)b->first, (GLsizei)b->count);
      }
    }
  }
  /* Later draws use the clip that is set now. */
  apply_scissor();
  preserved_frame = complete;
  if (complete) {
    WindowFrame swap = previous_frame;
    previous_frame = pending_frame;
    pending_frame = swap;
  }
}
#else
static int recording_frame;

static void release_frames(void) {
}

static int record_window_frame(void) {
  return 0;
}

static int record_window_batch(void) {
  return 0;
}

static void submit_window_frame(int complete) {
  (void)complete;
}
#endif
#endif
