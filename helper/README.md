# Luca's helper

The program that lets Luca talk. It passes your voice to Google's `gemini-4-live`, runs tools, and asks you before doing anything that matters. How it fits together is in [ARCHITECTURE.md](../ARCHITECTURE.md); every message is in [docs/helper-api.md](../docs/helper-api.md).

It runs on your own computer, on the same Wi-Fi as Luca, or on Render, where it is there for Luca all the time. A pretend Luca lets you try it without the device.

## Try it without Luca

You need [uv](https://docs.astral.sh/uv/) and a Google API key. For web search, add a Tavily key.

```bash
cd helper
cp .env.example .env          # then fill it in
uv run python -m app.main     # leave this running
```

In a second terminal:

```bash
uv run python -m tests.fake_luca
```

Press Enter instead of saying "Hey Luca", then talk. `t` stops it mid-sentence, `y` and `n` answer a question on its screen, `e` ends the chat and `q` quits. macOS asks once whether the terminal may use the microphone.

On a Mac it can also ask by itself, and time the answers:

```bash
uv run python -m tests.fake_luca --say "What time is it?" "Set a timer for ten minutes."
```

With `PRETEND_TOOLS=true` in `.env`, Luca gets a tool that only pretends to send messages, to try out the yes.

## Connect Luca

1. Add `HOST=0.0.0.0` to `.env` and start the helper again, so that Luca can reach it. Everything on your network then can, but gets nowhere without the token.
2. Tell Luca where the helper is, over USB. This copies the token for you; there is nothing to type on Luca:

   ```bash
   cd firmware/luca
   idf.py -DLUCA_HELPER_URL=192.168.1.20:8010 \
     -DLUCA_HELPER_TOKEN="$(sed -n 's/^DEVICE_TOKEN=//p' ../../helper/.env)" build
   idf.py -p PORT flash
   ```

   The address is this computer's and the port; on a Mac, `ipconfig getifaddr en0` tells you the first part. Luca keeps both, also when you flash it again without them. The token is inside that build, so don't pass the build on.
3. On Luca, swipe to the Wi-Fi settings page, tap, and scan the code with your phone. Choose your network, and your town if you like. If Luca already knows the network, leave the password empty.
4. On the Voice page, choose Talk. Then say "Hey Luca, what time is it?"

No sound leaves Luca until it has heard its name. Between Luca and a helper on your own network the sound is not encrypted; a helper on the internet has to use `https`.

On Google's free tier, what you say may be used to improve its products. The helper saves no sound and logs no words.

## Memory

With a `GROQ_API_KEY`, Luca remembers. After each chat, your words from it (not Luca's) go to Groq once, to update a note about you of at most 500 words and to sum up the chat in a line or two. Chats are kept 30 days. Passwords, long numbers and anything about health are taken out in code before saving.

- "What do you remember about me?" and "Forget that I like tea" work by just saying so. The second takes effect once the chat has ended.
- "Forget everything" asks for a yes first.
- `PATCH /v1/settings` with `{"memory": false}` turns it off. See [docs/helper-api.md](../docs/helper-api.md#settings-and-memory).

It is kept in `data/luca.db` on your computer, or in Supabase:

1. Make a free project at [supabase.com](https://supabase.com), in the region nearest to you.
2. Open its SQL editor, paste all of [supabase.sql](supabase.sql) and press Run.
3. Put the project's URL and its secret key in `.env`, as `SUPABASE_URL` and `SUPABASE_SECRET_KEY`.

## Calendar, email, health and weather

Luca can read your Google Calendar, Gmail and Google Health. It can't change anything in them: the six things it may ask for are written down in [`app/apps/composio.py`](app/apps/composio.py), and all of them only read.

1. Make a free account at [composio.dev](https://composio.dev), and connect Google Calendar, Gmail and Google Health there. For the weather, connect OpenWeather too, with a free key from [openweathermap.org](https://openweathermap.org/api); a new key can take some hours to start working.
2. Copy your API key from its dashboard into `.env`, as `COMPOSIO_API_KEY`. You need a `GROQ_API_KEY` too. Keep the Composio key as safe as a password: it can do far more than Luca does with it.
3. Ask: "What's my next meeting?", "Any mail from Priya?", "How did I sleep?", "Will it rain tomorrow?"

For the weather where you live, put your town on Luca's setup page: swipe to the Wi-Fi settings page, tap, and scan the code. Or name a place when you ask.

Your events, emails and health data go to Groq, which answers the question. Only that short answer goes to Google's voice model.

## Longer jobs

"Give me my morning brief", or "Compare these two phones and tell me which to buy", would keep you waiting, so Luca does it in the background. A dot for each step shows how far it is. When it is done Luca tells you, or chimes if the chat is over; then ask "What did you find?" "Cancel that job" stops it. Jobs are kept 7 days.

## Run it on Render

The free plan is enough. Keep no payment card on the account: then Render stops at the free limit instead of charging.

1. Set up Supabase as above. Render keeps no files, so without it Luca forgets at every restart.
2. In Render, choose New, then Blueprint, and this repository. It reads [render.yaml](../render.yaml) and asks for each value in your `.env`.
3. When it is live, open `https://<its address>/health`. It should say `{"ok":true}`, and `/health/db` too.
4. The free plan sleeps after 15 minutes without a visit. Have a free monitor such as [cron-job.org](https://cron-job.org) open `/health` every 5 minutes. To see that it does, wait a quarter of an hour, then:

   ```bash
   curl -H "Authorization: Bearer $OWNER_TOKEN" https://<its address>/v1/status
   ```

   Under `health_visits`, the monitor's `every_s` should be about 300. If `up_s` is small though you deployed nothing, the helper had been asleep.
5. Flash Luca as under "Connect Luca", with `<its address>`, without `https://`, as `LUCA_HELPER_URL`.

It starts again with each push to the branch it follows, after the tests pass. That ends any conversation.

## Before you send a change

```bash
uv run pytest
uv run ruff check . && uv run ruff format --check .
uv run mypy app tests
```

To run the storage tests on a real Postgres too, with Docker:

```bash
tests/postgres.sh start
TEST_SUPABASE=http://127.0.0.1:8124 uv run pytest tests/test_store.py
tests/postgres.sh stop
```

The tests need no network and no keys. `tests/test_attacks.py` tries to get something done without your yes; add to it whenever you touch `app/gate`.

## Songs

> [!WARNING]
> **Songs are for personal use only.** Luca streams them from YouTube without permission from YouTube, which is against its terms of service, and the songs belong to their owners. Don't use this commercially, don't offer it to other people as a service, and don't use it to keep or share copies. You use it at your own risk.

The helper only finds songs, and more like them, on YouTube Music. It sends Luca the song's id, and Luca gets the sound from YouTube by itself, over your Wi-Fi, about 22 MB an hour. So no song passes through Render, whose address YouTube refuses. No account, cookies or proxies are used, and nothing is kept. YouTube may change something or refuse at any time; then Luca goes over to radio. What Luca says to YouTube is at the top of `firmware/luca/main/sound/song.c`.
