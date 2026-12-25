#include "face/more_faces.h"

#include <math.h>
#include "face/anim_timeline.h"

// Sizes here are screen pixels, two to an eye unit, as in the drawings these
// come from.

#define PI 3.14159265f
#define TALLEST 67.0f  // px from the socket: what the eye's canvas has room for

typedef struct {
  float round;  // 0 the theme's eye, 1 happy's arc
  float kw, kh;  // times as wide, as tall
  float lid, slant;
  float x, y;
  float n;  // how rounded; 0: as the theme has it
} look_t;

static float wave(uint32_t t, uint32_t period) { return anim_wave((float)(t % period), (float)period); }
static float part(uint32_t t, uint32_t period) { return (float)(t % period) / (float)period; }

static eye_params_t eye(eye_params_t rest, look_t l) {
  eye_params_t e = rest;
  if (l.kw == 0) l.kw = 1;
  if (l.kh == 0) l.kh = 1;
  e.w = (rest.w + (38.0f - rest.w) * l.round) * l.kw;
  e.h = (rest.h + (40.0f - rest.h) * l.round) * l.kh;
  if (e.h > TALLEST - 4) e.h = TALLEST - 4;
  e.n = l.n > 0 ? l.n : rest.n;
  e.n += (2.2f - e.n) * l.round;
  e.cheek = l.round;
  e.lid = l.lid;
  e.slant = l.slant;
  e.gx = l.x / 2;
  const float most = (TALLEST - e.h) / 2;
  e.gy = fmaxf(-most, fminf(most, l.y / 2));
  return e;
}

static face_params_t two(eye_params_t rest, look_t l, look_t r) {
  face_params_t f = {0};
  f.l = eye(rest, l);
  f.r = eye(rest, r);
  return f;
}
static face_params_t both(eye_params_t rest, look_t l) { return two(rest, l, l); }

// x and y as in the drawings: 296 x 240, with the face in the middle.
static prop_t prop(prop_kind_t kind, prop_color_t color, float x, float y, float k, float show) {
  return (prop_t){kind, color, (x - 148) / 2, (y - 120) / 2, k, fmaxf(0, fminf(1, show))};
}

static face_params_t with(face_params_t f, prop_t a, prop_t b) {
  f.prop[0] = a;
  f.prop[1] = b;
  return f;
}
static const prop_t NOTHING = {0};

// --- Music: the beat moves them ---------------------------------------------

static face_params_t pop(eye_params_t rest, uint32_t u, float beats) {
  const float hop = sinf(beats * PI), x = 6 * sinf(beats * PI / 2);
  const float a = part(u, 1800), b = part(u + 900, 1800);
  face_params_t f = two(rest, (look_t){.round = 1, .x = x, .y = 10 - 24 * fmaxf(0, hop)},
                        (look_t){.round = 1, .x = x, .y = 10 - 24 * fmaxf(0, -hop)});
  f.tilt = 8 * hop;
  return with(f, prop(PROP_NOTE, PROP_EYE, 38, 80 - 50 * a, 1, sinf(a * PI)),
              prop(PROP_NOTE, PROP_EYE, 250, 90 - 50 * b, 1, sinf(b * PI)));
}

static face_params_t dance(eye_params_t rest, float beats) {
  const float up = fabsf(sinf(beats * PI));
  face_params_t f = both(rest, (look_t){.x = 22 * sinf(beats * PI / 2), .y = 12 - 30 * up, .kw = 1.1f - 0.12f * up, .kh = 0.88f + 0.2f * up});
  f.tilt = 12 * sinf((beats - 0.24f) * PI / 2);
  return f;
}

static face_params_t hiphop(eye_params_t rest, float beats) {
  const float nod = anim_hold(fmodf(beats, 1) * 680, 0, 90, 160, 560);
  face_params_t f = both(rest, (look_t){.lid = 0.36f, .x = 8 * sinf(beats * PI / 2), .y = -4 + 20 * nod});
  f.ear_gy = 3 * nod;
  return f;
}

static face_params_t rock(eye_params_t rest, float beats) {
  const float bang = fabsf(sinf(beats * PI));
  return both(rest, (look_t){.lid = 0.3f, .slant = -0.3f, .x = 5 * sinf(beats * PI / 2), .y = -12 + 30 * bang, .kh = 1 - 0.06f * bang});
}

static face_params_t lofi(eye_params_t rest, uint32_t u) {
  const float a = part(u, 4200);
  return with(both(rest, (look_t){.kh = 0.15f, .x = 14 * wave(u, 5200), .y = 8 + 5 * wave(u, 2600)}),
              prop(PROP_NOTE, PROP_EYE, 246, 84 - 34 * a, 1, 0.8f * sinf(a * PI)), NOTHING);
}

static face_params_t romantic(eye_params_t rest, uint32_t u) {
  const float sway = 10 * wave(u, 3600), y = 8 + 3 * wave(u, 1800), a = part(u, 2600), b = part(u + 1300, 2600);
  return with(two(rest, (look_t){.round = 0.72f, .x = 7 + sway, .y = y}, (look_t){.round = 0.72f, .x = -7 + sway, .y = y}),
              prop(PROP_HEART, PROP_EYE, 120 + 10 * sinf(a * 6), 62 - 34 * a, 1.1f, sinf(a * PI)),
              prop(PROP_HEART, PROP_EYE, 184 - 10 * sinf(b * 6), 62 - 34 * b, 0.8f, sinf(b * PI)));
}

static face_params_t sad_song(eye_params_t rest, uint32_t u) {
  const float x = 9 * wave(u, 4800), a = part(u, 3400);
  return with(both(rest, (look_t){.lid = 0.36f, .slant = 0.5f, .x = x, .y = 10 + 4 * wave(u, 2400)}),
              prop(PROP_DROP, PROP_WATER, 66 + x, 150 + 90 * a, 1.1f, anim_hold(a, 0, 0.08f, 0.45f, 0.6f)), NOTHING);
}

static face_params_t focus(eye_params_t rest, uint32_t u) {
  const float blink = anim_hold((float)(u % 5600), 3600, 3850, 3950, 4300);
  return both(rest, (look_t){.lid = 0.2f, .kh = 0.92f * (1 - 0.85f * blink), .x = 5 * wave(u, 7000), .y = 2 * wave(u, 5200)});
}

// --- Everyday ---------------------------------------------------------------

static face_params_t surprised(eye_params_t rest, uint32_t t) {
  const float u = (float)t, wide = anim_go(u, 0, 100), shiver = 2 * sinf(u / 40) * anim_hold(u, 100, 120, 400, 600);
  face_params_t f = both(rest, (look_t){.kw = 1 - 0.08f * wide, .kh = 1 + 0.24f * wide, .n = rest.n + (2.2f - rest.n) * wide, .y = -8 * wide + shiver});
  f.perk = wide;
  return f;
}

static face_params_t laughing(eye_params_t rest, uint32_t u) {
  const float ha = sinf((float)u / 62);
  return with(both(rest, (look_t){.round = 1, .x = 3 * sinf((float)u / 140), .y = 4 + 7 * ha}),
              prop(PROP_DROP, PROP_WATER, 46, 130 + 4 * ha, 0.8f, 0.9f), prop(PROP_DROP, PROP_WATER, 250, 130 - 4 * ha, 0.8f, 0.9f));
}

static face_params_t crying(eye_params_t rest, uint32_t u) {
  const float a = part(u, 1100), b = part(u + 550, 1100);
  return with(both(rest, (look_t){.lid = 0.3f, .slant = 0.55f, .x = 2 * sinf((float)u / 50), .y = 4}),
              prop(PROP_DROP, PROP_WATER, 92, 160 + 66 * a, 1.2f, 1 - a), prop(PROP_DROP, PROP_WATER, 204, 160 + 66 * b, 1.2f, 1 - b));
}

static face_params_t confused(eye_params_t rest, uint32_t t) {
  const float in = anim_go((float)t, 0, 250), x = 4 * wave(t, 2600);
  face_params_t f = two(rest, (look_t){.lid = 0.42f * in, .x = x, .y = 8 * in},
                        (look_t){.kw = 1 + 0.06f * in, .kh = 1 + 0.12f * in, .x = x, .y = -8 * in});
  f.tilt = 8 * in;
  return with(f, prop(PROP_QUESTION, PROP_EYE, 258, 48 + 4 * wave(t, 1600), 1, in), NOTHING);
}

static face_params_t proud(eye_params_t rest, uint32_t t) {
  const float in = anim_go((float)t, 0, 600), twinkle = 0.7f + 0.5f * fabsf(wave(t, 1500));
  face_params_t f = both(rest, (look_t){.round = 0.9f * in, .kw = 1 + 0.05f * in, .y = -14 * in});
  f.perk = 0.5f * in;
  return with(f, prop(PROP_STAR, PROP_BRIGHT, 252, 58, twinkle * in, in), prop(PROP_STAR, PROP_BRIGHT, 42, 74, (1.3f - twinkle) * 0.8f * in, in));
}

static face_params_t shy(eye_params_t rest, uint32_t t) {
  const float u = (float)t, in = anim_go(u, 0, 300), peek = anim_hold(u, 1200, 1450, 2150, 2350);
  return with(both(rest, (look_t){.kw = 1 - 0.08f * in, .kh = 1 - (0.28f - 0.14f * peek) * in, .x = (-20 + 22 * peek) * in, .y = (14 - 10 * peek) * in}),
              prop(PROP_BLUSH, PROP_SOFT, 58, 190, 1, in), prop(PROP_BLUSH, PROP_SOFT, 238, 190, 1, in));
}

static face_params_t winking(eye_params_t rest, uint32_t t) {
  const float shut = anim_hold((float)t, 250, 370, 950, 1110);
  return with(two(rest, (look_t){.kw = 1 + 0.05f * shut, .y = -4 * shut}, (look_t){.kw = 1 + 0.1f * shut, .kh = 1 - 0.86f * shut, .y = 6 * shut}),
              prop(PROP_STAR, PROP_BRIGHT, 256, 74, shut, shut), NOTHING);
}

static face_params_t cool(eye_params_t rest, uint32_t t) {
  const float in = anim_go((float)t, 0, 250), x = 8 * wave(t, 4200), glint = part(t, 3000);
  return with(both(rest, (look_t){.lid = 0.5f * in, .kw = 1 + 0.22f * in, .kh = 1 + 0.06f * in, .x = x}),
              prop(PROP_BAR, PROP_EYE, 148 + x, 125.5f, 1, in), prop(PROP_STAR, PROP_GLINT, 66 + x + 70 * glint, 136, 0.8f * sinf(glint * PI), in));
}

static face_params_t worried(eye_params_t rest, uint32_t t) {
  const float a = part(t, 2000);
  return with(both(rest, (look_t){.slant = 0.34f, .lid = 0.12f, .kh = 0.86f, .x = 12 * wave(t, 2600) + sinf((float)t / 45), .y = 4}),
              prop(PROP_DROP, PROP_WATER, 260, 60 + 34 * a, 1.1f, sinf(a * PI)), NOTHING);
}

static face_params_t starstruck(eye_params_t rest, uint32_t t) {
  const float in = anim_go((float)t, 0, 250), big = 1 + 0.06f * wave(t, 700), star = (1.5f + 0.35f * wave(t, 700)) * in;
  return with(both(rest, (look_t){.kw = 1.12f * big, .kh = 1.08f * big, .n = 2.6f}),
              prop(PROP_STAR, PROP_DARK, 96, 118, star, in), prop(PROP_STAR, PROP_DARK, 200, 118, star, in));
}

static face_params_t bored(eye_params_t rest, uint32_t t) {
  const float in = anim_go((float)t, 0, 600), sigh = anim_hold((float)(t % 5200), 3400, 3900, 4300, 4900);
  return both(rest, (look_t){.lid = (0.48f + 0.1f * sigh) * in, .x = 20 * wave(t, 5200) * in, .y = (-4 + 16 * sigh) * in});
}

bool more_faces_has(mood_t mood) { return mood >= MOOD_POP && mood <= MOOD_BORED; }

uint32_t more_faces_ms(mood_t mood) {
  switch (mood) {
    case MOOD_WINK: return 1500;
    case MOOD_SURPRISED: return 2000;
    case MOOD_CRYING: return 4000;
    case MOOD_CONFUSED: return 5000;
    default: return 3000;
  }
}

face_params_t more_faces_eval(mood_t mood, eye_params_t rest, uint32_t u, float beats) {
  switch (mood) {
    case MOOD_POP: return pop(rest, u, beats);
    case MOOD_DANCE: return dance(rest, beats);
    case MOOD_HIPHOP: return hiphop(rest, beats);
    case MOOD_ROCK: return rock(rest, beats);
    case MOOD_LOFI: return lofi(rest, u);
    case MOOD_ROMANTIC: return romantic(rest, u);
    case MOOD_SAD_SONG: return sad_song(rest, u);
    case MOOD_FOCUS: return focus(rest, u);
    case MOOD_SURPRISED: return surprised(rest, u);
    case MOOD_LAUGHING: return laughing(rest, u);
    case MOOD_CRYING: return crying(rest, u);
    case MOOD_CONFUSED: return confused(rest, u);
    case MOOD_PROUD: return proud(rest, u);
    case MOOD_SHY: return shy(rest, u);
    case MOOD_WINK: return winking(rest, u);
    case MOOD_COOL: return cool(rest, u);
    case MOOD_WORRIED: return worried(rest, u);
    case MOOD_STARSTRUCK: return starstruck(rest, u);
    default: return bored(rest, u);
  }
}
