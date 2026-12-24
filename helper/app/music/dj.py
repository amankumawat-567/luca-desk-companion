"""Decides what plays and what comes next. Luca has the sound, and tells how it went."""

import asyncio
import logging
from collections.abc import Awaitable, Callable

from app.device.messages import FromHelper, MusicControl, MusicEvent, MusicPlay, Track
from app.music.radio import Kind, Radio, RadioFailed, Station

log = logging.getLogger("luca.music")

START_WITHIN_S = 9.5  # Luca itself gives up after 8
MOST_SKIPS = 3  # in a row, before giving up

Send = Callable[[FromHelper], Awaitable[None]]


class Dj:
    def __init__(self, radio: Radio, start_within: float = START_WITHIN_S) -> None:
        self._radio = radio
        self._start_within = start_within
        self._stations: list[Station] = []
        self._at = 0
        self._skips = 0
        self._opening: tuple[str, asyncio.Future[bool]] | None = None

    async def play(self, query: str, kind: Kind, send: Send) -> str:
        """Raises RadioFailed if nothing could be played."""
        self._stations = await self._radio.find(query, kind)
        self._at = self._skips = 0
        return await self._until_one_plays(send)

    async def next(self, send: Send) -> str:
        if len(self._stations) < 2:
            raise RadioFailed("There is nothing after this one.")
        self._at = (self._at + 1) % len(self._stations)
        self._skips = 0
        return await self._until_one_plays(send)

    async def _until_one_plays(self, send: Send) -> str:
        while True:
            station = self._stations[self._at]
            self._opening = (station.id, asyncio.get_running_loop().create_future())
            mine = self._opening
            await self._open(station, send)
            try:
                async with asyncio.timeout(self._start_within):
                    playing = await mine[1]
            except TimeoutError:
                playing = False
            finally:
                if self._opening is mine:
                    self._opening = None
            if playing:
                self._skips = 0
                return station.title
            if not self._skip():
                await send(MusicControl(action="stop"))  # it may still be trying
                raise RadioFailed("The stations for that would not play.")

    async def _open(self, station: Station, send: Send) -> None:
        track = Track(track_id=station.id, source="radio", title=station.title)
        await send(MusicPlay(track=track, url=station.url))

    def _skip(self) -> bool:
        self._skips += 1
        if self._skips >= min(MOST_SKIPS, len(self._stations)):
            return False
        self._at = (self._at + 1) % len(self._stations)
        return True

    async def heard(self, event: MusicEvent, send: Send) -> None:
        """From Luca: how the music is doing."""
        log.info("%s track=%s", event.name, event.track_id[:12])
        if self._opening and self._opening[0] == event.track_id and not self._opening[1].done():
            if event.name in ("started", "failed", "ended"):
                self._opening[1].set_result(event.name == "started")
            return
        if self._opening or not self._stations or self._stations[self._at].id != event.track_id:
            return
        if event.name == "started":
            self._skips = 0
        elif event.name in ("failed", "ended") and self._skip():  # a station has no end of its own
            await self._open(self._stations[self._at], send)
