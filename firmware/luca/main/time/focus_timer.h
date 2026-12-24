// Luca — the focus timer. It counts against the clock it's given rather
// than adding up frames, so it can't drift. Pure logic.
#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef enum { TIMER_READY = 0, TIMER_FOCUS, TIMER_BREAK, TIMER_PLAIN } timer_phase_t;  // plain: no break after it

#define TIMER_MAX_MS (24 * 3600 * 1000)

typedef struct {
  timer_phase_t phase;
  bool paused;
  int64_t end_ms;     // when it runs out, while running
  int32_t left_ms;    // what was left, while paused
  int32_t total_ms;   // up to TIMER_MAX_MS
} focus_timer_t;

void focus_timer_start(focus_timer_t *t, timer_phase_t phase, int32_t total_ms, int64_t now_ms);
void focus_timer_reset(focus_timer_t *t);
void focus_timer_toggle(focus_timer_t *t, int64_t now_ms);  // pause or resume

bool focus_timer_running(const focus_timer_t *t);
int32_t focus_timer_left_ms(const focus_timer_t *t, int64_t now_ms);

// Call every frame. When time runs out, resets and returns the phase that
// just ended; TIMER_READY otherwise.
timer_phase_t focus_timer_poll(focus_timer_t *t, int64_t now_ms);
