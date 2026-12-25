// Replays touches recorded on the device, in the touch chip's raw axes (x
// grows rightwards and y downwards, as on screen).
//   cc -I../main -o /tmp/gesture_test gesture_test.c ../main/input/gesture.c && /tmp/gesture_test
#include <stdio.h>
#include "input/gesture.h"

typedef struct { int t, x, y; } pt;
static const struct { gesture_type_t want; pt p[10]; int n; } REC[] = {
    {GESTURE_SWIPE_RIGHT, {{0,59,140},{30,64,140},{60,96,138},{90,150,131}}, 4},
    {GESTURE_SWIPE_LEFT, {{0,250,129},{30,250,129},{60,234,129},{90,205,131},{120,137,139},{150,72,155}}, 6},
    {GESTURE_SWIPE_RIGHT, {{0,85,144},{30,85,144},{60,93,144},{90,151,137},{120,228,125}}, 5},
    {GESTURE_SWIPE_LEFT, {{0,212,104},{30,212,104},{60,212,104},{90,202,109},{120,186,112},{150,167,114},{180,121,118},{210,70,118}}, 8},
    {GESTURE_SWIPE_RIGHT, {{0,73,111},{30,73,111},{61,85,111},{91,113,111},{121,139,111},{151,194,111}}, 6},
    {GESTURE_SWIPE_DOWN, {{0,138,102},{30,138,102},{60,138,102},{92,134,118},{120,128,172}}, 5},
    {GESTURE_SWIPE_DOWN, {{0,97,45},{30,99,51},{60,102,63},{90,107,86},{120,113,126},{150,113,193}}, 6},
    {GESTURE_SWIPE_DOWN, {{0,149,55},{31,149,55},{61,149,55},{93,149,93},{122,148,159}}, 5},
    {GESTURE_SWIPE_UP, {{0,111,182},{30,111,182},{60,112,176},{90,115,163},{121,123,131},{151,131,102}}, 6},
    {GESTURE_SWIPE_UP, {{0,112,205},{30,113,175},{60,116,141},{90,121,106},{120,124,73}}, 5},
    {GESTURE_SWIPE_RIGHT, {{0,24,125},{30,24,125},{60,31,127},{92,57,130},{120,102,131},{150,146,133}}, 6},
    // Made up: a quick tap, a resting finger, a slightly rolling one.
    {GESTURE_TAP, {{0,100,100},{30,100,100}}, 2},
    {GESTURE_TAP, {{0,100,100},{30,100,100},{60,100,100},{90,101,100},{120,101,101},{150,101,101},{180,101,101}}, 7},
    {GESTURE_TAP, {{0,100,100},{30,103,101},{60,106,104},{90,110,106}}, 4},
};

int main(void) {
  int failed = 0;
  for (unsigned i = 0; i < sizeof REC / sizeof REC[0]; i++) {
    gesture_t g = {0};
    int got = 0, count = 0, pressed = 0;
    for (int k = 0; k < REC[i].n + 3; k++) {
      int on = k < REC[i].n, last = REC[i].n - 1;
      gesture_type_t e = gesture_poll(&g, on, REC[i].p[on ? k : last].x, REC[i].p[on ? k : last].y,
                                      on ? REC[i].p[k].t : REC[i].p[last].t + 30 * (k - last));
      if (e == GESTURE_PRESS) pressed++;
      else if (e == GESTURE_PRESS_CANCEL) pressed--;
      else if (e) { got = e; count++; if (e == GESTURE_TAP) pressed = 0; }
    }
    int ok = got == (int)REC[i].want && count == 1 && pressed == 0;
    if (!ok) { failed = 1; printf("FAIL #%u want %d got %d (%d events, press %d)\n", i, REC[i].want, got, count, pressed); }
  }
  // Where holding means something: 0.9s is still a tap, 1s is a hold and nothing else.
  for (int hold = 0; hold < 2; hold++) {
    gesture_t g = {.holds = true};
    int taps = 0, holds = 0;
    for (int t = 0; t < 2000; t += 30) {
      gesture_type_t e = gesture_poll(&g, t < (hold ? 1500 : 900), 100, 100, t);
      taps += e == GESTURE_TAP;
      holds += e == GESTURE_HOLD;
    }
    if (taps != !hold || holds != hold) { failed = 1; printf("FAIL hold %d: %d taps, %d holds\n", hold, taps, holds); }
  }
  printf("gesture: %s\n", failed ? "FAIL" : "OK");
  return failed;
}
