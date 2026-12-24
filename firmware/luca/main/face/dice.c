#include "face/dice.h"

#include <string.h>
#include "face/anim_timeline.h"

die_t dice_pose(int i, uint32_t now_ms, uint32_t age_ms, int result) {
  const uint32_t t = now_ms % 1260000;  // keeps the sums below exact, and loops with every period
  die_t d = {.open = 1.0f, .face = result};
  if (result == 0) {
    d.open = 1.0f - 0.9f * anim_blink((float)(t % 4200), 1300.0f);
  } else if (age_ms < DICE_ROLL_MS) {
    float r = 1.0f - anim_go((float)age_ms, 500, DICE_ROLL_MS);
    d.dx = r * 9.0f * anim_wave((float)((t + i * 40) % 120), 120.0f);
    d.dy = -r * 14.0f * fabsf(anim_wave((float)((t + i * 60) % 260), 260.0f));
    d.rot = r * 0.5f * anim_wave((float)((t + i * 50) % 200), 200.0f);
    if (r > 0.05f) d.face = 1 + (int)(i ? t / 70 + 3 : t / 90) % 6;
  }
  return d;
}

die_t coin_pose(uint32_t now_ms, uint32_t age_ms, int side) {
  die_t d = {.open = 1.0f, .face = side ? side : COIN_HEADS, .coin = true};
  if (!side || age_ms >= DICE_ROLL_MS) {
    if (!side) d.open = 1.0f - 0.9f * anim_blink((float)(now_ms % 4200), 1300.0f);
    return d;
  }
  // Three whole turns, slowing down, so it ends the right way up.
  const float u = (float)age_ms / DICE_ROLL_MS, turns = 3.0f * (1.0f - (1.0f - u) * (1.0f - u));
  const float c = cosf(turns * 2.0f * 3.14159265f);
  d.open = fmaxf(fabsf(c), 0.06f);
  if (c < 0) d.face = side == COIN_HEADS ? COIN_TAILS : COIN_HEADS;
  d.dy = -14.0f * sinf(u * 3.14159265f);
  return d;
}

// Colours one pixel of a superellipse with n = 4, like the eyes, or of a
// circle. True if it's in the solid part.
static inline bool edge(float X, float Y, float a, float inner, bool round, uint8_t *px) {
  const float X2 = X * X, Y2 = Y * Y, q = round ? (X2 + Y2) * (X2 + Y2) : X2 * X2 + Y2 * Y2;
  if (q <= inner) return true;
  const float a1 = a + 0.5f;
  if (q < a1 * a1 * a1 * a1) *px = (uint8_t)(fminf(a1 - sqrtf(sqrtf(q)), 1.0f) * 255.0f);
  return false;
}

void dice_draw(const mask_t *m, const die_t *d, float cx, float cy) {
  const float c = cosf(d->rot), s = sinf(d->rot);
  const float a = DIE_HALF, stretch = 1.0f / d->open;
  const float inner = (a - 1.0f) * (a - 1.0f) * (a - 1.0f) * (a - 1.0f);
  cx += d->dx;
  cy += d->dy;

  int x0 = (int)(cx - DIE_REACH), x1 = (int)(cx + DIE_REACH), y0 = (int)(cy - DIE_REACH), y1 = (int)(cy + DIE_REACH);
  if (x0 < 0) x0 = 0;
  if (y0 < 0) y0 = 0;
  if (x1 > m->w - 1) x1 = m->w - 1;
  if (y1 > m->h - 1) y1 = m->h - 1;
  for (int y = y0; y <= y1; y++) {
    uint8_t *line = m->buf + (size_t)y * m->stride;
    // The die's own coordinates, stepped along the row.
    float px = (float)x0 + 0.5f - cx, py = (float)y + 0.5f - cy;
    float X = px * c + py * s, Y = (py * c - px * s) * stretch;
    const float dX = c, dY = -s * stretch;
    // It has no dents, so a row is edge, solid, edge: only the edges need
    // working out. From the left up to the solid part, then from the right.
    int left = x0;
    for (; left <= x1; left++, X += dX, Y += dY) {
      if (edge(X, Y, a, inner, d->coin, &line[left])) break;
    }
    if (left > x1) continue;
    X += dX * (float)(x1 - left);
    Y += dY * (float)(x1 - left);
    int right = x1;
    for (; right > left; right--, X -= dX, Y -= dY) {
      if (edge(X, Y, a, inner, d->coin, &line[right])) break;
    }
    memset(line + left, 255, (size_t)(right - left + 1));
  }

  // Which of the nine places have a pip, for each face: rows top to bottom.
  if (d->coin) {
    // Drawn on the coin, so they squash with it.
    static const float HEADS[][3] = {{-15, -4, 8}, {15, -4, 8}, {-12, 14, 3.5f}, {-8, 17, 3.5f},
                                      {-4, 18.5f, 3.5f}, {0, 19, 3.5f}, {4, 18.5f, 3.5f}, {8, 17, 3.5f}, {12, 14, 3.5f}};
    static const float TAILS[][3] = {{0, 0, 7}, {0, -22, 5}, {19, -11, 5}, {19, 11, 5}, {0, 22, 5}, {-19, 11, 5}, {-19, -11, 5}};
    if (d->open < 0.35f) return;  // nearly edge on
    const bool heads = d->face == COIN_HEADS;
    for (int k = 0; k < (heads ? 9 : 7); k++) {
      const float *p = heads ? HEADS[k] : TAILS[k];
      mask_cut_dab(m, cx + p[0], cy + p[1] * d->open, p[2] * (0.4f + 0.6f * d->open));
    }
    return;
  }
  static const uint16_t PIPS[7] = {0, 0x010, 0x101, 0x111, 0x145, 0x155, 0x16d};
  if (d->face < 1 || d->face > 6) return;
  for (int k = 0; k < 9; k++) {
    if (!(PIPS[d->face] >> k & 1)) continue;
    float u = (float)(k % 3 - 1) * 21.0f, v = (float)(k / 3 - 1) * 21.0f;
    mask_cut_dab(m, cx + u * c - v * s, cy + u * s + v * c, 8.0f);
  }
}
