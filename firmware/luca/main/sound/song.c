// Two tasks. One fetches: it asks YouTube where the song is, then gets it bit
// by bit, well ahead of what you hear. The other turns it into sound.
#include "sound/song.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "board/audio_bus.h"
#include "board/speaker.h"
#include "esp_aac_dec.h"
#include "esp_ae_rate_cvt.h"
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/idf_additions.h"
#include "freertos/semphr.h"
#include "freertos/stream_buffer.h"
#include "freertos/task.h"
#include "sound/song_parts.h"

static const char *TAG = "luca-song";

// What YouTube is asked as. When songs stop working, look here first: yt-dlp
// keeps the newest numbers, under "visionos".
#define USER_AGENT "Mozilla/5.0 (Macintosh; Intel Mac OS X 15_7_3) AppleWebKit/605.1.15 (KHTML, like Gecko) Version/26.0 Safari/605.1.15"
#define CLIENT \
  "\"clientName\":\"VISIONOS\",\"clientVersion\":\"1.02\",\"deviceMake\":\"Apple\",\"deviceModel\":\"RealityDevice17,1\"," \
  "\"osName\":\"visionOS\",\"osVersion\":\"26.5.23O471\",\"userAgent\":\"" USER_AGENT "\""

#define WORK_BYTES (192 * 1024)   // the answer about a song is some 65 KB
#define AHEAD_BYTES (256 * 1024)  // about 40s
#define PIECE_BYTES 100000        // asked for once there is room, so no link hangs around half read
#define TALK_BYTES 32768          // some 5s: all it gets while you talk, or Luca's voice comes too late
#define FRAMES 1024               // in one part of the file; 10s have 215 or 430
#define FRAME_BYTES 0x2000
#define PCM_BYTES 8192            // 2048 samples, stereo
#define OUT_BYTES (PCM_BYTES * 2)  // the lowest rate, 22 kHz, comes in halves of it
#define TRIES 8                   // without a single byte in between

typedef struct {
  char id[SONG_ID + 1];
  uint32_t from_ms;
  void (*says)(music_state_t);
  volatile bool quit, fetched, failed;
  StreamBufferHandle_t ahead;  // frames, each with an ADTS header
  SemaphoreHandle_t gone;      // given by each task when it is done
  TaskHandle_t fetcher, player;
  // the fetcher's
  esp_http_client_handle_t web;
  char url[2048];
  uint32_t size, at, piece_end;
  int tries;
  uint16_t sizes[FRAMES];
  uint8_t frame[FRAME_BYTES];
  uint8_t work[WORK_BYTES];
  // Its own memory: in ESP-IDF 5.5.2, vStreamBufferDeleteWithCaps() frees it twice.
  StaticStreamBuffer_t ahead_itself;
  uint8_t ahead_bytes[AHEAD_BYTES];
  // the player's
  uint8_t coded[FRAME_BYTES], pcm[PCM_BYTES], out[OUT_BYTES];
} song_t;

static song_t *s;
static const char *volatile s_why;
static char *s_visitor;  // YouTube's name for this visit; lasts from song to song
#define VISITOR_BYTES 600

// Buffers over 4 KB go to the big memory: the wake word needs the small one.
static esp_http_client_handle_t web_open(const char *url) {
  const esp_http_client_config_t c = {.url = url,
                                      .crt_bundle_attach = esp_crt_bundle_attach,
                                      .user_agent = USER_AGENT,
                                      .timeout_ms = 5000,
                                      .buffer_size = 8192,
                                      .buffer_size_tx = 8192,
                                      .keep_alive_enable = true};
  return esp_http_client_init(&c);
}

static void web_close(void) {
  if (s->web) esp_http_client_cleanup(s->web);
  s->web = NULL;
  s->piece_end = s->at;
}

// Asks one of YouTube's own addresses; the answer ends up in `work`.
static int post(esp_http_client_handle_t web, const char *what, const char *more) {
  char url[72], *work = (char *)s->work;
  snprintf(url, sizeof(url), "https://www.youtube.com/youtubei/v1/%s?prettyPrint=false", what);
  const int length = snprintf(work, WORK_BYTES, "{\"context\":{\"client\":{" CLIENT ",\"visitorData\":\"%s\"}}%s}", s_visitor, more);
  esp_http_client_set_url(web, url);
  esp_http_client_set_method(web, HTTP_METHOD_POST);
  esp_http_client_set_header(web, "Content-Type", "application/json");
  if (s_visitor[0]) esp_http_client_set_header(web, "X-Goog-Visitor-Id", s_visitor);
  int n = 0, got;
  if (esp_http_client_open(web, length) == ESP_OK && esp_http_client_write(web, work, length) == length && esp_http_client_fetch_headers(web) >= 0) {
    while (!s->quit && n < WORK_BYTES - 1 && (got = esp_http_client_read(web, work + n, WORK_BYTES - 1 - n)) > 0) n += got;
  }
  work[n] = 0;
  return n;
}

// YouTube only answers those it has given a name for their visit.
static bool new_visitor(esp_http_client_handle_t web) {
  static const char KEY[] = "\"visitorData\":\"";
  s_visitor[0] = 0;
  post(web, "visitor_id", "");
  const char *v = strstr((char *)s->work, KEY);
  const char *end = v ? strchr(v += sizeof(KEY) - 1, '"') : NULL;
  if (!end || end - v >= VISITOR_BYTES || memchr(v, '\\', end - v)) {
    s_why = "network";
    return false;
  }
  memcpy(s_visitor, v, end - v);
  s_visitor[end - v] = 0;
  return true;
}

static bool ask(esp_http_client_handle_t web) {
  char more[80];
  snprintf(more, sizeof(more), ",\"videoId\":\"%s\",\"contentCheckOk\":true,\"racyCheckOk\":true", s->id);
  const int n = post(web, "player", more);
  const char *answer = (const char *)s->work;
  if (song_address(answer, s->url, sizeof(s->url), &s->size)) return true;
  const bool robot = strstr(answer, "LOGIN_REQUIRED");
  s_why = robot ? "robot" : strstr(answer, "playabilityStatus") ? "unavailable" : "network";
  if (!s->quit) ESP_LOGW(TAG, "no address (%d bytes%s)", n, robot ? ", taken for a robot" : "");
  return false;
}

static bool look_up(bool fresh) {
  esp_http_client_handle_t web = web_open("https://www.youtube.com/");
  if (!web) return false;
  const bool found = (!fresh && s_visitor[0] && ask(web)) || (!s->quit && new_visitor(web) && ask(web));
  esp_http_client_cleanup(web);
  return found;
}

// Opens the next piece, once there is room for it.
static bool next_piece(void) {
  const uint32_t left = s->size - s->at, first = s->from_ms && !s->at ? 4096 : speaker_music_held() ? TALK_BYTES : PIECE_BYTES;
  const uint32_t want = left < first ? left : first;
  while (!s->quit && (xStreamBufferSpacesAvailable(s->ahead) < want + want / 8 ||
                      (speaker_music_held() && xStreamBufferBytesAvailable(s->ahead) >= TALK_BYTES / 4))) {
    vTaskDelay(pdMS_TO_TICKS(100));
  }
  while (!s->quit && s->tries++ < TRIES) {
    if (!s->web) s->web = web_open(s->url);
    if (!s->web) return false;
    char range[40];
    snprintf(range, sizeof(range), "bytes=%lu-%lu", (unsigned long)s->at, (unsigned long)(s->at + want - 1));
    esp_http_client_set_header(s->web, "Range", range);
    int code = 0;
    if (esp_http_client_open(s->web, 0) == ESP_OK && esp_http_client_fetch_headers(s->web) >= 0) code = esp_http_client_get_status_code(s->web);
    if (code == 206) {
      s->piece_end = s->at + want;
      return true;
    }
    web_close();
    if (code) {  // no longer welcome with this link; a new one goes on from here
      ESP_LOGW(TAG, "refused (%d) at %lu", code, (unsigned long)s->at);
      const uint32_t was = s->size;
      s_why = "refused";
      if (!look_up(true) || s->size != was) return false;
    } else {
      vTaskDelay(pdMS_TO_TICKS(300 * s->tries));
    }
  }
  return false;
}

static bool take(uint8_t *to, uint32_t n) {  // NULL: past it
  static EXT_RAM_BSS_ATTR uint8_t nowhere[1024];
  while (n) {
    if (s->quit || s->at >= s->size || (s->at >= s->piece_end && !next_piece())) return false;
    uint32_t want = to || n < sizeof(nowhere) ? n : sizeof(nowhere);
    if (want > s->piece_end - s->at) want = s->piece_end - s->at;
    const int got = esp_http_client_read(s->web, (char *)(to ? to : nowhere), want);
    if (got <= 0) {
      ESP_LOGW(TAG, "cut off at %lu", (unsigned long)s->at);
      web_close();
      continue;
    }
    s->tries = 0;
    s->at += got;
    n -= got;
    if (to) to += got;
  }
  return true;
}

static bool hand_over(const uint8_t *data, size_t n) {
  while (n && !s->quit) {
    const size_t sent = xStreamBufferSend(s->ahead, data, n, pdMS_TO_TICKS(100));
    data += sent;
    n -= sent;
  }
  return !n;
}

static bool fetch(void) {
  if (!look_up(false)) return false;
  song_sound_t sound = {0};
  int count = 0;
  uint32_t skip = 0;  // frames
  while (s->at < s->size) {
    uint8_t head[8];
    if (!take(head, 8)) return false;
    uint32_t n = (uint32_t)head[0] << 24 | (uint32_t)head[1] << 16 | (uint32_t)head[2] << 8 | head[3];
    if (n < 8) return false;
    n -= 8;
    const char *name = (const char *)head + 4;
    const bool moov = !memcmp(name, "moov", 4), sidx = !memcmp(name, "sidx", 4), moof = !memcmp(name, "moof", 4);
    if (moov || moof || (sidx && s->from_ms)) {
      if (n > WORK_BYTES || !take(s->work, n)) return false;
      if (moov && !song_sound(s->work, n, &sound)) return false;
      if (moof && (count = song_frames(s->work, n, s->sizes, FRAMES)) < 0) return false;
      uint32_t bytes, left_ms;
      if (sidx && sound.channels && song_seek(s->work, n, s->from_ms, &bytes, &left_ms) && bytes < s->size - s->at) {
        skip = (uint32_t)((uint64_t)left_ms * 1000 / song_frame_us(&sound));
        s->at += bytes;
        web_close();
      }
    } else if (!memcmp(name, "mdat", 4)) {
      if (!sound.channels) return false;
      for (int i = 0; i < count; i++) {
        const uint32_t size = s->sizes[i];
        if (size > n || !take(s->frame + ADTS_HEAD, size)) return false;
        n -= size;
        if (skip) {
          skip--;
          continue;
        }
        song_adts(&sound, size, s->frame);
        if (!hand_over(s->frame, size + ADTS_HEAD)) return false;
      }
      count = 0;
      if (n && !take(NULL, n)) return false;
    } else if (n && !take(NULL, n)) {
      return false;
    }
  }
  return true;
}

static void fetcher_task(void *arg) {
  (void)arg;
  s->failed = !fetch();
  web_close();
  s->fetched = true;
  if (!s->quit) ESP_LOGI(TAG, "%s, %lu of %lu bytes", s->failed ? "gave up" : "all here", (unsigned long)s->at, (unsigned long)s->size);
  xSemaphoreGive(s->gone);
  vTaskSuspend(NULL);  // song_close() takes it from here
}

static bool receive(uint8_t *to, size_t n) {
  while (n && !s->quit) {
    const bool last = s->fetched;  // before looking, or its last words are missed
    const size_t got = xStreamBufferReceive(s->ahead, to, n, last ? 0 : pdMS_TO_TICKS(100));
    if (!got && last) return false;
    to += got;
    n -= got;
  }
  return !n;
}

static void play(void) {
  esp_aac_dec_cfg_t c = ESP_AAC_DEC_CONFIG_DEFAULT();
  c.aac_plus_enable = true;
  void *decoder = NULL;
  esp_ae_rate_cvt_handle_t rate = NULL;
  int bad = 0;
  bool sounding = false;
  while (receive(s->coded, ADTS_HEAD)) {
    const size_t n = (s->coded[3] & 3) << 11 | s->coded[4] << 3 | s->coded[5] >> 5;
    if (!receive(s->coded + ADTS_HEAD, n - ADTS_HEAD)) break;
    // Only now: while the song is being looked up, that needs the memory.
    if (!decoder && esp_aac_dec_open(&c, sizeof(c), &decoder) != ESP_AUDIO_ERR_OK) {
      ESP_LOGE(TAG, "no memory for the decoder");
      s->failed = true;
      break;
    }
    esp_audio_dec_in_raw_t in = {.buffer = s->coded, .len = n};
    esp_audio_dec_out_frame_t got = {.buffer = s->pcm, .len = PCM_BYTES};
    esp_audio_dec_info_t info = {0};
    const int answer = esp_aac_dec_decode(decoder, &in, &got, &info);
    if (answer != ESP_AUDIO_ERR_OK) {
      if (bad++ < 3) ESP_LOGW(TAG, "bad frame (%d)", answer);
      if (bad < 50) continue;
      s->failed = true;
      break;
    }
    if (!got.decoded_size) continue;
    if (!rate) {
      esp_ae_rate_cvt_cfg_t r = {.src_rate = info.sample_rate, .dest_rate = AUDIO_RATE, .channel = 2, .bits_per_sample = 16, .complexity = 2, .perf_type = ESP_AE_RATE_CVT_PERF_TYPE_MEMORY};
      if (info.channel != 2 || esp_ae_rate_cvt_open(&r, &rate) != ESP_AE_ERR_OK) {
        ESP_LOGE(TAG, "no use for %lu Hz, %d channels", (unsigned long)info.sample_rate, info.channel);
        s->failed = true;
        break;
      }
    }
    uint32_t pairs = OUT_BYTES / 4;
    if (esp_ae_rate_cvt_process(rate, s->pcm, got.decoded_size / 4, s->out, &pairs) != ESP_AE_ERR_OK) continue;
    if (!speaker_music_write((const int16_t *)s->out, pairs * 4)) break;
    if (!sounding && !s->quit) s->says(MUSIC_PLAYING);
    sounding = true;
  }
  if (rate) esp_ae_rate_cvt_close(rate);
  if (decoder) esp_aac_dec_close(decoder);
}

static void player_task(void *arg) {
  (void)arg;
  play();
  if (!s->quit) {
    const bool failed = s->failed;
    s->quit = true;  // the fetcher may still be at it
    while (!s->fetched) vTaskDelay(pdMS_TO_TICKS(50));  // so nobody has a link open once this is said
    speaker_music_end();
    s->says(failed ? MUSIC_FAILED : MUSIC_ENDED);
  }
  xSemaphoreGive(s->gone);
  vTaskSuspend(NULL);
}

const char *song_why(void) { return s_why; }

bool song_open(const char *id, uint32_t from_ms, void (*says)(music_state_t)) {
  song_close();
  s_why = NULL;
  if (!s_visitor && !(s_visitor = heap_caps_calloc(1, VISITOR_BYTES, MALLOC_CAP_SPIRAM))) return false;
  if (!(s = heap_caps_calloc(1, sizeof(*s), MALLOC_CAP_SPIRAM))) return false;
  strlcpy(s->id, id, sizeof(s->id));
  s->from_ms = from_ms;
  s->says = says;
  s->ahead = xStreamBufferCreateStatic(AHEAD_BYTES, 1, s->ahead_bytes, &s->ahead_itself);
  s->gone = xSemaphoreCreateCounting(2, 0);
  if (s->ahead && s->gone) {
    // Below the wake word and the main loop, like the player for stations.
    if (xTaskCreatePinnedToCoreWithCaps(fetcher_task, "song-get", 10240, NULL, 2, &s->fetcher, 0, MALLOC_CAP_SPIRAM) != pdPASS) s->fetcher = NULL;
    if (s->fetcher && xTaskCreatePinnedToCoreWithCaps(player_task, "song-play", 6144, NULL, 3, &s->player, 1, MALLOC_CAP_SPIRAM) != pdPASS) s->player = NULL;
  }
  if (s->player) return true;
  ESP_LOGE(TAG, "could not start");
  song_close();
  return false;
}

void song_close(void) {
  if (!s) return;
  s->quit = true;
  if (s->fetcher) xSemaphoreTake(s->gone, portMAX_DELAY);
  if (s->player) xSemaphoreTake(s->gone, portMAX_DELAY);
  if (s->fetcher) vTaskDeleteWithCaps(s->fetcher);
  if (s->player) vTaskDeleteWithCaps(s->player);
  if (s->ahead) vStreamBufferDelete(s->ahead);
  if (s->gone) vSemaphoreDelete(s->gone);
  heap_caps_free(s);
  s = NULL;
}
