#ifndef LOVE_WINDOW_PLATFORM_H
#define LOVE_WINDOW_PLATFORM_H

#include "love.h"

enum {
  DISPLAY_UNKNOWN,
  DISPLAY_LANDSCAPE,
  DISPLAY_LANDSCAPE_FLIPPED,
  DISPLAY_PORTRAIT,
  DISPLAY_PORTRAIT_FLIPPED
};

enum {
  WINDOW_MOUSE_FOCUS,
  WINDOW_VISIBLE,
  WINDOW_MAXIMIZED,
  WINDOW_MINIMIZED,
  WINDOW_SLEEP_ENABLED
};

enum {
  WINDOW_MAXIMIZE,
  WINDOW_MINIMIZE,
  WINDOW_RESTORE,
  WINDOW_ATTENTION,
  WINDOW_SLEEP,
  WINDOW_VSYNC
};

enum { MESSAGE_INFO, MESSAGE_WARNING, MESSAGE_ERROR };

static inline int love_orientation(int width, int height, int flipped) {
  if (width <= 0 || height <= 0) {
    return DISPLAY_UNKNOWN;
  }
  return (height > width ? DISPLAY_PORTRAIT : DISPLAY_LANDSCAPE) + (flipped != 0);
}

typedef struct {
  int x, y, width, height, orientation;
  char name[128];
} LoveDisplay;

typedef struct {
  int width, height;
} LoveDisplayMode;

int love_platform_display_count(void);
int love_platform_display(int index, LoveDisplay *);
int love_platform_modes(int index, LoveDisplayMode **);
int love_platform_get_state(int state);
int love_platform_set_state(int action, int value);
int love_platform_get_position(int *x, int *y);
void love_platform_move(int x, int y, int index);
int love_platform_warp(int x, int y);
int love_platform_icon(const LoveImageData *data);
int love_platform_cursor(const LoveImageData *data, int x, int y);
int love_platform_message(const char *title, const char *message,
                          const char *const *buttons, int count, int enter, int escape,
                          int kind, int attached);

#endif
