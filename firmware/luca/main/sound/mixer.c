#include "sound/mixer.h"

#include <math.h>
#include <string.h>

#define FULL 32000.0f
#define MUSIC_UNDER_TALK 0.15f
#define MUSIC_UNDER_SOUND 0.5f
#define GLIDE (1.0f / (0.12f * 48000))  // full range in 120ms

void mixer_init(mixer_t *m) {
  memset(m, 0, sizeof(*m));
  resample_up_init(&m->sound, 3);
  resample_up_init(&m->voice, 2);
  m->music_level = 1;
}

bool mixer_empty(const mixer_t *m) { return m->sound_tail <= 0 && m->voice_tail <= 0; }

void mixer_run(mixer_t *m, const mix_input_t *in, int16_t out[MIX_FRAMES * 2]) {
  float sound[MIX_FRAMES], voice[MIX_FRAMES], low[MIX_VOICE];
  if (in->sound) m->sound_tail = RESAMPLE_TAPS / 3 + MIX_SOUND;
  if (in->voice) m->voice_tail = RESAMPLE_TAPS / 2 + MIX_VOICE;
  const bool has_sound = m->sound_tail > 0, has_voice = m->voice_tail > 0;

  if (has_sound) {
    for (int i = 0; i < MIX_SOUND; i++) low[i] = in->sound ? in->sound[i] * in->sound_gain * FULL : 0;
    resample_up(&m->sound, low, sound, MIX_SOUND);
    m->sound_tail -= MIX_SOUND;
  }
  if (has_voice) {
    for (int i = 0; i < MIX_VOICE; i++) low[i] = in->voice ? in->voice[i] * in->gain : 0;
    resample_up(&m->voice, low, voice, MIX_VOICE);
    m->voice_tail -= MIX_VOICE;
  }

  const float target = has_voice || in->quieter ? MUSIC_UNDER_TALK : (has_sound ? MUSIC_UNDER_SOUND : 1.0f);
  for (int i = 0; i < MIX_FRAMES; i++) {
    m->music_level += fmaxf(-GLIDE, fminf(GLIDE, target - m->music_level));
    const float own = (has_sound ? sound[i] : 0) + (has_voice ? voice[i] : 0);
    for (int c = 0; c < 2; c++) {
      const float v = own + (in->music ? in->music[i * 2 + c] * in->gain * m->music_level : 0);
      // Rounded, not cut off: that alone makes quiet music rough.
      out[i * 2 + c] = (int16_t)lrintf(fmaxf(-32767, fminf(32767, v)));
    }
  }
}
