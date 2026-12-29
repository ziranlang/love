#include "window_platform.h"
#include "clipboard_x11.h"
#include "controller.h"

#include <fontconfig/fontconfig.h>
#include <glib.h>
#include <stdint.h>
#include <X11/Xutil.h>
#include <X11/Xatom.h>
#include "platform/x11/icon.h"
#include "x11_device.h"
#include <pthread.h>

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <X11/XKBlib.h>
#include <X11/Xlib.h>
#include <X11/Xcursor/Xcursor.h>
#include <X11/cursorfont.h>
#include <X11/extensions/XInput2.h>
#include <X11/extensions/Xrandr.h>
#include <X11/keysym.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static Display *display;
static Window window;
static Atom delete_atom;
#include "drop_x11.h"
static XIM input_method;
static XIC input_context;
static EGLDisplay egl_display = EGL_NO_DISPLAY;
static X11Gpu *device;
static int supports_age, swapped;
static EGLSurface egl_surface = EGL_NO_SURFACE;
static EGLContext egl_context = EGL_NO_CONTEXT;
static int window_width, window_height, focused = 1, open;
static int pointer_grabbed, pointer_relative, pointer_warping;
static int mouse_inside, visible, minimized, touch_opcode;
static int attention_requested;
static double attention_deadline;
static int saver_timeout, saver_interval, saver_blanking, saver_exposure, inhibit_sleep;
static RRCrtc exclusive_crtc;
static XRRCrtcInfo *exclusive_restore;

static void restore_exclusive(void) {
  if (!exclusive_restore) {
    return;
  }
  XRRScreenResources *resources =
      XRRGetScreenResourcesCurrent(display, DefaultRootWindow(display));
  if (resources) {
    XRRSetCrtcConfig(display, resources, exclusive_crtc, CurrentTime,
                     exclusive_restore->x, exclusive_restore->y,
                     exclusive_restore->mode, exclusive_restore->rotation,
                     exclusive_restore->outputs, exclusive_restore->noutput);
    XRRFreeScreenResources(resources);
  }
  XRRFreeCrtcInfo(exclusive_restore);
  exclusive_restore = NULL;
}

void love_window_mouse_constraint(int grabbed, int relative) {
  pointer_grabbed = grabbed;
  pointer_relative = relative;
  if (!open) {
    return;
  }
  if (grabbed || relative) {
    XGrabPointer(display, window, True,
                 PointerMotionMask | ButtonPressMask | ButtonReleaseMask, GrabModeAsync,
                 GrabModeAsync, window, None, CurrentTime);
    if (relative) {
      pointer_warping = 1;
      XWarpPointer(display, None, window, 0, 0, 0, 0, window_width / 2,
                   window_height / 2);
    }
  } else {
    XUngrabPointer(display, CurrentTime);
  }
  XFlush(display);
}

// X11's core cursor glyphs in the LÖVE system cursor order.
static const unsigned cursor_shapes[] = {
    XC_left_ptr,
    XC_xterm,
    XC_watch,
    XC_crosshair,
    XC_watch,
    XC_bottom_right_corner,
    XC_bottom_left_corner,
    XC_sb_h_double_arrow,
    XC_sb_v_double_arrow,
    XC_fleur,
    XC_X_cursor,
    XC_hand2,
};
static Cursor cursors[sizeof cursor_shapes / sizeof *cursor_shapes];

static int cursor_index = -1, cursor_visible = 1;
static Cursor hidden_cursor, custom_cursor;

static void apply_cursor(void);

void love_window_cursor_visible(int visible) {
  cursor_visible = visible;
  apply_cursor();
}

void love_window_set_cursor(int system) {
  cursor_index = system;
  if (custom_cursor) {
    XFreeCursor(display, custom_cursor);
    custom_cursor = None;
  }
  apply_cursor();
}

static void apply_cursor(void) {
  if (!open) {
    return;
  }
  if (!cursor_visible) {
    if (!hidden_cursor) {
      const char blank = 0;
      XColor color = {0};
      Pixmap mask = XCreateBitmapFromData(display, window, &blank, 1, 1);
      hidden_cursor = XCreatePixmapCursor(display, mask, mask, &color, &color, 0, 0);
      XFreePixmap(display, mask);
    }
    XDefineCursor(display, window, hidden_cursor);
  } else if (custom_cursor) {
    XDefineCursor(display, window, custom_cursor);
  } else if (cursor_index < 0) {
    XUndefineCursor(display, window);
  } else {
    if (!cursors[cursor_index]) {
      cursors[cursor_index] = XCreateFontCursor(display, cursor_shapes[cursor_index]);
    }
    XDefineCursor(display, window, cursors[cursor_index]);
  }
  XFlush(display);
}

static void size_hints(const LoveSettings *s, int width, int height) {
  XSizeHints *hints = XAllocSizeHints();
  if (!hints) {
    return;
  }
  if (s->resizable) {
    hints->flags = PMinSize;
    hints->min_width = s->min_width > 0 ? s->min_width : 1;
    hints->min_height = s->min_height > 0 ? s->min_height : 1;
  } else {
    hints->flags = PMinSize | PMaxSize;
    hints->min_width = hints->max_width = width;
    hints->min_height = hints->max_height = height;
  }
  XSetWMNormalHints(display, window, hints);
  XFree(hints);
}

static void wm_state(int operation, const char *first, const char *second) {
  XEvent event = {0};
  event.type = ClientMessage;
  event.xclient.window = window;
  event.xclient.message_type = XInternAtom(display, "_NET_WM_STATE", False);
  event.xclient.format = 32;
  event.xclient.data.l[0] = operation;
  event.xclient.data.l[1] = (long)XInternAtom(display, first, False);
  event.xclient.data.l[2] = second ? (long)XInternAtom(display, second, False) : None;
  event.xclient.data.l[3] = 1;
  XSendEvent(display, DefaultRootWindow(display), False,
             SubstructureRedirectMask | SubstructureNotifyMask, &event);
  XFlush(display);
}

static int set_urgency(int urgent) {
  XWMHints *hints = XGetWMHints(display, window);
  XWMHints empty = {0};
  XWMHints *updated = hints ? hints : &empty;
  if (urgent) {
    updated->flags |= XUrgencyHint;
  } else {
    updated->flags &= ~XUrgencyHint;
  }
  int ok = XSetWMHints(display, window, updated);
  if (hints) {
    XFree(hints);
  }
  XFlush(display);
  if (ok) {
    attention_requested = urgent;
    attention_deadline = 0;
  }
  return ok;
}

static int exclusive_mode(void);

int love_window_set_fullscreen(int enable) {
  if (!display || !window) {
    return 0;
  }
  if (enable && love_settings.fullscreen_exclusive) {
    if (!exclusive_mode()) {
      return 0;
    }
  } else {
    restore_exclusive();
  }
  wm_state(enable != 0, "_NET_WM_STATE_FULLSCREEN", NULL);
  return 1;
}

/* A window accepts only configs of its own visual. NVIDIA lists 32-bit visuals
   first when alpha is requested, while the window has the screen's default
   visual. Prefer alpha, then accept an opaque config. */
static int choose_config(EGLDisplay d, EGLint *attributes, size_t alpha, EGLint visual,
                         EGLConfig *config) {
  for (attributes[alpha] = 8;; attributes[alpha] = 0) {
    EGLConfig configs[256];
    EGLint count = 0;
    if (!eglChooseConfig(d, attributes, configs, 256, &count)) {
      return 0;
    }
    for (EGLint i = 0; i < count; i++) {
      EGLint id = 0;
      if (eglGetConfigAttrib(d, configs[i], EGL_NATIVE_VISUAL_ID, &id) &&
          id == visual) {
        *config = configs[i];
        return 1;
      }
    }
    if (!attributes[alpha]) {
      return 0;
    }
  }
}

/* EGL creation can overlap controller discovery. This is the only thread
   using the X11 connection until the join. The context is never current on
   the setup thread, so the first binding and all drawing stay on the game
   thread. */
static void *initialize_display(void *argument) {
  int samples = *(const int *)argument;
  EGLDisplay d = eglGetDisplay((EGLNativeDisplayType)display);
  if (d == EGL_NO_DISPLAY || !eglInitialize(d, NULL, NULL)) {
    return EGL_NO_DISPLAY;
  }
  if (!eglBindAPI(EGL_OPENGL_ES_API)) {
    eglTerminate(d);
    return EGL_NO_DISPLAY;
  }
  EGLint config_attributes[] = {EGL_SURFACE_TYPE,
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
                                samples > 0 ? 1 : 0,
                                EGL_SAMPLES,
                                samples > 0 ? samples : 0,
                                EGL_NONE};
  EGLConfig config;
  EGLint visual =
      (EGLint)XVisualIDFromVisual(DefaultVisual(display, DefaultScreen(display)));
  if (!choose_config(d, config_attributes, 11, visual, &config)) {
    eglTerminate(d);
    return EGL_NO_DISPLAY;
  }
  egl_surface = eglCreateWindowSurface(d, config, (EGLNativeWindowType)window, NULL);
  EGLint context_attributes[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
  egl_context = eglCreateContext(d, config, EGL_NO_CONTEXT, context_attributes);
  if (egl_surface == EGL_NO_SURFACE || egl_context == EGL_NO_CONTEXT) {
    if (egl_surface != EGL_NO_SURFACE) {
      eglDestroySurface(d, egl_surface);
    }
    if (egl_context != EGL_NO_CONTEXT) {
      eglDestroyContext(d, egl_context);
    }
    eglTerminate(d);
    return EGL_NO_DISPLAY;
  }
  return d;
}

int love_window_open(const LoveSettings *s) {
  if (open) {
    return 1;
  }
  display = XOpenDisplay(NULL);
  if (!display) {
    return 0;
  }
  int screen = DefaultScreen(display);
  window_width = s->width > 0 ? s->width : 800;
  window_height = s->height > 0 ? s->height : 600;
  XSetWindowAttributes attributes = {0};
  attributes.event_mask = KeyPressMask | KeyReleaseMask | ButtonPressMask |
                          ButtonReleaseMask | PointerMotionMask | StructureNotifyMask |
                          FocusChangeMask | ExposureMask | EnterWindowMask |
                          LeaveWindowMask | PropertyChangeMask;
  attributes.background_pixel = BlackPixel(display, screen);
  int x = 0, y = 0;
  if (s->centered) {
    x = (DisplayWidth(display, screen) - window_width) / 2;
    y = (DisplayHeight(display, screen) - window_height) / 2;
  }
  window =
      XCreateWindow(display, RootWindow(display, screen), x, y, (unsigned)window_width,
                    (unsigned)window_height, 0, CopyFromParent, InputOutput,
                    CopyFromParent, CWEventMask | CWBackPixel, &attributes);
  window_identity(display, window, NULL);
  int event, error;
  if (XQueryExtension(display, "XInputExtension", &touch_opcode, &event, &error)) {
    int major = 2, minor = 2;
    if (XIQueryVersion(display, &major, &minor) == Success &&
        (major > 2 || (major == 2 && minor >= 2))) {
      unsigned char mask[XIMaskLen(XI_LASTEVENT)] = {0};
      XISetMask(mask, XI_TouchBegin);
      XISetMask(mask, XI_TouchUpdate);
      XISetMask(mask, XI_TouchEnd);
      XIEventMask events = {XIAllMasterDevices, sizeof mask, mask};
      XISelectEvents(display, window, &events, 1);
    }
  }
  unsigned long pid = (unsigned long)getpid();
  XChangeProperty(display, window, XInternAtom(display, "_NET_WM_PID", False),
                  XA_CARDINAL, 32, PropModeReplace, (unsigned char *)&pid, 1);
  char hostname[256];
  if (gethostname(hostname, sizeof hostname - 1) == 0) {
    hostname[sizeof hostname - 1] = 0;
    XChangeProperty(display, window, XA_WM_CLIENT_MACHINE, XA_STRING, 8,
                    PropModeReplace, (unsigned char *)hostname, (int)strlen(hostname));
  }
  delete_atom = XInternAtom(display, "WM_DELETE_WINDOW", False);
  XSetWMProtocols(display, window, &delete_atom, 1);
  drop_init();
  size_hints(s, window_width, window_height);
  love_window_set_title(s->title);
  input_method = XOpenIM(display, NULL, NULL, NULL);
  if (input_method) {
    input_context =
        XCreateIC(input_method, XNInputStyle, XIMPreeditNothing | XIMStatusNothing,
                  XNClientWindow, window, XNFocusWindow, window, NULL);
  }
  Bool supported;
  XkbSetDetectableAutoRepeat(display, True, &supported);
  XMapWindow(display, window);
  XFlush(display);

  if (x11_device_requested()) {
    /* The provider opens another X connection and binds on the game thread. */
    XSync(display, False);
    char message[256];
    device = x11_gpu_open(DisplayString(display), window, message, sizeof message);
    if (!device) {
      zx_error("love: %s", message);
    }
    if (s->default_loop) {
      zx_controller_count();
      FcInit();
    }
  } else {
    int samples = s->msaa;
    if (s->default_loop) {
      pthread_t setup;
      if (pthread_create(&setup, NULL, initialize_display, &samples)) {
        zx_error("love: could not start EGL initialization");
      }
      /* The default loop polls SDL before its first update. Discover devices
         on the game thread, leaving event delivery to the normal frame pump. */
      zx_controller_count();
      FcInit();
      if (pthread_join(setup, &egl_display)) {
        zx_error("love: could not finish EGL initialization");
      }
    } else {
      egl_display = initialize_display(&samples);
    }
    if (egl_display == EGL_NO_DISPLAY) {
      return 0;
    }
    if (!eglBindAPI(EGL_OPENGL_ES_API) ||
        !eglMakeCurrent(egl_display, egl_surface, egl_surface, egl_context)) {
      eglDestroyContext(egl_display, egl_context);
      eglDestroySurface(egl_display, egl_surface);
      eglTerminate(egl_display);
      return 0;
    }
    eglSwapInterval(egl_display, s->vsync);
    const char *extensions = eglQueryString(egl_display, EGL_EXTENSIONS);
    const char *age = extensions ? strstr(extensions, "EGL_EXT_buffer_age") : NULL;
    supports_age = age && (age == extensions || age[-1] == ' ') &&
                   (!age[strlen("EGL_EXT_buffer_age")] ||
                    age[strlen("EGL_EXT_buffer_age")] == ' ');
  }
  swapped = 0;
  open = 1;
  visible = 1;
  if (s->fullscreen && !love_window_set_fullscreen(1)) {
    love_window_close();
    return 0;
  }
  return 1;
}

void love_window_close(void) {
  if (!open) {
    return;
  }
  open = 0;
  restore_exclusive();
  love_platform_set_state(WINDOW_SLEEP, 1);
  love_clipboard_close();
  if (device) {
    x11_gpu_close(device);
    device = NULL;
  } else if (egl_display != EGL_NO_DISPLAY) {
    eglMakeCurrent(egl_display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    if (egl_context != EGL_NO_CONTEXT) {
      eglDestroyContext(egl_display, egl_context);
    }
    if (egl_surface != EGL_NO_SURFACE) {
      eglDestroySurface(egl_display, egl_surface);
    }
    eglTerminate(egl_display);
  }
  if (input_context) {
    XDestroyIC(input_context);
  }
  if (input_method) {
    XCloseIM(input_method);
  }
  XDestroyWindow(display, window);
  XCloseDisplay(display);
  memset(cursors, 0, sizeof cursors);
  hidden_cursor = custom_cursor = None;
  visible = minimized = mouse_inside = touch_opcode = 0;
  attention_requested = 0;
  attention_deadline = 0;
  memset(love_touches, 0, sizeof love_touches);
  display = NULL;
}

int love_window_is_open(void) {
  return open;
}

int love_window_has_focus(void) {
  return focused;
}

int love_window_preserved(void) {
  if (device) {
    return swapped && x11_gpu_buffer_age(device) == 1;
  }
  EGLint age = 0;
  return open && swapped && supports_age &&
         eglQuerySurface(egl_display, egl_surface, EGL_BUFFER_AGE_EXT, &age) &&
         age == 1;
}

void love_window_present(void) {
  if (device) {
    char message[256];
    GLint framebuffer;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &framebuffer);
    swapped = x11_gpu_present(device, message, sizeof message);
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    if (!swapped) {
      zx_error("love: %s", message);
    }
  } else if (open) {
    swapped = eglSwapBuffers(egl_display, egl_surface);
  }
}

void love_window_size(int *width, int *height) {
  *width = window_width;
  *height = window_height;
}

void love_window_set_title(const char *title) {
  if (!display) {
    return;
  }
  Atom name = XInternAtom(display, "_NET_WM_NAME", False);
  Atom utf8 = XInternAtom(display, "UTF8_STRING", False);
  XChangeProperty(display, window, name, utf8, 8, PropModeReplace,
                  (const unsigned char *)title, (int)strlen(title));
  XStoreName(display, window, title);
}

static void resize_graphics(int width, int height) {
  char message[256];
  if (device && !x11_gpu_size(device, width, height, message, sizeof message)) {
    zx_error("love: %s", message);
  }
  love_graphics_resize(width, height);
}

void love_window_set_size(int width, int height, const LoveSettings *s) {
  if (!open) {
    return;
  }
  size_hints(s, width, height);
  XResizeWindow(display, window, (unsigned)width, (unsigned)height);
  love_window_set_fullscreen(s->fullscreen);
  if (!device) {
    eglSwapInterval(egl_display, s->vsync);
  }
  XFlush(display);
  window_width = width;
  window_height = height;
  resize_graphics(width, height);
}

/* Keys use LÖVE's KeyConstant names; scancodes use the US layout's names. */
static const char *key_name(KeySym sym, char *buffer) {
  if ((sym >= XK_a && sym <= XK_z) || (sym >= XK_0 && sym <= XK_9)) {
    buffer[0] = (char)sym;
    buffer[1] = 0;
    return buffer;
  }
  if (sym >= XK_A && sym <= XK_Z) {
    buffer[0] = (char)(sym - XK_A + 'a');
    buffer[1] = 0;
    return buffer;
  }
  if (sym >= XK_F1 && sym <= XK_F24) {
    snprintf(buffer, 8, "f%d", (int)(sym - XK_F1 + 1));
    return buffer;
  }
  if (sym >= XK_KP_0 && sym <= XK_KP_9) {
    snprintf(buffer, 8, "kp%d", (int)(sym - XK_KP_0));
    return buffer;
  }
  switch (sym) {
  case XK_space:
    return "space";
  case XK_Return:
    return "return";
  case XK_Escape:
    return "escape";
  case XK_BackSpace:
    return "backspace";
  case XK_Tab:
  case XK_ISO_Left_Tab:
    return "tab";
  case XK_Up:
    return "up";
  case XK_Down:
    return "down";
  case XK_Left:
    return "left";
  case XK_Right:
    return "right";
  case XK_Shift_L:
    return "lshift";
  case XK_Shift_R:
    return "rshift";
  case XK_Control_L:
    return "lctrl";
  case XK_Control_R:
    return "rctrl";
  case XK_Alt_L:
    return "lalt";
  case XK_Alt_R:
  case XK_ISO_Level3_Shift:
    return "ralt";
  case XK_Super_L:
    return "lgui";
  case XK_Super_R:
    return "rgui";
  case XK_Home:
    return "home";
  case XK_End:
    return "end";
  case XK_Page_Up:
    return "pageup";
  case XK_Page_Down:
    return "pagedown";
  case XK_Insert:
    return "insert";
  case XK_Delete:
    return "delete";
  case XK_Caps_Lock:
    return "capslock";
  case XK_Num_Lock:
    return "numlock";
  case XK_Scroll_Lock:
    return "scrolllock";
  case XK_Pause:
    return "pause";
  case XK_Print:
    return "printscreen";
  case XK_Menu:
    return "menu";
  case XK_minus:
    return "-";
  case XK_equal:
    return "=";
  case XK_bracketleft:
    return "[";
  case XK_bracketright:
    return "]";
  case XK_semicolon:
    return ";";
  case XK_apostrophe:
    return "'";
  case XK_comma:
    return ",";
  case XK_period:
    return ".";
  case XK_slash:
    return "/";
  case XK_backslash:
    return "\\";
  case XK_grave:
    return "`";
  case XK_KP_Enter:
    return "kpenter";
  case XK_KP_Add:
    return "kp+";
  case XK_KP_Subtract:
    return "kp-";
  case XK_KP_Multiply:
    return "kp*";
  case XK_KP_Divide:
    return "kp/";
  case XK_KP_Decimal:
    return "kp.";
  default:
    return "unknown";
  }
}

static void key_event(ZxRuntime *r, XKeyEvent *event, int down, int repeat) {
  char key_buffer[8], scan_buffer[8];
  KeySym sym = XLookupKeysym(event, 0);
  KeySym layout = XkbKeycodeToKeysym(display, (KeyCode)event->keycode, 0, 0);
  const char *key = key_name(sym, key_buffer);
  const char *scancode = key_name(layout ? layout : sym, scan_buffer);
  love_key_set(key, scancode, down);
  ZxValue args[] = {love_text(r, key), love_text(r, scancode), zx_boolean(repeat)};
  love_event_push(r, down ? "keypressed" : "keyreleased", args, down ? 3 : 2);
  if (!down) {
    return;
  }
  char text[64];
  KeySym ignored;
  Status status = 0;
  int length = input_context
                   ? Xutf8LookupString(input_context, event, text, sizeof text - 1,
                                       &ignored, &status)
                   : XLookupString(event, text, sizeof text - 1, &ignored, NULL);
  if (length > 0 && (unsigned char)text[0] >= 32 && text[0] != 127 &&
      !(event->state & (ControlMask | Mod1Mask))) {
    ZxValue typed = zx_byte_string(r, text, (size_t)length);
    love_event_push(r, "textinput", &typed, 1);
  }
}

static int love_button(unsigned button) {
  return button == Button1   ? 1
         : button == Button3 ? 2
         : button == Button2 ? 3
                             : (int)button;
}

static double touch_pressure(const XIDeviceEvent *event, double previous) {
  int count;
  XIDeviceInfo *devices = XIQueryDevice(display, event->sourceid, &count);
  if (!devices) {
    return previous;
  }
  Atom pressure = XInternAtom(display, "Abs MT Pressure", False);
  Atom absolute = XInternAtom(display, "Abs Pressure", False);
  for (int i = 0; count && i < devices[0].num_classes; i++) {
    XIAnyClassInfo *item = devices[0].classes[i];
    if (item->type != XIValuatorClass) {
      continue;
    }
    XIValuatorClassInfo *axis = (XIValuatorClassInfo *)item;
    if ((axis->label == pressure || axis->label == absolute) && axis->max > axis->min &&
        axis->number < event->valuators.mask_len * 8 &&
        XIMaskIsSet(event->valuators.mask, axis->number)) {
      int offset = 0;
      for (int j = 0; j < axis->number; j++) {
        offset += XIMaskIsSet(event->valuators.mask, j) != 0;
      }
      previous = fmin(1, fmax(0, (event->valuators.values[offset] - axis->min) /
                                     (axis->max - axis->min)));
      break;
    }
  }
  XIFreeDeviceInfo(devices);
  return previous;
}

static void x11_touch(ZxRuntime *r, XGenericEventCookie *cookie) {
  if (cookie->extension != touch_opcode || cookie->evtype < XI_TouchBegin ||
      cookie->evtype > XI_TouchEnd || !XGetEventData(display, cookie)) {
    return;
  }
  XIDeviceEvent *event = cookie->data;
  int32_t id = event->detail;
  double x = event->event_x, y = event->event_y;
  int begin = cookie->evtype == XI_TouchBegin, end = cookie->evtype == XI_TouchEnd;
  LoveTouch *point = begin ? love_touch_begin(id, x, y) : love_touch_find(id);
  if (point) {
    double dx = x - point->x, dy = y - point->y;
    double pressure = touch_pressure(event, begin ? 1 : point->pressure);
    point->x = x;
    point->y = y;
    if (end) {
      point->used = 0;
    }
    love_touch_event(r,
                     begin ? "touchpressed"
                     : end ? "touchreleased"
                           : "touchmoved",
                     id, x, y, dx, dy, pressure);
  }
  XFreeEventData(display, cookie);
}

void love_window_pump(ZxRuntime *r) {
  if (!open) {
    return;
  }
  if (attention_deadline && love_time() >= attention_deadline) {
    set_urgency(0);
  }
  while (XPending(display)) {
    XEvent event;
    XNextEvent(display, &event);
    love_clipboard_event(&event);
    if (event.xany.window != window) {
      continue;
    }
    if (XFilterEvent(&event, None)) {
      continue;
    }
    switch (event.type) {
    case KeyPress: {
      int repeat = 0;
      key_event(r, &event.xkey, 1, repeat);
      break;
    }
    case KeyRelease: {
      if (XEventsQueued(display, QueuedAfterReading)) {
        XEvent next;
        XPeekEvent(display, &next);
        if (next.type == KeyPress && next.xkey.time == event.xkey.time &&
            next.xkey.keycode == event.xkey.keycode) {
          XNextEvent(display, &next);
          key_event(r, &next.xkey, 1, 1);
          break;
        }
      }
      key_event(r, &event.xkey, 0, 0);
      break;
    }
    case ButtonPress:
    case ButtonRelease: {
      unsigned b = event.xbutton.button;
      if (b >= 4 && b <= 7) {
        if (event.type == ButtonPress) {
          ZxValue wheel[] = {zx_number(b == 6   ? -1
                                       : b == 7 ? 1
                                                : 0),
                             zx_number(b == 4   ? 1
                                       : b == 5 ? -1
                                                : 0)};
          love_event_push(r, "wheelmoved", wheel, 2);
        }
        break;
      }
      int button = love_button(b);
      int down = event.type == ButtonPress;
      if (!pointer_relative) {
        love_mouse_set_position(event.xbutton.x, event.xbutton.y);
      }
      love_mouse_set_button(button, down);
      ZxValue args[] = {zx_number(pointer_relative ? love_mouse_x() : event.xbutton.x),
                        zx_number(pointer_relative ? love_mouse_y() : event.xbutton.y),
                        zx_number(button), zx_boolean(0), zx_number(1)};
      love_event_push(r, down ? "mousepressed" : "mousereleased", args, 5);
      break;
    }
    case MotionNotify: {
      if (pointer_relative) {
        if (pointer_warping) {
          pointer_warping = 0;
          break;
        }
        double center_x = window_width / 2, center_y = window_height / 2;
        double dx = event.xmotion.x - center_x, dy = event.xmotion.y - center_y;
        double x = love_mouse_x() + dx, y = love_mouse_y() + dy;
        pointer_warping = 1;
        XWarpPointer(display, None, window, 0, 0, 0, 0, (int)center_x, (int)center_y);
        love_mouse_set_position(x, y);
        ZxValue args[] = {zx_number(x), zx_number(y), zx_number(dx), zx_number(dy),
                          zx_boolean(0)};
        love_event_push(r, "mousemoved", args, 5);
        break;
      }
      double dx = event.xmotion.x - love_mouse_x(),
             dy = event.xmotion.y - love_mouse_y();
      love_mouse_set_position(event.xmotion.x, event.xmotion.y);
      ZxValue args[] = {zx_number(event.xmotion.x), zx_number(event.xmotion.y),
                        zx_number(dx), zx_number(dy), zx_boolean(0)};
      love_event_push(r, "mousemoved", args, 5);
      break;
    }
    case Expose:
      swapped = 0;
      break;
    case ConfigureNotify:
      swapped = 0;
      if (event.xconfigure.width != window_width ||
          event.xconfigure.height != window_height) {
        window_width = event.xconfigure.width;
        window_height = event.xconfigure.height;
        resize_graphics(window_width, window_height);
        ZxValue args[] = {zx_number(window_width), zx_number(window_height)};
        love_event_push(r, "resize", args, 2);
      }
      break;
    case FocusIn:
    case FocusOut: {
      focused = event.type == FocusIn;
      if (focused && attention_requested) {
        set_urgency(0);
      }
      if (input_context) {
        if (focused) {
          XSetICFocus(input_context);
        } else {
          XUnsetICFocus(input_context);
        }
      }
      ZxValue focus = zx_boolean(focused);
      love_event_push(r, "focus", &focus, 1);
      break;
    }
    case EnterNotify:
    case LeaveNotify: {
      if (event.xcrossing.mode == NotifyGrab) {
        break;
      }
      if (event.type == EnterNotify) {
        love_mouse_set_position(event.xcrossing.x, event.xcrossing.y);
      }
      mouse_inside = event.type == EnterNotify;
      ZxValue inside = zx_boolean(mouse_inside);
      love_event_push(r, "mousefocus", &inside, 1);
      break;
    }
    case MapNotify:
    case UnmapNotify:
      if (event.xmap.window == window) {
        swapped = 0;
        visible = event.type == MapNotify;
        minimized = !visible;
        ZxValue status = zx_boolean(visible);
        love_event_push(r, "visible", &status, 1);
      }
      break;
    case GenericEvent:
      x11_touch(r, &event.xcookie);
      break;
    case SelectionNotify:
      drop_selection(r, &event.xselection);
      break;
    case ClientMessage:
      if ((Atom)event.xclient.data.l[0] == delete_atom) {
        love_event_push(r, "quit", NULL, 0);
      } else {
        drop_message(&event.xclient);
      }
      break;
    default:
      break;
    }
  }
}

char *love_clipboard_read(void) {
  return open ? love_clipboard_get(display, window) : NULL;
}

void love_clipboard_write(char *text) {
  if (open) {
    love_clipboard_set(display, window, text);
  } else {
    free(text);
  }
}

/* X11 keyboards always deliver text input; there is no on-screen keyboard. */
void love_window_text_input(int enabled) {
  (void)enabled;
}

int love_window_fullscreen(void) {
  return love_settings.fullscreen;
}

void love_window_desktop_size(int *width, int *height) {
  int screen = DefaultScreen(display);
  *width = DisplayWidth(display, screen);
  *height = DisplayHeight(display, screen);
}

typedef struct {
  XRRScreenResources *resources;
  XRROutputInfo *output;
  XRRCrtcInfo *crtc;
} X11Display;

static void release_display(X11Display *info) {
  if (info->crtc) {
    XRRFreeCrtcInfo(info->crtc);
  }
  if (info->output) {
    XRRFreeOutputInfo(info->output);
  }
  if (info->resources) {
    XRRFreeScreenResources(info->resources);
  }
}

static int scan_displays(int index, X11Display *info) {
  if (!display) {
    return 0;
  }
  int event, error;
  if (!XRRQueryExtension(display, &event, &error)) {
    return 0;
  }
  info->resources = XRRGetScreenResourcesCurrent(display, DefaultRootWindow(display));
  if (!info->resources) {
    return 0;
  }
  int count = 0;
  for (int i = 0; i < info->resources->noutput; i++) {
    XRROutputInfo *output =
        XRRGetOutputInfo(display, info->resources, info->resources->outputs[i]);
    if (!output) {
      continue;
    }
    if (output->connection == RR_Connected && output->crtc && count++ == index) {
      info->output = output;
      info->crtc = XRRGetCrtcInfo(display, info->resources, output->crtc);
      break;
    }
    XRRFreeOutputInfo(output);
  }
  return count;
}

static int exclusive_mode(void) {
  int x, y;
  int index = love_platform_get_position(&x, &y);
  X11Display info = {0};
  scan_displays(index, &info);
  int selected = 0;
  if (info.crtc) {
    for (int i = 0; i < info.resources->nmode; i++) {
      const XRRModeInfo *mode = &info.resources->modes[i];
      if (mode->width != (unsigned)love_settings.width ||
          mode->height != (unsigned)love_settings.height) {
        continue;
      }
      int mode_available = 0;
      for (int j = 0; j < info.output->nmode; j++) {
        mode_available |= info.output->modes[j] == mode->id;
      }
      if (!mode_available) {
        continue;
      }
      selected =
          XRRSetCrtcConfig(display, info.resources, info.output->crtc, CurrentTime,
                           info.crtc->x, info.crtc->y, mode->id, info.crtc->rotation,
                           info.crtc->outputs, info.crtc->noutput) == Success;
      if (selected && !exclusive_restore) {
        exclusive_crtc = info.output->crtc;
        exclusive_restore = info.crtc;
        info.crtc = NULL;
      }
      break;
    }
  }
  release_display(&info);
  return selected;
}

int love_platform_display_count(void) {
  X11Display info = {0};
  int count = scan_displays(-1, &info);
  release_display(&info);
  return count ? count : display ? 1 : 0;
}

int love_platform_display(int index, LoveDisplay *out) {
  X11Display info = {0};
  scan_displays(index, &info);
  int found = info.crtc != NULL;
  if (found) {
    XRRCrtcInfo *crtc = info.crtc;
    out->x = crtc->x;
    out->y = crtc->y;
    out->width = crtc->width;
    out->height = crtc->height;
    int flipped = (crtc->rotation & (RR_Rotate_180 | RR_Rotate_270)) != 0;
    out->orientation = love_orientation(out->width, out->height, flipped);
    snprintf(out->name, sizeof out->name, "%.*s", info.output->nameLen,
             info.output->name);
  } else if (display && !index) {
    out->x = 0;
    out->y = 0;
    out->x = out->y = 0;
    love_window_desktop_size(&out->width, &out->height);
    out->orientation = DISPLAY_UNKNOWN;
    snprintf(out->name, sizeof out->name, "%s", DisplayString(display));
    found = 1;
  }
  release_display(&info);
  return found;
}

int love_platform_modes(int index, LoveDisplayMode **out) {
  X11Display info = {0};
  scan_displays(index, &info);
  int count = 0;
  if (info.output && info.crtc) {
    *out = calloc((size_t)info.output->nmode, sizeof **out);
    for (int i = 0; *out && i < info.resources->nmode; i++) {
      XRRModeInfo *mode = &info.resources->modes[i];
      for (int j = 0; j < info.output->nmode; j++) {
        if (info.output->modes[j] != mode->id) {
          continue;
        }
        int rotate = info.crtc->rotation & (RR_Rotate_90 | RR_Rotate_270);
        int width = rotate ? mode->height : mode->width;
        int height = rotate ? mode->width : mode->height;
        int k = 0;
        while (k < count && ((*out)[k].width != width || (*out)[k].height != height)) {
          k++;
        }
        if (k == count) {
          (*out)[count++] = (LoveDisplayMode){width, height};
        }
        break;
      }
    }
  }
  if (!info.output && !index && display && (*out = malloc(sizeof **out))) {
    love_window_desktop_size(&(*out)->width, &(*out)->height);
    count = 1;
  }
  release_display(&info);
  return count;
}

static int has_wm_state(const char *state) {
  Atom property = XInternAtom(display, "_NET_WM_STATE", False);
  Atom sought = XInternAtom(display, state, False), type;
  unsigned long count, remaining;
  unsigned char *data = NULL;
  int format, found = 0;
  if (XGetWindowProperty(display, window, property, 0, 64, False, XA_ATOM, &type,
                         &format, &count, &remaining, &data) == Success &&
      data && format == 32) {
    const Atom *states = (const Atom *)data;
    for (unsigned long i = 0; i < count; i++) {
      found |= states[i] == sought;
    }
  }
  if (data) {
    XFree(data);
  }
  return found;
}

int love_platform_get_state(int state) {
  if (state == WINDOW_SLEEP_ENABLED) {
    return !inhibit_sleep;
  }
  if (!open) {
    return 0;
  }
  switch (state) {
  case WINDOW_MOUSE_FOCUS: {
    Window root, child;
    int rx, ry, x, y;
    unsigned mask;
    return visible &&
           XQueryPointer(display, window, &root, &child, &rx, &ry, &x, &y, &mask) &&
           x >= 0 && x < window_width && y >= 0 && y < window_height;
  }
  case WINDOW_VISIBLE: {
    XWindowAttributes attr;
    return XGetWindowAttributes(display, window, &attr) && attr.map_state == IsViewable;
  }
  case WINDOW_MAXIMIZED:
    return has_wm_state("_NET_WM_STATE_MAXIMIZED_HORZ") &&
           has_wm_state("_NET_WM_STATE_MAXIMIZED_VERT");
  case WINDOW_MINIMIZED:
    return minimized || has_wm_state("_NET_WM_STATE_HIDDEN");
  default:
    return 0;
  }
}

int love_platform_set_state(int action, int value) {
  if (action == WINDOW_SLEEP && display) {
    if (!value && !inhibit_sleep) {
      XGetScreenSaver(display, &saver_timeout, &saver_interval, &saver_blanking,
                      &saver_exposure);
      XSetScreenSaver(display, 0, saver_interval, saver_blanking, saver_exposure);
      XResetScreenSaver(display);
      inhibit_sleep = 1;
    } else if (value && inhibit_sleep) {
      XSetScreenSaver(display, saver_timeout, saver_interval, saver_blanking,
                      saver_exposure);
      inhibit_sleep = 0;
    }
    XFlush(display);
    return 1;
  }
  if (!open) {
    return 0;
  }
  switch (action) {
  case WINDOW_MAXIMIZE:
  case WINDOW_RESTORE:
    wm_state(action == WINDOW_MAXIMIZE, "_NET_WM_STATE_MAXIMIZED_HORZ",
             "_NET_WM_STATE_MAXIMIZED_VERT");
    if (action == WINDOW_RESTORE) {
      XMapRaised(display, window);
      XFlush(display);
    }
    return 1;
  case WINDOW_MINIMIZE:
    return XIconifyWindow(display, window, DefaultScreen(display));
  case WINDOW_ATTENTION: {
    Window input;
    int revert;
    XGetInputFocus(display, &input, &revert);
    if (input == window) {
      return 1;
    }
    int ok = set_urgency(1);
    if (ok && !value) {
      attention_deadline = love_time() + 1;
    }
    return ok;
  }
  case WINDOW_VSYNC:
    return device ? value == 1 : value >= 0 && eglSwapInterval(egl_display, value);
  default:
    return 0;
  }
}

int love_platform_get_position(int *x, int *y) {
  if (!display || !window) {
    *x = *y = 0;
    return 0;
  }
  Window child;
  XTranslateCoordinates(display, window, DefaultRootWindow(display), 0, 0, x, y,
                        &child);
  Atom type;
  int format;
  unsigned long length, remaining;
  unsigned char *data = NULL;
  Atom extents = XInternAtom(display, "_NET_FRAME_EXTENTS", False);
  if (XGetWindowProperty(display, window, extents, 0, 4, False, XA_CARDINAL, &type,
                         &format, &length, &remaining, &data) == Success &&
      data && format == 32 && length == 4) {
    const unsigned long *borders = (const unsigned long *)data;
    *x -= (int)borders[0];
    *y -= (int)borders[2];
  }
  if (data) {
    XFree(data);
  }
  int count = love_platform_display_count();
  int index = 0;
  LoveDisplay monitor;
  for (int i = 0; i < count; i++) {
    if (love_platform_display(i, &monitor) && *x >= monitor.x && *y >= monitor.y &&
        *x < monitor.x + monitor.width && *y < monitor.y + monitor.height) {
      *x -= monitor.x;
      *y -= monitor.y;
      index = i;
      break;
    }
  }
  return index;
}

void love_platform_move(int x, int y, int index) {
  LoveDisplay monitor;
  if (open && love_platform_display(index, &monitor)) {
    XMoveWindow(display, window, monitor.x + x, monitor.y + y);
    XSync(display, False);
  }
}

int love_platform_warp(int x, int y) {
  if (!open) {
    return 0;
  }
  if (!pointer_relative) {
    XWarpPointer(display, None, window, 0, 0, 0, 0, x, y);
    XFlush(display);
  }
  return 1;
}

static unsigned long rgba_argb(const unsigned char *rgba) {
  return (unsigned long)rgba[3] << 24 | (unsigned long)rgba[0] << 16 |
         (unsigned long)rgba[1] << 8 | rgba[2];
}

int love_platform_icon(const LoveImageData *data) {
  size_t count = (size_t)data->width * data->height;
  if (!open || count > (size_t)XMaxRequestSize(display) - 16 || count > INT_MAX - 2) {
    return 0;
  }
  unsigned long *pixels = malloc((2 + count) * sizeof *pixels);
  if (!pixels) {
    return 0;
  }
  pixels[0] = data->width;
  pixels[1] = data->height;
  for (size_t i = 0; i < count; i++) {
    pixels[i + 2] = rgba_argb(data->pixels + 4 * i);
  }
  XChangeProperty(display, window, XInternAtom(display, "_NET_WM_ICON", False),
                  XA_CARDINAL, 32, PropModeReplace, (unsigned char *)pixels,
                  (int)count + 2);
  free(pixels);
  XFlush(display);
  return 1;
}

int love_platform_cursor(const LoveImageData *data, int x, int y) {
  if (!open) {
    return 0;
  }
  XcursorImage *image = XcursorImageCreate(data->width, data->height);
  if (!image) {
    return 0;
  }
  image->xhot = x;
  image->yhot = y;
  for (size_t i = 0; i < (size_t)data->width * data->height; i++) {
    const unsigned char *p = data->pixels + i * 4;
    unsigned char pm[] = {p[0] * p[3] / 255, p[1] * p[3] / 255, p[2] * p[3] / 255,
                          p[3]};
    image->pixels[i] = rgba_argb(pm);
  }
  Cursor loaded = XcursorImageLoadCursor(display, image);
  XcursorImageDestroy(image);
  if (!loaded) {
    return 0;
  }
  if (custom_cursor) {
    XFreeCursor(display, custom_cursor);
  }
  custom_cursor = loaded;
  apply_cursor();
  return 1;
}

#include "window_x11_dialog.h"
