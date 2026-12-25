"""Luca, connected: one socket, its state, and the conversation it is having."""

import asyncio
import contextlib
import json
import logging
import secrets
import time
from collections.abc import Callable, Coroutine
from typing import Any

from fastapi import WebSocket, WebSocketDisconnect

from app.device import sound
from app.device.messages import (
    BadMessage,
    ConfirmAnswer,
    FromHelper,
    FromLuca,
    Interrupt,
    MusicEvent,
    Problem,
    SessionEnd,
    SessionStart,
    State,
    StateChanged,
    ToolCall,
    ToolResult,
    read_from_luca,
)
from app.session.conversation import Conversation
from app.tools.base import Misses, ToolFailed

log = logging.getLogger("luca.device")

TOOL_WITHIN_S = 1.0
MOST_TEXT = 16_000

NewConversation = Callable[[str, "LucaLink"], Conversation]
Ended = Callable[[Conversation], None]
OnMusic = Callable[[MusicEvent], Coroutine[Any, Any, None]]


class LucaLink:
    def __init__(
        self,
        socket: WebSocket,
        state: State,
        misses: Misses,
        new_conversation: NewConversation,
        ended: Ended,
    ) -> None:
        self._socket = socket
        self._state = state
        self._state_at = time.monotonic()
        self.misses = misses
        self._new_conversation = new_conversation
        self._ended = ended
        self._waiting: dict[str, asyncio.Future[ToolResult]] = {}
        self._talking: Conversation | None = None
        self.on_music: OnMusic | None = None
        self._talk_task: asyncio.Task[None] | None = None

    @property
    def talking(self) -> bool:
        return self._talking is not None

    @property
    def state(self) -> State:
        """As Luca last told it, with the timers moved on since."""
        passed = int(time.monotonic() - self._state_at)
        timers = [
            t if t.paused else t.model_copy(update={"seconds_left": max(0, t.seconds_left - passed)})
            for t in self._state.timers
        ]
        return self._state.model_copy(update={"timers": timers})

    # To Luca. Once it is gone, sending does nothing: the reader notices and cleans up.

    async def send(self, message: FromHelper) -> None:
        with contextlib.suppress(WebSocketDisconnect, RuntimeError):
            await self._socket.send_text(message.model_dump_json(exclude_none=True))

    async def send_sound(self, frame: bytes) -> None:
        with contextlib.suppress(WebSocketDisconnect, RuntimeError):
            await self._socket.send_bytes(frame)

    async def run_on_luca(self, name: str, args: dict[str, Any]) -> str:
        if not self._talking:
            raise ToolFailed("Luca is not listening.")
        call = secrets.token_hex(4)
        self._waiting[call] = asyncio.get_running_loop().create_future()
        try:
            await self.send(ToolCall(session=self._talking.id, call=call, name=name, args=args))
            async with asyncio.timeout(TOOL_WITHIN_S):
                result = await self._waiting[call]
        except TimeoutError as e:
            raise ToolFailed("Luca's screen did not answer.") from e
        finally:
            del self._waiting[call]
        if not result.ok:
            raise ToolFailed(result.text or "Luca could not do that.")
        return result.text or "Done."

    def end_soon(self) -> None:
        if self._talking:
            self._talking.end_soon()

    # From Luca

    async def serve(self) -> None:
        """Until the socket closes."""
        try:
            while True:
                got = await self._socket.receive()
                if got["type"] == "websocket.disconnect":
                    return
                if data := got.get("bytes"):
                    frame = sound.unpack(data)
                    if self._talking and frame and frame.kind == sound.FROM_MICROPHONE:
                        self._talking.hear(frame.pcm)
                elif text := got.get("text"):
                    await self._read(text)
        finally:
            await self._stop_talking()

    async def _read(self, text: str) -> None:
        try:
            if len(text) > MOST_TEXT:
                raise BadMessage("too long")
            message = read_from_luca(text)
        except BadMessage as e:
            log.warning("bad message: %s", e)
            await self.send(Problem(code="bad_request", message=f"Luca sent something odd: {e}"))
            return
        if message is not None:
            await self._handle(message)

    async def _handle(self, message: FromLuca) -> None:
        talking = self._talking
        match message:
            case StateChanged(state=state):
                self._set_state(state)
            case SessionStart(session=session, state=state):
                await self._stop_talking()
                self._set_state(state)
                self._talking = self._new_conversation(session, self)
                self._talk_task = asyncio.create_task(self._talk(self._talking))
            case SessionEnd(session=session) if talking and talking.id == session:
                talking.end()
            case Interrupt(session=session) if talking and talking.id == session:
                await talking.interrupt()
            case ConfirmAnswer(confirm=confirm, yes=yes) if talking:
                talking.confirm(confirm, yes)
            case MusicEvent() if self.on_music:
                await self.on_music(message)
            case ToolResult(call=call) if (waiting := self._waiting.get(call)) and not waiting.done():
                waiting.set_result(message)

    def _set_state(self, state: State) -> None:
        self._state = state
        self._state_at = time.monotonic()

    async def _talk(self, conversation: Conversation) -> None:
        try:
            await conversation.run()
        except Exception:
            log.exception("conversation broke session=%s", conversation.id)
            await self.send(Problem(code="starting", message="Try me in a minute.", retry=True))
        finally:
            if self._talking is conversation:
                self._talking = None
            self._ended(conversation)

    async def _stop_talking(self) -> None:
        if self._talking and self._talk_task:
            self._talking.end()
            _, late = await asyncio.wait([self._talk_task], timeout=2)
            for task in late:
                task.cancel()
                await asyncio.gather(task, return_exceptions=True)

    async def close(self, code: int, reason: str) -> None:
        with contextlib.suppress(WebSocketDisconnect, RuntimeError):
            await self._socket.close(code, reason)

    def status(self) -> dict[str, Any]:
        found: dict[str, Any] = json.loads(self.state.model_dump_json(exclude_none=True))
        return found
