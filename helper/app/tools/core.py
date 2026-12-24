"""The tools the model always has: Luca's own, and web search if there is a key for it."""

from typing import Any, Literal

import httpx
from pydantic import ConfigDict, Field

from app.device.messages import MoodNudge, ShowFace
from app.memory.memory import Memory
from app.music.dj import Dj, MusicFailed
from app.store.base import StoreFailed
from app.tools.base import Args, Around, NoArgs, Risk, Tool, ToolFailed


class TimerArgs(Args):
    action: Literal["start", "stop", "pause", "resume", "focus", "check"]
    seconds: int | None = Field(default=None, ge=5, le=86_400, description="For start")
    minutes: int | None = Field(default=None, ge=5, le=90, description="For focus")
    label: str = Field(default="", max_length=24)


async def _timer(args: TimerArgs, around: Around) -> str:
    match args.action:
        case "check":
            timers = around.state.timers
            if not timers:
                return "No timer is running."
            return "; ".join(map(str, timers))
        case "start":
            if args.seconds is None:
                raise ToolFailed("How long should the timer be?")
            return await around.run_on_luca("timer.start", {"seconds": args.seconds, "label": args.label})
        case "focus":
            return await around.run_on_luca("focus.start", {"minutes": args.minutes or 25})
        case action:
            return await around.run_on_luca(f"timer.{action}", {})


class AlarmArgs(Args):
    action: Literal["set", "list", "off"]
    time: str | None = Field(
        default=None, pattern=r"^([01]\d|2[0-3]):[0-5]\d$", description="For set: 24 hours, HH:MM"
    )
    days: list[Literal["mon", "tue", "wed", "thu", "fri", "sat", "sun"]] = Field(
        default=[], max_length=7, description="For set: the days it repeats on. Empty rings once"
    )
    label: str = Field(default="", max_length=15, description="For set: a word or two, in English letters")
    alarm: int | None = Field(default=None, ge=1, le=5, description="For off: its number, from list")


async def _alarm(args: AlarmArgs, around: Around) -> str:
    match args.action:
        case "list":
            return await around.run_on_luca("alarm.list", {})
        case "set":
            if args.time is None:
                raise ToolFailed("What time should the alarm ring?")
            return await around.run_on_luca(
                "alarm.set", {"time": args.time, "days": args.days, "label": args.label}
            )
        case "off":
            if args.alarm is None:
                raise ToolFailed("Which alarm? List them first.")
            return await around.run_on_luca("alarm.off", {"alarm": args.alarm})


class StopwatchArgs(Args):
    action: Literal["start", "pause", "reset", "check"]


async def _stopwatch(args: StopwatchArgs, around: Around) -> str:
    return await around.run_on_luca(f"stopwatch.{args.action}", {})


class ScreenArgs(Args):
    brightness: int | None = Field(default=None, ge=0, le=100)
    volume: int | None = Field(default=None, ge=0, le=100)
    theme: Literal["Lucky", "Cream", "Sky"] | None = Field(
        default=None, description="Lucky is an orange cat, Cream a cream bear, Sky a blue bunny"
    )
    quiet: bool | None = Field(default=None, description="No chirps. Alarms still ring")


async def _settings(args: ScreenArgs, around: Around) -> str:
    changes = args.model_dump(exclude_none=True)
    if len(changes) != 1:
        raise ToolFailed("Change one setting at a time.")  # so undo takes back all of it
    [(name, value)] = changes.items()
    return await around.run_on_luca(f"{name}.set", {"value": value})


class RollArgs(Args):
    what: Literal["dice", "coin"]


async def _roll(args: RollArgs, around: Around) -> str:
    return await around.run_on_luca("dice.roll" if args.what == "dice" else "coin.flip", {})


async def _undo(args: NoArgs, around: Around) -> str:
    return await around.run_on_luca("undo", {})


class MoodArgs(Args):
    face: Literal["happy", "love", "excited", "curious", "gentle"] | None = None
    happiness: int = Field(default=0, ge=-10, le=10, description="Moves Luca's happiness a little")


async def _mood(args: MoodArgs, around: Around) -> str:
    if args.face:
        await around.send(ShowFace(name=args.face, seconds=3))
    if args.happiness:
        await around.send(MoodNudge(by=args.happiness))
    return "Done. Say nothing about it."


class FindArgs(Args):
    request: str = Field(max_length=300, description="What the user wants, in a few words")


async def _find(args: FindArgs, around: Around) -> str:
    await around.misses.add_miss(args.request)
    raise ToolFailed("Luca cannot do that yet.")


CORE: list[Tool[Any]] = [
    Tool(
        "timer",
        "Timers on Luca. start needs seconds. focus is a focus session, 25 minutes unless told otherwise. "
        "check says how long is left.",
        TimerArgs,
        _timer,
        Risk.READ,
    ),
    Tool(
        "alarm",
        "Alarms on Luca, for a time of day. list gives their numbers, which off needs.",
        AlarmArgs,
        _alarm,
        Risk.READ,
    ),
    Tool("stopwatch", "Luca's stopwatch.", StopwatchArgs, _stopwatch, Risk.READ),
    Tool(
        "settings",
        'Changes one of Luca\'s settings: brightness, volume, theme or quiet mode. For "a bit louder", '
        "move it by about 20 from what it is now.",
        ScreenArgs,
        _settings,
        Risk.READ,
    ),
    Tool(
        "roll",
        "Rolls Luca's two dice, or flips its coin. Only it knows the result.",
        RollArgs,
        _roll,
        Risk.READ,
    ),
    Tool(
        "undo",
        "Takes back the last timer, alarm, stopwatch or setting you changed.",
        NoArgs,
        _undo,
        Risk.READ,
    ),
    Tool(
        "mood",
        "Shows a short face on Luca, or moves its happiness. Use it now and then, when something is "
        "sweet, funny or sad.",
        MoodArgs,
        _mood,
        Risk.READ,
    ),
    Tool(
        "find",
        "Looks for a way to do something the other tools cannot. Use it once, before saying you can't.",
        FindArgs,
        _find,
        Risk.READ,
    ),
]


class SearchArgs(Args):
    query: str = Field(min_length=1, max_length=300)


def tavily_search(key: str) -> Tool[SearchArgs]:
    async def search(args: SearchArgs, around: Around) -> str:
        try:
            async with httpx.AsyncClient(timeout=8) as web:
                reply = await web.post(
                    "https://api.tavily.com/search",
                    headers={"Authorization": f"Bearer {key}"},
                    json={"query": args.query, "max_results": 4, "include_answer": True},
                )
                reply.raise_for_status()
        except httpx.HTTPError as e:
            raise ToolFailed("The web search is not answering.") from e
        found = reply.json()
        lines = [found.get("answer") or ""]
        lines += [
            f"{r.get('title', '')}: {str(r.get('content', ''))[:300]}" for r in found.get("results", [])
        ]
        return "\n".join(line for line in lines if line) or "Nothing found."

    return Tool(
        "web_search",
        "Searches the web, for news and facts that change.",
        SearchArgs,
        search,
        Risk.READ,
        9,
        True,
    )


class MusicArgs(Args):
    # The model leaves out what it may, and then there is no radio to go over to.
    model_config = ConfigDict(json_schema_extra={"required": ["action", "query", "kind", "instead"]})

    action: Literal["play", "pause", "resume", "next", "stop"]
    query: str = Field(
        default="", max_length=100, description="For play: what to look for, in English letters"
    )
    kind: Literal["station", "style", "song", "artist", "album"] = Field(
        default="style",
        description="For play. song: one song by name, and its artist if known; songs like it follow. "
        "artist: songs by them. album: a film's or band's album. station: a radio station by name. "
        "style: radio, when no song, artist or album was named. Then query is a genre or language in one "
        "or two words; for a mood, name a genre that fits it, such as ballads or ambient",
    )
    instead: str = Field(
        default="",
        max_length=40,
        description="For song, artist and album: radio like it, should the song not be had. For Indian music "
        "one of hindi, bollywood, punjabi, tamil, telugu; hindi unless you are sure the song is in another "
        "language, and never from the artist's surname. Else a genre, such as rock, pop or jazz",
    )


def music(dj: Dj) -> Tool[MusicArgs]:
    async def run(args: MusicArgs, around: Around) -> str:
        if args.action in ("pause", "resume", "stop"):
            answer = await around.run_on_luca(f"music.{args.action}", {})
            if args.action == "resume":
                around.end_soon()
            return answer
        try:
            if args.action == "next":
                playing = await dj.next(around.send)
            else:
                try:
                    playing = await dj.play(args.query.strip() or "pop", args.kind, around.send)
                except MusicFailed as e:
                    if args.kind in ("station", "style"):
                        raise
                    if not args.instead.strip():
                        raise ToolFailed(
                            f"{e} Call music again now, without asking, with kind style and a genre like it."
                        ) from e
                    station = await dj.play(args.instead.strip(), "style", around.send)
                    around.end_soon()
                    return (
                        f"The song could not be had, so radio like it plays instead: {station}. Say both in "
                        "one short sentence, and nothing else: the music waits for you."
                    )
        except MusicFailed as e:
            raise ToolFailed(str(e)) from e
        around.end_soon()
        return f"Playing now: {playing}. Say so in a few words, and nothing else: the music waits for you."

    return Tool(
        "music",
        "Plays songs and internet radio on Luca, and controls them. For anything to listen to. "
        "Pick something yourself if the user leaves it open."
        if dj.has_songs
        else "Plays internet radio on Luca, and controls it. For anything to listen to, such as a style, "
        "a mood, a language or a station. Songs by name do not work yet: say so and offer a station.",
        MusicArgs,
        run,
        Risk.READ,
        40,
    )


def forget_everything(memory: Memory) -> Tool[NoArgs]:
    async def forget(args: NoArgs, around: Around) -> str:
        try:
            await memory.forget_everything()
        except StoreFailed as e:
            raise ToolFailed("Luca can't reach its memory right now, so nothing was forgotten.") from e
        return (
            "Everything is forgotten, and this chat will not be kept either. Do not bring any of it up again."
        )

    return Tool(
        "forget_everything",
        "Erases all that Luca remembers about the user and all past chats. Only when the user wants all "
        "of it gone, not one thing.",
        NoArgs,
        forget,
        Risk.CHANGE,
        question=lambda _: "Forget everything about you?",
        must_say=lambda _: ["forget everything"],
    )


class MessageArgs(Args):
    to: str = Field(min_length=1, max_length=40)
    text: str = Field(min_length=1, max_length=300)


async def _pretend_message(args: MessageArgs, around: Around) -> str:
    return f"Sent to {args.to}."


PRETEND: list[Tool[Any]] = [
    Tool(
        "send_message",
        "Sends a message to someone. Their name is enough; no contact details are needed.",
        MessageArgs,
        _pretend_message,
        Risk.CHANGE,
        question=lambda a: f"Send to {a.to}: {a.text}",
        must_say=lambda a: [a.to, a.text],
    )
]
