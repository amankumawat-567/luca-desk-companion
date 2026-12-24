"""The one way to run a tool. It allows, asks you first, or refuses.

The model can only ask for a tool by name. Nothing it says, and nothing a tool
returns, reaches the methods that answer a question: those are fed by a tap on
Luca, and by the words Google heard from your microphone.
"""

import asyncio
import logging
import secrets
import time
from collections.abc import Awaitable, Callable
from dataclasses import dataclass, field
from typing import Any

from pydantic import ValidationError

from app.device.messages import ConfirmAsk, ConfirmClose
from app.gate.answers import read_answer, words
from app.tools.base import RESULT_LIMIT, Args, Around, Risk, Tool, ToolFailed

log = logging.getLogger("luca.gate")

ANSWER_WITHIN_S = 20
SETTLE_S = 0.7  # words arrive in pieces; wait this long for the rest
SAME_AGAIN_S = 15.0  # after a yes, models tend to ask for the same thing once more


@dataclass(frozen=True)
class Outcome:
    ok: bool
    text: str
    outside: bool = False
    declined: bool = False  # you said no, or nothing


@dataclass
class _Question:
    wants: tuple[str, Args]
    must_say: list[list[str]]  # empty: only a tap counts
    id: str = field(default_factory=lambda: secrets.token_hex(8))
    answer: asyncio.Future[bool] = field(default_factory=lambda: asyncio.get_running_loop().create_future())
    luca_said: str = ""
    read_back: bool = False
    you_said: str = ""
    settle: asyncio.TimerHandle | None = None

    def settle_on(self, yes: bool) -> None:
        if not self.answer.done():
            self.answer.set_result(yes)


class Gate:
    def __init__(
        self,
        tools: list[Tool[Any]],
        around: Around,
        answer_within: float = ANSWER_WITHIN_S,
        settle: float = SETTLE_S,
    ) -> None:
        self._tools = {t.name: t for t in tools}
        self._around = around
        self._answer_within = answer_within
        self._settle = settle
        self._question: _Question | None = None
        self._last_done: tuple[tuple[str, Args], float] | None = None
        self._running: set[asyncio.Task[Outcome]] = set()

    @property
    def asking(self) -> bool:
        return self._question is not None

    async def run(
        self, name: str, raw_args: dict[str, Any], on_asking: Callable[[str], Awaitable[None]]
    ) -> Outcome:
        """Runs a tool the model asked for. `on_asking` hears the question if it needs your yes."""
        tool = self._tools.get(name)
        if tool is None:
            return Outcome(False, "There is no such tool.")
        if tool.risk is Risk.NEVER:
            log.info("refused tool=%s", tool.name)
            return Outcome(False, "Luca is not allowed to do that, and nobody can allow it here.")
        try:
            # Read once and frozen, so what runs is exactly what you were asked about.
            args = tool.args.model_validate(raw_args)
        except ValidationError as e:
            first = e.errors(include_input=False, include_url=False)[0]
            return Outcome(False, f"Wrong inputs: {'.'.join(map(str, first['loc']))} {first['msg']}")
        if tool.risk is not Risk.READ:
            wants = (tool.name, args)
            if self._question:
                if self._question.wants == wants:
                    return Outcome(
                        False,
                        "Already waiting for that yes. It runs by itself after it: don't call it again.",
                    )
                return Outcome(
                    False, "Another question is still waiting for an answer. Finish that one first."
                )
            if (
                self._last_done
                and self._last_done[0] == wants
                and time.monotonic() - self._last_done[1] < SAME_AGAIN_S
            ):
                return Outcome(True, "That was just done, once. Nothing more was done now.")
            if not await self._ask(tool, args, on_asking):
                log.info("no yes tool=%s", tool.name)
                return Outcome(False, "The user did not say yes, so nothing was done.", declined=True)
            self._last_done = (wants, time.monotonic())
        # Something you said yes to is finished even if the chat ends meanwhile.
        task = asyncio.create_task(self._do(tool, args))
        self._running.add(task)
        task.add_done_callback(self._running.discard)
        return await asyncio.shield(task)

    async def _ask(self, tool: Tool[Any], args: Args, on_asking: Callable[[str], Awaitable[None]]) -> bool:
        text = tool.question(args) if tool.question else f"Run {tool.name}?"
        must_say = [words(p) for p in tool.must_say(args)] if tool.must_say else []
        question = _Question((tool.name, args), must_say)
        self._question = question
        try:
            async with asyncio.timeout(self._answer_within):
                await self._around.send(
                    ConfirmAsk(confirm=question.id, text=text, seconds=round(self._answer_within))
                )
                await on_asking(text)
                return await question.answer
        except TimeoutError:
            return False
        finally:
            self._question = None
            if question.settle:
                question.settle.cancel()
            await self._around.send(ConfirmClose(confirm=question.id))

    async def _do(self, tool: Tool[Any], args: Args) -> Outcome:
        try:
            async with asyncio.timeout(tool.seconds):
                text = await tool.run(args, self._around)
        except TimeoutError:
            return Outcome(False, f"{tool.name} took too long.")
        except ToolFailed as e:
            return Outcome(False, str(e)[:RESULT_LIMIT])
        except Exception:
            log.exception("tool broke tool=%s", tool.name)
            return Outcome(False, f"{tool.name} did not work.")
        log.info("ran tool=%s", tool.name)
        return Outcome(True, text[:RESULT_LIMIT], tool.outside)

    # Answers. Only the session calls these, from Luca's screen and microphone.

    def tapped(self, confirm: str, yes: bool) -> None:
        question = self._question
        if question and secrets.compare_digest(question.id.encode(), confirm.encode()):
            question.settle_on(yes)

    def luca_said(self, text: str) -> None:
        """Whatever Luca says last must be the reading back, so a yes can't be meant for something else."""
        if question := self._question:
            if question.you_said:
                self._judge(question)  # Luca is replying to it, so you have finished
            if question.read_back:
                question.read_back = False
                question.luca_said = question.you_said = ""
            question.luca_said += text

    def luca_finished(self) -> None:
        question = self._question
        if question and question.must_say and not question.read_back:
            said = words(question.luca_said)
            question.read_back = all(_contains(said, phrase) for phrase in question.must_say)
            question.luca_said = question.you_said = ""

    def luca_cut_off(self) -> None:
        """You may not have heard the question."""
        if question := self._question:
            question.read_back = False
            question.luca_said = question.you_said = ""

    def you_said(self, text: str) -> None:
        question = self._question
        if not question or not question.read_back:
            return
        question.you_said += text
        if question.settle:
            question.settle.cancel()
        question.settle = asyncio.get_running_loop().call_later(self._settle, self._judge, question)

    def _judge(self, question: _Question) -> None:
        if not question.read_back:  # Luca has spoken since
            return
        answer = read_answer(question.you_said)
        if answer != "nothing":
            question.settle_on(answer == "yes")

    def drop_question(self) -> None:
        if self._question:
            self._question.settle_on(False)


def _contains(said: list[str], wanted: list[str]) -> bool:
    """Were these words said, next to each other and in this order?

    Spaces are ignored inside the phrase, because transcripts lose some ("dinneris ready"). It still has
    to begin and end where a word does, so "Eve" is not found in "Steve" or "every".
    """
    phrase = "".join(wanted)
    starts, ends, at = set(), set(), 0
    for word in said:
        starts.add(at)
        at += len(word)
        ends.add(at)
    text = "".join(said)
    return bool(phrase) and any(at + len(phrase) in ends and text.startswith(phrase, at) for at in starts)
