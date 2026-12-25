// The I2S bus the speaker and the microphones share: one clock, one wire each
// way. 48 kHz, stereo, which suits music; microphone.c and the mixer convert
// for everything that speaks 16 or 24 kHz.
//
// Both ways have to look the same to the I2S driver, and the microphones' chip
// sends four channels: so each side is 32 bits wide. Out, the sound is in the
// upper half; in, each half is a channel.
#pragma once

#include <stdbool.h>
#include "driver/i2s_std.h"

#define AUDIO_RATE 48000

// Starts the clock and the speaker's side. The microphones' side stays off
// until microphone_start().
bool audio_bus_init(void);

i2s_chan_handle_t audio_bus_speaker(void);
i2s_chan_handle_t audio_bus_microphone(void);
