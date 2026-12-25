"""Radio stations, from the free list at radio-browser.info. Luca plays them straight from the station.

Anyone can add a station there, so each one is tried first, and none may point into a home network.
"""

import asyncio
import ipaddress
import logging
import math
import re
import socket
import time
import unicodedata
from dataclasses import dataclass
from typing import Any, Literal
from urllib.parse import urljoin, urlsplit

import httpx

from app.music.styles import Style, style_of_tags

log = logging.getLogger("luca.radio")

Kind = Literal["station", "style"]

SERVERS = ("https://de1.api.radio-browser.info", "https://fi1.api.radio-browser.info")
WHO = {"User-Agent": "luca-helper/1.0"}
SEARCH_S = 4.0
TRY_S = 3.5
TRIED = 10
A_MOMENT_S: dict[Kind, float] = {"style": 0.6, "station": 2.0}  # a named one is worth the wait
MOST_FOUND = 8
MOST_HOPS = 5
ENOUGH_BYTES = 12_000  # about a second: some only trickle
MOST_KBPS = 192  # more is not heard on a speaker this small


@dataclass(frozen=True)
class Station:
    id: str
    title: str
    url: str
    style: Style | None = None


class RadioFailed(Exception):
    """The message is plain enough for Luca to say."""


class Radio:
    def __init__(self, transport: httpx.AsyncBaseTransport | None = None, outside_only: bool = True) -> None:
        self._transport = transport
        self._outside_only = outside_only

    async def find(self, query: str, kind: Kind) -> list[Station]:
        """Stations that answered just now, the best first."""
        said = " ".join(query.split())
        plain = " ".join(re.sub(r"\b(radio|stations?|music|songs?|fm)\b", " ", said.lower()).split())
        words = [w for w in plain.split() if len(w) > 3]
        tries = [[said, plain] if plain and plain != said.lower() else [said]]
        if kind == "style" and words and words != [plain]:  # "old hindi" may only be under hindi
            tries.append(words[-3:])
        found_some = False
        async with httpx.AsyncClient(headers=WHO, transport=self._transport, timeout=SEARCH_S) as web:
            for queries in tries:
                found = rank(queries, kind, await self._search(web, queries, kind))
                found_some = found_some or bool(found)
                if working := await self._working(web, found[:TRIED], A_MOMENT_S[kind]):
                    return working[:MOST_FOUND]
        raise RadioFailed(
            "The stations for that are not answering." if found_some else f"No station was found for {said}."
        )

    async def _working(self, web: httpx.AsyncClient, stations: list[Station], moment: float) -> list[Station]:
        """Tries them all at once. The first to answer gives the rest only a moment more."""
        ends: float | None = None
        tasks = [asyncio.create_task(self._try(web, s)) for s in stations]
        waiting = set(tasks)
        try:
            while waiting:
                now = time.monotonic()
                if ends is None and any(t.done() and t.result() for t in tasks):
                    ends = now + moment
                left = None if ends is None else max(0, ends - now)
                done, waiting = await asyncio.wait(waiting, timeout=left, return_when=asyncio.FIRST_COMPLETED)
                if not done:
                    break
            return [s for t in tasks if t.done() and (s := t.result())]
        finally:
            for t in waiting:
                t.cancel()
            await asyncio.gather(*waiting, return_exceptions=True)

    async def _search(self, web: httpx.AsyncClient, queries: list[str], kind: Kind) -> list[dict[str, Any]]:
        fields = ["name"] if kind == "station" else ["tag", "language", "name"]
        for server in SERVERS:
            replies = await asyncio.gather(*(self._ask(web, server, f, q) for q in queries for f in fields))
            if any(r is not None for r in replies):
                return [row for reply in replies for row in reply or []]
        raise RadioFailed("The list of radio stations is not answering.")

    async def _ask(self, web: httpx.AsyncClient, server: str, field: str, text: str) -> list[Any] | None:
        params = {field: text, "hidebroken": "true", "order": "clickcount", "reverse": "true", "limit": "40"}
        try:
            reply = await web.get(f"{server}/json/stations/search", params=params)
            reply.raise_for_status()
            rows = reply.json()
        except (httpx.HTTPError, ValueError) as e:
            log.warning("no answer from the list: %s", type(e).__name__)
            return None
        return [row for row in rows if isinstance(row, dict)] if isinstance(rows, list) else []

    async def _try(self, web: httpx.AsyncClient, station: Station) -> Station | None:
        """The station with the address its sound really comes from, or None."""
        url = station.url
        try:
            async with asyncio.timeout(TRY_S):
                for _ in range(MOST_HOPS):
                    if self._outside_only and not await _is_outside(url):
                        return None
                    async with web.stream("GET", url) as reply:
                        if reply.is_redirect:
                            url = urljoin(url, reply.headers.get("location", ""))
                            continue
                        kind = reply.headers.get("content-type", "").split(";")[0].strip().lower()
                        if reply.status_code != 200 or kind not in SOUNDS or len(url) > 400:
                            return None
                        got = 0
                        async for some in reply.aiter_bytes():
                            got += len(some)
                            if got >= ENOUGH_BYTES:
                                return Station(station.id, station.title, url, station.style)
                        return None
        except (httpx.HTTPError, httpx.InvalidURL, TimeoutError, OSError, ValueError):
            pass
        return None


SOUNDS = {"audio/mpeg", "audio/mp3", "audio/aac", "audio/aacp", "audio/x-aac", "audio/x-mpeg"}


def rank(queries: list[str], kind: Kind, rows: list[dict[str, Any]]) -> list[Station]:
    """Those Luca can play. First the ones that are most about it, then the most heard."""
    wants = [_plain(q) for q in queries]
    seen: set[str] = set()
    names: set[str] = set()
    scored: list[tuple[float, str, Station]] = []
    for row in rows:
        id, url = str(row.get("stationuuid", "")), str(row.get("url_resolved") or row.get("url") or "")
        codec, kbps = str(row.get("codec", "")).upper(), row.get("bitrate") or 0
        if not id or len(id) > 64 or id in seen or urlsplit(url).scheme not in ("http", "https"):
            continue
        if codec not in ("MP3", "AAC", "AAC+") or row.get("hls") or not row.get("lastcheckok", 1):
            continue
        if kbps > MOST_KBPS:
            continue
        seen.add(id)
        name = _plain(str(row.get("name", "")))
        own = title(str(row.get("name", "")))
        score = math.log10(1 + float(row.get("clickcount") or 0))
        if kind == "station":
            # The name as it was said counts for more than without its "radio".
            score += max(
                (6 * (name == w) + 4 * name.startswith(w) + 3 * (f" {w} " in f" {name} ")) / (1 + 2 * i)
                for i, w in enumerate(wants)
            )
        else:
            # Some list every style there is, and play none of them much.
            tags = [_plain(t) for t in str(row.get("tags", "")).split(",") if t.strip()]
            languages = _plain(str(row.get("language", ""))).split()
            score += max(
                3 * (w in tags) / math.sqrt(len(tags) or 1)
                + 2 * (f" {w} " in f" {name} ")
                + 1.5 * (languages == [w])
                for w in wants
            )
        same = _plain(own) or name
        style = style_of_tags(f"{row.get('tags', '')},{row.get('name', '')}")
        scored.append((score, same, Station(id, own or title(queries[0]) or "Radio", url, style)))
    best: list[Station] = []
    for _, same, station in sorted(scored, key=lambda s: -s[0]):
        if same not in names:  # or it is that one again, at another bitrate
            names.add(same)
            best.append(station)
    return best


def title(name: str) -> str:
    """A station's name as Luca's screen can show it: short, and in letters it has."""
    name = re.split(r"\s*(?:\|\||[|,;:•~(\[]| - | – )", " ".join(name.split()).strip(" -|:"))[0]
    letters = unicodedata.normalize("NFKD", name).encode("ascii", "ignore").decode()
    if len(letters.replace(" ", "")) < max(2, len(name.replace(" ", "")) / 2):
        return ""
    return letters.strip()[:40].strip()


def _plain(text: str) -> str:
    return " ".join(re.sub(r"[^\w]+", " ", unicodedata.normalize("NFKD", text).casefold()).split())


async def _is_outside(url: str) -> bool:
    parts = urlsplit(url)
    if parts.scheme not in ("http", "https") or not parts.hostname:
        return False
    port = parts.port or (443 if parts.scheme == "https" else 80)
    found = await asyncio.get_running_loop().getaddrinfo(parts.hostname, port, type=socket.SOCK_STREAM)
    return bool(found) and all(ipaddress.ip_address(f[4][0]).is_global for f in found)
