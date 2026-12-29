#include "love.h"
#include "zx/series.h"

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

#include <stdlib.h>
#include <string.h>

enum { MAX_SPARES = 64, MAX_INLINE_ARGS = 9 };

/* One FIFO per Lua registry. Trace only live entries so an event may keep
 * arbitrary Lua values alive until it is delivered or explicitly cleared. */
typedef struct {
  ZxValue *items;
  size_t head, count, capacity;
  ZxValue spares[MAX_SPARES];
  size_t spare_count;
} EventQueue;

static void free_queue(void *data) {
  EventQueue *queue = data;
  free(queue->items);
  free(queue);
}

static void trace_queue(void *data, void (*mark)(ZxValue)) {
  EventQueue *queue = data;
  for (size_t i = 0; i < queue->count; i++) {
    mark(queue->items[(queue->head + i) & (queue->capacity - 1)]);
  }
  for (size_t i = 0; i < queue->spare_count; i++) {
    mark(queue->spares[i]);
  }
}

static const ZxClass queue_class = {"EventQueue", free_queue, trace_queue};

static EventQueue *event_queue(ZxRuntime *r) {
  EventQueue *queue = zx_userdata_data(love_registry(r, "event_queue"), &queue_class);
  if (!queue) {
    queue = calloc(1, sizeof *queue);
    if (!queue) {
      zx_error("out of memory");
    }
    love_set_registry(r, "event_queue", zx_userdata(r, &queue_class, queue, zx_void()));
  }
  return queue;
}

static void enqueue(ZxRuntime *r, EventQueue *queue, const ZxValue *args, size_t n) {
  if (queue->count == queue->capacity) {
    if (queue->capacity > SIZE_MAX / 2 / sizeof *queue->items) {
      zx_error("too many events");
    }
    size_t capacity = queue->capacity ? 2 * queue->capacity : 32;
    ZxValue *items = malloc(capacity * sizeof *items);
    if (!items) {
      zx_error("out of memory");
    }
    for (size_t i = 0; i < queue->count; i++) {
      items[i] = queue->items[(queue->head + i) & (queue->capacity - 1)];
    }
    free(queue->items);
    queue->items = items;
    queue->head = 0;
    queue->capacity = capacity;
  }
  ZxValue pack = queue->spare_count ? queue->spares[--queue->spare_count] : zx_void();
  if (pack.type == ZX_ARRAY && pack.heap->length == n) {
    memcpy(pack.heap->items, args, n * sizeof *args);
  } else {
    pack = zlua_pack(r, args, n);
  }
  queue->items[(queue->head + queue->count++) & (queue->capacity - 1)] = pack;
}

void love_event_push(ZxRuntime *r, const char *name, const ZxValue *args,
                     size_t count) {
  ZxValue local[MAX_INLINE_ARGS];
  if (count >= SIZE_MAX / sizeof *local) {
    zx_error("too many event arguments");
  }
  ZxValue *all = count < MAX_INLINE_ARGS ? local : malloc((count + 1) * sizeof *all);
  if (!all) {
    zx_error("out of memory");
  }
  all[0] = love_text(r, name);
  if (count) {
    memcpy(all + 1, args, count * sizeof *args);
  }
  enqueue(r, event_queue(r), all, count + 1);
  if (all != local) {
    free(all);
  }
}

int love_event_take(ZxRuntime *r, ZxValue *pack) {
  EventQueue *queue = event_queue(r);
  if (!queue->count) {
    return 0;
  }
  *pack = queue->items[queue->head];
  queue->head = (queue->head + 1) & (queue->capacity - 1);
  queue->count--;
  return 1;
}

void love_event_clear(ZxRuntime *r) {
  EventQueue *queue = event_queue(r);
  queue->head = queue->count = 0;
}

int love_event_pending(ZxRuntime *r) {
  return event_queue(r)->count != 0;
}

LOVE_NATIVE_VALUES(event_push) {
  if (n && args[0].type == ZX_STRING) {
    ZxValue name = zlua_bytes(r, args[0]);
    size_t i = 0;
    while (i < name.heap->length && name.heap->text[i]) {
      i++;
    }
    if (name.heap == args[0].heap && i == name.heap->length) {
      enqueue(r, event_queue(r), args, n);
      return love_nothing(r);
    }
  }
  char *name = love_string(r, args, n, 0, NULL, "push");
  love_event_push(r, name, args + 1, n - 1);
  free(name);
  return love_nothing(r);
}

static int push_events(const ZxNumberBatch *batch) {
  if (batch->reader || batch->receiver.type != ZX_STRING || batch->count > 4096) {
    return 0;
  }
  ZxRuntime *r = batch->runtime;
  ZxValue name = zlua_bytes(r, batch->receiver);
  if (name.heap != batch->receiver.heap) {
    return 0;
  }
  for (size_t j = 0; j < name.heap->length; j++) {
    if (!name.heap->text[j]) {
      return 0;
    }
  }
  EventQueue *queue = event_queue(r);
  ZxValue args[MAX_INLINE_ARGS];
  args[0] = name;
  for (uint32_t i = 0; i < batch->count; i++) {
    for (unsigned j = 0; j < batch->argc; j++) {
      args[j + 1] = zx_number(zx_series_at(batch->args[j], batch->offset + i));
    }
    enqueue(r, queue, args, batch->argc + 1);
  }
  return 1;
}

LOVE_NATIVE(event_quit) {
  (void)self;
  ZxValue status = love_argument(args, n, 0);
  love_event_push(r, "quit", love_is_nil(status) ? NULL : &status,
                  love_is_nil(status) ? 0 : 1);
  return love_nothing(r);
}

LOVE_NATIVE(event_pump) {
  (void)self;
  (void)args;
  (void)n;
  love_thread_step(r);
  love_gamepad_step(r);
  love_window_pump(r);
  return love_nothing(r);
}

LOVE_NATIVE(event_clear) {
  (void)self;
  (void)args;
  (void)n;
  love_event_clear(r);
  return love_nothing(r);
}

static ZxValue poll_step(ZxRuntime *r, ZxValue self, const ZxValue *args, size_t n) {
  (void)self;
  (void)args;
  (void)n;
  ZxValue pack;
  if (!love_event_take(r, &pack)) {
    return zx_void();
  }
  return pack;
}

static size_t poll_span(ZxRuntime *r, const ZxValue **rows, size_t consumed) {
  EventQueue *queue = event_queue(r);
  if (consumed) {
    /* Only a committed iterator span keeps its packs private. An ordinary
     * poll or wait can return the pack itself, so never recycle those.
     * Clear payloads before tracing the bounded pool of empty packs. */
    for (size_t i = 0; i < consumed && queue->spare_count < MAX_SPARES; i++) {
      ZxValue pack = queue->items[queue->head + i];
      size_t n = pack.heap->length;
      if (n && n <= MAX_INLINE_ARGS) {
        memset(pack.heap->items, 0, n * sizeof *pack.heap->items);
        queue->spares[queue->spare_count++] = pack;
      }
    }
    queue->head = (queue->head + consumed) & (queue->capacity - 1);
    queue->count -= consumed;
  }
  if (!rows || !queue->count) {
    return 0;
  }
  *rows = queue->items + queue->head;
  size_t contiguous = queue->capacity - queue->head;
  return queue->count < contiguous ? queue->count : contiguous;
}

void love_register_event_batches(ZxRuntime *r) {
  zx_register_batch_method(r, event_push, push_events, 1);
  zx_register_iterator(r, poll_step, poll_span);
}

LOVE_NATIVE(event_poll) {
  (void)self;
  (void)args;
  (void)n;
  return zx_native_closure(r, poll_step, NULL, 0);
}

LOVE_NATIVE(event_wait) {
  (void)self;
  (void)args;
  (void)n;
  ZxValue pack;
  while (!love_event_take(r, &pack)) {
    love_thread_step(r);
    love_gamepad_step(r);
    love_window_pump(r);
    if (!love_window_is_open()) {
      return zx_void();
    }
#ifdef LOVE_CANNOT_WAIT
    love_cannot_wait("love.event.wait");
#elif defined(__EMSCRIPTEN__)
    emscripten_sleep(0);
#endif
  }
  return pack;
}

const LoveFunction love_event_functions[] = {{"event", "push", event_push},
                                             {"event", "quit", event_quit},
                                             {"event", "pump", event_pump},
                                             {"event", "clear", event_clear},
                                             {"event", "poll", event_poll},
                                             {"event", "wait", event_wait},
                                             {NULL, NULL, NULL}};
