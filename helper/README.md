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
2. On Luca, swipe to the Wi-Fi settings page, tap, and scan the code with your phone. Choose your network. If Luca already knows it, leave the password empty.
3. Open "Talking to Luca" on that page. The address is this computer's and the port, such as `192.168.1.20:8010`; on a Mac, `ipconfig getifaddr en0` tells you the first part. The token is `DEVICE_TOKEN` from `.env`.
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

## Run it on Render

The free plan is enough. Keep no payment card on the account: then Render stops at the free limit instead of charging.

1. Set up Supabase as above. Render keeps no files, so without it Luca forgets at every restart.
2. In Render, choose New, then Blueprint, and this repository. It reads [render.yaml](../render.yaml) and asks for each value in your `.env`.
3. When it is live, open `https://<its address>/health`. It should say `{"ok":true}`, and `/health/db` too.
4. The free plan sleeps after 15 minutes without a visit. Have a free monitor such as [cron-job.org](https://cron-job.org) open `/health` every 5 minutes.
5. On Luca, change the helper's address to `<its address>`, without `https://`, as under "Connect Luca".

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
> **`microytmusic` is for personal use only.** It streams from YouTube Music without permission from YouTube, which is against its terms of service, and the songs belong to their owners. Don't use it commercially, don't offer it to other people as a service, and don't use it to keep or share copies. You use it at your own risk. It is optional: without it, Luca plays radio.

Radio works by itself. For songs by name, install the optional part. It needs ffmpeg, and with Deno it has a second way to get a song when the first fails. The image for Render has the part and ffmpeg already.

```sh
brew install ffmpeg deno   # deno is optional
uv sync --group songs
```

It finds songs on YouTube Music and passes their sound on without converting it, about 22 MB an hour. It uses no account and no cookies. YouTube may refuse at any time; then Luca goes over to radio.
