// Sends tones through the resamplers: ones that belong come out as they went
// in, ones that would fold back into hearing are gone.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "sound/resample.h"

static int failed;
static void check(const char *what, double got_db, double lo, double hi) {
  const int ok = got_db >= lo && got_db <= hi;
  if (!ok) failed = 1;
  printf("%-34s %7.1f dB  %s\n", what, got_db, ok ? "OK" : "FAIL");
}

// Loudness of whatever part of x is at `hz`, and of everything else, against a full tone.
static void measure(const float *x, int n, double hz, double rate, double *tone, double *rest) {
  double c = 0, s = 0, all = 0;
  for (int i = 0; i < n; i++) {
    c += x[i] * cos(2 * M_PI * hz * i / rate);
    s += x[i] * sin(2 * M_PI * hz * i / rate);
    all += (double)x[i] * x[i];
  }
  const double p = 2 * (c * c + s * s) / n / n;
  *tone = 10 * log10(p * 2 + 1e-20);
  *rest = 10 * log10(fmax(all / n - p, 0) * 2 + 1e-20);
}

static void down(double hz, double *tone, double *rest) {
  static resample_down_t r;
  resample_down_init(&r);
  static float got[16000];
  const int sizes[] = {160, 7, 64, 129};  // however the sound is cut up
  int made = 0, at = 0, turn = 0;
  while (made < 15000) {
    const int n = sizes[turn++ % 4];
    int16_t in[480], out[160];
    for (int i = 0; i < n * 3; i++, at++) in[i] = (int16_t)lrint(16000 * sin(2 * M_PI * hz * at / 48000));
    resample_down(&r, in, out, n);
    for (int i = 0; i < n; i++) got[made++] = out[i] / 16000.0f;
  }
  measure(got + 1000, 13000, hz, 16000, tone, rest);
}

static void up(int by, double hz, double *tone, double *rest) {
  static resample_up_t r;
  resample_up_init(&r, by);
  static float got[52000];
  const int sizes[] = {64, 5, 160, 96};
  int made = 0, at = 0, turn = 0;
  while (made < 50000) {
    const int n = sizes[turn++ % 4];
    float in[160];
    for (int i = 0; i < n; i++, at++) in[i] = (float)sin(2 * M_PI * hz * at * by / 48000);
    resample_up(&r, in, got + made, n);
    made += n * by;
  }
  measure(got + 1000, 48000, hz, 48000, tone, rest);
}

int main(void) {
  double tone, rest;
  const double keep[] = {200, 1000, 4000, 7000};
  for (int i = 0; i < 4; i++) {
    char what[40];
    down(keep[i], &tone, &rest);
    snprintf(what, sizeof what, "48 to 16 kHz, %.0f Hz", keep[i]);
    check(what, tone, -0.5, 0.5);
    check("  added", rest, -300, -50);
    for (int by = 2; by <= 3; by++) {
      up(by, keep[i], &tone, &rest);
      snprintf(what, sizeof what, "%d to 48 kHz, %.0f Hz", 48 / by, keep[i]);
      check(what, tone, -0.5, 0.5);
      check("  added", rest, -300, -50);
    }
  }
  const double fold[] = {9000, 12000, 15000, 20000};
  for (int i = 0; i < 4; i++) {
    char what[40];
    down(fold[i], &tone, &rest);
    snprintf(what, sizeof what, "48 to 16 kHz, %.0f Hz folds", fold[i]);
    check(what, rest, -300, -45);
  }
  return failed;
}
