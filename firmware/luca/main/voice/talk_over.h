// Luca — notices that you talk while it does. Reads what is left of the
// microphones' sound once Luca's own voice is taken out. Pure logic.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define TALK_OVER_FRAMES 8  // of 32ms, looked at together

typedef struct {
  float noise;      // how loud the room is
  float own;        // how loud Luca was just now
  uint32_t loud;    // the newest frames, one bit each
  int warm;         // frames with Luca's voice heard so far
} talk_over_t;

void talk_over_init(talk_over_t *t);  // the canceller starts afresh
void talk_over_again(talk_over_t *t);  // Luca starts to speak

// One frame of 32ms. True once somebody has surely begun to speak.
bool talk_over_hear(talk_over_t *t, const int16_t *left, const int16_t *own, size_t count);

// Whether the last frames might have been the start of it.
bool talk_over_maybe(const talk_over_t *t);
