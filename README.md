<p align="center">
  <img src="docs/images/logo.svg" alt="Luca" width="420">
</p>

<p align="center"><b>A small desk companion that is nothing but a pair of eyes.</b></p>

<p align="center">
  <img src="docs/images/luca.gif" alt="Luca glancing around, cheering up when patted, getting dizzy when shaken, and falling asleep" width="296">
</p>

Luca sits on your desk and drifts between moods. Pat it, or say “Hey Luca”, and it cheers up. Shake it and it gets dizzy. Leave it alone and it falls asleep. It's also a clock, an alarm, a focus timer, a stopwatch, a pair of dice and a coin, all drawn with the same two eyes.

With its [helper](helper/), a small server you run yourself, Luca also talks. It answers questions, plays music, remembers what you tell it, and looks things up in your calendar and email.

It stays quiet unless you touch it, talk to it or something you asked for is ready. Without the helper it needs no account, no app and no cloud.

<p align="center">
  <img src="docs/images/screens.png" alt="Luca's screens: focus time left, clock, focus timer, dice, time is up, brightness, mood, themes and Wi-Fi setup" width="760">
</p>

<p align="center">
  <img src="docs/images/version-2.png" alt="New in version 2: Luca listening, thinking and starstruck, its faces for a pop song and a love song, sunglasses, alarms, stopwatch and coin" width="760">
</p>

## What works with what

| You have | Luca can |
| --- | --- |
| Just Luca | Show its moods, react to pats and shakes, keep alarms, timers and a stopwatch, roll dice, and look up at “Hey Luca” |
| + Wi-Fi | Set its clock by itself |
| + the [helper](helper/) and a Google API key | Hold a conversation, change its own timers and settings by voice, and play radio and songs |
| + a Groq key | Remember you, and work on [longer jobs](helper/README.md#longer-jobs) in the background |
| + a Composio account | Read your [calendar, email and health, and the weather](helper/README.md#calendar-email-health-and-weather) |

The helper runs on your computer or on Render's free plan. To set it up, see [Letting it talk](#letting-it-talk).

## Hardware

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

**Setting the clock by Wi-Fi.** Tap the Wi-Fi settings page and scan the code with your phone. Pick your network on the page that opens, and type its password. Choose your town there too, if you like: Luca uses it for the weather. Luca then checks the time at start-up and once a day, with Wi-Fi off in between unless it talks. For talking, [tell Luca about its helper](helper/README.md#connect-luca) when you flash it. The password and the token are stored on the device unencrypted. The board has no battery-backed clock, so without Wi-Fi the time needs setting again after a full power-off.

## Talking to Luca

Choose Talk on the Voice page in settings, say “Hey Luca” and carry on.

| Say | And Luca |
| --- | --- |
| “Set a timer for ten minutes”, “Wake me at 7 on weekdays” | Sets it, and goes to that page |
| “Make it brighter”, “Roll the dice” | Does it. “Cancel” takes back the last change |
| “Play Tum Hi Ho”, “Put on some chill vibes”, “Play the playlist Lofi Girl”, “Some jazz radio”, “Next”, “Stop the music” | Plays it, with a face for the kind of music |
| “What's in the news?”, “Will it rain tomorrow?” | Looks it up |
| “What's my next meeting?”, “Any mail from Priya?” | Reads your calendar or email. It can't change them |
| “Give me my morning brief” | Works on it in the background, with a dot for each step, and tells you when it is done |
| “What do you remember about me?”, “Forget everything” | Tells you, or forgets once you say yes |

Talk over Luca, or tap, to stop it speaking. Above half volume only a tap works: Luca is too loud to hear you. Swipe to end the chat. It also ends after 8 seconds of quiet, or after 1 if music is waiting to go on. If something needs your yes, the question shows on screen.

Plugged into a computer, Luca stays connected and answers in a second or two. Otherwise it joins Wi-Fi after hearing its name, which takes 3 to 4 seconds more. If Wi-Fi or the helper is missing, everything on Luca itself carries on.

**Music.** Ask for a song, an album, a film or a public YouTube playlist, and that is what plays. Ask for an artist, a mood or a kind of music, and it goes on with more like it. Say “radio” for a radio station. Luca nods to the beat. Tap the music page, or pat its face, to pause; tap the page to go on. Music goes silent while Luca listens to you, and an alarm pauses it. The stations are free and come from [radio-browser.info](https://www.radio-browser.info). Songs come from YouTube, over your own Wi-Fi; the helper only finds them. See [helper/README.md](helper/README.md#songs).

> [!WARNING]
> **Songs are for personal use only.** Luca streams them from YouTube without permission from YouTube, which is against its terms of service, and the songs belong to their owners. Don't use this commercially, don't offer it to other people as a service, and don't use it to keep or share copies. You use it at your own risk.

### What leaves Luca

- **Before “Hey Luca”:** no sound. Luca listens for its name by itself.
- **During a chat:** what the microphones hear goes through your helper to Google. On Google's free tier, it may be used to improve Google's products.
- **After a chat, with memory on:** the words you said go to Groq, to note down what to remember. [Passwords and health are left out](helper/README.md#memory).
- **Calendar, email and health, if you connect them:** they come through Composio, and Groq reads them. Google gets only the short answer Luca speaks.

## Building it

You need [ESP-IDF 5.5](https://docs.espressif.com/projects/esp-idf/en/v5.5/esp32s3/get-started/) and a USB-C data cable. Other libraries are downloaded by the first build.

```bash
cd firmware/luca
idf.py build
idf.py -p PORT flash
```

`PORT` is `/dev/cu.usbmodem…` on macOS, `/dev/ttyACM0` on Linux or `COM…` on Windows. If Luca doesn't start by itself after flashing, unplug it and plug it back in.

Flashing replaces the firmware that came with the board.

### Letting it talk

1. Start the [helper](helper/README.md), on your computer or [on Render](helper/README.md#run-it-on-render). It needs a Google API key.
2. [Tell Luca where the helper is](helper/README.md#connect-luca). You do this once, when flashing.
3. On Luca's Wi-Fi settings page, tap and scan the code with your phone. Choose your network, and your town for the weather.
4. On the Voice page, choose Talk. Then say “Hey Luca, what time is it?”

## How it works

Every expression is one shape, a rounded rectangle with movable lids, under different numbers. Moods are formulas over time rather than stored pictures, and each change blends from whatever is on screen, so any animation can interrupt another without a jump.

When you talk, Luca sends the sound to the helper over one connection. The helper passes it to Google's `gemini-4-live`, runs the tools it asks for, and sends the voice back. [ARCHITECTURE.md](ARCHITECTURE.md) has the whole design, and [docs/helper-api.md](docs/helper-api.md) every message.

The helper is in [`helper`](helper/). Luca's own code is in [`firmware/luca/main`](firmware/luca/main/), one folder per subject:

| Folder | |
| --- | --- |
| `app` | Pages, settings and reactions |
| `board` | The hardware: screen, touch, speaker, motion, buttons |
| `face` | Moods, animation and drawing |
| `link` | Wi-Fi, and the connection to the helper |
| `input` | Telling pats from swipes, and shakes from desk bumps |
| `sound` | Sounds, as lists of notes, and music |
| `time` | Clock, alarms, timers, and Wi-Fi setup |
| `ui` | Text, settings pages and colours |
| `voice` | Listening for its name, and talking |

## Contributing

Issues and pull requests are welcome. [Finding your way around](firmware/luca/main/README.md) says where to look for what, and what to check before sending a change.

Most of the code doesn't depend on the board, so its tests run on a computer:

```bash
firmware/luca/host_test/run.sh
```

The helper's tests need no keys and no network:

```bash
cd helper && uv run pytest
```

## Credits

- The board support started from the open-source [Cheeko Gotchi SDK](https://github.com/ALTIO-AI-PRIVATE-LIMITED/cheeko-gotchi) by ALTIO AI. Its display driver and hardware test are included here; Luca doesn't use its app framework.
- Inspired by [Deskimon](https://creative-chance.com/) by Creative Chance. Luca is a separate project, with its own code, eyes and sounds.
- Graphics by [LVGL](https://lvgl.io/); lettering in [Montserrat](https://github.com/JulietaUla/Montserrat).
- The towns on the setup page come from [GeoNames](https://www.geonames.org/), under CC BY 4.0.
- “Hey Luca” is trained with [microWakeWord](https://github.com/OHF-Voice/micro-wake-word) by Kevin Ahrendt, and runs on TensorFlow Lite Micro.

## License

[MIT](LICENSE), except the “Hey Luca” model, `hey_luca.tflite`: it was trained on CC BY-NC data and is [for non-commercial use only](firmware/luca/main/voice/README.md).
