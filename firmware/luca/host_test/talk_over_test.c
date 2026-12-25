// Synthetic check of talk_over.c, with the loudness measured on the board.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "voice/talk_over.h"

#define N 512

static int failed;
static void check(const char *what, int ok) {
  if (!ok) { printf("FAIL  %s\n", what); failed = 1; }
}

static void sound(int16_t *s, float loudness) {
  for (int i = 0; i < N; i++) s[i] = (int16_t)lrintf(loudness * ((float)rand() / RAND_MAX * 2 - 1) * 1.732f);
}

// `frames` of 32ms. Returns the first that said somebody speaks, or -1.
static int hear(talk_over_t *t, int frames, float left, float own) {
  int16_t l[N], o[N];
  int at = -1;
  for (int i = 0; i < frames; i++) {
    sound(l, left);
    sound(o, own);
    if (talk_over_hear(t, l, o, N) && at < 0) at = i;
  }
  return at;
}

int main(void) {
  talk_over_t t;
  talk_over_init(&t);
  check("not while it learns", hear(&t, 59, 200, 2000) < 0);
  talk_over_again(&t);
  check("not at its own voice", hear(&t, 300, 40, 2000) < 0);
  check("nor in its pauses", hear(&t, 3, 40, 0) < 0 && hear(&t, 30, 15, 0) < 0);
  check("not at a clap", hear(&t, 2, 3000, 2000) < 0 && hear(&t, 20, 20, 2000) < 0);
  int at = hear(&t, 10, 150, 2000);
  check("at a voice, within 0.2s", at >= 0 && at < 6);
  check("it may have been the start", talk_over_maybe(&t));
  talk_over_again(&t);
  check("which is forgotten", !talk_over_maybe(&t));
  // Louder, more is left of it.
  check("not at its own voice, loud", hear(&t, 100, 120, 5000) < 0);
  at = hear(&t, 10, 400, 5000);
  check("at a voice over that", at >= 0 && at < 6);
  // A fan is not a voice, once it has run for a while.
  hear(&t, 1500, 90, 0);
  talk_over_again(&t);
  check("not at a fan", hear(&t, 100, 90, 2000) < 0);
  at = hear(&t, 10, 500, 2000);
  check("at a voice over a fan", at >= 0 && at < 6);
  printf("talk_over: %s\n", failed ? "FAIL" : "OK");
  return failed;
}
