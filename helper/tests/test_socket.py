"""The whole helper over a real socket, with a pretend Luca at one end and a scripted model at the other."""

import asyncio
import json
import socket as sockets
from collections.abc import AsyncIterator, Callable, Coroutine
from contextlib import AbstractAsyncContextManager, asynccontextmanager
from dataclasses import dataclass
from pathlib import Path
from typing import Any

import httpx
import pytest
import uvicorn
from websockets.exceptions import ConnectionClosed, InvalidStatus

from app.device.messages import Music, ShowFace, StateChanged
from app.main import create_app
from app.music.radio import Radio, Station
from app.music.songs import Songs
from app.second_brain import Brain
from app.session.conversation import Limits
from app.session.live import Call, LiveFailed, LucaSaid, Speech, YouSaid
from app.tools.core import CORE
from tests.fake_luca import FakeLuca, fake_luca
from tests.scripted import DEVICE, OWNER, ScriptedLive, settings, until
from tests.test_memory import ScriptedBrain

LOUD = b"\x00\x20" * 640
QUIET = bytes(1280)


@dataclass
class Helper:
    url: str
    live: ScriptedLive

    @property
    def device(self) -> str:
        return self.url.replace("http", "ws") + "/v1/device"

    def luca(self, token: str = DEVICE, hello: bool = True) -> AbstractAsyncContextManager[FakeLuca]:
        return fake_luca(self.device, token, hello)


Start = Callable[..., AbstractAsyncContextManager[Helper]]


@pytest.fixture
def start() -> Start:
    @asynccontextmanager
    async def run(
        limits: Limits | None = None, brain: Brain | None = None, radio: Radio | None = None, **more: Any
    ) -> AsyncIterator[Helper]:
        live = ScriptedLive()
        app = create_app(
            settings(**more),
            live.open,
            limits=limits or Limits(tick=0.01),
            hello_within=0.3,
            brain=brain,
            radio=radio,
            songs=Songs(object()),  # so that none of these go to the network
        )
        with sockets.socket() as listening:
            listening.bind(("127.0.0.1", 0))
            server = uvicorn.Server(uvicorn.Config(app, log_level="error"))
            serving: Coroutine[Any, Any, None] = server.serve([listening])
            task = asyncio.create_task(serving)
            await until(lambda: server.started)
            try:
                yield Helper(f"http://127.0.0.1:{listening.getsockname()[1]}", live)
            finally:
                server.should_exit = True
                await task

    return run


def types(luca: FakeLuca) -> list[str]:
    return [m.type for m in luca.got]


async def talk(luca: FakeLuca) -> None:
    await luca.hey_luca()
    await until(lambda: "session.ready" in types(luca))


async def test_a_timer_by_voice(start: Start) -> None:
    """The example in docs/helper-api.md."""
    async with start() as helper, helper.luca() as luca:
        await luca.hey_luca()
        await luca.speak(LOUD)  # before anyone is ready: kept, not lost
        await until(lambda: "session.ready" in types(luca))
        await until(lambda: helper.live.heard == LOUD)
        assert {t["name"] for t in helper.live.tools} == {t.name for t in CORE} | {
            "find",
            "forget_everything",
            "music",
        }

        helper.live.do(YouSaid("25 minute timer"), Call("g1", "timer", {"action": "start", "seconds": 1500}))
        await until(lambda: helper.live.answers)
        assert helper.live.answers == [("g1", {"output": "Timer running, 25:00"})]
        helper.live.say("Okay, 25 minutes!", ms=100)
        await until(lambda: "voice.end" in types(luca))
        await luca.goodbye()
        assert len(luca.voice) == 4800
        assert types(luca) == ["welcome", "session.ready", "tool.call", "voice.start", "voice.end"]


async def test_the_owner_plays_music(start: Start) -> None:
    async with start(radio=OneStation()) as helper, owner(helper) as web:
        jazz = {"query": "jazz", "kind": "radio"}
        assert (await web.post("/v1/music/player/play", json=jazz)).json()["error"]["code"] == "luca_offline"
        async with helper.luca() as luca:
            await until(lambda: "welcome" in types(luca))
            assert (await web.post("/v1/music/player/play", json=jazz)).json() == {"title": "jazz FM"}
            assert (await web.post("/v1/music/player/stop")).json() == {"ok": True}
            await until(lambda: "music.control" in types(luca))
        web.headers.pop("authorization")
        assert (await web.post("/v1/music/player/stop")).status_code == 401


class OneStation(Radio):
    async def find(self, query: str, kind: Any) -> list[Station]:
        return [Station("r1", f"{query} FM", "http://r1.example/live")]


async def test_music_plays_and_the_chat_makes_room_for_it(start: Start) -> None:
    limits = Limits(tick=0.01, after_last_words=0.05)  # without this it would listen for 8 more seconds
    async with start(limits, radio=OneStation()) as helper, helper.luca() as luca:
        await talk(luca)
        helper.live.do(
            YouSaid("Play jazz"), Call("g1", "music", {"action": "play", "query": "Jazz", "kind": "radio"})
        )
        await until(lambda: helper.live.answers)
        assert "Jazz FM" in helper.live.answers[0][1]["output"]
        assert luca.state.music and luca.state.music.playing
        helper.live.say("Here's Jazz FM!")
        await until(lambda: "session.close" in types(luca))
        assert types(luca)[-4:] == ["music.play", "voice.start", "voice.end", "session.close"]


async def test_thinking_face_after_a_second(start: Start) -> None:
    async with start(Limits(tick=0.01, thinking=0.1)) as helper, helper.luca() as luca:
        await talk(luca)
        await asyncio.sleep(0.2)
        assert "face" not in types(luca)  # nobody has asked anything
        helper.live.do(YouSaid("What's in the news?"))
        await until(lambda: "face" in types(luca))
        helper.live.say("Lots!")
        await until(lambda: "voice.end" in types(luca))
        await asyncio.sleep(0.2)
        assert types(luca).count("face") == 1


async def test_the_thinking_face_stays_while_a_tool_works(start: Start) -> None:
    class Slow(OneStation):
        async def find(self, query: str, kind: Any) -> list[Station]:
            await asyncio.sleep(0.6)
            return await super().find(query, kind)

    limits = Limits(tick=0.01, thinking=0.05, thinking_shown=0.2)
    async with start(limits, radio=Slow()) as helper, helper.luca() as luca:
        await talk(luca)
        helper.live.do(YouSaid("Play jazz"), Call("g1", "music", {"action": "play", "kind": "radio"}))
        await until(lambda: luca.got[-1].type == "face")
        helper.live.do(Speech(bytes(480)), LucaSaid("On it!"))  # and no end of it, as Google does
        await until(lambda: "music.play" in types(luca))
        assert types(luca)[types(luca).index("voice.start") :].count("face") >= 2


async def test_a_sign_that_you_were_heard_before_the_words_are_known(start: Start) -> None:
    async with start(Limits(tick=0.01, thinking=0.1)) as helper, helper.luca() as luca:
        await talk(luca)
        for _ in range(8):  # the end of "Hey Luca"
            await luca.speak(LOUD)
        await asyncio.sleep(0.2)
        assert "face" not in types(luca)
        for _ in range(12):
            await luca.speak(LOUD)
        await until(lambda: "face" in types(luca))
        await luca.speak(LOUD)  # you were not done
        await until(lambda: types(luca).count("face") == 2)
        assert [m.seconds for m in luca.got if isinstance(m, ShowFace)] == [2, 0.5]
        del helper


async def test_the_status_tells_who_looks_in(start: Start) -> None:
    async with start() as helper, owner(helper) as web:
        for _ in range(2):
            await web.get("/health", headers={"user-agent": "cron"})
        found = (await web.get("/v1/status")).json()
        assert found["up_s"] == 0
        assert found["health_visits"] == {"cron": {"last_s_ago": 0, "every_s": 0, "longest_gap_s": 0}}


async def test_hangs_up_after_quiet(start: Start) -> None:
    async with start(Limits(tick=0.01, quiet=0.2)) as helper, helper.luca() as luca:
        await talk(luca)
        helper.live.say("Hello!", ms=200)  # the quiet only starts once this has been played
        await asyncio.sleep(0.3)
        assert "session.close" not in types(luca)
        await until(lambda: "session.close" in types(luca))
        assert luca.got[-1].model_dump() == {"type": "session.close", "session": "s1", "reason": "quiet"}


@pytest.mark.parametrize(
    ("playing", "answer", "soon"),
    [(True, "Full volume!", True), (True, "Which song?", False), (False, "Full volume!", False)],
)
async def test_music_does_not_wait_long(start: Start, playing: bool, answer: str, soon: bool) -> None:
    async with start(Limits(tick=0.01, quiet_for_music=0.1)) as helper, helper.luca() as luca:
        await talk(luca)
        luca.state.music = Music(title="Khat", playing=playing)
        await luca.send(StateChanged(state=luca.state))
        await asyncio.sleep(0.3)
        assert "session.close" not in types(luca)  # you have not said anything yet
        helper.live.do(YouSaid("Max volume"))
        helper.live.say(answer)
        await until(lambda: "voice.end" in types(luca))
        await asyncio.sleep(0.5)
        assert ("session.close" in types(luca)) == soon


async def test_does_not_hang_up_while_you_speak(start: Start) -> None:
    limits = Limits(tick=0.01, quiet=0.2, still_speaking=0.1, quiet_at_most=0.6)
    async with start(limits) as helper, helper.luca() as luca:
        await talk(luca)
        for _ in range(10):
            await luca.speak(LOUD)
            await asyncio.sleep(0.04)
        assert "session.close" not in types(luca)
        for _ in range(20):  # but noise without words doesn't hold the line for ever
            await luca.speak(LOUD)
            await asyncio.sleep(0.04)
        assert "session.close" in types(luca)
        del helper


async def test_says_goodbye_when_time_is_up(start: Start) -> None:
    limits = Limits(tick=0.01, goodbye=0.1, longest=0.3)
    async with start(limits) as helper, helper.luca() as luca:
        await talk(luca)
        await until(lambda: helper.live.notes)
        await until(lambda: "session.close" in types(luca))
        assert "goodbye" in helper.live.notes[0]


async def test_a_tap_stops_it_and_the_rest_is_dropped(start: Start) -> None:
    async with start() as helper, helper.luca() as luca:
        await talk(luca)
        helper.live.do(Speech(bytes(48_000)), LucaSaid("Once upon a time"))
        await until(lambda: len(luca.voice) == 48_000)
        await luca.speak(LOUD)
        await luca.tap()
        await until(lambda: "voice.stop" in types(luca))
        helper.live.say("and they lived")
        await asyncio.sleep(0.05)
        assert len(luca.voice) == 48_000
        assert not helper.live.heard  # it doesn't listen to itself
        await luca.speak(LOUD)
        await until(lambda: helper.live.heard)
        helper.live.say("Yes?")
        await until(lambda: len(luca.voice) > 48_000)


async def test_the_backup_model(start: Start) -> None:
    async with start() as helper, helper.luca() as luca:
        helper.live.failing = {"gemini-4-live": LiveFailed("starting", "gone")}
        await talk(luca)
        assert helper.live.models == ["gemini-4-live", "gemini-3.8-live"]


async def test_out_of_talk(start: Start) -> None:
    async with start() as helper, helper.luca() as luca:
        failed = LiveFailed("limit_reached", "quota")
        helper.live.failing = {"gemini-4-live": failed, "gemini-3.8-live": failed}
        await luca.hey_luca()
        await until(lambda: "session.close" in types(luca))
        assert luca.got[1].model_dump() == {
            "type": "error", "code": "limit_reached", "message": "I've run out of talk for now.", "retry": False,
        }  # fmt: skip


async def test_the_model_drops_out_midway(start: Start) -> None:
    async with start() as helper, helper.luca() as luca:
        await talk(luca)
        helper.live.do(LiveFailed("starting", "lost"))
        await until(lambda: "session.close" in types(luca))
        assert types(luca)[-2:] == ["error", "session.close"]
        await luca.hey_luca("s2")
        await until(lambda: types(luca).count("session.ready") == 2)


async def test_luca_does_not_answer_a_tool(start: Start) -> None:
    async with start() as helper, helper.luca() as luca:
        await talk(luca)
        luca.answers_tools = False
        helper.live.do(Call("g1", "timer", {"action": "stop"}))
        await until(lambda: helper.live.answers)
        assert helper.live.answers[0][1] == {"error": "Luca's screen did not answer."}


async def test_a_question_on_the_screen(start: Start) -> None:
    async with start(pretend_tools=True) as helper, helper.luca() as luca:
        await talk(luca)
        helper.live.do(Call("g1", "send_message", {"to": "Riya", "text": "Hi"}))
        await until(lambda: "confirm.ask" in types(luca))
        await luca.answer(True)
        await until(lambda: helper.live.notes)
        assert helper.live.notes == ["Done: Sent to Riya."]
        assert "confirm.close" in types(luca)


async def test_misses_and_use_are_kept(start: Start, tmp_path: Path) -> None:
    async with start() as helper:
        async with helper.luca() as luca:
            await talk(luca)
            helper.live.do(Call("g1", "find", {"request": "order a pizza"}))
            await until(lambda: helper.live.answers)
            helper.live.say("I can't yet.", ms=40)
            await until(lambda: luca.voice)
        owner = {"Authorization": f"Bearer {OWNER}"}
        async with httpx.AsyncClient(base_url=helper.url, headers=owner) as web:
            async with asyncio.timeout(3):
                while (status := (await web.get("/v1/status")).json())["online"] or not status["usage"]:
                    await asyncio.sleep(0.01)
        assert status["usage"] == {"sessions": 1, "voice_bytes": 1924}


# Memory


def owner(helper: Helper) -> httpx.AsyncClient:
    return httpx.AsyncClient(base_url=helper.url, headers={"Authorization": f"Bearer {OWNER}"})


async def test_remembers_in_the_next_chat_and_forgets_after_a_yes(start: Start) -> None:
    brain = ScriptedBrain(add=["The user loves tea."], summary="Talked about tea.")
    async with start(brain=brain) as helper, helper.luca() as luca, owner(helper) as web:
        await talk(luca)
        assert "remember nothing" in helper.live.context
        helper.live.do(YouSaid("I love"), YouSaid(" tea"))
        helper.live.say("Nice, me too!")  # not among the words that are learned from
        helper.live.do(YouSaid("Bye bye"))
        await until(lambda: "voice.end" in types(luca))
        await asyncio.sleep(0.05)
        await luca.goodbye()
        await until(lambda: brain.asked)
        assert brain.asked[0].endswith("The user said:\n- I love tea\n- Bye bye")
        while not (kept := (await web.get("/v1/memory")).json())["chats"]:
            await asyncio.sleep(0.01)
        assert (kept["about_you"], kept["chats"][0]["summary"]) == (
            "The user loves tea.",
            "Talked about tea.",
        )

        luca.got.clear()
        await talk(luca)
        assert "The user loves tea." in helper.live.context
        helper.live.do(Call("g1", "forget_everything", {}))
        await until(lambda: "confirm.ask" in types(luca))
        assert (await web.get("/v1/memory")).json()["about_you"]  # not before the yes
        helper.live.say("Forget everything about you?")
        await asyncio.sleep(0.05)
        helper.live.do(YouSaid("Yes, please"))
        await until(lambda: helper.live.notes)
        assert helper.live.notes[0].startswith("Done: Everything is forgotten")
        assert (await web.get("/v1/memory")).json() == {"about_you": "", "chats": []}
        await luca.goodbye()
        await asyncio.sleep(0.05)
        assert len(brain.asked) == 1  # and the chat that asked for it is not kept


async def test_the_owner_sees_and_changes_the_memory(start: Start) -> None:
    async with start(brain=ScriptedBrain()) as helper, owner(helper) as web:
        reply = await web.put("/v1/memory/about-you", json={"text": "Loves tea.\nPassword: blue."})
        assert reply.json() == {"text": "Loves tea."}
        for wrong in (
            await web.put("/v1/memory/about-you", json={"text": "tea " * 501}),
            await web.put("/v1/memory/about-you", json={}),
            await web.delete("/v1/memory"),
        ):
            assert (wrong.status_code, wrong.json()["error"]["code"]) == (400, "bad_request")
        assert (await web.delete("/v1/memory/chats/7")).status_code == 404
        assert (await web.delete("/v1/memory?confirm=yes")).json() == {"ok": True}
        assert (await web.get("/v1/memory")).json() == {"about_you": "", "chats": []}
        for path in ("/v1/memory", "/v1/settings"):
            nobody = {"Authorization": ""}
            assert (await web.get(path, headers=nobody)).status_code == 401


async def test_settings_change_at_once_and_are_kept(start: Start, tmp_path: Path) -> None:
    file = tmp_path / "luca.db"
    async with start(data_file=file) as helper, owner(helper) as web:
        first = (await web.get("/v1/settings")).json()
        changed = await web.patch("/v1/settings", json={"voice_model": "other-model", "memory": False})
        assert changed.json() == first | {"voice_model": "other-model", "memory": False}
        for wrong in ({"voice": 3}, {"voice": "../x"}, {"google_api_key": "x"}, {"memory": "no"}):
            assert (await web.patch("/v1/settings", json=wrong)).status_code == 400
        async with helper.luca() as luca:
            await talk(luca)
            assert helper.live.models == ["other-model"]
    async with start(data_file=file) as helper, owner(helper) as web:
        assert (await web.get("/v1/settings")).json()["voice_model"] == "other-model"
        await web.patch("/v1/settings", json={"voice_model": None, "memory": None})
        assert (await web.get("/v1/settings")).json() == first


async def test_talks_on_without_its_store(start: Start) -> None:
    away = {"supabase_url": "http://127.0.0.1:9", "supabase_secret_key": "x"}
    async with start(brain=ScriptedBrain(), **away) as helper, helper.luca() as luca, owner(helper) as web:
        await talk(luca)
        assert "cannot remember" in helper.live.context
        helper.live.do(YouSaid("I really love tea"))
        helper.live.say("Me too!")
        await until(lambda: "voice.end" in types(luca))
        assert (await web.get("/health")).status_code == 200
        assert (await web.get("/health/db")).status_code == 503
        assert (await web.get("/v1/memory")).status_code == 503


# Signing in and connecting


async def test_health_is_open_and_the_rest_is_not(start: Start) -> None:
    async with start() as helper, httpx.AsyncClient(base_url=helper.url) as web:
        assert (await web.get("/health")).json() == {"ok": True}
        assert (await web.get("/health/db")).json() == {"ok": True}
        for token in ("x", DEVICE, OWNER + "x"):  # Luca's token opens nothing else
            reply = await web.get("/v1/status", headers={"Authorization": f"Bearer {token}"})
            assert (reply.status_code, reply.json()["error"]["code"]) == (401, "bad_token")
        await web.get("/v1/status")
        await web.get("/v1/status")
        assert (await web.get("/v1/status")).status_code == 429
        with pytest.raises(InvalidStatus):
            async with helper.luca("wrong"):
                pass
        # Whoever has the right token is let in all the same.
        assert (await web.get("/v1/status", headers={"Authorization": f"Bearer {OWNER}"})).status_code == 200
        async with helper.luca():
            pass


async def closed_with(luca: FakeLuca) -> int:
    with pytest.raises(ConnectionClosed) as closed:
        async with asyncio.timeout(2):
            while True:
                await luca.send_raw("{}")
                await asyncio.sleep(0.01)
    assert closed.value.rcvd
    return closed.value.rcvd.code


async def test_wrong_token(start: Start) -> None:
    async with start() as helper, helper.luca(token=OWNER, hello=False) as luca:
        assert await closed_with(luca) == 4003


async def test_no_hello(start: Start) -> None:
    async with start() as helper, helper.luca(hello=False) as luca:
        await asyncio.sleep(0.4)
        assert await closed_with(luca) == 4001


async def test_too_old(start: Start) -> None:
    async with start() as helper, helper.luca(hello=False) as luca:
        await luca.send_raw(json.dumps({"type": "hello", "protocol": 0, "firmware": "old"}))
        await asyncio.sleep(0.05)
        assert await closed_with(luca) == 4010


async def test_a_newer_connection_wins(start: Start) -> None:
    async with start() as helper, helper.luca() as old:
        await until(lambda: old.got)
        async with helper.luca() as new:
            await until(lambda: new.got)
            assert await closed_with(old) == 4008
            await talk(new)


async def test_odd_messages_do_no_harm(start: Start) -> None:
    async with start() as helper, helper.luca() as luca:
        await luca.send_raw('{"type": "dance", "steps": 3}')  # from the future: ignored
        for odd in (
            "not json",
            "[]",
            '{"type": "session.start"}',
            b"\x07",
            bytes(9000),
            b"\x01\x00\x00\x00\x01",
        ):
            await luca.send_raw(odd)
        await talk(luca)
        assert types(luca) == ["welcome", "error", "error", "error", "session.ready"]


async def test_each_of_lucas_own_tools_by_voice(start: Start) -> None:
    calls: list[tuple[str, dict[str, Any], str]] = [
        (
            "alarm",
            {"action": "set", "time": "07:30", "days": ["mon"], "label": "Gym"},
            "Alarm set: 07:30 Gym",
        ),
        ("alarm", {"action": "list"}, "1: 07:30 Gym"),
        ("alarm", {"action": "off", "alarm": 1}, "Deleted"),
        ("undo", {}, "It is back as it was"),
        ("alarm", {"action": "list"}, "1: 07:30 Gym"),
        ("stopwatch", {"action": "start"}, "Stopwatch at 0:12"),
        ("roll", {"what": "coin"}, "It landed on heads"),
        ("settings", {"volume": 80}, "volume is 80"),
        ("settings", {"quiet": False}, "quiet is False"),
    ]
    refused: list[tuple[str, dict[str, Any]]] = [
        ("alarm", {"action": "set"}),
        ("alarm", {"action": "set", "time": "25:00"}),
        ("alarm", {"action": "off"}),
        ("settings", {}),
        ("settings", {"volume": 80, "brightness": 20}),
        ("settings", {"theme": "Red"}),
    ]
    async with start() as helper, helper.luca() as luca:
        await talk(luca)
        for i, (name, args, said) in enumerate(calls):
            helper.live.do(Call(f"c{i}", name, args))
            await until(lambda i=i: len(helper.live.answers) > i)
            assert helper.live.answers[i][1] == {"output": said}
        for i, (name, args) in enumerate(refused, len(calls)):
            helper.live.do(Call(f"c{i}", name, args))
            await until(lambda i=i: len(helper.live.answers) > i)
            assert "error" in helper.live.answers[i][1]
