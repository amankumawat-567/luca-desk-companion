#include "sound/resample.h"

#include <math.h>
#include <stdbool.h>
#include <string.h>

#define PI 3.14159265f
#define KAISER_BETA 5.0f  // anything that would fold back is 50 dB down

static float s_h3[RESAMPLE_TAPS], s_h2[RESAMPLE_TAPS];  // cut at 8 and 12 kHz

static float bessel_i0(float x) {
  float sum = 1, term = 1;
  for (int k = 1; k < 20; k++) {
    term *= (x / (2 * k)) * (x / (2 * k));
    sum += term;
  }
  return sum;
}

// A windowed sinc whose gain is 1 at the bottom.
static void design(float *h, int by) {
  float sum = 0;
  for (int i = 0; i < RESAMPLE_TAPS; i++) {
    const float t = i - (RESAMPLE_TAPS - 1) / 2.0f, u = 2 * t / (RESAMPLE_TAPS - 1);
    h[i] = sinf(PI * t / by) / (PI * t) * bessel_i0(KAISER_BETA * sqrtf(fmaxf(0, 1 - u * u)));
    sum += h[i];
  }
  for (int i = 0; i < RESAMPLE_TAPS; i++) h[i] /= sum;
}

static void design_all(void) {
  static bool done;
  if (done) return;
  design(s_h3, 3);
  design(s_h2, 2);
  done = true;
}

void resample_down_init(resample_down_t *r) {
  design_all();
  memset(r, 0, sizeof(*r));
}

void resample_up_init(resample_up_t *r, int by) {
  design_all();
  memset(r, 0, sizeof(*r));
  r->by = by;
}

void resample_down(resample_down_t *r, const int16_t *in, int16_t *out, size_t count) {
  for (size_t i = 0; i < count * 3; i++) r->buf[RESAMPLE_TAPS + i] = in[i];
  for (size_t i = 0; i < count; i++) {
    const float *x = r->buf + 3 * (i + 1);
    float sum = 0;
    for (int k = 0; k < RESAMPLE_TAPS; k++) sum += x[k] * s_h3[k];  // the filter is symmetric
    out[i] = (int16_t)lrintf(fmaxf(-32768, fminf(32767, sum)));
  }
  memmove(r->buf, r->buf + count * 3, RESAMPLE_TAPS * sizeof(float));
}

void resample_up(resample_up_t *r, const float *in, float *out, size_t count) {
  const int by = r->by, keep = RESAMPLE_TAPS / by;
  const float *h = by == 3 ? s_h3 : s_h2;
  memcpy(r->buf + keep, in, count * sizeof(float));
  for (size_t i = 0; i < count; i++) {
    const float *x = r->buf + keep + i;
    for (int p = 0; p < by; p++) {
      float sum = 0;
      for (int k = 0; k < keep; k++) sum += x[-k] * h[p + k * by];
      *out++ = sum * by;
    }
  }
  memmove(r->buf, r->buf + count, keep * sizeof(float));
}
