#include "love.h"
#include "clipboard_x11.h"

#include <EGL/egl.h>
#include <X11/XKBlib.h>
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/cursorfont.h>
#include <X11/keysym.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static Display *display;
static Window window;
static Atom delete_atom;
static XIM input_method;
static XIC input_context;
static EGLDisplay egl_display = EGL_NO_DISPLAY;
static EGLSurface egl_surface = EGL_NO_SURFACE;
static EGLContext egl_context = EGL_NO_CONTEXT;
static int window_width, window_height, focused = 1, open;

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

void love_window_set_cursor(int system) {
  if (!open) {
    return;
  }
  if (system < 0) {
    XUndefineCursor(display, window);
  } else {
    if (!cursors[system]) {
      cursors[system] = XCreateFontCursor(display, cursor_shapes[system]);
    }
    XDefineCursor(display, window, cursors[system]);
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

static void fullscreen(int enable) {
  Atom state = XInternAtom(display, "_NET_WM_STATE", False);
  Atom full = XInternAtom(display, "_NET_WM_STATE_FULLSCREEN", False);
  XEvent event = {0};
  event.type = ClientMessage;
  event.xclient.window = window;
  event.xclient.message_type = state;
  event.xclient.format = 32;
  event.xclient.data.l[0] = enable ? 1 : 0;
  event.xclient.data.l[1] = (long)full;
  XSendEvent(display, DefaultRootWindow(display), False,
             SubstructureRedirectMask | SubstructureNotifyMask, &event);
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
  delete_atom = XInternAtom(display, "WM_DELETE_WINDOW", False);
  XSetWMProtocols(display, window, &delete_atom, 1);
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
  if (s->fullscreen) {
    fullscreen(1);
  }
  XFlush(display);

  egl_display = eglGetDisplay((EGLNativeDisplayType)display);
  if (egl_display == EGL_NO_DISPLAY || !eglInitialize(egl_display, NULL, NULL) ||
      !eglBindAPI(EGL_OPENGL_ES_API)) {
    return 0;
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
                                EGL_STENCIL_SIZE,
                                8,
                                EGL_SAMPLE_BUFFERS,
                                s->msaa > 0 ? 1 : 0,
                                EGL_SAMPLES,
                                s->msaa > 0 ? s->msaa : 0,
                                EGL_NONE};
  EGLConfig config;
  EGLint count = 0;
  if (!eglChooseConfig(egl_display, config_attributes, &config, 1, &count) || !count) {
    return 0;
  }
  egl_surface =
      eglCreateWindowSurface(egl_display, config, (EGLNativeWindowType)window, NULL);
  EGLint context_attributes[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
  egl_context =
      eglCreateContext(egl_display, config, EGL_NO_CONTEXT, context_attributes);
  if (egl_surface == EGL_NO_SURFACE || egl_context == EGL_NO_CONTEXT ||
      !eglMakeCurrent(egl_display, egl_surface, egl_surface, egl_context)) {
    return 0;
  }
  eglSwapInterval(egl_display, s->vsync ? 1 : 0);
  open = 1;
  return 1;
}

void love_window_close(void) {
  if (!open) {
    return;
  }
  open = 0;
  love_clipboard_close();
  if (egl_display != EGL_NO_DISPLAY) {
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
  display = NULL;
}

int love_window_is_open(void) {
  return open;
}

int love_window_has_focus(void) {
  return focused;
}

void love_window_present(void) {
  if (open) {
    eglSwapBuffers(egl_display, egl_surface);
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

void love_window_set_size(int width, int height, const LoveSettings *s) {
  if (!open) {
    return;
  }
  size_hints(s, width, height);
  XResizeWindow(display, window, (unsigned)width, (unsigned)height);
  fullscreen(s->fullscreen);
  XFlush(display);
  window_width = width;
  window_height = height;
  love_graphics_resize(width, height);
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
    ZxValue typed = zx_lua_string(r, text, (size_t)length);
    love_event_push(r, "textinput", &typed, 1);
  }
}

static int love_button(unsigned button) {
  return button == Button1   ? 1
         : button == Button3 ? 2
         : button == Button2 ? 3
                             : (int)button;
}

void love_window_pump(ZxRuntime *r) {
  if (!open) {
    return;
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
      love_mouse_set_position(event.xbutton.x, event.xbutton.y);
      love_mouse_set_button(button, down);
      ZxValue args[] = {zx_number(event.xbutton.x), zx_number(event.xbutton.y),
                        zx_number(button), zx_boolean(0), zx_number(1)};
      love_event_push(r, down ? "mousepressed" : "mousereleased", args, 5);
      break;
    }
    case MotionNotify: {
      double dx = event.xmotion.x - love_mouse_x(),
             dy = event.xmotion.y - love_mouse_y();
      love_mouse_set_position(event.xmotion.x, event.xmotion.y);
      ZxValue args[] = {zx_number(event.xmotion.x), zx_number(event.xmotion.y),
                        zx_number(dx), zx_number(dy), zx_boolean(0)};
      love_event_push(r, "mousemoved", args, 5);
      break;
    }
    case ConfigureNotify:
      if (event.xconfigure.width != window_width ||
          event.xconfigure.height != window_height) {
        window_width = event.xconfigure.width;
        window_height = event.xconfigure.height;
        love_graphics_resize(window_width, window_height);
        ZxValue args[] = {zx_number(window_width), zx_number(window_height)};
        love_event_push(r, "resize", args, 2);
      }
      break;
    case FocusIn:
    case FocusOut: {
      focused = event.type == FocusIn;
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
      ZxValue inside = zx_boolean(event.type == EnterNotify);
      love_event_push(r, "mousefocus", &inside, 1);
      break;
    }
    case ClientMessage:
      if ((Atom)event.xclient.data.l[0] == delete_atom) {
        love_event_push(r, "quit", NULL, 0);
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

/* love.window */

LOVE_NATIVE(window_set_title) {
  (void)self;
  char *title = love_string(r, args, n, 0, NULL, "setTitle");
  snprintf(love_settings.title, sizeof love_settings.title, "%s", title);
  love_window_set_title(title);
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
  ZxValue values[] = {zx_number(window_width), zx_number(window_height)};
  return zx_lua_pack(r, values, 2);
}

LOVE_NATIVE(window_get_width) {
  (void)self;
  (void)args;
  (void)n;
  love_boot(r);
  return zx_number(window_width);
}

LOVE_NATIVE(window_get_height) {
  (void)self;
  (void)args;
  (void)n;
  love_boot(r);
  return zx_number(window_height);
}

static void apply_flags(ZxRuntime *r, ZxValue flags) {
  if (flags.type != ZX_TABLE) {
    return;
  }
  ZxValue value = love_field(r, flags, "resizable");
  if (!love_is_nil(value)) {
    love_settings.resizable = zx_lua_truth(value);
  }
  value = love_field(r, flags, "fullscreen");
  if (!love_is_nil(value)) {
    love_settings.fullscreen = zx_lua_truth(value);
  }
  double number;
  if (zx_lua_tonumber(love_field(r, flags, "minwidth"), &number)) {
    love_settings.min_width = (int)number;
  }
  if (zx_lua_tonumber(love_field(r, flags, "minheight"), &number)) {
    love_settings.min_height = (int)number;
  }
  if (zx_lua_tonumber(love_field(r, flags, "msaa"), &number)) {
    love_settings.msaa = (int)number;
  }
  value = love_field(r, flags, "vsync");
  if (!love_is_nil(value)) {
    love_settings.vsync =
        zx_lua_truth(value) && !(value.type == ZX_NUMBER && value.number == 0);
  }
}

LOVE_NATIVE(window_set_mode) {
  (void)self;
  int width = (int)love_number(args, n, 0, "setMode");
  int height = (int)love_number(args, n, 1, "setMode");
  apply_flags(r, love_argument(args, n, 2));
  love_settings.width = width;
  love_settings.height = height;
  if (!love_booted) {
    love_booted = 1;
    if (!love_window_open(&love_settings)) {
      zx_error("love: could not open a window");
    }
    love_graphics_start(width, height);
  } else {
    love_window_set_size(width, height, &love_settings);
  }
  return zx_boolean(1);
}

LOVE_NATIVE(window_get_mode) {
  (void)self;
  (void)args;
  (void)n;
  love_boot(r);
  ZxValue flags = zx_table(r, 0, 8);
  zx_table_set(r, flags, love_text(r, "resizable"),
               zx_boolean(love_settings.resizable));
  zx_table_set(r, flags, love_text(r, "fullscreen"),
               zx_boolean(love_settings.fullscreen));
  zx_table_set(r, flags, love_text(r, "vsync"), zx_number(love_settings.vsync));
  zx_table_set(r, flags, love_text(r, "msaa"), zx_number(love_settings.msaa));
  zx_table_set(r, flags, love_text(r, "minwidth"), zx_number(love_settings.min_width));
  zx_table_set(r, flags, love_text(r, "minheight"),
               zx_number(love_settings.min_height));
  ZxValue values[] = {zx_number(window_width), zx_number(window_height), flags};
  return zx_lua_pack(r, values, 3);
}

LOVE_NATIVE(window_set_fullscreen) {
  (void)self;
  love_settings.fullscreen = love_boolean(args, n, 0, 0);
  if (open) {
    fullscreen(love_settings.fullscreen);
    XFlush(display);
  }
  return zx_boolean(1);
}

LOVE_NATIVE(window_get_fullscreen) {
  (void)self;
  (void)args;
  (void)n;
  ZxValue values[] = {zx_boolean(love_settings.fullscreen), love_text(r, "desktop")};
  return zx_lua_pack(r, values, 2);
}

LOVE_NATIVE(window_get_desktop_dimensions) {
  (void)self;
  (void)args;
  (void)n;
  love_boot(r);
  int screen = DefaultScreen(display);
  ZxValue values[] = {zx_number(DisplayWidth(display, screen)),
                      zx_number(DisplayHeight(display, screen))};
  return zx_lua_pack(r, values, 2);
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

/* Desktop windows have no system bars or on-screen keyboard over them. */
LOVE_NATIVE(window_get_safe_area) {
  (void)self;
  (void)args;
  (void)n;
  int width, height;
  love_window_size(&width, &height);
  ZxValue values[] = {zx_number(0), zx_number(0), zx_number(width), zx_number(height)};
  return zx_lua_pack(r, values, 4);
}

LOVE_NATIVE(window_get_dpi_scale) {
  (void)r;
  (void)self;
  (void)args;
  (void)n;
  return zx_number(1);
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
  fprintf(stderr, "%s: %s\n", title, message);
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
