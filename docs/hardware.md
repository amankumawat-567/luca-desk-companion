# Hardware

Luca runs on a **Cheeko Gotchi v1.2**, an ESP32-S3 board with a touch screen, speaker and motion sensor in a small case. There is nothing to solder or wire.

| Part | Chip | What Luca uses it for |
| --- | --- | --- |
| Processor | ESP32-S3, 16 MB flash | Everything, at 33 frames per second |
| Screen | 2.01" LCD, 240 × 296, JD9853 (SPI) | The eyes; dimmed by PWM |
| Touch | CST810 (I²C `0x15`) | Pats and swipes |
| Speaker | ES8311 (I²C `0x18`) and amplifier | 16 short sounds, generated in code |
| Microphones | ES7210 (I²C `0x40`) | Hearing “Hey Luca”, if you switch it on, and you while Luca speaks |
| Motion | LIS2DH12 (I²C `0x19`) | Shakes |
| Buttons | Power, + and − | Settings and volume |
| Wi-Fi | ESP32-S3, 2.4 GHz | Setting the clock, and talking |
| Power | USB-C, or the built-in battery | Asks to be plugged in a few minutes before the battery is empty; it can't show how full it is |

Luca also uses the chip's 8 MB of extra memory (PSRAM), which takes GPIO 33 to 37 for itself. Bluetooth isn't used.

<details>
<summary><b>Pins</b></summary>

| Function | GPIO | Function | GPIO |
| --- | --- | --- | --- |
| LCD SCLK | 9 | I²C SCL | 11 |
| LCD MOSI | 10 | I²C SDA | 12 |
| LCD CS | 14 | I²S MCLK | 5 |
| LCD DC | 8 | I²S BCLK | 15 |
| LCD reset | 17 | I²S LRCK | 16 |
| LCD backlight | 13 | I²S data to speaker | 6 |
| Power button | 1 | Speaker amplifier | 4 |
| Volume + | 40 | Volume − | 39 |
| Power-off latch | 2 | | |
| | | I²S data from microphones | 7 |

</details>

## If your board behaves differently

Three things on the unit Luca was built on differ from the board's own notes, or belong to that unit. All are in [`firmware/luca/main/board`](../firmware/luca/main/board/):

- **Red and blue swapped?** This unit's panel is RGB, not BGR. Change `rgb_endian` in `display.c`.
- **Power button does nothing?** It's on GPIO 1 here, not GPIO 3 as documented. Change `PIN_POWER_KEY` in `pins.h`.
- **Touches land in the wrong place?** The touch calibration in `touch.c` was measured on this unit. [`firmware/hardware_test`](../firmware/hardware_test/) can measure yours.
