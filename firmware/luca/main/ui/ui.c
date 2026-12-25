#include "ui/ui.h"

#include <string.h>
#include "face/eye_draw.h"
#include "face/mood_player.h"
#include "ui/theme.h"
#include "ui/ui_parts.h"
#include "voice/wake_word.h"

// Drawn once, so slow memory will do.
#ifdef ESP_PLATFORM
#include "esp_attr.h"
#define OUTSIDE_RAM EXT_RAM_BSS_ATTR
#else
#define OUTSIDE_RAM
#endif

// Brightness
#define SLIDER_X 38
#define SLIDER_Y 100
#define SLIDER_W 220
#define SLIDER_H 56

// Mood: Auto and five faces, three to a row.
#define TILE_X 24
#define TILE_Y 28
#define TILE_W 72
#define TILE_H 88
#define TILE_STEP_X 80
#define TILE_STEP_Y 96
#define TILE_COUNT 6
#define MINI_W 64
#define MINI_H 56
#define MINI_SCALE 0.62f

// Volume: a row of steps in the bottom strip.
#define STEP_W 14
#define STEP_GAP 5
#define STEP_H 12

// Tile order; the values are settings_t moods.
static const uint8_t TILE_MOOD[TILE_COUNT] = {0,
                                              1 + MOOD_IDLE,
                                              1 + MOOD_HAPPY,
                                              1 + MOOD_SAD,
                                              1 + MOOD_DROWSY,
                                              1 + MOOD_ASLEEP};

static lv_obj_t *s_page[SET_COUNT];
static lv_obj_t *s_dots, *s_dot[SET_COUNT];
static lv_obj_t *s_slider, *s_percent, *s_power_icon, *s_power;
static lv_obj_t *s_tile[TILE_COUNT], *s_mini[TILE_COUNT], *s_auto;
OUTSIDE_RAM static uint8_t s_mini_buf[TILE_COUNT][MINI_W * MINI_H] __attribute__((aligned(4)));
static lv_obj_t *s_theme_name, *s_theme_dot[THEME_COUNT];
static lv_obj_t *s_volume, *s_steps[VOLUME_MAX];
static lv_obj_t *s_message, *s_bar;
static lv_obj_t *s_timer, *s_timer_text, *s_timer_digits, *s_timer_tag, *s_timer_adjust, *s_timer_paused;
static uint32_t s_eye_color;
static lv_obj_t *s_coin_text, *s_dice_hint, *s_dice_total;
static lv_obj_t *s_clock, *s_clock_time, *s_clock_date;
static lv_obj_t *s_set_hhmm, *s_set_day, *s_set_month, *s_set_year;

typedef struct {
  lv_obj_t *track, *knob;
} switch_t;
static switch_t s_quiet;
static lv_obj_t *s_voice_tile[3], *s_voice_name[3];
static lv_obj_t *s_voice_state, *s_quiet_state;
static lv_obj_t *s_corner, *s_corner_dot[2];

static lv_obj_t *s_wifi_line[4], *s_wifi_setup, *s_wifi_qr, *s_wifi_password;

static const char *const DAYS[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
static const char *const MONTHS[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                     "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};

static void create_brightness(lv_obj_t *page) {
  text(page, SLIDER_X, 80, LV_TEXT_ALIGN_LEFT, "Brightness");
  s_percent = text(page, SLIDER_X + SLIDER_W, 80, LV_TEXT_ALIGN_RIGHT, "");
  lv_obj_set_x(s_percent, SLIDER_X + SLIDER_W - 72);  // tight, since a drag redraws it every frame
  lv_obj_set_width(s_percent, 72);
  s_slider = lv_bar_create(page);
  lv_obj_remove_style_all(s_slider);
  lv_obj_set_pos(s_slider, SLIDER_X, SLIDER_Y);
  lv_obj_set_size(s_slider, SLIDER_W, SLIDER_H);
  lv_bar_set_range(s_slider, 0, BRIGHTNESS_MAX);
  lv_obj_set_style_radius(s_slider, 16, LV_PART_MAIN);
  lv_obj_set_style_bg_color(s_slider, lv_color_hex(COLOR_TRACK), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(s_slider, LV_OPA_COVER, LV_PART_MAIN);
  lv_obj_set_style_radius(s_slider, 16, LV_PART_INDICATOR);
  lv_obj_set_style_bg_opa(s_slider, LV_OPA_COVER, LV_PART_INDICATOR);
  s_power_icon = text(page, SLIDER_X, 198, LV_TEXT_ALIGN_LEFT, "");
  s_power = text(page, 74, 198, LV_TEXT_ALIGN_LEFT, "");
}

static void create_moods(lv_obj_t *page) {
  for (int i = 0; i < TILE_COUNT; i++) {
    int x = TILE_X + TILE_STEP_X * (i % 3), y = TILE_Y + TILE_STEP_Y * (i / 3);
    s_tile[i] = box(page, x, y, TILE_W, TILE_H, 16);
    if (TILE_MOOD[i] == 0) continue;
    lv_obj_t *c = s_mini[i] = lv_canvas_create(page);
    lv_obj_remove_style_all(c);
    lv_obj_clear_flag(c, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_canvas_set_buffer(c, s_mini_buf[i], MINI_W, MINI_H, LV_COLOR_FORMAT_A8);
    lv_obj_set_pos(c, x + (TILE_W - MINI_W) / 2, y + (TILE_H - MINI_H) / 2);
    lv_obj_set_style_image_recolor_opa(c, LV_OPA_COVER, 0);
  }
  s_auto = text(page, TILE_X + TILE_W / 2, TILE_Y + 53, LV_TEXT_ALIGN_CENTER, "Auto");
}

static void create_themes(lv_obj_t *page) {
  s_theme_name = text(page, 148, 192, LV_TEXT_ALIGN_CENTER, "");
  for (int i = 0; i < THEME_COUNT; i++) s_theme_dot[i] = box(page, 129 + 16 * i, 208, 7, 7, 4);
}

static lv_obj_t *mark(lv_obj_t *parent, int x, int y, int w, int h) {
  lv_obj_t *o = box(parent, x, y, w, h, 3);
  paint(o, COLOR_TEXT);
  return o;
}

static void create_timer(lv_obj_t *screen) {
  s_timer = plain(screen, 0, 0, 296, 240);
  s_timer_text = text(s_timer, 148, 197, LV_TEXT_ALIGN_CENTER, "");
  s_timer_digits = text_in(&lv_font_montserrat_48, s_timer, 148, 206, LV_TEXT_ALIGN_CENTER, "");
  lv_obj_set_width(s_timer_digits, 230);  // tight, since it changes every second
  s_timer_tag = text(s_timer, 58, 206, LV_TEXT_ALIGN_LEFT, "Break");

  s_timer_adjust = plain(s_timer, 0, 0, 296, 240);
  mark(s_timer_adjust, 30, 187, 20, 5);   // minus
  mark(s_timer_adjust, 246, 187, 20, 5);  // plus
  mark(s_timer_adjust, 254, 179, 5, 20);

  s_timer_paused = plain(s_timer, 0, 0, 296, 240);
  mark(s_timer_paused, 33, 180, 18, 18);  // reset
  text(s_timer_paused, 256, 198, LV_TEXT_ALIGN_CENTER, LV_SYMBOL_PLAY);
  show(s_timer, false);

  s_message = text(screen, 148, 200, LV_TEXT_ALIGN_CENTER, "");
  show(s_message, false);

  s_bar = lv_bar_create(screen);
  lv_obj_remove_style_all(s_bar);
  lv_obj_set_pos(s_bar, 60, 206);
  lv_obj_set_size(s_bar, 176, 8);
  lv_bar_set_range(s_bar, 0, 168);
  lv_obj_set_style_radius(s_bar, 4, LV_PART_MAIN);
  lv_obj_set_style_bg_color(s_bar, lv_color_hex(COLOR_TRACK), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(s_bar, LV_OPA_COVER, LV_PART_MAIN);
  lv_obj_set_style_radius(s_bar, 4, LV_PART_INDICATOR);
  lv_obj_set_style_bg_opa(s_bar, LV_OPA_COVER, LV_PART_INDICATOR);
  show(s_bar, false);
}

static void create_clock(lv_obj_t *screen) {
  s_clock = plain(screen, 0, 0, 296, 240);
  s_clock_time = text_in(&luca_digits_82, s_clock, 148, 160, LV_TEXT_ALIGN_CENTER, "");
  s_clock_date = text(s_clock, 148, 202, LV_TEXT_ALIGN_CENTER, "");
  show(s_clock, false);
}

void ui_clock_show(const struct tm *t, bool is_set, bool alarms) {
  static int was = -1;
  int now = !t ? -1 : (!is_set ? -2 - alarms : t->tm_yday * 1440 + t->tm_hour * 60 + t->tm_min);
  if (now == was) return;
  was = now;
  show(s_clock, t != NULL);
  if (!t) return;
  if (is_set) {
    lv_label_set_text_fmt(s_clock_time, "%02d:%02d", t->tm_hour, t->tm_min);
    lv_label_set_text_fmt(s_clock_date, "%s %d %s", DAYS[t->tm_wday], t->tm_mday, MONTHS[t->tm_mon]);
  } else {
    lv_label_set_text(s_clock_time, "--:--");
    lv_label_set_text(s_clock_date, alarms ? "Alarms off. Set time" : "Tap to set the time");
  }
}

#define DAY_X 46
#define MONTH_X 117
#define YEAR_X 211

static void create_set_time(lv_obj_t *time_page, lv_obj_t *date_page) {
  s_set_hhmm = text_in(&luca_digits_72, time_page, 140, 146, LV_TEXT_ALIGN_CENTER, "");
  chevrons(time_page, 84, 45, 175);
  chevrons(time_page, 196, 45, 175);
  const lv_font_t *font = &lv_font_montserrat_36;
  s_set_day = text_in(font, date_page, DAY_X, 133, LV_TEXT_ALIGN_CENTER, "");
  s_set_month = text_in(font, date_page, MONTH_X, 133, LV_TEXT_ALIGN_CENTER, "");
  s_set_year = text_in(font, date_page, YEAR_X, 133, LV_TEXT_ALIGN_CENTER, "");
  chevrons(date_page, DAY_X, 45, 175);
  chevrons(date_page, MONTH_X, 45, 175);
  chevrons(date_page, YEAR_X, 45, 175);
}

void ui_time_set(const struct tm *t) {
  static struct tm was = {.tm_year = -1};
  if (t->tm_min != was.tm_min || t->tm_hour != was.tm_hour) {
    lv_label_set_text_fmt(s_set_hhmm, "%02d:%02d", t->tm_hour, t->tm_min);
  }
  if (t->tm_mday != was.tm_mday || t->tm_mon != was.tm_mon || t->tm_year != was.tm_year) {
    lv_label_set_text_fmt(s_set_day, "%d", t->tm_mday);
    lv_label_set_text(s_set_month, MONTHS[t->tm_mon]);
    lv_label_set_text_fmt(s_set_year, "%d", t->tm_year + 1900);
  }
  was = *t;
}

static void create_wifi(lv_obj_t *page) {
  for (int i = 0; i < 4; i++) {
    lv_obj_t *l = s_wifi_line[i] = text(page, 140, 70 + 36 * i, LV_TEXT_ALIGN_CENTER, "");
    lv_obj_set_x(l, 24);
    lv_obj_set_width(l, 232);
    lv_obj_set_height(l, lv_font_montserrat_24.line_height);
    lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
  }
  lv_obj_set_style_text_color(s_wifi_line[1], lv_color_hex(COLOR_TEXT_QUIET), 0);
  lv_obj_set_style_text_color(s_wifi_line[3], lv_color_hex(COLOR_TEXT_QUIET), 0);

  s_wifi_setup = plain(page, 0, 0, 296, 240);
  lv_obj_t *card = box(s_wifi_setup, 24, 54, 132, 132, 10);
  paint(card, COLOR_TEXT);
  s_wifi_qr = lv_qrcode_create(card);
  lv_qrcode_set_size(s_wifi_qr, 116);
  lv_qrcode_set_dark_color(s_wifi_qr, lv_color_hex(COLOR_BG));
  lv_qrcode_set_light_color(s_wifi_qr, lv_color_hex(COLOR_TEXT));
  lv_obj_center(s_wifi_qr);

  lv_obj_t *how = text_in(&lv_font_montserrat_14, s_wifi_setup, 168, 68, LV_TEXT_ALIGN_LEFT,
                          "Scan this, or\njoin\nLuca setup:");
  lv_obj_set_width(how, 96);
  s_wifi_password = text(s_wifi_setup, 168, 142, LV_TEXT_ALIGN_LEFT, "");
  lv_obj_set_width(s_wifi_password, 96);
  lv_obj_t *then = text_in(&lv_font_montserrat_14, s_wifi_setup, 24, 210, LV_TEXT_ALIGN_LEFT,
                           "No page? Open 192.168.4.1");
  lv_obj_set_style_text_color(then, lv_color_hex(COLOR_TEXT_QUIET), 0);
}

void ui_wifi_set(const wifi_time_status_t *w) {
  static wifi_time_status_t was = {.state = -1};
  if (memcmp(w, &was, sizeof(was)) == 0) return;
  was = *w;

  const bool setup = w->state == WIFI_TIME_SETUP;
  show(s_wifi_setup, setup);
  for (int i = 0; i < 4; i++) show(s_wifi_line[i], !setup);
  if (setup) {
    char code[64];
    int n = lv_snprintf(code, sizeof(code), "WIFI:T:WPA;S:" WIFI_SETUP_SSID ";P:%s;;", w->setup_password);
    lv_qrcode_update(s_wifi_qr, code, (uint32_t)n);
    lv_label_set_text_fmt(s_wifi_password, "%.4s\n%.4s", w->setup_password, w->setup_password + 4);
    return;
  }

  const char *first = "Time by Wi-Fi", *last = "Tap to set up";
  if (w->state == WIFI_TIME_JOINING) {
    first = "Checking...";
    last = "";
  } else if (w->state == WIFI_TIME_FAILED) {
    first = w->problem;
    last = "Tap to set up";
  }
  lv_label_set_text(s_wifi_line[0], first);
  lv_label_set_text(s_wifi_line[1], w->ssid);
  bool plain = true;  // the font has no other letters
  for (const char *c = w->town; *c; c++) plain = plain && (unsigned char)*c < 0x80;
  lv_label_set_text(s_wifi_line[3], plain ? w->town : "Your town is set");
  if (w->state == WIFI_TIME_OK) {
    struct tm t;
    localtime_r(&w->checked_at, &t);
    lv_label_set_text_fmt(s_wifi_line[2], "Set at %02d:%02d", t.tm_hour, t.tm_min);
  } else {
    lv_label_set_text(s_wifi_line[2], last);
  }
}

#define SWITCH_W 72
#define SWITCH_H 40
#define KNOB 30

static switch_t create_switch(lv_obj_t *page) {
  switch_t s = {.track = box(page, SLIDER_X + SLIDER_W - SWITCH_W, 52, SWITCH_W, SWITCH_H, SWITCH_H / 2)};
  s.knob = box(s.track, 0, (SWITCH_H - KNOB) / 2, KNOB, KNOB, KNOB / 2);
  return s;
}

static void flip(const switch_t *s, bool on) {
  paint(s->track, on ? s_eye_color : COLOR_TRACK);
  paint(s->knob, on ? COLOR_BG : COLOR_TEXT_QUIET);
  lv_obj_set_x(s->knob, on ? SWITCH_W - KNOB - 5 : 5);
}

static void create_quiet(lv_obj_t *page) {
  text(page, SLIDER_X, 80, LV_TEXT_ALIGN_LEFT, "Quiet");
  s_quiet = create_switch(page);
  s_quiet_state = text(page, SLIDER_X, 128, LV_TEXT_ALIGN_LEFT, "");
  lv_obj_t *l = text(page, SLIDER_X, 176, LV_TEXT_ALIGN_LEFT, "Alarms still ring");
  lv_obj_set_style_text_color(l, lv_color_hex(COLOR_TEXT_QUIET), 0);
}

void ui_quiet_set(bool on) {
  static int was = -1;
  static uint32_t was_color;
  if (on == was && s_eye_color == was_color) return;
  was = on;
  was_color = s_eye_color;
  flip(&s_quiet, on);
  lv_label_set_text(s_quiet_state, on ? "No chirps" : "Off");
}

#define VOICE_Y 70
#define VOICE_H 84

static void create_voice(lv_obj_t *page) {
  static const char *const NAMES[] = {"Off", "Name", "Talk"};
  text(page, TILE_X + 8, 52, LV_TEXT_ALIGN_LEFT, "Listening");
  for (int i = 0; i < 3; i++) {
    s_voice_tile[i] = box(page, TILE_X + TILE_STEP_X * i, VOICE_Y, TILE_W, VOICE_H, 16);
    s_voice_name[i] = text(page, TILE_X + TILE_STEP_X * i + TILE_W / 2, VOICE_Y + 50, LV_TEXT_ALIGN_CENTER, NAMES[i]);
    lv_obj_set_style_text_letter_space(s_voice_name[i], -2, 0);  // "Name" only just fits
  }
  s_voice_state = text(page, TILE_X + 8, 186, LV_TEXT_ALIGN_LEFT, "");
  lv_obj_set_style_text_font(s_voice_state, &lv_font_montserrat_14, 0);
  lv_obj_set_style_text_line_space(s_voice_state, 4, 0);
  lv_obj_set_y(s_voice_state, 172);
  lv_obj_set_style_text_color(s_voice_state, lv_color_hex(COLOR_TEXT_QUIET), 0);
}

void ui_voice_set(int listen, voice_ui_t state) {
  static const char *const SAYS[] = {[VOICE_UI_OFF] = "The microphones are off",
                                     [VOICE_UI_NAME] = "Looks up when it hears\n\"" WAKE_WORD_PHRASE "\"",
                                     [VOICE_UI_TALK] = "Uses Wi-Fi after it\nhears its name",
                                     [VOICE_UI_NO_HELPER] = "Needs a helper: add it\nwhen you set up Wi-Fi",
                                     [VOICE_UI_WRONG_TOKEN] = "The helper says the\ntoken is wrong",
                                     [VOICE_UI_STARTING] = "Starting...",
                                     [VOICE_UI_HEARD] = "Heard you!",
                                     [VOICE_UI_FAILED] = "Can't listen"};
  static int was = -1;
  static uint32_t was_color;
  const int now = state * 3 + listen;
  if (now == was && s_eye_color == was_color) return;
  was = now;
  was_color = s_eye_color;
  for (int i = 0; i < 3; i++) {
    paint(s_voice_tile[i], i == listen ? s_eye_color : COLOR_TRACK);
    lv_obj_set_style_text_color(s_voice_name[i], lv_color_hex(i == listen ? COLOR_BG : COLOR_TEXT), 0);
  }
  lv_label_set_text(s_voice_state, SAYS[state]);
}

int ui_voice_at(int x, int y) {
  if (x < TILE_X || y < VOICE_Y - 10 || y > VOICE_Y + VOICE_H + 10) return -1;
  const int i = (x - TILE_X) / TILE_STEP_X;
  return i < 3 ? i : -1;
}

clock_field_t ui_time_field_at(set_page_t page, int x) {
  if (page == SET_TIME) return x < 140 ? CLOCK_HOUR : CLOCK_MINUTE;
  return x < (DAY_X + MONTH_X) / 2 ? CLOCK_DAY : (x < (MONTH_X + YEAR_X) / 2 ? CLOCK_MONTH : CLOCK_YEAR);
}

void ui_timer_show(timer_ui_t mode, bool is_break, int value) {
  static timer_ui_t was_mode;
  static bool was_break;
  static int was_value = -1;
  if (mode == was_mode && is_break == was_break && value == was_value) return;  // called every frame
  was_mode = mode;
  was_break = is_break;
  was_value = value;

  show(s_timer, mode != TIMER_UI_NONE);
  if (mode == TIMER_UI_NONE) return;
  const bool running = mode == TIMER_UI_RUNNING;
  show(s_timer_text, !running);
  show(s_timer_digits, running);
  show(s_timer_tag, running && is_break);
  show(s_timer_adjust, mode == TIMER_UI_READY);
  show(s_timer_paused, mode == TIMER_UI_PAUSED);
  if (running) {
    if (value < 100 * 60) lv_label_set_text_fmt(s_timer_digits, "%d:%02d", value / 60, value % 60);
    else lv_label_set_text_fmt(s_timer_digits, "%d:%02d:%02d", value / 3600, value / 60 % 60, value % 60);
    lv_obj_set_x(s_timer_digits, (is_break ? 192 : 148) - 115);
  } else if (mode == TIMER_UI_PAUSED) {
    lv_label_set_text(s_timer_text, "Paused");
  } else {
    lv_label_set_text_fmt(s_timer_text, "%d min %s", value, is_break ? "break" : "focus");
  }
}

static void create_dice(lv_obj_t *screen) {
  s_dice_hint = text(screen, 148, 202, LV_TEXT_ALIGN_CENTER, "Shake to roll");
  s_dice_total = text_in(&lv_font_montserrat_48, screen, 148, 206, LV_TEXT_ALIGN_CENTER, "");
  s_coin_text = text(screen, 148, 202, LV_TEXT_ALIGN_CENTER, "");
  show(s_coin_text, false);
  show(s_dice_hint, false);
  show(s_dice_total, false);
}

void ui_dice_show(dice_ui_t mode, int total) {
  static dice_ui_t was_mode;
  static int was_total;
  if (mode == was_mode && total == was_total) return;
  was_mode = mode;
  was_total = total;
  show(s_dice_hint, mode == DICE_UI_WAITING);
  show(s_dice_total, mode == DICE_UI_LANDED);
  if (mode == DICE_UI_LANDED) lv_label_set_text_fmt(s_dice_total, "%d", total);
}

void ui_coin_show(dice_ui_t mode, bool heads) {
  static int was = 0;
  const int now = mode * 2 + heads;
  if (now == was) return;
  was = now;
  show(s_coin_text, mode == DICE_UI_WAITING || mode == DICE_UI_LANDED);
  lv_label_set_text(s_coin_text, mode == DICE_UI_WAITING ? "Tap to flip" : (heads ? "Heads" : "Tails"));
}

#define CORNER_X 236
#define CORNER_Y 178
#define CORNER_W 32

void ui_dice_corner(int shows) {
  static int was = -1;
  if (shows == was) return;
  was = shows;
  if (!s_corner) {
    s_corner = box(lv_screen_active(), CORNER_X, CORNER_Y, CORNER_W, CORNER_W, CORNER_W / 2);
    paint(s_corner, COLOR_DOT);
    for (int i = 0; i < 2; i++) {
      s_corner_dot[i] = box(s_corner, 8 + 10 * i, 0, 6, 6, 3);
      paint(s_corner_dot[i], COLOR_BG);
    }
  }
  show(s_corner, shows != 0);
  lv_obj_set_style_radius(s_corner, shows == 1 ? CORNER_W / 2 : 8, 0);
  for (int i = 0; i < 2; i++) lv_obj_set_y(s_corner_dot[i], shows == 1 ? 11 : 8 + 10 * i);
}

bool ui_on_dice_corner(int x, int y) { return x >= CORNER_X - 20 && y >= CORNER_Y - 14; }

void ui_message_show(const char *msg) {
  if (msg) lv_label_set_text(s_message, msg);
  show(s_message, msg != NULL);
}

void ui_face_bar(float left) {
  show(s_bar, left >= 0.0f);
  if (left >= 0.0f) lv_bar_set_value(s_bar, (int)(left * 168.0f), LV_ANIM_OFF);
}

void ui_create(lv_obj_t *screen) {
  create_timer(screen);
  create_clock(screen);
  create_dice(screen);
  ui_time_create(screen);
  ui_talk_create(screen);
  ui_music_create(screen);
  for (int i = 0; i < SET_COUNT; i++) {
    s_page[i] = plain(screen, 0, 0, 296, 240);
    show(s_page[i], false);
  }
  create_brightness(s_page[SET_BRIGHTNESS]);
  create_moods(s_page[SET_MOOD]);
  create_themes(s_page[SET_THEME]);
  create_set_time(s_page[SET_TIME], s_page[SET_DATE]);
  create_wifi(s_page[SET_WIFI]);
  create_voice(s_page[SET_VOICE]);
  create_quiet(s_page[SET_QUIET]);

  s_dots = plain(screen, 266, 120 - 8 * SET_COUNT, 8, 16 * SET_COUNT);
  for (int i = 0; i < SET_COUNT; i++) s_dot[i] = box(s_dots, 0, 4 + 16 * i, 7, 7, 4);
  show(s_dots, false);

  // The strip hides whatever is under it while the level shows.
  s_volume = box(screen, 0, 172, 296, 68, 0);
  paint(s_volume, COLOR_BG);
  int w = VOLUME_MAX * STEP_W + (VOLUME_MAX - 1) * STEP_GAP;
  for (int i = 0; i < VOLUME_MAX; i++) {
    s_steps[i] = box(s_volume, (296 - w) / 2 + i * (STEP_W + STEP_GAP), 28, STEP_W, STEP_H, 4);
  }
  show(s_volume, false);
}

void ui_brightness_set(int brightness) {
  lv_bar_set_value(s_slider, brightness, LV_ANIM_OFF);
  lv_label_set_text_fmt(s_percent, "%d%%", brightness);
}

void ui_set_theme(int theme) {
  s_eye_color = THEMES[theme].eye;
  lv_obj_set_style_bg_color(s_bar, lv_color_hex(s_eye_color), LV_PART_INDICATOR);
}

static void fill_brightness(const settings_t *s, bool plugged_in) {
  lv_obj_set_style_bg_color(s_slider, lv_color_hex(THEMES[s->theme].eye), LV_PART_INDICATOR);
  ui_brightness_set(s->brightness);
  // A plain charger can't be told from the battery.
  lv_label_set_text(s_power_icon, plugged_in ? LV_SYMBOL_CHARGE : LV_SYMBOL_BATTERY_FULL);
  lv_label_set_text(s_power, plugged_in ? "Plugged in" : "On battery");
  lv_obj_set_style_text_color(s_power_icon, lv_color_hex(THEMES[s->theme].eye), 0);
}

static void fill_moods(const settings_t *s) {
  for (int i = 0; i < TILE_COUNT; i++) {
    bool on = TILE_MOOD[i] == s->mood;
    paint(s_tile[i], on ? THEMES[s->theme].eye : COLOR_TRACK);
    if (TILE_MOOD[i] == 0) {
      lv_obj_set_style_text_color(s_auto, lv_color_hex(on ? COLOR_BG : COLOR_TEXT), 0);
      continue;
    }
    mood_t mood = (mood_t)(TILE_MOOD[i] - 1);
    face_params_t f = mood_still(mood);
    float lift = mood == MOOD_ASLEEP ? 6 : (mood == MOOD_SAD ? 3 : 0);  // centres the ones that sit low
    mask_t m = {.buf = s_mini_buf[i], .w = MINI_W, .h = MINI_H, .stride = MINI_W};
    memset(m.buf, 0, MINI_W * MINI_H);
    eye_draw(&m, &f.l, +1, MINI_W / 2 - 25 * MINI_SCALE, MINI_H / 2 - lift, MINI_SCALE);
    eye_draw(&m, &f.r, -1, MINI_W / 2 + 25 * MINI_SCALE, MINI_H / 2 - lift, MINI_SCALE);
    lv_obj_set_style_image_recolor(s_mini[i], lv_color_hex(on ? COLOR_BG : THEMES[s->theme].eye), 0);
    lv_obj_invalidate(s_mini[i]);
  }
}

static void fill_themes(const settings_t *s) {
  lv_label_set_text(s_theme_name, THEMES[s->theme].name);
  for (int i = 0; i < THEME_COUNT; i++) paint(s_theme_dot[i], i == s->theme ? THEMES[i].eye : COLOR_DOT);
}

void ui_settings_show(set_page_t page, const settings_t *s, bool plugged_in) {
  if (page == SET_BRIGHTNESS) fill_brightness(s, plugged_in);
  if (page == SET_MOOD) fill_moods(s);
  if (page == SET_THEME) fill_themes(s);
  for (int i = 0; i < SET_COUNT; i++) {
    show(s_page[i], i == (int)page);
    paint(s_dot[i], i == (int)page ? THEMES[s->theme].eye : COLOR_DOT);
  }
  show(s_dots, page != SET_NONE);
}

bool ui_on_slider(int y) { return y > SLIDER_Y - 12 && y < SLIDER_Y + SLIDER_H + 12; }

int ui_brightness_at(int x) {
  int v = ((x - SLIDER_X) * BRIGHTNESS_MAX + SLIDER_W / 2) / SLIDER_W;
  return v < 0 ? 0 : (v > BRIGHTNESS_MAX ? BRIGHTNESS_MAX : v);
}

int ui_mood_at(int x, int y) {
  if (x < TILE_X || y < TILE_Y) return -1;
  int c = (x - TILE_X) / TILE_STEP_X, r = (y - TILE_Y) / TILE_STEP_Y;
  return c < 3 && r < 2 ? TILE_MOOD[r * 3 + c] : -1;
}

void ui_volume_show(int volume) {
  for (int i = 0; i < VOLUME_MAX; i++) paint(s_steps[i], i < volume ? s_eye_color : COLOR_TRACK);
  show(s_volume, true);
}

void ui_volume_hide(void) { show(s_volume, false); }
