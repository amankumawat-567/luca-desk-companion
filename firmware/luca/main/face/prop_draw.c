#include "face/prop_draw.h"

#include <string.h>

// How much of a pixel at (x, y) the shape covers, 0..1. Sizes are screen px.
static float edge(float inside) { return inside < -0.5f ? 0 : (inside > 0.5f ? 1 : inside + 0.5f); }

static float ellipse(float x, float y, float a, float b) {
  const float r = sqrtf(x * x / (a * a) + y * y / (b * b));
  return edge((1 - r) * (a < b ? a : b));
}

static float star(float x, float y, float k) {  // four thin points
  const float sx = sqrtf(fabsf(x) + 0.05f), sy = sqrtf(fabsf(y) + 0.05f), r = sqrtf(14 * k);
  const float slope = 0.5f * sqrtf(1 / (sx * sx) + 1 / (sy * sy));
  return edge((r - sx - sy) / slope);
}

static float drop(float x, float y, float k) {
  if (y >= 4 * k) return edge(7 * k - hypotf(x, y - 4 * k));
  const float up = (y + 10 * k) / (14 * k);
  return up <= 0 ? 0 : edge(7 * k * sinf(1.5708f * up) - fabsf(x));
}

static float heart(float x, float y, float k) {
  const float ax = fabsf(x) / k, ay = y / k;
  if (ay < -3) return edge((5.6f - hypotf(ax - 4.6f, ay + 3)) * k);
  const float down = (ay + 3) / 12;
  return down >= 1 ? 0 : edge((10.2f * (1 - down * sqrtf(sqrtf(down))) - ax) * k * 0.8f);
}

static void stroke(const mask_t *m, float x0, float y0, float x1, float y1, float r) {
  const int n = (int)hypotf(x1 - x0, y1 - y0) + 1;
  for (int i = 0; i <= n; i++) mask_dab(m, x0 + (x1 - x0) * i / n, y0 + (y1 - y0) * i / n, r, 255);
}

static void curve(const mask_t *m, float cx, float cy, float k, const float p[8], float r) {
  for (int i = 0; i <= 24; i++) {
    const float t = i / 24.0f, s = 1 - t;
    const float a = s * s * s, b = 3 * s * s * t, c = 3 * s * t * t, d = t * t * t;
    mask_dab(m, cx + k * (a * p[0] + b * p[2] + c * p[4] + d * p[6]), cy + k * (a * p[1] + b * p[3] + c * p[5] + d * p[7]), r * k, 255);
  }
}

void prop_draw(const mask_t *m, prop_kind_t kind, float k) {
  memset(m->buf, 0, (size_t)m->stride * m->h);
  if (kind == PROP_NONE || k < 0.05f) return;
  const float cx = m->w * 0.5f, cy = m->h * 0.5f;
  if (kind == PROP_QUESTION) {
    curve(m, cx, cy, k, (const float[]){-9, -8, -9, -21, 11, -21, 11, -8}, 3);
    curve(m, cx, cy, k, (const float[]){11, -8, 11, 2, 0, 2, 0, 11}, 3);
    mask_dab(m, cx, cy + 22 * k, 3 * k, 255);
    return;
  }
  const float reach_x = (kind == PROP_BLUSH ? 20 : kind == PROP_BAR ? 18 : 15) * k + 1;
  const float reach_y = (kind == PROP_NOTE ? 18 : 15) * k + 1;
  int x0 = (int)(cx - reach_x), x1 = (int)(cx + reach_x), y0 = (int)(cy - reach_y), y1 = (int)(cy + reach_y);
  if (x0 < 0) x0 = 0;
  if (y0 < 0) y0 = 0;
  if (x1 > m->w - 1) x1 = m->w - 1;
  if (y1 > m->h - 1) y1 = m->h - 1;
  for (int row = y0; row <= y1; row++) {
    uint8_t *line = m->buf + (size_t)row * m->stride;
    const float y = (float)row + 0.5f - cy;
    for (int col = x0; col <= x1; col++) {
      const float x = (float)col + 0.5f - cx;
      float cov = 0;
      switch (kind) {
        case PROP_STAR: cov = star(x, y, k); break;
        case PROP_DROP: cov = drop(x, y, k); break;
        case PROP_HEART: cov = heart(x, y, k); break;
        case PROP_NOTE: cov = ellipse(x, y - 12 * k, 7 * k, 5 * k); break;
        case PROP_BLUSH: cov = ellipse(x, y, 20 * k, 8 * k); break;
        case PROP_BAR: cov = edge(18 * k - fabsf(x)) * edge(4.5f * k - fabsf(y)); break;
        default: break;
      }
      line[col] = (uint8_t)(cov * 255);
    }
  }
  if (kind == PROP_NOTE) {
    stroke(m, cx + 5.7f * k, cy + 12 * k, cx + 5.7f * k, cy - 8 * k, 1.7f * k);
    stroke(m, cx + 6 * k, cy - 6.5f * k, cx + 13.5f * k, cy - 2 * k, 2.8f * k);
  }
}
