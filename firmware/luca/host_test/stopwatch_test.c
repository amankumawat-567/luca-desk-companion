#include <stdio.h>
#include "time/stopwatch.h"

#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); failed = 1; } } while (0)

int main(void) {
  int failed = 0;
  stopwatch_t s = {0};
  int64_t now = 4294960000;  // past where 32 bits would wrap
  CHECK(stopwatch_ms(&s, now) == 0);
  stopwatch_toggle(&s, now);
  CHECK(stopwatch_ms(&s, now + 600000) == 600000);
  now += 600000;
  stopwatch_toggle(&s, now);
  CHECK(!s.running && stopwatch_ms(&s, now + 99999) == 600000);
  now += 99999;
  stopwatch_toggle(&s, now);
  CHECK(stopwatch_ms(&s, now) == 600000 && stopwatch_ms(&s, now + 40 * 3600000LL) == 600000 + 40 * 3600000LL);
  stopwatch_reset(&s);
  CHECK(!s.running && stopwatch_ms(&s, now + 5) == 0);
  printf("stopwatch: %s\n", failed ? "FAIL" : "OK");
  return failed;
}
