// Synthetic check of shake_detector.c: hand shakes fire, desk bumps don't.
// It proves the logic, not the thresholds; real shakes are judged on the device.
//
//   cc -I../main -o /tmp/shake_test shake_detector_test.c ../main/input/shake_detector.c -lm
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "input/shake_detector.h"

static float noise(void) { return (float)(rand() % 41) - 20.0f; }

// Runs `ms` of signal after 1s at rest; returns how many shakes were reported.
static int run(float (*sig)(float t, float a, float f), float a, float f, int ms) {
  shake_detector_t d = {0};
  int hits = 0;
  for (int t = 0; t < 1000 + ms; t += 10) {
    float m = t < 1000 ? 0 : sig((t - 1000) / 1000.0f, a, f);
    hits += shake_detector_feed(&d, m + noise(), 0.3f * m + noise(), 1000 + noise(), (uint32_t)t);
  }
  return hits;
}
static float hand(float t, float a, float f) { return a * sinf(6.2832f * f * t); }
static float bump(float t, float a, float f) { return a * expf(-t / 0.03f) * cosf(6.2832f * f * t); }
static float two_bumps(float t, float a, float f) { return bump(t, a, f) + (t > 0.25f ? bump(t - 0.25f, a, f) : 0); }

int main(void) {
  int failed = 0;
  for (float f = 2.5f; f <= 7.0f; f += 0.5f)
    for (float a = 1000; a <= 3000; a += 500)
      if (run(hand, a, f, 1200) < 1) { printf("MISS  shake %.1fHz %.0fmg\n", f, a); failed = 1; }
  for (float f = 8; f <= 45; f += 1)
    for (float a = 500; a <= 4000; a += 500) {
      if (run(bump, a, f, 1000)) { printf("FALSE bump %.0fHz %.0fmg\n", f, a); failed = 1; }
      if (run(two_bumps, a, f, 1000)) { printf("FALSE double bump %.0fHz %.0fmg\n", f, a); failed = 1; }
    }
  printf("shake_detector: %s\n", failed ? "FAIL" : "OK");
  return failed;
}
