"""What Luca still has to bring up by itself: a finished job, or a step that needs your yes.

It waits here until a chat has a quiet moment. Without a chat, Luca chimes, and tells you in the next one.
"""

import asyncio
from collections.abc import Awaitable, Callable
from dataclasses import dataclass, field
from typing import Any, Literal

from app.gate.gate import Outcome


@dataclass(eq=False)
class News:
    text: str  # for the voice model
    kind: Literal["done", "failed", "question"] = "done"
    on_told: Callable[[], Awaitable[None]] | None = None
    still: Callable[[], bool] = lambda: True  # you may have asked for it meanwhile
    # Instead of telling something: a tool that needs your yes.
    tool: str = ""
    args: dict[str, Any] = field(default_factory=dict)
    answer: asyncio.Future[Outcome] | None = None


class Waiting:
    def __init__(self) -> None:
        self._news: list[News] = []
        self._more = asyncio.Event()

    def add(self, news: News) -> None:
        self._news.append(news)
        self._more.set()

    def drop(self, news: News) -> None:
        if news in self._news:
            self._news.remove(news)

    def clear(self) -> None:
        self._news.clear()

    def __bool__(self) -> bool:
        self._news = [n for n in self._news if n.still()]
        return bool(self._news)

    def __contains__(self, news: News) -> bool:
        return news in self._news and news.still()

    def oldest(self) -> News | None:
        return self._news[0] if self else None

    async def first(self) -> News:
        """The oldest. It stays here until it is dropped."""
        while not self:
            self._more.clear()
            await self._more.wait()
        return self._news[0]
