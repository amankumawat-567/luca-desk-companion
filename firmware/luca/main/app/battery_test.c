// LUCA_SELFTEST=13: does anything Luca can measure change as the battery runs out?
//
// The board has no battery pin that we know of, but near the end the 3.3 V
// supply should fall. GPIO 18 is held high from outside, so it may fall with it;
// GPIO 3 sits low. Both are only listened to. Never turn on their pulls: with
// the pull-up on, GPIO 3 went to 0.58 V and Luca switched itself off.
//
// Luca works as always, but stays awake at full brightness. Every 10 seconds,
// cable in or out, a line goes into the "battery" partition. Lines are only
// ever added, so switching off, charging or pulling the cable again loses
// nothing; after about 90 hours the oldest make room. battery_log.py reads it.
#if defined(LUCA_SELFTEST) && LUCA_SELFTEST == 13

#include "app/app.h"

#include <string.h>
#include <time.h>
#include "board/battery.h"
#include "board/buttons.h"
#include "board/display.h"
#include "board/speaker.h"
#include "driver/gpio.h"
#include "driver/temperature_sensor.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_log.h"
#include "esp_partition.h"
#include "esp_rom_crc.h"
#include "esp_system.h"
#include "sound/music.h"

static const char *TAG = "luca-battery";

#define SAMPLE_MS 10000
#define READS 64
#define SECTOR 4096

enum { ADC1_PIN = 0, ADC2_PIN, PINS };
static const struct {
  gpio_num_t pin;
  adc_unit_t unit;
  adc_channel_t ch;
} AT[PINS] = {{GPIO_NUM_3, ADC_UNIT_1, ADC_CHANNEL_2}, {GPIO_NUM_18, ADC_UNIT_2, ADC_CHANNEL_7}};

enum { ON_COMPUTER = 1, MUSIC = 2, SPEAKING = 4 };

// battery_log.py reads this layout too.
typedef struct {
  uint32_t number;     // counts up over all starts, from 1
  uint32_t clock;      // Unix time, before 2024 when the clock isn't set
  uint32_t uptime_s;
  uint16_t starts;     // which start of Luca this belongs to
  uint16_t mv[PINS];   // at the pin, 0 where there was no reading (Wi-Fi shares ADC2)
  int16_t chip_c10;    // the chip's temperature, in tenths of a degree
  uint8_t flags;
  uint8_t reset;       // why it started: esp_reset_reason_t
  uint8_t spare[6];
  uint32_t crc;        // of everything before it
} line_t;
_Static_assert(sizeof(line_t) == 32, "lines must fill a sector exactly");

static const esp_partition_t *s_part;
static line_t s_last;
static uint32_t s_at;  // where the next line goes

static bool good(const line_t *l) {
  return l->number && l->number != UINT32_MAX && l->crc == esp_rom_crc32_le(0, (const uint8_t *)l, offsetof(line_t, crc));
}

// Finds the newest line, and carries on after it.
static bool log_open(void) {
  s_part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "battery");
  if (!s_part) return false;
  static line_t some[16];
  for (uint32_t at = 0; at < s_part->size; at += sizeof(some)) {
    if (esp_partition_read(s_part, at, some, sizeof(some)) != ESP_OK) return false;
    for (int i = 0; i < 16; i++) {
      if (!good(&some[i]) || some[i].number <= s_last.number) continue;
      s_last = some[i];
      s_at = (at + (i + 1) * sizeof(line_t)) % s_part->size;
    }
  }
  s_last.starts++;
  // Something other than a line follows, such as one cut short by the power
  // going: leave the rest of that sector alone.
  if (s_at % SECTOR) {
    line_t next;
    if (esp_partition_read(s_part, s_at, &next, sizeof(next)) != ESP_OK) return false;
    const uint8_t *b = (const uint8_t *)&next;
    for (size_t i = 0; i < sizeof(next); i++) {
      if (b[i] == 0xFF) continue;
      s_at = (s_at / SECTOR + 1) * SECTOR % s_part->size;
      break;
    }
  }
  return true;
}

static esp_err_t log_add(line_t *l) {
  if (s_at % SECTOR == 0) {
    const esp_err_t err = esp_partition_erase_range(s_part, s_at, SECTOR);
    if (err != ESP_OK) return err;
  }
  l->crc = esp_rom_crc32_le(0, (const uint8_t *)l, offsetof(line_t, crc));
  const esp_err_t err = esp_partition_write(s_part, s_at, l, sizeof(*l));
  s_at = (s_at + sizeof(*l)) % s_part->size;
  return err;
}

static uint16_t measure(int i) {
  if (i == ADC2_PIN) return (uint16_t)board_supply_mv();  // it has that converter
  static adc_oneshot_unit_handle_t unit[PINS];
  static adc_cali_handle_t cali[PINS];
  if (!unit[i]) {
    const adc_oneshot_unit_init_cfg_t u = {.unit_id = AT[i].unit};
    if (adc_oneshot_new_unit(&u, &unit[i]) != ESP_OK) return 0;
    const adc_oneshot_chan_cfg_t c = {.atten = ADC_ATTEN_DB_12, .bitwidth = ADC_BITWIDTH_12};
    adc_oneshot_config_channel(unit[i], AT[i].ch, &c);
    const adc_cali_curve_fitting_config_t k = {.unit_id = AT[i].unit, .chan = AT[i].ch, .atten = c.atten, .bitwidth = c.bitwidth};
    if (adc_cali_create_scheme_curve_fitting(&k, &cali[i]) != ESP_OK) cali[i] = NULL;
  }
  if (!cali[i]) return 0;
  int sum = 0, n = 0;
  for (int r = 0; r < READS; r++) {
    int mv;
    if (adc_oneshot_get_calibrated_result(unit[i], cali[i], AT[i].ch, &mv) != ESP_OK) continue;
    sum += mv;
    n++;
  }
  return n >= READS / 2 ? (uint16_t)(sum / n) : 0;
}

static int16_t chip_c10(void) {
  static temperature_sensor_handle_t sensor;
  if (!sensor) {
    const temperature_sensor_config_t c = TEMPERATURE_SENSOR_CONFIG_DEFAULT(10, 80);
    if (temperature_sensor_install(&c, &sensor) != ESP_OK) return 0;
    temperature_sensor_enable(sensor);
  }
  float c = 0;
  return temperature_sensor_get_celsius(sensor, &c) == ESP_OK ? (int16_t)(c * 10) : 0;
}

void battery_test_tick(uint32_t now_ms) {
  static uint32_t next_ms = SAMPLE_MS;
  static bool tried;

  if (app.settings.brightness != BRIGHTNESS_MAX) {  // the same load all the way; not saved
    app.settings.brightness = BRIGHTNESS_MAX;
    backlight_set(BRIGHTNESS_MAX, 0);
  }
  mood_player_stay_awake(&app.mood, now_ms);
  if (now_ms < next_ms) return;
  next_ms = now_ms + SAMPLE_MS;

  if (!tried) {
    tried = true;
    if (!log_open()) {
      s_part = NULL;
      ESP_LOGE(TAG, "no place to keep the log");
    }
  }
  if (!s_part) return;

  line_t l = {
      .number = s_last.number + 1,
      .clock = (uint32_t)time(NULL),
      .uptime_s = now_ms / 1000,
      .starts = s_last.starts,
      .chip_c10 = chip_c10(),
      .flags = (board_on_computer() ? ON_COMPUTER : 0) | (music_active() ? MUSIC : 0) |
               (speaker_voice_playing() ? SPEAKING : 0),
      .reset = (uint8_t)esp_reset_reason(),
  };
  for (int i = 0; i < PINS; i++) l.mv[i] = measure(i);
  const uint32_t at = s_at;
  const esp_err_t err = log_add(&l);
  s_last = l;
  ESP_LOGI(TAG, "line %lu at %lu: start=%u gpio3=%u gpio18=%u mV chip=%d.%d flags=%u %s", (unsigned long)l.number,
           (unsigned long)at, l.starts, l.mv[ADC1_PIN], l.mv[ADC2_PIN], l.chip_c10 / 10, l.chip_c10 % 10, l.flags,
           esp_err_to_name(err));
}

#endif
