#include "voice/talk_over.h"

#include <math.h>

// Loudness as the microphone chip gives it, 0..32767. Measured on the board:
// the room 7, a voice across the desk 130 to 250, what is left of Luca 10 to 20
// at half its volume, and up to 70 while the canceller still learns.
#define LEAST 50.0f
#define ABOVE_NOISE 4.0f
#define OF_OWN 0.03f     // what may be left of Luca's voice: measured, 0.02 at most, up to speaker_deafens()
#define OWN_FADES 0.85f  // per frame: the room rings on
#define NEED 4           // loud frames out of the last TALK_OVER_FRAMES: a short word, but not a clap
#define LEARNS 60        // frames of its own voice, about 2s, that were taken out well

static float loudness(const int16_t *s, size_t count) {
  float sum = 0;
  for (size_t i = 0; i < count; i++) sum += (float)s[i] * s[i];
  return sqrtf(sum / count);
}

static int loud_frames(const talk_over_t *t) { return __builtin_popcount(t->loud & ((1u << TALK_OVER_FRAMES) - 1)); }

void talk_over_init(talk_over_t *t) { *t = (talk_over_t){.noise = LEAST / ABOVE_NOISE}; }

void talk_over_again(talk_over_t *t) { t->loud = 0; }

bool talk_over_hear(talk_over_t *t, const int16_t *left, const int16_t *own, size_t count) {
  const float mine = loudness(own, count), rest = loudness(left, count);
  t->own = fmaxf(mine, t->own * OWN_FADES);
  const float limit = fmaxf(fmaxf(LEAST, ABOVE_NOISE * t->noise), OF_OWN * t->own);
  const bool loud = rest > limit;
  if (mine > LEAST && t->warm < LEARNS) t->warm = loud ? t->warm / 2 : t->warm + 1;
  // A noise that stays, half a minute long, becomes the room.
  if (t->own < LEAST) t->noise += (rest - t->noise) * (loud ? 0.001f : 0.05f);
  t->loud = t->loud << 1 | (loud && (t->warm >= LEARNS || t->own < LEAST));  // nothing to learn from a silent Luca
  return loud_frames(t) >= NEED;
}

bool talk_over_maybe(const talk_over_t *t) { return loud_frames(t) >= 2; }
