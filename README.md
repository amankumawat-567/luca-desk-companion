<p align="center">
  <img src="docs/images/logo.svg" alt="Luca" width="420">
</p>

<p align="center"><b>A small desk companion that is nothing but a pair of eyes.</b></p>

<p align="center">
  <img src="docs/images/luca.gif" alt="Luca glancing around, cheering up when patted, getting dizzy when shaken, and falling asleep" width="296">
</p>

Luca sits on your desk and drifts between moods. Pat it, or say “Hey Luca”, and it cheers up. Shake it and it gets dizzy. Leave it alone and it falls asleep. It's also a clock, a focus timer, a pair of dice and a coin, all drawn with the same two eyes.

It stays quiet unless you touch it, talk to it or a timer ends, and it works without an account, an app or the cloud. Wi-Fi is optional: it sets the clock, and lets Luca talk if you run its [helper](helper/).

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
| Speaker | ES8311 (I²C `0x18`) and amplifier | 15 short sounds, generated in code |
| Microphones | ES7210 (I²C `0x40`) | Hearing “Hey Luca”, if you switch it on, and you while Luca speaks |
| Motion | LIS2DH12 (I²C `0x19`) | Shakes |
| Buttons | Power, + and − | Settings and volume |
| Wi-Fi | ESP32-S3, 2.4 GHz | Setting the clock, and talking |
| Power | USB-C, or the built-in battery | |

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

### If your board behaves differently

Three things on the unit Luca was built on differ from the board's own notes, or belong to that unit. All are in [`firmware/luca/main/board`](firmware/luca/main/board/):

- **Red and blue swapped?** This unit's panel is RGB, not BGR. Change `rgb_endian` in `display.c`.
- **Power button does nothing?** It's on GPIO 1 here, not GPIO 3 as documented. Change `PIN_POWER_KEY` in `pins.h`.
- **Touches land in the wrong place?** The touch calibration in `touch.c` was measured on this unit. [`firmware/hardware_test`](firmware/hardware_test/) can measure yours.

## Using Luca

| Do this | And Luca |
| --- | --- |
| Pat the screen | Cheers up and chirps. Also wakes it, or consoles it when sad or annoyed |
| Pat it 4 times in 5 seconds | Heart eyes |
| Say “Hey Luca” | Wakes, looks up and is happy, without a sound (switch it on first) |
| Shake it | Gets dizzy; on the dice page, rolls the dice or flips the coin. Four shakes in a minute annoy it |
| Swipe sideways | Moves between dice, face, music while there is some, clock, timer and stopwatch |
| Swipe up on the clock | Opens the alarms |
| Press the power button | Opens or closes settings |
| Press + or − | Changes the volume, down to silent |
| Leave it for 10 minutes | Falls asleep and dims, unless the clock is showing, or the timer or stopwatch is running |

**Moods.** Luca keeps track of its energy and happiness. Pats and finished focus sessions raise them, shaking lowers its happiness, and both drift back over an hour or so. How it feels decides which moods come up. It winds down after 22:00. There are faces for the moment too: proud after three focus sessions, cool after a double six, surprised when a pat wakes it, bored when left alone for a while.

**Dice and coin.** Shake Luca to roll two dice. Tap the small coin in the corner to switch to a coin, which flips with a tap or a shake. The small die switches back.

**Focus timer.** Tap − or + to set 5 to 90 minutes, and the middle to start. The eyes drain as time passes. Tap to pause. Swipe up or down before starting to set the break instead. When time is up, tap to start the break.

**Alarms.** Up to five. Tap one to change its time, days and label, or tap its switch. With no days chosen it rings once. The sound starts soft and grows, and rings even at volume 0. Tap to snooze for 5 minutes, or hold for a second to stop. If nobody comes, it stops after 5 minutes and leaves a note on the face. Alarms need no Wi-Fi, but after a full power loss they are off until the time is set again.

**Stopwatch.** Tap to start or pause, hold to reset. It keeps counting while you look at other pages.

**Settings.** Swipe up and down for brightness, mood, theme, time, date, Wi-Fi, voice and quiet mode. In quiet mode Luca makes no chirps; alarms still ring, and it still answers you. Luca picks its own moods until you choose one. The three themes, Lucky, Cream and Sky, each have their own eye shape.

**Hey Luca.** Off until you choose Name or Talk on the Voice page in settings. Luca grows a pair of ears while it can hear its name. With Name, Luca looks up when you call it. All the listening happens on the device: no sound is saved or sent, and when it's off the microphones aren't read at all. It uses more power, so it works best plugged in. To teach it another name, see [`wakeword`](wakeword/).

**Music.** Ask for a song, an artist, an album or a film, and more like it follows; or for a kind of music or a radio station. "Play Tum Hi Ho", "Something by Coldplay", "Some jazz radio", "Next", "Stop the music". The music page opens and Luca nods to the beat, with a face for the kind of music: party, rock, romantic, sad, calm and more. Tap that page, or pat its face, to pause; tap the page to go on. It goes silent while Luca listens to you, and an alarm pauses it. The stations are free and come from [radio-browser.info](https://www.radio-browser.info). Songs come from YouTube, over your own Wi-Fi; the helper only finds them. See [helper/README.md](helper/README.md#songs).

> [!WARNING]
> **Songs are for personal use only.** Luca streams them from YouTube without permission from YouTube, which is against its terms of service, and the songs belong to their owners. Don't use this commercially, don't offer it to other people as a service, and don't use it to keep or share copies. You use it at your own risk.

**Talking.** With Talk, Luca answers. Say "Hey Luca" and carry on: ask it something, or tell it to set a timer, an alarm, the stopwatch, the brightness, the volume or the theme, or to roll the dice. The screen goes to the page where it happened. "Cancel" takes back the last change. Talk over it, or tap, to stop it speaking; swipe to end the chat; it also ends after 8 seconds of quiet, or after 1 if music is waiting to go on. If something needs your yes, the question shows on screen.

**Calendar, email, health and longer jobs.** Connected to [your Google accounts](helper/README.md#calendar-email-health-and-weather), Luca can answer “What's my next meeting?” or “Any mail from Priya?”. It only reads. A morning brief or a comparison runs in the background, with a dot for each step, and Luca tells you when it is done.

Talking needs the [helper](helper/), a small program you run yourself, and sends what the microphones hear to Google from "Hey Luca" until the chat ends. With memory set up, the words you said also go to Groq once the chat is over, to note down what Luca should remember; [passwords and health are left out](helper/README.md#memory). While a computer is plugged in, Luca stays connected and answers in a second or two. Otherwise it joins Wi-Fi after hearing its name, which takes 3 to 4 seconds more. Without Wi-Fi or the helper, everything else carries on.

**Setting the clock by Wi-Fi.** Tap the Wi-Fi settings page and scan the code with your phone. Pick your network on the page that opens, and type its password. Choose your town there too, if you like: Luca uses it for the weather. Luca then checks the time at start-up and once a day, with Wi-Fi off in between unless it talks. For talking, [tell Luca about its helper](helper/README.md#connect-luca) when you flash it. The password and the token are stored on the device unencrypted. The board has no battery-backed clock, so without Wi-Fi the time needs setting again after a full power-off.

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

The code is in [`firmware/luca/main`](firmware/luca/main/), one folder per subject:

| Folder | |
| --- | --- |
| `app` | Pages, settings and reactions |
| `board` | The hardware: screen, touch, speaker, motion, buttons |
| `face` | Moods, animation and drawing |
| `link` | Wi-Fi, and the connection to the helper |
| `input` | Telling pats from swipes, and shakes from desk bumps |
| `sound` | Sounds, as lists of notes |
| `time` | Clock, focus timer and Wi-Fi time |
| `ui` | Text, settings pages and colours |
| `voice` | Listening for its name, and talking |

## Contributing

Issues and pull requests are welcome. [Finding your way around](firmware/luca/main/README.md) says where to look for what, and what to check before sending a change.

Most of the code doesn't depend on the board, so its tests run on a computer:

```bash
firmware/luca/host_test/run.sh
```

## Credits

- The board support started from the open-source [Cheeko Gotchi SDK](https://github.com/ALTIO-AI-PRIVATE-LIMITED/cheeko-gotchi) by ALTIO AI. Its display driver and hardware test are included here; Luca doesn't use its app framework.
- Inspired by [Deskimon](https://creative-chance.com/) by Creative Chance. Luca is a separate project, with its own code, eyes and sounds.
- Graphics by [LVGL](https://lvgl.io/); lettering in [Montserrat](https://github.com/JulietaUla/Montserrat).
- The towns on the setup page come from [GeoNames](https://www.geonames.org/), under CC BY 4.0.
- “Hey Luca” is trained with [microWakeWord](https://github.com/OHF-Voice/micro-wake-word) by Kevin Ahrendt, and runs on TensorFlow Lite Micro.

## License

[MIT](LICENSE), except the “Hey Luca” model, `hey_luca.tflite`: it was trained on CC BY-NC data and is [for non-commercial use only](firmware/luca/main/voice/README.md).
