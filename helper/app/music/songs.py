"""Songs, from microytmusic if it is installed. Luca gets them through the helper, by a signed link."""

import hashlib
import hmac
import importlib
import logging
import time
from collections.abc import AsyncIterator
from dataclasses import dataclass
from typing import Any, Literal

from app.music.radio import title
from app.store.base import Store, StoreFailed

log = logging.getLogger("luca.songs")

LINK_GOOD_FOR_S = 6 * 3600
MOST_BYTES = 4_000_000_000  # a month, songs and voice: Render gives 5 GB away

SongKind = Literal["song", "artist", "album"]


@dataclass(frozen=True)
class Song:
    id: str
    title: str
    seconds: int | None


class SongsFailed(Exception):
    """The message is plain enough for Luca to say."""


class Songs:
    def __init__(self, store: Store, secret: str, service: Any = None) -> None:
        self._store = store
        self._secret = secret.encode()
        self._service = service

    async def find(self, query: str, kind: SongKind) -> list[Song]:
        if await self._too_much():
            raise SongsFailed("This month's data for songs is used up. Radio still works.")
        found = await self._ask("album" if kind == "album" else "songs", query)
        if not found:
            raise SongsFailed(f"Nothing was found for {query}.")
        return found[:1] if kind == "song" else found

    async def like(self, song: Song) -> list[Song]:
        return await self._ask("like", song.id)

    async def _ask(self, what: str, *args: str) -> list[Song]:
        try:
            rows = await getattr(self._service, what)(*args)
        except Exception as e:
            raise SongsFailed("YouTube Music is not answering.") from e
        return [Song(s.id, _shown(s.title, s.artist), s.seconds) for s in rows]

    async def prepare(self, song: Song) -> None:
        try:
            await self._service.prepare(song.id)
        except Exception as e:
            raise SongsFailed("YouTube does not give that song.") from e

    @property
    def problem(self) -> str:
        return str(getattr(self._service, "problem", ""))

    def forget(self, song: Song) -> None:
        self._service.forget(song.id)

    async def _too_much(self) -> bool:
        try:
            use = await self._store.usage()
        except StoreFailed:
            return False
        return use.get("song_bytes", 0) + use.get("voice_bytes", 0) >= MOST_BYTES

    def link(self, song: Song, base: str) -> str:
        expires = int(time.time()) + LINK_GOOD_FOR_S
        return f"{base}/v1/music/stream/{song.id}.aac?expires={expires}&sig={self._sign(song.id, expires)}"

    def _sign(self, id: str, expires: int) -> str:
        return hmac.new(self._secret, f"song {id} {expires}".encode(), hashlib.sha256).hexdigest()[:40]

    def signed(self, id: str, expires: int, sig: str) -> bool:
        return hmac.compare_digest(sig.encode(), self._sign(id, expires).encode()) and expires > time.time()

    async def stream(self, id: str, at: float) -> AsyncIterator[bytes]:
        sent = 0
        try:
            async for data in self._service.stream(id, at):
                sent += len(data)
                yield data
        finally:
            await self._store.add_usage("song_bytes", sent)


def installed() -> Any | None:
    """The service, or None: the helper does without."""
    try:
        return importlib.import_module("microytmusic").YouTubeMusic()
    except ImportError:
        return None


def _shown(name: str, artist: str) -> str:
    name, artist = title(name), title(artist)
    return f"{name} by {artist}" if name and artist else name or artist or "A song"
