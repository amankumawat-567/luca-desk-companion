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

## What you need

- A **Cheeko Gotchi v1.2** board. There is nothing to solder or wire. [More about the hardware](docs/hardware.md)
- A USB-C cable that carries data, not only power
- A computer with macOS, Linux or Windows

Start with Luca by itself. You can add the rest whenever you like:

| Add | And Luca can |
| --- | --- |
| Nothing | Show its moods, react to pats and shakes, keep alarms and timers, roll dice, and look up at “Hey Luca” |
| Wi-Fi | Set its clock by itself |
| The [helper](helper/) and a Google API key | Talk with you, change its own timers and settings by voice, and play radio and songs |
| A Tavily key | Search the web |
| A Groq key | Remember you, and work on [longer jobs](helper/README.md#longer-jobs) in the background |
| A Composio account | Tell you the weather and, with the Groq key, read your [calendar, email and health](helper/README.md#calendar-email-health-and-weather) |

## 1. Put Luca on the board

1. Install [ESP-IDF 5.5](https://docs.espressif.com/projects/esp-idf/en/v5.5/esp32s3/get-started/), the free tools for this chip, and open a terminal where `idf.py` works, as its guide shows.
2. Plug in the board and run:

   ```bash
   git clone https://github.com/amankumawat-567/luca-desk-companion.git
   cd luca-desk-companion/firmware/luca
   idf.py build
   idf.py -p PORT flash
   ```

   Replace `PORT` with your board's: `/dev/cu.usbmodem…` on macOS, `/dev/ttyACM0` on Linux or `COM…` on Windows. The first build also downloads libraries.

Luca opens its eyes. This replaces the firmware that came with the board.

## 2. Say hello

| Do this | And Luca |
| --- | --- |
| Pat the screen | Cheers up |
| Shake it | Gets dizzy |
| Swipe sideways | Moves between dice, face, clock, timer and stopwatch |
| Swipe up on the clock | Opens the alarms |
| Press the power button | Opens or closes settings |
| Press + or − | Changes the volume |

**Set the clock.** Press the power button, swipe to the Wi-Fi page, tap it and scan the code with your phone. Choose your network, and your town for the weather.

The [guide](docs/guide.md) has everything else: alarms, the focus timer, moods and themes.

## 3. Let it talk (optional)

Luca talks through its helper, a small program on your own computer. These commands are for macOS and Linux.

1. Install [uv](https://docs.astral.sh/uv/), and get a free [Google API key](https://aistudio.google.com/apikey).
2. In the `luca-desk-companion` folder, make your settings file:

   ```bash
   cd helper
   cp .env.example .env
   ```

   Open `.env` and fill in `GOOGLE_API_KEY`. For `DEVICE_TOKEN`, `OWNER_TOKEN` and `LINK_SECRET`, run `openssl rand -hex 32` three times and use a different result for each. Remove the `# ` in front of `HOST=0.0.0.0`, so that Luca can reach the helper.
3. Start the helper, and leave it running:

   ```bash
   uv run python -m app.main
   ```

4. [Tell Luca where the helper is](helper/README.md#connect-luca), over USB. You do this once.
5. On Luca, connect Wi-Fi as in step 2 if you haven't, then choose Talk on the Voice page in settings.

Now say “Hey Luca, what time is it?” Then try:

- “Set a timer for ten minutes”
- “Play some jazz radio”
- “Roll the dice”

[More to say](docs/guide.md#talking-to-luca). To have Luca talk while your computer is off, [run the helper on Render](helper/README.md#run-it-on-render), also free.

> [!IMPORTANT]
> Your `.env` holds your keys, and a build made for your helper holds its token. Don't share either.

## If something doesn't work

| Problem | Try |
| --- | --- |
| The board doesn't show up as a port | Another USB-C cable; many only charge |
| Nothing happens after flashing | Unplug Luca and plug it back in |
| Colours, touches or the power button are wrong | [If your board behaves differently](docs/hardware.md#if-your-board-behaves-differently) |
| It doesn't hear “Hey Luca” | Choose Name or Talk on the Voice page. Luca has ears while it listens |
| It hears its name but can't talk | Check that the helper is running, that Luca and your computer are on the same Wi-Fi, and that your computer's address hasn't changed |
| The time is wrong after the battery ran out | Connect Wi-Fi, or set it in settings |

## What leaves Luca

- **Before “Hey Luca”:** no sound. Luca listens for its name by itself.
- **During a chat:** what the microphones hear goes through your helper to Google. On Google's free tier, it may be used to improve Google's products.
- **After a chat, with memory on:** the words you said go to Groq, to note down what to remember. [Passwords and health are left out](helper/README.md#memory).
- **Calendar, email and health, if you connect them:** they come through Composio, and Groq reads them. Google gets only the short answer Luca speaks.

> [!WARNING]
> **Songs are for personal use only.** Luca streams them from YouTube without permission from YouTube, which is against its terms of service, and the songs belong to their owners. Don't use this commercially, don't offer it to other people as a service, and don't use it to keep or share copies. You use it at your own risk.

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
