#include "board/battery.h"

#include <stddef.h>
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_adc/adc_oneshot.h"

// GPIO 18. Only listen to it, and leave GPIO 3 alone: with the pull-ups and
// pull-downs of the two turned on, Luca switched itself off.
#define UNIT ADC_UNIT_2
#define CHANNEL ADC_CHANNEL_7
#define READS 16

int board_supply_mv(void) {
  static adc_oneshot_unit_handle_t unit;
  static adc_cali_handle_t cali;
  if (!cali) {
    const adc_oneshot_unit_init_cfg_t u = {.unit_id = UNIT};
    const adc_oneshot_chan_cfg_t c = {.atten = ADC_ATTEN_DB_12, .bitwidth = ADC_BITWIDTH_12};
    const adc_cali_curve_fitting_config_t k = {.unit_id = UNIT, .chan = CHANNEL, .atten = c.atten, .bitwidth = c.bitwidth};
    if (!unit && adc_oneshot_new_unit(&u, &unit) != ESP_OK) return 0;
    if (adc_oneshot_config_channel(unit, CHANNEL, &c) != ESP_OK) return 0;
    if (adc_cali_create_scheme_curve_fitting(&k, &cali) != ESP_OK) return 0;
  }
  int sum = 0, n = 0;
  for (int i = 0; i < READS; i++) {
    int mv;
    if (adc_oneshot_get_calibrated_result(unit, cali, CHANNEL, &mv) != ESP_OK) continue;
    sum += mv;
    n++;
  }
  return n >= READS / 2 ? sum / n : 0;
}
