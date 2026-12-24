"""A small YouTube Music service: finds songs, and streams their sound as plain AAC. Knows nothing of Luca.

FOR PERSONAL USE ONLY: it is against YouTube's terms of service. See README.md beside this file.

No account, cookies or proxies. Needs ffmpeg. With Deno, yt-dlp has a second way to try.
"""

import asyncio
import contextlib
import logging
import re
import shutil
import time
from collections.abc import AsyncIterator
from dataclasses import dataclass
from typing import Any

import httpx
import yt_dlp
from ytmusicapi import YTMusic

log = logging.getLogger("microytmusic")

LONGEST_S = 20 * 60
KEEP_LINK_S = 30 * 60
PIECE_BYTES = 512_000  # YouTube slows down whoever asks for all of it at once
FORMATS = "139/140/bestaudio[ext=m4a]"  # about 48 kbps first: plenty for a small speaker
ID = re.compile(r"[\w-]{11}")


@dataclass(frozen=True)
class Song:
    id: str
    title: str
    artist: str
    seconds: int | None


class SongFailed(Exception):
    pass


@dataclass(frozen=True)
class _Link:
    url: str
    headers: dict[str, str]
    size: int | None
    until: float


class YouTubeMusic:
    def __init__(self) -> None:
        self._api: YTMusic | None = None
        self._links: dict[str, _Link] = {}
        self._one_at_a_time = asyncio.Lock()
        self.problem = ""  # what YouTube last said when it refused

    # Finding
    async def songs(self, query: str) -> list[Song]:
        return _songs(await self._ask("search", query, filter="songs", limit=20))

    async def like(self, id: str) -> list[Song]:
        """What goes well after it, without the song itself."""
        found = await self._ask("get_watch_playlist", id, limit=25)
        return [s for s in _songs(found.get("tracks") or []) if s.id != id]

    async def album(self, query: str) -> list[Song]:
        albums = await self._ask("search", query, filter="albums", limit=3)
        for album in albums:
            if id := album.get("browseId"):
                return _songs((await self._ask("get_album", id)).get("tracks") or [])
        return []

    async def _ask(self, what: str, *args: Any, **more: Any) -> Any:
        def ask() -> Any:
            self._api = self._api or YTMusic()
            return getattr(self._api, what)(*args, **more)

        try:
            async with asyncio.timeout(8):
                return await asyncio.to_thread(ask)
        except Exception as e:  # it reads web pages, so anything may go wrong in there
            log.warning("%s: %s", what, type(e).__name__)
            raise SongFailed("YouTube Music is not answering.") from e

    # The sound
    async def prepare(self, id: str) -> None:
        """Gets the link now, so a dead song is found before anyone waits for it."""
        await self._link(id)

    def forget(self, id: str) -> None:
        self._links.pop(id, None)

    async def _link(self, id: str) -> _Link:
        if not ID.fullmatch(id):
            raise SongFailed("That is not a song.")
        async with self._one_at_a_time:
            now = time.monotonic()
            self._links = {k: v for k, v in self._links.items() if v.until > now}
            if id not in self._links:
                try:
                    self._links[id] = await asyncio.to_thread(_find_link, id)
                except SongFailed as e:
                    self.problem = str(e)
                    raise
                self.problem = ""
            return self._links[id]

    async def stream(self, id: str, at: float = 0) -> AsyncIterator[bytes]:
        """AAC in ADTS frames, from second `at`. Only repackaged, never converted."""
        link = await self._link(id)
        ffmpeg = await asyncio.create_subprocess_exec(
            "ffmpeg", "-v", "error", "-i", "pipe:0", "-vn", "-c", "copy", "-f", "adts",
            "-flush_packets", "1", "pipe:1",
            stdin=asyncio.subprocess.PIPE, stdout=asyncio.subprocess.PIPE, stderr=asyncio.subprocess.DEVNULL,
        )  # fmt: skip
        assert ffmpeg.stdin and ffmpeg.stdout
        feeding = asyncio.create_task(self._feed(id, link, ffmpeg.stdin))
        skip = Skip(at)
        try:
            while data := await ffmpeg.stdout.read(8192):
                if kept := skip.feed(data):
                    yield kept
        finally:
            feeding.cancel()
            with contextlib.suppress(ProcessLookupError):
                ffmpeg.kill()
            await asyncio.gather(feeding, ffmpeg.wait(), return_exceptions=True)

    async def _feed(self, id: str, link: _Link, to: asyncio.StreamWriter) -> None:
        got, fresh = 0, True
        try:
            async with httpx.AsyncClient(timeout=10, follow_redirects=True) as web:
                while link.size is None or got < link.size:
                    ask = link.headers | {"Range": f"bytes={got}-{got + PIECE_BYTES - 1}"}
                    reply = await web.get(link.url, headers=ask)
                    if reply.status_code == 416:
                        break
                    if reply.status_code != 206:
                        self.forget(id)
                        if fresh:  # a new link often works
                            fresh = False
                            link = await self._link(id)
                            continue
                        log.warning("the link was refused: %s", reply.status_code)
                        break
                    got += len(reply.content)
                    to.write(reply.content)
                    await to.drain()
                    if len(reply.content) < PIECE_BYTES:
                        break
        except (httpx.HTTPError, OSError, SongFailed) as e:
            log.warning("the song stopped coming: %s", type(e).__name__)
        finally:
            to.close()


class Skip:
    """Drops whole ADTS frames until a moment in the song."""

    RATES = (96000, 88200, 64000, 48000, 44100, 32000, 24000, 22050, 16000, 12000, 11025, 8000, 7350)

    def __init__(self, seconds: float) -> None:
        self._left = seconds
        self._waiting = b""

    def feed(self, data: bytes) -> bytes:
        if self._left <= 0:
            return data
        data = self._waiting + data
        at = 0
        while self._left > 0 and at + 7 <= len(data):
            size = (data[at + 3] & 3) << 11 | data[at + 4] << 3 | data[at + 5] >> 5
            rate = data[at + 2] >> 2 & 15
            if data[at] != 0xFF or size < 7 or rate >= len(self.RATES):
                self._left = 0  # not what we thought: rather from the start than not at all
                break
            if at + size > len(data):
                break
            at += size
            self._left -= 1024 / self.RATES[rate]
        self._waiting = b"" if self._left <= 0 else data[at:]
        return data[at:] if self._left <= 0 else b""


def _find_link(id: str) -> _Link:
    # The first way needs no JavaScript, which takes a small server most of a minute.
    ways: list[dict[str, Any]] = [{"extractor_args": {"youtube": {"player_client": ["visionos"]}}}]
    if shutil.which("deno"):
        ways.append({})  # whatever yt-dlp thinks best
    options = {"quiet": True, "no_warnings": True, "noprogress": True, "format": FORMATS, "socket_timeout": 8}
    why = ""
    for way in ways:
        try:
            with yt_dlp.YoutubeDL({**options, **way, "logger": _Silent()}) as ytdl:
                found = ytdl.extract_info(f"https://music.youtube.com/watch?v={id}", download=False)
            headers = dict(found.get("http_headers") or {})
            return _Link(found["url"], headers, found.get("filesize"), time.monotonic() + KEEP_LINK_S)
        except Exception as e:  # the same: another site's inner workings
            why = re.sub(r"\s+", " ", str(e)).removeprefix("ERROR: ")[:160]
            log.warning("no link: %s", why)
    raise SongFailed(why)


class _Silent:
    """yt-dlp would print to the log; what matters is said above."""

    def debug(self, _: str) -> None: ...
    def warning(self, _: str) -> None: ...
    def error(self, _: str) -> None: ...


def _songs(rows: list[dict[str, Any]]) -> list[Song]:
    songs = []
    for row in rows:
        id, seconds = row.get("videoId"), row.get("duration_seconds") or _seconds(row.get("length"))
        if not id or not ID.fullmatch(id) or row.get("isAvailable") is False or (seconds or 0) > LONGEST_S:
            continue
        artist = ((row.get("artists") or [{}])[0] or {}).get("name") or ""
        songs.append(Song(id, str(row.get("title") or ""), artist, seconds))
    return songs


def _seconds(length: Any) -> int | None:
    if not isinstance(length, str) or not re.fullmatch(r"\d+(:\d\d){1,2}", length):
        return None
    total = 0
    for part in length.split(":"):
        total = total * 60 + int(part)
    return total
