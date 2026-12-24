#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "time/alarm.h"

#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); failed = 1; } } while (0)
static int failed;

static time_t at(int y, int mo, int d, int h, int mi, int s) {
  struct tm t = {.tm_year = y - 1900, .tm_mon = mo - 1, .tm_mday = d, .tm_hour = h, .tm_min = mi, .tm_sec = s, .tm_isdst = -1};
  return mktime(&t);
}
static void zone(const char *tz) { setenv("TZ", tz, 1); tzset(); }

static alarm_list_t list;
static alarm_state_t st;
static time_t now;
static void begin(time_t t) { memset(&list, 0, sizeof list); memset(&st, 0, sizeof st); now = t; alarm_poll(&st, &list, now); }
static void add(int h, int m, int days, const char *label) {
  alarm_t a = {.on = 1, .hour = h, .minute = m, .days = days};
  strcpy(a.label, label);
  CHECK(alarm_add(&list, &a) >= 0);
}
// Runs second by second to `end`; counts what started, and when the last did.
static int started, missed;
static time_t last;
static void run(time_t end) {
  started = missed = 0;
  for (; now < end;) {
    now++;
    alarm_event_t e = alarm_poll(&st, &list, now);
    if (e == ALARM_STARTED) started++, last = now;
    if (e == ALARM_MISSED) missed++;
  }
}

int main(void) {
  zone("IST-5:30");
  // Thursday 24 December 2026. On the second, once, and then off.
  begin(at(2026, 12, 24, 22, 0, 0));
  add(6, 30, 0, "Gym");
  run(at(2026, 12, 25, 6, 30, 0));
  CHECK(started == 1 && last == at(2026, 12, 25, 6, 30, 0) && !list.at[0].on && !strcmp(st.what.label, "Gym"));
  alarm_stop(&st);
  run(at(2026, 12, 28, 0, 0, 0));
  CHECK(started == 0 && missed == 0 && !alarm_any_on(&list));

  // Midnight, across the new year.
  begin(at(2026, 12, 31, 23, 59, 0));
  add(0, 0, 127, "");
  run(at(2027, 1, 1, 0, 0, 0));
  CHECK(started == 1 && last == at(2027, 1, 1, 0, 0, 0));

  // Monday to Friday, from a Friday evening: three days of quiet.
  begin(at(2026, 12, 25, 20, 0, 0));
  add(7, 0, 0x3e, "Work");
  CHECK(alarm_next(&list.at[0], now) == at(2026, 12, 28, 7, 0, 0));
  run(at(2026, 12, 28, 6, 59, 59));
  CHECK(started == 0);
  run(at(2026, 12, 28, 7, 0, 0));
  CHECK(started == 1 && list.at[0].on);
  // One day a week: today's has just gone, so next week's.
  alarm_t thu = {.on = 1, .hour = 7, .days = 1 << 4};
  CHECK(alarm_next(&thu, at(2026, 12, 24, 7, 0, 0)) == at(2026, 12, 31, 7, 0, 0));

  // Snoozed twice, five minutes each, then stopped.
  begin(at(2026, 12, 24, 5, 59, 0));
  add(6, 0, 127, "Wake up");
  run(at(2026, 12, 24, 6, 0, 10));
  alarm_snooze(&st, now);
  run(at(2026, 12, 24, 6, 5, 9));
  CHECK(started == 0 && st.phase == ALARM_SNOOZING);
  run(at(2026, 12, 24, 6, 5, 10));
  CHECK(started == 1 && st.phase == ALARM_RINGING);
  alarm_snooze(&st, now);
  run(at(2026, 12, 24, 6, 10, 10));
  CHECK(started == 1);
  alarm_stop(&st);
  run(at(2026, 12, 25, 5, 59, 59));
  CHECK(started == 0 && missed == 0 && !st.missed);

  // Nobody comes: gives up after five minutes, and says so until the next one.
  run(at(2026, 12, 25, 6, 4, 59));
  CHECK(started == 1 && missed == 0);
  run(at(2026, 12, 25, 6, 5, 0));
  CHECK(missed == 1 && st.missed && st.phase == ALARM_WAITING && !strcmp(st.what.label, "Wake up"));

  // Two at the same minute ring as one; one during another's snooze takes over.
  begin(at(2026, 12, 24, 5, 59, 0));
  add(6, 0, 0, "A"); add(6, 0, 0, "B"); add(6, 3, 0, "C");
  run(at(2026, 12, 24, 6, 0, 5));
  CHECK(started == 1 && !strcmp(st.what.label, "A") && !list.at[0].on && !list.at[1].on);
  alarm_snooze(&st, now);
  run(at(2026, 12, 24, 6, 3, 1));
  CHECK(started == 1 && !strcmp(st.what.label, "C"));
  alarm_stop(&st);
  run(at(2026, 12, 24, 7, 0, 0));
  CHECK(started == 0);

  // Restarting: ten seconds late still rings, ten minutes late does not.
  begin(at(2026, 12, 24, 5, 0, 0));
  add(6, 0, 127, "");
  memset(&st, 0, sizeof st);
  CHECK(alarm_poll(&st, &list, at(2026, 12, 24, 6, 0, 10)) == ALARM_STARTED);
  memset(&st, 0, sizeof st);
  CHECK(alarm_poll(&st, &list, at(2026, 12, 24, 6, 10, 0)) == ALARM_NOTHING);

  // Wi-Fi puts the clock right: 30 s on, over the alarm; then 10 s back.
  begin(at(2026, 12, 24, 5, 59, 0));
  add(6, 0, 127, "");
  run(at(2026, 12, 24, 5, 59, 50));
  now += 30;
  CHECK(alarm_poll(&st, &list, now) == ALARM_STARTED);
  alarm_stop(&st);
  now = at(2026, 12, 24, 5, 59, 58);
  run(at(2026, 12, 24, 6, 30, 0));
  CHECK(started == 0);
  // The clock jumps an hour on: not rung for what it skipped. A day back: rings again.
  begin(at(2026, 12, 24, 5, 30, 0));
  add(6, 0, 127, "");
  now += 3600;
  CHECK(alarm_poll(&st, &list, now) == ALARM_NOTHING);
  now -= 86400;
  CHECK(alarm_poll(&st, &list, now) == ALARM_NOTHING);
  run(at(2026, 12, 24, 6, 0, 0));
  CHECK(started == 1);
  // Set by hand to just after it.
  begin(at(2026, 12, 24, 5, 59, 30));
  add(6, 0, 127, "");
  now += 60;
  alarm_clock_set(&st, now);
  run(now + 60);
  CHECK(started == 0);

  // Daylight saving in New York, 2027: 2:30 does not exist on 14 March, and
  // 1:30 happens twice on 7 November. Each rings exactly once.
  zone("EST5EDT,M3.2.0,M11.1.0");
  begin(at(2027, 3, 13, 12, 0, 0));
  add(2, 30, 127, "");
  run(at(2027, 3, 14, 12, 0, 0));
  CHECK(started == 1);
  alarm_stop(&st);
  run(at(2027, 3, 15, 2, 30, 0));
  CHECK(started == 1 && last == at(2027, 3, 15, 2, 30, 0));
  begin(at(2027, 11, 6, 12, 0, 0));
  add(1, 30, 127, ""); add(7, 0, 127, "");
  run(at(2027, 11, 7, 6, 59, 59));
  CHECK(started == 1);
  run(at(2027, 11, 7, 7, 0, 0));
  CHECK(started == 1 && last == at(2027, 11, 7, 7, 0, 0));

  // The list: five fit, and what comes back from flash is checked.
  begin(at(2026, 12, 24, 12, 0, 0));
  for (int i = 0; i < ALARM_MAX; i++) add(i, 0, 0, "x");
  CHECK(alarm_add(&list, &thu) == -1);
  alarm_remove(&list, 1);
  CHECK(list.count == 4 && list.at[1].hour == 2 && list.at[3].hour == 4 && alarm_list_valid(&list));
  list.at[2].hour = 24;
  CHECK(!alarm_list_valid(&list));
  list.at[2].hour = 2;
  memset(list.at[0].label, 'a', ALARM_LABEL);
  CHECK(!alarm_list_valid(&list));
  printf("alarm: %s\n", failed ? "FAIL" : "OK");
  return failed;
}
