#include "sound/sound_synth.h"

#include <math.h>

#define TWO_PI 6.28318531f
#define FADE_SAMPLES (SYNTH_RATE * 4 / 1000)  // 4ms in and out, so notes don't click

bool synth_next(synth_t *s, float *out) {
  *out = 0.0f;
  if (s->note >= s->sound->count) return false;
  const luca_note_t *n = &s->sound->notes[s->note];
  const int len = n->ms * SYNTH_RATE / 1000;
  const int total = len + n->gap_ms * SYNTH_RATE / 1000;

  if (s->pos < len && n->from_hz > 0.0f) {
    float k = (float)s->pos / len;
    float hz = n->from_hz + (n->to_hz - n->from_hz) * k;
    if (n->wob_hz > 0.0f) hz *= 1.0f + n->wob_depth * sinf(TWO_PI * n->wob_hz * s->pos / SYNTH_RATE);
    s->phase += TWO_PI * hz / SYNTH_RATE;
    if (s->phase > TWO_PI) s->phase -= TWO_PI;

    float env = powf(1.0f - k, 1.4f);
    if (s->pos < FADE_SAMPLES) env *= (float)s->pos / FADE_SAMPLES;
    if (len - s->pos < FADE_SAMPLES) env *= (float)(len - s->pos) / FADE_SAMPLES;
    float voice = (sinf(s->phase) + 0.22f * sinf(2 * s->phase) + 0.08f * sinf(3 * s->phase)) / 1.2f;
    *out = voice * env * n->level;
  }
  if (++s->pos >= total) {
    s->pos = 0;
    s->phase = 0.0f;
    s->note++;
  }
  return true;
}
