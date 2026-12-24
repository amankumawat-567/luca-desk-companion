#include "time/clock.h"

#include <sys/time.h>

#define FIRST_YEAR 2026
#define LAST_YEAR 2099

#define FIRST_TIME 1767225600  // 1 Jan 2026, UTC

// The system clock starts from 1970 when power is lost.
bool clock_is_set(void) { return time(NULL) >= FIRST_TIME - 86400; }

struct tm clock_now(void) {
  time_t now = time(NULL);
  struct tm t;
  localtime_r(&now, &t);
  if (t.tm_year + 1900 < FIRST_YEAR) {
    t = (struct tm){.tm_year = FIRST_YEAR - 1900, .tm_mon = 0, .tm_mday = 1, .tm_hour = 12};
  }
  return t;
}

static int days_in_month(int year, int month) {
  static const int DAYS[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  bool leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
  return month == 1 && leap ? 29 : DAYS[month];
}

static int wrap(int v, int first, int last) { return v < first ? last : (v > last ? first : v); }

struct tm clock_step(struct tm t, clock_field_t field, int step) {
  int year = t.tm_year + 1900;
  switch (field) {
    case CLOCK_HOUR: t.tm_hour = wrap(t.tm_hour + step, 0, 23); break;
    case CLOCK_MINUTE:
      t.tm_min = wrap(t.tm_min + step, 0, 59);
      t.tm_sec = 0;
      break;
    case CLOCK_DAY: t.tm_mday = wrap(t.tm_mday + step, 1, days_in_month(year, t.tm_mon)); break;
    case CLOCK_MONTH: t.tm_mon = wrap(t.tm_mon + step, 0, 11); break;
    case CLOCK_YEAR: year = wrap(year + step, FIRST_YEAR, LAST_YEAR); break;
  }
  int days = days_in_month(year, t.tm_mon);
  if (t.tm_mday > days) t.tm_mday = days;  // 31 Jan, one month on
  t.tm_year = year - 1900;
  t.tm_isdst = -1;
  return t;
}

void clock_adjust(clock_field_t field, int step) {
  struct tm t = clock_step(clock_now(), field, step);
  struct timeval tv = {.tv_sec = mktime(&t)};
  settimeofday(&tv, NULL);
}
