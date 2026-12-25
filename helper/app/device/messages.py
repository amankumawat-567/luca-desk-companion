"""Every JSON message on Luca's socket, as docs/helper-api.md describes them."""

import json
from datetime import datetime
from typing import Annotated, Any, Literal

from pydantic import BaseModel, ConfigDict, Field, TypeAdapter, ValidationError

PROTOCOL = 1

Id = Annotated[str, Field(min_length=1, max_length=64)]
Short = Annotated[str, Field(max_length=64)]


class Message(BaseModel):
    # Fields we don't know are dropped, so either side can be updated first.
    model_config = ConfigDict(extra="ignore")


class Timer(Message):
    label: Short = ""
    seconds_left: int = Field(ge=0)
    paused: bool = False

    def __str__(self) -> str:
        minutes, seconds = divmod(self.seconds_left, 60)
        left = f"{minutes} minutes and {seconds} seconds left"
        return f"{self.label or 'timer'}: {left}{', paused' if self.paused else ''}"


class Alarm(Message):
    id: int
    time: str = Field(pattern=r"^([01]\d|2[0-3]):[0-5]\d$")
    days: list[Literal["mon", "tue", "wed", "thu", "fri", "sat", "sun"]] = []
    label: Short = ""
    on: bool = True


class Music(Message):
    title: Short = ""
    playing: bool = False


class State(Message):
    time: datetime | None = None  # left out while Luca's clock isn't set
    town: Short | None = None  # where the user lives, if they told Luca on its setup page
    battery: int | None = Field(default=None, ge=0, le=100)
    charging: bool | None = None
    page: Short | None = None
    mood: Short | None = None
    volume: int | None = Field(default=None, ge=0, le=100)
    brightness: int | None = Field(default=None, ge=0, le=100)
    theme: Short | None = None
    quiet: bool | None = None
    music: Music | None = None  # playing or paused
    timers: list[Timer] = Field(default=[], max_length=8)
    alarms: list[Alarm] = Field(default=[], max_length=8)


# From Luca


class Hello(Message):
    type: Literal["hello"] = "hello"
    protocol: int
    firmware: Short
    sound: list[Literal["pcm", "opus"]] = ["pcm"]
    state: State = State()


class StateChanged(Message):
    type: Literal["state"] = "state"
    state: State


class SessionStart(Message):
    type: Literal["session.start"] = "session.start"
    session: Id
    state: State = State()


class SessionEnd(Message):
    type: Literal["session.end"] = "session.end"
    session: Id
    reason: Short = ""


class Interrupt(Message):
    type: Literal["interrupt"] = "interrupt"
    session: Id
    turn: int = 0


class ToolResult(Message):
    type: Literal["tool.result"] = "tool.result"
    call: Id
    ok: bool
    text: str = Field(default="", max_length=4000)


class ConfirmAnswer(Message):
    type: Literal["confirm.answer"] = "confirm.answer"
    confirm: Id
    yes: Annotated[bool, Field(strict=True)]


class Event(Message):
    type: Literal["event"] = "event"
    name: Short
    data: dict[str, Any] = {}


class MusicEvent(Message):
    type: Literal["music.event"] = "music.event"
    name: Literal["started", "paused", "ended", "failed"]
    track_id: Short
    at: float = 0
    why: str = ""  # a song failed: robot, unavailable, refused, network or slow


FromLuca = Annotated[
    Hello
    | StateChanged
    | SessionStart
    | SessionEnd
    | Interrupt
    | ToolResult
    | ConfirmAnswer
    | Event
    | MusicEvent,
    Field(discriminator="type"),
]

# From the helper

Face = Literal[
    "listening", "thinking", "curious", "excited", "love", "happy", "gentle", "sleepy", "surprised",
    "laughing", "crying", "confused", "proud", "shy", "wink", "cool", "worried", "starstruck",
]  # fmt: skip


class Welcome(Message):
    type: Literal["welcome"] = "welcome"
    protocol: int = PROTOCOL
    time: datetime


class SessionReady(Message):
    type: Literal["session.ready"] = "session.ready"
    session: Id


class SessionClose(Message):
    type: Literal["session.close"] = "session.close"
    session: Id
    reason: Literal["quiet", "time", "error"]


class ShowFace(Message):
    type: Literal["face"] = "face"
    name: Face
    seconds: float = Field(gt=0, le=60)


class VoiceStart(Message):
    type: Literal["voice.start"] = "voice.start"
    session: Id
    turn: int


class VoiceEnd(Message):
    type: Literal["voice.end"] = "voice.end"
    session: Id
    turn: int


class VoiceStop(Message):
    type: Literal["voice.stop"] = "voice.stop"
    session: Id
    turn: int


class ToolCall(Message):
    type: Literal["tool.call"] = "tool.call"
    session: Id
    call: Id
    name: Short
    args: dict[str, Any] = {}


class ConfirmAsk(Message):
    type: Literal["confirm.ask"] = "confirm.ask"
    confirm: Id
    text: str
    seconds: int


class ConfirmClose(Message):
    type: Literal["confirm.close"] = "confirm.close"
    confirm: Id


class Job(Message):
    type: Literal["job"] = "job"
    job: Id
    name: Short
    done: int
    of: int
    status: Literal["planning", "running", "waiting_for_you", "done", "failed", "cancelled"]


class Chime(Message):
    type: Literal["chime"] = "chime"
    reason: Literal["done", "failed", "question"]


class Track(Message):
    track_id: Short
    source: Literal["radio", "youtube"]
    title: str
    artist: str = ""
    seconds: int | None = None  # a station has no end
    style: Literal["pop", "dance", "hiphop", "rock", "lofi", "romantic", "sad", "focus"] | None = None


class MusicPlay(Message):
    type: Literal["music.play"] = "music.play"
    track: Track
    url: str
    at: float = 0


class MusicControl(Message):
    type: Literal["music.control"] = "music.control"
    action: Literal["pause", "resume", "stop"]


class MoodNudge(Message):
    type: Literal["mood.nudge"] = "mood.nudge"
    by: int = Field(ge=-10, le=10)


class Problem(Message):
    type: Literal["error"] = "error"
    code: Short
    message: str
    retry: bool = False


FromHelper = Annotated[
    Welcome
    | SessionReady
    | SessionClose
    | ShowFace
    | VoiceStart
    | VoiceEnd
    | VoiceStop
    | ToolCall
    | ConfirmAsk
    | ConfirmClose
    | Job
    | Chime
    | MusicPlay
    | MusicControl
    | MoodNudge
    | Problem,
    Field(discriminator="type"),
]

_FROM_LUCA: TypeAdapter[FromLuca] = TypeAdapter(FromLuca)
_FROM_HELPER: TypeAdapter[FromHelper] = TypeAdapter(FromHelper)


class BadMessage(ValueError):
    pass


def _read[T](adapter: TypeAdapter[T], text: str) -> T | None:
    try:
        data = json.loads(text)
    except ValueError as e:
        raise BadMessage("not JSON") from e
    if not isinstance(data, dict) or not isinstance(data.get("type"), str):
        raise BadMessage("no type")
    try:
        return adapter.validate_python(data)
    except ValidationError as e:
        first = e.errors(include_input=False)[0]
        if first["type"] == "union_tag_invalid":
            return None  # a type from a newer version
        raise BadMessage(f"{data['type'][:32]}: {'.'.join(map(str, first['loc'][1:]))} {first['msg']}") from e


def read_from_luca(text: str) -> FromLuca | None:
    """None for a type we don't know, which is not an error."""
    return _read(_FROM_LUCA, text)


def read_from_helper(text: str) -> FromHelper | None:
    return _read(_FROM_HELPER, text)
