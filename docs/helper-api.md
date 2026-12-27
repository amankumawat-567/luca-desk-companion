# Helper API

**Partly built.** The socket, the health checks, `/v1/status`, and settings and memory work; the rest is planned. The messages `job` and `chime` work. `music.*` works. Of the music addresses, `player/play` with a `query` and a `kind`, and `player/{action}` without `previous`, are built. What Luca's helper offers: one socket for Luca, and a small HTTP API for its owner. How it fits together is in [ARCHITECTURE.md](../ARCHITECTURE.md).

- Base address: `https://<your-helper>.onrender.com`
- Everything is under `/v1`, except the health checks.
- JSON in and out, UTF-8. Times are ISO 8601 with a time zone. Lengths are in seconds.

## Signing in

| Who | Sends | Can use |
| --- | --- | --- |
| Luca | `Authorization: Bearer <DEVICE_TOKEN>` | `GET /v1/device` |
| You | `Authorization: Bearer <OWNER_TOKEN>` | Every other `/v1` endpoint |

A token never goes in an address. Five wrong tokens in a minute from one address are answered with `429` for a minute. The right token always gets in.

## Endpoints

### Health

| Method and path | Does | Answers |
| --- | --- | --- |
| `GET /health` | Shows the service is awake. Touches nothing else | `{"ok": true}` |
| `GET /health/db` | One tiny read, so Supabase stays awake | `{"ok": true}` or `503` |

Both are open to anyone and say nothing more.

### Luca

| Method and path | Does |
| --- | --- |
| `GET /v1/device` | Upgrades to Luca's WebSocket. See [The socket](#the-socket) |
| `GET /v1/status` | Is Luca online, its battery, version and page, and this month's use. `up_s`: since the helper started. `health_visits`: for each visitor of `/health`, `last_s_ago`, `every_s` (the usual gap) and `longest_gap_s` |

### Settings and memory

| Method and path | Does |
| --- | --- |
| `GET /v1/settings` | All settings |
| `PATCH /v1/settings` | Changes the ones sent, from the next chat: `voice`, `voice_model`, `voice_model_backup`, `job_model`, `job_model_backup`, `memory` (on or off). `null` goes back to the first value. More will come with music and jobs |
| `GET /v1/memory` | The note about you, and recent chat summaries |
| `PUT /v1/memory/about-you` | Replaces the note: `{"text": "..."}`, at most 500 words. Answers with what was kept |
| `DELETE /v1/memory` | Forgets everything, the chat going on now too. Needs `?confirm=yes` |
| `DELETE /v1/memory/chats/{chat_id}` | Forgets one chat |

### Apps, tools and skills

| Method and path | Does |
| --- | --- |
| `GET /v1/apps` | Connected apps (MCP servers), and whether each one answers |
| `POST /v1/apps` | Adds one: `name`, `url`, one line for the map, and the name of the setting that holds its key |
| `PATCH /v1/apps/{app_id}` | Turns it on or off, or changes its map line |
| `POST /v1/apps/{app_id}/refresh` | Reads its list of tools again |
| `DELETE /v1/apps/{app_id}` | Removes it and its tools |
| `GET /v1/tools?q=` | The catalogue. With `q`, searches the way the model does |
| `PATCH /v1/tools/{tool_name}` | Changes its risk, phrases, or whether it is on |
| `GET /v1/tools/misses` | Things you asked for that no tool matched |
| `GET /v1/skills` | All skills |
| `PUT /v1/skills/{name}` | Adds or replaces one: description, text, tools it uses |
| `DELETE /v1/skills/{name}` | Removes one |

An app's key is never sent here. It is added to Render's settings, and `POST /v1/apps` names it.

### Jobs

| Method and path | Does |
| --- | --- |
| `GET /v1/jobs?status=` | Recent jobs |
| `GET /v1/jobs/{job_id}` | One job with its steps |
| `POST /v1/jobs/{job_id}/cancel` | Stops it |

### Music

| Method and path | Does |
| --- | --- |
| `GET /v1/music/search?q=&kind=` | `kind`: `song`, `album`, `artist`, `playlist` or `station`. Up to 10 |
| `GET /v1/music/playlists/{youtube_id}` | A public YouTube Music playlist |
| `GET /v1/music/lists` | Luca's own playlists |
| `POST /v1/music/lists` | Makes one: `name`, and `import_from` to copy a public playlist |
| `GET /v1/music/lists/{list_id}` | One playlist with its songs |
| `PATCH /v1/music/lists/{list_id}` | Renames or reorders it |
| `DELETE /v1/music/lists/{list_id}` | Deletes it |
| `POST /v1/music/lists/{list_id}/tracks` | Adds a song |
| `DELETE /v1/music/lists/{list_id}/tracks/{position}` | Removes one |
| `GET /v1/music/player` | What is playing, and what is next |
| `POST /v1/music/player/play` | `{"query": …, "kind": …}`, with `kind` one of `song`, `artist`, `album`, `playlist` (a name or a link), `style`, `radio` or `station`. Planned: `{"track_id": …}` or `{"list_id": …, "shuffle": true}` |
| `POST /v1/music/player/{action}` | `pause`, `resume`, `next` or `previous` |
| `PATCH /v1/music/player` | `shuffle`, `repeat` (`off`, `one`, `all`), `keep_going` |

Playing with no Luca online answers `409 luca_offline`.

**A track**

```json
{
  "track_id": "yt_dQw4w9WgXcQ",
  "source": "youtube",
  "title": "Song name",
  "artist": "Artist name",
  "seconds": 213,
  "style": "calm"
}
```

### Errors

```json
{ "error": { "code": "luca_offline", "message": "Luca is not connected.", "retry": true } }
```

| Status | Codes |
| --- | --- |
| 400 | `bad_request` |
| 401 | `bad_token` |
| 403 | `link_expired`, `blocked` |
| 404 | `not_found` |
| 409 | `luca_offline`, `too_many_jobs` |
| 429 | `slow_down` |
| 502 | `song_unavailable`, `app_not_answering` |
| 503 | `starting`, `limit_reached` |

`message` is short and plain enough for Luca to say aloud.

## The socket

`GET /v1/device`, version 1. Text frames are JSON messages; binary frames are sound. Every message has a `type`, and most have the `session` they belong to. Unknown types are ignored, so either side can be updated first.

### Sound frames

| Bytes | Holds |
| --- | --- |
| 0 | `1`: from the microphone. `2`: Luca's voice |
| 1 | `0`: plain 16-bit sound. `1`: Opus |
| 2 to 3 | Turn number, little-endian. Sound from an old turn is dropped |
| 4 onwards | The sound: one channel, 16 kHz going up, 24 kHz coming down, 20 to 60 ms |

Plain sound first, because it is simpler: about 1.9 MB a minute up and 2.9 MB a minute down. Opus later, at roughly a tenth of that.

### From Luca

| `type` | When | Carries |
| --- | --- | --- |
| `hello` | First, within 5 s | `protocol`, `firmware`, `sound` formats, `state` |
| `state` | Something changed, at most once a second | `state`, holding `time` (left out while the clock is not set), `town` (left out if you gave none), `battery` (left out while Luca cannot measure it), `charging`, `page`, `mood`, `volume`, `brightness`, `theme`, `timers`, `alarms`, `quiet`, `music` (`title`, `playing`; left out while there is none) |
| `session.start` | It heard its name | `session`, `state` |
| `session.end` | You swiped away, or Luca went to sleep | `session`, `reason` |
| `interrupt` | You tapped, or began to speak, while it spoke. The sound of what you said follows | `session`, `turn` |
| `tool.result` | A tool finished on Luca | `call`, `ok`, `text` |
| `confirm.answer` | You tapped Yes or No | `confirm`, `yes` |
| `event` | A timer ended, an alarm was missed, many pats | `name`, `data` |
| `music.event` | `started`, `paused`, `ended` or `failed` | `name`, `track_id`, `at`; and `why` when a song failed: `robot`, `unavailable`, `refused`, `network` or `slow` |

### From the helper

| `type` | Luca does | Carries |
| --- | --- | --- |
| `welcome` | Shows it is connected | `protocol`, `time` |
| `session.ready` | Starts sending the sound it kept | `session` |
| `session.close` | Ears down; the chat is over | `session`, `reason` (`quiet`, `time` or `error`) |
| `face` | Plays a face | `name`, `seconds` |
| `voice.start`, `voice.end` | Speaking face on and off. After `voice.end`, no more sound comes for that turn | `session`, `turn` |
| `voice.stop` | Goes quiet at once and drops waiting sound | `session`, `turn` |
| `tool.call` | Runs a tool on Luca | `session`, `call`, `name`, `args` |
| `confirm.ask` | Shows the question with Yes and No | `confirm`, `text`, `seconds` |
| `confirm.close` | Takes the question away | `confirm` |
| `job` | Shows the step dots | `job`, `name`, `done`, `of`, `status` |
| `chime` | Soft chime and a face, then waits | `reason` (`done`, `failed` or `question`) |
| `music.play` | Opens the `url`, in a chat or not, in place of what was playing. For a song it is `youtube:` and the song's id, and Luca gets the sound itself | `track`, `url`, `at` |
| `music.control` | `pause`, `resume` or `stop` | `action` |
| `mood.nudge` | Moves happiness, at most 10 either way | `by` |
| `error` | Shows or says the message | `code`, `message`, `retry` |

### Tools that run on Luca

| Tool | Inputs |
| --- | --- |
| `timer.start` | `seconds` (5 to 86,400), `label` |
| `timer.stop`, `timer.pause`, `timer.resume` | |
| `focus.start` | `minutes` (5 to 90) |
| `alarm.set` | `time` (`HH:MM`), `days`, `label` |
| `alarm.list` | |
| `alarm.off` | `alarm`: its number. One that rings once is deleted; one that repeats is switched off |
| `stopwatch.start`, `stopwatch.pause`, `stopwatch.reset`, `stopwatch.check` | |
| `dice.roll`, `coin.flip` | |
| `music.pause`, `music.resume`, `music.stop` | Music starts with `music.play`, not a tool |
| `theme.set`, `brightness.set`, `volume.set`, `quiet.set` | `value`: a name, 0 to 100, 0 to 100, true or false |
| `undo` | Reverses the last change made by voice |

Luca checks every input itself, and answers within 1 s.

### An example

```json
→ {"type":"session.start","session":"s1","state":{"battery":82,"charging":true,"page":"clock","mood":"content","timers":[],"alarms":[]}}
→ (sound frames, turn 1)
← {"type":"session.ready","session":"s1"}
← {"type":"tool.call","session":"s1","call":"c1","name":"timer.start","args":{"seconds":1500,"label":"focus"}}
→ {"type":"tool.result","call":"c1","ok":true,"text":"Timer running, 25:00"}
← {"type":"voice.start","session":"s1","turn":1}
← (sound frames, turn 1)
← {"type":"voice.end","session":"s1","turn":1}
→ {"type":"session.end","session":"s1","reason":"quiet"}
```

### Time limits

| Waiting for | Limit | Then |
| --- | --- | --- |
| `hello` | 5 s | Close `4001` |
| `session.ready` | 5 s | Sleepy face, "Try me in a minute" |
| `tool.result` | 1 s | The model hears that it failed |
| `confirm.answer` | 20 s | Counts as no |
| Any message | Ping every 25 s, two missed | Close and reconnect |
| One session | 15 min | Luca says goodbye |

Close codes: `4001` no hello, `4003` bad token, `4008` replaced by a newer connection, `4010` protocol too old.

## Tables

Supabase (Postgres). The first six exist, made by [helper/supabase.sql](../helper/supabase.sql); the playlists are planned. Every table has `id` and `created_at` unless shown otherwise. Row-level security is on, with no public access.

| Table | Columns |
| --- | --- |
| `settings` | `key` (primary), `value` json, `updated_at` |
| `about_you` | One row: `text`, `updated_at` |
| `chats` | `started_at`, `ended_at`, `summary`, `delete_after` |
| `tool_misses` | `request` |
| `usage` | `month`, `kind` (`song_bytes`, `voice_bytes`, `sessions`), `amount`; one row per month and kind |
| `jobs` | `id`, `body` json (the request, the steps with their status and what they found, and the report), `delete_after`. No `created_at` |
| `playlists` | `name`, `imported_from`, `updated_at` |
| `playlist_tracks` | `playlist_id`, `position`, `track_id`, `title`, `artist`, `seconds` |

- A job's status: `planning`, `running`, `waiting_for_you`, `done`, `failed`, `cancelled`.
- A step's status: `waiting`, `running`, `done`, `failed`, `skipped`.
- A daily clean-up deletes chats past `delete_after` (30 days), and jobs after 7 days.

## Settings

Read from the environment. The helper stops at start-up if a required one is missing.

| Name | Required | For |
| --- | --- | --- |
| `DEVICE_TOKEN`, `OWNER_TOKEN` | Yes | Signing in |
| `LINK_SECRET` | Yes | Signing song links |
| `GOOGLE_API_KEY` | Yes | Voice |
| `GROQ_API_KEY` | For jobs and memory | Second brain |
| `SUPABASE_URL`, `SUPABASE_SECRET_KEY` | On Render | Storage. Without them, SQLite |
| `COMPOSIO_API_KEY` | For your calendar, email and health | Composio. Needs `GROQ_API_KEY` too |
| `TAVILY_API_KEY` | For web search | Without it, Luca can't look things up |
| `WEB_SEARCH` | No | `tavily`, or `google` with a paid Google key |
| `HOST`, `PORT` | No | Who can reach it: `127.0.0.1` is only this computer, `0.0.0.0` your whole network. `8010` |
| `VOICE` | No | One of Google's voices: `Leda` |
| `DATA_FILE` | No | Where SQLite keeps things: `data/luca.db` |
| `MUSIC_COUNTRY` | No | Whose music comes first on YouTube Music, as two letters. `IN` unless set |
| `PRETEND_TOOLS` | No | `true` adds a tool that only pretends to send messages |
| `VOICE_MODEL`, `VOICE_MODEL_BACKUP` | No | `gemini-4-live`, `gemini-3.8-live` |
| `JOB_MODEL`, `JOB_MODEL_BACKUP` | No | `openai/gpt-oss-120b`, `qwen/qwen3.8-27b` |
