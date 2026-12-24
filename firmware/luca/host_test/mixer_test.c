// Luca's sounds, its voice and music together: right loudness, no clicks, and
// music that makes way for talking.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "sound/mixer.h"

static int failed;
static void check(const char *what, int ok) {
  if (!ok) failed = 1;
  printf("%-52s %s\n", what, ok ? "OK" : "FAIL");
}

static mixer_t m;
static int16_t out[MIX_FRAMES * 2];
static int16_t last;
static int jump;  // the biggest step between two samples
static int peak(const mix_input_t *in, int times) {
  int top = 0;
  for (int t = 0; t < times; t++) {
    mixer_run(&m, in, out);
    top = 0;
    for (int i = 0; i < MIX_FRAMES; i++) {
      const int v = out[i * 2];
      if (abs(v) > top) top = abs(v);
      if (abs(v - last) > jump) jump = abs(v - last);
      last = (int16_t)v;
    }
  }
  return top;
}

int main(void) {
  static float sound[MIX_SOUND];
  static int16_t voice[MIX_VOICE], music[MIX_FRAMES * 2];
  for (int i = 0; i < MIX_SOUND; i++) sound[i] = sinf(2 * (float)M_PI * i / 16);  // 1 kHz, whole turns
  for (int i = 0; i < MIX_VOICE; i++) voice[i] = (int16_t)(20000 * sinf(2 * (float)M_PI * i / 24));
  for (int i = 0; i < MIX_FRAMES; i++) music[i * 2] = music[i * 2 + 1] = 10000;

  mixer_init(&m);
  mix_input_t in = {.gain = 1, .sound_gain = 0.25f};
  check("nothing in, nothing out", peak(&in, 5) == 0 && mixer_empty(&m));

  in.sound = sound;
  check("a sound keeps its loudness", abs(peak(&in, 20) - 8000) < 200);
  in.sound = NULL;
  check("and rings out completely", !mixer_empty(&m) && peak(&in, 5) == 0 && mixer_empty(&m));

  in.music = music;
  check("music passes unchanged", abs(peak(&in, 60) - 10000) < 5);
  jump = 0;
  in.quieter = true;
  check("music makes way for talking", abs(peak(&in, 60) - 1500) < 5);
  in.quieter = false;
  check("and comes back", abs(peak(&in, 60) - 10000) < 5);
  check("without a click", jump < 20);

  in.voice = voice;
  peak(&in, 60);
  in.music = NULL;
  check("a voice keeps its loudness", abs(peak(&in, 5) - 20000) < 300);

  in = (mix_input_t){.sound = sound, .voice = voice, .music = music, .gain = 1, .sound_gain = 1};
  check("too loud stops at the limit instead of wrapping", peak(&in, 5) <= 32767 && jump < 32767);
  return failed;
}
