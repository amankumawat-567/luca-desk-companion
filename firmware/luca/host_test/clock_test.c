//   cc -I../main -o /tmp/clock_test clock_test.c ../main/time/clock.c && /tmp/clock_test
#include <stdio.h>
#include "time/clock.h"

static int failed;
static void check(int y, int mo, int d, int h, int mi, clock_field_t f, int step, int y2, int mo2, int d2, int h2, int mi2) {
  struct tm t = {.tm_year = y - 1900, .tm_mon = mo - 1, .tm_mday = d, .tm_hour = h, .tm_min = mi, .tm_sec = 30};
  t = clock_step(t, f, step);
  if (t.tm_year + 1900 == y2 && t.tm_mon + 1 == mo2 && t.tm_mday == d2 && t.tm_hour == h2 && t.tm_min == mi2) return;
  failed = 1;
  printf("FAIL %d-%d-%d %d:%d field %d: got %d-%d-%d %d:%d\n", y, mo, d, h, mi, f, t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, t.tm_hour, t.tm_min);
}
int main(void) {
  check(2026, 12, 24, 23, 59, CLOCK_MINUTE, 1, 2026, 12, 24, 23, 0);  // the hour stays put
  check(2026, 12, 24, 23, 59, CLOCK_HOUR, 1, 2026, 12, 24, 0, 59);    // and the date
  check(2026, 12, 24, 0, 0, CLOCK_HOUR, -1, 2026, 12, 24, 23, 0);
  check(2026, 1, 31, 9, 5, CLOCK_MONTH, 1, 2026, 2, 28, 9, 5);
  check(2028, 1, 31, 9, 5, CLOCK_MONTH, 1, 2028, 2, 29, 9, 5);
  check(2028, 2, 29, 9, 5, CLOCK_YEAR, 1, 2029, 2, 28, 9, 5);
  check(2026, 2, 28, 9, 5, CLOCK_DAY, 1, 2026, 2, 1, 9, 5);
  check(2026, 1, 1, 9, 5, CLOCK_DAY, -1, 2026, 1, 31, 9, 5);
  check(2026, 12, 5, 9, 5, CLOCK_MONTH, 1, 2026, 1, 5, 9, 5);
  check(2026, 6, 5, 9, 5, CLOCK_YEAR, -1, 2099, 6, 5, 9, 5);
  printf("clock: %s\n", failed ? "FAIL" : "OK");
  return failed;
}
