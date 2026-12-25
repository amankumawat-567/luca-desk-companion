// Luca — up to five alarms: which rings next, snoozing, and giving up. Pure
// logic; the caller passes the time of day, saves the list and makes the noise.
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <time.h>

#define ALARM_MAX 5
#define ALARM_LABEL 16  // bytes, with the final zero
#define ALARM_SNOOZE_S (5 * 60)
#define ALARM_GIVE_UP_S (5 * 60)
#define ALARM_LATE_S 120  // still rings if the clock skipped past it by this much

typedef struct {
  uint8_t on, hour, minute;
  uint8_t days;  // bit 0 is Sunday; 0 rings once, then switches off
  char label[ALARM_LABEL];
} alarm_t;

typedef struct {
  uint8_t count;
  alarm_t at[ALARM_MAX];
} alarm_list_t;

typedef enum { ALARM_WAITING = 0, ALARM_RINGING, ALARM_SNOOZING } alarm_phase_t;

typedef struct {
  alarm_phase_t phase;
  alarm_t what;     // a copy: the list may change meanwhile
  time_t until;     // when it gives up, or rings again
  time_t checked;   // everything up to here has been dealt with; 0: nothing yet
  bool missed;      // `what` rang and nobody came
} alarm_state_t;

typedef enum { ALARM_NOTHING = 0, ALARM_STARTED, ALARM_MISSED } alarm_event_t;

// Call every frame while the time is known. When it says ALARM_STARTED the
// list may have changed (an alarm that rings once is off now), so save it.
alarm_event_t alarm_poll(alarm_state_t *s, alarm_list_t *list, time_t now);

void alarm_snooze(alarm_state_t *s, time_t now);
void alarm_stop(alarm_state_t *s);

// Somebody set the clock by hand: what it skipped is not to ring.
void alarm_clock_set(alarm_state_t *s, time_t now);

// The first moment after `after` at which it is due. 0 if it is off.
time_t alarm_next(const alarm_t *a, time_t after);

int alarm_add(alarm_list_t *list, const alarm_t *a);  // its place, or -1 when full
void alarm_remove(alarm_list_t *list, int i);
bool alarm_any_on(const alarm_list_t *list);
bool alarm_list_valid(const alarm_list_t *list);  // for what comes back from flash
