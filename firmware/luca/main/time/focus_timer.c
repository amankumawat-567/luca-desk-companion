#include "time/focus_timer.h"

void focus_timer_start(focus_timer_t *t, timer_phase_t phase, int32_t total_ms, int64_t now_ms) {
  *t = (focus_timer_t){.phase = phase, .total_ms = total_ms, .end_ms = now_ms + total_ms};
}

void focus_timer_reset(focus_timer_t *t) { *t = (focus_timer_t){0}; }

bool focus_timer_running(const focus_timer_t *t) { return t->phase != TIMER_READY && !t->paused; }

int32_t focus_timer_left_ms(const focus_timer_t *t, int64_t now_ms) {
  if (t->phase == TIMER_READY) return 0;
  if (t->paused) return t->left_ms;
  return t->end_ms > now_ms ? (int32_t)(t->end_ms - now_ms) : 0;
}

void focus_timer_toggle(focus_timer_t *t, int64_t now_ms) {
  if (t->phase == TIMER_READY) return;
  if (t->paused) t->end_ms = now_ms + t->left_ms;
  else t->left_ms = focus_timer_left_ms(t, now_ms);
  t->paused = !t->paused;
}

timer_phase_t focus_timer_poll(focus_timer_t *t, int64_t now_ms) {
  if (!focus_timer_running(t) || now_ms < t->end_ms) return TIMER_READY;
  timer_phase_t ended = t->phase;
  focus_timer_reset(t);
  return ended;
}
