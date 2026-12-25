#include "board/buttons.h"

#include "board/pins.h"
#include "driver/gpio.h"
#include "driver/usb_serial_jtag.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "input/power_button.h"

void buttons_init(void) {
  gpio_config_t off = {.pin_bit_mask = (1ULL << PIN_POWER_OFF), .mode = GPIO_MODE_OUTPUT};
  gpio_config(&off);
  gpio_set_level(PIN_POWER_OFF, 0);  // stay on

  gpio_config_t vol = {.pin_bit_mask = (1ULL << PIN_VOLUME_DOWN) | (1ULL << PIN_VOLUME_UP),
                       .mode = GPIO_MODE_INPUT, .pull_up_en = GPIO_PULLUP_ENABLE};
  gpio_config(&vol);
  gpio_config_t pwr = {.pin_bit_mask = (1ULL << PIN_POWER_KEY), .mode = GPIO_MODE_INPUT};
  gpio_config(&pwr);
}

// The chip calls the computer gone after a single late signal, which would
// make Luca hang up and connect again. So it has to stay gone for a while.
bool board_on_computer(void) {
  static TickType_t seen;
  static bool ever;
  const TickType_t now = xTaskGetTickCount();
  if (usb_serial_jtag_is_connected()) {
    seen = now;
    ever = true;
  }
  return ever && now - seen < pdMS_TO_TICKS(3000);
}

button_events_t buttons_poll(bool touched, uint32_t now_ms) {
  static power_button_t power;
  static bool was_up = true, was_down = true;  // ignore anything held at boot
  // In case the touch chip does share the pin, a finger on the screen (or
  // just lifted) never counts as the button.
  static uint32_t touched_ms;
  if (touched) touched_ms = now_ms;
  const bool near_touch = touched_ms && now_ms - touched_ms < 300;

  button_events_t e = {0};
  e.power = power_button_poll(&power, gpio_get_level(PIN_POWER_KEY) == 1, now_ms) && !near_touch;
  const bool up = gpio_get_level(PIN_VOLUME_UP) == 0, down = gpio_get_level(PIN_VOLUME_DOWN) == 0;
  if (up && !was_up) e.volume++;
  if (down && !was_down) e.volume--;
  was_up = up;
  was_down = down;
  return e;
}
