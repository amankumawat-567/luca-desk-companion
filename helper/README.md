# Luca's helper

The program that lets Luca talk. It passes your voice to Google's `gemini-4-live`, runs tools, and asks you before doing anything that matters. How it fits together is in [ARCHITECTURE.md](../ARCHITECTURE.md); every message is in [docs/helper-api.md](../docs/helper-api.md).

It runs on your own computer for now. Luca itself can't connect to it yet, so a pretend Luca stands in.

## Try it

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

On Google's free tier, what you say may be used to improve its products. The helper saves no sound and logs no words.

## Before you send a change

```bash
uv run pytest
uv run ruff check . && uv run ruff format --check .
uv run mypy app tests
```

The tests need no network and no keys. `tests/test_attacks.py` tries to get something done without your yes; add to it whenever you touch `app/gate`.
