// The music page, and the one link it plays. The helper picks what plays and
// what comes next; Luca tells it how that went.
#include "app/app.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "board/speaker.h"
#include "esp_log.h"
#include "link/link.h"
#include "link/wifi.h"
#include "sound/music.h"
#include "time/wifi_time.h"

static const char *TAG = "luca-playing";

#define OPEN_MS 8000       // to the first sound
#define SONG_OPEN_MS 14000 // the same: it takes three links, and Wi-Fi has its moments
#define SILENT_MS 10000    // in the middle, before it counts as gone
#define WIFI_MS 45000      // to get back on the network
#define OTHER_MS 20000     // for the helper to find something else
#define BEAT_EVERY_MS 500
#define URL_MAX 1024

static struct {
  playing_t phase;
  bool asked;         // the link is being opened; until then it waits for Wi-Fi
  char id[72], title[64];
  char *url;
  bool is_new;  // you asked for it, and have not heard it yet
  uint32_t since_ms;  // when this phase, or the wait in it, began
  uint32_t heard_ms, beat_ms;
  bool is_song;
  uint32_t from_ms;   // where in the song the link starts
} s;

playing_t playing(void) { return s.phase; }
const char *playing_title(void) { return s.title; }
bool playing_is_song(void) { return s.is_song && s.phase != PLAYING_NONE; }
bool playing_needs_wifi(void) { return s.phase != PLAYING_NONE && s.phase != PLAYING_PAUSED; }

static void phase(playing_t p, uint32_t now_ms) {
  s.phase = p;
  s.since_ms = now_ms;
  mood_player_music(&app.mood, p == PLAYING_ON, now_ms);
}

static uint32_t place_ms(void) {  // in the song
  return s.is_song ? s.from_ms + (s.phase == PLAYING_ON ? speaker_music_ms() : 0) : 0;
}

static const char *s_why;  // it failed

static void tell(const char *what) {
  if (!s.id[0]) return;
  cJSON *m = cJSON_CreateObject();
  cJSON_AddStringToObject(m, "type", "music.event");
  cJSON_AddStringToObject(m, "name", what);
  cJSON_AddStringToObject(m, "track_id", s.id);
  cJSON_AddNumberToObject(m, "at", place_ms() / 1000);
  if (s_why && !strcmp(what, "failed")) cJSON_AddStringToObject(m, "why", s_why);
  talking_tell(m);
}

static void over(uint32_t now_ms) {
  ESP_LOGI(TAG, "over");
  music_stop();
  free(s.url);
  s.url = NULL;
  s.id[0] = s.title[0] = 0;
  phase(PLAYING_NONE, now_ms);
  if (app.page == PAGE_MUSIC) view_go_to(PAGE_FACE, now_ms);
}

static void open_soon(uint32_t now_ms) {
  s.asked = false;
  phase(PLAYING_OPENING, now_ms);
}

static mood_t style_face(const char *style) {
  static const char *const NAMES[] = {"pop", "dance", "hiphop", "rock", "lofi", "romantic", "sad", "focus"};
  for (int i = 0; i < 8; i++) {
    if (!strcmp(style, NAMES[i])) return (mood_t)(MOOD_POP + i);
  }
  return MOOD_VIBING;  // not sure
}

bool playing_start(const char *id, const char *title, const char *url, const char *style, bool is_song, uint32_t now_ms) {
  const size_t length = strlen(url);
  if (length >= URL_MAX || (strncmp(url, "http://", 7) && strncmp(url, "https://", 8) && strncmp(url, "youtube:", 8))) return false;
  if (!id[0] || strlen(id) >= sizeof(s.id)) return false;
  char *copy = strdup(url);
  if (!copy) return false;
  music_stop();
  free(s.url);
  s.url = copy;
  strcpy(s.id, id);
  size_t n = 0;
  for (; *title && n + 1 < sizeof(s.title); title++) {
    if (*title >= ' ' && *title <= '~') s.title[n++] = *title;  // what the screen has letters for
  }
  s.title[n] = 0;
  if (!n) strcpy(s.title, "Music");
  s.is_new = talking() || s.phase == PLAYING_NONE;
  s.is_song = is_song;
  s.from_ms = 0;
  open_soon(now_ms);
  mood_player_style(&app.mood, style_face(style));
  return true;
}

// A pause closes the link, and going on opens it again: a station where it is
// by then, a song where you left it.
bool playing_pause(uint32_t now_ms) {
  if (s.phase == PLAYING_NONE) return false;
  if (s.phase == PLAYING_PAUSED) return true;
  s.from_ms = place_ms();
  music_stop();
  phase(PLAYING_PAUSED, now_ms);
  tell("paused");
  ESP_LOGI(TAG, "paused");
  return true;
}

bool playing_resume(uint32_t now_ms) {
  if (s.phase == PLAYING_PAUSED) open_soon(now_ms);
  return s.phase != PLAYING_NONE;
}

bool playing_stop(uint32_t now_ms) {
  if (s.phase == PLAYING_NONE) return false;
  tell("paused");  // it did not end by itself, so nothing should follow
  over(now_ms);
  return true;
}

static void lost(uint32_t now_ms) {
  s.from_ms = place_ms();
  const char *why = music_why();
  s_why = !s.is_song ? NULL : why ? why : "slow";
  music_stop();
  if (!wifi_joined()) {
    ESP_LOGW(TAG, "waiting for Wi-Fi");
    open_soon(now_ms);
    return;
  }
  ESP_LOGW(TAG, "failed: %s", s_why ? s_why : "");
  phase(PLAYING_LOST, now_ms);
  tell("failed");
}

void playing_tick(uint32_t now_ms) {
  if (s.phase == PLAYING_NONE) return;
  const bool able = app.settings.listen == LISTEN_TALK && app.set_page != SET_WIFI && wifi_time_status().state != WIFI_TIME_SETUP;
  if (!able) {
    playing_stop(now_ms);
    return;
  }
  if (alarm_is_ringing() && s.phase != PLAYING_PAUSED) playing_pause(now_ms);

  const uint32_t age = now_ms - s.since_ms;
  const music_state_t state = music_state();
  const bool gone = state == MUSIC_FAILED || state == MUSIC_ENDED;
  switch (s.phase) {
    case PLAYING_OPENING:
      if (!s.asked) {
        if (wifi_joined()) {
          s.asked = true;
          s.since_ms = now_ms;
          static char url[URL_MAX + 16];
          snprintf(url, sizeof(url), s.from_ms ? "%s&at=%lu" : "%s", s.url, (unsigned long)(s.from_ms / 1000));
          if (!music_play(url)) lost(now_ms);
        } else if (age > WIFI_MS) {
          over(now_ms);
        }
      } else if (state == MUSIC_PLAYING && speaker_music_flowing()) {
        ESP_LOGI(TAG, "on after %lums", (unsigned long)age);
        phase(PLAYING_ON, now_ms);
        if (s.is_new) {  // the screen goes where it happens
          s.is_new = false;
          if (app.alarm_page != ALARM_PAGE_NONE) alarms_open(ALARM_PAGE_NONE, now_ms);
          if (app.page != PAGE_MUSIC) view_go_to(PAGE_MUSIC, now_ms);
        }
        s.heard_ms = s.beat_ms = now_ms;
        tell("started");
      } else if (gone || age > (s.is_song ? SONG_OPEN_MS : OPEN_MS)) {
        lost(now_ms);
      }
      break;
    case PLAYING_ON:
      if (speaker_music_flowing()) s.heard_ms = now_ms;
      if (s.is_song && state == MUSIC_ENDED) {
        if (speaker_music_flowing()) break;  // the last seconds
        tell("ended");
        music_stop();
        phase(PLAYING_LOST, now_ms);
      } else if (gone || now_ms - s.heard_ms > SILENT_MS) {
        lost(now_ms);
      } else if (now_ms - s.beat_ms >= BEAT_EVERY_MS) {
        s.beat_ms = now_ms;
        float beat, ago;
        if (speaker_music_beat(&beat, &ago)) mood_player_beat(&app.mood, beat, ago);
      }
      break;
    case PLAYING_LOST:
      if (age > OTHER_MS) over(now_ms);
      break;
    default: break;
  }
}

void playing_tap(uint32_t now_ms) {
  if (s.phase == PLAYING_PAUSED) playing_resume(now_ms);
  else playing_pause(now_ms);
}
