// Luca — turns a note list from luca_sounds.h into samples. Pure logic: the
// host test compares it with the finished recordings in docs/sounds.
#pragma once

#include <stdbool.h>
#include "sound/luca_sounds.h"

#define SYNTH_RATE 16000

typedef struct {
  const luca_sound_t *sound;
  int note, pos;  // which note, and how many samples into it
  float phase;
} synth_t;

static inline void synth_start(synth_t *s, const luca_sound_t *sound) {
  *s = (synth_t){.sound = sound};
}

// Next sample, -1..1. False once the sound has finished.
bool synth_next(synth_t *s, float *out);
