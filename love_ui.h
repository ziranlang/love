#ifndef TAO_LOVE_UI_H
#define TAO_LOVE_UI_H

/* love.ui shows Ziran views inside a love game: the UI core lays them out,
   ui_platform.c measures text with love's fonts and ui_paint.c draws the
   resulting scene with love's renderer. */

#include "app.h"
#include "love.h"

LoveFont *love_ui_font(int stack, float size, int weight, int italic);
/* The letters of a scene's text in the order in which love draws them, one after the
   other from the left. The marks for the direction are not among them. Free it. */
char *love_ui_letters(const char *text);
/* The text produced by the key event being dispatched. */
void love_ui_typed(const char *text);
/* Paints the scene with its origin at X, Y, clipped to WIDTH by HEIGHT. */
void love_ui_paint(const App *scene, int x, int y, int width, int height);
void love_ui_paint_dispose(void);

#endif
