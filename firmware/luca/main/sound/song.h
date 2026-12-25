// Luca — a song straight from YouTube, over your own Wi-Fi. For personal use
// only; see README.md. No account, and nothing is kept. sound/music.c is the
// only one to use this.
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "sound/music.h"

// Says once that it plays, and once that it ended or failed. The speaker has
// to be on for music already.
bool song_open(const char *id, uint32_t from_ms, void (*says)(music_state_t));
const char *song_why(void);  // the last one failed: a word for the helper, or NULL
void song_close(void);  // waits until it is really gone: some seconds if the network hangs
