#include "board/i2c_bus.h"

#include "board/pins.h"

static i2c_master_bus_handle_t s_i2c_bus;

void i2c_init(void) {
  i2c_master_bus_config_t cfg = {
      .clk_source = I2C_CLK_SRC_DEFAULT, .i2c_port = I2C_NUM_0,
      .scl_io_num = PIN_I2C_SCL, .sda_io_num = PIN_I2C_SDA,
      .glitch_ignore_cnt = 7, .flags.enable_internal_pullup = true};
  ESP_ERROR_CHECK(i2c_new_master_bus(&cfg, &s_i2c_bus));
}

i2c_master_dev_handle_t i2c_add(uint8_t addr) {
  i2c_device_config_t cfg = {.dev_addr_length = I2C_ADDR_BIT_LEN_7, .device_address = addr, .scl_speed_hz = 400000};
  i2c_master_dev_handle_t dev = NULL;
  ESP_ERROR_CHECK(i2c_master_bus_add_device(s_i2c_bus, &cfg, &dev));
  return dev;
}

bool i2c_write_reg(i2c_master_dev_handle_t dev, uint8_t reg, uint8_t val) {
  uint8_t b[2] = {reg, val};
  return i2c_master_transmit(dev, b, 2, 50) == ESP_OK;
}

bool i2c_read_regs(i2c_master_dev_handle_t dev, uint8_t reg, uint8_t *buf, size_t len) {
  return i2c_master_transmit_receive(dev, &reg, 1, buf, len, 50) == ESP_OK;
}
