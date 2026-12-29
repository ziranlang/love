#include "love.h"

#include <time.h>

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#include <math.h>
#endif

static double start_time, last_step, delta, fps_time, average;
static int frames, fps;

static double now(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}

double love_time(void) {
  if (!start_time) {
    start_time = now();
  }
  return now() - start_time;
}

double love_timer_step(void) {
  double current = love_time();
  delta = last_step ? current - last_step : 0;
  last_step = current;
  frames++;
  if (current - fps_time >= 1) {
    fps = (int)(frames / (current - fps_time) + 0.5);
    average = (current - fps_time) / frames;
    fps_time = current;
    frames = 0;
  }
  return delta;
}

LOVE_NATIVE(get_time) {
  (void)r;
  (void)self;
  (void)args;
  (void)n;
  return zx_number(love_time());
}

LOVE_NATIVE(get_delta) {
  (void)r;
  (void)self;
  (void)args;
  (void)n;
  return zx_number(delta);
}

LOVE_NATIVE(get_fps) {
  (void)r;
  (void)self;
  (void)args;
  (void)n;
  return zx_number(fps);
}

LOVE_NATIVE(get_average_delta) {
  (void)r;
  (void)self;
  (void)args;
  (void)n;
  return zx_number(average);
}

LOVE_NATIVE(step) {
  (void)r;
  (void)self;
  (void)args;
  (void)n;
  return zx_number(love_timer_step());
}

LOVE_NATIVE(timer_sleep) {
  (void)self;
  double seconds = love_number(r, args, n, 0, "sleep");
  if (seconds > 0) {
#ifdef LOVE_CANNOT_WAIT
    love_cannot_wait("love.timer.sleep");
#elif defined(__EMSCRIPTEN__)
    emscripten_sleep((unsigned)ceil(seconds * 1000));
#else
    struct timespec t = {(time_t)seconds, (long)((seconds - (time_t)seconds) * 1e9)};
    nanosleep(&t, NULL);
#endif
  }
  return love_nothing(r);
}

const LoveFunction love_timer_functions[] = {
    {"timer", "getTime", get_time},
    {"timer", "getDelta", get_delta},
    {"timer", "getFPS", get_fps},
    {"timer", "getAverageDelta", get_average_delta},
    {"timer", "step", step},
    {"timer", "sleep", timer_sleep},
    {NULL, NULL, NULL}};
