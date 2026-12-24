// Spots one spoken phrase in a stream of sound, on the device itself, with a
// microWakeWord model (github.com/OHF-Voice/micro-wake-word). Knows nothing of
// the microphones; voice.c feeds it.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// main/CMakeLists.txt picks the model, and with it WAKE_WORD_PHRASE and
// WAKE_WORD_CUTOFF.
#define WAKE_WORD_WINDOW 5  // answers averaged, one every 30ms

#ifdef __cplusplus
extern "C" {
#endif

// Takes about 35 KB of RAM until wake_word_stop().
bool wake_word_start(void);
void wake_word_stop(void);

// Feeds in more sound, 16 kHz. True when the phrase was just said.
bool wake_word_hear(const int16_t *samples, size_t count);

// Ignores what it hears for a while, such as Luca's own voice.
void wake_word_ignore(uint32_t ms);

// The surest it has been since the last call, 0..1. For tuning.
float wake_word_take_best(void);

#ifdef __cplusplus
}
#endif
