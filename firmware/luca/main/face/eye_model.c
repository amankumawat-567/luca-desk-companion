#include "face/eye_model.h"

#include <string.h>
#include "face/eye_draw.h"

static int clampi(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

// Redraws only the box now drawn on, unioned with last frame's so the old
// pose is cleared. Invalidating the whole canvas instead costs ~2x the
// pixels, and at this size LVGL's software rotation plus the SPI push is
// most of the frame budget. (gx, gy) is the middle, from the socket.
static void mark_dirty(eye_t *eye, bool drawn, float gx, float gy, eye_extent_t half) {
  const float half_w = eye->w * 0.5f, half_h = eye->h * 0.5f;
  const int ox = eye->cx - eye->w / 2;
  const int oy = eye->cy - eye->h / 2;
  lv_area_t cur;
  if (drawn) {
    cur.x1 = ox + clampi((int)(half_w + gx - half.w) - 1, 0, eye->w - 1);
    cur.x2 = ox + clampi((int)(half_w + gx + half.w) + 1, 0, eye->w - 1);
    cur.y1 = oy + clampi((int)(half_h + gy - half.h) - 1, 0, eye->h - 1);
    cur.y2 = oy + clampi((int)(half_h + gy + half.h) + 1, 0, eye->h - 1);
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

static void eye_render(eye_t *eye) {
  const eye_params_t *p = &eye->params;
  const mask_t m = {.buf = eye->buf, .w = eye->w, .h = eye->h, .stride = eye->stride};
  const float half_w = eye->w * 0.5f, half_h = eye->h * 0.5f;
  const float gx = p->gx * eye->scale, gy = p->gy * eye->scale;
  const eye_extent_t half = eye_extent(p, eye->scale);
  const bool drawn = half.w >= 0.5f && half.h >= 0.25f;
  memset(eye->buf, 0, (size_t)eye->stride * eye->h);
  eye_draw(&m, p, eye->side, half_w, half_h, eye->scale);
  mark_dirty(eye, drawn, gx, gy, half);
}

static bool same_die(const die_t *a, const die_t *b) {
  return a->dx == b->dx && a->dy == b->dy && a->rot == b->rot && a->open == b->open && a->face == b->face && a->coin == b->coin;
}

void eye_set_die(eye_t *eye, const die_t *d) {
  if (eye->is_die && same_die(&eye->die, d)) return;  // at rest
  eye->is_die = true;
  eye->die = *d;
  const mask_t m = {.buf = eye->buf, .w = eye->w, .h = eye->h, .stride = eye->stride};
  memset(eye->buf, 0, (size_t)eye->stride * eye->h);
  dice_draw(&m, d, eye->w * 0.5f, eye->h * 0.5f);
  // How far a superellipse with n = 4 reaches once turned.
  float c43 = powf(fabsf(cosf(d->rot)), 4.0f / 3), s43 = powf(fabsf(sinf(d->rot)), 4.0f / 3);
  float reach = DIE_HALF * powf(c43 + s43, 0.75f) + 1.0f;
  mark_dirty(eye, true, d->dx, d->dy, (eye_extent_t){reach, reach});
}

void eye_create(eye_t *eye, lv_obj_t *parent, int socket_cx, int socket_cy, float side, uint8_t *buf,
                int w, int h) {
  eye->buf = buf;
  eye->w = w;
  eye->h = h;
  eye->stride = w;
  eye->cx = socket_cx;
  eye->cy = socket_cy;
  eye->scale = EYE_SCALE;
  eye->side = side;
  eye->params = eye_params_neutral();
  eye->has_prev = false;
  eye->is_die = false;

  lv_obj_t *c = lv_canvas_create(parent);
  lv_obj_remove_style_all(c);
  lv_obj_clear_flag(c, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
  lv_canvas_set_buffer(c, buf, w, h, LV_COLOR_FORMAT_A8);
  lv_obj_set_pos(c, socket_cx - w / 2, socket_cy - h / 2);
  lv_obj_set_style_image_recolor_opa(c, LV_OPA_COVER, 0);
  eye->canvas = c;

  lv_draw_buf_t *db = lv_canvas_get_draw_buf(c);
  if (db && db->header.stride) eye->stride = (int)db->header.stride;

  eye_render(eye);
}

void eye_set_params(eye_t *eye, const eye_params_t *p) {
  eye->params = *p;
  eye->is_die = false;
  eye_render(eye);
}

void eye_show(eye_t *eye, bool show) {
  if (show) lv_obj_clear_flag(eye->canvas, LV_OBJ_FLAG_HIDDEN);
  else lv_obj_add_flag(eye->canvas, LV_OBJ_FLAG_HIDDEN);
}

void eye_set_color(eye_t *eye, uint32_t rgb) { lv_obj_set_style_image_recolor(eye->canvas, lv_color_hex(rgb), 0); }

void eye_place(eye_t *eye, int socket_cx, int socket_cy, float scale) {
  eye->cx = socket_cx;
  eye->cy = socket_cy;
  eye->scale = scale;
  eye->has_prev = false;  // moving the canvas redraws both the old and new spots
  lv_obj_set_pos(eye->canvas, socket_cx - eye->w / 2, socket_cy - eye->h / 2);
  if (eye->is_die) {
    const die_t d = eye->die;
    eye->is_die = false;
    eye_set_die(eye, &d);
  } else {
    eye_render(eye);
  }
}
