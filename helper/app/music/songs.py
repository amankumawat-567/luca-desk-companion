"""Finds songs on YouTube Music, and more like them. Only names and ids: Luca gets the sound itself.

For personal use only: see the warning in helper/README.md. No account, cookies or proxies.
"""

import asyncio
import contextlib
import logging
import random
import re
from dataclasses import dataclass
from typing import Any, Literal
from urllib.parse import parse_qs, urlsplit

from ytmusicapi import YTMusic

from app.music.radio import title

log = logging.getLogger("luca.songs")

LONGEST_S = 20 * 60
ANSWER_WITHIN_S = 8
ID = re.compile(r"[\w-]{11}")

LIST_ID = re.compile(r"[\w-]{12,64}")
MOST_IN_A_LIST = 100
LISTS_TRIED = 3

SongKind = Literal["song", "artist", "album", "playlist", "style"]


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
    def __init__(self, service: Any = None, country: str = "") -> None:
        self._country = country  # or YouTube goes by where the helper runs, which may be Singapore
        self._service = service  # made at the first question, because that one goes to the network

    async def find(self, query: str, kind: SongKind) -> list[Song]:
        match kind:
            case "album":
                found = await self._album(query)
            case "playlist":
                found = await self._playlist(query)
            case "style":
                found = await self._style(query)
            case _:
                found = await self._search(query)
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

    async def warm_up(self) -> None:
        """The first question takes a second longer, so that is had before you ask one."""
        if self._service is None:
            with contextlib.suppress(SongsFailed):
                await self._ask("get_search_suggestions", "a")

    async def _playlist(self, query: str) -> list[Song]:
        """Any public one, by its name or its link."""
        if id := _list_id(query):
            try:
                return await self._tracks(id)
            except SongsFailed as e:
                raise SongsFailed("That playlist can't be opened. It may be private.") from e
        return await self._first_with_songs(
            query, await self._ask("search", query, filter="playlists", limit=10)
        )

    async def _style(self, query: str) -> list[Song]:
        """A mood or kind of music: one of YouTube Music's own playlists, in a new order each time."""
        own = await self._ask("search", query, filter="featured_playlists", limit=10)
        found = await self._first_with_songs(query, own) or await self._playlist(query)  # anyone's
        return random.sample(found, len(found))

    async def _first_with_songs(self, query: str, rows: list[dict[str, Any]]) -> list[Song]:
        """The one whose name has most of the words, and among those the one YouTube puts first."""
        rows = [r for r in rows if r.get("browseId")]
        if "christmas" not in query.lower():  # it puts those first for weeks, whatever was asked for
            rows = [r for r in rows if "christmas" not in str(r.get("title")).lower()]
        for row in sorted(rows, key=lambda r: -_shared(query, r))[:LISTS_TRIED]:
            found = list[Song]()
            with contextlib.suppress(SongsFailed):  # some that it finds can't be opened
                found = await self._tracks(row["browseId"])
            if found:
                log.info("playlist for %s: %s", query, row.get("title"))
                return found
        return []

    async def _tracks(self, id: str) -> list[Song]:
        if id.startswith("RD") and not id.startswith("RDCLAK"):  # a mix, which YouTube makes up as it goes
            found = await self._ask("get_watch_playlist", playlistId=id, limit=MOST_IN_A_LIST)
        else:
            found = await self._ask("get_playlist", id, limit=MOST_IN_A_LIST)
        return _songs(found.get("tracks") or [])[:MOST_IN_A_LIST]

    async def like(self, song: Song) -> list[Song]:
        """What goes well after it, without the song itself."""
        found = await self._ask("get_watch_playlist", song.id, limit=25)
        return [s for s in _songs(found.get("tracks") or []) if s.id != song.id]

    async def _ask(self, what: str, *args: Any, **more: Any) -> Any:
        def ask() -> Any:
            self._service = self._service or YTMusic(location=self._country)
            return getattr(self._service, what)(*args, **more)

        try:
            async with asyncio.timeout(ANSWER_WITHIN_S):
                return await asyncio.to_thread(ask)
        except Exception as e:  # it reads web pages, so anything may go wrong in there
            log.warning("%s: %s", what, type(e).__name__)
            raise SongsFailed("YouTube Music is not answering.") from e


def _list_id(text: str) -> str | None:
    """From a link to a playlist, or to a song in one."""
    link = urlsplit(text.strip())
    if link.scheme not in ("http", "https"):
        return None
    id = parse_qs(link.query).get("list", [""])[0]
    return id if LIST_ID.fullmatch(id) else None


def _shared(query: str, row: dict[str, Any]) -> int:
    """How many of the words asked for are in its name. "Lo-Fi" is lofi."""
    name = re.sub(r"[^\w]+", " ", str(row.get("title") or "").lower().replace("-", "")).split()
    return len(set(re.sub(r"[^\w]+", " ", query.lower().replace("-", "")).split()) & set(name))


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
