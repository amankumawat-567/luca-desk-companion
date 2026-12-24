#include "face/ears_draw.h"

#include <math.h>
#include <string.h>
#include "face/anim_timeline.h"

#define DEG (3.14159265f / 180.0f)

// Outlines from the PRD's drawing: up one side to the tip and down the other
// as two cubic curves, then a slightly bulging base. The base's middle is 0, 0.
static const struct {
  float p[9][2];
  float height;
  float spread;  // px each ear stands further out than its eye
  float rot, flop;  // degrees outwards, awake and asleep
} SHAPES[] = {
    [EAR_CAT] = {{{-19, 0}, {-19, -15}, {-5, -38}, {3, -38}, {10, -38}, {19, -14}, {19, 0}, {0, 7}, {-19, 0}}, 38, 7, 16, 44},
    [EAR_BEAR] = {{{-16, 0}, {-27, -14}, {-20, -35}, {0, -35}, {20, -35}, {27, -14}, {16, 0}, {0, 7}, {-16, 0}}, 34, 13, 24, 44},
    [EAR_BUNNY] = {{{-9, 0}, {-17, -22}, {-13, -55}, {0, -55}, {13, -55}, {17, -22}, {9, 0}, {0, 5}, {-9, 0}}, 54, 3, 10, 68},
};

// The right ear's double twitch, 0..1.
static float twitch(uint32_t now_ms) {
  const float q = (float)(now_ms % 4700);
  return anim_hold(q, 3300, 3360, 3420, 3500) + anim_hold(q, 3560, 3620, 3680, 3780);
}

// Springing up when it hears its name: how far up, and the wobble on top.
static float perk(int32_t heard_ms, float *wobble) {
  const float u = (float)heard_ms;
  *wobble = 0;
  if (heard_ms < 0 || heard_ms > 2000) return 0;
  if (u > 130 && u < 1200) *wobble = expf(-(u - 130) / 170) * sinf((u - 130) / 55);
  return anim_hold(u, 0, 130, 1700, 2000);
}

ears_pose_t ears_on_face(ear_shape_t shape, float cx, float cy, float gap, float eye_h, const face_params_t *f,
                         float out, int32_t heard_ms, uint32_t now_ms) {
  float wobble;
  const float up = fmaxf(perk(heard_ms, &wobble), f->perk), asleep = f->zzz;
  const float gx = (f->l.gx + f->r.gx) / 2 * EYE_SCALE;
  const float gy = ((f->l.gy + f->r.gy) / 2 + f->ear_gy) * EYE_SCALE;
  const float rot = (SHAPES[shape].rot - (SHAPES[shape].rot - 3) * up) * (1 - asleep) + SHAPES[shape].flop * asleep;
  const float sy = (1 + 0.14f * up + 0.12f * wobble) * (1 - 0.14f * asleep) * out;
  const float spread = gap + SHAPES[shape].spread + 4 * asleep;
  float y = cy + gy * 0.7f * (1 - asleep) - eye_h / 2 - 9 - 2 * up + (eye_h / 2 + 4) * asleep;
  // Keeps the tips 24px from the edge, where this LCD shows noise.
  const float top = 24 + SHAPES[shape].height * sy;
  if (y < top) y = top;

  ears_pose_t e = {.l = {cx + gx - spread, y, -1, rot, 0.5f + 0.5f * out, sy},
                   .r = {cx + gx + spread, y, 1, rot, 0.5f + 0.5f * out, sy}};
  e.r.rot += 16 * twitch(now_ms) * (1 - up) * (1 - 0.6f * asleep);
  e.l.rot -= f->tilt;
  e.r.rot += f->tilt;
  return e;
}

#define CORNER_SCALE 0.42f

ears_pose_t ears_in_corner(ear_shape_t shape, float cx, float cy, float out, int32_t heard_ms, uint32_t now_ms) {
  float wobble;
  const float up = perk(heard_ms, &wobble);
  const float rot = SHAPES[shape].rot - (SHAPES[shape].rot - 3) * up;
  const float sx = CORNER_SCALE * (0.5f + 0.5f * out), sy = CORNER_SCALE * out * (1 + 0.14f * up + 0.12f * wobble);
  ears_pose_t e = {.l = {cx - 10, cy, -1, rot, sx, sy}, .r = {cx + 10, cy, 1, rot, sx, sy}};
  e.r.rot += 16 * twitch(now_ms) * (1 - up);
  return e;
}

#define PER_CURVE 9
#define POINTS (3 * PER_CURVE)

// The outline on screen; `inner` shrinks it into the inside of the ear.
static void outline(float (*to)[2], ear_shape_t shape, const ear_pose_t *p, bool inner) {
  const float(*q)[2] = SHAPES[shape].p;
  const float c = cosf(p->side * p->rot * DEG), s = sinf(p->side * p->rot * DEG);
  const float kx = p->side * p->sx * (inner ? 0.52f : 1), ky = p->sy * (inner ? 0.62f : 1);
  const float dy = inner ? -0.1f * SHAPES[shape].height * p->sy : 0;
  for (int i = 0; i < POINTS; i++) {
    const float t = (float)(i % PER_CURVE) / PER_CURVE, v = 1 - t;
    float xy[2];
    for (int k = 0; k < 2; k++) {
      const int j = i / PER_CURVE * 3;
      xy[k] = j < 6 ? v * v * v * q[j][k] + 3 * v * v * t * q[j + 1][k] + 3 * v * t * t * q[j + 2][k] + t * t * t * q[j + 3][k]
                    : v * v * q[6][k] + 2 * v * t * q[7][k] + t * t * q[8][k];
    }
    const float x = xy[0] * kx, y = xy[1] * ky + dy;
    to[i][0] = p->x + x * c - y * s;
    to[i][1] = p->y + x * s + y * c;
  }
}

ear_box_t ear_box(ear_shape_t shape, const ear_pose_t *p) {
  float o[POINTS][2];
  outline(o, shape, p, false);
  float x0 = o[0][0], x1 = x0, y0 = o[0][1], y1 = y0;
  for (int i = 1; i < POINTS; i++) {
    x0 = fminf(x0, o[i][0]);
    x1 = fmaxf(x1, o[i][0]);
    y0 = fminf(y0, o[i][1]);
    y1 = fmaxf(y1, o[i][1]);
  }
  ear_box_t b = {(int)floorf(x0), (int)floorf(y0), 0, 0};
  b.w = (int)ceilf(x1) - b.x + 1;
  b.h = (int)ceilf(y1) - b.y + 1;
  return b;
}

#define SUB 4       // lines sampled per row of pixels
#define UNIT 64     // a pixel's width, so sums stay in whole numbers
#define FULL (SUB * UNIT)
#define MAX_W 128

// Adds how much of each pixel of one row the outline covers, 0..FULL. This
// runs for every row of both ears in a frame, so it only looks closely at the
// two pixels where a span starts and ends.
static void cover_row(uint16_t *cov, int w, float (*o)[2], float left, float top) {
  for (int k = 0; k < SUB; k++) {
    const float y = top + ((float)k + 0.5f) * (1.0f / SUB);
    int x[8], n = 0;
    const float *a = o[POINTS - 1];
    for (int i = 0; i < POINTS; i++) {
      const float *b = o[i];
      if ((a[1] <= y) != (b[1] <= y) && n < 8) {
        const int at = (int)((a[0] + (y - a[1]) / (b[1] - a[1]) * (b[0] - a[0]) - left) * UNIT);
        int j = n++;
        for (; j > 0 && x[j - 1] > at; j--) x[j] = x[j - 1];
        x[j] = at;
      }
      a = b;
    }
    for (int i = 0; i + 1 < n; i += 2) {
      const int from = x[i] < 0 ? 0 : x[i], to = x[i + 1] > w * UNIT - 1 ? w * UNIT - 1 : x[i + 1];
      if (to <= from) continue;
      const int first = from / UNIT, last = to / UNIT;
      if (first == last) {
        cov[first] += to - from;
        continue;
      }
      cov[first] += (first + 1) * UNIT - from;
      for (int c = first + 1; c < last; c++) cov[c] += UNIT;
      cov[last] += to - last * UNIT;
    }
  }
}

static uint16_t mix(uint32_t back, uint32_t outer, uint32_t inner, int o, int i) {
  int c[3];
  for (int k = 0; k < 3; k++) {
    const int sh = 16 - 8 * k;
    int v = (int)(back >> sh & 255);
    v += ((int)(outer >> sh & 255) - v) * o / FULL;
    v += ((int)(inner >> sh & 255) - v) * i / FULL;
    c[k] = v;
  }
  return (uint16_t)((c[0] >> 3) << 11 | (c[1] >> 2) << 5 | c[2] >> 3);
}

void ear_draw(uint16_t *px, ear_shape_t shape, const ear_pose_t *p, const ear_box_t *b, uint32_t back, uint32_t outer,
              uint32_t inner) {
  float o[POINTS][2], in[POINTS][2];
  uint16_t co[MAX_W], ci[MAX_W];
  if (b->w > MAX_W) return;
  outline(o, shape, p, false);
  outline(in, shape, p, true);
  const uint16_t plain_back = mix(back, outer, inner, 0, 0), plain_outer = mix(back, outer, inner, FULL, 0),
                 plain_inner = mix(back, outer, inner, FULL, FULL);
  for (int y = 0; y < b->h; y++, px += b->w) {
    memset(co, 0, (size_t)b->w * sizeof(co[0]));
    memset(ci, 0, (size_t)b->w * sizeof(ci[0]));
    cover_row(co, b->w, o, (float)b->x, (float)(b->y + y));
    cover_row(ci, b->w, in, (float)b->x, (float)(b->y + y));
    for (int x = 0; x < b->w; x++) {
      if (co[x] == 0) px[x] = plain_back;
      else if (ci[x] == FULL) px[x] = plain_inner;
      else if (co[x] == FULL && ci[x] == 0) px[x] = plain_outer;
      else px[x] = mix(back, outer, inner, co[x], ci[x]);
    }
  }
}
