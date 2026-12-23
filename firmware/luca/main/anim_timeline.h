// Luca — the small set of time-shaping helpers every animation in the PRD's
// sheet is built from, ported verbatim so mood_player.c's formulas can be
// read side by side with the PRD.
//
// Interrupting one animation with another is handled by the player blending
// from the last pose it actually showed into the new animation's output
// (face_params_lerp), so a mood can be cut off at any frame without a jump,
// flash or frozen frame — M1's pass criterion.
#pragma once

#include <stdint.h>
#include "eye_params.h"

float anim_ease01(float x);                                    // smoothstep, clamped to 0..1
float anim_go(float u, float a, float b);                      // eased ramp 0 -> 1 across [a, b]
float anim_hold(float u, float a, float b, float c, float d);  // up across [a,b], down across [c,d]
float anim_wave(float u, float period_ms);                     // sine, one cycle per period
float anim_blink(float u, float at);                           // close in 90ms, open in 150ms, from `at`

face_params_t face_params_lerp(face_params_t a, face_params_t b, float t);
