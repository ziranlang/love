#include "love.h"

#include <spawn.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;

LOVE_NATIVE(get_os) {
  (void)self;
  (void)args;
  (void)n;
#ifdef __ANDROID__
  return love_text(r, "Android");
#else
  return love_text(r, "Linux");
#endif
}

LOVE_NATIVE(get_processor_count) {
  (void)r;
  (void)self;
  (void)args;
  (void)n;
  long count = sysconf(_SC_NPROCESSORS_ONLN);
  return zx_number(count > 0 ? (double)count : 1);
}

LOVE_NATIVE(open_url) {
  (void)self;
#ifdef __ANDROID__
  char *url = love_string(r, args, n, 0, NULL, "openURL");
  int ok = love_android_open_url(url);
  free(url);
  return zx_boolean(ok);
#else
  char *url = love_string(r, args, n, 0, NULL, "openURL");
  char *argv[] = {"xdg-open", url, NULL};
  pid_t pid;
  int ok = posix_spawnp(&pid, "xdg-open", NULL, NULL, argv, environ) == 0;
  free(url);
  return zx_boolean(ok);

#endif
}

LOVE_NATIVE(get_preferred_locales) {
  (void)self;
  (void)args;
  (void)n;
  ZxValue locales = zx_table(r, 1, 0);
  const char *lang = getenv("LC_ALL");
  if (!lang || !*lang) {
    lang = getenv("LC_MESSAGES");
  }
  if (!lang || !*lang) {
    lang = getenv("LANG");
  }
  if (lang && *lang && strcmp(lang, "C") && strcmp(lang, "POSIX")) {
    char locale[64];
    size_t length = strcspn(lang, ".@");
    snprintf(locale, sizeof locale, "%.*s", (int)length, lang);
    for (char *c = locale; *c; c++) {
      if (*c == '_') {
        *c = '-';
      }
    }
    zx_table_set(r, locales, zx_number(1), love_text(r, locale));
  }
  return locales;
}

LOVE_NATIVE(get_power_info) {
  (void)self;
  (void)args;
  (void)n;
  ZxValue values[] = {love_text(r, "unknown"), zx_void(), zx_void()};
  return zx_lua_pack(r, values, 3);
}

LOVE_NATIVE(vibrate) {
  (void)self;
  (void)args;
  (void)n;
  return love_nothing(r);
}

LOVE_NATIVE(set_clipboard_text) {
  char *text = love_string(r, args, n, 0, NULL, "setClipboardText");
  love_boot(r);
  love_clipboard_write(text);
  return love_nothing(r);
}

LOVE_NATIVE(get_clipboard_text) {
  (void)args;
  (void)n;
  love_boot(r);
  char *text = love_clipboard_read();
  ZxValue value = zx_lua_string(r, text ? text : "", text ? strlen(text) : 0);
  free(text);
  return value;
}

const LoveFunction love_system_functions[] = {
    {"system", "getOS", get_os},
    {"system", "getProcessorCount", get_processor_count},
    {"system", "openURL", open_url},
    {"system", "getPreferredLocales", get_preferred_locales},
    {"system", "setClipboardText", set_clipboard_text},
    {"system", "getClipboardText", get_clipboard_text},
    {"system", "getPowerInfo", get_power_info},
    {"system", "vibrate", vibrate},
    {NULL, NULL, NULL}};
