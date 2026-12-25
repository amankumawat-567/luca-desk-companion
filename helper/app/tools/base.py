"""A tool, wherever it comes from: what it is, how risky it is, and what runs it."""

from collections.abc import Awaitable, Callable
from dataclasses import dataclass
from enum import StrEnum
from typing import Any, Protocol

from pydantic import BaseModel, ConfigDict

from app.device.messages import FromHelper, State

RESULT_LIMIT = 1500


class Risk(StrEnum):
    READ = "read"  # runs
    CHANGE = "change"  # asks you first
    NEVER = "never"  # refused


class ToolFailed(Exception):
    """The message is short and plain enough for Luca to say."""


class Args(BaseModel):
    model_config = ConfigDict(extra="forbid", frozen=True)


class NoArgs(Args):
    pass


class Misses(Protocol):
    async def add_miss(self, request: str) -> None: ...


class Around(Protocol):
    """What a tool can reach."""

    @property
    def state(self) -> State: ...
    @property
    def misses(self) -> Misses: ...
    async def run_on_luca(self, name: str, args: dict[str, Any]) -> str: ...
    async def send(self, message: FromHelper) -> None: ...
    def end_soon(self) -> None:
        """This chat has done its work: it ends once Luca has answered, unless you go on."""


@dataclass(frozen=True)
class Tool[A: Args]:
    name: str
    description: str
    args: type[A]
    run: Callable[[A, Around], Awaitable[str]]
    risk: Risk = Risk.CHANGE  # until someone marks it otherwise
    seconds: float = 10
    outside: bool = False  # the result was written by strangers

    # For tools that ask first. Both are made from the real inputs, never from the model's words.
    question: Callable[[A], str] | None = None
    # What Luca must have said aloud before a spoken yes counts. Without it, only a tap does.
    must_say: Callable[[A], list[str]] | None = None

    phrases: tuple[str, ...] = ()  # what people really say when they want it, for `find`

    def declaration(self) -> dict[str, Any]:
        """As Google's function calling wants it."""
        found: dict[str, Any] = {"name": self.name, "description": self.description}
        schema = self.args.model_json_schema()
        if schema.get("properties"):
            found["parameters_json_schema"] = _plain(schema)
        return found


def _plain(schema: Any) -> Any:
    """Without pydantic's titles, which only cost tokens."""
    if isinstance(schema, dict):
        return {
            k: {n: _plain(p) for n, p in v.items()} if k == "properties" else _plain(v)
            for k, v in schema.items()
            if not (k == "title" and isinstance(v, str))
        }
    return [_plain(s) for s in schema] if isinstance(schema, list) else schema
