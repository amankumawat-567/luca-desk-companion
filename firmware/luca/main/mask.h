// Luca — drawing round strokes into an A8 alpha mask. No LVGL dependency.
#pragma once

#include <math.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
  uint8_t *buf;
  int w, h, stride;
} mask_t;

// One antialiased dab of radius r, up to `alpha` (0..255). A stroke is a row
// of overlapping dabs; keeping the strongest value makes them join cleanly.
static inline void mask_dab(const mask_t *m, float px, float py, float r, float alpha) {
  const float outer = r + 0.5f, inner = r - 0.5f;
  const uint8_t full = (uint8_t)alpha;
  int x0 = (int)(px - outer), x1 = (int)(px + outer) + 1;
  int y0 = (int)(py - outer), y1 = (int)(py + outer) + 1;
  if (x0 < 0) x0 = 0;
  if (y0 < 0) y0 = 0;
  if (x1 > m->w - 1) x1 = m->w - 1;
  if (y1 > m->h - 1) y1 = m->h - 1;
  for (int y = y0; y <= y1; y++) {
    uint8_t *line = m->buf + (size_t)y * m->stride;
    float dy = (float)y + 0.5f - py;
    for (int x = x0; x <= x1; x++) {
      if (line[x] >= full) continue;
      float dx = (float)x + 0.5f - px;
      float d2 = dx * dx + dy * dy;
      if (d2 >= outer * outer) continue;
      uint8_t a = d2 <= inner * inner ? full : (uint8_t)((outer - sqrtf(d2)) * alpha);
      if (a > line[x]) line[x] = a;
    }
  }
}

// The opposite: cuts an antialiased round hole.
static inline void mask_cut_dab(const mask_t *m, float px, float py, float r) {
  const int reach = (int)r + 2;
  for (int y = (int)py - reach; y <= (int)py + reach; y++) {
    if (y < 0 || y >= m->h) continue;
    uint8_t *line = m->buf + (size_t)y * m->stride;
    for (int x = (int)px - reach; x <= (int)px + reach; x++) {
      if (x < 0 || x >= m->w) continue;
      float dx = (float)x + 0.5f - px, dy = (float)y + 0.5f - py;
      float cov = r + 0.5f - sqrtf(dx * dx + dy * dy);
      if (cov > 0.0f) line[x] = cov >= 1.0f ? 0 : (uint8_t)(line[x] * (1.0f - cov));
    }
  }
}
