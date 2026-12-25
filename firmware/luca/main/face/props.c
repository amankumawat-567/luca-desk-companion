#include "face/props.h"

#include "face/prop_draw.h"
#ifdef ESP_PLATFORM
#include "esp_attr.h"
#else
#define EXT_RAM_BSS_ATTR
#endif

#define COLOR_WATER 0xA9DEFA
#define COLOR_BRIGHT 0xFFF1E4
#define TOP_EDGE 26.0f  // px: the screen shows noise nearer to its edge, so they fade before it

typedef struct {
  lv_obj_t *canvas;
  mask_t mask;
  prop_kind_t kind;
  float k;
  uint32_t color;
  lv_opa_t opa;
  int x, y;
} shown_t;

static EXT_RAM_BSS_ATTR uint8_t s_buf[FACE_PROPS][PROP_W * PROP_H] __attribute__((aligned(4)));
static shown_t s_shown[FACE_PROPS];
static uint32_t s_colors[] = {[PROP_EYE] = COLOR_BRIGHT, [PROP_WATER] = COLOR_WATER, [PROP_BRIGHT] = COLOR_BRIGHT, [PROP_DARK] = 0, [PROP_SOFT] = COLOR_BRIGHT, [PROP_GLINT] = COLOR_BRIGHT};

void props_create(lv_obj_t *screen) {
  lv_obj_clear_flag(screen, LV_OBJ_FLAG_SCROLLABLE);  // a tear may fall off its edge
  for (int i = 0; i < FACE_PROPS; i++) {
    lv_obj_t *c = lv_canvas_create(screen);
    lv_obj_remove_style_all(c);
    lv_obj_clear_flag(c, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_canvas_set_buffer(c, s_buf[i], PROP_W, PROP_H, LV_COLOR_FORMAT_A8);
    lv_obj_set_style_image_recolor_opa(c, LV_OPA_COVER, 0);
    lv_obj_add_flag(c, LV_OBJ_FLAG_HIDDEN);
    const lv_draw_buf_t *db = lv_canvas_get_draw_buf(c);
    s_shown[i] = (shown_t){.canvas = c, .color = UINT32_MAX,
                           .mask = {s_buf[i], PROP_W, PROP_H, db && db->header.stride ? (int)db->header.stride : PROP_W}};
  }
}

void props_set_theme(uint32_t eye, uint32_t soft, uint32_t dark) {
  s_colors[PROP_EYE] = eye;
  s_colors[PROP_SOFT] = soft;
  s_colors[PROP_DARK] = dark;
  // On an eye: a bright one needs something darker.
  s_colors[PROP_GLINT] = (eye >> 16) + (eye >> 8 & 0xFF) + (eye & 0xFF) > 650 ? soft : COLOR_BRIGHT;
}

static void show(shown_t *s, const prop_t *p, int cx, int cy) {
  const float y = cy + p->y * EYE_SCALE;
  const float near_top = (y - TOP_EDGE + 12) / 24;
  const float show = p->show * (near_top < 0 ? 0 : (near_top > 1 ? 1 : near_top));
  const lv_opa_t opa = p->kind ? (lv_opa_t)(show * 255) : 0;
  if (opa < 4 || p->k < 0.05f) {
    if (s->opa) lv_obj_add_flag(s->canvas, LV_OBJ_FLAG_HIDDEN);
    s->opa = 0;
    return;
  }
  if (!s->opa) lv_obj_clear_flag(s->canvas, LV_OBJ_FLAG_HIDDEN);
  const float off = p->k - s->k;
  if (p->kind != s->kind || off > 0.02f || off < -0.02f) {
    prop_draw(&s->mask, p->kind, p->k);
    s->kind = p->kind;
    s->k = p->k;
    lv_obj_invalidate(s->canvas);
  }
  if (s_colors[p->color] != s->color) {
    s->color = s_colors[p->color];
    lv_obj_set_style_image_recolor(s->canvas, lv_color_hex(s->color), 0);
  }
  if (opa != s->opa) lv_obj_set_style_image_opa(s->canvas, opa, 0);
  s->opa = opa;
  const int left = cx + (int)(p->x * EYE_SCALE) - PROP_W / 2, top = (int)y - PROP_H / 2;
  if (left != s->x || top != s->y) lv_obj_set_pos(s->canvas, left, top);
  s->x = left;
  s->y = top;
}

void props_update(const face_params_t *f, int cx, int cy) {
  static const prop_t NONE = {0};
  for (int i = 0; i < FACE_PROPS; i++) show(&s_shown[i], f ? &f->prop[i] : &NONE, cx, cy);
}
