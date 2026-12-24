//   cc -I../main -o /tmp/power_test power_button_test.c && /tmp/power_test
#include <stdio.h>
#include "input/power_button.h"

// Holds the button from `from` to `to` ms, polled every 30ms; counts presses.
static int run(int from, int to) {
  power_button_t b = {0};
  int n = 0;
  for (int t = 0; t < 6000; t += 30) n += power_button_poll(&b, t >= from && t < to, (uint32_t)t);
  return n;
}
int main(void) {
  int ok = run(300, 360) == 1      // quick tap
           && run(300, 1200) == 1  // slow press
           && run(300, 4000) == 0  // long hold
           && run(0, 500) == 0     // still held from switching on
           && run(9000, 9001) == 0;
  printf("power_button: %s\n", ok ? "OK" : "FAIL");
  return !ok;
}
