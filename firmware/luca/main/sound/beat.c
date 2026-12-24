#include "sound/beat.h"

#include <math.h>
#include <string.h>

#define HOP_FRAMES 768  // 16ms
#define HOP_MS 16.0f
#define LAG_MIN 18  // 208 beats a minute
#define LAG_MAX 62  // 60 beats a minute
#define CLEAR 0.12f

void beat_reset(beat_t *b) { memset(b, 0, sizeof(*b)); }

void beat_hear(beat_t *b, const int16_t *pairs, int frames) {
  for (int i = 0; i + 8 <= frames; i += 8) {
    int32_t sum = 0;
    for (int k = 0; k < 16; k++) sum += pairs[i * 2 + k];
    b->low += 0.145f * ((float)sum / (16 * 32768.0f) - b->low);  // below about 150 Hz
    b->sum += b->low * b->low;
  }
  b->frames += frames;
  if (b->frames < HOP_FRAMES) return;
  const float now = logf(1e-5f + b->sum * 8 / b->frames);
  b->rise[b->hops % BEAT_HOPS] = b->hops && now > b->was ? now - b->was : 0;
  b->hops++;
  b->was = now;
  b->sum = 0;
  b->frames = 0;
}

static float alike(const float *v, int lag) {  // with itself, that much later
  float sum = 0;
  for (int i = lag; i < BEAT_HOPS; i++) sum += v[i] * v[i - lag];
  return sum / (BEAT_HOPS - lag);
}

bool beat_find(const beat_t *b, float *beat_ms, float *ago_ms) {
  const uint32_t hops = b->hops;
  if (hops < BEAT_HOPS) return false;
  float v[BEAT_HOPS], mean = 0;  // oldest first
  for (int i = 0; i < BEAT_HOPS; i++) mean += v[i] = b->rise[(hops + i) % BEAT_HOPS];
  mean /= BEAT_HOPS;
  for (int i = 0; i < BEAT_HOPS; i++) v[i] -= mean;
  const float all = alike(v, 0);
  if (all < 1e-6f) return false;

  float score[LAG_MAX + 2] = {0}, best = 0;
  int lag = 0;
  for (int l = LAG_MIN - 1; l <= LAG_MAX + 1; l++) {
    // Half and double speed fit nearly as well: the one people would tap wins.
    const float octaves = log2f(l * HOP_MS / 520.0f);
    score[l] = (alike(v, l) + 0.5f * alike(v, 2 * l)) / all * expf(-0.5f * octaves * octaves / 0.49f);
    if (l >= LAG_MIN && l <= LAG_MAX && score[l] > best) best = score[lag = l];
  }
  if (!lag || best < CLEAR) return false;
  const float l = score[lag - 1], r = score[lag + 1], bend = l - 2 * best + r;
  const float period = lag + (bend < -1e-6f ? fmaxf(-0.5f, fminf(0.5f, 0.5f * (l - r) / bend)) : 0);

  float most = -1e9f;
  int since = 0;
  for (int p = 0; p < lag; p++) {
    float sum = 0;
    for (float at = BEAT_HOPS - 1 - p; at >= 0; at -= period) sum += v[(int)(at + 0.5f)];
    if (sum > most) most = sum, since = p;
  }
  *beat_ms = period * HOP_MS;
  *ago_ms = (since + 0.5f) * HOP_MS;
  return true;
}
