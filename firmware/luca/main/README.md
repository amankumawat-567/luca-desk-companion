# Finding your way around

```
main.c     Starts the board, then runs the loop: 33 times a second it reads
           touch, buttons and motion, and hands them to the app.
app/       What Luca does: pages, settings, the timer, reactions.
board/     The hardware. The only folder that knows about pins and chips.
face/      The eyes: moods, animation and drawing.
input/     Turning raw touches, presses and movement into gestures.
sound/     The sounds, as lists of notes, and what plays them.
time/      The clock, alarms, the timer and stopwatch, and setting the time over Wi-Fi.
link/      Wi-Fi, and the connection to the helper.
voice/     Listening for its name, and the sound of a conversation.
ui/        Text, settings pages, colours and fonts.
```

`app/` uses all the others; `app/app.h` is the best place to start reading. Includes are written from this folder, as in `#include "face/dice.h"`.

## Where do I change…

| To change | Look in |
| --- | --- |
| How a mood looks or moves | `face/mood_player.c`: one `eval_…()` function per mood |
| What makes Luca happy, annoyed or tired | `face/mood_model.c` |
| Which moods come up, and how often, for how it feels | `face/mood_scheduler.c` |
| A colour, or a theme | `ui/theme.h` |
| A sound | `sound/luca_sounds.h` |
| What a tap or swipe does | `app_frame()` in `app/app.c`, then the page it belongs to |
| How hard a shake has to be | `input/shake_detector.h` |
| What Luca can do by voice | `app/voice_tools.c`, and `helper/app/tools/core.py` for what the model knows of it |
| What it does and shows while it talks, or can't | `app/talking.c` |
| A settings page | `ui/ui.c` for how it looks, `app/settings_pages.c` for what it does |
| Something Luca remembers | `app/settings.h`, and the table in `app/settings.c` |
| Alarms and the stopwatch | `time/alarm.c` for when they ring, `app/alarm_pages.c` for what they do, `ui/ui_time.c` for how they look |
| The ears | `face/ears_draw.c` for shape and movement, `ui/theme.h` for colours |
| The name it listens for, and how sure it has to be | `CMakeLists.txt`; see `wakeword/` to train a new one |
| The page a phone sees during Wi-Fi setup | `time/setup.html` |
| Pins, or anything about your board | `board/` |

## Before you send a change

- **Run the tests:** `../host_test/run.sh`. They need only a C compiler, plus Node for one of them.
- **Adding a `.c` file:** run `idf.py reconfigure` once, so the build finds it.
- **Keep it at 33 fps.** Luca logs its frame rate every two seconds; watch it with `idf.py -p PORT monitor`. It reads lower when nothing on screen is moving, which is fine.
- **No hands needed:** `idf.py -DLUCA_SELFTEST=1 build` makes a build that runs through pats, shakes and pages by itself. See `app/selftest.c`. Go back with `-DLUCA_SELFTEST=0`.
- **Animations are pure functions of time,** so they can be cut off at any moment. Let `mood_player.c` blend between them instead of jumping.
