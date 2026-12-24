#include "time/stopwatch.h"

int64_t stopwatch_ms(const stopwatch_t *s, int64_t now_ms) {
  return s->before_ms + (s->running ? now_ms - s->since_ms : 0);
}

void stopwatch_toggle(stopwatch_t *s, int64_t now_ms) {
  s->before_ms = stopwatch_ms(s, now_ms);
  s->since_ms = now_ms;
  s->running = !s->running;
}

void stopwatch_reset(stopwatch_t *s) { *s = (stopwatch_t){0}; }
