#include "eye_draw.h"

#include <stdbool.h>

static void px_add(uint8_t *px, float a) {
  if (a <= 0.0f) return;
  int v = *px + (int)(a * 255.0f + 0.5f);
  *px = v > 255 ? 255 : (uint8_t)v;
}

// Fills one canvas column from y0 to y1 (fractional, for antialiased ends)
// at `cov` coverage.
static void col_fill(uint8_t *buf, int stride, int h, int col, float y0, float y1, float cov) {
  if (y1 <= 0.0f || y0 >= (float)h || y1 <= y0) return;
  if (y0 < 0.0f) y0 = 0.0f;
  if (y1 > (float)h) y1 = (float)h;

  int i0 = (int)y0;
  int i1 = (int)y1;
  if (i1 >= h) i1 = h - 1;
  if (i0 > i1) return;

  if (i0 == i1) {
    px_add(&buf[(size_t)i0 * stride + col], (y1 - y0) * cov);
    return;
  }
  px_add(&buf[(size_t)i0 * stride + col], ((float)(i0 + 1) - y0) * cov);
  uint8_t full = (uint8_t)(cov * 255.0f + 0.5f);
  for (int i = i0 + 1; i < i1; i++) buf[(size_t)i * stride + col] = full;
  px_add(&buf[(size_t)i1 * stride + col], (y1 - (float)i1) * cov);
}

// Dizzy: an Archimedean spiral of 2.5 turns, stamped as overlapping round
// dabs. A 3px step under an 8px stroke scallops the edge by only 0.2px.
#define SPIRAL_R 18.0f                     // outer radius, sheet units
#define SPIRAL_SWEEP (5.0f * 3.14159265f)  // 2.5 turns
#define SPIRAL_STROKE 2.0f                 // half the stroke width, sheet units

static void spiral_draw(const mask_t *m, const eye_params_t *p, float side, float cx, float cy, float scale) {
  const float grow = SPIRAL_R * p->spiral * scale / SPIRAL_SWEEP;  // px of radius per radian
  for (float a = 0.0f; a < SPIRAL_SWEEP;) {
    float r = scale + a * grow;
    mask_dab(m, cx + side * r * cosf(a + p->spin), cy + r * sinf(a + p->spin), SPIRAL_STROKE * scale, 255.0f);
    a += 3.0f / (r > 6.0f ? r : 6.0f);
  }
}

// The eye flattens as the spiral grows and swaps over halfway, as in the sheet.
static bool is_spiral(const eye_params_t *p) { return p->spiral > 0.5f; }

eye_extent_t eye_extent(const eye_params_t *p, float scale) {
  if (is_spiral(p)) {
    float r = (1.0f + SPIRAL_R * p->spiral + SPIRAL_STROKE) * scale + 1.0f;
    return (eye_extent_t){r, r};
  }
  return (eye_extent_t){p->w * 0.5f * scale, p->h * 0.5f * scale * (1.0f - p->spiral)};
}

// Scanned by column: for each x across the eye, the lid line and the cheek
// curve are both functions of x, so every column is one unbroken vertical
// span — which keeps the whole shape, lids and all, to a single pass.
void eye_draw(const mask_t *m, const eye_params_t *p, float side, float cx, float cy, float scale) {
  cx += p->gx * scale;
  cy += p->gy * scale;
  if (is_spiral(p)) {
    spiral_draw(m, p, side, cx, cy, scale);
    return;
  }
  const eye_extent_t half = eye_extent(p, scale);
  const float A = half.w, B = half.h;
  if (A < 0.5f || B < 0.25f) return;
  const float inv_n = 1.0f / p->n;

  int first = (int)(cx - A), last = (int)(cx + A) + 1;
  if (first < 0) first = 0;
  if (last > m->w - 1) last = m->w - 1;
  for (int col = first; col <= last; col++) {
    float X = (float)col + 0.5f - cx;
    float ax = fabsf(X) / A;
    if (ax >= 1.0f) continue;

    // Fade the outermost column or two so the left/right tips aren't stepped.
    float cov = A - fabsf(X);
    if (cov > 1.0f) cov = 1.0f;
    if (cov <= 0.0f) continue;

    float y_half = B * powf(1.0f - powf(ax, p->n), inv_n);
    float upper = -B + p->lid * 2.0f * B - side * p->slant * X;
    float lower = B - p->cheek * 1.15f * B * (1.0f - ax * ax);

    float ylo = upper > -y_half ? upper : -y_half;
    float yhi = lower < y_half ? lower : y_half;
    if (yhi > ylo) col_fill(m->buf, m->stride, m->h, col, cy + ylo, cy + yhi, cov);
  }
}
