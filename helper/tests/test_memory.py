"""What Luca remembers, what it must not, and how it forgets."""

import asyncio
from datetime import UTC, datetime
from typing import Any

import httpx
import pytest

from app.memory.keep import must_not_keep, safe
from app.memory.memory import Memory
from app.second_brain import BrainFailed, SecondBrain
from app.session import context
from app.store.base import StoreFailed
from app.store.sqlite import SqliteStore

NOW = datetime(2026, 12, 25, 9, tzinfo=UTC)
SAID = ["My sister is called Priya and I love tea"]


class ScriptedBrain:
    def __init__(self, **answer: Any) -> None:
        self.answer: dict[str, Any] = answer
        self.asked: list[str] = []
        self.hold = asyncio.Event()
        self.hold.set()

    async def ask(self, instructions: str, text: str) -> dict[str, Any]:
        self.asked.append(text)
        await self.hold.wait()
        if "error" in self.answer:
            raise BrainFailed("away")
        return self.answer


async def learn(memory: Memory, said: list[str] = SAID, age: int = 0) -> None:
    await memory.learn(said, NOW, datetime.now(UTC), NOW, age)


@pytest.mark.parametrize(
    "text",
    [
        "Their password is hunter2.",
        "The Wi-Fi pass word is blue",
        "PIN 4821",
        "Card 4111 1111 1111 1111",
        "Aadhaar ends in 12",
        "Phone: +91 98765 43210",
        "Account 004512345678",
        "Uses sk4f9aB27cQx81",
        "The OTP was 1234",
        "Has diabetes.",
        "Takes tablets at night",
        "Was diagnosed last year",
        "Feeling depressed lately",
        "Priya is pregnant",
        "Uski dawai subah hai",
        "उसका पासवर्ड नीला है",
        "माँ बीमार हैं",
    ],
)
def test_never_kept(text: str) -> None:
    assert must_not_keep(text)
    assert safe(f"Likes tea. {text}") == "Likes tea."


@pytest.mark.parametrize(
    "text",
    [
        "Name: Riya.",
        "Sister Priya, born on 12 May 1998.",
        "Flies to Goa on 2026-12-30.",
        "Exam on 14/02/2027 at 10:30.",
        "Works on a robot called Luca, with 3 friends.",
        "Likes the spinning wheel, painting and pinball.",
        "Wants to be called boss.",
        "Lives in Pune, runs 5 km in 25 minutes.",
        "चाय पसंद है।",
    ],
)
def test_ordinary_things_are_kept(text: str) -> None:
    assert safe(text) == text


def test_the_note_stays_short() -> None:
    long = "\n".join(f"Fact number {i} is here." for i in range(150))
    assert len(safe(long).split()) == 500


async def test_a_fact_is_known_in_the_next_chat() -> None:
    brain = ScriptedBrain(add=["Sister: Priya.", "Loves tea."], summary="Talked about family.")
    memory = Memory(SqliteStore(":memory:"), brain)
    assert not memory.known().able
    await memory.load()
    assert memory.known().able and not memory.known().about_you
    await learn(memory)
    known = memory.known()
    assert known.about_you == "Sister: Priya.\nLoves tea."
    assert [c.summary for c in known.chats] == ["Talked about family."]
    assert "Friday 25 December 2026" in brain.asked[0] and SAID[0] in brain.asked[0]

    brain.answer = {"add": ["Loves tea."], "summary": ""}  # known already
    await learn(memory)
    assert "1: Sister: Priya.\n2: Loves tea." in brain.asked[1]
    assert (memory.known().about_you, len(memory.known().chats)) == ("Sister: Priya.\nLoves tea.", 1)


async def test_what_the_model_suggests_is_checked() -> None:
    brain = ScriptedBrain(
        add=["Loves tea.", "Password: hunter2.", 3, None], remove=["x"], summary="Asked about a fever."
    )
    memory = Memory(SqliteStore(":memory:"), brain)
    await learn(memory)
    assert (memory.known().about_you, memory.known().chats) == ("Loves tea.", [])


async def test_forgetting_everything_covers_the_chat_that_asked_for_it() -> None:
    brain = ScriptedBrain(add=["Loves tea."], summary="Talked about tea.")
    store = SqliteStore(":memory:")
    memory = Memory(store, brain)
    await learn(memory)
    age = memory.known().age
    await memory.forget_everything()
    await learn(memory, age=age)
    assert (await store.about_you(), await store.chats(9), len(brain.asked)) == ("", [], 1)
    assert not memory.known().about_you


async def test_forgetting_while_a_chat_is_being_summed_up() -> None:
    brain = ScriptedBrain(add=["Loves tea."], summary="Talked about tea.")
    store = SqliteStore(":memory:")
    memory = Memory(store, brain)
    brain.hold.clear()
    learning = asyncio.create_task(learn(memory))
    while not brain.asked:
        await asyncio.sleep(0)
    forgetting = asyncio.create_task(memory.forget_everything())
    await asyncio.sleep(0)
    brain.hold.set()
    await asyncio.gather(learning, forgetting)
    assert (await store.about_you(), await store.chats(9)) == ("", [])


async def test_nothing_is_lost_when_something_is_away(monkeypatch: pytest.MonkeyPatch) -> None:
    store = SqliteStore(":memory:")
    await store.set_about_you("Loves tea.")
    brain = ScriptedBrain(error=True)
    memory = Memory(store, brain)
    await learn(memory)
    assert await store.about_you() == "Loves tea."

    async def away() -> str:
        raise StoreFailed("away")

    monkeypatch.setattr(store, "about_you", away)
    brain.answer = {"add": ["Only this."], "summary": "x y z"}
    await learn(memory)  # could not read the old note, so it must not write a new one over it
    monkeypatch.undo()
    assert await store.about_you() == "Loves tea."


async def test_forgetting_one_thing_covers_the_chats_that_mention_it() -> None:
    brain = ScriptedBrain(add=["Sister: Priya.", "Loves tea."], summary="Talked about a sister.")
    store = SqliteStore(":memory:")
    memory = Memory(store, brain)
    await learn(memory)
    brain.answer = {
        "remove": [1, 9],
        "forget": ["their sister"],
        "summary": "Talked about the sister again.",
        "chats": [1, 99, "x", True, None],
    }
    await learn(memory, ["Forget that I have a sister"])
    assert "- their sister" in brain.asked[2] and "1: Talked about a sister." in brain.asked[2]
    assert (await store.about_you(), await store.chats(9)) == ("Loves tea.", [])
    brain.answer = {"summary": "Asked to forget something."}
    await learn(memory)
    assert not await store.chats(9)


async def test_a_full_note_loses_its_oldest_lines() -> None:
    brain = ScriptedBrain(add=["The newest fact of all."], summary="")
    store = SqliteStore(":memory:")
    await store.set_about_you("\n".join(f"Fact number {i} is here." for i in range(100)))
    await learn(Memory(store, brain))
    lines = (await store.about_you()).splitlines()
    assert (lines[0], lines[-1]) == ("Fact number 1 is here.", "The newest fact of all.")


async def test_a_long_chat_and_many_before_it_stay_within_bounds() -> None:
    brain = ScriptedBrain(summary="")
    store = SqliteStore(":memory:")
    await store.set_about_you(" ".join(["tea"] * 500))
    for _ in range(20):
        await store.add_chat(NOW, datetime.now(UTC), "Talked about trains to Goa and more. " * 6)
    memory = Memory(store, brain)
    await learn(memory, ["I went on and on about it"] * 9000 + ["and that was the end"])
    assert len(brain.asked[0]) < 45_000 and brain.asked[0].endswith("and that was the end")
    known = memory.known()
    assert len(known.chats) == 10 and len(context.remembered(known, NOW)) < 7_000


async def test_off_or_without_a_model_nothing_is_sent() -> None:
    brain = ScriptedBrain(add=["Loves tea."], summary="")
    memory = Memory(SqliteStore(":memory:"), brain)
    memory.on = False
    await learn(memory)
    assert not brain.asked and not memory.known().able
    memory.on = True
    await learn(memory, ["Hey", "stop"])  # too little to learn from
    assert not brain.asked
    assert not Memory(SqliteStore(":memory:"), None).known().able


async def test_the_second_brain_goes_on_to_its_backup() -> None:
    asked: list[str] = []

    def groq(request: httpx.Request) -> httpx.Response:
        asked.append(request.read().decode())
        if len(asked) == 1:
            return httpx.Response(429)
        return httpx.Response(200, json={"choices": [{"message": {"content": '{"summary": "Hi"}'}}]})

    brain = SecondBrain("key", lambda: ["first", "second"], httpx.MockTransport(groq))
    assert await brain.ask("a", "b") == {"summary": "Hi"}
    assert '"first"' in asked[0] and '"second"' in asked[1]
    with pytest.raises(BrainFailed):
        await SecondBrain(
            "key", lambda: ["x"], httpx.MockTransport(lambda _: httpx.Response(200, text="<"))
        ).ask("", "")
