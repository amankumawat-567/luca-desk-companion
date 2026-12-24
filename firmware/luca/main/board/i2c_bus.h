// The I2C bus shared by the touch panel, the speaker codec, the
// microphones' chip and the accelerometer.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "driver/i2c_master.h"

void i2c_init(void);
i2c_master_dev_handle_t i2c_add(uint8_t addr);
bool i2c_write_reg(i2c_master_dev_handle_t dev, uint8_t reg, uint8_t val);
bool i2c_read_regs(i2c_master_dev_handle_t dev, uint8_t reg, uint8_t *buf, size_t len);
