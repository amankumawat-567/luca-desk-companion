// Runs reactions and pages from a script, to measure the frame rate in each
// and check saving without anyone touching the device. LUCA_SELFTEST picks
// where to start: 1 reactions and settings, 2 timer, 3 clock, 4 Wi-Fi, 5 dice,
// 6 listening, 7 everything at once for as long as it is left: Wi-Fi, listening,
// the four kinds of music in LUCA_SOAK_URL and a busy face, 8 looks for anything
// that shows the battery, 9 rings an alarm, snoozes it, restarts and runs the
// stopwatch, 10 shows every new face in every theme, then the coin, 11 has
// conversations with the helper (see CMakeLists.txt), 12 has some that go
// wrong, 13 runs the battery down to see if the supply sags first (see
// battery_test.c). Leaves alarms and settings as they were.
#ifdef LUCA_SELFTEST

#include "app/app.h"

#include <stdio.h>
#include <stdlib.h>
#include "board/buttons.h"
#include "board/display.h"
#include "esp_log.h"
#include "esp_lvgl_port.h"
#include "face/dice.h"
#include "time/clock.h"
#include "board/speaker.h"
#include "driver/gpio.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_heap_caps.h"
#include "sound/music.h"
#include "time/wifi_time.h"
#include "voice/voice.h"

static const char *TAG = "luca-selftest";

#if LUCA_SELFTEST == 7
#ifndef LUCA_SOAK_URL
#define LUCA_SOAK_URL ""
#endif

// Pins nothing is known to use. Remembers every change, because the log can't
// be read while the cable that carries it is out.
static void watch_pins(uint32_t now_ms) {
  static const uint8_t PINS[] = {0, 3, 18, 21, 38, 41, 42, 43, 44, 45, 46, 47, 48};
  static adc_oneshot_unit_handle_t adc;
  static struct { uint32_t ms; uint16_t levels; int mv3; bool usb; } seen[24];
  static int count;
  static uint32_t next_ms;
  if (now_ms < next_ms) return;
  next_ms = now_ms + 500;
  if (!adc) {
    for (size_t i = 0; i < sizeof(PINS); i++) {
      gpio_config_t c = {.pin_bit_mask = 1ULL << PINS[i], .mode = GPIO_MODE_INPUT};
      gpio_config(&c);
    }
    adc_oneshot_unit_init_cfg_t u = {.unit_id = ADC_UNIT_1};
    adc_oneshot_chan_cfg_t c = {.atten = ADC_ATTEN_DB_12, .bitwidth = ADC_BITWIDTH_12};
    adc_oneshot_new_unit(&u, &adc);
    adc_oneshot_config_channel(adc, ADC_CHANNEL_2, &c);  // GPIO 3
  }
  uint16_t levels = 0;
  for (size_t i = 1; i < sizeof(PINS); i++) levels |= (uint16_t)(gpio_get_level(PINS[i]) << i);
  int raw3 = 0;
  adc_oneshot_read(adc, ADC_CHANNEL_2, &raw3);
  const bool usb = board_on_computer();
  const bool changed = !count || seen[count - 1].levels != levels || seen[count - 1].usb != usb ||
                       abs(seen[count - 1].mv3 - raw3) > 200;
  if (changed && count < 24) {
    seen[count].ms = now_ms;
    seen[count].levels = levels;
    seen[count].mv3 = raw3;
    seen[count++].usb = usb;
  }
  static uint32_t told_ms;
  if (now_ms - told_ms < 10000) return;
  told_ms = now_ms;
  for (int i = 0; i < count; i++) {
    ESP_LOGI(TAG, "pins at %lus: usb=%d adc3=%d levels(3,18,21,38,41,42,43,44,45,46,47,48)=%03x",
             (unsigned long)(seen[i].ms / 1000), seen[i].usb, seen[i].mv3, seen[i].levels >> 1);
  }
}

static void soak_tick(uint32_t now_ms) {
  static uint32_t next_ms = 3000, told_ms, turn;
  watch_pins(now_ms);
  app.settings.listen = 1;
  speaker_set_volume(2);  // not saved; it runs for an hour
  mood_player_stay_awake(&app.mood, now_ms);
  static uint32_t retry_ms;
  if (LUCA_SOAK_URL[0] && wifi_time_status().state == WIFI_TIME_OK && !music_active() && now_ms >= retry_ms) {
    static const char *const SONGS[] = {"/lc.aac", "/he.aac", "/a.mp3", "/he.m4a"};
    static int song;
    char url[128];
    snprintf(url, sizeof(url), "%s%s", LUCA_SOAK_URL, SONGS[song++ % 4]);
    ESP_LOGI(TAG, "next: %s", url);
    music_play(url);
    retry_ms = now_ms + 5000;
  }
  if (now_ms >= next_ms) {
    next_ms = now_ms + 7000;
    switch (turn++ % 6) {
      case 1: react_to_pat(now_ms); break;
      case 3: react_to_shake(now_ms); break;
      case 5: view_go_to(app.page == PAGE_FACE ? PAGE_CLOCK : PAGE_FACE, now_ms); break;
      default: break;
    }
  }
  if (now_ms - told_ms >= 10000) {
    told_ms = now_ms;
    ESP_LOGI(TAG, "soak %lus: playing=%d songs=%lu gaps=%lu voice=%d psram=%u block=%u", (unsigned long)(now_ms / 1000),
             music_active(), (unsigned long)music_started(), (unsigned long)speaker_music_gaps(), voice_state(),
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
  }
}
#endif

#if LUCA_SELFTEST == 8
#include "driver/i2c_master.h"
#include "driver/usb_serial_jtag.h"
#include "esp_adc/adc_oneshot.h"

// Reads every pin nothing is known to drive, each pulled down and then up: one
// that follows the pull is not connected. Keeps what it saw while unplugged,
// because the cable carries the log.
static void probe_tick(uint32_t now_ms) {
  static const uint8_t PINS[] = {0, 1, 3, 18, 21, 38, 41, 42, 43, 44, 45, 46, 47, 48};
  enum { N = sizeof(PINS), KEEP = 40 };
  static struct { uint32_t s; bool usb; uint16_t down, up; int mv[3]; } seen[KEEP];
  static int count;
  static uint32_t next_ms = 12000;  // Wi-Fi shares one of the two converters
  static adc_oneshot_unit_handle_t adc[2];
  mood_player_stay_awake(&app.mood, now_ms);
  if (now_ms < next_ms) return;
  next_ms = now_ms + 1000;

  if (!adc[0]) {
    for (int u = 0; u < 2; u++) {
      adc_oneshot_unit_init_cfg_t c = {.unit_id = (adc_unit_t)u};
      adc_oneshot_new_unit(&c, &adc[u]);
    }
    i2c_master_bus_handle_t bus = NULL;
    if (i2c_master_get_bus_handle(I2C_NUM_0, &bus) == ESP_OK) {
      for (int a = 8; a < 0x78; a++) {
        if (i2c_master_probe(bus, a, 20) == ESP_OK) ESP_LOGI(TAG, "probe: chip at %02x", a);
      }
    }
  }
  uint16_t level[2] = {0};
  for (int up = 0; up < 2; up++) {
    for (int i = 0; i < N; i++) {
      gpio_config_t c = {.pin_bit_mask = 1ULL << PINS[i], .mode = GPIO_MODE_INPUT, .pull_up_en = up, .pull_down_en = !up};
      gpio_config(&c);
    }
    vTaskDelay(pdMS_TO_TICKS(5));
    for (int i = 0; i < N; i++) level[up] |= gpio_get_level(PINS[i]) << i;
  }
  const int k = count < KEEP ? count++ : KEEP - 1;
  seen[k].s = now_ms / 1000;
  seen[k].usb = board_on_computer();
  seen[k].down = level[0];
  seen[k].up = level[1];
  static const struct { int unit; adc_channel_t ch; } A[3] = {{0, ADC_CHANNEL_0}, {0, ADC_CHANNEL_2}, {1, ADC_CHANNEL_7}};
  for (int i = 0; i < 3; i++) {
    const adc_oneshot_chan_cfg_t c = {.atten = ADC_ATTEN_DB_12, .bitwidth = ADC_BITWIDTH_12};
    adc_oneshot_config_channel(adc[A[i].unit], A[i].ch, &c);
    if (adc_oneshot_read(adc[A[i].unit], A[i].ch, &seen[k].mv[i]) != ESP_OK) seen[k].mv[i] = -1;
  }
  // Nothing new since the last one: keep the time, not another copy.
  if (k && seen[k].usb == seen[k - 1].usb && seen[k].down == seen[k - 1].down && seen[k].up == seen[k - 1].up &&
      abs(seen[k].mv[0] - seen[k - 1].mv[0]) < 60 && abs(seen[k].mv[1] - seen[k - 1].mv[1]) < 60 &&
      abs(seen[k].mv[2] - seen[k - 1].mv[2]) < 60) count = k;
  if (now_ms / 1000 % 5) return;
  for (int i = 0; i < count; i++) {
    ESP_LOGI(TAG, "probe %lus usb=%d down=%04x up=%04x adc1=%d adc3=%d adc18=%d", (unsigned long)seen[i].s, seen[i].usb,
             seen[i].down, seen[i].up, seen[i].mv[0], seen[i].mv[1], seen[i].mv[2]);
  }
}
#endif

#if LUCA_SELFTEST == 9
#include <string.h>
#include <sys/time.h>
#include "esp_system.h"

// Milliseconds into the minute, by the clock alarms go by.
static int into_minute(void) {
  struct timeval tv;
  gettimeofday(&tv, NULL);
  return (int)(tv.tv_sec % 60 * 1000 + tv.tv_usec / 1000);
}

static void alarm_script(uint32_t now_ms) {
  static int step;
  static uint32_t next_ms = 3000, told_ms;
  static const char *const NAME = "Self-test";
  if (now_ms - told_ms >= 5000 && app.stopwatch.running) {
    told_ms = now_ms;
    ESP_LOGI(TAG, "stopwatch %lld", (long long)app_stopwatch_ms());
  }
  static bool was_ringing;
  if (alarm_is_ringing() && !was_ringing) ESP_LOGI(TAG, "rings %d ms into the minute", into_minute());
  was_ringing = alarm_is_ringing();
  if (now_ms < next_ms || !clock_is_set()) return;
  next_ms = now_ms + 3000;
  alarm_list_t *l = &app.alarms;
  const int mine = l->count && !strcmp(l->at[l->count - 1].label, NAME) ? l->count - 1 : -1;
  switch (step) {
    case 0:
      if (mine >= 0) {  // back from the restart
        ESP_LOGI(TAG, "kept after a restart: %02d:%02d on=%d days=%02x", l->at[mine].hour, l->at[mine].minute, l->at[mine].on, l->at[mine].days);
        app.alarm_edit = mine;
        view_go_to(PAGE_CLOCK, now_ms);
        alarms_open(ALARM_PAGE_EDIT, now_ms);
        step = 10;
        return;
      }
      if (into_minute() > 45000) return;
      const struct tm t = clock_now();
      alarm_t a = {.on = 1, .hour = (uint8_t)((t.tm_hour + (t.tm_min == 59)) % 24), .minute = (uint8_t)((t.tm_min + 1) % 60)};
      strcpy(a.label, NAME);
      if ((app.alarm_edit = alarm_add(l, &a)) < 0) return;
      view_go_to(PAGE_CLOCK, now_ms);
      alarms_open(ALARM_PAGE_EDIT, now_ms);
      break;
    case 1: alarms_open(ALARM_PAGE_LIST, now_ms); break;
    case 2:
      alarms_open(ALARM_PAGE_NONE, now_ms);
      view_go_to(PAGE_FACE, now_ms);
      break;
    case 3:
      if (!alarm_is_ringing()) return;
      next_ms = now_ms + 8000;
      break;
    case 4:
      ESP_LOGI(TAG, "on=%d after ringing once", l->at[mine].on);
      alarm_answer(false, now_ms);
      app.alarm.until = time(NULL) + 5;  // not the whole five minutes
      next_ms = now_ms + 9000;
      break;
    case 5:
      ESP_LOGI(TAG, "after the snooze: ringing=%d", alarm_is_ringing());
      app.alarm.until = time(NULL) + 2;  // and nobody comes
      next_ms = now_ms + 5000;
      break;
    case 6:
      ESP_LOGI(TAG, "given up: ringing=%d missed=%d", alarm_is_ringing(), app.alarm.missed);
      l->at[mine].on = 1;
      l->at[mine].days = 0x2a;
      app.alarm_edit = mine;
      alarms_open(ALARM_PAGE_EDIT, now_ms);
      alarms_open(ALARM_PAGE_NONE, now_ms);  // saves
      break;
    case 7: esp_restart(); break;
    case 10:
      alarm_remove(l, app.alarm_edit);
      alarms_open(ALARM_PAGE_LIST, now_ms);
      alarms_open(ALARM_PAGE_NONE, now_ms);
      ESP_LOGI(TAG, "%d alarms left", l->count);
      view_go_to(PAGE_STOPWATCH, now_ms);
      break;
    case 11: stopwatch_gesture(GESTURE_TAP); break;
    default: return;
  }
  step++;
}
#endif

#if LUCA_SELFTEST == 10
// app.c saves nothing in this one, so the theme comes back at the next start.
static void faces_script(uint32_t now_ms) {
  static const char *const NAMES[] = {"annoyed", "curious", "excited", "love", "vibing", "listening", "thinking", "speaking"};
  static uint32_t next_ms = 3000, t0_ms, frames;
  static int step = -1;
  if (step >= 0 && step % 9 == 7) mood_player_voice(&app.mood, (rand() % 100) / 100.0f);
  if (now_ms < next_ms) return;
  if (step >= 0 && step < 27) {
    ESP_LOGI(TAG, "%s %s fps=%.1f", app.settings.theme == 0 ? "Lucky" : (app.settings.theme == 1 ? "Cream" : "Sky"),
             step % 9 < 8 ? NAMES[step % 9] : "dizzy", (display_frames_drawn() - frames) * 1000.0f / (now_ms - t0_ms));
  }
  t0_ms = now_ms;
  frames = display_frames_drawn();
  next_ms = now_ms + 2500;
  step++;
  mood_player_talk(&app.mood, MOOD_IDLE, now_ms);
  mood_player_music(&app.mood, false, now_ms);
  if (step == 27) view_go_to(PAGE_DICE, now_ms);
  if (step == 28) {
    app.coin = true;
    view_show(now_ms);
  }
  if (step >= 28 && step < 31) flip_coin(now_ms);
  if (step == 31) view_go_to(PAGE_FACE, now_ms);
  if (step >= 27) return;
  app.settings.theme = (uint8_t)(step / 9);
  app.settings.quiet = 1;
  speaker_set_quiet(true);
  if (lvgl_port_lock(0)) {
    view_apply_theme();
    lvgl_port_unlock();
  }
  switch (step % 9) {
    case 0: mood_player_choose(&app.mood, MOOD_ANNOYED, now_ms); break;
    case 1:
    case 2:
    case 3:
      mood_player_auto(&app.mood, now_ms);
      mood_player_react(&app.mood, (mood_t)(MOOD_CURIOUS + step % 9 - 1), 2500, now_ms);
      break;
    case 4: mood_player_music(&app.mood, true, now_ms); app.mood.reaction = MOOD_IDLE; break;
    case 8: mood_player_shake(&app.mood, now_ms); break;
    default: mood_player_talk(&app.mood, (mood_t)(MOOD_LISTENING + step % 9 - 5), now_ms); break;
  }
}
#endif

#if LUCA_SELFTEST == 11 || LUCA_SELFTEST == 12
#include <string.h>
#include "link/link.h"
#include "link/wifi.h"

extern const uint8_t spoken_start[] asm("_binary_spoken_pcm_start"), spoken_end[] asm("_binary_spoken_pcm_end");
static const int16_t *volatile s_say;
static volatile int s_left;

// In place of what the microphones hear, which is not to disturb the test.
void selftest_say(int16_t *samples, int count) {
  const int n = s_left < count ? s_left : count;
  memset(samples, 0, (size_t)count * sizeof(*samples));
  if (n <= 0) return;
  memcpy(samples, s_say, (size_t)n * sizeof(*samples));
  s_say += n;
  s_left -= n;
}

static bool say(int i) {
  const uint8_t *p = spoken_start;
  for (; p < spoken_end; i--) {
    int32_t count;
    memcpy(&count, p, sizeof(count));
    if (i == 0) {
      s_say = (const int16_t *)(p + 4);
      s_left = count;
      return true;
    }
    p += 4 + count * 2;
  }
  return false;
}

#if LUCA_SELFTEST == 12
void wifi_break(bool on);         // link/wifi.c
extern bool selftest_on_battery;  // app/talking.c

static void tap(int x, int y, uint32_t now_ms) {
  app.gesture.press_x = x;
  app.gesture.press_y = y;
  ESP_LOGI(TAG, "tap %s", talking_touch(GESTURE_TAP, now_ms) ? "taken" : "not taken");
}

// Each trial says a sentence, does something once `when` is true, and ends
// when the chat has. A program on the computer stops and starts the helper
// when it reads "helper: ..." here.
static void trouble_script(uint32_t now_ms) {
  enum { BATTERY, TAP, TIMER, YES, NO_WIFI, WIFI_BACK, HELPER_GONE, HELPER_BACK, LIMIT, LIMIT_AGAIN, TRIALS };
  static const int SAY[TRIALS] = {0, 1, 1, 2, 0, 0, 0, 0, 0, 0};
  static int trial = -1, step;
  static uint32_t t0, at, spoke;
  static bool was_playing;
  static view_t was_view;
  if (now_ms < 3000) return;
  if (trial < 0) {
    link_save(LUCA_HELPER_URL, LUCA_HELPER_TOKEN);
    app.settings.listen = LISTEN_TALK;
    app.settings.volume = 2;
    speaker_set_volume(2);
    trial = 0;
    t0 = now_ms;
  }
  if (trial >= TRIALS) return;
  const bool playing = speaker_voice_playing();
  if (playing != was_playing) ESP_LOGI(TAG, "%d: voice %s", trial, playing ? "starts" : "stops");
  if (view_current() != was_view) ESP_LOGI(TAG, "%d: view %d", trial, was_view = view_current());
  if (playing && !was_playing) spoke = now_ms;
  was_playing = playing;
  const uint32_t passed = now_ms - t0;
  switch (step) {
    case 0:  // get ready
      if (passed < 100) {
        selftest_on_battery = trial == BATTERY;
        if (trial == NO_WIFI) wifi_break(true);
        if (trial == WIFI_BACK) wifi_break(false);
        if (trial == HELPER_GONE) ESP_LOGI(TAG, "helper: stop");
        if (trial == HELPER_BACK) ESP_LOGI(TAG, "helper: start");
        if (trial == LIMIT) ESP_LOGI(TAG, "helper: limit");
        t0 -= 100;
      }
      if (trial == BATTERY || trial == NO_WIFI || trial == HELPER_GONE ? passed < 3000 : (link_state() != LINK_OPEN && passed < 60000) || passed < 2500) return;
      ESP_LOGI(TAG, "%d: link=%d wifi=%d after %lums", trial, link_state(), wifi_joined(), (unsigned long)passed);
      say(SAY[trial]);
      step = 1;
      t0 = now_ms;
      break;
    case 1:  // said
      if (s_left > 0) return;
      at = t0 = now_ms;
      spoke = 0;
      step = 2;
      break;
    case 2:
      if (trial == TAP && playing && now_ms - spoke > 1500 && spoke) tap(148, 120, now_ms), step = 3;
      if (trial == TIMER && playing && spoke) timer_start_plain(2000, now_ms), step = 3;
      if (trial == YES && view_current() == VIEW_QUESTION && !playing && spoke) tap(200, 180, now_ms), step = 3;
      if (trial == BATTERY && spoke && !playing) step = 3;
      if (!talking() || now_ms - at > 25000) step = 3;
      break;
    case 3:
      if (app.alert && now_ms - t0 > 6000) alert_end(PAGE_FACE, now_ms);
      if (talking() && now_ms - at < 22000 && trial != BATTERY) return;
      if (now_ms - at < 9000 && talking_sorry()) return;
      ESP_LOGI(TAG, "%d: over after %lums, link=%d ram=%u", trial, (unsigned long)(now_ms - at), link_state(),
               (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
      talking_stop("test", now_ms);
      if (app.alert) alert_end(PAGE_FACE, now_ms);
      step = 0;
      t0 = now_ms;
      if (++trial == TRIALS) ESP_LOGI(TAG, "helper: done");
      break;
  }
}
#else
// The even sentences start with Luca's name. The odd ones follow in the same
// chat; one that is only a click long is skipped.
static void talk_script(uint32_t now_ms) {
  static settings_t settings;
  static alarm_list_t alarms;
  static enum { START, CONNECT, NEXT, SAYING, WAITING, SPEAKING, GAP, REST, DONE } step;
  static int n = 0;
  static uint32_t since;
  static uint32_t frames;
  switch (step) {
    case START:
      if (now_ms < 3000) return;
      settings = app.settings;
      alarms = app.alarms;
      link_save(LUCA_HELPER_URL, LUCA_HELPER_TOKEN);
      app.settings.listen = LISTEN_TALK;
      app.settings.volume = 3;
      speaker_set_volume(3);
      step = CONNECT;
      since = now_ms;
      break;
    case CONNECT:
      if (link_state() != LINK_OPEN && now_ms - since < 30000) return;
      ESP_LOGI(TAG, "link=%d after %lums", link_state(), (unsigned long)(now_ms - since));
      step = GAP;
      since = now_ms;
      break;
    case NEXT:
      if (!say(n)) {
        app.settings = settings;
        app.alarms = alarms;
        alarms_save();
        ESP_LOGI(TAG, "talked: all done");
#ifdef LUCA_SOAK_URL
        app.settings.volume = 3;  // and again, for as long as it is left
        n = 0;
        since = now_ms + 20000;
        step = REST;
#else
        step = DONE;
#endif
        return;
      }
      if (n % 2 && s_left < 1000) s_left = 0;
      else {
        ESP_LOGI(TAG, "says %d", n);
        frames = display_frames_drawn();
        since = now_ms;
        step = SAYING;
        return;
      }
      n++;
      step = GAP;
      since = now_ms;
      break;
    case SAYING:
      if (s_left > 0) return;
      if (!talking()) ESP_LOGW(TAG, "it did not hear its name");
      ESP_LOGI(TAG, "said %d, fps=%.1f", n, (display_frames_drawn() - frames) * 1000.0f / (now_ms - since));
      frames = display_frames_drawn();
      since = now_ms;
      step = WAITING;
      break;
    case WAITING:
      if (!speaker_voice_playing() && now_ms - since < 12000 && talking()) return;
      ESP_LOGI(TAG, "%s %d after %lums, fps=%.1f", speaker_voice_playing() ? "ANSWER" : "NO ANSWER", n,
               (unsigned long)(now_ms - since), (display_frames_drawn() - frames) * 1000.0f / (now_ms - since + 1));
      frames = display_frames_drawn();
      since = now_ms;
      step = SPEAKING;
      break;
    case SPEAKING: {
      static uint32_t quiet_ms;
      if (speaker_voice_playing()) quiet_ms = now_ms;
      if (now_ms - quiet_ms < 2500 && now_ms - since < 20000) return;
      ESP_LOGI(TAG, "after %d: page=%d list=%d timer=%d alarms=%d bright=%d volume=%d theme=%d quiet=%d watch=%d fps=%.1f ram=%u", n, app.page, app.alarm_page,
               app.timer.phase, app.alarms.count, app.settings.brightness, app.settings.volume, app.settings.theme,
               app.settings.quiet, app.stopwatch.running, (display_frames_drawn() - frames) * 1000.0f / (now_ms - since),
               (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
      n++;
      since = now_ms;
      step = n % 2 ? NEXT : GAP;
      break;
    }
    case GAP:
      if (n % 2 == 0) talking_stop("test", now_ms);
      if (now_ms - since < 1500) return;
      step = NEXT;
      break;
    case REST:
      if ((int32_t)(now_ms - since) < 0) break;
      app.settings.listen = LISTEN_TALK;
      step = CONNECT;
      since = now_ms;
      break;
    default: break;
  }
#ifdef LUCA_SOAK_URL
  static uint32_t retry_ms = 20000, told_ms;
  if (link_state() == LINK_OPEN && !music_active() && now_ms >= retry_ms) {
    static const char *const SONGS[] = {LUCA_SOAK_URL "/lc.aac", LUCA_SOAK_URL "/he.aac", LUCA_SOAK_URL "/a.mp3"};
    static int song;
    music_play(SONGS[song++ % 3]);
    retry_ms = now_ms + 5000;
  }
  if (now_ms - told_ms >= 10000) {
    told_ms = now_ms;
    ESP_LOGI(TAG, "soak %lus: songs=%lu gaps=%lu links=%lu voice=%d psram=%u block=%u", (unsigned long)(now_ms / 1000),
             (unsigned long)music_started(), (unsigned long)speaker_music_gaps(), (unsigned long)link_count(), voice_state(),
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
  }
#endif
}
#endif
#endif

void battery_test_tick(uint32_t now_ms);  // battery_test.c

void selftest_tick(uint32_t now_ms) {
#if LUCA_SELFTEST == 13
  battery_test_tick(now_ms);
  return;
#endif
#if LUCA_SELFTEST == 12
  trouble_script(now_ms);
  return;
#endif
#if LUCA_SELFTEST == 11
  talk_script(now_ms);
  return;
#endif
#if LUCA_SELFTEST == 10
  faces_script(now_ms);
  return;
#endif
#if LUCA_SELFTEST == 9
  alarm_script(now_ms);
  return;
#endif
#if LUCA_SELFTEST == 8
  probe_tick(now_ms);
  return;
#endif
#if LUCA_SELFTEST == 7
  soak_tick(now_ms);
  return;
#endif
  static uint32_t roll_frames;
  if (view_current() == VIEW_DICE && now_ms - app.dice_t0_ms < DICE_ROLL_MS) {
    if (!roll_frames) roll_frames = display_frames_drawn();
  } else if (roll_frames) {
    ESP_LOGI(TAG, "roll fps=%.1f", (display_frames_drawn() - roll_frames) * 1000.0f / (now_ms - app.dice_t0_ms));
    roll_frames = 0;
  }

  static uint32_t st_next = 4000, st_n = LUCA_SELFTEST == 2 ? 11 : (LUCA_SELFTEST > 2 ? LUCA_SELFTEST * 10 - 10 : 0);
  static uint8_t st_listen;
  static int st_brightness = -1;  // put back afterwards
  if (st_brightness < 0) st_brightness = app.settings.brightness;
  if (now_ms >= st_next) {
    st_next += 4000;
    switch (st_n++) {
      case 0: react_to_pat(now_ms); break;
      case 1: react_to_shake(now_ms); break;
      case 2: change_volume(-1, now_ms); break;
      case 3: settings_open(SET_BRIGHTNESS, now_ms); break;
      case 5:
        settings_open(SET_THEME, now_ms);
        break;
      case 6:
        set_brightness(st_brightness, now_ms);
        change_volume(+1, now_ms);
        settings_open(SET_MOOD, now_ms);  // left alone from here: closes itself after 15s
        break;
      case 11:  // a 6s focus, seen on its page and then on the face
        view_go_to(PAGE_TIMER, now_ms);
        timer_start(TIMER_FOCUS, now_ms);
        app.timer.end_ms = now_ms + (app.timer.total_ms = 6000);
        break;
      case 12: view_go_to(PAGE_FACE, now_ms); break;
      case 14: alert_answer(now_ms); break;
      case 15: focus_timer_reset(&app.timer); break;
      case 20: view_go_to(PAGE_CLOCK, now_ms); break;
      case 21: settings_open(SET_TIME, now_ms); clock_adjust(CLOCK_MINUTE, 1); break;
      case 22: settings_open(SET_DATE, now_ms); clock_adjust(CLOCK_MONTH, -1); break;
      case 23: settings_open(SET_NONE, now_ms); react_to_pat(now_ms); break;
      case 24: react_to_shake(now_ms); break;
      case 40: view_go_to(PAGE_DICE, now_ms); break;
      case 41: case 42: case 43: roll_dice(now_ms); break;
      case 44: view_go_to(PAGE_FACE, now_ms); break;
      case 30: settings_open(SET_WIFI, now_ms); wifi_time_start_setup(); break;
      case 36: settings_open(SET_NONE, now_ms); break;
      case 50: st_listen = app.settings.listen; settings_open(SET_VOICE, now_ms); break;
      case 51: app.settings.listen = 1; break;
      case 53: settings_open(SET_NONE, now_ms); break;
      case 54: react_to_name(now_ms); break;
      case 55: react_to_pat(now_ms); break;
      case 57: settings_open(SET_WIFI, now_ms); break;
      case 58: wifi_time_start_setup(); break;
      case 60: settings_open(SET_NONE, now_ms); break;
      case 63: app.settings.listen = st_listen; break;
      default: break;
    }
  }
  if (st_n == 5 && app.set_page == SET_BRIGHTNESS) set_brightness((int)(now_ms / 20 % 100), now_ms);
}

#endif
