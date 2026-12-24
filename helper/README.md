# Luca's helper

The program that lets Luca talk. It passes your voice to Google's `gemini-4-live`, runs tools, and asks you before doing anything that matters. How it fits together is in [ARCHITECTURE.md](../ARCHITECTURE.md); every message is in [docs/helper-api.md](../docs/helper-api.md).

It runs on your own computer for now, on the same Wi-Fi as Luca. A pretend Luca lets you try it without the device.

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

## Before you send a change

```bash
uv run pytest
uv run ruff check . && uv run ruff format --check .
uv run mypy app tests
```

The tests need no network and no keys. `tests/test_attacks.py` tries to get something done without your yes; add to it whenever you touch `app/gate`.
