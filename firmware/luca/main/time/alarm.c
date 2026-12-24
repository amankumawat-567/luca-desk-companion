#include "time/alarm.h"

#include <string.h>

time_t alarm_next(const alarm_t *a, time_t after) {
  if (!a->on) return 0;
  struct tm today;
  localtime_r(&after, &today);
  // A week and a day, since today's may have gone by already.
  for (int d = 0; d <= 8; d++) {
    struct tm t = {.tm_year = today.tm_year, .tm_mon = today.tm_mon, .tm_mday = today.tm_mday + d,
                   .tm_hour = a->hour, .tm_min = a->minute, .tm_isdst = -1};
    const time_t due = mktime(&t);  // also fills in the weekday
    if (due > after && (!a->days || (a->days >> t.tm_wday & 1))) return due;
  }
  return 0;
}

static void ring(alarm_state_t *s, time_t now) {
  s->phase = ALARM_RINGING;
  s->until = now + ALARM_GIVE_UP_S;
  s->missed = false;
}

alarm_event_t alarm_poll(alarm_state_t *s, alarm_list_t *list, time_t now) {
  // Just started: look back a little, in case Luca was restarting on the minute.
  if (!s->checked) s->checked = now - 60;
  if (now < s->checked - ALARM_LATE_S) alarm_clock_set(s, now);
  if (now == s->checked) return ALARM_NOTHING;  // called many times a second
  if (now < s->checked && s->phase == ALARM_WAITING) return ALARM_NOTHING;  // set back a little: don't ring twice

  int due = -1;
  for (int i = 0; i < list->count; i++) {
    alarm_t *a = &list->at[i];
    const time_t t = alarm_next(a, s->checked);
    if (!t || t > now) continue;
    if (!a->days) a->on = 0;
    if (now - t <= ALARM_LATE_S && due < 0) due = i;
  }
  if (now > s->checked) s->checked = now;
  if (due >= 0) {
    // One that was ringing or snoozing gives way: answering this answers both.
    s->what = list->at[due];
    ring(s, now);
    return ALARM_STARTED;
  }
  if (s->phase == ALARM_SNOOZING && now >= s->until) {
    ring(s, now);
    return ALARM_STARTED;
  }
  if (s->phase == ALARM_RINGING && now >= s->until) {
    s->phase = ALARM_WAITING;
    s->missed = true;
    return ALARM_MISSED;
  }
  return ALARM_NOTHING;
}

void alarm_snooze(alarm_state_t *s, time_t now) {
  if (s->phase != ALARM_RINGING) return;
  s->phase = ALARM_SNOOZING;
  s->until = now + ALARM_SNOOZE_S;
}

void alarm_stop(alarm_state_t *s) { s->phase = ALARM_WAITING; }

void alarm_clock_set(alarm_state_t *s, time_t now) {
  // Keep what is ringing or snoozing the same distance away.
  if (s->phase != ALARM_WAITING && s->checked) s->until += now - s->checked;
  s->checked = now;
}

int alarm_add(alarm_list_t *list, const alarm_t *a) {
  if (list->count >= ALARM_MAX) return -1;
  list->at[list->count] = *a;
  return list->count++;
}

void alarm_remove(alarm_list_t *list, int i) {
  if (i < 0 || i >= list->count) return;
  list->count--;
  memmove(&list->at[i], &list->at[i + 1], (size_t)(list->count - i) * sizeof(alarm_t));
}

bool alarm_any_on(const alarm_list_t *list) {
  for (int i = 0; i < list->count; i++) {
    if (list->at[i].on) return true;
  }
  return false;
}

bool alarm_list_valid(const alarm_list_t *list) {
  if (list->count > ALARM_MAX) return false;
  for (int i = 0; i < list->count; i++) {
    const alarm_t *a = &list->at[i];
    if (a->on > 1 || a->hour > 23 || a->minute > 59 || a->days > 127 || !memchr(a->label, 0, ALARM_LABEL)) return false;
  }
  return true;
}
