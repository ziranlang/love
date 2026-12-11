#ifndef ZIRAN_LOVE_KEYBOARD_STATE_H
#define ZIRAN_LOVE_KEYBOARD_STATE_H

/* LÖVE 11.5 names, including its historical thsousandsseparator spelling. */
extern const char *const love_key_names[];
extern const char *const love_scancode_names[];
int love_key_valid(const char *name);
int love_scancode_index(const char *name);
void love_key_set(const char *key, const char *scancode, int down);
void love_key_clear(void);
int love_key_down(const char *key);
int love_scancode_down(const char *scancode);

#endif
