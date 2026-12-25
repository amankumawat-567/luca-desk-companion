"""A live model that does only what a test tells it to, however badly behaved."""

import asyncio
from collections.abc import AsyncIterator
from contextlib import asynccontextmanager
from typing import Any

from pydantic import SecretStr

from app.session.live import Call, Live, LiveEvent, LiveFailed, LucaSaid, Speech, SpeechDone
from app.settings import Settings

DEVICE = "d" * 32
OWNER = "o" * 32


def settings(**more: Any) -> Settings:
    more.setdefault("data_file", ":memory:")
    return Settings(
        _env_file=None,
        device_token=SecretStr(DEVICE),
        owner_token=SecretStr(OWNER),
        link_secret=SecretStr("l" * 32),
        google_api_key=SecretStr("not-a-key"),
        **more,
    )


class ScriptedLive:
    def __init__(self) -> None:
        self._events: asyncio.Queue[LiveEvent | Exception] = asyncio.Queue()
        self.heard = bytearray()
        self.notes: list[str] = []
        self.told: list[str] = []
        self.answers: list[tuple[str, dict[str, Any]]] = []
        self.models: list[str] = []
        self.failing: dict[str, Exception] = {}
        self.context = ""
        self.tools: list[dict[str, Any]] = []
        self.opened = asyncio.Event()

    @asynccontextmanager
    async def open(self, model: str, context: str, tools: list[dict[str, Any]]) -> AsyncIterator[Live]:
        self.models.append(model)
        if model in self.failing:
            raise self.failing[model]
        self.context, self.tools = context, tools
        self.opened.set()
        yield self

    async def hear(self, pcm: bytes) -> None:
        self.heard += pcm

    async def note(self, text: str) -> None:
        self.notes.append(text)

    async def tell(self, text: str) -> None:
        self.told.append(text)

    async def answer(self, call: Call, result: dict[str, Any]) -> None:
        self.answers.append((call.id, result))

    async def events(self) -> AsyncIterator[LiveEvent]:
        while True:
            event = await self._events.get()
            if isinstance(event, Exception):
                raise event
            yield event

    # For the test

    def do(self, *events: LiveEvent | Exception) -> None:
        for event in events:
            self._events.put_nowait(event)

    def say(self, text: str, ms: int = 10) -> None:
        self.do(Speech(bytes(48 * ms)), LucaSaid(text), SpeechDone())


async def until(true: Any, within: float = 3) -> None:
    async with asyncio.timeout(within):
        while not true():
            await asyncio.sleep(0.005)


__all__ = ["DEVICE", "OWNER", "LiveFailed", "ScriptedLive", "settings", "until"]
