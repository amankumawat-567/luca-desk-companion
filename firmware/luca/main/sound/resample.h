// Luca — changes the rate of sound between the 48 kHz the audio bus runs at
// and what the parts around it speak: 16 kHz for the microphones and Luca's
// own sounds, 24 kHz for its voice. Pure logic.
#pragma once

#include <stddef.h>
#include <stdint.h>

#define RESAMPLE_TAPS 96
#define RESAMPLE_MAX 160  // samples at the lower rate, per call

// 48 kHz to 16 kHz.
typedef struct {
  float buf[RESAMPLE_TAPS + RESAMPLE_MAX * 3];
} resample_down_t;

// 16 or 24 kHz to 48 kHz.
typedef struct {
  int by;  // 3 or 2
  float buf[RESAMPLE_TAPS / 2 + RESAMPLE_MAX];
} resample_up_t;

void resample_down_init(resample_down_t *r);
void resample_up_init(resample_up_t *r, int by);

// `count` is always in samples at the lower rate, at most RESAMPLE_MAX.
void resample_down(resample_down_t *r, const int16_t *in, int16_t *out, size_t count);
void resample_up(resample_up_t *r, const float *in, float *out, size_t count);
