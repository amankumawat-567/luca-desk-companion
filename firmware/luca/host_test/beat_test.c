// Music with a known beat goes in; the beat has to come out.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "sound/beat.h"

static int s_bad;
#define CHECK(ok, ...) do { if (!(ok)) { s_bad++; printf(__VA_ARGS__); printf("\n"); } } while (0)

static beat_t b;

// A kick on each beat, a hat between, and a tune and noise over it.
static void play(float bpm, float kick, int seconds, int *at) {
  const float period = 60.0f * 48000 / bpm;
  int16_t out[192 * 2];
  for (int n = 0; n < seconds * 250; n++) {
    for (int i = 0; i < 192; i++, (*at)++) {
      const float t = fmodf((float)*at, period) / 48000.0f, h = fmodf((float)*at + period / 2, period) / 48000.0f;
      float v = kick * sinf(2 * (float)M_PI * 60 * t) * expf(-t * 18);
      v += 0.15f * ((float)rand() / RAND_MAX - 0.5f) * expf(-h * 60);
      v += 0.12f * sinf(2 * (float)M_PI * (220 + 55 * (*at / 30000 % 4)) * *at / 48000.0f);
      v += 0.03f * ((float)rand() / RAND_MAX - 0.5f);
      out[i * 2] = out[i * 2 + 1] = (int16_t)(v * 20000);
    }
    beat_hear(&b, out, 192);
  }
}

int main(void) {
  float ms = 0, ago = 0;
  const float TEMPOS[] = {72, 90, 104, 120, 128, 140, 160};
  for (int i = 0; i < 7; i++) {
    int at = 0;
    beat_reset(&b);
    play(TEMPOS[i], 0.5f, 5, &at);
    const bool ok = beat_find(&b, &ms, &ago);
    // To a fast one people nod on every second beat, and so may Luca.
    const float want = 60000 / TEMPOS[i] * (TEMPOS[i] > 150 && ms > 500 ? 2 : 1), real = fmodf(at / 48.0f, 60000 / TEMPOS[i]);
    const float beat = 60000 / TEMPOS[i];
    float off = fabsf(fmodf(ago, beat) - real);
    off = fminf(off, beat - off);
    CHECK(ok && fabsf(ms - want) < want * 0.03f, "%.0f bpm: %d, %.0fms, not %.0f", TEMPOS[i], ok, ms, want);
    CHECK(off < 40, "%.0f bpm: the last beat is %.0fms off", TEMPOS[i], off);
  }
  int at = 0;
  beat_reset(&b);
  play(120, 0.5f, 3, &at);
  CHECK(!beat_find(&b, &ms, &ago), "found one too early");
  beat_reset(&b);
  static const int16_t QUIET[384];
  for (int i = 0; i < 1500; i++) beat_hear(&b, QUIET, 192);
  CHECK(!beat_find(&b, &ms, &ago), "found one in silence");
  if (!s_bad) printf("all good\n");
  return s_bad != 0;
}
