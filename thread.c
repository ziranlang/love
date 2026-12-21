#include "file.h"
#include "channel.h"
#include <math.h>
#include <string.h>
#include <time.h>
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

typedef struct {
  ZxValue code, coroutine, error;
  int running;
} Thread;

static void trace(void *ptr, void (*mark)(ZxValue)) {
  Thread *t = ptr;
  mark(t->code);
  mark(t->coroutine);
  mark(t->error);
}

static const ZxClass thread_class = {"Thread", free, trace},
                     channel_class = {"Channel", zx_channel_free, zx_channel_mark};
static const LoveFunction channel_methods[], thread_methods[];
#define CHANNEL ((ZxChannel *)love_check(args, n, 0, &channel_class, "Channel"))
#define THREAD ((Thread *)love_check(args, n, 0, &thread_class, "Thread"))

static ZxValue table(ZxRuntime *r, const char *name) {
  ZxValue t = love_registry(r, name);
  if (!zlua_is_table(t)) {
    t = zlua_table(r, 0, 8);
    love_set_registry(r, name, t);
  }
  return t;
}

static ZxValue coroutine(ZxRuntime *r, const char *name, const ZxValue *args,
                         size_t n) {
  ZxValue lib = love_field(r, zlua_globals(r), "coroutine");
  return zlua_call(r, ZLUA_KEEP, love_field(r, lib, name), args, n);
}

static void resume_thread(ZxRuntime *r, ZxValue value, const ZxValue *args, size_t n) {
  Thread *t = zx_userdata_data(value, &thread_class);
  if (!t || !t->running) {
    return;
  }
  ZxValue *call = malloc((n + 1) * sizeof *call);
  if (!call) {
    zx_error("Out of memory");
  }
  call[0] = t->coroutine;
  if (n) {
    memcpy(call + 1, args, n * sizeof *args);
  }
  ZxValue previous = love_registry(r, "thread.active");
  love_set_registry(r, "thread.active", value);
  ZxValue result = coroutine(r, "resume", call, n + 1);
  free(call);
  love_set_registry(r, "thread.active", previous);
  const ZxValue *items = NULL;
  size_t count = zlua_unpack(result, &items);
  int failed = !count || !zlua_truth(items[0]);
  if (failed) {
    t->error = count > 1 ? items[1] : love_text(r, "Thread failed");
  }
  ZxValue status = zlua_first(coroutine(r, "status", &t->coroutine, 1));
  char *name = zx_to_utf8_bytes(r, status, NULL);
  t->running = !failed && strcmp(name, "dead");
  free(name);
  if (!t->running) {
    t->coroutine = zx_void();
    if (failed) {
      love_event_push(r, "threaderror", (ZxValue[]){value, t->error}, 2);
    }
  }
}

/* ZX fibers have independent stacks. Schedule at the event pump, on blocking
 * operations and when a producer wakes a waiting consumer. */
void love_thread_step(ZxRuntime *r) {
  ZxValue tasks = love_registry(r, "thread.tasks");
  if (!zlua_is_table(tasks) || !love_is_nil(love_registry(r, "thread.active")) ||
      zlua_truth(love_registry(r, "thread.atomic"))) {
    return;
  }
  size_t count = zlua_table_length(tasks), kept = 0;
  for (size_t i = 1; i <= count; i++) {
    ZxValue task = zlua_table_get(tasks, zx_number(i));
    resume_thread(r, task, NULL, 0);
    Thread *t = zx_userdata_data(task, &thread_class);
    if (t && t->running) {
      zlua_table_set(r, tasks, zx_number(++kept), task);
    }
  }
  size_t end = zlua_table_length(tasks);
  for (size_t i = count + 1; i <= end; i++) {
    zlua_table_set(r, tasks, zx_number(++kept), zlua_table_get(tasks, zx_number(i)));
  }
  for (size_t i = kept + 1; i <= end; i++) {
    zlua_table_set(r, tasks, zx_number(i), zx_void());
  }
}

static void wait_step(ZxRuntime *r) {
  if (zlua_truth(love_registry(r, "thread.atomic"))) {
    zx_error("Cannot block inside performAtomic");
  }
  if (!love_is_nil(love_registry(r, "thread.active"))) {
    coroutine(r, "yield", NULL, 0);
    return;
  }
  love_thread_step(r);
#ifdef __EMSCRIPTEN__
  emscripten_sleep(1);
#else
  struct timespec delay = {0, 1000000};
  nanosleep(&delay, NULL);
#endif
}

static double deadline(ZxRuntime *r, const ZxValue *args, size_t n, size_t index) {
  if (love_is_nil(love_argument(args, n, index))) {
    return INFINITY;
  }
  double t = love_number(r, args, n, index, "timeout");
  if (!isfinite(t) || t < 0) {
    zx_error("Invalid timeout");
  }
  return love_time() + t;
}

LOVE_NATIVE(new_channel) {
  ZxChannel *c = calloc(1, sizeof *c);
  if (!c) {
    zx_error("Out of memory");
  }
  return love_object(r, &channel_class, c, "Channel", channel_methods);
}

LOVE_NATIVE(get_channel) {
  if (!n || args[0].type != ZX_STRING) {
    zx_error("Expected channel name");
  }
  ZxValue channels = table(r, "thread.channels"),
          channel = zlua_table_get(channels, args[0]);
  if (love_is_nil(channel)) {
    channel = new_channel(r, self, NULL, 0);
    zlua_table_set(r, channels, args[0], channel);
  }
  return channel;
}

LOVE_NATIVE(clear) {
  ZxChannel *c = CHANNEL;
  c->head = c->count = 0;
  c->read = c->posted;
  return love_nothing(r);
}

LOVE_NATIVE(get_count) {
  return zx_number(CHANNEL->count);
}

LOVE_NATIVE(peek) {
  return zx_channel_receive(CHANNEL, 0);
}

LOVE_NATIVE(pop) {
  return zx_channel_receive(CHANNEL, 1);
}

LOVE_NATIVE(has_read) {
  double id = love_number(r, args, n, 1, "hasRead");
  return zx_boolean(id > 0 && id <= CHANNEL->read);
}

static uint64_t enqueue(ZxRuntime *r, ZxChannel *c, const ZxValue *args, size_t n) {
  if (n < 2 || args[1].type == ZX_FUNCTION || love_is_nil(args[1])) {
    zx_error("Invalid channel value");
  }
  uint64_t id = zx_channel_send(c, args[1]);
  if (!id) {
    zx_error("Out of memory");
  }
  love_thread_step(r);
  return id;
}

LOVE_NATIVE(push) {
  return zx_number(enqueue(r, CHANNEL, args, n));
}

LOVE_NATIVE(demand) {
  ZxChannel *c = CHANNEL;
  double end = deadline(r, args, n, 1);
  while (!c->count) {
    if (love_time() >= end) {
      return zx_void();
    }
    wait_step(r);
  }
  return zx_channel_receive(c, 1);
}

LOVE_NATIVE(supply) {
  ZxChannel *c = CHANNEL;
  double end = deadline(r, args, n, 2);
  uint64_t id = enqueue(r, c, args, n);
  while (c->read < id) {
    if (love_time() >= end) {
      return zx_boolean(0);
    }
    wait_step(r);
  }
  return zx_boolean(1);
}

LOVE_NATIVE(atomic) {
  (void)CHANNEL;
  if (n < 2 || args[1].type != ZX_FUNCTION) {
    zx_error("Expected function");
  }
  ZxValue *call = malloc((n - 1) * sizeof *call);
  if (!call) {
    zx_error("Out of memory");
  }
  call[0] = args[0];
  if (n > 2) {
    memcpy(call + 1, args + 2, (n - 2) * sizeof *args);
  }
  ZxValue previous = love_registry(r, "thread.atomic"), result;
  love_set_registry(r, "thread.atomic", zx_boolean(1));
  int ok = zx_protected_call(r, args[1], call, n - 1, &result);
  love_set_registry(r, "thread.atomic", previous);
  free(call);
  if (!ok) {
    zx_throw(r, result);
  }
  love_thread_step(r);
  return result;
}

LOVE_NATIVE(new_thread) {
  size_t length;
  ZxValue code = love_argument(args, n, 0);
  const unsigned char *data = love_data_bytes(code, &length);
  if (data) {
    code = zx_byte_string(r, (const char *)data, length);
  } else {
    char *name = love_string(r, args, n, 0, &length, "newThread");
    if (length < 1024 && !strchr(name, '\n') && !strchr(name, '\r')) {
      unsigned char *file = love_read_file(name, &length);
      if (!file) {
        free(name);
        zx_error("Thread file not found");
      }
      code = zx_byte_string(r, (const char *)file, length);
      free(file);
    }
    free(name);
  }
  Thread *t = calloc(1, sizeof *t);
  if (!t) {
    zx_error("Out of memory");
  }
  t->code = code;
  return love_object(r, &thread_class, t, "Thread", thread_methods);
}

LOVE_NATIVE(start) {
  Thread *t = THREAD;
  if (t->running) {
    return zx_boolean(0);
  }
  t->error = zx_void();
  size_t size;
  char *text = zx_to_utf8_bytes(r, t->code, &size);
  ZxValue loaded = love_compile_chunk(r, text, size, "thread");
  free(text);
  ZxValue fn = zlua_first(loaded);
  if (fn.type != ZX_FUNCTION) {
    const ZxValue *items;
    size_t count = zlua_unpack(loaded, &items);
    t->error = count > 1 ? items[1] : love_text(r, "Thread compilation failed");
    love_event_push(r, "threaderror", (ZxValue[]){args[0], t->error}, 2);
    return zx_boolean(1);
  }
  ZxValue globals = zlua_globals(r), env = zlua_table(r, 0, 64), key = zx_void(), item;
  while (zlua_table_next(globals, &key, &item)) {
    zlua_table_set(r, env, key, item);
  }
  zlua_table_set(r, env, love_text(r, "_G"), env);
  zlua_call(r, 0, love_field(r, globals, "setfenv"), (ZxValue[]){fn, env}, 2);
  t->coroutine = zlua_first(coroutine(r, "create", &fn, 1));
  t->running = 1;
  resume_thread(r, args[0], args + 1, n - 1);
  if (t->running) {
    ZxValue tasks = table(r, "thread.tasks");
    zlua_table_set(r, tasks, zx_number(zlua_table_length(tasks) + 1), args[0]);
  }
  return zx_boolean(1);
}

LOVE_NATIVE(wait_thread) {
  Thread *t = THREAD;
  while (t->running) {
    wait_step(r);
  }
  return love_nothing(r);
}

LOVE_NATIVE(is_running) {
  return zx_boolean(THREAD->running);
}

LOVE_NATIVE(get_error) {
  return THREAD->error;
}

LOVE_NATIVE(object_type) {
  return love_text(r, zx_type_name(args[0]));
}

LOVE_NATIVE(type_of) {
  char *name = love_string(r, args, n, 1, NULL, "typeOf");
  int ok = !strcmp(name, zx_type_name(args[0])) || !strcmp(name, "Object");
  free(name);
  return zx_boolean(ok);
}

#define METHOD(k, v) {NULL, k, v}
#define COMMON METHOD("type", object_type), METHOD("typeOf", type_of)
static const LoveFunction channel_methods[] = {COMMON,
                                               METHOD("getCount", get_count),
                                               METHOD("clear", clear),
                                               METHOD("hasRead", has_read),
                                               METHOD("peek", peek),
                                               METHOD("pop", pop),
                                               METHOD("push", push),
                                               METHOD("supply", supply),
                                               METHOD("demand", demand),
                                               METHOD("performAtomic", atomic),
                                               {0}};
static const LoveFunction thread_methods[] = {COMMON,
                                              METHOD("start", start),
                                              METHOD("wait", wait_thread),
                                              METHOD("getError", get_error),
                                              METHOD("isRunning", is_running),
                                              {0}};
const LoveFunction love_thread_functions[] = {{"thread", "getChannel", get_channel},
                                              {"thread", "newChannel", new_channel},
                                              {"thread", "newThread", new_thread},
                                              {0}};
