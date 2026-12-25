// Listens for Luca's name, on the device itself. Only when talking is switched
// on does sound leave it, and only from Luca's name until the end of that chat
// (talk.h). While listening is off the microphones have no power and are not
// read.
#pragma once

#include <stdbool.h>

typedef enum { VOICE_OFF, VOICE_LISTENING, VOICE_FAILED } voice_state_t;

// Cheap to call every frame. Listens in a task of its own.
void voice_listen(bool on);
voice_state_t voice_state(void);

// True once each time Luca hears its name.
bool voice_take_heard(void);
