#include <stdio.h>
#include "board/low_battery.h"

// Feeds readings, one a look; returns how many looks until `low` changed, or -1.
static int feed(low_battery_t *b, const int *mv, int n, bool on_computer) {
  for (int i = 0; i < n; i++) if (low_battery_look(b, mv[i], on_computer)) return i + 1;
  return -1;
}
#define FEED(b, on, ...) feed(b, (const int[]){__VA_ARGS__}, sizeof((int[]){__VA_ARGS__}) / sizeof(int), on)

int main(void) {
  low_battery_t b = {0};
  int ok = 1;
  // The last minutes of the run on 25 Dec 2026, up to the fall: the dips say nothing.
  ok &= FEED(&b, false, 5003, 5001, 4999, 4998, 4907, 4996, 4993, 4991, 4928, 4954, 4921, 4889, 4243) == -1;
  ok &= FEED(&b, false, 3461, 3173, 3167, 3163, 3126) == 4 && b.low;
  ok &= FEED(&b, false, 3078, 2936, 4500, 4500, 4500, 4500, 4500) == -1 && b.low;  // not back for sure
  ok &= FEED(&b, false, 5003, 5003, 0, 5003, 5003) == 5 && !b.low;                 // a plain charger
  // Short dips, as from loud music, and times without a reading.
  ok &= FEED(&b, false, 3100, 3100, 3100, 5003, 3100, 3100, 3100, 5003) == -1 && !b.low;
  ok &= FEED(&b, false, 0, 0, 0, 0, 0, 0) == -1 && !b.low;
  // A computer ends it at once, and nothing counts while it is there.
  ok &= FEED(&b, false, 3000, 3000, 3000, 3000) == 4 && FEED(&b, true, 3000) == 1 && !b.low;
  ok &= FEED(&b, true, 3000, 3000, 3000, 3000, 3000) == -1;
  printf("low_battery: %s\n", ok ? "OK" : "FAIL");
  return !ok;
}
