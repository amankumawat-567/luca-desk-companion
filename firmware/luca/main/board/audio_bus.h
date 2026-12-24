// The I2S bus the speaker and the microphones share: one clock, one wire each
// way. 48 kHz, 16 bit, stereo, which suits music; microphone.c and the mixer
// convert for everything that speaks 16 or 24 kHz.
#pragma once

#include <stdbool.h>
#include "driver/i2s_std.h"

#define AUDIO_RATE 48000

// Starts the clock and the speaker's side. The microphones' side stays off
// until microphone_start().
bool audio_bus_init(void);

i2s_chan_handle_t audio_bus_speaker(void);
i2s_chan_handle_t audio_bus_microphone(void);
