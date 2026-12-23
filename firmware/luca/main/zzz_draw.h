// Luca — the two "Z"s that drift up while asleep, from the PRD's sheet: each
// rises 34 units over 3.8s, growing, and fades in and out on the way; the
// second runs half a cycle behind. No LVGL dependency.
#pragma once

#include <string.h>
#include "mask.h"

// The box they move in, relative to the face centre, device px.
#define ZZZ_X 62
#define ZZZ_Y (-88)
#define ZZZ_W 56
#define ZZZ_H 108
#define ZZZ_CYCLE_MS 3800

static inline void zzz_stroke(const mask_t *m, float x0, float y0, float x1, float y1, float r, float alpha) {
  int n = (int)hypotf(x1 - x0, y1 - y0) + 1;
  for (int i = 0; i <= n; i++) {
    float k = (float)i / n;
    mask_dab(m, x0 + (x1 - x0) * k, y0 + (y1 - y0) * k, r, alpha);
  }
}

// `scale` is device px per sheet unit; `amount` (0..1) fades the pair.
static inline void zzz_draw(const mask_t *m, uint32_t t_ms, float scale, float amount) {
  memset(m->buf, 0, (size_t)m->stride * m->h);
  for (int i = 0; i < 2; i++) {
    float z = (float)((t_ms + i * ZZZ_CYCLE_MS / 2) % ZZZ_CYCLE_MS) / ZZZ_CYCLE_MS;
    float alpha = 255.0f * amount * sinf(z * 3.14159265f);
    if (alpha < 2.0f) continue;
    float k = (0.7f + 0.5f * z) * scale;
    float x = (34.0f + 10.0f * z) * scale - ZZZ_X;
    float y = (-7.0f - 34.0f * z) * scale - ZZZ_Y;
    float r = scale;  // the sheet's stroke is 2 units wide
    zzz_stroke(m, x, y, x + 9 * k, y, r, alpha);
    zzz_stroke(m, x + 9 * k, y, x, y + 10 * k, r, alpha);
    zzz_stroke(m, x, y + 10 * k, x + 9 * k, y + 10 * k, r, alpha);
  }
}
