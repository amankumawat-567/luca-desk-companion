// Luca — turns the weighted background mood (mood_scheduler) into the actual
// eye pose each tick. Every mood is a closed-form function of how long it
// has been playing; switching moods
// blends from the last pose actually shown into the new animation, so an
// animation can be interrupted at any frame without a jump.
//
// Reactions to touch and shake play as layers on top of the background mood,
// which carries on underneath and gets the screen back when they end.
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "face/eye_params.h"
#include "face/mood_scheduler.h"

// Lowest to highest priority; the highest active layer is the one shown. The
// settings pages and the timer alert rank above these; app/ handles them.
typedef enum {
  LAYER_BACKGROUND = 0,
  LAYER_HAPPY,     // from a pat, or its name
  LAYER_REACTION,  // curious, excited or love, for a few seconds
  LAYER_TALK,      // listening, thinking or speaking
  LAYER_DIZZY,     // from a shake
} layer_t;

typedef struct {
  mood_model_t feels;
  mood_zone_t zone_shown;  // what the resting mood was last picked for
  mood_scheduler_t scheduler;
  mood_t playing;  // background mood
  uint32_t mood_t0_ms;
  uint32_t last_touched_ms;  // last pat or shake
  bool chosen;               // picked by hand: held, instead of random

  bool happy, dizzy;  // which reactions are active
  bool pressing;      // happy was only started by a press
  bool looking_up;            // happy, because it heard its name
  uint32_t happy_t0_ms, happy_until_ms, look_up_t0_ms;
  uint32_t dizzy_t0_ms, dizzy_spin_ms;  // spin_ms: when the spirals start to shrink

  mood_t reaction;  // MOOD_IDLE: none
  uint32_t reaction_t0_ms, reaction_ms;
  uint32_t pats[4];  // when the latest came: four in 5s is love
  int pat_count;
  uint32_t next_accent_at_ms;  // a passing curious look, or a hop

  mood_t talk;  // MOOD_IDLE: nobody is talking
  uint32_t talk_t0_ms;
  float voice, loudness;  // 0..1: heard now, and smoothed

  bool music;
  mood_t music_face;
  uint32_t music_t0_ms;
  float beat_ms, beats;  // one beat, and how many have gone by (0..4, repeating)
  float beats_behind;    // still to catch up with the music
  uint32_t last_tick_ms;

  layer_t shown_layer;  // what `current` was drawn from, to spot a change
  mood_t shown_mood;  // which face of that layer
  face_params_t current;
  face_params_t blend_from;
  uint32_t blend_t0_ms;
  uint32_t blend_ms;

  // Idle's blinks and glances, at random intervals.
  bool blinking;
  bool blink_double;
  uint32_t blink_t0_ms;
  uint32_t next_blink_at_ms;
  bool glancing;
  uint32_t glance_t0_ms;
  uint32_t glance_hold_ms;
  float glance_dir;
  uint32_t next_glance_at_ms;
} mood_player_t;

void mood_player_init(mood_player_t *mp, uint32_t now_ms);

// A pat: clears sad, drowsy or asleep, and cheers Luca up for 2s (further
// pats extend it). Returns the background mood it was in. A shake: dizzy for
// 2.5s, then one blink; four in a minute leave it annoyed until a pat.
//
// A press is a finger that will probably turn out to be a pat: the face starts
// to squash at once, and mood_player_pat() carries on from there. If it was a
// swipe after all, cancelling eases it back.
void mood_player_press(mood_player_t *mp, uint32_t now_ms);
void mood_player_press_cancel(mood_player_t *mp);
mood_t mood_player_pat(mood_player_t *mp, uint32_t now_ms);
void mood_player_shake(mood_player_t *mp, uint32_t now_ms);

// It heard its name: wakes and cheers up as from a pat, and looks up.
void mood_player_name(mood_player_t *mp, uint32_t now_ms);

// Plays curious, excited or love over the resting mood. Love also comes by
// itself, from four pats in 5s: mood_player_pat() then returns MOOD_LOVE.
void mood_player_react(mood_player_t *mp, mood_t face, uint32_t ms, uint32_t now_ms);
void mood_player_show(mood_player_t *mp, mood_t face, uint32_t now_ms);  // one of more_faces.h, for as long as it takes
bool mood_player_is_reacting(const mood_player_t *mp, uint32_t now_ms);

// Listening, thinking or speaking, until told otherwise; MOOD_IDLE ends it.
// While it speaks, say how loud (0..1) as often as you like.
void mood_player_talk(mood_player_t *mp, mood_t face, uint32_t now_ms);
void mood_player_voice(mood_player_t *mp, float loudness);

// While a song plays Luca vibes. The beat may change at any time: how long it
// is, and how long ago the last one was.
void mood_player_music(mood_player_t *mp, bool on, uint32_t now_ms);
void mood_player_style(mood_player_t *mp, mood_t face);  // which face it vibes with, from the next song on
void mood_player_beat(mood_player_t *mp, float beat_ms, float ago_ms);

// Something good happened: a focus session was finished.
void mood_player_goal(mood_player_t *mp, uint32_t now_ms);
void mood_player_late(mood_player_t *mp, bool late);  // after 22:00 it gets sleepy

// Holds one background mood until mood_player_auto(). Pats and shakes still
// play on top.
void mood_player_choose(mood_player_t *mp, mood_t mood, uint32_t now_ms);
void mood_player_auto(mood_player_t *mp, uint32_t now_ms);

// The eye at rest, from the theme.
void mood_player_set_shape(float w, float h, float n);

// Just the idle animation, whatever the mood; and a mood as a still picture.
face_params_t mood_player_idle(mood_player_t *mp, uint32_t now_ms);
face_params_t mood_still(mood_t mood);

// The timer page's eyes, drained to `fill` (0..1); and the alert, u_ms into
// a pulse that repeats every ALERT_CYCLE_MS in step with its sound.
#define ALERT_CYCLE_MS 1700
face_params_t timer_pose(uint32_t now_ms, float fill);
face_params_t alert_pose(uint32_t u_ms);

// Something was touched, or Luca has company: puts off falling asleep.
void mood_player_stay_awake(mood_player_t *mp, uint32_t now_ms);
bool mood_player_left_alone(const mood_player_t *mp, uint32_t now_ms);  // for 10 minutes

face_params_t mood_player_tick(mood_player_t *mp, uint32_t now_ms);
