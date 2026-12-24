"""Finds songs on YouTube Music, and more like them. Only names and ids: Luca gets the sound itself.

For personal use only: see the warning in helper/README.md. No account, cookies or proxies.
"""

import asyncio
import logging
import re
from dataclasses import dataclass
from typing import Any, Literal

from ytmusicapi import YTMusic

from app.music.radio import title

log = logging.getLogger("luca.songs")

LONGEST_S = 20 * 60
ANSWER_WITHIN_S = 8
ID = re.compile(r"[\w-]{11}")

SongKind = Literal["song", "artist", "album"]


@dataclass(frozen=True)
class Song:
    id: str
    title: str
    seconds: int | None

    @property
    def link(self) -> str:
        """Luca knows what to do with it."""
        return f"youtube:{self.id}"


class SongsFailed(Exception):
    """The message is plain enough for Luca to say."""


class Songs:
    def __init__(self, service: Any = None) -> None:
        self._service = service  # made at the first question, because that one goes to the network

    async def find(self, query: str, kind: SongKind) -> list[Song]:
        found = await (self._album(query) if kind == "album" else self._search(query))
        if not found:
            raise SongsFailed(f"Nothing was found for {query}.")
        return found[:1] if kind == "song" else found

    async def _search(self, query: str) -> list[Song]:
        return _songs(await self._ask("search", query, filter="songs", limit=20))

    async def _album(self, query: str) -> list[Song]:
        for album in await self._ask("search", query, filter="albums", limit=3):
            if id := album.get("browseId"):
                return _songs((await self._ask("get_album", id)).get("tracks") or [])
        return []

    async def like(self, song: Song) -> list[Song]:
        """What goes well after it, without the song itself."""
        found = await self._ask("get_watch_playlist", song.id, limit=25)
        return [s for s in _songs(found.get("tracks") or []) if s.id != song.id]

    async def _ask(self, what: str, *args: Any, **more: Any) -> Any:
        def ask() -> Any:
            self._service = self._service or YTMusic()
            return getattr(self._service, what)(*args, **more)

        try:
            async with asyncio.timeout(ANSWER_WITHIN_S):
                return await asyncio.to_thread(ask)
        except Exception as e:  # it reads web pages, so anything may go wrong in there
            log.warning("%s: %s", what, type(e).__name__)
            raise SongsFailed("YouTube Music is not answering.") from e


def _songs(rows: list[dict[str, Any]]) -> list[Song]:
    songs = []
    for row in rows:
        id, seconds = row.get("videoId"), row.get("duration_seconds") or _seconds(row.get("length"))
        if not id or not ID.fullmatch(id) or row.get("isAvailable") is False or (seconds or 0) > LONGEST_S:
            continue
        artist = ((row.get("artists") or [{}])[0] or {}).get("name") or ""
        songs.append(Song(id, _shown(str(row.get("title") or ""), artist), seconds))
    return songs


def _seconds(length: Any) -> int | None:
    if not isinstance(length, str) or not re.fullmatch(r"\d+(:\d\d){1,2}", length):
        return None
    total = 0
    for part in length.split(":"):
        total = total * 60 + int(part)
    return total


def _shown(name: str, artist: str) -> str:
    name, artist = title(name), title(artist)
    return f"{name} by {artist}" if name and artist else name or artist or "A song"
