#include "clipboard_x11.h"

#include <X11/Xatom.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

enum { CHUNK_SIZE = 65536 };

typedef struct Transfer {
  Window requestor;
  Atom destination;
  struct Transfer *next;
  size_t length, offset;
  unsigned char bytes[];
} Transfer;

static Display *display;
static Window owner;
static Atom clipboard, targets, utf8, incremental;
static char *owned;
static Transfer *transfers;

static void attach(Display *d, Window window) {
  if (!display) {
    display = d;
    owner = window;
    clipboard = XInternAtom(d, "CLIPBOARD", False);
    targets = XInternAtom(d, "TARGETS", False);
    utf8 = XInternAtom(d, "UTF8_STRING", False);
    incremental = XInternAtom(d, "INCR", False);
  }
}

void love_clipboard_set(Display *d, Window window, char *text) {
  attach(d, window);
  free(owned);
  owned = text;
  XSetSelectionOwner(display, clipboard, owner, CurrentTime);
  XFlush(display);
}

static void remove_transfer(Transfer **at) {
  Transfer *done = *at;
  *at = done->next;
  free(done);
}

void love_clipboard_close(void) {
  free(owned);
  owned = NULL;
  while (transfers) {
    remove_transfer(&transfers);
  }
  display = NULL;
}

static int write_text(Window requestor, Atom destination) {
  size_t length = strlen(owned);
  for (Transfer **at = &transfers; *at; at = &(*at)->next) {
    if ((*at)->requestor == requestor && (*at)->destination == destination) {
      remove_transfer(at);
      break;
    }
  }
  if (length <= CHUNK_SIZE) {
    XChangeProperty(display, requestor, destination, utf8, 8, PropModeReplace,
                    (const unsigned char *)owned, (int)length);
    return 1;
  }
  Transfer *transfer = malloc(sizeof *transfer + length);
  if (!transfer) {
    return 0;
  }
  *transfer = (Transfer){requestor, destination, transfers, length, 0};
  memcpy(transfer->bytes, owned, length);
  transfers = transfer;
  unsigned long size = length;
  if (requestor != owner) {
    XSelectInput(display, requestor, PropertyChangeMask | StructureNotifyMask);
  }
  XChangeProperty(display, requestor, destination, incremental, 32, PropModeReplace,
                  (const unsigned char *)&size, 1);
  return 1;
}

static void request(const XSelectionRequestEvent *event) {
  Atom destination = event->property ? event->property : event->target;
  XEvent response = {0};
  response.xselection = (XSelectionEvent){.type = SelectionNotify,
                                          .display = display,
                                          .requestor = event->requestor,
                                          .selection = clipboard,
                                          .target = event->target,
                                          .time = event->time};
  if (owned && event->target == targets) {
    Atom supported[] = {targets, utf8};
    XChangeProperty(display, event->requestor, destination, XA_ATOM, 32,
                    PropModeReplace, (const unsigned char *)supported, 2);
    response.xselection.property = destination;
  } else if (owned && event->target == utf8 &&
             write_text(event->requestor, destination)) {
    response.xselection.property = destination;
  }
  XSendEvent(display, event->requestor, False, NoEventMask, &response);
  XFlush(display);
}

static void send_chunk(const XPropertyEvent *event) {
  for (Transfer **at = &transfers; *at; at = &(*at)->next) {
    Transfer *transfer = *at;
    if (transfer->requestor != event->window || transfer->destination != event->atom) {
      continue;
    }
    size_t length = transfer->length - transfer->offset;
    if (length > CHUNK_SIZE) {
      length = CHUNK_SIZE;
    }
    XChangeProperty(display, transfer->requestor, transfer->destination, utf8, 8,
                    PropModeReplace, transfer->bytes + transfer->offset, (int)length);
    transfer->offset += length;
    if (!length) {
      remove_transfer(at);
    }
    XFlush(display);
    break;
  }
}

void love_clipboard_event(const XEvent *event) {
  if (!display) {
    return;
  }
  if (event->type == SelectionRequest &&
      event->xselectionrequest.selection == clipboard) {
    request(&event->xselectionrequest);
  } else if (event->type == SelectionClear &&
             event->xselectionclear.selection == clipboard &&
             XGetSelectionOwner(display, clipboard) != owner) {
    free(owned);
    owned = NULL;
  } else if (event->type == PropertyNotify &&
             event->xproperty.state == PropertyDelete) {
    send_chunk(&event->xproperty);
  } else if (event->type == DestroyNotify) {
    Transfer **at = &transfers;
    while (*at) {
      if ((*at)->requestor == event->xdestroywindow.window) {
        remove_transfer(at);
      } else {
        at = &(*at)->next;
      }
    }
  }
}

/* Asks the selection owner for UTF-8 text and waits up to one second for
   its reply. Incremental transfers are read chunk by chunk. */
char *love_clipboard_get(Display *d, Window window) {
  attach(d, window);
  Window current = XGetSelectionOwner(display, clipboard);
  if (current == None) {
    return NULL;
  }
  if (current == owner) {
    return owned ? strdup(owned) : NULL;
  }
  Atom property = XInternAtom(display, "LOVE_CLIPBOARD", False);
  XDeleteProperty(display, owner, property);
  XConvertSelection(display, clipboard, utf8, property, owner, CurrentTime);
  XFlush(display);
  struct timespec start, now, pause = {0, 2000000};
  clock_gettime(CLOCK_MONOTONIC, &start);
  XEvent event;
  int answered = 0, incremental_reply = 0;
  char *text = NULL;
  size_t length = 0;
  for (;;) {
    clock_gettime(CLOCK_MONOTONIC, &now);
    if ((now.tv_sec - start.tv_sec) * 1000 + (now.tv_nsec - start.tv_nsec) / 1000000 >
        1000) {
      break;
    }
    if (!answered) {
      if (!XCheckTypedWindowEvent(display, owner, SelectionNotify, &event)) {
        nanosleep(&pause, NULL);
        continue;
      }
      if (event.xselection.property == None) {
        return NULL;
      }
      answered = 1;
    } else if (!XCheckTypedWindowEvent(display, owner, PropertyNotify, &event) ||
               event.xproperty.atom != property ||
               event.xproperty.state != PropertyNewValue) {
      nanosleep(&pause, NULL);
      continue;
    }
    Atom type;
    int format;
    unsigned long items, after;
    unsigned char *data = NULL;
    if (XGetWindowProperty(display, owner, property, 0, 1 << 24, True, AnyPropertyType,
                           &type, &format, &items, &after, &data) != Success) {
      break;
    }
    if (type == incremental) {
      incremental_reply = 1;
      XFree(data);
      continue;
    }
    size_t size = data && format == 8 ? (size_t)items : 0;
    char *grown = realloc(text, length + size + 1);
    if (!grown) {
      XFree(data);
      break;
    }
    text = grown;
    memcpy(text + length, data, size);
    length += size;
    text[length] = 0;
    XFree(data);
    if (!incremental_reply || !size) {
      return text;
    }
  }
  free(text);
  return NULL;
}
