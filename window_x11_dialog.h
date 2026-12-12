#ifndef LOVE_WINDOW_X11_DIALOG_H
#define LOVE_WINDOW_X11_DIALOG_H

static int dialog_text_width(XFontSet font, const char *text, int length) {
  return Xutf8TextEscapement(font, text, length);
}

static void dialog_text(Display *connection, Window dialog, GC gc, XFontSet font,
                        const char *text, int length, int x, int y) {
  Xutf8DrawString(connection, dialog, font, gc, x, y, text, length);
}

int love_platform_message(const char *title, const char *message,
                          const char *const *buttons, int count, int enter, int escape,
                          int kind, int attached) {
  Display *connection = XOpenDisplay(NULL);
  if (!connection) {
    return -1;
  }
  Window root = DefaultRootWindow(connection);
  int screen = DefaultScreen(connection), lines = 1;
  char **missing;
  int missing_count;
  char *default_text;
  XFontSet font =
      XCreateFontSet(connection, "fixed", &missing, &missing_count, &default_text);
  if (missing) {
    XFreeStringList(missing);
  }
  if (!font) {
    XCloseDisplay(connection);
    return -1;
  }
  const int padding = 18, button_h = 30, line_h = 20, gap = 8;
  int natural_width = 0, buttons_width = 0;
  int button_widths[24];
  for (int i = 0; i < count; i++) {
    int width = dialog_text_width(font, buttons[i], (int)strlen(buttons[i])) + 20;
    button_widths[i] = width < 50 ? 50 : width;
    buttons_width += button_widths[i] + (i ? gap : 0);
  }
  const char *line = message;
  for (;;) {
    const char *end = strchr(line, '\n');
    int length = end ? (int)(end - line) : (int)strlen(line);
    int width = dialog_text_width(font, line, length);
    if (width > natural_width) {
      natural_width = width;
    }
    if (!end) {
      break;
    }
    lines++;
    line = end + 1;
  }
  if (buttons_width > natural_width) {
    natural_width = buttons_width;
  }
  if (natural_width < 240) {
    natural_width = 240;
  }
  int width = natural_width + 2 * padding;
  int height = 3 * padding + lines * line_h + button_h;
  unsigned long white = WhitePixel(connection, screen),
                black = BlackPixel(connection, screen);
  Window dialog = XCreateSimpleWindow(
      connection, root, (DisplayWidth(connection, screen) - width) / 2,
      (DisplayHeight(connection, screen) - height) / 2, width, height, 1, black, white);
  Atom wm_delete = XInternAtom(connection, "WM_DELETE_WINDOW", False);
  const char *const types[] = {"info", "warning", "error"};
  Atom message_kind = XInternAtom(connection, "_ZIRAN_LOVE_MESSAGE_BOX", False);
  Atom utf8 = XInternAtom(connection, "UTF8_STRING", False);
  XChangeProperty(connection, dialog, message_kind, utf8, 8, PropModeReplace,
                  (const unsigned char *)types[kind], (int)strlen(types[kind]));
  XChangeProperty(connection, dialog, XInternAtom(connection, "_NET_WM_NAME", False),
                  utf8, 8, PropModeReplace, (const unsigned char *)title,
                  (int)strlen(title));
  XStoreName(connection, dialog, title);
  XSetWMProtocols(connection, dialog, &wm_delete, 1);
  if (attached && window) {
    XSetTransientForHint(connection, dialog, window);
    Atom modal = XInternAtom(connection, "_NET_WM_STATE_MODAL", False);
    XChangeProperty(connection, dialog, XInternAtom(connection, "_NET_WM_STATE", False),
                    XA_ATOM, 32, PropModeReplace, (unsigned char *)&modal, 1);
  }
  XSelectInput(connection, dialog,
               ExposureMask | ButtonPressMask | KeyPressMask | StructureNotifyMask);
  GC gc = XCreateGC(connection, dialog, 0, NULL);
  XMapRaised(connection, dialog);
  int bottom = height - button_h - padding, left = width - padding - buttons_width;
  int result = -1, done = 0;
  while (!done) {
    XEvent event;
    XNextEvent(connection, &event);
    switch (event.type) {
    case Expose: {
      const char *const colors[] = {"#2463a6", "#a57200", "#ad2929"};
      XColor requested, actual;
      if (XAllocNamedColor(connection, DefaultColormap(connection, screen),
                           colors[kind], &actual, &requested)) {
        XSetForeground(connection, gc, actual.pixel);
        XFillRectangle(connection, dialog, gc, 0, 0, width, 4);
        XFreeColors(connection, DefaultColormap(connection, screen), &actual.pixel, 1,
                    0);
      }
      XSetForeground(connection, gc, black);
      const char *at = message;
      for (int i = 0; i < lines; i++) {
        const char *end = strchr(at, '\n');
        dialog_text(connection, dialog, gc, font, at,
                    end ? (int)(end - at) : (int)strlen(at), padding,
                    padding + (i + 1) * line_h);
        if (!end) {
          break;
        }
        at = end + 1;
      }
      int x = left;
      for (int i = 0; i < count; i++) {
        XDrawRectangle(connection, dialog, gc, x, bottom, button_widths[i], button_h);
        if (i == enter) {
          XDrawRectangle(connection, dialog, gc, x + 2, bottom + 2,
                         button_widths[i] - 4, button_h - 4);
        }
        int length = (int)strlen(buttons[i]);
        int inset =
            (button_widths[i] - dialog_text_width(font, buttons[i], length)) / 2;
        dialog_text(connection, dialog, gc, font, buttons[i], length, x + inset,
                    bottom + 19);
        x += button_widths[i] + gap;
      }
      break;
    }
    case ButtonPress:
      if (event.xbutton.button == Button1 && event.xbutton.y >= bottom &&
          event.xbutton.y <= bottom + button_h) {
        int x = left;
        for (int i = 0; i < count; i++) {
          if (event.xbutton.x >= x && event.xbutton.x <= x + button_widths[i]) {
            result = i;
            done = 1;
            break;
          }
          x += button_widths[i] + gap;
        }
      }
      break;
    case KeyPress: {
      KeySym key = XLookupKeysym(&event.xkey, 0);
      if (key == XK_Return || key == XK_KP_Enter) {
        result = enter;
      }
      if (key == XK_Escape) {
        result = escape;
      }
      done = result >= 0;
      break;
    }
    case ClientMessage:
      if ((Atom)event.xclient.data.l[0] == wm_delete) {
        result = escape;
        done = 1;
      }
      break;
    case DestroyNotify:
      dialog = None;
      done = 1;
      break;
    }
  }
  XFreeGC(connection, gc);
  if (dialog) {
    XDestroyWindow(connection, dialog);
  }
  XFreeFontSet(connection, font);
  XCloseDisplay(connection);
  return result;
}

#endif
