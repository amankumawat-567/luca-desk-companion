<p align="center">
  <img src="docs/images/logo.svg" alt="Luca" width="420">
</p>

<p align="center"><b>A small desk companion that is nothing but a pair of eyes.</b></p>

<p align="center">
  <img src="docs/images/luca.gif" alt="Luca glancing around, cheering up when patted, getting dizzy when shaken, and falling asleep" width="296">
</p>

Luca sits on your desk and drifts between moods. Pat it and it cheers up. Shake it and it gets dizzy. Leave it alone and it falls asleep. It's also a clock, a focus timer and a pair of dice, all drawn with the same two eyes.

It stays quiet unless you touch it or a timer ends, and it works without an account, an app or the cloud. Wi-Fi is optional, and only used to set the clock.

<p align="center">
  <img src="docs/images/screens.png" alt="Luca's screens: focus time left, clock, focus timer, dice, time is up, brightness, mood, themes and Wi-Fi setup" width="760">
</p>

## Hardware

Luca runs on a **Cheeko Gotchi v1.2**, an ESP32-S3 board with a touch screen, speaker and motion sensor in a small case. There is nothing to solder or wire.

| Part | Chip | What Luca uses it for |
| --- | --- | --- |
| Processor | ESP32-S3, 16 MB flash | Everything, at 33 frames per second |
| Screen | 2.01" LCD, 240 × 296, JD9853 (SPI) | The eyes; dimmed by PWM |
| Touch | CST810 (I²C `0x15`) | Pats and swipes |
| Speaker | ES8311 (I²C `0x18`) and amplifier | 13 short sounds, generated in code |
| Motion | LIS2DH12 (I²C `0x19`) | Shakes |
| Buttons | Power, + and − | Settings and volume |
| Wi-Fi | ESP32-S3, 2.4 GHz | Setting the clock |
| Power | USB-C, or the built-in battery | |

The board's microphones, Bluetooth and extra memory (PSRAM) aren't used.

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
| Charge detect | 37 | Power-off latch | 2 |

</details>

### If your board behaves differently

Three things on the unit Luca was built on differ from the board's own notes, or belong to that unit. All are in [`cheeko_luca.c`](firmware/luca/main/cheeko_luca.c):

- **Red and blue swapped?** This unit's panel is RGB, not BGR. Change `rgb_endian`.
- **Power button does nothing?** It's on GPIO 1 here, not GPIO 3 as documented. Change `PIN_POWER_KEY`.
- **Touches land in the wrong place?** The touch calibration in `touch_read()` was measured on this unit. [`firmware/hardware_test`](firmware/hardware_test/) can measure yours.

## Using Luca

| Do this | And Luca |
| --- | --- |
| Pat the screen | Cheers up and chirps. Also wakes it, or consoles it when sad |
| Shake it | Gets dizzy; on the dice page, rolls the dice |
| Swipe sideways | Moves between dice, face, clock and timer |
| Press the power button | Opens or closes settings |
| Press + or − | Changes the volume, down to silent |
| Leave it for 10 minutes | Falls asleep and dims, unless the clock is showing or the timer is running |

**Focus timer.** Tap − or + to set 5 to 90 minutes, and the middle to start. The eyes drain as time passes. Tap to pause. Swipe up or down before starting to set the break instead. When time is up, tap to start the break.

**Settings.** Swipe up and down for brightness, mood, theme, time, date and Wi-Fi. Luca picks its own moods until you choose one. The three themes, Lucky, Cream and Sky, each have their own eye shape.

**Setting the clock by Wi-Fi.** Tap the last settings page and scan the code with your phone. Pick your network on the page that opens, and type its password. Luca then checks the time at start-up and once a day, with Wi-Fi off in between. The password is stored on the device unencrypted. The board has no battery-backed clock, so without Wi-Fi the time needs setting again after a full power-off.

## Building it

You need [ESP-IDF 5.5](https://docs.espressif.com/projects/esp-idf/en/v5.5/esp32s3/get-started/) and a USB-C data cable. Other libraries are downloaded by the first build.

```bash
cd firmware/luca
idf.py build
idf.py -p PORT flash
```

`PORT` is `/dev/cu.usbmodem…` on macOS, `/dev/ttyACM0` on Linux or `COM…` on Windows. If Luca doesn't start by itself after flashing, unplug it and plug it back in.

Flashing replaces the firmware that came with the board.

## How it works

Every expression is one shape, a rounded rectangle with movable lids, under different numbers. Moods are formulas over time rather than stored pictures, and each change blends from whatever is on screen, so any animation can interrupt another without a jump.

| In [`firmware/luca/main`](firmware/luca/main/) | |
| --- | --- |
| `cheeko_luca.c` | Board setup, pages, and the main loop |
| `mood_player.c`, `mood_scheduler.c` | Moods, reactions, and what takes priority |
| `eye_draw.c`, `dice.c`, `zzz_draw.h` | Drawing |
| `ui.c`, `theme.h` | Text, settings pages and colours |
| `gesture.c`, `shake_detector.c` | Telling pats from swipes, and shakes from desk bumps |
| `sound_synth.c`, `luca_sounds.h` | Sounds, as lists of notes |
| `focus_timer.c`, `clock.c`, `wifi_time.c` | Time |

Most of it doesn't depend on the board, so it has tests that run on a computer. Each file in [`host_test`](firmware/luca/host_test/) starts with the command to run it. `ui_preview.c` draws the screens with the real code; that's where the pictures above come from.

## Credits

- The board support started from the open-source [Cheeko Gotchi SDK](https://github.com/ALTIO-AI-PRIVATE-LIMITED/cheeko-gotchi) by ALTIO AI. The SDK is still in this repository, with [its own README](docs/cheeko-sdk.md); Luca doesn't use its app framework.
- Inspired by [Deskimon](https://creative-chance.com/) by Creative Chance. Luca is a separate project, with its own code, eyes and sounds.
- Graphics by [LVGL](https://lvgl.io/); lettering in [Montserrat](https://github.com/JulietaUla/Montserrat).

## License

[MIT](LICENSE)
