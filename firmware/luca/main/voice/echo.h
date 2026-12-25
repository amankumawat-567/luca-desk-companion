// Luca — takes its own voice back out of what the microphones hear, with
// Espressif's echo canceller, so it can listen while it speaks.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define ECHO_FRAME 512  // 32ms at 16 kHz

bool echo_start(void);  // 9 KB of fast memory and 100 KB of slow, until echo_stop()
void echo_stop(void);
bool echo_ready(void);
void echo_again(void);  // what comes next does not follow on what came before

// Feeds in sound as microphone_read() gives it. Now and then a frame is full:
// then `left` is what is not Luca, ECHO_FRAME samples, and `was` what Luca
// said meanwhile. Both are valid until the next call. It takes 6ms, 32 to 64ms late.
bool echo_take_out(const int16_t *samples, const int16_t *own, size_t count, const int16_t **left, const int16_t **was);
