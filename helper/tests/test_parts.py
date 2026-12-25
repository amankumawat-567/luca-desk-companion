"""The small parts on their own."""

import json
import re
from datetime import datetime
from pathlib import Path
from typing import Any, get_args

import pytest
from google.genai import types

from app.auth import SignIn
from app.device import messages, sound
from app.device.messages import State
from app.gate.answers import read_answer
from app.memory.memory import Known
from app.session import context
from app.session.hearing import Hearing
from app.session.live import (
    Call,
    CallsDropped,
    Interrupted,
    LucaSaid,
    Speech,
    SpeechDone,
    YouSaid,
    _config,
    _failed,
    read,
)
from app.settings import load_settings
from app.store.base import Chat
from app.tools.core import CORE

DOC = Path(__file__).parents[2] / "docs" / "helper-api.md"

FROM_LUCA: list[dict[str, Any]] = [
    {"type": "hello", "protocol": 1, "firmware": "2.0", "sound": ["pcm"], "state": {}},
    {"type": "state", "state": {"battery": 82, "charging": True, "page": "clock", "mood": "sad", "volume": 60,
     "quiet": False, "music": {"title": "Radio", "playing": True}, "timers": [{"label": "tea", "seconds_left": 60, "paused": False}],
     "alarms": [{"id": 1, "time": "06:00", "days": ["mon"], "label": "gym", "on": True}]}},
    {"type": "session.start", "session": "s1", "state": {"time": "2026-12-24T21:00:00+05:30"}},
    {"type": "session.end", "session": "s1", "reason": "swipe"},
    {"type": "interrupt", "session": "s1", "turn": 2},
    {"type": "tool.result", "call": "c1", "ok": True, "text": "Timer running, 25:00"},
    {"type": "confirm.answer", "confirm": "q1", "yes": True},
    {"type": "event", "name": "timer.ended", "data": {}},
    {"type": "music.event", "name": "ended", "track_id": "yt_1", "at": 213.0},
]  # fmt: skip

FROM_HELPER: list[dict[str, Any]] = [
    {"type": "welcome", "protocol": 1, "time": "2026-12-24T21:00:00+05:30"},
    {"type": "session.ready", "session": "s1"},
    {"type": "session.close", "session": "s1", "reason": "quiet"},
    {"type": "face", "name": "thinking", "seconds": 8.0},
    {"type": "voice.start", "session": "s1", "turn": 1},
    {"type": "voice.end", "session": "s1", "turn": 1},
    {"type": "voice.stop", "session": "s1", "turn": 1},
    {"type": "tool.call", "session": "s1", "call": "c1", "name": "timer.start", "args": {"seconds": 1500}},
    {"type": "confirm.ask", "confirm": "q1", "text": "Send to Riya: Hi", "seconds": 20},
    {"type": "confirm.close", "confirm": "q1"},
    {"type": "job", "job": "j1", "name": "Plan my day", "done": 1, "of": 3, "status": "running"},
    {"type": "chime", "reason": "done"},
    {
        "type": "music.play",
        "track": {
            "track_id": "yt_1",
            "source": "youtube",
            "title": "Song",
            "artist": "Artist",
            "seconds": 213,
        },
        "url": "https://example.com/a.aac",
        "at": 0.0,
    },
    {"type": "music.control", "action": "pause"},
    {"type": "mood.nudge", "by": 5},
    {"type": "error", "code": "starting", "message": "Try me in a minute.", "retry": True},
]


@pytest.mark.parametrize("message", FROM_LUCA, ids=lambda m: m["type"])
def test_messages_from_luca(message: dict[str, Any]) -> None:
    read_back = messages.read_from_luca(json.dumps(message))
    assert (
        read_back and json.loads(read_back.model_dump_json(exclude_none=True, exclude_unset=True)) == message
    )


@pytest.mark.parametrize("message", FROM_HELPER, ids=lambda m: m["type"])
def test_messages_from_the_helper(message: dict[str, Any]) -> None:
    read_back = messages.read_from_helper(json.dumps(message))
    assert read_back and json.loads(read_back.model_dump_json(exclude_none=True)) == message


def test_every_message_in_the_document_is_covered() -> None:
    text = DOC.read_text()

    def listed(start: str, end: str) -> set[str]:
        rows = re.findall(r"^\| (`[^|]+) \|", text.split(start)[1].split(end)[0], re.M)
        return {name for row in rows for name in re.findall(r"`([^`]+)`", row)} - {"type"}

    def known(union: Any) -> set[str]:
        return {m.model_fields["type"].default for m in get_args(get_args(union)[0])}

    assert (
        listed("### From Luca", "### From the helper")
        == known(messages.FromLuca)
        == {m["type"] for m in FROM_LUCA}
    )
    helper = listed("### From the helper", "### Tools that run on Luca")
    assert helper == known(messages.FromHelper) == {m["type"] for m in FROM_HELPER}


@pytest.mark.parametrize(
    "text",
    [
        '{"type":"confirm.answer","confirm":"q1","yes":"yes"}',  # only a real true
        '{"type":"state","state":{"battery":300}}',
        '{"type":"state","state":{"alarms":[{"id":1,"time":"25:00"}]}}',
        '{"type":"session.start","session":""}',
        "null",
    ],
)
def test_wrong_messages(text: str) -> None:
    with pytest.raises(messages.BadMessage):
        messages.read_from_luca(text)


def test_sound_frames() -> None:
    assert sound.pack(sound.VOICE, 258, b"\x01\x02") == b"\x02\x00\x02\x01\x01\x02"
    assert sound.unpack(b"\x01\x00\x02\x01\x01\x02") == sound.SoundFrame(
        sound.FROM_MICROPHONE, 258, b"\x01\x02"
    )
    assert sound.unpack(b"\x01\x01\x02\x01\x01\x02") is None  # Opus, not yet


@pytest.mark.parametrize(
    ("said", "meant"),
    [
        ("Yes!", "yes"), ("yes please, Luca", "yes"), ("Theek hai", "yes"), ("ठीक है।", "yes"), ("जी हाँ", "yes"),
        ("No", "no"), ("don’t do it", "no"), ("nahi", "no"), ("मत भेजो", "no"), ("yes, wait", "no"),
        ("yes to all of them", "unclear"), ("go", "unclear"), ("yesterday", "unclear"),
        ("", "nothing"), ("hmm...", "nothing"), ("Luca?", "nothing"),
    ],
)  # fmt: skip
def test_answers(said: str, meant: str) -> None:
    assert read_answer(said) == meant


def test_sign_in_locks_out_and_lets_back_in() -> None:
    now = [0.0]
    sign_in = SignIn(lambda: now[0])
    for _ in range(5):
        assert not sign_in.locked_out("a")
        assert not sign_in.check("a", "Bearer nope", "secret")
    assert sign_in.locked_out("a") and not sign_in.locked_out("b")
    now[0] = 61
    assert not sign_in.locked_out("a") and sign_in.check("a", "Bearer secret", "secret")
    assert not sign_in.check("a", None, "secret")


def test_the_right_token_gets_in_whoever_else_is_guessing() -> None:
    sign_in = SignIn(lambda: 0.0)
    looks = [sign_in.look("a", "Bearer nope", "secret") for _ in range(6)]
    assert looks == ["wrong"] * 5 + ["slow_down"]
    assert sign_in.look("a", "Bearer secret", "secret") == "ok"


def test_hearing_tells_speech_from_a_noisy_room() -> None:
    hearing = Hearing()

    def level(n: int) -> bytes:
        return n.to_bytes(2, "little", signed=True) * 320

    for i in range(3000):
        hearing.hear(level(250), i / 50)
    assert hearing.last_loud is None
    hearing.hear(level(2000), 100)
    assert hearing.last_loud == 100


KNOWN = Known(
    True, "Loves tea.", [Chat(1, datetime.fromisoformat("2026-12-24T06:00:00+00:00"), "Talked about trains.")]
)


def test_context_is_small_and_true() -> None:
    state = State.model_validate(
        FROM_LUCA[1]["state"] | {"time": "2026-12-24T21:00:00+05:30", "town": "Pune, India"}
    )
    text = context.build(state, datetime.now().astimezone(), KNOWN)
    for part in (
        "Thursday 24 December 2026, 21:00",
        "lives in Pune, India",
        "Battery: 82%, charging",
        "tea: 1 minutes and 0 seconds left",
        "06:00 gym (mon)",
        "a little down",
    ):
        assert part in text
    assert "Loves tea." in text and "- 24 December: Talked about trains." in text
    assert len(text) / 4 < 800  # tokens, roughly
    assert "remember nothing" in context.build(state, datetime.now().astimezone(), Known(True))
    assert "cannot remember" in context.build(state, datetime.now().astimezone(), Known())
    assert len(json.dumps([t.declaration() for t in CORE])) / 4 < 1200


def test_reading_googles_messages() -> None:
    message = types.LiveServerMessage.model_validate(
        {
            "server_content": {
                "input_transcription": {"text": "hi"},
                "model_turn": {"parts": [{"inline_data": {"data": b"\1\2", "mime_type": "audio/pcm"}}]},
                "output_transcription": {"text": "hello"},
                "turn_complete": True,
            },
            "tool_call": {"function_calls": [{"id": "g1", "name": "timer", "args": {"action": "check"}}]},
        }
    )
    assert read(message) == [
        YouSaid("hi"), Speech(b"\1\2"), LucaSaid("hello"), SpeechDone(), Call("g1", "timer", {"action": "check"}),
    ]  # fmt: skip
    message = types.LiveServerMessage.model_validate(
        {"server_content": {"interrupted": True}, "tool_call_cancellation": {"ids": ["g1"]}}
    )
    assert read(message) == [Interrupted(), CallsDropped(["g1"])]


def test_googles_config_takes_our_tools() -> None:
    config = _config("hi", [t.declaration() for t in CORE], "Zephyr", google_search=True)
    assert config.tools and len(config.tools) == 2
    assert config.context_window_compression  # or a long chat runs into the limit
    assert _failed(RuntimeError("quota exceeded")).code == "limit_reached"
    assert _failed(OSError("no network")).code == "starting"


def test_missing_settings_stop_the_start(monkeypatch: pytest.MonkeyPatch, tmp_path: Path) -> None:
    monkeypatch.chdir(tmp_path)
    for name in ("DEVICE_TOKEN", "OWNER_TOKEN", "LINK_SECRET", "GOOGLE_API_KEY"):
        monkeypatch.delenv(name, raising=False)
    monkeypatch.setenv("DEVICE_TOKEN", "too-short-a-secret")
    with pytest.raises(SystemExit) as stopped:
        load_settings()
    said = str(stopped.value)
    assert all(name in said for name in ("DEVICE_TOKEN", "OWNER_TOKEN", "LINK_SECRET", "GOOGLE_API_KEY"))
    assert "too-short" not in said
