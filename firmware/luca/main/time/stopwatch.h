// Luca — the stopwatch. Counts from the clock it is given, so it can't drift.
#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef struct {
  bool running;
  int64_t since_ms;   // when it was last started
  int64_t before_ms;  // what it had counted by then
} stopwatch_t;

int64_t stopwatch_ms(const stopwatch_t *s, int64_t now_ms);
void stopwatch_toggle(stopwatch_t *s, int64_t now_ms);  // start or pause
void stopwatch_reset(stopwatch_t *s);
