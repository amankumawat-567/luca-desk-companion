// Luca — adds its own sounds, its voice and music into the one stream the
// speaker plays: 48 kHz, 16 bit, stereo. Pure logic.
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "sound/resample.h"

#define MIX_FRAMES 192                 // 4ms at 48 kHz
#define MIX_SOUND (MIX_FRAMES / 3)     // the same at 16 kHz
#define MIX_VOICE (MIX_FRAMES / 2)     // and at 24 kHz

typedef struct {
  resample_up_t sound, voice;
  int sound_tail, voice_tail;  // samples still inside the filters
  float music_level;           // glides, so music never jumps
} mixer_t;

typedef struct {
  const float *sound;    // MIX_SOUND samples, -1..1; NULL if there is none
  const int16_t *voice;  // MIX_VOICE samples
  const int16_t *music;  // MIX_FRAMES left and right pairs
  float sound_gain;      // 0..1
  float gain;            // 0..1, voice and music
  bool quieter;          // turn the music down, because somebody is talking
} mix_input_t;

void mixer_init(mixer_t *m);
void mixer_run(mixer_t *m, const mix_input_t *in, int16_t out[MIX_FRAMES * 2]);

// True once nothing is left inside the filters.
bool mixer_empty(const mixer_t *m);
