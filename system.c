#include "love.h"

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#elif defined(_WIN32)
#include "platform/windows/host.h"
#include <shellapi.h>
#else
#include <spawn.h>
#include <sys/wait.h>
#endif
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#if !defined(__EMSCRIPTEN__) && !defined(_WIN32)
extern char **environ;
#elif defined(__EMSCRIPTEN__)
EM_JS_DEPS(love_web_system_dependencies, "$stringToNewUTF8,$UTF8ToString");

// clang-format off
EM_JS(int, browser_processors, (), { return navigator.hardwareConcurrency || 1; });
EM_JS(int, browser_open_url, (const char *url), {
  const opened = window.open(UTF8ToString(url), '_blank');
  if (opened) opened.opener = null;
  return !!opened;
});
EM_JS(char *, browser_locale, (int index), {
  const languages = navigator.languages;
  return index < languages.length ? stringToNewUTF8(languages[index]) : 0;
});
EM_JS(char *, browser_url_parameter, (const char *name), {
  const value = new URLSearchParams(window.location.search).get(UTF8ToString(name));
  return value === null ? 0 : stringToNewUTF8(value);
});
EM_JS(void, browser_vibrate, (double seconds), {
  if (navigator.vibrate) navigator.vibrate(Math.max(0, seconds * 1000));
});
// clang-format on
#endif

LOVE_NATIVE(get_os) {
  (void)self;
  (void)args;
  (void)n;
#ifdef __EMSCRIPTEN__
  return love_text(r, "Web");
#elif defined(__ANDROID__)
  return love_text(r, "Android");
#elif defined(_WIN32)
  return love_text(r, "Windows");
#else
  return love_text(r, "Linux");
#endif
}

LOVE_NATIVE(get_processor_count) {
  (void)r;
  (void)self;
  (void)args;
  (void)n;
#ifdef __EMSCRIPTEN__
  long count = browser_processors();
#elif defined(_WIN32)
  DWORD count = GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
#else
  long count = sysconf(_SC_NPROCESSORS_ONLN);
#endif
  return zx_number(count > 0 ? (double)count : 1);
}

LOVE_NATIVE(has_clipboard_text) {
  (void)self;
  (void)args;
  (void)n;
  char *text = love_clipboard_read();
  int has = text && *text;
  free(text);
  return zx_boolean(has);
}

LOVE_NATIVE(open_url) {
  (void)self;
#ifdef __EMSCRIPTEN__
  char *url = love_string(r, args, n, 0, NULL, "openURL");
  int ok = browser_open_url(url);
  free(url);
  return zx_boolean(ok);
#elif defined(__ANDROID__)
  char *url = love_string(r, args, n, 0, NULL, "openURL");
  int ok = love_android_open_url(url);
  free(url);
  return zx_boolean(ok);
#elif defined(_WIN32)
  char *url = love_string(r, args, n, 0, NULL, "openURL");
  WCHAR *wide = zx_windows_wide(url);
  int ok = wide &&
           (INT_PTR)ShellExecuteW(NULL, L"open", wide, NULL, NULL, SW_SHOWNORMAL) > 32;
  free(wide);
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
#ifdef __EMSCRIPTEN__
  for (int i = 0;; i++) {
    char *locale = browser_locale(i);
    if (!locale) {
      break;
    }
    zx_table_set(r, locales, zx_number(i + 1), love_text(r, locale));
    free(locale);
  }
#elif defined(_WIN32)
  ULONG count, size = 0;
  if (GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &count, NULL, &size) && size) {
    WCHAR *languages = malloc((size_t)size * sizeof *languages);
    if (languages &&
        GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &count, languages, &size)) {
      WCHAR *at = languages;
      for (ULONG i = 0; i < count && *at; i++, at += wcslen(at) + 1) {
        char *locale = zx_windows_utf8(at);
        if (locale) {
          zx_table_set(r, locales, zx_number(i + 1), love_text(r, locale));
          free(locale);
        }
      }
    }
    free(languages);
  }
#else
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
#endif
  return locales;
}

LOVE_NATIVE(get_url_parameter) {
  (void)self;
  char *name = love_string(r, args, n, 0, NULL, "getURLParameter");
#ifdef __EMSCRIPTEN__
  char *parameter = browser_url_parameter(name);
  ZxValue value = parameter ? love_text(r, parameter) : zx_void();
  free(parameter);
#else
  ZxValue value = zx_void();
#endif
  free(name);
  return value;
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
#ifdef __EMSCRIPTEN__
  browser_vibrate(love_optional(args, n, 0, 0.5, "vibrate"));
#else
  (void)args;
  (void)n;
#endif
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
    {"system", "getURLParameter", get_url_parameter},
    {"system", "setClipboardText", set_clipboard_text},
    {"system", "getClipboardText", get_clipboard_text},
    {"system", "hasClipboardText", has_clipboard_text},
    {"system", "getPowerInfo", get_power_info},
    {"system", "vibrate", vibrate},
    {NULL, NULL, NULL}};
