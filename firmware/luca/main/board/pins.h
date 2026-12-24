// Pins and I2C addresses of the Cheeko Gotchi v1.2.
#pragma once

#define PIN_POWER_OFF 2  // driving this HIGH cuts the power
// Active high. The board notes put the power key on GPIO3 and the touch
// interrupt here, but on this unit GPIO3 stays at 0V and presses show up on
// GPIO1 (measured). Holding the key cuts power in hardware.
#define PIN_POWER_KEY 1
#define PIN_PA_CTRL 4
#define PIN_I2S_MCLK 5
#define PIN_I2S_DOUT 6
#define PIN_I2S_DIN 7
#define PIN_LCD_DC 8
#define PIN_LCD_SCLK 9
#define PIN_LCD_MOSI 10
#define PIN_I2C_SCL 11
#define PIN_I2C_SDA 12
#define PIN_LCD_BL 13
#define PIN_LCD_CS 14
#define PIN_I2S_BCLK 15
#define PIN_I2S_LRCK 16
#define PIN_LCD_RST 17
// Charge detect is on GPIO 37, but that pin belongs to the PSRAM: touching it
// while PSRAM is on crashes the chip.
#define PIN_VOLUME_DOWN 39  // active low
#define PIN_VOLUME_UP 40    // active low

#define CST810_ADDR 0x15
#define ES8311_ADDR 0x18
#define LIS2DH12_ADDR 0x19
#define ES7210_ADDR 0x40
#define LIS2DH12_WHO_AM_I 0x33
