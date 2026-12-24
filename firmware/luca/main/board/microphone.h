// The two microphones, through the ES7210. Off, and never read, until started.
// audio_bus_init() must have run.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

bool microphone_start(void);
void microphone_stop(void);  // powers the chip down again

// Waits for `count` samples at 16 kHz, both microphones mixed. Reads at most
// MIC_CHUNK at a time. Call often: only 30ms are kept.
#define MIC_CHUNK 160  // 10ms
bool microphone_read(int16_t *samples, size_t count);
