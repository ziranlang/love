#ifndef TAO_LOVE_CLIPBOARD_X11_H
#define TAO_LOVE_CLIPBOARD_X11_H

#include <X11/Xlib.h>

/* Takes ownership of the allocated clipboard text. */
void love_clipboard_set(Display *, Window, char *text);
void love_clipboard_event(const XEvent *event);
void love_clipboard_close(void);

#endif
