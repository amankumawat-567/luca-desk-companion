// Luca — finds the beat in the music it plays, from how the low notes come and
// go over the last four seconds. Pure logic.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#define BEAT_HOPS 256  // of 16ms

typedef struct {
  float low;                // the low notes, filtered out
  float sum, was;           // loudness so far in this hop, and in the last one
  int frames;               // in this hop
  float rise[BEAT_HOPS];    // how much louder each hop was than the one before
  volatile uint32_t hops;   // since the start
} beat_t;

void beat_reset(beat_t *b);

// 48 kHz, 16 bit, stereo; a multiple of 8 frames, and no more than 16ms.
void beat_hear(beat_t *b, const int16_t *pairs, int frames);

// How long a beat is, and how long ago the last one was. False if there is no
// clear one. May run in another task than beat_hear().
bool beat_find(const beat_t *b, float *beat_ms, float *ago_ms);
