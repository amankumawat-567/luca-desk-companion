#include "face/ears.h"

#include <math.h>
#include <string.h>

#define TINY_BYTES (30 * 30 * 2)

typedef struct {
  void *buf;
  uint8_t tiny[TINY_BYTES] __attribute__((aligned(4)));
  lv_image_dsc_t image;
  lv_area_t area;  // where it is on screen
  ear_pose_t shown;
} ear_t;

// One see-through object draws both ears. Two canvases that move and change
// size would make LVGL lay out the page and repaint two boxes every frame.
static lv_obj_t *s_obj;
static ear_t s_l, s_r;
static ear_shape_t s_shape;
static uint32_t s_back, s_outer, s_inner;
static bool s_visible, s_stale = true;

static void draw_ear(lv_layer_t *layer, const ear_t *e) {
  lv_draw_image_dsc_t d;
  lv_draw_image_dsc_init(&d);
  d.src = &e->image;
  lv_draw_image(layer, &d, &e->area);
}

static void on_draw(lv_event_t *event) {
  if (!s_visible) return;
  draw_ear(lv_event_get_layer(event), &s_l);
  draw_ear(lv_event_get_layer(event), &s_r);
}

void ears_create(lv_obj_t *screen, void *buf_l, void *buf_r) {
  s_l.buf = buf_l;
  s_r.buf = buf_r;
  s_obj = lv_obj_create(screen);
  lv_obj_remove_style_all(s_obj);
  lv_obj_clear_flag(s_obj, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_size(s_obj, lv_pct(100), lv_pct(100));
  lv_obj_move_background(s_obj);  // behind the eyes: an ear's box is not see-through
  lv_obj_add_event_cb(s_obj, on_draw, LV_EVENT_DRAW_MAIN, NULL);
}

void ears_set_theme(ear_shape_t shape, uint32_t back, uint32_t outer, uint32_t inner) {
  s_shape = shape;
  s_back = back;
  s_outer = outer;
  s_inner = inner;
  s_stale = true;
}

static void update(ear_t *e, ear_pose_t p, bool tiny) {
  // Whole pixels and degrees: slow drifting then costs nothing on most frames.
  p.x = roundf(p.x);
  p.y = roundf(p.y);
  p.rot = roundf(p.rot);
  p.sy = roundf(p.sy * 64) / 64;  // under a pixel at the tip
  if (!s_stale && memcmp(&e->shown, &p, sizeof(p)) == 0) return;
  const ear_box_t b = ear_box(s_shape, &p);
  if (b.w * b.h * 2 > (tiny ? TINY_BYTES : EAR_BYTES)) return;
  void *buf = tiny ? e->tiny : e->buf;

  // Drifting only moves the picture; it needn't be drawn again.
  const bool same_picture = !s_stale && e->shown.rot == p.rot && e->shown.sx == p.sx && e->shown.sy == p.sy;
  if (!same_picture) ear_draw(buf, s_shape, &p, &b, s_back, s_outer, s_inner);
  e->image = (lv_image_dsc_t){
      .header = {.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_RGB565, .w = b.w, .h = b.h, .stride = b.w * 2},
      .data = buf,
      .data_size = b.w * b.h * 2};
  const lv_area_t now = {b.x, b.y, b.x + b.w - 1, b.y + b.h - 1};
  lv_area_t dirty = now;
  if (!s_stale) {  // clears the old spot in the same go
    dirty.x1 = LV_MIN(now.x1, e->area.x1);
    dirty.y1 = LV_MIN(now.y1, e->area.y1);
    dirty.x2 = LV_MAX(now.x2, e->area.x2);
    dirty.y2 = LV_MAX(now.y2, e->area.y2);
  }
  e->area = now;
  e->shown = p;
  lv_obj_invalidate_area(s_obj, &dirty);
}

void ears_show(const ears_pose_t *pose, bool tiny) {
  static bool was_tiny;
  if (s_visible && (!pose || tiny != was_tiny || s_stale)) {
    lv_obj_invalidate_area(s_obj, &s_l.area);
    lv_obj_invalidate_area(s_obj, &s_r.area);
    s_stale = true;  // the big buffers may be used for something else meanwhile
  }
  s_visible = pose != NULL;
  was_tiny = tiny;
  if (!pose) return;
  update(&s_l, pose->l, tiny);
  update(&s_r, pose->r, tiny);
  s_stale = false;
}
