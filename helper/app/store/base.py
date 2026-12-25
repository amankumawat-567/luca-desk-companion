"""What the helper keeps. The same for SQLite and Supabase, and tested the same."""

from dataclasses import dataclass
from datetime import UTC, datetime, timedelta
from typing import Any, Protocol

KEEP_CHATS = timedelta(days=30)
KEEP_JOBS = timedelta(days=7)


@dataclass(frozen=True)
class Chat:
    id: int
    started_at: datetime
    summary: str


class StoreFailed(Exception):
    """It could not be reached, or refused. Luca goes on without it."""


class Store(Protocol):
    async def healthy(self) -> bool: ...
    async def close(self) -> None: ...

    # Counting. These never fail: a lost count is not worth a conversation.
    async def add_miss(self, request: str) -> None: ...
    async def add_usage(self, kind: str, amount: int) -> None: ...

    async def misses(self) -> list[str]: ...
    async def usage(self) -> dict[str, int]:
        """This month's."""

    async def about_you(self) -> str: ...
    async def set_about_you(self, text: str) -> None: ...
    async def add_chat(self, started: datetime, ended: datetime, summary: str) -> None: ...
    async def chats(self, most: int) -> list[Chat]:
        """The latest first."""

    async def forget_chat(self, id: int) -> bool: ...
    async def forget_everything(self) -> None: ...
    async def clean_up(self) -> None:
        """Deletes the chats and jobs that are too old to keep."""

    async def keep_job(self, id: str, body: dict[str, Any]) -> None:
        """The whole of it, each time something changes."""

    async def jobs(self) -> list[dict[str, Any]]: ...

    async def settings(self) -> dict[str, Any]: ...
    async def set_settings(self, changes: dict[str, Any]) -> None:
        """None takes one away."""


def this_month() -> str:
    return datetime.now(UTC).strftime("%Y-%m")
