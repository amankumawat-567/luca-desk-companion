#include "face/zzz.h"

#include "face/eye_model.h"
#include "face/zzz_draw.h"

static uint8_t s_buf[ZZZ_W * ZZZ_H] __attribute__((aligned(4)));
static mask_t s_mask = {.buf = s_buf, .w = ZZZ_W, .h = ZZZ_H, .stride = ZZZ_W};
static lv_obj_t *s_canvas;

void zzz_create(lv_obj_t *screen, int face_cx, int face_cy) {
  s_canvas = lv_canvas_create(screen);
  lv_obj_remove_style_all(s_canvas);
  lv_obj_clear_flag(s_canvas, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
  lv_canvas_set_buffer(s_canvas, s_buf, ZZZ_W, ZZZ_H, LV_COLOR_FORMAT_A8);
  lv_draw_buf_t *db = lv_canvas_get_draw_buf(s_canvas);
  if (db && db->header.stride) s_mask.stride = (int)db->header.stride;
  lv_obj_set_pos(s_canvas, face_cx + ZZZ_X, face_cy + ZZZ_Y);
  lv_obj_set_style_image_recolor_opa(s_canvas, LV_OPA_COVER, 0);
  lv_obj_add_flag(s_canvas, LV_OBJ_FLAG_HIDDEN);
}

void zzz_update(uint32_t t_ms, float amount) {
  bool hidden = lv_obj_has_flag(s_canvas, LV_OBJ_FLAG_HIDDEN);
  if (amount <= 0.0f) {
    if (!hidden) lv_obj_add_flag(s_canvas, LV_OBJ_FLAG_HIDDEN);
    return;
  }
  zzz_draw(&s_mask, t_ms, EYE_SCALE, amount);
  if (hidden) lv_obj_clear_flag(s_canvas, LV_OBJ_FLAG_HIDDEN);
  lv_obj_invalidate(s_canvas);
}

void zzz_set_color(uint32_t rgb) { lv_obj_set_style_image_recolor(s_canvas, lv_color_hex(rgb), 0); }
