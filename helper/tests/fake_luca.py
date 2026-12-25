"""A pretend Luca, for talking to the helper without the board.

    uv run python -m tests.fake_luca                        microphone and speakers
    uv run python -m tests.fake_luca --say "What time is it?"   a spoken question, made by macOS

It speaks the real protocol, and the tests use it too. Wear headphones or not:
like the real one, it does not listen while Luca speaks.
"""

import argparse
import asyncio
import json
import subprocess
import sys
import tempfile
import threading
import time
import wave
from collections.abc import AsyncIterator, Callable
from contextlib import asynccontextmanager
from pathlib import Path
from typing import Any

from websockets.asyncio.client import ClientConnection, connect

from app.device import sound
from app.device.messages import (
    PROTOCOL,
    Alarm,
    ConfirmAnswer,
    ConfirmAsk,
    ConfirmClose,
    FromHelper,
    FromLuca,
    Hello,
    Interrupt,
    Music,
    MusicEvent,
    MusicPlay,
    Problem,
    SessionClose,
    SessionEnd,
    SessionReady,
    SessionStart,
    ShowFace,
    State,
    StateChanged,
    Timer,
    ToolCall,
    ToolResult,
    VoiceEnd,
    VoiceStart,
    VoiceStop,
    read_from_helper,
)

FRAME_MS = 40
UP_FRAME = sound.UP_HZ * 2 * FRAME_MS // 1000


class FakeLuca:
    def __init__(self, socket: ClientConnection) -> None:
        self._socket = socket
        self.state = State(page="face", mood="content", volume=60)
        self.got: list[FromHelper] = []
        self.voice = bytearray()
        self.session = ""
        self.turn = 0
        self.answers_tools = True
        self.before: State | None = None
        self.on_message: Callable[[FromHelper], None] = lambda _: None
        self.on_sound: Callable[[bytes], None] = lambda _: None

    async def send(self, message: FromLuca) -> None:
        await self._socket.send(message.model_dump_json(exclude_none=True))

    async def send_raw(self, data: str | bytes) -> None:
        await self._socket.send(data)

    async def hello(self) -> None:
        await self.send(Hello(protocol=PROTOCOL, firmware="fake", state=self.state))

    async def hey_luca(self, session: str = "s1") -> None:
        self.session = session
        await self.send(SessionStart(session=session, state=self.state))

    async def goodbye(self) -> None:
        await self.send(SessionEnd(session=self.session, reason="swipe"))

    async def speak(self, pcm: bytes) -> None:
        await self._socket.send(sound.pack(sound.FROM_MICROPHONE, self.turn + 1, pcm))

    async def tap(self) -> None:
        await self.send(Interrupt(session=self.session, turn=self.turn))

    async def answer(self, yes: bool, confirm: str | None = None) -> None:
        asked = [m.confirm for m in self.got if isinstance(m, ConfirmAsk)]
        if confirm or asked:
            await self.send(ConfirmAnswer(confirm=confirm or asked[-1], yes=yes))

    async def run(self) -> None:
        """Reads until the socket closes."""
        async for data in self._socket:
            if isinstance(data, bytes):
                frame = sound.unpack(data)
                if frame and frame.turn == self.turn & 0xFFFF:
                    self.voice += frame.pcm
                    self.on_sound(frame.pcm)
                continue
            message = read_from_helper(data)
            if message is None:
                continue
            self.got.append(message)
            if isinstance(message, VoiceStart):
                self.turn = message.turn
            if isinstance(message, ToolCall) and self.answers_tools:
                ok, text = self._run_tool(message.name, message.args)
                await self.send(ToolResult(call=message.call, ok=ok, text=text))
                await self.send(StateChanged(state=self.state))
            if isinstance(message, MusicPlay):
                self.state.music = Music(title=message.track.title, playing=True)
                await self.send(MusicEvent(name="started", track_id=message.track.track_id, at=0))
                await self.send(StateChanged(state=self.state))
            self.on_message(message)

    def _run_tool(self, name: str, args: dict[str, Any]) -> tuple[bool, str]:
        state, timers = self.state, self.state.timers
        if name == "undo":
            if self.before is None:
                return False, "There is nothing to undo."
            self.state, self.before = self.before, None
            return True, "It is back as it was"
        if name.endswith((".set", ".start", ".stop", ".off")):
            self.before = state.model_copy(deep=True)
        match name:
            case "alarm.set":
                alarm = Alarm(
                    id=len(state.alarms) + 1, time=args["time"], days=args["days"], label=args["label"]
                )
                state.alarms.append(alarm)
                return True, f"Alarm set: {alarm.time} {alarm.label}"
            case "alarm.list":
                return True, "; ".join(
                    f"{a.id}: {a.time} {a.label}" for a in state.alarms
                ) or "There are no alarms."
            case "alarm.off":
                left = [a for a in state.alarms if a.id != args["alarm"]]
                if len(left) == len(state.alarms):
                    return False, "There is no such alarm."
                state.alarms[:] = left
                return True, "Deleted"
            case "stopwatch.start" | "stopwatch.pause" | "stopwatch.reset" | "stopwatch.check":
                return True, "Stopwatch at 0:12"
            case "music.pause" | "music.resume" | "music.stop":
                if state.music is None:
                    return False, "There is no music."
                state.music.playing = name == "music.resume"
                if name == "music.stop":
                    state.music = None
                return True, "Done"
            case "dice.roll":
                return True, "Rolled 3 and 5, 8 in all"
            case "coin.flip":
                return True, "It landed on heads"
            case "brightness.set" | "volume.set" | "theme.set" | "quiet.set":
                setattr(state, name.removesuffix(".set"), args["value"])
                return True, f"{name.removesuffix('.set')} is {args['value']}"
            case "timer.start":
                timers[:] = [Timer(label=args.get("label", ""), seconds_left=args["seconds"])]
                return True, f"Timer running, {args['seconds'] // 60}:{args['seconds'] % 60:02}"
            case "focus.start":
                timers[:] = [Timer(label="focus", seconds_left=args["minutes"] * 60)]
                return True, f"Focus session running, {args['minutes']} minutes"
            case "timer.stop" | "timer.pause" | "timer.resume" if not timers:
                return False, "No timer is running."
            case "timer.stop":
                timers.clear()
                return True, "Timer stopped"
            case "timer.pause" | "timer.resume":
                timers[0].paused = name == "timer.pause"
                return True, "Timer paused" if timers[0].paused else "Timer running again"
        return False, "Luca does not know that tool."


@asynccontextmanager
async def fake_luca(url: str, token: str, hello: bool = True) -> AsyncIterator[FakeLuca]:
    async with connect(url, additional_headers={"Authorization": f"Bearer {token}"}) as socket:
        luca = FakeLuca(socket)
        reading = asyncio.create_task(luca.run())
        try:
            if hello:
                await luca.hello()
            yield luca
        finally:
            reading.cancel()
            await asyncio.gather(reading, return_exceptions=True)


# From here on: running it by hand


class Speaker:
    """Plays what arrives, and knows whether any is left."""

    def __init__(self, silent: bool) -> None:
        self._waiting = bytearray()
        self._lock = threading.Lock()
        self._silent_until = 0.0
        self._stream = None
        if not silent:
            import sounddevice

            self._stream = sounddevice.RawOutputStream(
                samplerate=sound.DOWN_HZ, channels=1, dtype="int16", callback=self._fill
            )
            self._stream.start()

    def _fill(self, out: Any, frames: int, _time: Any, _status: Any) -> None:
        with self._lock:
            now = bytes(self._waiting[: frames * 2])
            del self._waiting[: frames * 2]
        out[:] = now.ljust(frames * 2, b"\0")

    def play(self, pcm: bytes) -> None:
        if self._stream is None:
            self._silent_until = max(self._silent_until, time.monotonic()) + sound.seconds(
                len(pcm), sound.DOWN_HZ
            )
            return
        with self._lock:
            self._waiting += pcm

    def stop(self) -> None:
        self._silent_until = 0
        with self._lock:
            self._waiting.clear()

    @property
    def busy(self) -> bool:
        return bool(self._waiting) or time.monotonic() < self._silent_until


def spoken(text: str) -> bytes:
    """The text as 16 kHz speech, by the Mac's own voice."""
    with tempfile.TemporaryDirectory() as folder:
        file = Path(folder) / "say.wav"
        subprocess.run(["say", "-o", str(file), "--data-format=LEI16@16000", "--", text], check=True)
        with wave.open(str(file)) as wav:
            return bytes(wav.readframes(wav.getnframes()))


class Terminal:
    def __init__(self, luca: FakeLuca, speaker: Speaker) -> None:
        self.luca = luca
        self.speaker = speaker
        self.spoke_at: float | None = None  # when the question ended
        self.waits: list[float] = []
        self.ready = asyncio.Event()
        self.over = asyncio.Event()
        self.answered = asyncio.Event()
        luca.on_message = self.show
        luca.on_sound = speaker.play

    def show(self, message: FromHelper) -> None:
        match message:
            case SessionReady():
                self.ready.set()
                print("  (ears up, listening)")
            case SessionClose(reason=reason):
                self.over.set()
                print(f"  (ears down: {reason})")
            case ShowFace(name=name):
                print(f"  ({name} face)")
            case VoiceStart():
                wait = ""
                if self.spoke_at is not None:
                    self.waits.append(time.monotonic() - self.spoke_at)
                    self.spoke_at = None
                    wait = f", {self.waits[-1]:.2f} s after you"
                print(f"  (speaking{wait})")
            case VoiceEnd():
                self.answered.set()
            case VoiceStop():
                self.speaker.stop()
            case ToolCall(name=name, args=args):
                print(f"  (tool {name} {json.dumps(args)})")
            case ConfirmAsk(text=text):
                print(f"  [ {text} ]  y = yes, n = no")
            case ConfirmClose():
                print("  (question gone)")
            case Problem(message=text):
                print(f"  (problem: {text})")
            case _:
                print(f"  ({message.type})")


async def by_voice(terminal: Terminal) -> None:
    import sounddevice

    loop = asyncio.get_running_loop()
    heard: asyncio.Queue[bytes] = asyncio.Queue()
    typed: asyncio.Queue[str] = asyncio.Queue()

    def listen(data: Any, _frames: int, _time: Any, _status: Any) -> None:
        loop.call_soon_threadsafe(heard.put_nowait, bytes(data))

    def read_keys() -> None:
        for line in sys.stdin:
            loop.call_soon_threadsafe(typed.put_nowait, line.strip().lower())
        loop.call_soon_threadsafe(typed.put_nowait, "q")

    threading.Thread(target=read_keys, daemon=True).start()
    talking = False

    async def send_mic() -> None:
        while True:
            pcm = await heard.get()
            if talking and not terminal.speaker.busy:
                await terminal.luca.speak(pcm)

    print("Enter = “Hey Luca”.  t = tap to stop it.  y / n = answer.  e = end the chat.  q = quit.")
    sending = asyncio.create_task(send_mic())
    count = 0
    with sounddevice.RawInputStream(
        samplerate=sound.UP_HZ, channels=1, dtype="int16", blocksize=UP_FRAME // 2, callback=listen
    ):
        while (key := await typed.get()) != "q":
            match key:
                case "":
                    count += 1
                    talking = True
                    await terminal.luca.hey_luca(f"s{count}")
                case "t":
                    terminal.speaker.stop()
                    await terminal.luca.tap()
                case "y" | "n":
                    await terminal.luca.answer(key == "y")
                case "e":
                    talking = False
                    await terminal.luca.goodbye()
    sending.cancel()


async def by_script(terminal: Terminal, lines: list[str]) -> None:
    """Asks each question aloud, as fast as a person would, and times the answers."""
    clips = [(line, spoken(line)) for line in lines]
    await terminal.luca.hey_luca()
    async with asyncio.timeout(8):
        waiting = [asyncio.create_task(e.wait()) for e in (terminal.ready, terminal.over)]
        await asyncio.wait(waiting, return_when=asyncio.FIRST_COMPLETED)
        for task in waiting:
            task.cancel()
    silence = bytes(UP_FRAME)

    async def stream(pcm: bytes) -> None:
        start = time.monotonic()
        for i, at in enumerate(range(0, len(pcm), UP_FRAME)):
            await terminal.luca.speak(pcm[at : at + UP_FRAME])
            await asyncio.sleep(max(0, start + (i + 1) * FRAME_MS / 1000 - time.monotonic()))

    for line, pcm in clips:
        if terminal.over.is_set():
            break
        print(f"You: {line}")
        terminal.answered.clear()
        await stream(pcm)
        terminal.spoke_at = time.monotonic()
        # A room is never silent on the wire: keep sending until the answer has been heard.
        for _ in range(20_000 // FRAME_MS):
            if terminal.over.is_set() or (terminal.answered.is_set() and not terminal.speaker.busy):
                break
            await stream(silence)
    await terminal.luca.goodbye()
    await asyncio.sleep(0.3)
    if terminal.waits:
        print("Waits:", ", ".join(f"{w:.2f}" for w in terminal.waits), "s")


async def main() -> None:
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    parser.add_argument("--url", default="ws://127.0.0.1:8010/v1/device")
    parser.add_argument("--say", nargs="+", metavar="TEXT", help="ask these instead of listening")
    parser.add_argument("--silent", action="store_true", help="don't play the answers")
    options = parser.parse_args()

    from app.settings import load_settings

    token = load_settings().device_token.get_secret_value()
    async with fake_luca(options.url, token) as luca:
        terminal = Terminal(luca, Speaker(options.silent))
        await (by_script(terminal, options.say) if options.say else by_voice(terminal))


if __name__ == "__main__":
    asyncio.run(main())
