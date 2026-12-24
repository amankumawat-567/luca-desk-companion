#include "board/touch.h"

#include "board/display.h"
#include "board/i2c_bus.h"
#include "board/pins.h"

static i2c_master_dev_handle_t s_dev;

void touch_init(void) { s_dev = i2c_add(CST810_ADDR); }

// The touch panel's axes are swapped and skewed against the display's. This
// is the 3-point calibration firmware/hardware_test measured on this unit
// (raw -> portrait panel), followed by LVGL's 90 degree rotation. Another
// unit may be a few pixels off.
bool touch_read(int *x, int *y) {
  uint8_t d[5] = {0};
  if (!i2c_read_regs(s_dev, 0x02, d, sizeof(d))) return false;
  if ((d[0] & 0x0f) == 0) return false;
  float rx = ((d[1] & 0x0f) << 8) | d[2];
  float ry = ((d[3] & 0x0f) << 8) | d[4];
  float panel_x = -0.0199f * rx + 0.9347f * ry + 7.24f;
  float panel_y = -0.9184f * rx - 0.1291f * ry + 287.24f;
  *x = (int)(SCREEN_W - 1 - panel_y);
  *y = (int)panel_x;
  return true;
}
