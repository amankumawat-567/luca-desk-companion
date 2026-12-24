"""The tools the model always has. Web search is the fifth, if there is a key for it."""

from typing import Any, Literal

import httpx
from pydantic import Field

from app.device.messages import MoodNudge, ShowFace
from app.tools.base import Args, Around, Risk, Tool, ToolFailed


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


class MoodArgs(Args):
    face: Literal["happy", "love", "excited", "curious", "gentle"] | None = None
    happiness: int = Field(default=0, ge=-10, le=10, description="Moves Luca's happiness a little")


async def _mood(args: MoodArgs, around: Around) -> str:
    if args.face:
        await around.send(ShowFace(name=args.face, seconds=3))
    if args.happiness:
        await around.send(MoodNudge(by=args.happiness))
    return "Done. Say nothing about it."


class MusicArgs(Args):
    query: str = Field(max_length=200)


async def _music(args: MusicArgs, around: Around) -> str:
    raise ToolFailed("Luca cannot play music yet.")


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
        "mood",
        "Shows a short face on Luca, or moves its happiness. Use it now and then, when something is "
        "sweet, funny or sad.",
        MoodArgs,
        _mood,
        Risk.READ,
    ),
    Tool("music", "Plays a song, an artist or a radio station.", MusicArgs, _music, Risk.READ),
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
