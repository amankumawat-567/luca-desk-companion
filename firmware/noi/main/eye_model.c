#include "eye_model.h"

#include <math.h>
#include <string.h>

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

// Scanned by column: for each x across the eye, the lid line and the cheek
// curve are both functions of x, so every column is one unbroken vertical
// span — which keeps the whole shape, lids and all, to a single pass.
// Dizzy: an Archimedean spiral of 2.5 turns, stamped as overlapping round
// dabs. A 3px step under an 8px stroke scallops the edge by only 0.2px.
#define SPIRAL_R 18.0f                     // outer radius, sheet units
#define SPIRAL_SWEEP (5.0f * 3.14159265f)  // 2.5 turns
#define SPIRAL_STROKE_R (2.0f * EYE_SCALE)

static void stamp_dab(eye_t *eye, float px, float py) {
  const float outer = SPIRAL_STROKE_R + 0.5f, inner = SPIRAL_STROKE_R - 0.5f;
  int x0 = (int)(px - outer), x1 = (int)(px + outer) + 1;
  int y0 = (int)(py - outer), y1 = (int)(py + outer) + 1;
  if (x0 < 0) x0 = 0;
  if (y0 < 0) y0 = 0;
  if (x1 > eye->w - 1) x1 = eye->w - 1;
  if (y1 > eye->h - 1) y1 = eye->h - 1;
  for (int y = y0; y <= y1; y++) {
    uint8_t *line = eye->buf + (size_t)y * eye->stride;
    float dy = (float)y + 0.5f - py;
    for (int x = x0; x <= x1; x++) {
      if (line[x] == 255) continue;
      float dx = (float)x + 0.5f - px;
      float d2 = dx * dx + dy * dy;
      if (d2 >= outer * outer) continue;
      uint8_t a = d2 <= inner * inner ? 255 : (uint8_t)((outer - sqrtf(d2)) * 255.0f);
      if (a > line[x]) line[x] = a;
    }
  }
}

static void spiral_render(eye_t *eye, float cx, float cy) {
  const eye_params_t *p = &eye->params;
  const float grow = SPIRAL_R * p->spiral * EYE_SCALE / SPIRAL_SWEEP;  // px of radius per radian
  for (float a = 0.0f; a < SPIRAL_SWEEP;) {
    float r = EYE_SCALE + a * grow;
    stamp_dab(eye, cx + eye->side * r * cosf(a + p->spin), cy + r * sinf(a + p->spin));
    a += 3.0f / (r > 6.0f ? r : 6.0f);
  }
}

static int clampi(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

static void eye_render(eye_t *eye) {
  const eye_params_t *p = &eye->params;
  memset(eye->buf, 0, (size_t)eye->stride * eye->h);

  // The eye flattens as the spiral grows and swaps over halfway, as in the sheet.
  const bool spiral = p->spiral > 0.5f;
  const float spiral_half = (1.0f + SPIRAL_R * p->spiral) * EYE_SCALE + SPIRAL_STROKE_R + 1.0f;
  // Half width and height of what's drawn, device px.
  const float A = spiral ? spiral_half : p->w * 0.5f * EYE_SCALE;
  const float B = spiral ? spiral_half : p->h * 0.5f * EYE_SCALE * (1.0f - p->spiral);
  const float gx = p->gx * EYE_SCALE;
  const float gy = p->gy * EYE_SCALE;
  const float half_w = eye->w * 0.5f;
  const float half_h = eye->h * 0.5f;
  const bool drawn = (A >= 0.5f && B >= 0.25f);

  if (spiral) {
    spiral_render(eye, half_w + gx, half_h + gy);
  } else if (drawn) {
    const float inv_n = 1.0f / p->n;

    for (int col = 0; col < eye->w; col++) {
      // X = this column's distance from the eye's (gaze-shifted) centre.
      float X = ((float)col + 0.5f - half_w) - gx;
      float ax = fabsf(X) / A;
      if (ax >= 1.0f) continue;

      // Fade the outermost column or two so the left/right tips aren't stepped.
      float cov = A - fabsf(X);
      if (cov > 1.0f) cov = 1.0f;
      if (cov <= 0.0f) continue;

      float y_half = B * powf(1.0f - powf(ax, p->n), inv_n);
      float upper = -B + p->lid * 2.0f * B - eye->side * p->slant * X;
      float lower = B - p->cheek * 1.15f * B * (1.0f - ax * ax);

      float ylo = upper > -y_half ? upper : -y_half;
      float yhi = lower < y_half ? lower : y_half;
      if (yhi <= ylo) continue;

      col_fill(eye->buf, eye->stride, eye->h, col, half_h + gy + ylo, half_h + gy + yhi, cov);
    }
  }

  // Redraw only the box the eye actually occupies, unioned with last
  // frame's so the old pose is cleared. Invalidating the whole canvas
  // instead costs ~2x the pixels, and at this size LVGL's software
  // rotation plus the SPI push is the entire frame budget (M11).
  const int ox = eye->cx - eye->w / 2;
  const int oy = eye->cy - eye->h / 2;
  lv_area_t cur;
  if (drawn) {
    cur.x1 = ox + clampi((int)(half_w + gx - A) - 1, 0, eye->w - 1);
    cur.x2 = ox + clampi((int)(half_w + gx + A) + 1, 0, eye->w - 1);
    cur.y1 = oy + clampi((int)(half_h + gy - B) - 1, 0, eye->h - 1);
    cur.y2 = oy + clampi((int)(half_h + gy + B) + 1, 0, eye->h - 1);
  }

  lv_area_t dirty;
  if (drawn && eye->has_prev) {
    dirty.x1 = LV_MIN(cur.x1, eye->prev_dirty.x1);
    dirty.y1 = LV_MIN(cur.y1, eye->prev_dirty.y1);
    dirty.x2 = LV_MAX(cur.x2, eye->prev_dirty.x2);
    dirty.y2 = LV_MAX(cur.y2, eye->prev_dirty.y2);
  } else if (drawn) {
    dirty = cur;
  } else if (eye->has_prev) {
    dirty = eye->prev_dirty;
  } else {
    return;
  }
  lv_obj_invalidate_area(eye->canvas, &dirty);

  eye->has_prev = drawn;
  if (drawn) eye->prev_dirty = cur;
}

void eye_create(eye_t *eye, lv_obj_t *parent, int socket_cx, int socket_cy, float side, uint8_t *buf) {
  eye->buf = buf;
  eye->w = EYE_CANVAS_W;
  eye->h = EYE_CANVAS_H;
  eye->stride = EYE_CANVAS_W;
  eye->cx = socket_cx;
  eye->cy = socket_cy;
  eye->side = side;
  eye->params = eye_params_neutral();
  eye->has_prev = false;

  lv_obj_t *c = lv_canvas_create(parent);
  lv_obj_remove_style_all(c);
  lv_obj_clear_flag(c, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
  lv_canvas_set_buffer(c, buf, EYE_CANVAS_W, EYE_CANVAS_H, LV_COLOR_FORMAT_A8);
  lv_obj_set_pos(c, socket_cx - EYE_CANVAS_W / 2, socket_cy - EYE_CANVAS_H / 2);
  lv_obj_set_style_image_recolor(c, lv_color_hex(NOI_EYE_COLOR), 0);
  lv_obj_set_style_image_recolor_opa(c, LV_OPA_COVER, 0);
  eye->canvas = c;

  lv_draw_buf_t *db = lv_canvas_get_draw_buf(c);
  if (db && db->header.stride) eye->stride = (int)db->header.stride;

  eye_render(eye);
}

void eye_set_params(eye_t *eye, const eye_params_t *p) {
  eye->params = *p;
  eye_render(eye);
}

void eye_show(eye_t *eye, bool show) {
  if (show) lv_obj_clear_flag(eye->canvas, LV_OBJ_FLAG_HIDDEN);
  else lv_obj_add_flag(eye->canvas, LV_OBJ_FLAG_HIDDEN);
}
