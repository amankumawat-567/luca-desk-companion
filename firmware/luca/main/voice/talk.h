// Luca — sound to and from the helper: what the microphones hear once Luca
// has heard its name, and Luca's own voice. app/talking.c is in charge.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

bool talk_init(void);

// From the voice task, every 10ms. `name`: Luca's name was just said, so keep
// this, a little of what came before, and all that follows.
void talk_hear(const int16_t *samples, size_t count, bool name);
void talk_allow(bool on);  // whether its name starts that at all

void talk_ready(void);  // the helper is listening: send what was kept, and go on
void talk_pump(void);   // every frame: sends what there is
void talk_end(void);    // forgets the sound and stops the voice

// From the link's task: one sound frame of Luca's voice.
void talk_sound(const uint8_t *frame, size_t size);
void talk_stop_voice(int turn);  // drops that turn and older ones; 0: the one playing
int talk_turn(void);             // the newest turn heard of
void talk_turn_started(int turn);
void talk_turn_ended(int turn);
bool talk_speaking(void);  // Luca's voice is playing, or only held up for a moment

float talk_loudness(void);  // of Luca's voice right now, 0..1, for its face
