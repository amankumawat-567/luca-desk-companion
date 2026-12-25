"""The weather, from OpenWeather through Composio. Nothing private in it, so the voice model gets it all."""

import math
from collections import Counter
from datetime import UTC, datetime, timedelta, timezone
from typing import Any

from pydantic import Field

from app.apps.composio import AppFailed, Composio
from app.tools.base import Args, Around, Risk, Tool, ToolFailed

SOON = 8  # forecasts, 3 hours apart: the next 24 hours


class WeatherArgs(Args):
    place: str = Field(
        min_length=2,
        max_length=80,
        description="Town and country code, such as Pune,IN. The user's own town if they "
        "name none. If you don't know that either, ask them first",
    )


def weather_tool(apps: Composio) -> Tool[WeatherArgs]:
    async def weather(args: WeatherArgs, around: Around) -> str:
        # Luca keeps "Pune, Maharashtra, IN", but OpenWeather knows states only in America, and by code.
        parts = [p.strip() for p in args.place.split(",") if p.strip()]
        ask = {"q": ",".join([parts[0], parts[-1]] if len(parts) > 2 else parts), "units": "metric"}
        try:
            now, ahead = await apps.read(
                ("OPENWEATHER_API_GET_CURRENT_WEATHER", ask), ("OPENWEATHER_API_GET5_DAY_FORECAST", ask)
            )
        except AppFailed as e:
            raise ToolFailed(
                f"There is no weather for {args.place}: the name is not known, or the weather service is "
                "not answering. Try web_search."
            ) from e
        try:
            return "\n".join([*_now(now or {}), *_ahead(ahead or {})]) or "Nothing found."
        except (LookupError, TypeError, ValueError, AttributeError) as e:
            raise ToolFailed("The weather service gave an odd answer. Try web_search.") from e

    return Tool(
        "weather",
        "The weather in a town, now and for 5 days. Say only what was asked for, in a sentence or two.",
        WeatherArgs,
        weather,
        Risk.READ,
        20,
        True,
        phrases=(
            "will it rain", "do I need an umbrella", "how hot is it", "temperature", "forecast", "is it cold",
            "sunny tomorrow", "jacket", "sunset", "sunrise",
        ),
    )  # fmt: skip


def _now(found: dict[str, Any]) -> list[str]:
    if not found:
        return []
    here = timezone(timedelta(seconds=found.get("timezone") or 0))
    main, sun = found["main"], found.get("sys") or {}
    parts = [
        f"{_round(main['temp'])}°C, feels like {_round(main['feels_like'])}",
        _sky(found),
        f"humidity {main['humidity']}%",
        f"wind {_round((found.get('wind') or {}).get('speed', 0) * 3.6)} km/h",
    ]
    parts += [f"{k} {_at(sun[k], here):%H:%M}" for k in ("sunrise", "sunset") if sun.get(k)]
    return [f"Now in {found.get('name') or 'that place'}, {sun.get('country', '')}: {', '.join(parts)}."]


def _ahead(found: dict[str, Any]) -> list[str]:
    slots = found.get("list") or []
    here = timezone(timedelta(seconds=(found.get("city") or {}).get("timezone") or 0))
    soon = [
        f"{_at(s['dt'], here):%a %H:%M} {_round(s['main']['temp'])}°C {_sky(s)}, rain {_chance(s)}%"
        for s in slots[:SOON]
    ]
    days: dict[str, list[dict[str, Any]]] = {}
    for s in slots:
        days.setdefault(f"{_at(s['dt'], here):%A %d %B}", []).append(s)
    lines = ["Next 24 hours: " + "; ".join(soon) + "."] if soon else []
    for i, (day, its) in enumerate(days.items()):
        if i > 1 and len(its) < 6:
            continue  # the last day often stops in the morning, which says nothing about its highest
        lowest, highest = (_round(f(s["main"]["temp"] for s in its)) for f in (min, max))
        sky = Counter(map(_sky, its)).most_common(1)[0][0]
        lines.append(f"{day}: {lowest} to {highest}°C, {sky}, rain {max(map(_chance, its))}%.")
    return lines


def _at(seconds: int, here: timezone) -> datetime:
    return datetime.fromtimestamp(seconds, UTC).astimezone(here)


def _sky(s: dict[str, Any]) -> str:
    return str(s["weather"][0]["description"])


def _chance(s: dict[str, Any]) -> int:
    return round(float(s.get("pop") or 0) * 100)


def _round(v: float) -> int:
    return math.floor(v + 0.5)
