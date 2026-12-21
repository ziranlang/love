#include "window_platform.h"
#include "platform/windows/host.h"

#include <GL/gl.h>
#include <GL/wglext.h>
#include <commctrl.h>
#include <imm.h>
#include <windowsx.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const WCHAR window_class[] = L"ZiranLove";
static HWND window;
static HDC display;
static HGLRC context;
static HCURSOR cursor;
static HCURSOR custom_cursor;
static HICON window_icon;
static WINDOWPLACEMENT placement = {.length = sizeof placement};
static int window_width, window_height, fullscreen, focused, mouse_inside;
static int pointer_grabbed, pointer_relative, cursor_visible = 1, text_enabled = 1;
static int close_requested;
static int display_sleep_inhibited, was_visible;
static WCHAR high_surrogate;
static ZxRuntime *dispatch_runtime;
static PFNWGLSWAPINTERVALEXTPROC swap_interval;
static WCHAR exclusive_display[CCHDEVICENAME];

static DWORD window_style(const LoveSettings *s) {
  return s->borderless  ? WS_POPUP
         : s->resizable ? WS_OVERLAPPEDWINDOW
                        : WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
}

static RECT frame_rect(DWORD style, int width, int height) {
  RECT rect = {0, 0, width, height};
  AdjustWindowRectEx(&rect, style, FALSE, 0);
  return rect;
}

static void client_size(int *width, int *height) {
  RECT rect = {0};
  if (window) {
    GetClientRect(window, &rect);
  }
  *width = rect.right;
  *height = rect.bottom;
}

static POINT pointer_center(void) {
  POINT center = {window_width / 2, window_height / 2};
  ClientToScreen(window, &center);
  return center;
}

static void constrain_pointer(void) {
  if (!window || GetFocus() != window || (!pointer_grabbed && !pointer_relative)) {
    ClipCursor(NULL);
    return;
  }
  RECT rect;
  GetClientRect(window, &rect);
  MapWindowPoints(window, NULL, (POINT *)&rect, 2);
  ClipCursor(&rect);
  if (pointer_relative) {
    POINT center = pointer_center();
    SetCursorPos(center.x, center.y);
  }
}

void love_window_mouse_constraint(int grabbed, int relative) {
  pointer_grabbed = grabbed;
  pointer_relative = relative;
  constrain_pointer();
}

void love_window_cursor_visible(int visible) {
  cursor_visible = visible;
  if (mouse_inside) {
    SetCursor(visible ? cursor : NULL);
  }
}

void love_window_set_cursor(int system) {
  static const WORD cursors[] = {32512, 32513, 32514, 32515, 32650, 32642,
                                 32643, 32644, 32645, 32646, 32648, 32649};
  if (system < 0 || (size_t)system >= sizeof cursors / sizeof *cursors) {
    system = 0;
  }
  cursor = LoadCursorW(NULL, MAKEINTRESOURCEW(cursors[system]));
  if (mouse_inside && cursor_visible) {
    SetCursor(cursor);
  }
  if (custom_cursor) {
    DestroyCursor(custom_cursor);
    custom_cursor = NULL;
  }
}

static const char *key_name(UINT key, char name[8]) {
  if (key >= 'A' && key <= 'Z') {
    name[0] = (char)('a' + key - 'A');
    name[1] = 0;
    return name;
  }
  if (key >= '0' && key <= '9') {
    name[0] = (char)key;
    name[1] = 0;
    return name;
  }
  if (key >= VK_F1 && key <= VK_F24) {
    snprintf(name, 8, "f%u", key - VK_F1 + 1);
    return name;
  }
  if (key >= VK_NUMPAD0 && key <= VK_NUMPAD9) {
    snprintf(name, 8, "kp%u", key - VK_NUMPAD0);
    return name;
  }
  static const char *const names[256] = {
      [VK_SPACE] = "space",     [VK_RETURN] = "return",
      [VK_ESCAPE] = "escape",   [VK_BACK] = "backspace",
      [VK_TAB] = "tab",         [VK_UP] = "up",
      [VK_DOWN] = "down",       [VK_LEFT] = "left",
      [VK_RIGHT] = "right",     [VK_LSHIFT] = "lshift",
      [VK_RSHIFT] = "rshift",   [VK_LCONTROL] = "lctrl",
      [VK_RCONTROL] = "rctrl",  [VK_LMENU] = "lalt",
      [VK_RMENU] = "ralt",      [VK_LWIN] = "lgui",
      [VK_RWIN] = "rgui",       [VK_HOME] = "home",
      [VK_END] = "end",         [VK_PRIOR] = "pageup",
      [VK_NEXT] = "pagedown",   [VK_INSERT] = "insert",
      [VK_DELETE] = "delete",   [VK_CAPITAL] = "capslock",
      [VK_NUMLOCK] = "numlock", [VK_SCROLL] = "scrolllock",
      [VK_PAUSE] = "pause",     [VK_SNAPSHOT] = "printscreen",
      [VK_APPS] = "menu",       [VK_OEM_MINUS] = "-",
      [VK_OEM_PLUS] = "=",      [VK_OEM_4] = "[",
      [VK_OEM_6] = "]",         [VK_OEM_1] = ";",
      [VK_OEM_7] = "'",         [VK_OEM_COMMA] = ",",
      [VK_OEM_PERIOD] = ".",    [VK_OEM_2] = "/",
      [VK_OEM_5] = "\\",        [VK_OEM_3] = "`",
      [VK_ADD] = "kp+",         [VK_SUBTRACT] = "kp-",
      [VK_MULTIPLY] = "kp*",    [VK_DIVIDE] = "kp/",
      [VK_DECIMAL] = "kp."};
  return key < 256 && names[key] ? names[key] : "unknown";
}

static void key_event(ZxRuntime *r, UINT key, LPARAM data, int down) {
  UINT scan = (UINT)(data >> 16) & 255;
  int extended = ((DWORD)data & (1u << 24)) != 0;
  if (extended) {
    scan |= 0xe000;
  }
  if (key == VK_SHIFT || key == VK_CONTROL || key == VK_MENU) {
    key = MapVirtualKeyW(scan, MAPVK_VSC_TO_VK_EX);
  }
  char key_buffer[8], scan_buffer[8];
  const char *name =
      key == VK_RETURN && extended ? "kpenter" : key_name(key, key_buffer);
  UINT physical = MapVirtualKeyW(scan, MAPVK_VSC_TO_VK_EX);
  const char *scancode =
      physical && key != VK_RETURN ? key_name(physical, scan_buffer) : name;
  love_key_set(name, scancode, down);
  ZxValue args[] = {love_text(r, name), love_text(r, scancode),
                    zx_boolean(down && ((DWORD)data & (1u << 30)) != 0)};
  love_event_push(r, down ? "keypressed" : "keyreleased", args, down ? 3 : 2);
}

static void text_event(ZxRuntime *r, WCHAR character) {
  if (!text_enabled || character < 32 || character == 127) {
    high_surrogate = 0;
    return;
  }
  if (character >= 0xd800 && character <= 0xdbff) {
    high_surrogate = character;
    return;
  }
  WCHAR text[3] = {character, 0, 0};
  if (character >= 0xdc00 && character <= 0xdfff && high_surrogate) {
    text[0] = high_surrogate;
    text[1] = character;
  }
  high_surrogate = 0;
  char *utf8 = zx_windows_utf8(text);
  if (utf8) {
    ZxValue typed = zx_byte_string(r, utf8, strlen(utf8));
    love_event_push(r, "textinput", &typed, 1);
    free(utf8);
  }
}

static void move_event(ZxRuntime *r, double x, double y) {
  double dx = x - love_mouse_x(), dy = y - love_mouse_y();
  if (pointer_relative) {
    dx = x - window_width / 2;
    dy = y - window_height / 2;
    if (!dx && !dy) {
      return;
    }
    x = love_mouse_x() + dx;
    y = love_mouse_y() + dy;
    POINT center = pointer_center();
    SetCursorPos(center.x, center.y);
  }
  love_mouse_set_position(x, y);
  ZxValue args[] = {zx_number(x), zx_number(y), zx_number(dx), zx_number(dy),
                    zx_boolean(0)};
  love_event_push(r, "mousemoved", args, 5);
}

static void button_event(ZxRuntime *r, UINT event, WPARAM state, LPARAM position) {
  int button, down, clicks;
  switch (event) {
  case WM_LBUTTONDOWN:
  case WM_LBUTTONUP:
  case WM_LBUTTONDBLCLK:
    button = 1;
    break;
  case WM_RBUTTONDOWN:
  case WM_RBUTTONUP:
  case WM_RBUTTONDBLCLK:
    button = 2;
    break;
  case WM_MBUTTONDOWN:
  case WM_MBUTTONUP:
  case WM_MBUTTONDBLCLK:
    button = 3;
    break;
  default:
    button = GET_XBUTTON_WPARAM(state) == XBUTTON1 ? 4 : 5;
    break;
  }
  down = event != WM_LBUTTONUP && event != WM_RBUTTONUP && event != WM_MBUTTONUP &&
         event != WM_XBUTTONUP;
  clicks = event == WM_LBUTTONDBLCLK || event == WM_RBUTTONDBLCLK ||
                   event == WM_MBUTTONDBLCLK || event == WM_XBUTTONDBLCLK
               ? 2
               : 1;
  if (down) {
    SetCapture(window);
  } else if (!(GET_KEYSTATE_WPARAM(state) &
               (MK_LBUTTON | MK_RBUTTON | MK_MBUTTON | MK_XBUTTON1 | MK_XBUTTON2))) {
    ReleaseCapture();
  }
  if (!pointer_relative) {
    love_mouse_set_position(GET_X_LPARAM(position), GET_Y_LPARAM(position));
  }
  love_mouse_set_button(button, down);
  ZxValue args[] = {zx_number(love_mouse_x()), zx_number(love_mouse_y()),
                    zx_number(button), zx_boolean(0), zx_number(clicks)};
  love_event_push(r, down ? "mousepressed" : "mousereleased", args, 5);
}

static void touch_input(ZxRuntime *r, HWND hwnd, UINT count, HTOUCHINPUT handle) {
  TOUCHINPUT *input = r && count ? calloc(count, sizeof *input) : NULL;
  if (input && GetTouchInputInfo(handle, count, input, sizeof *input)) {
    for (UINT i = 0; i < count; i++) {
      TOUCHINPUT *event = &input[i];
      int32_t id = (int32_t)event->dwID;
      int begin = event->dwFlags & TOUCHEVENTF_DOWN,
          end = event->dwFlags & TOUCHEVENTF_UP;
      POINT position = {0};
      ClientToScreen(hwnd, &position);
      double x = event->x / 100.0 - position.x, y = event->y / 100.0 - position.y;
      LoveTouch *point = begin ? love_touch_begin(id, x, y) : love_touch_find(id);
      if (point) {
        double dx = x - point->x, dy = y - point->y;
        point->x = x;
        point->y = y;
        if (end) {
          point->used = 0;
        }
        love_touch_event(r,
                         begin ? "touchpressed"
                         : end ? "touchreleased"
                               : "touchmoved",
                         id, x, y, dx, dy, 1);
      }
    }
  }
  CloseTouchInputHandle(handle);
  free(input);
}

static LRESULT CALLBACK window_event(HWND hwnd, UINT event, WPARAM a, LPARAM b) {
  if (event == WM_CLOSE) {
    close_requested = 1;
    return 0;
  }
  if (event == WM_GETMINMAXINFO) {
    MINMAXINFO *limits = (MINMAXINFO *)b;
    RECT rect = frame_rect(window_style(&love_settings), love_settings.min_width,
                           love_settings.min_height);
    limits->ptMinTrackSize.x = rect.right - rect.left;
    limits->ptMinTrackSize.y = rect.bottom - rect.top;
    return 0;
  }
  if (event == WM_SETCURSOR && LOWORD(b) == HTCLIENT) {
    SetCursor(cursor_visible ? cursor : NULL);
    return TRUE;
  }
  ZxRuntime *r = dispatch_runtime;
  if (event == WM_TOUCH) {
    touch_input(r, hwnd, LOWORD(a), (HTOUCHINPUT)b);
    return 0;
  }
  if (!r) {
    return DefWindowProcW(hwnd, event, a, b);
  }
  switch (event) {
  case WM_KEYDOWN:
  case WM_KEYUP:
  case WM_SYSKEYDOWN:
  case WM_SYSKEYUP:
    key_event(r, (UINT)a, b, event == WM_KEYDOWN || event == WM_SYSKEYDOWN);
    break;
  case WM_CHAR:
    text_event(r, (WCHAR)a);
    return 0;
  case WM_MOUSEMOVE:
    if (!mouse_inside) {
      TRACKMOUSEEVENT track = {sizeof track, TME_LEAVE, hwnd, 0};
      TrackMouseEvent(&track);
      mouse_inside = 1;
      ZxValue inside = zx_boolean(1);
      love_event_push(r, "mousefocus", &inside, 1);
    }
    move_event(r, GET_X_LPARAM(b), GET_Y_LPARAM(b));
    return 0;
  case WM_MOUSELEAVE: {
    mouse_inside = 0;
    ZxValue inside = zx_boolean(0);
    love_event_push(r, "mousefocus", &inside, 1);
    return 0;
  }
  case WM_LBUTTONDOWN:
  case WM_LBUTTONUP:
  case WM_LBUTTONDBLCLK:
  case WM_RBUTTONDOWN:
  case WM_RBUTTONUP:
  case WM_RBUTTONDBLCLK:
  case WM_MBUTTONDOWN:
  case WM_MBUTTONUP:
  case WM_MBUTTONDBLCLK:
  case WM_XBUTTONDOWN:
  case WM_XBUTTONUP:
  case WM_XBUTTONDBLCLK:
    button_event(r, event, a, b);
    return 0;
  case WM_MOUSEWHEEL:
  case WM_MOUSEHWHEEL: {
    double wheel = (double)GET_WHEEL_DELTA_WPARAM(a) / WHEEL_DELTA;
    ZxValue args[] = {zx_number(event == WM_MOUSEHWHEEL ? wheel : 0),
                      zx_number(event == WM_MOUSEWHEEL ? wheel : 0)};
    love_event_push(r, "wheelmoved", args, 2);
    return 0;
  }
  }
  return DefWindowProcW(hwnd, event, a, b);
}

static int choose_format(HDC target, HINSTANCE instance,
                         const PIXELFORMATDESCRIPTOR *format,
                         PFNWGLCREATECONTEXTATTRIBSARBPROC *create_context) {
  HWND bootstrap = CreateWindowW(window_class, L"", WS_POPUP, 0, 0, 1, 1, NULL, NULL,
                                 instance, NULL);
  if (!bootstrap) {
    return 0;
  }
  HDC dc = GetDC(bootstrap);
  int pixel_format = ChoosePixelFormat(dc, format);
  HGLRC temporary = pixel_format && SetPixelFormat(dc, pixel_format, format)
                        ? wglCreateContext(dc)
                        : NULL;
  int selected = 0;
  if (temporary && wglMakeCurrent(dc, temporary)) {
    PFNWGLCHOOSEPIXELFORMATARBPROC choose = (PFNWGLCHOOSEPIXELFORMATARBPROC)(void (*)(
        void))wglGetProcAddress("wglChoosePixelFormatARB");
    *create_context = (PFNWGLCREATECONTEXTATTRIBSARBPROC)(void (*)(
        void))wglGetProcAddress("wglCreateContextAttribsARB");
    int attributes[] = {WGL_DRAW_TO_WINDOW_ARB,
                        TRUE,
                        WGL_SUPPORT_OPENGL_ARB,
                        TRUE,
                        WGL_DOUBLE_BUFFER_ARB,
                        TRUE,
                        WGL_PIXEL_TYPE_ARB,
                        WGL_TYPE_RGBA_ARB,
                        WGL_RED_BITS_ARB,
                        8,
                        WGL_GREEN_BITS_ARB,
                        8,
                        WGL_BLUE_BITS_ARB,
                        8,
                        WGL_ALPHA_BITS_ARB,
                        8,
                        WGL_DEPTH_BITS_ARB,
                        24,
                        WGL_STENCIL_BITS_ARB,
                        8,
                        0};
    UINT found = 0;
    if (!choose || !choose(target, attributes, NULL, 1, &selected, &found) || !found) {
      fprintf(stderr, "love: no Win32 RGBA window pixel format with 8 stencil bits\n");
      selected = 0;
    }
    wglMakeCurrent(NULL, NULL);
  }
  if (temporary) {
    wglDeleteContext(temporary);
  }
  ReleaseDC(bootstrap, dc);
  DestroyWindow(bootstrap);
  return selected;
}

int love_window_open(const LoveSettings *s) {
  if (window) {
    return 1;
  }
  HINSTANCE instance = GetModuleHandleW(NULL);
  WNDCLASSW type = {.style = CS_OWNDC | CS_DBLCLKS,
                    .lpfnWndProc = window_event,
                    .hInstance = instance,
                    .lpszClassName = window_class};
  if (!RegisterClassW(&type) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
    return 0;
  }
  SetProcessDPIAware();
  DWORD style = window_style(s);
  RECT bounds =
      frame_rect(style, s->width > 0 ? s->width : 800, s->height > 0 ? s->height : 600);
  int width = bounds.right - bounds.left, height = bounds.bottom - bounds.top;
  int desktop_width, desktop_height;
  love_window_desktop_size(&desktop_width, &desktop_height);
  WCHAR *title = zx_windows_wide(s->title);
  window = CreateWindowW(window_class, title ? title : L"", style,
                         s->centered ? (desktop_width - width) / 2 : CW_USEDEFAULT,
                         s->centered ? (desktop_height - height) / 2 : CW_USEDEFAULT,
                         width, height, NULL, NULL, instance, NULL);
  free(title);
  if (!window) {
    return 0;
  }
  display = GetDC(window);
  PIXELFORMATDESCRIPTOR format = {.nSize = sizeof format,
                                  .nVersion = 1,
                                  .dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL |
                                             PFD_DOUBLEBUFFER,
                                  .iPixelType = PFD_TYPE_RGBA,
                                  .cColorBits = 24,
                                  .cAlphaBits = 8,
                                  .cDepthBits = 24,
                                  .cStencilBits = 8,
                                  .iLayerType = PFD_MAIN_PLANE};
  PFNWGLCREATECONTEXTATTRIBSARBPROC create = NULL;
  int selected = choose_format(display, instance, &format, &create);
  int attributes[] = {WGL_CONTEXT_MAJOR_VERSION_ARB,
                      3,
                      WGL_CONTEXT_MINOR_VERSION_ARB,
                      3,
                      WGL_CONTEXT_PROFILE_MASK_ARB,
                      WGL_CONTEXT_CORE_PROFILE_BIT_ARB,
                      0};
  if (selected && create && SetPixelFormat(display, selected, &format)) {
    context = create(display, NULL, attributes);
  }
  if (!context || !wglMakeCurrent(display, context)) {
    fprintf(stderr, "love: could not create an OpenGL 3.3 context (Win32 error %lu)\n",
            (unsigned long)GetLastError());
    love_window_close();
    return 0;
  }
  swap_interval = (PFNWGLSWAPINTERVALEXTPROC)(void (*)(void))wglGetProcAddress(
      "wglSwapIntervalEXT");
  if (swap_interval) {
    swap_interval(s->vsync);
  }
  love_window_set_cursor(-1);
  RegisterTouchWindow(window, 0);
  ShowWindow(window, SW_SHOW);
  was_visible = 1;
  if (s->fullscreen) {
    love_window_set_fullscreen(1);
  }
  client_size(&window_width, &window_height);
  return 1;
}

void love_window_close(void) {
  if (exclusive_display[0]) {
    ChangeDisplaySettingsExW(exclusive_display, NULL, NULL, 0, NULL);
    exclusive_display[0] = 0;
  }
  if (display_sleep_inhibited) {
    love_platform_set_state(WINDOW_SLEEP, 1);
  }
  if (pointer_relative || pointer_grabbed) {
    ClipCursor(NULL);
  }
  if (context) {
    wglMakeCurrent(NULL, NULL);
    wglDeleteContext(context);
    context = NULL;
  }
  if (window) {
    UnregisterTouchWindow(window);
    ReleaseDC(window, display);
    DestroyWindow(window);
    window = NULL;
  }
  if (custom_cursor) {
    DestroyCursor(custom_cursor);
  }
  if (window_icon) {
    DestroyIcon(window_icon);
  }
  custom_cursor = NULL;
  window_icon = NULL;
  memset(love_touches, 0, sizeof love_touches);
  swap_interval = NULL;
  display = NULL;
  fullscreen = focused = mouse_inside = close_requested = 0;
}

int love_window_is_open(void) {
  return window != NULL;
}

int love_window_has_focus(void) {
  return window && GetFocus() == window;
}

void love_window_present(void) {
  if (display) {
    SwapBuffers(display);
  }
}

void love_window_size(int *width, int *height) {
  client_size(width, height);
}

void love_window_set_title(const char *title) {
  WCHAR *text = zx_windows_wide(title);
  if (window && text) {
    SetWindowTextW(window, text);
  }
  free(text);
}

void love_window_set_size(int width, int height, const LoveSettings *s) {
  if (!window) {
    return;
  }
  love_window_set_fullscreen(s->fullscreen);
  if (!fullscreen) {
    DWORD style = window_style(s);
    RECT rect = frame_rect(style, width, height);
    SetWindowLongPtrW(window, GWL_STYLE, style | WS_VISIBLE);
    SetWindowPos(window, NULL, 0, 0, rect.right - rect.left, rect.bottom - rect.top,
                 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
  }
  if (swap_interval) {
    swap_interval(s->vsync);
  }
}

void love_window_pump(ZxRuntime *r) {
  dispatch_runtime = r;
  MSG message;
  while (PeekMessageW(&message, NULL, 0, 0, PM_REMOVE)) {
    if (message.message == WM_QUIT) {
      close_requested = 1;
    } else {
      TranslateMessage(&message);
      DispatchMessageW(&message);
    }
  }
  dispatch_runtime = NULL;
  if (close_requested) {
    close_requested = 0;
    love_event_push(r, "quit", NULL, 0);
  }
  int visible = love_platform_get_state(WINDOW_VISIBLE);
  if (visible != was_visible) {
    was_visible = visible;
    ZxValue value = zx_boolean(visible);
    love_event_push(r, "visible", &value, 1);
  }
  int active = love_window_has_focus();
  if (active != focused) {
    focused = active;
    if (!active) {
      love_key_clear();
      for (int button = 1; button <= 5; button++) {
        love_mouse_set_button(button, 0);
      }
      high_surrogate = 0;
    }
    constrain_pointer();
    ZxValue focus = zx_boolean(active);
    love_event_push(r, "focus", &focus, 1);
  }
  int width, height;
  client_size(&width, &height);
  if (width > 0 && height > 0 && (width != window_width || height != window_height)) {
    window_width = width;
    window_height = height;
    constrain_pointer();
    love_graphics_resize(width, height);
    ZxValue args[] = {zx_number(width), zx_number(height)};
    love_event_push(r, "resize", args, 2);
  }
}

int love_window_set_fullscreen(int enabled) {
  if (!window) {
    return 0;
  }
  int exclusive = enabled && love_settings.fullscreen_exclusive;
  if (exclusive_display[0] && !exclusive) {
    ChangeDisplaySettingsExW(exclusive_display, NULL, NULL, 0, NULL);
    exclusive_display[0] = 0;
  }
  if (exclusive) {
    MONITORINFOEXW monitor = {.cbSize = sizeof monitor};
    DEVMODEW selected = {.dmSize = sizeof selected,
                         .dmFields = DM_PELSWIDTH | DM_PELSHEIGHT,
                         .dmPelsWidth = love_settings.width,
                         .dmPelsHeight = love_settings.height};
    if (!GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST),
                         (MONITORINFO *)&monitor) ||
        ChangeDisplaySettingsExW(monitor.szDevice, &selected, NULL, CDS_FULLSCREEN,
                                 NULL) != DISP_CHANGE_SUCCESSFUL) {
      return 0;
    }
    wcsncpy(exclusive_display, monitor.szDevice, CCHDEVICENAME - 1);
  }
  if (fullscreen == enabled) {
    return 1;
  }
  if (enabled) {
    MONITORINFO monitor = {.cbSize = sizeof monitor};
    if (!GetWindowPlacement(window, &placement) ||
        !GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST),
                         &monitor)) {
      return 0;
    }
    RECT rect = monitor.rcMonitor;
    SetWindowLongPtrW(window, GWL_STYLE, WS_POPUP | WS_VISIBLE);
    SetWindowPos(window, HWND_TOP, rect.left, rect.top, rect.right - rect.left,
                 rect.bottom - rect.top, SWP_FRAMECHANGED);
  } else {
    SetWindowLongPtrW(window, GWL_STYLE, window_style(&love_settings) | WS_VISIBLE);
    SetWindowPlacement(window, &placement);
    SetWindowPos(window, NULL, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE |
                     SWP_FRAMECHANGED);
  }
  fullscreen = enabled;
  return 1;
}

int love_window_fullscreen(void) {
  return fullscreen;
}

void love_window_desktop_size(int *width, int *height) {
  *width = GetSystemMetrics(SM_CXSCREEN);
  *height = GetSystemMetrics(SM_CYSCREEN);
}

#include "window_windows_platform.h"

void love_window_text_input(int enabled) {
  text_enabled = enabled;
  if (window) {
    ImmAssociateContextEx(window, NULL, enabled ? IACE_DEFAULT : 0);
  }
}

char *love_clipboard_read(void) {
  return zx_windows_clipboard_read(window);
}

void love_clipboard_write(char *text) {
  zx_windows_clipboard_write(window, text);
  free(text);
}
