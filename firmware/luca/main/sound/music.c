#include "sound/music.h"

#include <stddef.h>
#include "board/audio_bus.h"
#include "board/speaker.h"
#include "esp_audio_dec_default.h"
#include "esp_audio_render.h"
#include "esp_extractor_defaults.h"
#include "esp_gmf_bit_cvt.h"
#include "esp_gmf_ch_cvt.h"
#include "esp_gmf_pool.h"
#include "esp_gmf_rate_cvt.h"
#include "esp_log.h"
#include "esp_player.h"
#include "esp_player_advance.h"
#include "media_lib_adapter.h"

static const char *TAG = "luca-music";

static esp_player_handle_t s_player;
static volatile bool s_active;
static volatile uint32_t s_started;

bool music_active(void) { return s_active; }
uint32_t music_started(void) { return s_started; }

static int write_out(uint8_t *pcm, uint32_t bytes, void *ctx) {
  (void)ctx;
  speaker_music_write((const int16_t *)pcm, bytes);
  return 0;
}

static esp_player_err_t on_event(esp_player_event_msg_t *e, void *ctx) {
  (void)ctx;
  switch (e->event_type) {
    case ESP_PLAYER_EVENT_PLAYED:
      s_started++;
      ESP_LOGI(TAG, "playing");
      break;
    case ESP_PLAYER_EVENT_BUFFERING: ESP_LOGW(TAG, "waiting for the network"); break;
    case ESP_PLAYER_EVENT_ERROR:
      speaker_music_end();
      ESP_LOGW(TAG, "failed (%d)", e->data ? (int)*(esp_player_error_source_t *)e->data : -1);
      s_active = false;
      break;
    case ESP_PLAYER_EVENT_FINISHED:
    case ESP_PLAYER_EVENT_STOPPED:
      speaker_music_end();
      ESP_LOGI(TAG, "ended");
      s_active = false;
      break;
    default: break;
  }
  return ESP_PLAYER_ERR_OK;
}

// The player turns whatever it finds into what the audio bus runs at.
static bool start(void) {
  if (s_player) return true;
  media_lib_add_default_adapter();
  esp_extractor_register_default();
  esp_audio_dec_register_default();

  esp_gmf_pool_handle_t pool = NULL;
  if (esp_gmf_pool_init(&pool) != ESP_GMF_ERR_OK) return false;
  esp_gmf_element_handle_t e = NULL;
  esp_ae_ch_cvt_cfg_t ch = DEFAULT_ESP_GMF_CH_CVT_CONFIG();
  if (esp_gmf_ch_cvt_init(&ch, &e) == ESP_GMF_ERR_OK) esp_gmf_pool_register_element(pool, e, NULL);
  esp_ae_bit_cvt_cfg_t bit = DEFAULT_ESP_GMF_BIT_CVT_CONFIG();
  if (esp_gmf_bit_cvt_init(&bit, &e) == ESP_GMF_ERR_OK) esp_gmf_pool_register_element(pool, e, NULL);
  esp_ae_rate_cvt_cfg_t rate = DEFAULT_ESP_GMF_RATE_CVT_CONFIG();
  rate.complexity = 2;
  if (esp_gmf_rate_cvt_init(&rate, &e) == ESP_GMF_ERR_OK) esp_gmf_pool_register_element(pool, e, NULL);

  esp_audio_render_cfg_t cfg = {
      .max_stream_num = 1,
      .out_writer = write_out,
      .out_sample_info = {.sample_rate = AUDIO_RATE, .bits_per_sample = 16, .channel = 2},
      .pool = pool,
      .process_period = 20};
  esp_audio_render_handle_t render = NULL;
  esp_audio_render_stream_handle_t stream = NULL;
  if (esp_audio_render_create(&cfg, &render) != ESP_AUDIO_RENDER_ERR_OK ||
      esp_audio_render_stream_get(render, ESP_AUDIO_RENDER_STREAM_ID(0), &stream) != ESP_AUDIO_RENDER_ERR_OK) {
    return false;
  }
  esp_player_config_t pc = ESP_PLAYER_CONFIG_DEFAULT();
  pc.audio_render_hd = stream;
  if (esp_player_init(&pc, &s_player) != ESP_PLAYER_ERR_OK) {
    s_player = NULL;
    return false;
  }
  esp_player_set_event_cb(s_player, on_event, NULL);
  // Opening a song keeps a core busy for a quarter of a second. Below the wake
  // word, and away from the main loop, nobody notices.
  esp_player_task_config_t tasks = {
      .extractor = {.stack = 5120, .prio = 3, .core = 0, .stack_in_ext = true},
      .audio_decoder = {.stack = 5120, .prio = 3, .core = 1, .stack_in_ext = true},
      .audio_render = {.stack = 5120, .prio = 3, .core = 1, .stack_in_ext = true}};
  if (esp_player_set_task_config(s_player, &tasks) != ESP_PLAYER_ERR_OK) ESP_LOGW(TAG, "tasks left as they were");
  return true;
}

bool music_play(const char *url) {
  if (!start()) {
    ESP_LOGE(TAG, "could not start");
    return false;
  }
  if (s_active) music_stop();
  const esp_player_data_src_t src = {.url = url, .av_mask = ESP_PLAYER_MASK_AUDIO};
  if (!speaker_music(true)) {
    ESP_LOGW(TAG, "there is no speaker");
    return false;
  }
  s_active = true;
  if (esp_player_set_data_src(s_player, &src) == ESP_PLAYER_ERR_OK && esp_player_run(s_player) == ESP_PLAYER_ERR_OK) return true;
  ESP_LOGW(TAG, "could not open the link");
  speaker_music(false);
  return s_active = false;
}

void music_stop(void) {
  speaker_music(false);  // first, so nothing waits for room in the buffer
  if (s_player) esp_player_stop(s_player);
  s_active = false;
}
