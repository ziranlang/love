/* Xdnd v3-v5 copy target. The game never supplies a path to this provider. */
#include "file.h"
#include <sys/stat.h>

static struct {
  Atom enter, leave, position, status, drop, finished, selection, types, uris, copy,
      property;
  Window source;
  int accepts, pending;
} xdnd;

static void drop_init(void) {
  xdnd.source = None;
  xdnd.enter = XInternAtom(display, "XdndEnter", False);
  xdnd.leave = XInternAtom(display, "XdndLeave", False);
  xdnd.position = XInternAtom(display, "XdndPosition", False);
  xdnd.status = XInternAtom(display, "XdndStatus", False);
  xdnd.drop = XInternAtom(display, "XdndDrop", False);
  xdnd.finished = XInternAtom(display, "XdndFinished", False);
  xdnd.selection = XInternAtom(display, "XdndSelection", False);
  xdnd.types = XInternAtom(display, "XdndTypeList", False);
  xdnd.uris = XInternAtom(display, "text/uri-list", False);
  xdnd.copy = XInternAtom(display, "XdndActionCopy", False);
  xdnd.property = XInternAtom(display, "_ZIRAN_LOVE_DROP", False);
  unsigned long version = 5;
  XChangeProperty(display, window, XInternAtom(display, "XdndAware", False), XA_ATOM,
                  32, PropModeReplace, (unsigned char *)&version, 1);
}

static int drop_offers_uris(const long *data) {
  if (!(data[1] & 1)) {
    return (Atom)data[2] == xdnd.uris || (Atom)data[3] == xdnd.uris ||
           (Atom)data[4] == xdnd.uris;
  }
  Atom type;
  int format, found = 0;
  unsigned long count, remaining;
  unsigned char *bytes = NULL;
  if (XGetWindowProperty(display, xdnd.source, xdnd.types, 0, 1024, False, XA_ATOM,
                         &type, &format, &count, &remaining, &bytes) == Success &&
      type == XA_ATOM && format == 32) {
    for (unsigned long i = 0; i < count; ++i) {
      if (((Atom *)bytes)[i] == xdnd.uris) {
        found = 1;
      }
    }
  }
  XFree(bytes);
  return found;
}

static void drop_reply(Atom message, int accepted) {
  XEvent reply = {0};
  reply.xclient.type = ClientMessage;
  reply.xclient.window = xdnd.source;
  reply.xclient.message_type = message;
  reply.xclient.format = 32;
  reply.xclient.data.l[0] = window;
  reply.xclient.data.l[1] = accepted;
  reply.xclient.data.l[message == xdnd.status ? 4 : 2] = accepted ? xdnd.copy : None;
  XSendEvent(display, xdnd.source, False, NoEventMask, &reply);
  XFlush(display);
  if (message == xdnd.finished) {
    xdnd.source = None;
  }
}

static void drop_message(const XClientMessageEvent *event) {
  const long *data = event->data.l;
  Window source = (Window)data[0];
  if (event->format != 32 || !source) {
    return;
  }
  if (event->message_type == xdnd.enter) {
    xdnd.source = source;
    xdnd.pending = 0;
    xdnd.accepts = ((unsigned long)data[1] >> 24) >= 3 && drop_offers_uris(data);
  } else if (source == xdnd.source) {
    if (event->message_type == xdnd.leave) {
      xdnd.source = None;
    } else if (event->message_type == xdnd.position) {
      drop_reply(xdnd.status, xdnd.accepts);
    } else if (event->message_type == xdnd.drop && !xdnd.pending) {
      if (!xdnd.accepts || XGetSelectionOwner(display, xdnd.selection) != source) {
        drop_reply(xdnd.finished, 0);
        return;
      }
      xdnd.pending = 1;
      XConvertSelection(display, xdnd.selection, xdnd.uris, xdnd.property, window,
                        (Time)data[2]);
      XFlush(display);
    }
  }
}

static int drop_uri(ZxRuntime *r, const char *uri) {
  if (strpbrk(uri, "?#")) {
    return 0;
  }
  char *host = NULL;
  char *path = g_filename_from_uri(uri, &host, NULL);
  FILE *stream = NULL;
  if (path && (!host || !*host || !g_ascii_strcasecmp(host, "localhost")) &&
      g_file_test(path, G_FILE_TEST_IS_REGULAR)) {
    stream = fopen(path, "rb");
    struct stat info;
    if (stream && (fstat(fileno(stream), &info) || !S_ISREG(info.st_mode))) {
      fclose(stream);
      stream = NULL;
    }
    if (stream) {
      love_drop_file(r, path, stream, NULL, 0);
    }
  }
  g_free(host);
  g_free(path);
  return stream != NULL;
}

static void drop_selection(ZxRuntime *r, const XSelectionEvent *event) {
  if (!xdnd.source || !xdnd.pending || event->selection != xdnd.selection ||
      event->target != xdnd.uris) {
    return;
  }
  int accepted = 0, format;
  Atom type;
  unsigned long count, remaining;
  unsigned char *bytes = NULL;
  if (event->property == xdnd.property &&
      XGetWindowProperty(display, window, xdnd.property, 0, 262144, True, xdnd.uris,
                         &type, &format, &count, &remaining, &bytes) == Success &&
      type == xdnd.uris && format == 8 && count && !remaining &&
      !memchr(bytes, 0, count)) {
    char **uris = g_uri_list_extract_uris((const char *)bytes);
    for (size_t i = 0; uris[i]; ++i) {
      accepted |= drop_uri(r, uris[i]);
    }
    g_strfreev(uris);
  }
  XFree(bytes);
  XDeleteProperty(display, window, xdnd.property);
  drop_reply(xdnd.finished, accepted);
}
