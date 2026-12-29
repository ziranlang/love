#include "love.h"
#include "power_supply.h"

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#elif defined(_WIN32)
#include "platform/windows/host.h"
#include <shellapi.h>
#else
#include <dirent.h>
#include <spawn.h>
#include <sys/wait.h>
#endif
#include <ctype.h>
#include <math.h>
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
#ifndef LOVE_CANNOT_WAIT
EM_ASYNC_JS(int, browser_power, (double *percent, double *seconds, int present,
    int charging, int charged, int discharging), {
  if (!navigator.getBattery) return 0;
  try {
    const battery = await navigator.getBattery();
    HEAPF64[percent / 8] = Math.round(battery.level * 100);
    if (!battery.charging && Number.isFinite(battery.dischargingTime)) {
      HEAPF64[seconds / 8] = battery.dischargingTime;
    }
    return present | (battery.charging ? (battery.level === 1 ? charged : charging) : discharging);
  } catch (_) {
    return 0;
  }
});
#endif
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

#if !defined(__EMSCRIPTEN__) && !defined(_WIN32) && !defined(__ANDROID__)
/* The embedded UI and love.system.openURL use the same desktop launcher.
   The caller has already validated the scheme. Pass the URL as one argument. */
int love_posix_open_url(const char *url) {
  char *argv[] = {"xdg-open", (char *)url, NULL};
  pid_t pid;
  return posix_spawnp(&pid, "xdg-open", NULL, NULL, argv, environ);
}
#endif

LOVE_NATIVE(open_url) {
  (void)self;
  char *url = love_string(r, args, n, 0, NULL, "openURL");
  const unsigned char *p = (const unsigned char *)url;
  if (isalpha(*p)) {
    do {
      p++;
    } while (isalnum(*p) || *p == '+' || *p == '-' || *p == '.');
  }
  if (*p != ':' || p == (const unsigned char *)url || !p[1]) {
    free(url);
    return zx_boolean(0);
  }
#ifdef __EMSCRIPTEN__
  int ok = browser_open_url(url);
#elif defined(__ANDROID__)
  int ok = love_android_open_url(url);
#elif defined(_WIN32)
  WCHAR *wide = zx_windows_wide(url);
  int ok = wide &&
           (INT_PTR)ShellExecuteW(NULL, L"open", wide, NULL, NULL, SW_SHOWNORMAL) > 32;
  free(wide);
#else
  int ok = love_posix_open_url(url) == 0;
#endif
  free(url);
  return zx_boolean(ok);
}

LOVE_NATIVE(get_preferred_locales) {
  (void)self;
  (void)args;
  (void)n;
  ZxValue locales = zlua_table(r, 1, 0);
#ifdef __EMSCRIPTEN__
  for (int i = 0;; i++) {
    char *locale = browser_locale(i);
    if (!locale) {
      break;
    }
    zlua_table_set(r, locales, zx_number(i + 1), love_text(r, locale));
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
          zlua_table_set(r, locales, zx_number(i + 1), love_text(r, locale));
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
    zlua_table_set(r, locales, zx_number(1), love_text(r, locale));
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

#if !defined(__EMSCRIPTEN__) && !defined(_WIN32)
static ZxPowerReading linux_power(void) {
  DIR *devices = opendir("/sys/class/power_supply");
  ZxPowerReading result = {0, -1, -1};
  if (!devices) {
    return result;
  }
  int batteries = 0, counted = 0, full = 0, incomplete = 0;
  double capacities = 0, time = -1;
  struct dirent *device;
  while ((device = readdir(devices))) {
    if (device->d_name[0] == '.') {
      continue;
    }
    char path[512];
    snprintf(path, sizeof path, "/sys/class/power_supply/%s/uevent", device->d_name);
    FILE *file = fopen(path, "r");
    if (!file) {
      incomplete = 1;
      continue;
    }
    char text[4096];
    size_t length = fread(text, 1, sizeof text, file);
    int valid = !ferror(file) && length < sizeof text;
    fclose(file);
    if (!valid) {
      incomplete = 1;
      continue;
    }
    ZxPowerReading reading = zx_power_parse_uevent(text, length);
    result.flags |= reading.flags;
    if (reading.flags & ZX_POWER_PRESENT) {
      batteries++;
      full += !!(reading.flags & ZX_POWER_INPUT_CHARGED);
      if (reading.percent >= 0) {
        capacities += reading.percent;
        counted++;
      }
      time = reading.seconds;
    }
  }
  closedir(devices);
  if (!batteries) {
    result.flags = incomplete ? 0 : ZX_POWER_ABSENT;
    return result;
  }
  if (counted == batteries && !incomplete) {
    result.percent = round(capacities / counted);
  }
  if (batteries == 1 && !incomplete) {
    result.seconds = time;
  }
  if (full != batteries && !(result.flags & ZX_POWER_ONLINE)) {
    result.flags &= ~ZX_POWER_INPUT_CHARGED;
  } else if (result.flags & ZX_POWER_ONLINE) {
    result.flags |= ZX_POWER_INPUT_CHARGED;
  }
  return result;
}
#endif

LOVE_NATIVE(get_power_info) {
  static const char *const states[] = {"unknown", "battery", "nobattery", "charging",
                                       "charged"};
  ZxPowerReading reading = {0, -1, -1};
  if (!love_is_nil(love_argument(args, n, 0))) {
    size_t length;
    char *record = love_string(r, args, n, 0, &length, "getPowerInfo");
    reading = zx_power_parse_uevent(record, length);
    free(record);
  } else {
#ifdef LOVE_CANNOT_WAIT
    love_cannot_wait("love.system.getPowerInfo");
#elif defined(__EMSCRIPTEN__)
    reading.flags = (unsigned)browser_power(
        &reading.percent, &reading.seconds, ZX_POWER_PRESENT, ZX_POWER_INPUT_CHARGING,
        ZX_POWER_INPUT_CHARGED, ZX_POWER_INPUT_DISCHARGING);
#elif defined(_WIN32)
    SYSTEM_POWER_STATUS power;
    if (GetSystemPowerStatus(&power) && power.BatteryFlag != 255) {
      reading.flags = power.BatteryFlag & 128 ? ZX_POWER_ABSENT : ZX_POWER_PRESENT;
      reading.flags |= power.BatteryFlag & 8 ? ZX_POWER_INPUT_CHARGING : 0;
      reading.flags |= power.ACLineStatus == 1 ? ZX_POWER_INPUT_CHARGED : 0;
      reading.flags |= power.ACLineStatus == 0 ? ZX_POWER_INPUT_DISCHARGING : 0;
      reading.percent = power.BatteryLifePercent <= 100 ? power.BatteryLifePercent : -1;
      reading.seconds =
          power.BatteryLifeTime != (DWORD)-1 ? power.BatteryLifeTime : -1.0;
    }
#else
    reading = linux_power();
#endif
  }
  ZxPowerState state = zx_power_state(reading.flags);
  ZxValue values[] = {love_text(r, states[state]),
                      reading.percent < 0 || state == ZX_POWER_NONE
                          ? zx_void()
                          : zx_number(reading.percent),
                      reading.seconds < 0 || state != ZX_POWER_BATTERY
                          ? zx_void()
                          : zx_number(floor(reading.seconds))};
  return zlua_pack(r, values, 3);
}

LOVE_NATIVE(has_background_music) {
  return zx_boolean(0);
}

LOVE_NATIVE(vibrate) {
  (void)self;
  double seconds = love_optional(r, args, n, 0, 0.5, "vibrate");
  if (!isfinite(seconds) || seconds < 0) {
    zx_error("Invalid vibration duration");
  }
#ifdef __EMSCRIPTEN__
  browser_vibrate(seconds);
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
  ZxValue value = zx_byte_string(r, text ? text : "", text ? strlen(text) : 0);
  free(text);
  return value;
}

const LoveFunction love_system_functions[] = {
    {"system", "getOS", get_os},
    {"system", "getProcessorCount", get_processor_count},
    {"system", "hasBackgroundMusic", has_background_music},
    {"system", "openURL", open_url},
    {"system", "getPreferredLocales", get_preferred_locales},
    {"system", "getURLParameter", get_url_parameter},
    {"system", "setClipboardText", set_clipboard_text},
    {"system", "getClipboardText", get_clipboard_text},
    {"system", "hasClipboardText", has_clipboard_text},
    {"system", "getPowerInfo", get_power_info},
    {"system", "vibrate", vibrate},
    {NULL, NULL, NULL}};
