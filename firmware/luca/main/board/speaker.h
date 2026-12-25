// The ES8311 speaker codec. A task of its own mixes sounds and music, so
// neither ever holds up a frame.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "sound/sound_synth.h"

#define VOLUME_MAX 10  // steps; 0 is silent

bool speaker_init(void);  // also starts the bus the microphones use
void speaker_set_quiet(bool quiet);  // only sound_play_at() is heard
void speaker_set_volume(int volume);  // 0..VOLUME_MAX
bool speaker_deafens(void);  // so loud that it distorts, and can't be told from you (measured): only a tap stops Luca then

// Never blocks. Cuts off the sound before it, but not music.
void sound_play(const luca_sound_t *snd);

// At this loudness (0..1) whatever the volume, even when it is off: for alarms.
void sound_play_at(const luca_sound_t *snd, float loudness);
void sound_stop(void);

void sound_play_pat(void);  // one of three, never the same twice in a row

bool speaker_playing(void);  // one of Luca's own sounds; music doesn't count

// Luca's voice: 24 kHz, 16 bit, one channel. Never waits; false if it is too
// far ahead (30s). It is heard in quiet mode too: you asked.
bool speaker_voice_write(const int16_t *samples, size_t count);
void speaker_voice_stop(void);     // at once, dropping what is waiting
bool speaker_voice_playing(void);  // or about to
float speaker_voice_level(void);   // how loud, 0..1, before the volume

// Music: 48 kHz, 16 bit, stereo. Writing waits for room, and returns false
// once music is switched off.
bool speaker_music(bool on);
bool speaker_music_write(const int16_t *pairs, size_t bytes);
void speaker_music_hush(bool on);    // not heard, but it goes on
void speaker_music_hold(bool on);    // stands still, and goes on from there
bool speaker_music_held(void);
bool speaker_music_flowing(void);    // it is coming out; or would be, if it weren't hushed or held
uint32_t speaker_music_ms(void);     // how much of it has come out
bool speaker_music_beat(float *beat_ms, float *ago_ms);  // see sound/beat.h
void speaker_music_end(void);        // no more is coming: plays what's left, then switches off
uint32_t speaker_music_gaps(void);  // times it ran dry in the middle, since start-up
