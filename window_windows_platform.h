#ifndef LOVE_WINDOW_WINDOWS_PLATFORM_H
#define LOVE_WINDOW_WINDOWS_PLATFORM_H

typedef struct {
  int index, count, found;
  HMONITOR selected, sought;
} MonitorScan;

static BOOL CALLBACK enumerate_monitor(HMONITOR monitor, HDC dc, LPRECT rect,
                                       LPARAM arg) {
  (void)dc;
  (void)rect;
  MonitorScan *scan = (MonitorScan *)arg;
  int index = scan->count++;
  if (index == scan->index) {
    scan->selected = monitor;
  }
  if (monitor == scan->sought) {
    scan->found = index;
  }
  return TRUE;
}

static int monitor_info(int index, MONITORINFOEXW *monitor) {
  MonitorScan scan = {.index = index};
  EnumDisplayMonitors(NULL, NULL, enumerate_monitor, (LPARAM)&scan);
  monitor->cbSize = sizeof *monitor;
  return scan.selected && GetMonitorInfoW(scan.selected, (MONITORINFO *)monitor);
}

int love_platform_display_count(void) {
  MonitorScan scan = {.index = -1};
  EnumDisplayMonitors(NULL, NULL, enumerate_monitor, (LPARAM)&scan);
  return scan.count;
}

int love_platform_display(int index, LoveDisplay *out) {
  MONITORINFOEXW monitor;
  if (!monitor_info(index, &monitor)) {
    return 0;
  }
  RECT rect = monitor.rcMonitor;
  *out = (LoveDisplay){.x = rect.left,
                       .y = rect.top,
                       .width = rect.right - rect.left,
                       .height = rect.bottom - rect.top,
                       .orientation = DISPLAY_UNKNOWN};
  DEVMODEW mode = {.dmSize = sizeof mode};
  if (EnumDisplaySettingsW(monitor.szDevice, ENUM_CURRENT_SETTINGS, &mode)) {
    int flipped =
        mode.dmDisplayOrientation == DMDO_180 || mode.dmDisplayOrientation == DMDO_270;
    out->orientation = love_orientation(out->width, out->height, flipped);
  }
  DISPLAY_DEVICEW device = {.cb = sizeof device};
  const WCHAR *name =
      EnumDisplayDevicesW(monitor.szDevice, 0, &device, 0) && device.DeviceString[0]
          ? device.DeviceString
          : monitor.szDevice;
  char *text = zx_windows_utf8(name);
  if (text) {
    snprintf(out->name, sizeof out->name, "%s", text);
    free(text);
  }
  return 1;
}

int love_platform_modes(int index, LoveDisplayMode **out) {
  MONITORINFOEXW monitor;
  if (!monitor_info(index, &monitor)) {
    return 0;
  }
  int count = 0, capacity = 0;
  DEVMODEW mode = {.dmSize = sizeof mode};
  for (DWORD i = 0; EnumDisplaySettingsW(monitor.szDevice, i, &mode); i++) {
    int width = mode.dmPelsWidth, height = mode.dmPelsHeight;
    int j = 0;
    while (j < count && ((*out)[j].width != width || (*out)[j].height != height)) {
      j++;
    }
    if (j < count) {
      continue;
    }
    if (count == capacity) {
      int next = capacity ? capacity * 2 : 16;
      LoveDisplayMode *modes = realloc(*out, (size_t)next * sizeof *modes);
      if (!modes) {
        break;
      }
      *out = modes;
      capacity = next;
    }
    (*out)[count++] = (LoveDisplayMode){width, height};
  }
  return count;
}

int love_platform_get_state(int state) {
  switch (state) {
  case WINDOW_MOUSE_FOCUS: {
    POINT position;
    return window && GetCursorPos(&position) && WindowFromPoint(position) == window;
  }
  case WINDOW_VISIBLE:
    return window && IsWindowVisible(window) && !IsIconic(window);
  case WINDOW_MAXIMIZED:
    return window && IsZoomed(window);
  case WINDOW_MINIMIZED:
    return window && IsIconic(window);
  case WINDOW_SLEEP_ENABLED:
    return !display_sleep_inhibited;
  default:
    return 0;
  }
}

int love_platform_set_state(int action, int value) {
  switch (action) {
  case WINDOW_SLEEP:
    if (!SetThreadExecutionState(ES_CONTINUOUS | (value ? 0 : ES_DISPLAY_REQUIRED))) {
      return 0;
    }
    display_sleep_inhibited = !value;
    return 1;
  case WINDOW_VSYNC:
    return swap_interval && swap_interval(value);
  case WINDOW_ATTENTION: {
    if (!window) {
      return 0;
    }
    FLASHWINFO flash = {sizeof flash, window,
                        FLASHW_ALL | (value ? FLASHW_TIMERNOFG : 0), 1, 0};
    FlashWindowEx(&flash);
    return 1;
  }
  case WINDOW_MAXIMIZE:
  case WINDOW_MINIMIZE:
  case WINDOW_RESTORE:
    if (!window) {
      return 0;
    }
    ShowWindow(window, action == WINDOW_MAXIMIZE   ? SW_MAXIMIZE
                       : action == WINDOW_MINIMIZE ? SW_MINIMIZE
                                                   : SW_RESTORE);
    return 1;
  default:
    return 0;
  }
}

int love_platform_get_position(int *x, int *y) {
  RECT rect = {0};
  MonitorScan scan = {.index = -1};
  MONITORINFO monitor = {.cbSize = sizeof monitor};
  if (window && GetWindowRect(window, &rect)) {
    scan.sought = MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST);
    EnumDisplayMonitors(NULL, NULL, enumerate_monitor, (LPARAM)&scan);
    GetMonitorInfoW(scan.sought, &monitor);
  }
  *x = rect.left - monitor.rcMonitor.left;
  *y = rect.top - monitor.rcMonitor.top;
  return scan.found;
}

void love_platform_move(int x, int y, int index) {
  MONITORINFOEXW monitor;
  if (window && monitor_info(index, &monitor)) {
    SetWindowPos(window, NULL, x + monitor.rcMonitor.left, y + monitor.rcMonitor.top, 0,
                 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
  }
}

int love_platform_warp(int x, int y) {
  POINT point = {x, y};
  return window && (pointer_relative ||
                    (ClientToScreen(window, &point) && SetCursorPos(point.x, point.y)));
}

static HICON rgba_icon(const LoveImageData *data, int icon, int x, int y) {
  BITMAPINFO bitmap = {.bmiHeader = {.biSize = sizeof(BITMAPINFOHEADER),
                                     .biWidth = data->width,
                                     .biHeight = -data->height,
                                     .biPlanes = 1,
                                     .biBitCount = 32,
                                     .biCompression = BI_RGB}};
  unsigned char *pixels;
  HBITMAP color =
      CreateDIBSection(NULL, &bitmap, DIB_RGB_COLORS, (void **)&pixels, NULL, 0);
  if (!color) {
    return NULL;
  }
  for (size_t i = 0; i < (size_t)data->width * data->height; i++) {
    const unsigned char *src = data->pixels + i * 4;
    unsigned char *dst = pixels + i * 4;
    dst[0] = src[2] * src[3] / 255;
    dst[1] = src[1] * src[3] / 255;
    dst[2] = src[0] * src[3] / 255;
    dst[3] = src[3];
  }
  size_t stride = ((data->width + 15) / 16) * 2;
  unsigned char *mask_bits = calloc((size_t)data->height, stride);
  HBITMAP mask =
      mask_bits ? CreateBitmap(data->width, data->height, 1, 1, mask_bits) : NULL;
  free(mask_bits);
  ICONINFO info = {icon, (DWORD)x, (DWORD)y, mask, color};
  HICON result = mask ? CreateIconIndirect(&info) : NULL;
  if (mask) {
    DeleteObject(mask);
  }
  DeleteObject(color);
  return result;
}

int love_platform_icon(const LoveImageData *data) {
  HICON icon = window ? rgba_icon(data, 1, 0, 0) : NULL;
  if (!icon) {
    return 0;
  }
  SendMessageW(window, WM_SETICON, ICON_BIG, (LPARAM)icon);
  SendMessageW(window, WM_SETICON, ICON_SMALL, (LPARAM)icon);
  if (window_icon) {
    DestroyIcon(window_icon);
  }
  window_icon = icon;
  return 1;
}

int love_platform_cursor(const LoveImageData *data, int x, int y) {
  HCURSOR loaded = (HCURSOR)rgba_icon(data, 0, x, y);
  if (!loaded) {
    return 0;
  }
  cursor = loaded;
  if (mouse_inside && cursor_visible) {
    SetCursor(cursor);
  }
  if (custom_cursor) {
    DestroyCursor(custom_cursor);
  }
  custom_cursor = loaded;
  return 1;
}

int love_platform_message(const char *title, const char *message,
                          const char *const *buttons, int count, int enter, int escape,
                          int kind, int attached) {
  HWND parent = attached ? window : NULL;
  WCHAR *caption = zx_windows_wide(title), *text = zx_windows_wide(message);
  int result = -1;
  if (caption && text && count == 1 && !strcmp(buttons[0], "OK")) {
    const UINT icons[] = {MB_ICONINFORMATION, MB_ICONWARNING, MB_ICONERROR};
    result = MessageBoxW(parent, text, caption, MB_OK | icons[kind]) ? 0 : -1;
  } else if (caption && text) {
    typedef HRESULT(WINAPI * TaskDialogFunction)(const TASKDIALOGCONFIG *, int *, int *,
                                                 BOOL *);
    HMODULE module = LoadLibraryW(L"comctl32.dll");
    TaskDialogFunction task_dialog =
        module ? (TaskDialogFunction)(void (*)(void))GetProcAddress(
                     module, "TaskDialogIndirect")
               : NULL;
    if (task_dialog) {
      enum { BUTTON_START = 100 };

      TASKDIALOG_BUTTON actions[24] = {{0}};
      int valid = 1;
      for (int i = 0; i < count; i++) {
        actions[i] = (TASKDIALOG_BUTTON){BUTTON_START + i, zx_windows_wide(buttons[i])};
        valid &= actions[i].pszButtonText != NULL;
      }
      const WCHAR *const icons[] = {TD_INFORMATION_ICON, TD_WARNING_ICON,
                                    TD_ERROR_ICON};
      TASKDIALOGCONFIG config = {.cbSize = sizeof config,
                                 .hwndParent = parent,
                                 .dwFlags =
                                     escape >= 0 ? TDF_ALLOW_DIALOG_CANCELLATION : 0,
                                 .pszWindowTitle = caption,
                                 .pszMainIcon = icons[kind],
                                 .pszContent = text,
                                 .cButtons = count,
                                 .pButtons = actions,
                                 .nDefaultButton = BUTTON_START + enter};
      int button;
      if (valid && SUCCEEDED(task_dialog(&config, &button, NULL, NULL))) {
        result = button == IDCANCEL ? escape : button - BUTTON_START;
      }
      for (int i = 0; i < count; i++) {
        free((void *)actions[i].pszButtonText);
      }
    }
    if (module) {
      FreeLibrary(module);
    }
  }
  free(text);
  free(caption);
  return result;
}

#endif
