// The ES8311 speaker codec. Sounds play in a task of their own, so they never
// hold up a frame.
#pragma once

#include <stdbool.h>
#include "sound/sound_synth.h"

#define VOLUME_MAX 10  // steps; 0 is silent

bool speaker_init(void);  // also starts the bus the microphones use
void speaker_set_volume(int volume);  // 0..VOLUME_MAX

// Never blocks. Cuts off whatever is playing.
void sound_play(const luca_sound_t *snd);
void sound_play_pat(void);  // one of three, never the same twice in a row

bool speaker_playing(void);
