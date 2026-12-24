#include <string.h>
#include "ui/theme.h"
#include "ui/ui.h"
#include "ui/ui_parts.h"

#define FONT_SMALL (&lv_font_montserrat_14)

// The list: three rows. The last one after the alarms adds another.
#define ROW_X 28
#define ROW_Y 26
#define ROW_W 240
#define ROW_H 58
#define ROW_STEP 65
#define SWITCH_X 206  // touches right of here flip the switch
#define SWITCH_W 48
#define SWITCH_H 28
#define KNOB 20

static lv_obj_t *s_list;
static struct { lv_obj_t *row, *time, *about, *sw, *knob, *add; } s_row[UI_ALARM_ROWS];

// One alarm.
#define DIGITS_BASELINE 136
#define HOUR_X 90
#define MINUTE_X 206
#define DAY_X 28
#define DAY_Y 182
#define DAY_W 30
#define DAY_STEP 35
static lv_obj_t *s_edit, *s_edit_time, *s_edit_label, *s_day[7], *s_day_letter[7];

static lv_obj_t *s_note, *s_note_text, *s_note_hint;
static lv_obj_t *s_watch, *s_watch_main, *s_watch_tenths, *s_watch_hint;

static const char *const LETTERS[] = {"S", "M", "T", "W", "T", "F", "S"};

static lv_obj_t *quiet(lv_obj_t *label) {
  lv_obj_set_style_text_color(label, lv_color_hex(COLOR_TEXT_QUIET), 0);
  return label;
}

static void create_list(lv_obj_t *screen) {
  s_list = plain(screen, 0, 0, 296, 240);
  for (int i = 0; i < UI_ALARM_ROWS; i++) {
    lv_obj_t *r = s_row[i].row = box(s_list, ROW_X, ROW_Y + i * ROW_STEP, ROW_W, ROW_H, 14);
    paint(r, COLOR_TRACK);
    s_row[i].time = text(r, 14, 28, LV_TEXT_ALIGN_LEFT, "");
    s_row[i].about = quiet(text_in(FONT_SMALL, r, 14, 48, LV_TEXT_ALIGN_LEFT, ""));
    s_row[i].sw = box(r, ROW_W - SWITCH_W - 12, (ROW_H - SWITCH_H) / 2, SWITCH_W, SWITCH_H, SWITCH_H / 2);
    s_row[i].knob = box(s_row[i].sw, 0, (SWITCH_H - KNOB) / 2, KNOB, KNOB, KNOB / 2);
    paint(s_row[i].knob, COLOR_TEXT);
    s_row[i].add = text(r, ROW_W / 2, 38, LV_TEXT_ALIGN_CENTER, LV_SYMBOL_PLUS "  New alarm");
  }
  show(s_list, false);
}

// "Mon Wed Fri", or shorter where there is a word for it.
static void days_text(uint8_t days, char *out, size_t size) {
  static const char *const NAMES[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
  const char *word = !days ? "Once" : (days == 0x7f ? "Every day" : (days == 0x3e ? "Weekdays" : (days == 0x41 ? "Weekends" : NULL)));
  if (word) {
    lv_snprintf(out, size, "%s", word);
    return;
  }
  int many = 0;
  for (int d = 0; d < 7; d++) many += days >> d & 1;
  size_t n = 0;
  for (int k = 1; k <= 7; k++) {  // the week starts on Monday
    const int d = k % 7;
    if (!(days >> d & 1) || n >= size) continue;
    n += (size_t)lv_snprintf(out + n, size - n, "%s%.*s", n ? " " : "", many > 3 ? 2 : 3, NAMES[d]);
  }
}

void ui_alarm_list(const alarm_list_t *list, int top, uint32_t color) {
  static alarm_list_t was;
  static int was_top = -1;
  static uint32_t was_color;
  static bool shown;
  const bool on = list != NULL;
  if (on != shown) show(s_list, shown = on);
  if (!on) {
    was_top = -1;
    return;
  }
  if (top == was_top && color == was_color && memcmp(list, &was, sizeof(was)) == 0) return;
  was = *list;
  was_top = top;
  was_color = color;
  for (int i = 0; i < UI_ALARM_ROWS; i++) {
    const int k = top + i;
    const bool alarm = k < list->count, add = k == list->count && k < ALARM_MAX;
    show(s_row[i].row, alarm || add);
    show(s_row[i].time, alarm);
    show(s_row[i].about, alarm);
    show(s_row[i].sw, alarm);
    show(s_row[i].add, add);
    if (!alarm) continue;
    const alarm_t *a = &list->at[k];
    char days[32];
    days_text(a->days, days, sizeof(days));
    lv_label_set_text_fmt(s_row[i].time, "%02d:%02d", a->hour, a->minute);
    lv_label_set_text_fmt(s_row[i].about, "%s, %s", a->label, days);
    lv_obj_set_style_text_color(s_row[i].time, lv_color_hex(a->on ? COLOR_TEXT : COLOR_TEXT_QUIET), 0);
    paint(s_row[i].sw, a->on ? color : COLOR_DOT);
    lv_obj_set_x(s_row[i].knob, a->on ? SWITCH_W - KNOB - 4 : 4);
  }
}

int ui_alarm_row_at(int y) {
  const int i = y < ROW_Y ? 0 : (y - ROW_Y) / ROW_STEP;
  return i < UI_ALARM_ROWS ? i : -1;
}

bool ui_alarm_on_switch(int x) { return x >= SWITCH_X - 10; }

static void create_edit(lv_obj_t *screen) {
  s_edit = plain(screen, 0, 0, 296, 240);
  s_edit_label = text(s_edit, ROW_X, 46, LV_TEXT_ALIGN_LEFT, "");
  quiet(text(s_edit, 268, 46, LV_TEXT_ALIGN_RIGHT, LV_SYMBOL_TRASH));
  s_edit_time = text_in(&luca_digits_72, s_edit, 148, DIGITS_BASELINE, LV_TEXT_ALIGN_CENTER, "");
  chevrons(s_edit, HOUR_X, 58, 146);
  chevrons(s_edit, MINUTE_X, 58, 146);
  for (int i = 0; i < 7; i++) {  // Monday first
    const int d = (i + 1) % 7;
    s_day[d] = box(s_edit, DAY_X + i * DAY_STEP, DAY_Y, DAY_W, DAY_W, DAY_W / 2);
    s_day_letter[d] = text_in(FONT_SMALL, s_day[d], DAY_W / 2, 20, LV_TEXT_ALIGN_CENTER, LETTERS[d]);
  }
  show(s_edit, false);
}

void ui_alarm_edit(const alarm_t *a, uint32_t color) {
  static alarm_t was;
  static bool shown, fresh;
  const bool on = a != NULL;
  if (on != shown) {
    show(s_edit, shown = on);
    fresh = true;
  }
  if (!on || (!fresh && memcmp(a, &was, sizeof(was)) == 0)) return;
  fresh = false;
  was = *a;
  lv_label_set_text(s_edit_label, a->label);
  lv_label_set_text_fmt(s_edit_time, "%02d:%02d", a->hour, a->minute);
  for (int d = 0; d < 7; d++) {
    const bool chosen = a->days >> d & 1;
    paint(s_day[d], chosen ? color : COLOR_TRACK);
    lv_obj_set_style_text_color(s_day_letter[d], lv_color_hex(chosen ? COLOR_BG : COLOR_TEXT), 0);
  }
}

alarm_part_t ui_alarm_part_at(int x, int y) {
  if (y < 54) return x > 210 ? ALARM_PART_DELETE : ALARM_PART_LABEL;
  if (y < 174) {
    const bool down = y >= (54 + 174) / 2;
    return x < 148 ? (down ? ALARM_PART_HOUR_DOWN : ALARM_PART_HOUR_UP) : (down ? ALARM_PART_MINUTE_DOWN : ALARM_PART_MINUTE_UP);
  }
  const int i = (x - DAY_X + (DAY_STEP - DAY_W) / 2) / DAY_STEP;
  return (alarm_part_t)(ALARM_PART_DAY + ((i < 0 ? 0 : (i > 6 ? 6 : i)) + 1) % 7);
}

static void create_note(lv_obj_t *screen) {
  s_note = plain(screen, 0, 0, 296, 240);
  s_note_text = text(s_note, 148, 184, LV_TEXT_ALIGN_CENTER, "");
  s_note_hint = quiet(text_in(FONT_SMALL, s_note, 148, 210, LV_TEXT_ALIGN_CENTER, "Tap to snooze, hold to stop"));
  show(s_note, false);
}

void ui_alarm_note(alarm_note_t note, const alarm_t *a) {
  static alarm_note_t was;
  static alarm_t was_a;
  if (note == was && (note == ALARM_NOTE_NONE || memcmp(a, &was_a, sizeof(was_a)) == 0)) return;
  was = note;
  show(s_note, note != ALARM_NOTE_NONE);
  if (note == ALARM_NOTE_NONE) return;
  was_a = *a;
  const bool missed = note == ALARM_NOTE_MISSED;
  lv_label_set_text_fmt(s_note_text, missed ? "Missed %02d:%02d" : "%02d:%02d  %s", a->hour, a->minute, a->label);
  lv_obj_set_y(s_note_text, (missed ? 206 : 184) - (lv_font_montserrat_24.line_height - lv_font_montserrat_24.base_line));
  show(s_note_hint, !missed);
}

// The tenths change all the time and the rest once a second, so they are
// apart: the digits don't shuffle, and little is redrawn.
#define WATCH_SPLIT 231

static void create_watch(lv_obj_t *screen) {
  s_watch = plain(screen, 0, 0, 296, 240);
  s_watch_main = text_in(&luca_digits_72, s_watch, WATCH_SPLIT, 152, LV_TEXT_ALIGN_RIGHT, "");
  s_watch_tenths = text(s_watch, WATCH_SPLIT + 3, 152, LV_TEXT_ALIGN_LEFT, "");
  lv_obj_set_width(s_watch_tenths, 40);
  s_watch_hint = quiet(text_in(FONT_SMALL, s_watch, 148, 202, LV_TEXT_ALIGN_CENTER, ""));
  show(s_watch, false);
}

void ui_stopwatch(int64_t ms, bool running) {
  static int64_t was = -1;
  static int was_hint = -1;
  const int64_t tenths = ms < 0 ? -1 : ms / 100;
  const int hint = running ? 1 : (ms > 0 ? 2 : 0);
  if (tenths == was && (tenths < 0 || hint == was_hint)) return;
  if ((tenths < 0) != (was < 0)) show(s_watch, tenths >= 0);
  const int64_t before = was;
  was = tenths;
  if (tenths < 0) return;

  const int s = (int)(tenths / 10);
  const bool hours = s >= 3600;
  if (before < 0 || before / 10 != s) {
    // Past an hour the digits are hours and minutes, and the seconds go small.
    if (hours) lv_label_set_text_fmt(s_watch_main, "%d:%02d", s / 3600, s / 60 % 60);
    else lv_label_set_text_fmt(s_watch_main, "%02d:%02d", s / 60, s % 60);
  }
  if (hours) lv_label_set_text_fmt(s_watch_tenths, "%02d", s % 60);
  else lv_label_set_text_fmt(s_watch_tenths, ".%d", (int)(tenths % 10));
  if (hint != was_hint) {
    static const char *const HINTS[] = {"Tap to start", "Tap to pause, hold to reset", "Tap to go on, hold to reset"};
    lv_label_set_text(s_watch_hint, HINTS[was_hint = hint]);
  }
}

void ui_time_create(lv_obj_t *screen) {
  create_list(screen);
  create_edit(screen);
  create_note(screen);
  create_watch(screen);
}
