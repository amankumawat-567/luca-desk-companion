// Luca — plays one link: a song or a radio station. Decoding happens in tasks
// of ESP Player's own; none of these calls wait for the network.
#pragma once

#include <stdbool.h>
#include <stdint.h>

bool music_play(const char *url);  // http or https; AAC, MP3, HLS and others
void music_stop(void);
bool music_active(void);       // opening, playing or paused
uint32_t music_started(void);  // links that got as far as playing, since start-up
