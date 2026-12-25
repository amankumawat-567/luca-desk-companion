// Luca — the eight music faces and the eleven everyday ones. Each is a formula
// of time, like those in mood_player.c. Pure logic.
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "face/eye_params.h"
#include "face/mood_scheduler.h"

bool more_faces_has(mood_t mood);

// `rest` is the theme's eye; u how long the face has been on, in ms; beats how
// many beats have gone by, 0..4 and round again.
face_params_t more_faces_eval(mood_t mood, eye_params_t rest, uint32_t u, float beats);

// How long an everyday face is shown.
uint32_t more_faces_ms(mood_t mood);
