// Luca — plays one link: a song or a radio station. A task of its own opens
// and closes links, so none of these calls wait for the network.
#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef enum { MUSIC_OFF, MUSIC_OPENING, MUSIC_PLAYING, MUSIC_FAILED, MUSIC_ENDED } music_state_t;

bool music_play(const char *url);  // http or https: AAC, MP3 and others; or a song, see song_link(). Replaces what was playing
void music_stop(void);
music_state_t music_state(void);  // of the last link
const char *music_why(void);      // a song failed: "robot", "unavailable", "refused" or "network", or NULL
bool music_active(void);          // a link may still be open, so the network has to stay
uint32_t music_started(void);     // links that got as far as playing, since start-up
