"""The tools the model always has: Luca's own, and web search if there is a key for it."""

from typing import Any, Literal

import httpx
from pydantic import ConfigDict, Field

from app.device.messages import MoodNudge, ShowFace
from app.memory.memory import Memory
from app.music.dj import Dj, MusicFailed
from app.music.styles import Style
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


MoodFace = Literal[
    "happy", "love", "excited", "curious", "gentle", "laughing", "crying", "shy", "wink", "surprised",
    "confused", "starstruck", "cool",
]  # fmt: skip
FACE_SECONDS = {"wink": 1.5, "surprised": 2, "crying": 4, "confused": 5}


class MoodArgs(Args):
    face: MoodFace | None = Field(
        default=None,
        description="laughing: a joke, yours or theirs. crying: a sad story. shy: they praise you. wink: you "
        "tease. surprised: something unexpected. confused: you didn't catch it. starstruck: their favourite "
        "artist comes up. cool: when asked to look cool",
    )
    happiness: int = Field(default=0, ge=-10, le=10, description="Moves Luca's happiness a little")


async def _mood(args: MoodArgs, around: Around) -> str:
    if args.face:
        await around.send(ShowFace(name=args.face, seconds=FACE_SECONDS.get(args.face, 3)))
    if args.happiness:
        await around.send(MoodNudge(by=args.happiness))
    return "Done. Say nothing about it."


CORE: list[Tool[Any]] = [
    Tool(
        "timer",
        "Timers on Luca. start needs seconds. focus is a focus session, 25 minutes unless told otherwise. "
        "check says how long is left.",
        TimerArgs,
        _timer,
        Risk.READ,
        phrases=(
            "wake me in ten minutes",
            "countdown",
            "remind me in",
            "pomodoro",
            "focus session",
            "how long is left",
        ),
    ),
    Tool(
        "alarm",
        "Alarms on Luca, for a time of day. list gives their numbers, which off needs.",
        AlarmArgs,
        _alarm,
        Risk.READ,
        phrases=("wake me up at seven", "ring every weekday", "get me up", "morning"),
    ),
    Tool(
        "stopwatch",
        "Luca's stopwatch.",
        StopwatchArgs,
        _stopwatch,
        Risk.READ,
        phrases=("time how long I take", "how long I can hold it", "lap", "start counting"),
    ),
    Tool(
        "settings",
        'Changes one of Luca\'s settings: brightness, volume, theme or quiet mode. For "a bit louder", '
        "move it by about 20 from what it is now.",
        ScreenArgs,
        _settings,
        Risk.READ,
        phrases=("louder", "quieter", "dim the screen", "brighter", "change your look", "mute", "silent"),
    ),
    Tool(
        "roll",
        "Rolls Luca's two dice, or flips its coin. Only it knows the result.",
        RollArgs,
        _roll,
        Risk.READ,
        phrases=("heads or tails", "pick a random number", "flip", "dice"),
    ),
    Tool(
        "undo",
        "Takes back the last timer, alarm, stopwatch or setting you changed.",
        NoArgs,
        _undo,
        Risk.READ,
        phrases=("take that back", "no cancel that", "I did not mean it"),
    ),
    Tool(
        "mood",
        "Shows a short face on Luca, or moves its happiness. Use it when something is sweet, funny, sad or "
        "surprising, or when asked for a face, and speak as well.",
        MoodArgs,
        _mood,
        Risk.READ,
        phrases=("cheer up", "look happy"),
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
        phrases=(
            "news",
            "weather",
            "who won",
            "match score",
            "price of",
            "look up",
            "google",
            "latest",
            "recipe",
        ),
    )


class MusicArgs(Args):
    # The model leaves out what it may, and then there is no radio to go over to.
    model_config = ConfigDict(
        json_schema_extra={"required": ["action", "query", "kind", "instead", "sounds"]}
    )

    action: Literal["play", "pause", "resume", "next", "stop"]
    query: str = Field(
        default="", max_length=100, description="For play: what to look for, in English letters"
    )
    kind: Literal["station", "radio", "style", "song", "artist", "album", "playlist"] = Field(
        default="style",
        description="For play. song: only that song, by its name, and its artist if known. "
        "artist: songs by them. album: a film's or band's album. playlist: a YouTube playlist by name. "
        "style: a mood, genre or language, when nothing was named; query is it in one to three words, such "
        "as chill vibes or hindi romantic. Only if the user says radio or station: radio, with a genre or "
        "language, or station, with its name",
    )
    instead: str = Field(
        default="",
        max_length=40,
        description="For song, artist and album: radio like it, to offer should the song not be had. "
        "For Indian music one of hindi, bollywood, punjabi, tamil, telugu; hindi unless you are sure the "
        "song is in another language, and never from the artist's surname. Else a genre, such as rock, pop "
        "or jazz",
    )
    sounds: Style | Literal[""] = Field(
        default="",
        description="For play: what it sounds like, for Luca's face. dance is also party and bhangra, hiphop "
        "also rap, lofi also calm and jazz, romantic love songs, sad break-ups, focus classical. Empty if "
        "you don't know",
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
                playing = await dj.play(
                    args.query.strip() or "pop", args.kind, around.send, args.sounds or None
                )
        except MusicFailed as e:
            if args.kind in ("station", "radio", "style") and args.action == "play":
                raise ToolFailed(str(e)) from e
            # Another song first, and radio if there is none, or if that failed too.
            radio = f"kind radio and query {args.instead.strip() or 'a genre like it'}"
            similar = "action next" if args.action == "play" and dj.has_more_like_it else radio
            raise ToolFailed(
                f"{e} Nothing plays now. Say that it could not be played and why, in one short sentence, and "
                f"ask if you should play something similar. Only after a yes, call music with {similar}."
            ) from e
        around.end_soon()
        return f"Playing now: {playing}. Say so in a few words, and nothing else: the music waits for you."

    return Tool(
        "music",
        "Plays songs, playlists and internet radio on Luca, and controls them. For anything to listen to. "
        "Pick something yourself if the user leaves it open."
        if dj.has_songs
        else "Plays internet radio on Luca, and controls it. For anything to listen to, such as a style, "
        "a mood, a language or a station. Songs by name do not work yet: say so and offer a station.",
        MusicArgs,
        run,
        Risk.READ,
        60,
        phrases=(
            "play a song",
            "put on something",
            "a playlist",
            "next track",
            "radio",
            "sing",
            "stop the song",
        ),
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
        phrases=("erase your memory", "delete what you know about me"),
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
        phrases=("text", "tell", "whatsapp"),
        question=lambda a: f"Send to {a.to}: {a.text}",
        must_say=lambda a: [a.to, a.text],
    )
]
