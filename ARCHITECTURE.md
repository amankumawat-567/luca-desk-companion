# Architecture

How Luca is put together: the device you can hold, and the helper that will let it talk.

**Read this first:** the device is built, and it talks through the part of the helper that holds a conversation, which runs on a computer on your own network or on Render, and it remembers between chats. It plays songs and radio stations, reads your Google Calendar, Gmail and Google Health if you connect them, and does longer jobs in the background. Each part below is marked **Built** or **Planned**. What Luca should do, and why, is in the product requirements; the helper's endpoints are in [docs/helper-api.md](docs/helper-api.md).

## 1. Project structure

```
luca-desk-companion/
├── ARCHITECTURE.md          This file
├── README.md                What Luca is, and how to build and use it
├── docs/
│   ├── helper-api.md        The helper's endpoints, messages and tables
│   ├── images/              Pictures for the README
│   └── sounds/              Recordings of Luca's 13 sounds
├── firmware/
│   ├── luca/                Built. Luca's own firmware (ESP-IDF 5.5, C)
│   │   ├── main/
│   │   │   ├── app/         Pages, settings, reactions
│   │   │   ├── board/       Screen, touch, speaker, microphones, motion, buttons
│   │   │   ├── face/        Moods, animation, drawing, ears
│   │   │   ├── input/       Pats, swipes and shakes from raw readings
│   │   │   ├── sound/       Sounds as lists of notes
│   │   │   ├── time/        Clock, focus timer, Wi-Fi time and setup page
│   │   │   ├── ui/          Text, settings pages, colours
│   │   │   ├── voice/       Hearing "Hey Luca"
│   │   │   └── link/        Wi-Fi, and the connection to the helper
│   │   └── host_test/       Tests that run on a computer
│   └── hardware_test/       Built. Checks and calibrates a board
├── wakeword/                Built. Trains the "Hey Luca" model
└── helper/                  Built. The server (Python)
    ├── app/
    │   ├── main.py          Starts the service, routes requests
    │   ├── device/          Luca's socket: messages, audio, state
    │   ├── session/         One conversation: context, live model, streaming
    │   ├── gate/            Allow, ask or block; checks your "yes"
    │   ├── tools/           Core tools, and the search through all tools
    │   ├── apps/            Google Calendar, Gmail, Google Health and weather, through Composio
    │   ├── jobs/            The job board: plans, steps, limits, news
    │   ├── memory/          About you, chat summaries, what is never kept
    │   ├── music/           Finds songs and stations, and decides what comes next
    │   ├── second_brain.py  The Groq model that plans jobs and reads your apps
    │   └── store/           SQLite for local work, Supabase otherwise
    └── tests/
```

The Cheeko Gotchi SDK folders (`sdk/`, `boards/`, `cloud/` and others) may exist locally. They are not part of Luca and not in git.

## 2. High-level system diagram

```mermaid
flowchart LR
  subgraph L["Luca (ESP32-S3)"]
    W[Wake word, microphones, speaker]
    T[Alarm, timer, stopwatch, clock]
    F[Mood and faces]
    P[Audio player]
  end
  subgraph H["Helper (Render)"]
    S[Session]
    G[Gate and tools]
    J[Job board]
    M[Songs and stations]
    R[Memory]
  end
  W <-->|one secure WebSocket| S
  P <-->|the sound, over HTTPS| Y
  M -->|what to play| S
  S <--> GL[gemini-4-live]
  G <-->|reads only| C[Composio: calendar, email, health, weather]
  G <--> Q
  J <--> Q[Groq]
  M <-->|search| Y[YouTube Music]
  P <-->|radio, straight from the station| RB[Radio stations]
  R <--> DB[(Supabase)]
  J <--> DB
```

Four rules shape everything else:

1. **What must never fail stays on Luca.** Alarm, timer, stopwatch, clock, moods and touch work with no Wi-Fi and no helper.
2. **Luca holds no service keys.** It knows the helper's address and its own token, nothing more.
3. **The model asks; code decides.** Permissions, time limits and job status live in the helper's code, not in a prompt.
4. **Small context.** The voice model gets short tools and short answers. What takes reading or thinking goes to the second brain.

### Flow: a question and its answer

```mermaid
sequenceDiagram
  actor U as You
  participant L as Luca
  participant H as Helper
  participant G as gemini-4-live
  U->>L: "Hey Luca, 25 minute timer"
  L->>L: Ears up, start recording
  L->>H: session.start (time, mood, battery, timers) + sound
  H->>H: Build the context
  H->>G: Open session, forward sound
  G->>H: Tool call: timer.start(1500 s)
  H->>H: Gate: allowed
  H->>L: tool.call timer.start
  L->>L: Timer starts, screen shows it
  L->>H: tool.result ok
  H->>G: "started"
  G-->>H: Speech, in pieces
  H-->>L: Speech, in pieces
  L-->>U: "Okay, 25 minutes!"
  Note over L,H: Listens 8 s more, then closes
```

### Flow: something that needs your yes

```mermaid
sequenceDiagram
  actor U as You
  participant L as Luca
  participant H as Helper
  participant G as gemini-4-live
  G->>H: Tool call: send_message(...)
  H->>H: Gate: ask first. Nothing is sent
  H->>L: confirm.ask "Send to Riya?"
  H->>G: "Waiting for a yes"
  G-->>U: Reads it back and asks
  U->>L: Says yes, or taps Yes
  L->>H: Sound, or confirm.answer
  H->>H: Checks the answer itself
  H->>H: Runs the tool once
  H->>G: Result
```

The model cannot confirm for you. The helper accepts only a tap on Luca, or a clear yes in the transcript of your next turn. No answer in 20 s means no.

### Flow: a long job

```mermaid
stateDiagram-v2
  [*] --> planning: takes over 5 s
  planning --> running: steps written
  running --> running: next steps whose needs are done
  running --> waiting_for_you: a step needs a yes
  waiting_for_you --> running: yes
  waiting_for_you --> cancelled: no, or 10 min
  running --> done
  running --> failed: nothing worked, or 5 min
  running --> cancelled: "cancel that"
  done --> [*]
  failed --> [*]
  cancelled --> [*]
```

A step that fails twice is marked so, and the job goes on with what the others found. After a restart, steps that only read run again. A step that changes something always asks first, also after a restart, so nothing is sent twice.

### Flow: playing music

The radio half is built (`app/music`): the `music` tool looks up stations, tries up to ten of them at once and keeps those that really send sound, and Luca opens the best. If it fails, or drops out later, the next one takes over, up to three in a row. One that had played for a minute is opened again first. Songs and YouTube playlists are built too, Luca's own lists are not: the queue is in `app/music/dj.py`, the search in `app/music/songs.py`, and Luca gets the sound itself (`sound/song.c`). If the song you named will not play, Luca says why and asks whether to play something similar. A song, album or playlist you named is all that plays. After an artist or a mood come more songs like it; there, two dead songs in a row end in a station. A mood or kind of music is one of YouTube Music's own playlists, because small stations far away often stall; stations are for when you say radio.

```mermaid
flowchart TD
  A["play_music(query)"] --> B{Did you say radio or station?}
  B -->|"yes"| R[Radio Browser: find a station]
  B -->|"no"| S[YouTube Music: search]
  S --> Q[Set the queue, send music.play with the song's id]
  Q --> P[Luca gets it from YouTube]
  P -->|fails twice| R
  R --> P2[Luca opens the station directly]
  P --> E[It ends: the next song. After an artist or a mood, one like it]
```

## 3. Core components

### 3.1 Frontend: Luca, the device

**Built:** face, touch, sounds, themes, clock, alarms, focus timer, stopwatch, dice and coin, mood model, quiet mode, Wi-Fi setup, wake word, talking, being talked over, songs and radio. **Planned:** the next songs page.

**Technologies:** C, ESP-IDF 5.5, FreeRTOS, LVGL 9.4, TensorFlow Lite Micro. **Deployment:** flashed over USB. One 4 MB app partition of 16 MB flash; no over-the-air updates yet.

**Hardware:** ESP32-S3, 240 × 296 LCD shown as 296 × 240, CST810 touch, ES8311 speaker codec, ES7210 microphones, LIS2DH12 motion sensor, 600 mAh battery.

**Main loop (built).** 33 times a second `main.c` reads touch, buttons and motion and hands them to `app/`. Animations are pure functions of time, and any one can interrupt another: `mood_player.c` blends from whatever is on screen.

**What gets the screen**, highest first:

| Order | Layer | Status |
| --- | --- | --- |
| 1 | Alarm ringing | Built |
| 2 | Settings, timer alert | Built |
| 3 | A question that needs your yes, or why Luca can't talk | Built |
| 4 | Dizzy | Built |
| 5 | Listening, thinking, speaking | Built |
| 6 | Happy, love, excited, and other short reactions | Built |
| 7 | The page you are on, and the resting mood | Built |

**Modules added in version 2**

| Module | Job |
| --- | --- |
| `time/alarm.c` | Built. Up to 5 alarms; which rings next, snooze, missed. Pure logic, tested on a computer. `app/alarm_pages.c` saves them in NVS and rings |
| `time/stopwatch.c` | Built. Counts from the clock it is given, like the focus timer |
| `face/more_faces.c` | Built. 19 faces: eight for kinds of music and eleven for everyday, such as laughing, proud or worried. `face/props.c` draws what goes with them: notes, hearts, tears, stars |
| `face/mood_model.c` | Built. Energy and happiness, 0 to 100, drifting back to rest by half every 30 minutes. They put Luca in one of four zones: content, lively, annoyed or low. `mood_scheduler.c` then picks at random among the moods that fit the zone |
| `link/link.c` | Built. The socket: connect, sign in, reconnect, send and receive. Reads none of the messages |
| `link/wifi.c` | Built. The radio. `time/wifi_time.c` decides when it is on: for the time, for setup, or because the helper needs it |
| `voice/talk.c` | Built. The sound of one conversation: keep, send, play, and drop old turns |
| `voice/echo.c` | Built. Takes Luca's own voice out of what the microphones hear, with Espressif's echo canceller |
| `voice/talk_over.c` | Built. Decides from what is left whether you talk over Luca. Pure logic, tested on a computer |
| `app/talking.c` | Built. When to connect, which face to show, and what to do when it fails. How long to wait is in `voice/conversation.c`, tested on a computer |
| `app/voice_tools.c` | Built. What the helper can ask of Luca, with every input checked, and `undo` |
| `sound/music.c` | Built. Plays one audio link with Espressif's ESP Player. Opens and closes links in a task of its own, because a dead server can hold that up for seconds |
| `sound/song.c` | Built. Gets a song from YouTube and plays it. One task fetches, up to 40 s ahead in PSRAM; the other decodes. `sound/song_parts.c` reads the answers and the file: pure logic, tested on a computer |
| `sound/beat.c` | Built. Finds the beat from the low notes of the last 4 s, so Luca nods in time. Pure logic, tested on a computer |
| `app/playing.c` | Built. The music page: opening, playing, paused, and telling the helper when a station fails |

**Audio bus (built).** The speaker and microphones share one I2S clock, which runs at 48 kHz, 32 bits a side: the microphones' chip sends four channels, and the third is the speaker's own signal. `sound/resample.c` turns the microphones into the 16 kHz the wake word needs, and brings Luca's sounds (16 kHz) and voice (24 kHz) up to 48. `sound/mixer.c` adds sounds, voice and music together. Music stops being heard while Luca listens, or it would hear the singer and not you. Three seconds of music can wait in PSRAM, and one is in hand before it starts, because stations send unevenly. 19 recordings of "Hey Luca", each at two loudnesses, scored the same through this path as through an ideal converter.

**Memory (built).** The 8 MB of PSRAM is on. It holds network and TLS buffers, music, LVGL's objects, and a copy of the code: with music playing, running code from flash halved the frame rate. Drawing buffers and the wake word's working memory stay in internal RAM, where about 33 KB is free with Wi-Fi, listening and talking. PSRAM takes GPIO 33 to 37, so the charge signal on GPIO 37 can no longer be read.

**Power.** Luca can tell when a computer is plugged in, but not a plain charger. No pin for the battery level is documented, so Luca cannot know its charge. GPIO 18 is held up by the 3.3 V supply and falls when that gives way, about 3 minutes before the end (one run, 25 Dec 2026: 3 h 21 min awake at full brightness). Luca then asks to be plugged in. Never turn on the pull-ups of GPIO 3 and 18: Luca switched itself off.

**Connection (built).** While a computer is plugged in, the socket stays open. Otherwise, a plain charger included, Wi-Fi is off until Luca hears its name; it records up to 8 s while connecting, so the first words are kept, and it stays connected for a minute after a chat. Plain `ws://` is refused except to a number on your own network. Lost connections retry after 1, 2, 4, 8 and then every 30 s.

### 3.2 Backend services

One Python service on purpose: the free plan allows only one to run all month.

#### Device link (`app/device`): Built

Holds Luca's socket. Signs it in, checks every message against a schema, and passes sound both ways. Only one Luca is connected at a time; a new connection replaces the old one.

#### Session (`app/session`): Built

One conversation, from the wake word until 8 s of quiet or 15 min. When music waits, 1 s after an answer is enough, unless Luca asked something.

| Context piece | Rough budget |
| --- | --- |
| Personality and fixed facts | 400 tokens |
| About you | 300 tokens |
| Right now: time, page, mood, battery, timers, alarms | 100 tokens |
| Core tools | 1,100 tokens |
| Jobs, one line each | 100 tokens |

- Core tools: `timer`, `alarm`, `stopwatch`, `settings`, `roll`, `undo`, `mood`, `music`, `web_search`, `find`, `job`; and `calendar`, `email`, `health` and `weather` with a Composio key.
- Thinking is set to minimal. With Google's default, about one request in four was answered with "setting your timer" and no timer; with minimal, and told that words alone do nothing, none of 32 was.
- Speech comes back as 16-bit, 24 kHz sound. On a Mac, on 24 December 2026, ten spoken questions were answered after 0.73 to 1.87 s, half of them within 0.9 s. A pause of 500 ms ends your turn; Google's own setting was about 0.3 s slower.
- **You are never left wondering.** 0.4 s after your last word comes the thinking face, sent again for as long as the work goes on. Before a slow tool Luca says "On it" or "Let me check". Measured on a Mac on 27 December 2026, with 4 s for a song to start: the first word of an answer to "play…" came after about 1 s; before, only once the music was ready, after 7 to 9.
- The live API is only at Google's `v1beta` address. The SDK's usual one, `v1`, answers 404.
- After 1 s without an answer, the session turns on the thinking face by itself.
- When you talk over Luca, it stops by itself and says so with `interrupt`, as for a tap. The session drops the rest of that answer.
- A finished job is told once, 1.5 s after anyone last spoke. If no chat is open, Luca chimes and waits to be asked.

#### Gate and tools (`app/gate`, `app/tools`): Built

Every tool, wherever it comes from, is one record: name, description, phrases people say, inputs, risk, time limit, and what runs it.

| Risk | What happens | Examples |
| --- | --- | --- |
| `read` | Runs | Search, timer, music, reading a calendar |
| `change` | Asks you first | Send a message, create an event, switch a light |
| `never` | Refused | Pay, delete, change a password |

- A tool from a newly added app is `change` until you mark it otherwise.
- `find` searches names, descriptions, inputs and phrases by words, and names the best few. There are few enough tools that the model has them all from the start; what `find` can't match is noted in `tool_misses`.
- Tool results are cut to 1,500 characters before the model sees them.
- Text from web pages, emails and tools is marked as information. It can never answer a confirmation.
- A spoken yes counts only if the last thing Luca said contained the real details, word for word, and your next words are nothing but a yes. A tool that doesn't say which details those are can only be confirmed by a tap.
- One gap is left: Luca could read the details back and, in the same breath, ask about something else. The screen always shows the real question.

#### Connected apps (`app/apps`): Built

Google Calendar, Gmail and Google Health, through [Composio](https://composio.dev), which holds the sign-ins. Each is one tool that takes a question in plain words.

- **Reading only, in code.** Composio's key could send, change and delete. `composio.py` holds the list of the six calls it may make, and refuses any other.
- **Groq reads, Gemini speaks.** The events, emails and numbers go to Groq with your question. Only its answer, at most 50 words, goes to the voice model, which runs on Google's free tier.
- `weather.py` gets the weather from OpenWeather, the same way. Nothing in it is private, so the voice model reads it itself.
- Sign-in codes are taken out of emails before Groq sees them. It gets the 5 newest matching emails in full and the start of 20 more.

#### Job board (`app/jobs`): Built

For work over 5 s: a morning brief, or a comparison that takes several searches. It is not an agent that runs free. The voice model hands over the request with the `job` tool and goes on talking; a Groq model writes the steps, updates them after each round and writes the report; code runs them through the same gate as everything else, sets their status and enforces the limits: 2 jobs, 8 steps each, 60 s a step, 5 min a job, 10 min for a yes. Steps list what they `need`, and any that need nothing more run together. The voice model sees one line per job, and Luca shows a dot per step.

`skills.py` holds jobs whose steps are known beforehand, so nobody has to plan them. The first is the morning brief: calendar, email, health and weather.

#### Songs (`app/music`): Search, albums, similar songs and the queue built

The helper finds songs and decides what comes next. Luca gets the sound itself, because YouTube refuses Render's address and not your home's.

| Part | Job |
| --- | --- |
| `songs.py` | Searches songs, artists, albums, playlists and moods on YouTube Music, opens a public playlist by its link, and gets songs like this one, with ytmusicapi. Signed out, always |
| `radio.py` | Finds a station Luca can play. Used on request, and when songs fail |
| `dj.py` | What is playing and what comes next |
| `styles.py` | Which of eight styles a song or station has, from a station's tags or by asking Groq, for Luca's face |
| Playlists | Planned. Luca's own lists: create, rename, reorder, add, remove. Import a public YouTube Music playlist |

Rules:

- **The helper owns the queue; Luca owns the sound.** Luca plays one link and reports `started`, `ended` or `failed`. The helper answers with the next song.
- **A song's link is `youtube:` and its id.** `sound/song.c` on Luca asks YouTube for a visitor name and then for the song's address, and gets the sound in pieces of 100 KB, up to 40 s ahead. Sound of about 48 kbps comes first: about 22 MB an hour, none of it through Render.
- **A pause closes the link.** Going on opens it again from the same second.
- **Refusals.** YouTube sometimes stops giving a song halfway. Luca then asks for a new address and goes on from the same byte. If that fails too the song is skipped, and after two skips in a row radio plays, unless you had named what to play.
- **Songs over 20 min** are left out.
- **No Google account** is ever connected, and there are no proxies or cookies to get around blocks. If YouTube refuses Luca, radio plays.

What Luca says to YouTube is the part expected to break, and changing it means flashing Luca. yt-dlp keeps the newest values, under `visionos`. Playing YouTube this way is against its terms: keep it for personal use.

#### Memory (`app/memory`): Built

A note about you of at most 500 words, and 2 to 3 lines per chat, kept 30 days. After a chat, a Groq model suggests lines to add to the note and to take out, and which earlier chats to drop if you asked to forget something; code checks them for things that must not be kept (passwords, card numbers, health) before saving. It is given only your words, never Luca's, which may come from a web page. "Forget everything" needs a yes, and covers the chat it is said in.

## 4. Data stores

| Store | Type | Holds |
| --- | --- | --- |
| Supabase | Postgres, 500 MB free | Everything the helper keeps |
| NVS on Luca | Flash key-value | Settings, Wi-Fi, time zone, alarms, helper address and token |
| Helper memory | In the process | Live session, queue, audio links. Lost on restart, on purpose |
| SQLite | File | The same tables, for running the helper on your computer |

Tables: `settings`, `about_you`, `chats`, `jobs`, `tool_misses`, `usage`; planned are `playlists` and `playlist_tracks`. Columns are in [docs/helper-api.md](docs/helper-api.md#tables).

No Redis: one user on one service has nothing to share between processes.

## 5. External integrations

| Service | For | How | If it fails |
| --- | --- | --- | --- |
| Google `gemini-4-live` | Hearing, thinking, speaking | Live API over WebSocket | Backup model from settings; then Luca is a silent companion |
| Groq | Planning jobs, reading your apps, styles of songs, chat summaries | HTTPS | Backup model from settings; the job says it failed |
| Tavily | Web search. Google's own needs a paid key: with a free one it ends every conversation at the start | HTTPS | Says it cannot search |
| Composio | Google Calendar, Gmail, Google Health, OpenWeather; reading only | MCP over HTTP | Says that app is not answering |
| YouTube Music | Finding songs; the sound itself goes straight to Luca | ytmusicapi on the helper; HTTPS on Luca | Radio |
| Radio Browser | Stations | HTTPS; Luca plays the station directly | Last station that worked |
| Supabase | Storage | HTTPS | Talks without memory; no long jobs |

## 6. Deployment and infrastructure

- **Helper:** one Docker service on Render's free plan, in Singapore. Image: Python 3.12. With a tenth of a processor, answers were as quick as without a limit.
- **Staying awake:** an outside monitor calls `/health` every 5 min, because the free plan sleeps after 15. `/v1/status` tells whether it really does: `health_visits` has who came, when last and how often. Render's own checks are in there too and don't count. One service uses at most 744 of the 750 free hours.
- **Keeping Supabase awake:** the helper deletes old chats once a day, which counts as use.
- **Deploying:** push to the branch Render follows. Tests run first in GitHub Actions. Deploying ends any conversation, so avoid it mid-chat.
- **Logs:** one line per event with session, job and tool names. Never sound, transcripts, tokens or message text.
- **Firmware:** built and flashed by hand over USB.

| Limit | Free amount | What the helper does |
| --- | --- | --- |
| Render time | 750 hours a month | One service only |
| Render traffic | 5 GB a month; $0.15 per GB after that if a card is linked, otherwise the service stops | Counts the voice it sends. Songs and stations don't pass through it. Keep no card on the account |
| Render size | 512 MB of memory, 0.1 processor | No sound but Luca's voice passes through |
| gemini-4-live | 65,000 tokens a minute | Small context, and drops the oldest turns of a long chat: about 11,000 tokens a turn at most. Shows the sleepy face at the limit |
| Groq | Depends on the account | One call a chat, one for each question about an app, a few for a job |
| Supabase | 500 MB; pauses after a week | One small read a day |

Limits were checked on 24 December 2026 and can change.

## 7. Security considerations

- **Two tokens.** `DEVICE_TOKEN` lets Luca use its socket, and nothing else. `OWNER_TOKEN` is for settings, apps, memory and tools. Both are at least 32 random characters, compared in constant time. The helper will not start without them.
- **`LINK_SECRET`** has to be set but signs nothing for now: songs no longer pass through the helper.
- **Everything travels encrypted** (TLS), except setup on Luca's own password-protected hotspot.
- **Keys** live in Render's settings and a local `.env`, never in git.
- **On the device,** the Wi-Fi password and token are stored unencrypted. Someone holding Luca could read them. Replacing `DEVICE_TOKEN` cuts off a lost Luca.
- **The gate is enforced in code.** Tests must try to get past it, including with instructions hidden in web pages.
- **Supabase** row-level security is on with no public access; only the helper's secret key can read it.
- **Privacy.** Nothing leaves Luca before it hears its name. The helper saves no sound. On Google's free tier, what you say and what Luca answers may be used to improve Google's products. Your events, emails and health data themselves go only to Composio and Groq.

## 8. Development and testing environment

**Firmware (built):** see the [README](README.md#1-put-luca-on-the-board). Most logic is tested on a computer with `firmware/luca/host_test/run.sh`. `idf.py -DLUCA_SELFTEST=1 build` makes a build that tests itself.

**Helper:** Python 3.12 with `uv`; see its [README](helper/README.md). It runs on your computer with SQLite and a pretend Luca that uses the computer's microphone and speakers, so most work needs neither the board nor Render.

| Kind of test | Covers |
| --- | --- |
| Unit | Gate rules, queue, job steps, memory filter, links |
| Contract | Every message in `docs/helper-api.md`, both directions |
| Recorded | Live model and YouTube replies played back, so tests need no network |
| Attack | 30 attempts to skip a confirmation |
| Search | 20 real sentences; the right tool in the top 3 for 18 |
| On the board | Frame rate and free memory with everything running for an hour |

Tools: `pytest`, `ruff`, `mypy`.

## 9. Future considerations and roadmap

Build order: board memory and audio check, alarm and stopwatch, moods, helper on a computer, talking on Luca, Render and Supabase, music, calendar, tool search and long jobs, talking over Luca. Left: own playlists and the next songs page.

**Known debts and open points**

- The battery level cannot be read, so "battery by voice" has nothing to go on. Luca only notices the last few minutes.
- Luca can be talked over only once the canceller has heard about 2 seconds of its voice after a start. A tap always works.
- Anyone's voice stops it, not only yours, and so may a television.
- ESP Player must not be given songs. As an M4A file, 16 of 26 tries failed in the soak test; handed over frame by frame, it fell silent after about a minute without saying so. `sound/song.c` takes the file apart and decodes it itself.
- `gemini-4-live` can hold a finished job until the chat is idle (`WHEN_IDLE`), but only at its default or minimal thinking level. How a session resumes after a drop still needs testing.
- ESP Player stays at 1.0.7: later versions need an `esp_codec_dev` that refuses ESP-IDF 5.5.2.
- Google now recommends `gemini-live-1` for new work, but its free limit was 20 requests a day.
- No over-the-air updates. The single app partition would have to become two.
- The wake word model is for non-commercial use only.

**Decisions, and why**

| Decision | Instead of | Because |
| --- | --- | --- |
| One live model | Speech to text, model, text to speech | Fewer delays, less to build |
| Python | TypeScript | The music libraries are Python |
| Job board with `needs` | A full workflow engine | 2 to 8 steps, and the plan changes midway |
| Word search for tools | Meaning-based search | Under 30 tools; add it when misses show up |
| A job board with a planner | An independent agent | Code keeps the limits and the yes; a restart loses nothing |
| Noticing on Luca that you talk over it | Sending all sound and letting Google notice | It stops at once, and saves the traffic |
| Alarms on Luca | Alarms on the helper | They must ring offline |
| Our own socket messages | Copying another assistant's protocol | Luca's face, moods and pages are its own |

## 10. Project identification

- **Project:** Luca, a desk companion
- **Repository:** https://github.com/amankumawat-567/luca-desk-companion
- **Contact:** Aman Kumawat
- **Last updated:** 2026-12-25

## 11. Glossary

| Term | Meaning |
| --- | --- |
| Helper | Luca's server. The only thing Luca talks to |
| Session | One conversation, from "Hey Luca" to silence |
| Gate | The code that allows, asks about or blocks each tool call |
| Core tools | The tools the model always has |
| Catalogue | Every tool, searchable |
| Skill | A job whose steps are written down beforehand, such as a morning brief |
| Job board | Saved steps of work that takes over 5 s |
| Second brain | The Groq model that plans jobs and reads your apps |
| Resting mood | The face Luca returns to, from its energy and happiness |
| MCP | Model Context Protocol, a common way to offer tools to a model |
| NVS | The ESP32's small saved storage |
| PSRAM | The board's extra 8 MB of memory |
| AAC, HE-AAC | Compressed sound; HE-AAC is the low-rate kind |
