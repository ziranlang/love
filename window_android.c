#include "love.h"
#include "zx/image.h"

#include "android.h"
#include "android_native_app_glue.h"

#include <EGL/egl.h>
#include <android/asset_manager.h>
#include <android/bitmap.h>
#include <android/configuration.h>
#include <android/log.h>
#include <android/native_activity.h>
#include <errno.h>
#include <jni.h>
#include <limits.h>
#include <math.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* The Android host: a NativeActivity owns the whole screen, EGL provides the
   OpenGL ES 3 surface, the input queue feeds touch and key callbacks and game
   files read from the APK's assets. The program runs on the glue's native
   thread: zx_start initializes every module, and the entry Lua chunk ends with
   a call to love.run, so android_main runs for the whole game session. */

#define LOVE_LOG(...) __android_log_print(ANDROID_LOG_INFO, "love", __VA_ARGS__)

static struct android_app *host;
static jobject host_activity;
static jmethodID start_activity, show_text_input, clipboard_text, set_clipboard_text,
    first_picture;
static int pictured;
static AAssetManager *assets;

static EGLDisplay egl_display = EGL_NO_DISPLAY;
static EGLSurface egl_surface = EGL_NO_SURFACE;
static EGLContext egl_context = EGL_NO_CONTEXT;
static int window_width, window_height, surface_ready, open, focused = 1;

static ZxRuntime *events;
static int quit_pushed;

static void log_fail(const char *message) {
  LOVE_LOG("fatal: %s", message);
}

/* stderr reaches logcat, where adb users can read it. */

static void *log_pipe(void *state) {
  int reader = (int)(intptr_t)state;
  char line[512];
  size_t filled = 0;
  for (;;) {
    char buffer[512];
    ssize_t got = read(reader, buffer, sizeof buffer);
    if (got < 0 && errno == EINTR) {
      continue;
    }
    if (got <= 0) {
      break;
    }
    for (ssize_t i = 0; i < got; i++) {
      if (buffer[i] != '\n') {
        line[filled++] = buffer[i];
      }
      if (buffer[i] == '\n' || filled == sizeof line - 1) {
        line[filled] = 0;
        __android_log_write(ANDROID_LOG_INFO, "love", line);
        filled = 0;
      }
    }
  }
  if (filled) {
    line[filled] = 0;
    __android_log_write(ANDROID_LOG_INFO, "love", line);
  }
  close(reader);
  return NULL;
}

static void log_stderr(void) {
  int fds[2];
  if (pipe(fds)) {
    return;
  }
  pthread_t thread;
  if (pthread_create(&thread, NULL, log_pipe, (void *)(intptr_t)fds[0]) != 0) {
    close(fds[0]);
    close(fds[1]);
    return;
  }
  pthread_detach(thread);
  dup2(fds[1], STDERR_FILENO);
  close(fds[1]);
}

/* ---- JNI helpers for the activity ---- */

static JNIEnv *attached_env(void) {
  JNIEnv *env = NULL;
  JavaVM *vm = host->activity->vm;
  if ((*vm)->GetEnv(vm, (void **)&env, JNI_VERSION_1_6) == JNI_OK) {
    return env;
  }
  if ((*vm)->AttachCurrentThread(vm, &env, NULL) != JNI_OK) {
    log_fail("cannot attach the game thread to the JVM");
    exit(1);
  }
  return env;
}

static char *activity_data_path(void) {
  const char *path = host->activity->internalDataPath;
  return path && *path ? strdup(path) : NULL;
}

/* BitmapFactory supports WebP on every Android version supported by this host. */
unsigned char *love_android_decode_webp(const unsigned char *bytes, size_t length,
                                        int *width, int *height) {
  if (!host || length > INT_MAX) {
    return NULL;
  }
  JNIEnv *env = attached_env();
  if ((*env)->PushLocalFrame(env, 5) < 0) {
    (*env)->ExceptionClear(env);
    return NULL;
  }
  unsigned char *pixels = NULL;
  jclass factory = (*env)->FindClass(env, "android/graphics/BitmapFactory");
  if (!factory) {
    goto done;
  }
  jclass options_class =
      (*env)->FindClass(env, "android/graphics/BitmapFactory$Options");
  if (!options_class) {
    goto done;
  }
  jmethodID decode = (*env)->GetStaticMethodID(
      env, factory, "decodeByteArray",
      "([BIILandroid/graphics/BitmapFactory$Options;)Landroid/graphics/Bitmap;");
  if (!decode) {
    goto done;
  }
  jmethodID constructor = (*env)->GetMethodID(env, options_class, "<init>", "()V");
  if (!constructor) {
    goto done;
  }
  jfieldID premultiplied =
      (*env)->GetFieldID(env, options_class, "inPremultiplied", "Z");
  if (!premultiplied) {
    goto done;
  }
  jobject options = (*env)->NewObject(env, options_class, constructor);
  if (!options) {
    goto done;
  }
  (*env)->SetBooleanField(env, options, premultiplied, JNI_FALSE);
  jbyteArray encoded = (*env)->NewByteArray(env, (jsize)length);
  if (!encoded) {
    goto done;
  }
  (*env)->SetByteArrayRegion(env, encoded, 0, (jsize)length, (const jbyte *)bytes);
  if ((*env)->ExceptionCheck(env)) {
    goto done;
  }
  jobject bitmap = (*env)->CallStaticObjectMethod(env, factory, decode, encoded,
                                                  (jint)0, (jint)length, options);
  AndroidBitmapInfo info;
  if ((*env)->ExceptionCheck(env) || !bitmap ||
      AndroidBitmap_getInfo(env, bitmap, &info) != ANDROID_BITMAP_RESULT_SUCCESS ||
      info.format != ANDROID_BITMAP_FORMAT_RGBA_8888 || !info.width || !info.height ||
      info.width > 16383 || info.height > 16383) {
    goto done;
  }
  size_t row_bytes = (size_t)info.width * 4;
  if (info.stride < row_bytes) {
    goto done;
  }
  void *locked;
  if (AndroidBitmap_lockPixels(env, bitmap, &locked) != ANDROID_BITMAP_RESULT_SUCCESS) {
    goto done;
  }
  pixels = malloc(row_bytes * info.height);
  if (pixels) {
    const unsigned char *source = locked;
    for (size_t row = 0; row < info.height; row++) {
      memcpy(pixels + row * row_bytes, source + row * info.stride, row_bytes);
    }
    *width = (int)info.width;
    *height = (int)info.height;
  }
  AndroidBitmap_unlockPixels(env, bitmap);

done:
  if ((*env)->ExceptionCheck(env)) {
    (*env)->ExceptionClear(env);
  }
  (*env)->PopLocalFrame(env, NULL);
  return pixels;
}

/* ACTION_VIEW shows a URL in the system browser. */
int love_android_open_url(const char *url) {
  JNIEnv *env = attached_env();
  jclass uri_class = (*env)->FindClass(env, "android/net/Uri");
  jmethodID parse =
      uri_class ? (*env)->GetStaticMethodID(env, uri_class, "parse",
                                            "(Ljava/lang/String;)Landroid/net/Uri;")
                : NULL;
  jstring text = (*env)->NewStringUTF(env, url);
  jobject uri = text && parse
                    ? (*env)->CallStaticObjectMethod(env, uri_class, parse, text)
                    : NULL;
  int ok = 0;
  if (uri && !(*env)->ExceptionCheck(env)) {
    jclass intent_class = (*env)->FindClass(env, "android/content/Intent");
    jmethodID constructor =
        intent_class ? (*env)->GetMethodID(env, intent_class, "<init>",
                                           "(Ljava/lang/String;Landroid/net/Uri;)V")
                     : NULL;
    jfieldID action_field =
        intent_class ? (*env)->GetStaticFieldID(env, intent_class, "ACTION_VIEW",
                                                "Ljava/lang/String;")
                     : NULL;
    jstring action = action_field
                         ? (*env)->GetStaticObjectField(env, intent_class, action_field)
                         : NULL;
    if (constructor && action) {
      jobject intent = (*env)->NewObject(env, intent_class, constructor, action, uri);
      if (intent && !(*env)->ExceptionCheck(env)) {
        (*env)->CallVoidMethod(env, host_activity, start_activity, intent);
        if ((*env)->ExceptionCheck(env)) {
          (*env)->ExceptionClear(env);
        } else {
          ok = 1;
        }
      }
    }
  }
  if ((*env)->ExceptionCheck(env)) {
    (*env)->ExceptionClear(env);
  }
  return ok;
}

/* The on-screen keyboard and clipboard live in LoveActivity. Text the
   keyboard commits arrives on the UI thread and waits here for the pump. */

enum { TYPED_SLOTS = 64 };

/* A game in the background sleeps in its looper; see wait_for_return. */
static void wake_game(void) {
  if (host && host->looper) {
    ALooper_wake(host->looper);
  }
}

static int hidden;
static pthread_mutex_t typed_lock = PTHREAD_MUTEX_INITIALIZER;
static char *typed[TYPED_SLOTS];
static int typed_count;
static pthread_mutex_t incoming_url_lock = PTHREAD_MUTEX_INITIALIZER;
static char *incoming_url;
static size_t incoming_url_length;

JNIEXPORT void JNICALL Java_com_ziran_app_LoveActivity_nativeIncomingUrl(
    JNIEnv *env, jclass owner, jbyteArray utf8) {
  (void)owner;
  jsize length = (*env)->GetArrayLength(env, utf8);
  if (!length) {
    return;
  }
  char *url = malloc((size_t)length);
  if (!url) {
    return;
  }
  (*env)->GetByteArrayRegion(env, utf8, 0, length, (jbyte *)url);
  if ((*env)->ExceptionCheck(env)) {
    free(url);
    return;
  }
  pthread_mutex_lock(&incoming_url_lock);
  free(incoming_url);
  incoming_url = url;
  incoming_url_length = (size_t)length;
  pthread_mutex_unlock(&incoming_url_lock);
  wake_game();
}

static void deliver_incoming_url(ZxRuntime *r) {
  pthread_mutex_lock(&incoming_url_lock);
  char *url = incoming_url;
  size_t length = incoming_url_length;
  incoming_url = NULL;
  pthread_mutex_unlock(&incoming_url_lock);
  if (!url) {
    return;
  }
  ZxValue value = zx_byte_string(r, url, length);
  free(url);
  love_event_push(r, "urlopened", &value, 1);
}

JNIEXPORT void JNICALL Java_com_ziran_app_LoveActivity_nativeText(JNIEnv *env,
                                                                  jclass owner,
                                                                  jbyteArray utf8) {
  (void)owner;
  jsize length = (*env)->GetArrayLength(env, utf8);
  char *text = malloc((size_t)length + 1);
  if (!text) {
    return;
  }
  (*env)->GetByteArrayRegion(env, utf8, 0, length, (jbyte *)text);
  text[length] = 0;
  pthread_mutex_lock(&typed_lock);
  if (typed_count < TYPED_SLOTS) {
    typed[typed_count++] = text;
    text = NULL;
  }
  pthread_mutex_unlock(&typed_lock);
  free(text);
  wake_game();
}

static void deliver_typed(ZxRuntime *r) {
  pthread_mutex_lock(&typed_lock);
  int count = typed_count;
  char *pending[TYPED_SLOTS];
  memcpy(pending, typed, sizeof pending);
  typed_count = 0;
  pthread_mutex_unlock(&typed_lock);
  for (int i = 0; i < count; i++) {
    ZxValue text = zx_byte_string(r, pending[i], strlen(pending[i]));
    love_event_push(r, "textinput", &text, 1);
    free(pending[i]);
  }
}

void love_window_text_input(int keyboard) {
  if (!host_activity) {
    return;
  }
  JNIEnv *env = attached_env();
  (*env)->CallVoidMethod(env, host_activity, show_text_input, (jint)keyboard);
  if ((*env)->ExceptionCheck(env)) {
    (*env)->ExceptionClear(env);
  }
}

/* Android manages pointer confinement itself; the mouse module reports
   grab and relative mode as unsupported here. */
void love_window_mouse_constraint(int grabbed, int relative) {
  (void)grabbed;
  (void)relative;
}

char *love_clipboard_read(void) {
  if (!host_activity) {
    return NULL;
  }
  JNIEnv *env = attached_env();
  jbyteArray bytes = (*env)->CallObjectMethod(env, host_activity, clipboard_text);
  if ((*env)->ExceptionCheck(env) || !bytes) {
    (*env)->ExceptionClear(env);
    return NULL;
  }
  jsize length = (*env)->GetArrayLength(env, bytes);
  char *text = malloc((size_t)length + 1);
  if (text) {
    (*env)->GetByteArrayRegion(env, bytes, 0, length, (jbyte *)text);
    text[length] = 0;
  }
  (*env)->DeleteLocalRef(env, bytes);
  return text;
}

void love_clipboard_write(char *text) {
  if (host_activity) {
    JNIEnv *env = attached_env();
    jsize length = (jsize)strlen(text);
    jbyteArray bytes = (*env)->NewByteArray(env, length);
    if (bytes) {
      (*env)->SetByteArrayRegion(env, bytes, 0, length, (const jbyte *)text);
      (*env)->CallVoidMethod(env, host_activity, set_clipboard_text, bytes);
      (*env)->DeleteLocalRef(env, bytes);
    }
    if ((*env)->ExceptionCheck(env)) {
      (*env)->ExceptionClear(env);
    }
  }
  free(text);
}

/* APK assets: the game's read-only files. */

unsigned char *love_android_asset_read(const char *path, size_t *length) {
  if (!assets || !path[0]) {
    return NULL;
  }
  AAsset *file = AAssetManager_open(assets, path, AASSET_MODE_BUFFER);
  if (!file) {
    return NULL;
  }
  size_t size = (size_t)AAsset_getLength(file);
  unsigned char *bytes = malloc(size ? size : 1);
  if (!bytes || (size && AAsset_read(file, bytes, size) != (ssize_t)size)) {
    free(bytes);
    bytes = NULL;
  }
  AAsset_close(file);
  if (bytes && length) {
    *length = size;
  }
  return bytes;
}

int love_android_asset_info(const char *path, size_t *length) {
  if (!assets) {
    return 0;
  }
  if (!path[0]) {
    if (length) {
      *length = 0;
    }
    return 1;
  }
  AAsset *file = AAssetManager_open(assets, path, AASSET_MODE_BUFFER);
  if (file) {
    if (length) {
      *length = (size_t)AAsset_getLength(file);
    }
    AAsset_close(file);
    return 1;
  }
  AAssetDir *directory = AAssetManager_openDir(assets, path);
  int found = directory && AAssetDir_getNextFileName(directory);
  if (directory) {
    AAssetDir_close(directory);
  }
  if (found && length) {
    *length = 0;
  }
  return found;
}

char **love_android_asset_items(const char *path, size_t *count) {
  *count = 0;
  if (!assets) {
    return NULL;
  }
  AAssetDir *directory = AAssetManager_openDir(assets, path);
  if (!directory) {
    return NULL;
  }
  char **names = NULL;
  size_t size = 0;
  const char *entry;
  while ((entry = AAssetDir_getNextFileName(directory))) {
    char **grown = realloc(names, (size + 1) * sizeof *names);
    if (!grown) {
      break;
    }
    names = grown;
    names[size] = strdup(entry);
    if (!names[size]) {
      break;
    }
    size++;
  }
  AAssetDir_close(directory);
  *count = size;
  return names;
}

/* EGL surface over the ANativeWindow. */

static EGLConfig chosen_config;

static EGLConfig choose_config(const LoveSettings *settings) {
  EGLint attributes[] = {EGL_SURFACE_TYPE,
                         EGL_WINDOW_BIT,
                         EGL_RENDERABLE_TYPE,
                         EGL_OPENGL_ES3_BIT,
                         EGL_RED_SIZE,
                         8,
                         EGL_GREEN_SIZE,
                         8,
                         EGL_BLUE_SIZE,
                         8,
                         EGL_ALPHA_SIZE,
                         8,
                         EGL_DEPTH_SIZE,
                         24,
                         EGL_STENCIL_SIZE,
                         8,
                         EGL_SAMPLE_BUFFERS,
                         settings->msaa > 0 ? 1 : 0,
                         EGL_SAMPLES,
                         settings->msaa > 0 ? settings->msaa : 0,
                         EGL_NONE};
  EGLConfig config = NULL;
  EGLint count = 0;
  if (!eglChooseConfig(egl_display, attributes, &config, 1, &count) || !count) {
    EGLint plain[] = {EGL_SURFACE_TYPE,
                      EGL_WINDOW_BIT,
                      EGL_RENDERABLE_TYPE,
                      EGL_OPENGL_ES3_BIT,
                      EGL_RED_SIZE,
                      8,
                      EGL_GREEN_SIZE,
                      8,
                      EGL_BLUE_SIZE,
                      8,
                      EGL_NONE};
    if (!eglChooseConfig(egl_display, plain, &config, 1, &count) || !count) {
      return NULL;
    }
  }
  chosen_config = config;
  return config;
}

static int make_current(void) {
  return eglMakeCurrent(egl_display, egl_surface, egl_surface, egl_context);
}

/* One EGL display and context per process; the surface comes and goes with
   the activity's ANativeWindow. */
static int start_display(const LoveSettings *settings) {
  if (egl_display == EGL_NO_DISPLAY) {
    egl_display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (egl_display == EGL_NO_DISPLAY || !eglInitialize(egl_display, NULL, NULL)) {
      egl_display = EGL_NO_DISPLAY;
      return 0;
    }
  }
  if (!choose_config(settings)) {
    return 0;
  }
  if (egl_context == EGL_NO_CONTEXT) {
    EGLint attributes[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
    egl_context =
        eglCreateContext(egl_display, chosen_config, EGL_NO_CONTEXT, attributes);
    if (egl_context == EGL_NO_CONTEXT) {
      return 0;
    }
  }
  return 1;
}

/* Adopts the activity's current ANativeWindow; re-created after every pause. */
static int create_surface(void) {
  if (!host || !host->window) {
    return 0;
  }
  ANativeWindow_acquire(host->window);
  ANativeWindow_setBuffersGeometry(host->window, 0, 0, WINDOW_FORMAT_RGBA_8888);
  EGLint width = 0, height = 0;
  egl_surface = eglCreateWindowSurface(egl_display, chosen_config,
                                       (EGLNativeWindowType)host->window, NULL);
  if (egl_surface == EGL_NO_SURFACE || !make_current() ||
      !eglQuerySurface(egl_display, egl_surface, EGL_WIDTH, &width) ||
      !eglQuerySurface(egl_display, egl_surface, EGL_HEIGHT, &height)) {
    if (egl_surface != EGL_NO_SURFACE) {
      eglDestroySurface(egl_display, egl_surface);
      egl_surface = EGL_NO_SURFACE;
    }
    return 0;
  }
  eglSwapInterval(egl_display, love_settings.vsync ? 1 : 0);
  window_width = (int)width;
  window_height = (int)height;
  surface_ready = 1;
  return 1;
}

static void destroy_surface(void) {
  if (!surface_ready) {
    return;
  }
  surface_ready = 0;
  eglMakeCurrent(egl_display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
  eglDestroySurface(egl_display, egl_surface);
  egl_surface = EGL_NO_SURFACE;
  if (host && host->window) {
    ANativeWindow_release(host->window);
  }
}

/* ---- lifecycle and input, fed by the glue's looper ---- */

static void push_resize(ZxRuntime *r);

static void surface_changed(void) {
  int width = window_width, height = window_height;
  destroy_surface();
  if (!create_surface()) {
    return;
  }
  if (!open) {
    return;
  }
  if (width != window_width || height != window_height) {
    love_graphics_resize(window_width, window_height);
    if (events) {
      push_resize(events);
    }
  }
}

static void handle_cmd(struct android_app *app, int32_t cmd) {
  switch (cmd) {
  case APP_CMD_INIT_WINDOW:
    if (!surface_ready) {
      create_surface();
    }
    break;
  case APP_CMD_TERM_WINDOW:
    destroy_surface();
    break;
  case APP_CMD_WINDOW_RESIZED:
    surface_changed();
    break;
  case APP_CMD_GAINED_FOCUS:
    focused = 1;
    if (events) {
      ZxValue focus = zx_boolean(1);
      love_event_push(events, "focus", &focus, 1);
    }
    break;
  case APP_CMD_LOST_FOCUS:
    focused = 0;
    if (events) {
      ZxValue focus = zx_boolean(0);
      love_event_push(events, "focus", &focus, 1);
    }
    break;
  case APP_CMD_LOW_MEMORY:
    if (events) {
      zx_collect(events);
    }
    break;
  case APP_CMD_DESTROY:
    if (events && !quit_pushed) {
      quit_pushed = 1;
      love_event_push(events, "quit", NULL, 0);
    }
    break;
  default:
    break;
  }
  (void)app;
}

/* LÖVE's KeyConstant names for the Android keycodes a game keyboard uses. */
static const char *key_name(int32_t code) {
  switch (code) {
  case AKEYCODE_SPACE:
    return "space";
  case AKEYCODE_ENTER:
    return "return";
  case AKEYCODE_ESCAPE:
  case AKEYCODE_BACK:
    return "escape";
  case AKEYCODE_TAB:
    return "tab";
  case AKEYCODE_DEL:
    return "backspace";
  case AKEYCODE_FORWARD_DEL:
    return "delete";
  case AKEYCODE_DPAD_UP:
  case AKEYCODE_SYSTEM_NAVIGATION_UP:
    return "up";
  case AKEYCODE_DPAD_DOWN:
  case AKEYCODE_SYSTEM_NAVIGATION_DOWN:
    return "down";
  case AKEYCODE_DPAD_LEFT:
  case AKEYCODE_SYSTEM_NAVIGATION_LEFT:
    return "left";
  case AKEYCODE_DPAD_RIGHT:
  case AKEYCODE_SYSTEM_NAVIGATION_RIGHT:
    return "right";
  case AKEYCODE_SHIFT_LEFT:
    return "lshift";
  case AKEYCODE_SHIFT_RIGHT:
    return "rshift";
  case AKEYCODE_CTRL_LEFT:
    return "lctrl";
  case AKEYCODE_CTRL_RIGHT:
    return "rctrl";
  case AKEYCODE_ALT_LEFT:
    return "lalt";
  case AKEYCODE_ALT_RIGHT:
    return "ralt";
  case AKEYCODE_HOME:
    return "home";
  case AKEYCODE_MOVE_END:
    return "end";
  case AKEYCODE_PAGE_UP:
    return "pageup";
  case AKEYCODE_PAGE_DOWN:
    return "pagedown";
  case AKEYCODE_MINUS:
    return "-";
  case AKEYCODE_EQUALS:
    return "=";
  case AKEYCODE_COMMA:
    return ",";
  case AKEYCODE_PERIOD:
    return ".";
  case AKEYCODE_SLASH:
    return "/";
  case AKEYCODE_SEMICOLON:
    return ";";
  case AKEYCODE_APOSTROPHE:
    return "'";
  case AKEYCODE_LEFT_BRACKET:
    return "[";
  case AKEYCODE_RIGHT_BRACKET:
    return "]";
  case AKEYCODE_BACKSLASH:
    return "backslash";
  case AKEYCODE_GRAVE:
    return "`";
  default:
    if (code >= AKEYCODE_A && code <= AKEYCODE_Z) {
      static const char letters[][2] = {
          "a", "b", "c", "d", "e", "f", "g", "h", "i", "j", "k", "l", "m",
          "n", "o", "p", "q", "r", "s", "t", "u", "v", "w", "x", "y", "z"};
      return letters[code - AKEYCODE_A];
    }
    if (code >= AKEYCODE_0 && code <= AKEYCODE_9) {
      static const char digits[][2] = {"0", "1", "2", "3", "4", "5", "6", "7", "8", "9"};
      return digits[code - AKEYCODE_0];
    }
    return NULL;
  }
}

/* The part of the window that the on-screen keyboard and system bars leave
   visible, and the system bars' own insets, reported by LoveActivity in
   window pixels. The game draws between the bars. */
static pthread_mutex_t visible_lock = PTHREAD_MUTEX_INITIALIZER;
static int visible_area[4], visible_known, bars[2], bars_changed, inset_top;

JNIEXPORT void JNICALL Java_com_ziran_app_LoveActivity_nativeInsets(JNIEnv *env,
                                                                    jclass owner,
                                                                    jint top,
                                                                    jint bottom) {
  (void)env;
  (void)owner;
  pthread_mutex_lock(&visible_lock);
  if (bars[0] != top || bars[1] != bottom) {
    bars[0] = top;
    bars[1] = bottom;
    bars_changed = 1;
  }
  pthread_mutex_unlock(&visible_lock);
}

static void push_resize(ZxRuntime *r) {
  int width, height;
  love_graphics_size(&width, &height);
  ZxValue size[] = {zx_number(width), zx_number(height)};
  love_event_push(r, "resize", size, 2);
}

static void apply_insets(ZxRuntime *r) {
  pthread_mutex_lock(&visible_lock);
  int changed = bars_changed, top = bars[0], bottom = bars[1];
  bars_changed = 0;
  pthread_mutex_unlock(&visible_lock);
  if (changed && open) {
    inset_top = top;
    love_graphics_set_insets(top, bottom);
    if (r) {
      push_resize(r);
    }
  }
}

JNIEXPORT void JNICALL Java_com_ziran_app_LoveActivity_nativeVisibleArea(
    JNIEnv *env, jclass owner, jint left, jint top, jint right, jint bottom) {
  (void)env;
  (void)owner;
  pthread_mutex_lock(&visible_lock);
  visible_area[0] = left;
  visible_area[1] = top;
  visible_area[2] = right;
  visible_area[3] = bottom;
  visible_known = 1;
  pthread_mutex_unlock(&visible_lock);
}

/* As in LÖVE, the first finger also drives the mouse with istouch true. */
static int32_t mouse_finger = -1;

static void mouse_event(ZxRuntime *r, const char *name, float x, float y, float dx,
                        float dy) {
  love_mouse_set_position(x, y);
  if (!strcmp(name, "mousemoved")) {
    ZxValue args[] = {zx_number(x), zx_number(y), zx_number(dx), zx_number(dy),
                      zx_boolean(1)};
    love_event_push(r, name, args, 5);
    return;
  }
  love_mouse_set_button(1, !strcmp(name, "mousepressed"));
  ZxValue args[] = {zx_number(x), zx_number(y), zx_number(1), zx_boolean(1),
                    zx_number(1)};
  love_event_push(r, name, args, 5);
}

static float unit_x(float x) {
  return x / love_graphics_dpi();
}

static float unit_y(float y) {
  return (y - (float)inset_top) / love_graphics_dpi();
}

static void motion_event(ZxRuntime *r, AInputEvent *event) {
  size_t pointers = AMotionEvent_getPointerCount(event);
  int32_t action = AMotionEvent_getAction(event);
  int32_t base = action & AMOTION_EVENT_ACTION_MASK;
  int32_t index = (action & AMOTION_EVENT_ACTION_POINTER_INDEX_MASK) >>
                  AMOTION_EVENT_ACTION_POINTER_INDEX_SHIFT;
  if (base == AMOTION_EVENT_ACTION_DOWN || base == AMOTION_EVENT_ACTION_POINTER_DOWN) {
    int32_t id = AMotionEvent_getPointerId(event, (size_t)index);
    float x = unit_x(AMotionEvent_getX(event, (size_t)index));
    float y = unit_y(AMotionEvent_getY(event, (size_t)index));
    if (love_touch_begin(id, x, y)) {
      love_touch_event(r, "touchpressed", id, x, y, 0, 0,
                       AMotionEvent_getPressure(event, (size_t)index));
      if (mouse_finger < 0) {
        mouse_finger = id;
        mouse_event(r, "mousepressed", x, y, 0, 0);
      }
    }
    return;
  }
  if (base == AMOTION_EVENT_ACTION_MOVE) {
    for (size_t i = 0; i < pointers; i++) {
      int32_t id = AMotionEvent_getPointerId(event, i);
      LoveTouch *slot = love_touch_find(id);
      if (!slot) {
        continue;
      }
      float x = unit_x(AMotionEvent_getX(event, i));
      float y = unit_y(AMotionEvent_getY(event, i));
      love_touch_event(r, "touchmoved", id, x, y, x - slot->x, y - slot->y,
                       AMotionEvent_getPressure(event, i));
      if (id == mouse_finger) {
        mouse_event(r, "mousemoved", x, y, x - slot->x, y - slot->y);
      }
      slot->x = x;
      slot->y = y;
    }
    return;
  }
  if (base == AMOTION_EVENT_ACTION_UP || base == AMOTION_EVENT_ACTION_POINTER_UP ||
      base == AMOTION_EVENT_ACTION_CANCEL) {
    int32_t id = AMotionEvent_getPointerId(event, (size_t)index);
    LoveTouch *slot = love_touch_find(id);
    float x = unit_x(AMotionEvent_getX(event, (size_t)index));
    float y = unit_y(AMotionEvent_getY(event, (size_t)index));
    if (slot) {
      /* A fast drag can end before Android sends a MOVE. Deliver the final
         displacement before the mouse release so it cannot become a tap. */
      if (base != AMOTION_EVENT_ACTION_CANCEL && id == mouse_finger &&
          (x != slot->x || y != slot->y)) {
        mouse_event(r, "mousemoved", x, y, x - slot->x, y - slot->y);
      }
      love_touch_event(r, "touchreleased", id, x, y, x - slot->x, y - slot->y, 0);
    }
    if (id == mouse_finger) {
      mouse_event(r, "mousereleased", x, y, 0, 0);
      mouse_finger = -1;
    }
    if (slot) {
      slot->used = 0;
    }
  }
}

/* Returns 1 for events the game consumes; the back key maps to escape so
   games decide when to quit through love.event.quit. */
/* Keyboards attached to the device deliver key codes; Android's key map
   turns them into the typed character, which becomes love.textinput. */
static void key_text(ZxRuntime *r, int32_t code, int32_t meta) {
  static jclass key_type;
  static jmethodID make, character;
  JNIEnv *env = attached_env();
  if (!key_type) {
    jclass found = (*env)->FindClass(env, "android/view/KeyEvent");
    key_type = (*env)->NewGlobalRef(env, found);
    (*env)->DeleteLocalRef(env, found);
    make = (*env)->GetMethodID(env, key_type, "<init>", "(JJIIII)V");
    character = (*env)->GetMethodID(env, key_type, "getUnicodeChar", "(I)I");
  }
  jobject key =
      (*env)->NewObject(env, key_type, make, (jlong)0, (jlong)0,
                        (jint)AKEY_EVENT_ACTION_DOWN, (jint)code, (jint)0, (jint)meta);
  int value = key ? (*env)->CallIntMethod(env, key, character, (jint)meta) : 0;
  if ((*env)->ExceptionCheck(env)) {
    (*env)->ExceptionClear(env);
    value = 0;
  }
  (*env)->DeleteLocalRef(env, key);
  if (value < 32 || value == 127 || (value & 0x80000000) ||
      (meta & (AMETA_CTRL_ON | AMETA_ALT_ON))) {
    return;
  }
  char utf8[5];
  size_t length = 0;
  unsigned code_point = (unsigned)value;
  if (code_point < 0x80) {
    utf8[length++] = (char)code_point;
  } else if (code_point < 0x800) {
    utf8[length++] = (char)(0xc0 | (code_point >> 6));
    utf8[length++] = (char)(0x80 | (code_point & 0x3f));
  } else if (code_point < 0x10000) {
    utf8[length++] = (char)(0xe0 | (code_point >> 12));
    utf8[length++] = (char)(0x80 | ((code_point >> 6) & 0x3f));
    utf8[length++] = (char)(0x80 | (code_point & 0x3f));
  } else {
    utf8[length++] = (char)(0xf0 | (code_point >> 18));
    utf8[length++] = (char)(0x80 | ((code_point >> 12) & 0x3f));
    utf8[length++] = (char)(0x80 | ((code_point >> 6) & 0x3f));
    utf8[length++] = (char)(0x80 | (code_point & 0x3f));
  }
  ZxValue text = zx_byte_string(r, utf8, length);
  love_event_push(r, "textinput", &text, 1);
}

static int32_t handle_input(struct android_app *app, AInputEvent *event) {
  (void)app;
  if (!events) {
    return 0;
  }
  int32_t type = AInputEvent_getType(event);
  if (type == AINPUT_EVENT_TYPE_MOTION) {
    motion_event(events, event);
    return 1;
  }
  if (type != AINPUT_EVENT_TYPE_KEY) {
    return 0;
  }
  int32_t action = AKeyEvent_getAction(event);
  if (action != AKEY_EVENT_ACTION_DOWN && action != AKEY_EVENT_ACTION_UP) {
    return 0;
  }
  int32_t code = AKeyEvent_getKeyCode(event);
  const char *key = key_name(code);
  int down = action == AKEY_EVENT_ACTION_DOWN;
  if (key) {
    love_key_set(key, key, down);
    ZxValue args[] = {love_text(events, key), love_text(events, key), zx_boolean(0)};
    love_event_push(events, down ? "keypressed" : "keyreleased", args, down ? 3 : 2);
  }
  if (down) {
    key_text(events, code, AKeyEvent_getMetaState(event));
  }
  return key != NULL;
}

/* Waits up to `timeout` ms (-1: without end) for the first event. */
static int process_events(ZxRuntime *r, int timeout) {
  struct android_poll_source *source = NULL;
  int count, id = ALooper_pollOnce(timeout, NULL, &count, (void **)&source);
  int failed = id == ALOOPER_POLL_ERROR;
  while (id >= 0 && source) {
    source->process(host, source);
    source = NULL;
    id = ALooper_pollOnce(0, NULL, &count, (void **)&source);
  }
  apply_insets(r);
  deliver_typed(r);
  deliver_incoming_url(r);
  return !failed;
}

/* Another app covers the game, or the screen is off. */
static int in_background(void) {
  return open && (!host->window || host->activityState == APP_CMD_STOP);
}

static void set_hidden(ZxRuntime *r, int value) {
  hidden = value;
  ZxValue visible = zx_boolean(!value);
  love_event_push(r, "visible", &visible, 1);
  if (!value) {
    love_audio_resume(r);
  }
}

/* As in LÖVE on Android, a game in the background stops until it returns or
   an event arrives for it. Its clock leaves the pause out of the next dt. */
static void wait_for_return(ZxRuntime *r) {
  love_audio_suspend(r);
  while (in_background() && !love_event_pending(r) && !host->destroyRequested) {
    if (!process_events(r, -1)) {
      break;
    }
  }
  if (!in_background()) {
    set_hidden(r, 0);
  }
  love_timer_step();
}

void love_window_pump(ZxRuntime *r) {
  if (!host) {
    return;
  }
  events = r;
  process_events(r, 0);
  if (in_background() != hidden) {
    /* The game gets one more frame to save before it waits. */
    set_hidden(r, !hidden);
  } else if (hidden) {
    wait_for_return(r);
  }
  if (host->destroyRequested) {
    if (!quit_pushed) {
      quit_pushed = 1;
      love_event_push(r, "quit", NULL, 0);
    } else {
      /* The game refused to quit; Android is tearing the activity down. */
      log_fail("love: exiting for Android destroy");
      exit(0);
    }
  }
}

/* ---- the love window backend contract ---- */

int love_window_open(const LoveSettings *settings) {
  if (open) {
    return 1;
  }
  if (!host || !host->window) {
    log_fail("love: no Android window surface");
    return 0;
  }
  if (!start_display(settings)) {
    log_fail("love: EGL initialization failed");
    return 0;
  }
  if (!create_surface()) {
    log_fail("love: could not create the EGL window surface");
    return 0;
  }
  /* Drawing units follow the display density, 160 dpi per unit as with
     Android's density-independent pixels. */
  int32_t density = AConfiguration_getDensity(host->config);
  love_graphics_set_dpi(density > 0 && density < ACONFIGURATION_DENSITY_ANY
                            ? (float)density / ACONFIGURATION_DENSITY_MEDIUM
                            : 1);
  open = 1;
  pthread_mutex_lock(&visible_lock);
  bars_changed = 1;
  pthread_mutex_unlock(&visible_lock);
  /* Android games fill the screen between the system bars; the configured
     size gives way to that area so window_getMode reports it. */
  love_settings.width = (int)floorf((float)window_width / love_graphics_dpi());
  love_settings.height =
      (int)floorf((float)(window_height - bars[0] - bars[1]) / love_graphics_dpi());
  return 1;
}

void love_window_close(void) {
  if (!open) {
    return;
  }
  open = 0;
  destroy_surface();
  if (host && host->activity) {
    ANativeActivity_finish(host->activity);
  }
}

int love_window_is_open(void) {
  return open;
}

int love_window_has_focus(void) {
  return focused;
}

void love_window_present(void) {
  if (open && surface_ready) {
    eglSwapBuffers(egl_display, egl_surface);
    if (!pictured) {
      /* Android's start picture stays until the activity hears of this frame. */
      pictured = 1;
      JNIEnv *env = attached_env();
      (*env)->CallVoidMethod(env, host_activity, first_picture);
      if ((*env)->ExceptionCheck(env)) {
        (*env)->ExceptionClear(env);
      }
    }
  }
}

void love_window_size(int *width, int *height) {
  *width = window_width;
  *height = window_height;
}

void love_window_set_title(const char *title) {
  (void)title;
}

void love_window_set_size(int width, int height, const LoveSettings *settings) {
  (void)width;
  (void)height;
  (void)settings;
}

/* ---- love.window ---- */

LOVE_NATIVE(window_set_title) {
  (void)self;
  char *title = love_string(r, args, n, 0, NULL, "setTitle");
  snprintf(love_settings.title, sizeof love_settings.title, "%s", title);
  free(title);
  return love_nothing(r);
}

LOVE_NATIVE(window_get_title) {
  (void)self;
  (void)args;
  (void)n;
  return love_text(r, love_settings.title);
}

LOVE_NATIVE(window_get_dimensions) {
  (void)self;
  (void)args;
  (void)n;
  love_boot(r);
  int width, height;
  love_graphics_size(&width, &height);
  ZxValue values[] = {zx_number(width), zx_number(height)};
  return zlua_pack(r, values, 2);
}

LOVE_NATIVE(window_get_width) {
  (void)self;
  (void)args;
  (void)n;
  love_boot(r);
  int width, height;
  love_graphics_size(&width, &height);
  return zx_number(width);
}

LOVE_NATIVE(window_get_height) {
  (void)self;
  (void)args;
  (void)n;
  love_boot(r);
  int width, height;
  love_graphics_size(&width, &height);
  return zx_number(height);
}

LOVE_NATIVE(window_set_mode) {
  (void)self;
  (void)args;
  (void)n;
  /* Android owns the fullscreen surface; only the recorded flags update. */
  if (!love_booted) {
    if (!love_window_open(&love_settings)) {
      zx_error("love: could not open the screen");
    }
    love_graphics_start(window_width, window_height);
  }
  return zx_boolean(1);
}

LOVE_NATIVE(window_get_mode) {
  (void)self;
  (void)args;
  (void)n;
  love_boot(r);
  ZxValue flags = zlua_table(r, 0, 8);
  zlua_table_set(r, flags, love_text(r, "resizable"),
                 zx_boolean(love_settings.resizable));
  zlua_table_set(r, flags, love_text(r, "fullscreen"), zx_boolean(1));
  zlua_table_set(r, flags, love_text(r, "vsync"), zx_number(love_settings.vsync));
  zlua_table_set(r, flags, love_text(r, "msaa"), zx_number(love_settings.msaa));
  int width, height;
  love_graphics_size(&width, &height);
  ZxValue values[] = {zx_number(width), zx_number(height), flags};
  return zlua_pack(r, values, 3);
}

LOVE_NATIVE(window_set_fullscreen) {
  (void)self;
  (void)args;
  (void)n;
  return zx_boolean(1);
}

LOVE_NATIVE(window_get_fullscreen) {
  (void)self;
  (void)args;
  (void)n;
  ZxValue values[] = {zx_boolean(1), love_text(r, "desktop")};
  return zlua_pack(r, values, 2);
}

LOVE_NATIVE(window_get_desktop_dimensions) {
  (void)self;
  (void)args;
  (void)n;
  love_boot(r);
  int width, height;
  love_graphics_size(&width, &height);
  ZxValue values[] = {zx_number(width), zx_number(height)};
  return zlua_pack(r, values, 2);
}

LOVE_NATIVE(window_has_focus) {
  (void)r;
  (void)self;
  (void)args;
  (void)n;
  return zx_boolean(focused);
}

LOVE_NATIVE(window_is_open) {
  (void)r;
  (void)self;
  (void)args;
  (void)n;
  return zx_boolean(open);
}

LOVE_NATIVE(window_get_safe_area) {
  (void)self;
  (void)args;
  (void)n;
  love_boot(r);
  float dpi = love_graphics_dpi();
  int width, height;
  love_graphics_size(&width, &height);
  double left = 0, top = 0, right = width, bottom = height;
  pthread_mutex_lock(&visible_lock);
  if (visible_known) {
    left = fmax(left, visible_area[0] / dpi);
    top = fmax(top, (visible_area[1] - inset_top) / dpi);
    right = fmin(right, visible_area[2] / dpi);
    bottom = fmin(bottom, (visible_area[3] - inset_top) / dpi);
  }
  pthread_mutex_unlock(&visible_lock);
  ZxValue values[] = {zx_number(floor(left)), zx_number(floor(top)),
                      zx_number(right > left ? floor(right - left) : 0),
                      zx_number(bottom > top ? floor(bottom - top) : 0)};
  return zlua_pack(r, values, 4);
}

LOVE_NATIVE(window_get_dpi_scale) {
  (void)self;
  (void)args;
  (void)n;
  love_boot(r);
  return zx_number(love_graphics_dpi());
}

LOVE_NATIVE(window_close) {
  (void)self;
  (void)args;
  (void)n;
  love_window_close();
  return love_nothing(r);
}

LOVE_NATIVE(window_show_message_box) {
  (void)self;
  char *title = love_string(r, args, n, 0, NULL, "showMessageBox");
  char *message = love_string(r, args, n, 1, NULL, "showMessageBox");
  LOVE_LOG("%s: %s", title, message);
  free(title);
  free(message);
  return zx_boolean(1);
}

const LoveFunction love_window_functions[] = {
    {"window", "setTitle", window_set_title},
    {"window", "getTitle", window_get_title},
    {"window", "getDimensions", window_get_dimensions},
    {"window", "getWidth", window_get_width},
    {"window", "getHeight", window_get_height},
    {"window", "setMode", window_set_mode},
    {"window", "updateMode", window_set_mode},
    {"window", "getMode", window_get_mode},
    {"window", "setFullscreen", window_set_fullscreen},
    {"window", "getFullscreen", window_get_fullscreen},
    {"window", "getDesktopDimensions", window_get_desktop_dimensions},
    {"window", "hasFocus", window_has_focus},
    {"window", "isOpen", window_is_open},
    {"window", "getDPIScale", window_get_dpi_scale},
    {"window", "getSafeArea", window_get_safe_area},
    {"window", "close", window_close},
    {"window", "showMessageBox", window_show_message_box},
    {NULL, NULL, NULL}};

/* ---- the host program ---- */

#ifdef ZIRAN_PREPARE_SERVICES
/* Services that show system screens, such as the file picker, reach the
   current activity through this reference, as in ZxActivity's host. */
static jobject activity_window(void) {
  JNIEnv *env = attached_env();
  jclass type = (*env)->FindClass(env, "java/util/concurrent/atomic/AtomicReference");
  jmethodID constructor =
      type ? (*env)->GetMethodID(env, type, "<init>", "(Ljava/lang/Object;)V") : NULL;
  jobject reference =
      constructor ? (*env)->NewObject(env, type, constructor, host_activity) : NULL;
  if (!reference) {
    log_fail("love: cannot create the activity reference for services");
    exit(1);
  }
  jobject kept = (*env)->NewGlobalRef(env, reference);
  (*env)->DeleteLocalRef(env, reference);
  (*env)->DeleteLocalRef(env, type);
  return kept;
}
#endif

/* The game's files are APK assets; it has no source folder on the device. */
const char zx_app_root[] = "";

void zx_data_prepare(ZxRuntime *);
void zx_host_prepare(ZxRuntime *);
void zx_native_bind(ZxRuntime *);

/* The program is read in place from its asset until the runtime closes. */
static AAsset *program_asset;

static void release_program(const unsigned char *bytes, size_t size) {
  (void)bytes;
  (void)size;
  AAsset_close(program_asset);
  program_asset = NULL;
}

/* Each function is checked and decoded before its first call. A large game does not
   wait for all of them to start. */
static int load_program(ZxRuntime *r) {
  program_asset = AAssetManager_open(assets, "app.zx", AASSET_MODE_BUFFER);
  const unsigned char *bytes = program_asset ? AAsset_getBuffer(program_asset) : NULL;
  if (!bytes) {
    return 0;
  }
  size_t size = (size_t)AAsset_getLength(program_asset);
  r->program.mapped = bytes;
  r->program.mapped_size = size;
  r->program.release_image = release_program;
  zx_load_resident(r, bytes, size, NULL);
  return 1;
}

void android_main(struct android_app *app) {
  app->onAppCmd = handle_cmd;
  app->onInputEvent = handle_input;
  host = app;
  assets = app->activity->assetManager;
  log_stderr();

  JNIEnv *env = attached_env();
  host_activity = (*env)->NewGlobalRef(env, app->activity->clazz);
  jclass activity_class = (*env)->GetObjectClass(env, app->activity->clazz);
  start_activity = (*env)->GetMethodID(env, activity_class, "startActivity",
                                       "(Landroid/content/Intent;)V");
  show_text_input = (*env)->GetMethodID(env, activity_class, "showTextInput", "(I)V");
  clipboard_text = (*env)->GetMethodID(env, activity_class, "clipboardText", "()[B");
  set_clipboard_text =
      (*env)->GetMethodID(env, activity_class, "setClipboardText", "([B)V");
  first_picture = (*env)->GetMethodID(env, activity_class, "firstPicture", "()V");
  pictured = 0;
  if (!show_text_input || !clipboard_text || !set_clipboard_text || !first_picture) {
    log_fail("love: LoveActivity lacks text input or clipboard methods");
    exit(1);
  }
  (*env)->DeleteLocalRef(env, activity_class);

  /* The save directory is the app's internal storage. */
  char *data_path = activity_data_path();
  if (data_path) {
    setenv("XDG_DATA_HOME", data_path, 1);
    setenv("HOME", data_path, 1);
    free(data_path);
  }

  /* Android hands the surface over asynchronously; wait for it. */
  int count;
  struct android_poll_source *source = NULL;
  while (!app->window && !app->destroyRequested) {
    while (ALooper_pollOnce(-1, NULL, &count, (void **)&source) >= 0) {
      if (source) {
        source->process(app, source);
      }
      if (app->window || app->destroyRequested) {
        break;
      }
    }
  }
  if (app->destroyRequested) {
    return;
  }

  static ZxRuntime machine;
  if (!load_program(&machine)) {
    log_fail("love: the app.zx asset is missing");
    exit(1);
  }
#ifndef ZIRAN_ANDROID_RUNNER
  zx_native_bind(&machine);
#endif
  zx_host_prepare(&machine);
#ifdef ZIRAN_PREPARE_SERVICES
  ZxAndroidContext services = {attached_env(), host_activity, activity_window()};
  ZIRAN_PREPARE_SERVICES(&machine, &services);
#endif
  zx_data_prepare(&machine);
  zx_start(&machine);

  /* love.run returned: the game quits itself and the activity finishes. */
  zx_dispose(&machine);
  memset(&machine, 0, sizeof machine);
  if (!app->destroyRequested && app->activity) {
    ANativeActivity_finish(app->activity);
  }
  host = NULL;
}
