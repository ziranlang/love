#include "window_platform.h"
#include "file.h"

#include <ctype.h>
#include <emscripten.h>
#include <emscripten/html5.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LOVE_CANVAS "#ziran-love-canvas"

typedef enum {
  WEB_KEY,
  WEB_MOUSE,
  WEB_WHEEL,
  WEB_FOCUS,
  WEB_MOUSE_FOCUS,
  WEB_RESIZE,
  WEB_TEXT,
  WEB_DROP,
  WEB_TOUCH,
  WEB_CANCEL_TOUCHES
} WebEventType;

enum { TOUCH_PRESS, TOUCH_MOVE, TOUCH_RELEASE, TOUCH_CANCEL };

typedef struct WebEvent WebEvent;

struct WebEvent {
  WebEvent *next;
  WebEventType type;
  double values[6];
  char key[32], scancode[32];
  char *text;
  unsigned char *bytes;
  size_t length;
};

typedef struct {
  char key[32], scancode[32];
  int down;
} WebKey;

static WebEvent *first_event, *last_event;
static WebKey keys[128];
static EMSCRIPTEN_WEBGL_CONTEXT_HANDLE context;
static int open, focused, mouse_inside, window_width, window_height;
static unsigned mouse_buttons;
static double pointer_x, pointer_y;
static int pointer_grabbed, pointer_relative;
static int32_t mouse_finger = -1;
static unsigned pumped_mouse_buttons;

// clang-format off
EM_JS(void, browser_pointer_lock, (), {
  const canvas = document.getElementById('ziran-love-canvas');
  if (canvas && document.pointerLockElement !== canvas) {
    const request = canvas.requestPointerLock();
    if (request && request.catch) request.catch(() => {});
  }
});
EM_JS(void, browser_pointer_exit, (), {
  if (document.pointerLockElement) document.exitPointerLock();
});
EM_JS(int, browser_pointer_locked, (), {
  return document.pointerLockElement ===
         document.getElementById('ziran-love-canvas')
             ? 1
             : 0;
});
// clang-format on

/* The browser confines the pointer with pointer lock; relative movement
   then comes from movementX/movementY deltas. Lock requests outside a
   user gesture stay pending until the browser accepts one. */
void love_window_mouse_constraint(int grabbed, int relative) {
  pointer_grabbed = grabbed;
  pointer_relative = relative;
  if (!open) {
    return;
  }
  if (grabbed || relative) {
    browser_pointer_lock();
  } else {
    browser_pointer_exit();
  }
}

/* DOM callbacks queue host data. Only love_window_pump creates ZX values,
   inside the runtime's protected frame call. */
static WebEvent *queue_event(WebEventType type) {
  WebEvent *event = calloc(1, sizeof *event);
  if (!event) {
    abort();
  }
  event->type = type;
  if (last_event) {
    last_event->next = event;
  } else {
    first_event = event;
  }
  last_event = event;
  return event;
}

EMSCRIPTEN_KEEPALIVE void love_web_drop(const char *name, unsigned char *bytes,
                                        size_t length) {
  if (!open || !name || !*name) {
    free(bytes);
    return;
  }
  WebEvent *event = queue_event(WEB_DROP);
  event->text = strdup(name);
  if (!event->text) {
    abort();
  }
  event->bytes = bytes;
  event->length = length;
}

EMSCRIPTEN_KEEPALIVE void love_web_text(const char *text) {
  if (open && text && *text) {
    queue_event(WEB_TEXT)->text = strdup(text);
  }
}

EMSCRIPTEN_KEEPALIVE void love_web_touch(int phase, int32_t id, double x, double y,
                                         double pressure) {
  if (open) {
    WebEvent *event = queue_event(WEB_TOUCH);
    event->values[0] = phase;
    event->values[1] = id;
    event->values[2] = x;
    event->values[3] = y;
    event->values[4] = pressure;
  }
}

EM_JS_DEPS(love_web_text_dependencies,
           "$withStackSave,$stringToUTF8OnStack,$UTF8ToString");

// clang-format off
EM_JS(int, create_canvas, (int width, int height, const char *title), {
  if (document.getElementById('ziran-love-canvas')) {
    return 0;
  }
  // Keep the context and its textures across love.window.close/setMode.
  const canvas = Module.zxLoveCanvas || document.createElement('canvas');
  delete Module.zxLoveCanvas;
  canvas.id = 'ziran-love-canvas';
  canvas.width = width;
  canvas.height = height;
  canvas.tabIndex = 0;
  canvas.style.cssText = 'display:block;max-width:100%;touch-action:none;outline:none;' +
    '-webkit-tap-highlight-color:transparent';
  canvas.style.width = width + 'px';
  canvas.style.height = 'auto';
  const input = document.createElement('textarea');
  input.setAttribute('aria-label', 'Game text input');
  input.setAttribute('autocapitalize', 'off');
  input.setAttribute('autocomplete', 'off');
  input.spellcheck = false;
  input.style.cssText =
      'position:fixed;left:0;top:0;width:1px;height:1px;opacity:0;pointer-events:none';
  const state = {
    canvas,
    input,
    textInput : true,
    cursorVisible : true,
    cursor : 'default',
    listeners : []
  };
  const listen = (target, name, handler) => {
    target.addEventListener(name, handler);
    state.listeners.push([ target, name, handler ]);
  };
  listen(canvas, 'dragover', event => {
    if (event.dataTransfer && event.dataTransfer.types.includes('Files')) {
      event.preventDefault();
      event.dataTransfer.dropEffect = 'copy';
    }
  });
  // FileList is only available during drop. Serialize reads to retain host order.
  let transfers = Promise.resolve();
  listen(canvas, 'drop', event => {
    if (!event.dataTransfer || !event.dataTransfer.files.length) return;
    event.preventDefault();
    for (const file of Array.from(event.dataTransfer.files)) {
      transfers = transfers.then(async () => {
        if (Module.zxLoveWindow !== state) return;
        if (file.size > 0xFFFFFFFF) throw Error('Dropped file exceeds Wasm address space');
        const bytes = new Uint8Array(await file.arrayBuffer());
        if (Module.zxLoveWindow !== state) return;
        const data = _malloc(bytes.length || 1);
        if (!data) throw Error('Cannot allocate dropped file');
        HEAPU8.set(bytes, data);
        withStackSave(() => Module._love_web_drop(stringToUTF8OnStack(file.name), data, bytes.length));
      }).catch(error => console.error('LÖVE file drop failed', error));
    }
  });
  listen(document, 'fullscreenchange', () => {
    if (document.fullscreenElement === canvas && state.fullscreen === false) {
      document.exitFullscreen();
    }
    state.fullscreen = undefined;
  });
  const isWindowInput = target => target === canvas || target === input;
  const touch = (event, phase) => {
    if (event.pointerType !== 'touch') return;
    const rect = canvas.getBoundingClientRect();
    if (!rect.width || !rect.height) return;
    Module._love_web_touch(phase, event.pointerId,
                          (event.clientX - rect.left) * canvas.width / rect.width,
                          (event.clientY - rect.top) * canvas.height / rect.height,
                          event.pressure);
  };
  listen(canvas, 'pointerdown', event => {
    if (event.pointerType === 'touch') {
      event.preventDefault();
      if (event.isTrusted) canvas.setPointerCapture(event.pointerId);
      touch(event, 0);
    }
    (state.textInput ? input : canvas).focus({preventScroll : true});
  });
  listen(canvas, 'pointermove', event => touch(event, 1));
  listen(canvas, 'pointerup', event => touch(event, 2));
  listen(canvas, 'pointercancel', event => touch(event, 3));
  listen(canvas, 'lostpointercapture', event => touch(event, 3));
  listen(document, 'focusin', event => {
    if (isWindowInput(event.target)) Module._love_web_focus(1);
  });
  listen(document, 'focusout', event => {
    if (isWindowInput(event.target) && !isWindowInput(event.relatedTarget)) {
      Module._love_web_focus(0);
    }
  });
  listen(window, 'blur', () => Module._love_web_focus(0));
  listen(window, 'focus', () => {
    if (isWindowInput(document.activeElement)) Module._love_web_focus(1);
  });
  listen(canvas, 'contextmenu', event => event.preventDefault());
  listen(
      input, 'input', event => {
        if (event.isComposing) {
          return;
        }
        if (input.value) {
          withStackSave(
              () => { Module._love_web_text(stringToUTF8OnStack(input.value)); });
          input.value = "";
        }
      });
  document.body.append(canvas, input);
  state.previousTitle = document.title;
  document.title = UTF8ToString(title);
  Module.zxLoveWindow = state;
  return 1;
});
// clang-format on

// clang-format off
EM_JS(void, destroy_canvas, (), {
  const state = Module.zxLoveWindow;
  if (!state) {
    return;
  }
  for (const[target, name, handler] of state.listeners) {
    target.removeEventListener(name, handler);
  }
  state.canvas.remove();
  Module.zxLoveCanvas = state.canvas;
  state.input.remove();
  document.title = state.previousTitle;
  delete Module.zxLoveWindow;
});
// clang-format on

// clang-format off
EM_JS(int, input_focused, (), {
  const state = Module.zxLoveWindow;
  return !!state && document.hasFocus() &&
         (document.activeElement === state.canvas ||
                                      document.activeElement === state.input);
});
// clang-format on

// clang-format off
EM_JS(int, text_input_enabled, (), { return !!Module.zxLoveWindow ?.textInput; });
// clang-format on

// clang-format off
EM_JS(void, point_in_canvas, (double x, double y, double *point), {
  const canvas = Module.zxLoveWindow.canvas;
  const rect = canvas.getBoundingClientRect();
  HEAPF64[point / 8] = (x - rect.left) * canvas.width / rect.width;
  HEAPF64[point / 8 + 1] = (y - rect.top) * canvas.height / rect.height;
});
// clang-format on

static const char *scan_name(const char *code, char out[32]) {
  if (!strncmp(code, "Key", 3) && strlen(code) == 4) {
    out[0] = (char)tolower((unsigned char)code[3]);
    out[1] = 0;
    return out;
  }
  if (!strncmp(code, "Digit", 5) && strlen(code) == 6) {
    out[0] = code[5];
    out[1] = 0;
    return out;
  }

  static const struct {
    const char *code, *name;
  } names[] = {{"ArrowUp", "up"},
               {"ArrowDown", "down"},
               {"ArrowLeft", "left"},
               {"ArrowRight", "right"},
               {"Enter", "return"},
               {"Escape", "escape"},
               {"Space", "space"},
               {"Backspace", "backspace"},
               {"Tab", "tab"},
               {"Delete", "delete"},
               {"Insert", "insert"},
               {"Home", "home"},
               {"End", "end"},
               {"PageUp", "pageup"},
               {"PageDown", "pagedown"},
               {"ShiftLeft", "lshift"},
               {"ShiftRight", "rshift"},
               {"ControlLeft", "lctrl"},
               {"ControlRight", "rctrl"},
               {"AltLeft", "lalt"},
               {"AltRight", "ralt"},
               {"MetaLeft", "lgui"},
               {"MetaRight", "rgui"},
               {"CapsLock", "capslock"},
               {"NumLock", "numlock"},
               {"ScrollLock", "scrolllock"},
               {"Pause", "pause"},
               {"PrintScreen", "printscreen"},
               {"ContextMenu", "application"},
               {"Minus", "-"},
               {"Equal", "="},
               {"BracketLeft", "["},
               {"BracketRight", "]"},
               {"Backslash", "\\"},
               {"Semicolon", ";"},
               {"Quote", "'"},
               {"Backquote", "`"},
               {"Comma", ","},
               {"Period", "."},
               {"Slash", "/"},
               {"NumpadEnter", "kpenter"},
               {"NumpadAdd", "kp+"},
               {"NumpadSubtract", "kp-"},
               {"NumpadMultiply", "kp*"},
               {"NumpadDivide", "kp/"},
               {"NumpadDecimal", "kp."}};

  for (size_t i = 0; i < sizeof names / sizeof *names; i++) {
    if (!strcmp(code, names[i].code)) {
      return names[i].name;
    }
  }
  if (!strncmp(code, "Numpad", 6) && strlen(code) == 7 &&
      isdigit((unsigned char)code[6])) {
    snprintf(out, 32, "kp%c", code[6]);
    return out;
  }
  if (code[0] == 'F' && atoi(code + 1) >= 1 && atoi(code + 1) <= 24) {
    snprintf(out, 32, "f%d", atoi(code + 1));
    return out;
  }
  return "unknown";
}

static void queue_key(const char *key, const char *scan, int down, int repeat) {
  WebEvent *event = queue_event(WEB_KEY);
  snprintf(event->key, sizeof event->key, "%s", key);
  snprintf(event->scancode, sizeof event->scancode, "%s", scan);
  event->values[0] = down;
  event->values[1] = repeat;
}

static bool key_event(int type, const EmscriptenKeyboardEvent *event, void *unused) {
  (void)unused;
  int down = type == EMSCRIPTEN_EVENT_KEYDOWN;
  WebKey *slot = NULL;
  char scan_buffer[32], key_buffer[32];
  const char *scan = scan_name(event->code, scan_buffer);
  for (size_t i = 0; i < sizeof keys / sizeof *keys; i++) {
    if (keys[i].down && !strcmp(keys[i].scancode, scan)) {
      slot = &keys[i];
      break;
    }
  }
  if (!input_focused() && !slot) {
    return false;
  }
  if (!slot && down) {
    for (size_t i = 0; i < sizeof keys / sizeof *keys; i++) {
      if (!keys[i].down) {
        slot = &keys[i];
        break;
      }
    }
  }
  const char *key = scan;
  if (slot && slot->down) {
    key = slot->key;
  } else if (strlen(event->key) == 1 && strncmp(scan, "kp", 2)) {
    key_buffer[0] = (char)tolower((unsigned char)event->key[0]);
    key_buffer[1] = 0;
    key = !strcmp(key_buffer, " ") ? "space" : key_buffer;
  }
  queue_key(key, scan, down, event->repeat);
  if (slot) {
    if (!slot->down) {
      snprintf(slot->key, sizeof slot->key, "%s", key);
      snprintf(slot->scancode, sizeof slot->scancode, "%s", scan);
    }
    slot->down = down;
  }
  /* The hidden textarea receives normal input and IME composition. */
  return !text_input_enabled() && !event->ctrlKey && !event->metaKey;
}

EMSCRIPTEN_KEEPALIVE void love_web_focus(int active) {
  if (!open || focused == active) {
    return;
  }
  focused = active;
  if (!focused) {
    queue_event(WEB_CANCEL_TOUCHES);
  }
  queue_event(WEB_FOCUS)->values[0] = focused;
  if (!focused) {
    for (size_t i = 0; i < sizeof keys / sizeof *keys; i++) {
      if (keys[i].down) {
        queue_key(keys[i].key, keys[i].scancode, 0, 0);
        keys[i].down = 0;
      }
    }
    for (int i = 1; i <= 5; i++) {
      if (mouse_buttons & (1u << i)) {
        WebEvent *release = queue_event(WEB_MOUSE);
        release->values[0] = pointer_x;
        release->values[1] = pointer_y;
        release->values[4] = i;
      }
    }
    mouse_buttons = 0;
  }
}

static bool mouse_event(int type, const EmscriptenMouseEvent *event, void *unused) {
  (void)unused;
  double point[2];
  int locked = browser_pointer_locked() && (pointer_grabbed || pointer_relative);
  if (locked && type == EMSCRIPTEN_EVENT_MOUSEMOVE) {
    pointer_x += event->movementX;
    pointer_y += event->movementY;
  }
  if (locked) {
    point[0] = pointer_x;
    point[1] = pointer_y;
  } else {
    point_in_canvas(event->clientX, event->clientY, point);
  }
  if (type == EMSCRIPTEN_EVENT_MOUSEENTER || type == EMSCRIPTEN_EVENT_MOUSELEAVE) {
    mouse_inside = type == EMSCRIPTEN_EVENT_MOUSEENTER;
    queue_event(WEB_MOUSE_FOCUS)->values[0] = mouse_inside;
    return false;
  }
  int button = event->button == 1 ? 3 : event->button == 2 ? 2 : event->button + 1;
  int down = type == EMSCRIPTEN_EVENT_MOUSEDOWN;
  if (type == EMSCRIPTEN_EVENT_MOUSEUP && !(mouse_buttons & (1u << button))) {
    return false;
  }
  WebEvent *queued = queue_event(WEB_MOUSE);
  queued->values[0] = pointer_x = point[0];
  queued->values[1] = pointer_y = point[1];
  queued->values[4] = type == EMSCRIPTEN_EVENT_MOUSEMOVE ? 0 : button;
  queued->values[5] = down;
  if (down) {
    mouse_buttons |= 1u << button;
  } else if (type == EMSCRIPTEN_EVENT_MOUSEUP) {
    mouse_buttons &= ~(1u << button);
  }
  return false;
}

static bool wheel_event(int type, const EmscriptenWheelEvent *event, void *unused) {
  (void)type;
  (void)unused;
  double unit = event->deltaMode == DOM_DELTA_PIXEL  ? 100
                : event->deltaMode == DOM_DELTA_LINE ? 3
                                                     : 1;
  WebEvent *queued = queue_event(WEB_WHEEL);
  queued->values[0] = -event->deltaX / unit;
  queued->values[1] = -event->deltaY / unit;
  return true;
}

static void resize(int width, int height) {
  if (width <= 0 || height <= 0 || (width == window_width && height == window_height)) {
    return;
  }
  window_width = width;
  window_height = height;
  emscripten_set_canvas_element_size(LOVE_CANVAS, width, height);
  // clang-format off
  EM_ASM(
      {
        const canvas = Module.zxLoveWindow.canvas;
        canvas.style.width = $0 + 'px';
      },
      width, height);
  // clang-format on
  WebEvent *event = queue_event(WEB_RESIZE);
  event->values[0] = width;
  event->values[1] = height;
}

// clang-format off
EM_JS(int, viewport_width, (), { return innerWidth; });
EM_JS(int, viewport_height, (), { return innerHeight; });
// clang-format on

static bool resize_event(int type, const EmscriptenUiEvent *event, void *unused) {
  (void)type;
  (void)event;
  (void)unused;
  if (love_settings.resizable || love_window_fullscreen()) {
    resize(viewport_width(), viewport_height());
  }
  return false;
}

int love_window_set_fullscreen(int enabled) {
  if (enabled && love_settings.fullscreen_exclusive) {
    return 0;
  }
  if (enabled && love_window_fullscreen()) {
    return 1;
  }
  /* A browser enters fullscreen later. A game that leaves before then leaves at once
   * when it has entered: see the fullscreenchange listener. */
  // clang-format off
  EM_ASM({
    const state = Module.zxLoveWindow;
    if (state && ($0 || state.fullscreen)) {
      state.fullscreen = !!$0;
    }
  }, enabled);
  // clang-format on
  EMSCRIPTEN_RESULT result = enabled ? emscripten_request_fullscreen(LOVE_CANVAS, true)
                                     : emscripten_exit_fullscreen();
  return result == EMSCRIPTEN_RESULT_SUCCESS || result == EMSCRIPTEN_RESULT_DEFERRED;
}

int love_window_fullscreen(void) {
  // clang-format off
  return EM_ASM_INT(
      { return document.fullscreenElement === Module.zxLoveWindow ?.canvas; });
  // clang-format on
}

int love_window_open(const LoveSettings *settings) {
  if (open) {
    return 1;
  }
  window_width = settings->width > 0 ? settings->width : 800;
  window_height = settings->height > 0 ? settings->height : 600;
  if (!create_canvas(window_width, window_height, settings->title)) {
    return 0;
  }
  EmscriptenWebGLContextAttributes attributes;
  emscripten_webgl_init_context_attributes(&attributes);
  attributes.majorVersion = 2;
  attributes.alpha = false;
  attributes.depth = true;
  attributes.stencil = true;
  attributes.antialias = settings->msaa > 0;
  if (!context) {
    context = emscripten_webgl_create_context(LOVE_CANVAS, &attributes);
  }
  if (context <= 0 ||
      emscripten_webgl_make_context_current(context) != EMSCRIPTEN_RESULT_SUCCESS) {
    if (context > 0) {
      emscripten_webgl_destroy_context(context);
    }
    context = 0;
    destroy_canvas();
    return 0;
  }
  open = 1;
  emscripten_set_keydown_callback(EMSCRIPTEN_EVENT_TARGET_DOCUMENT, NULL, false,
                                  key_event);
  emscripten_set_keyup_callback(EMSCRIPTEN_EVENT_TARGET_DOCUMENT, NULL, false,
                                key_event);
  emscripten_set_mousedown_callback(LOVE_CANVAS, NULL, false, mouse_event);
  emscripten_set_mouseup_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, NULL, false,
                                  mouse_event);
  emscripten_set_mousemove_callback(LOVE_CANVAS, NULL, false, mouse_event);
  emscripten_set_mouseenter_callback(LOVE_CANVAS, NULL, false, mouse_event);
  emscripten_set_mouseleave_callback(LOVE_CANVAS, NULL, false, mouse_event);
  emscripten_set_wheel_callback(LOVE_CANVAS, NULL, false, wheel_event);
  emscripten_set_resize_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, NULL, false,
                                 resize_event);
  if (settings->fullscreen) {
    love_window_set_fullscreen(1);
  }
  return 1;
}

void love_window_close(void) {
  if (!open) {
    return;
  }
  open = 0;
  love_platform_set_state(WINDOW_SLEEP, 1);
  emscripten_set_keydown_callback(EMSCRIPTEN_EVENT_TARGET_DOCUMENT, NULL, false, NULL);
  emscripten_set_keyup_callback(EMSCRIPTEN_EVENT_TARGET_DOCUMENT, NULL, false, NULL);
  emscripten_set_mousedown_callback(LOVE_CANVAS, NULL, false, NULL);
  emscripten_set_mouseup_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, NULL, false, NULL);
  emscripten_set_mousemove_callback(LOVE_CANVAS, NULL, false, NULL);
  emscripten_set_mouseenter_callback(LOVE_CANVAS, NULL, false, NULL);
  emscripten_set_mouseleave_callback(LOVE_CANVAS, NULL, false, NULL);
  emscripten_set_wheel_callback(LOVE_CANVAS, NULL, false, NULL);
  emscripten_set_resize_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, NULL, false, NULL);
  if (love_window_fullscreen()) {
    emscripten_exit_fullscreen();
  }
  destroy_canvas();
  while (first_event) {
    WebEvent *event = first_event;
    first_event = event->next;
    free(event->text);
    free(event->bytes);
    free(event);
  }
  last_event = NULL;
  love_key_clear();
  memset(keys, 0, sizeof keys);
  for (int i = 1; i <= 5; i++) {
    love_mouse_set_button(i, 0);
  }
  mouse_buttons = 0;
  pumped_mouse_buttons = 0;
  mouse_finger = -1;
  memset(love_touches, 0, sizeof love_touches);
  focused = mouse_inside = 0;
  love_booted = 0;
}

/* The runtime guard owns final destruction, including a closed window. */
void love_window_dispose(void) {
  love_window_close();
  if (context) {
    emscripten_webgl_destroy_context(context);
    context = 0;
  }
  // clang-format off
  EM_ASM({ delete Module.zxLoveCanvas; });
  // clang-format on
}

int love_window_is_open(void) {
  return open;
}

int love_window_has_focus(void) {
  return focused;
}

void love_window_present(void) { /* The browser presents after the RAF callback. */
}

void love_window_size(int *width, int *height) {
  *width = window_width;
  *height = window_height;
}

void love_window_set_title(const char *title) {
  // clang-format off
  EM_ASM(
      {
        if (Module.zxLoveWindow) {
          document.title = UTF8ToString($0);
        }
      },
      title);
  // clang-format on
}

void love_window_set_size(int width, int height, const LoveSettings *settings) {
  resize(width, height);
  if (settings->fullscreen != love_window_fullscreen()) {
    love_window_set_fullscreen(settings->fullscreen);
  }
}

void love_window_desktop_size(int *width, int *height) {
  // clang-format off
  *width = EM_ASM_INT({ return screen.width; });
  // clang-format on
  // clang-format off
  *height = EM_ASM_INT({ return screen.height; });
  // clang-format on
}

// clang-format off
EM_JS(int, browser_orientation, (), {
  return [null, 'landscape-primary', 'landscape-secondary', 'portrait-primary',
          'portrait-secondary'].indexOf(screen.orientation?.type);
});

EM_JS(int, browser_geometry, (int *x, int *y), {
  HEAP32[x / 4] = window.screenX;
  HEAP32[y / 4] = window.screenY;
  return 0;
});

EM_JS(int, browser_visible, (), {
  return !!Module.zxLoveWindow?.canvas.isConnected && document.visibilityState === 'visible';
});

EM_JS(int, browser_sleep_enabled, (), {
  return !Module.zxLoveWindow?.wakeLock || Module.zxLoveWindow.wakeLock.released;
});

EM_JS(int, browser_set_sleep, (int allow), {
  const state = Module.zxLoveWindow;
  if (!state || !navigator.wakeLock) return allow;
  if (allow) {
    state.keepAwake = false;
    state.wakeLock?.release().catch(() => {});
    return 1;
  }
  state.keepAwake = true;
  if (!state.requestWakeLock) {
    state.requestWakeLock = async () => {
      if (!state.keepAwake || document.visibilityState !== 'visible' ||
          (state.wakeLock && !state.wakeLock.released)) return;
      try {
        const lock = await navigator.wakeLock.request('screen');
        if (state.keepAwake) state.wakeLock = lock;
        else await lock.release();
      } catch (_) {}
    };
    document.addEventListener('visibilitychange', state.requestWakeLock);
    state.listeners.push([document, 'visibilitychange', state.requestWakeLock]);
  }
  state.requestWakeLock();
  return 1;
});

EM_JS(int, browser_attention, (int continuous), {
  if (!document.hidden || !globalThis.Notification || Notification.permission !== 'granted') return 0;
  try {
    new Notification(document.title, {requireInteraction: !!continuous});
    return 1;
  } catch (_) { return 0; }
});

EM_JS(int, browser_set_rgba, (const unsigned char *pixels, int width, int height,
                             int cursor, int x, int y), {
  const state = Module.zxLoveWindow;
  if (!state) return 0;
  const canvas = document.createElement('canvas');
  canvas.width = width;
  canvas.height = height;
  const rgba = new Uint8ClampedArray(HEAPU8.subarray(pixels, pixels + width * height * 4));
  canvas.getContext('2d').putImageData(new ImageData(rgba, width, height), 0, 0);
  const url = canvas.toDataURL();
  if (cursor) {
    state.cursor = 'url(' + url + ') ' + x + ' ' + y + ', auto';
    if (state.cursorVisible) state.canvas.style.cursor = state.cursor;
  } else {
    if (!state.icon) {
      state.icon = document.createElement('link');
      state.icon.rel = 'icon';
      document.head.append(state.icon);
    }
    state.icon.href = url;
  }
  return 1;
});

#ifndef LOVE_CANNOT_WAIT
EM_ASYNC_JS(int, browser_message, (const char *title, const char *message,
    const char *const *buttons, int count, int enter, int escape, int kind, int attached), {
  const dialog = document.createElement('dialog');
  dialog.dataset.loveMessageBox = ['info', 'warning', 'error'][kind];
  dialog.style.cssText = 'max-width:min(36rem,85vw);border:1px solid #6b7280;border-radius:8px;padding:1.25rem;';
  dialog.style.borderTop = '4px solid ' + ['#2563eb', '#ca8a04', '#dc2626'][kind];
  const heading = document.createElement('strong');
  heading.textContent = UTF8ToString(title);
  const text = document.createElement('p');
  text.style.whiteSpace = 'pre-wrap';
  text.textContent = UTF8ToString(message);
  const actions = document.createElement('div');
  actions.style.cssText = 'display:flex;justify-content:flex-end;gap:0.5rem;flex-wrap:wrap;';
  for (let i = 0; i < count; i++) {
    const button = document.createElement('button');
    button.textContent = UTF8ToString(HEAPU32[buttons / 4 + i]);
    button.addEventListener('click', () => dialog.close(String(i)));
    button.autofocus = i === enter;
    actions.append(button);
  }
  dialog.append(heading, text, actions);
  dialog.addEventListener('cancel', event => {
    event.preventDefault();
    if (escape >= 0) dialog.close(String(escape));
  });
  dialog.addEventListener('keydown', event => {
    if (event.key === 'Enter' && event.target.tagName !== 'BUTTON' && enter >= 0) {
      dialog.close(String(enter));
    }
  });
  const target = attached ? document.fullscreenElement || document.body : document.body;
  target.append(dialog);
  const result = await new Promise(resolve => {
    dialog.addEventListener('close', () => resolve(dialog.returnValue === "" ? -1 : Number(dialog.returnValue)), {once: true});
    try { dialog.showModal(); } catch (_) { resolve(-1); }
  });
  dialog.remove();
  return result;
});
#endif
// clang-format on

int love_platform_display_count(void) {
  return 1;
}

int love_platform_display(int index, LoveDisplay *out) {
  if (index) {
    return 0;
  }
  love_window_desktop_size(&out->width, &out->height);
  int orientation = browser_orientation();
  out->orientation = orientation < 0 ? DISPLAY_UNKNOWN : orientation;
  snprintf(out->name, sizeof out->name, "Screen");
  return 1;
}

int love_platform_modes(int index, LoveDisplayMode **out) {
  LoveDisplayMode *mode = malloc(sizeof *mode);
  if (index || !mode) {
    free(mode);
    return 0;
  }
  love_window_desktop_size(&mode->width, &mode->height);
  *out = mode;
  return 1;
}

int love_platform_get_state(int state) {
  switch (state) {
  case WINDOW_MOUSE_FOCUS:
    return open && mouse_inside;
  case WINDOW_VISIBLE:
    return open && browser_visible();
  case WINDOW_MAXIMIZED:
    return love_window_fullscreen();
  case WINDOW_SLEEP_ENABLED:
    return browser_sleep_enabled();
  default:
    return 0;
  }
}

int love_platform_set_state(int action, int value) {
  switch (action) {
  case WINDOW_MAXIMIZE:
    return love_window_set_fullscreen(1);
  case WINDOW_RESTORE:
    return love_window_set_fullscreen(0);
  case WINDOW_ATTENTION:
    return browser_attention(value);
  case WINDOW_SLEEP:
    return browser_set_sleep(value);
  case WINDOW_VSYNC:
    if (value == 0 || value == 1) {
      love_browser_set_vsync(value);
      return 1;
    }
    return 0;
  default:
    return 0;
  }
}

int love_platform_get_position(int *x, int *y) {
  return browser_geometry(x, y);
}

void love_platform_move(int x, int y, int index) {
  if (!index) {
    EM_ASM(
        {
          if (window.opener) {
            window.moveTo($0, $1);
          }
        },
        x, y);
  }
}

int love_platform_warp(int x, int y) {
  (void)x;
  (void)y;
  return 0;
}

int love_platform_icon(const LoveImageData *data) {
  return browser_set_rgba(data->pixels, data->width, data->height, 0, 0, 0);
}

int love_platform_cursor(const LoveImageData *data, int x, int y) {
  if (data->width > 128 || data->height > 128) {
    return 0;
  }
  return browser_set_rgba(data->pixels, data->width, data->height, 1, x, y);
}

int love_platform_message(const char *title, const char *message,
                          const char *const *buttons, int count, int enter, int escape,
                          int kind, int attached) {
#ifdef LOVE_CANNOT_WAIT
  (void)title, (void)message, (void)buttons, (void)count;
  (void)enter, (void)escape, (void)kind, (void)attached;
  love_cannot_wait("love.window.showMessageBox");
#else
  return browser_message(title, message, buttons, count, enter, escape, kind, attached);
#endif
}

void love_window_text_input(int enabled) {
  // clang-format off
  EM_ASM(
      {
        const state = Module.zxLoveWindow;
        if (!state) {
          return;
        }
        state.textInput = !!$0;
        if (document.activeElement === state.canvas ||
                                        document.activeElement === state.input) {
          (state.textInput ? state.input : state.canvas).focus({preventScroll : true});
        }
      },
      enabled);
  // clang-format on
}

void love_window_set_cursor(int system) {
  static const char *const cursors[] = {"default",     "text",        "wait",
                                        "crosshair",   "progress",    "nwse-resize",
                                        "nesw-resize", "ew-resize",   "ns-resize",
                                        "move",        "not-allowed", "pointer"};
  const char *cursor = system >= 0 && system < (int)(sizeof cursors / sizeof *cursors)
                           ? cursors[system]
                           : "default";
  // clang-format off
  EM_ASM(
      {
        const state = Module.zxLoveWindow;
        if (!state) {
          return;
        }
        state.cursor = UTF8ToString($0);
        state.canvas.style.cursor = state.cursorVisible ? state.cursor : 'none';
      },
      cursor);
  // clang-format on
}

void love_window_cursor_visible(int visible) {
  // clang-format off
  EM_ASM(
      {
        const state = Module.zxLoveWindow;
        if (!state) {
          return;
        }
        state.cursorVisible = !!$0;
        state.canvas.style.cursor = state.cursorVisible ? state.cursor : 'none';
      },
      visible);
  // clang-format on
}

static void touch_mouse_event(ZxRuntime *r, int phase, double x, double y, double dx,
                              double dy) {
  ZxValue values[] = {zx_number(x), zx_number(y), zx_number(1), zx_boolean(1),
                      zx_number(phase != TOUCH_CANCEL)};
  const char *name = "mousereleased";
  if (phase == TOUCH_MOVE) {
    values[2] = zx_number(dx);
    values[3] = zx_number(dy);
    values[4] = zx_boolean(1);
    name = "mousemoved";
  } else {
    int down = phase == TOUCH_PRESS;
    love_mouse_set_button(1, down || (pumped_mouse_buttons & (1u << 1)));
    if (down) {
      name = "mousepressed";
    }
  }
  love_mouse_set_position(x, y);
  love_event_push(r, name, values, 5);
}

static void touch_event(ZxRuntime *r, int phase, int32_t id, double x, double y,
                        double pressure) {
  if (phase == TOUCH_PRESS) {
    if (love_touch_begin(id, x, y)) {
      love_touch_event(r, "touchpressed", id, x, y, 0, 0, pressure);
      if (mouse_finger < 0) {
        mouse_finger = id;
        touch_mouse_event(r, phase, x, y, 0, 0);
      }
    }
    return;
  }
  LoveTouch *touch = love_touch_find(id);
  if (!touch) {
    return;
  }
  if (phase == TOUCH_CANCEL) {
    x = touch->x;
    y = touch->y;
  }
  double dx = x - touch->x, dy = y - touch->y;
  if (phase == TOUCH_MOVE) {
    touch->x = x;
    touch->y = y;
    love_touch_event(r, "touchmoved", id, x, y, dx, dy, pressure);
  } else {
    touch->used = 0;
    love_touch_event(r, "touchreleased", id, x, y, dx, dy, 0);
  }
  if (id == mouse_finger) {
    touch_mouse_event(r, phase, x, y, dx, dy);
    if (phase != TOUCH_MOVE) {
      mouse_finger = -1;
    }
  }
}

void love_window_pump(ZxRuntime *r) {
  while (first_event) {
    WebEvent *event = first_event;
    first_event = event->next;
    if (!first_event) {
      last_event = NULL;
    }
    ZxValue values[6];
    const char *name = NULL;
    size_t count = 0;
    switch (event->type) {
    case WEB_KEY:
      love_key_set(event->key, event->scancode, (int)event->values[0]);
      values[0] = love_text(r, event->key);
      values[1] = love_text(r, event->scancode);
      values[2] = zx_boolean(event->values[1]);
      name = event->values[0] ? "keypressed" : "keyreleased";
      count = event->values[0] ? 3 : 2;
      break;
    case WEB_MOUSE:
      values[0] = zx_number(event->values[0]);
      values[1] = zx_number(event->values[1]);
      if (event->values[4]) {
        int button = (int)event->values[4], down = (int)event->values[5];
        if (down) {
          pumped_mouse_buttons |= 1u << button;
        } else {
          pumped_mouse_buttons &= ~(1u << button);
        }
        love_mouse_set_button(button, down || (button == 1 && mouse_finger >= 0));
        values[2] = zx_number(event->values[4]);
        values[3] = zx_boolean(0);
        values[4] = zx_number(1);
        name = event->values[5] ? "mousepressed" : "mousereleased";
        count = 5;
      } else {
        values[2] = zx_number(event->values[0] - love_mouse_x());
        values[3] = zx_number(event->values[1] - love_mouse_y());
        values[4] = zx_boolean(0);
        name = "mousemoved";
        count = 5;
      }
      love_mouse_set_position(event->values[0], event->values[1]);
      break;
    case WEB_WHEEL:
      values[0] = zx_number(event->values[0]);
      values[1] = zx_number(event->values[1]);
      name = "wheelmoved";
      count = 2;
      break;
    case WEB_FOCUS:
    case WEB_MOUSE_FOCUS:
      values[0] = zx_boolean(event->values[0]);
      name = event->type == WEB_FOCUS ? "focus" : "mousefocus";
      count = 1;
      break;
    case WEB_RESIZE:
      love_graphics_resize((int)event->values[0], (int)event->values[1]);
      values[0] = zx_number(event->values[0]);
      values[1] = zx_number(event->values[1]);
      name = "resize";
      count = 2;
      break;
    case WEB_TEXT:
      values[0] = love_text(r, event->text);
      name = "textinput";
      count = 1;
      break;
    case WEB_DROP:
      love_drop_file(r, event->text, NULL, event->bytes, event->length);
      event->bytes = NULL;
      break;
    case WEB_TOUCH:
      touch_event(r, (int)event->values[0], (int32_t)event->values[1], event->values[2],
                  event->values[3], event->values[4]);
      break;
    case WEB_CANCEL_TOUCHES:
      for (int i = 0; i < LOVE_TOUCH_SLOTS; i++) {
        if (love_touches[i].used) {
          touch_event(r, TOUCH_CANCEL, love_touches[i].id, 0, 0, 0);
        }
      }
      break;
    }
    if (name) {
      love_event_push(r, name, values, count);
    }
    free(event->text);
    free(event->bytes);
    free(event);
  }
}

EM_JS_DEPS(love_web_clipboard_dependencies, "$stringToNewUTF8");

#ifndef LOVE_CANNOT_WAIT
/* Clipboard promises suspend the C caller; errors remain protected ZX errors. */
// clang-format off
EM_ASYNC_JS(int, browser_clipboard, (int write, const char *text, char **result), {
  try {
    if (!navigator.clipboard) throw Error('clipboard API is unavailable');
    if (write) {
      await navigator.clipboard.writeText(UTF8ToString(text));
    } else {
      HEAPU32[result / 4] = stringToNewUTF8(await navigator.clipboard.readText());
    }
    return 1;
  } catch (error) {
    HEAPU32[result / 4] = stringToNewUTF8(error instanceof Error ? error.message : String(error));
    return 0;
  }
});
// clang-format on

static void clipboard_error(char *error) {
  char message[1024];
  snprintf(message, sizeof message, "%s", error ? error : "clipboard operation failed");
  free(error);
  zx_error("love: %s", message);
}
#endif

void love_clipboard_write(char *text) {
#ifdef LOVE_CANNOT_WAIT
  free(text);
  love_cannot_wait("The clipboard");
#else
  char *error = NULL;
  int ok = browser_clipboard(1, text, &error);
  free(text);
  if (!ok) {
    clipboard_error(error);
  }
#endif
}

char *love_clipboard_read(void) {
#ifdef LOVE_CANNOT_WAIT
  love_cannot_wait("The clipboard");
#else
  char *error = NULL;
  /* Reads fail benignly on unfocused or blocked pages: return NULL the way
     native backends do, so boolean queries stay boolean. */
  if (!browser_clipboard(0, NULL, &error)) {
    free(error);
    return NULL;
  }
  return error;
#endif
}
