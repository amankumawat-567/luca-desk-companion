// Compares the synth with the finished recordings in docs/sounds. From this folder:
//   cc -O2 -I../main -o /tmp/synth_test sound_synth_test.c ../main/sound/sound_synth.c -lm && /tmp/synth_test
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "sound/sound_synth.h"

int main(void) {
  struct { const char *file; const luca_sound_t *snd; } all[] = {
      {"01-pat-a", &SND_PAT_A}, {"02-pat-b", &SND_PAT_B}, {"03-pat-c", &SND_PAT_C}, {"04-wake", &SND_WAKE},
      {"05-comfort", &SND_COMFORT}, {"06-dizzy", &SND_DIZZY}, {"07-tap", &SND_TAP},
      {"08-focus-start", &SND_FOCUS_START}, {"09-pause", &SND_PAUSE}, {"10-resume", &SND_RESUME},
      {"11-time-is-up", &SND_TIME_IS_UP}, {"12-break-over", &SND_BREAK_OVER}, {"13-dice", &SND_DICE}};
  int failed = 0;
  for (int i = 0; i < 13; i++) {
    char path[96];
    snprintf(path, sizeof path, "../../../docs/sounds/luca-%s.wav", all[i].file);
    FILE *f = fopen(path, "rb");
    if (!f) { printf("missing %s\n", path); return 1; }
    static short ref[40000];
    fseek(f, 44, SEEK_SET);
    int n = (int)fread(ref, 2, 40000, f), made = 0;
    fclose(f);
    static float mine[40000];
    synth_t s;
    synth_start(&s, all[i].snd);
    while (made < 40000 && synth_next(&s, &mine[made])) made++;
    double xy = 0, xx = 0, yy = 0;
    for (int k = 0; k < n && k < made; k++) { xy += mine[k] * ref[k]; xx += mine[k] * mine[k]; yy += (double)ref[k] * ref[k]; }
    double corr = xy / sqrt(xx * yy);  // 1 = same waveform
    int ok = made == n && corr > 0.99;
    if (!ok) failed = 1;
    printf("%-15s samples %5d/%5d  match %.4f  gain %.0f  %s\n", all[i].file, made, n, corr, xy / xx, ok ? "OK" : "FAIL");
  }
  return failed;
}
