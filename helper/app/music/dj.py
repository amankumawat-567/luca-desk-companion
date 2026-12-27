"""Decides what plays and what comes next. Luca has the sound, and tells how it went."""

import asyncio
import logging
import time
from collections.abc import Awaitable, Callable, Coroutine
from typing import Any, Literal

from app.device.messages import FromHelper, MusicControl, MusicEvent, MusicPlay, Track
from app.music.radio import Radio, RadioFailed, Station
from app.music.songs import Song, Songs, SongsFailed
from app.music.styles import Sorter, Style

log = logging.getLogger("luca.music")

START_WITHIN_S = 9.5  # Luca itself gives up after 8
SONG_LONGER_S = 6  # and after 14 for a song
MOST_SKIPS = 3  # in a row, before giving up
MOST_SONG_SKIPS = 2  # then a station takes over
PLAYED_WELL_S = 60  # what drops out sooner counts as a skip, or bad stations would follow each other for ever

WHY = {
    "robot": "YouTube takes Luca for a robot just now",
    "unavailable": "YouTube does not let that one be played on Luca",
    "refused": "YouTube stopped sending it",
    "network": "YouTube could not be reached",
    "slow": "it took too long to arrive",
}

Send = Callable[[FromHelper], Awaitable[None]]
Kind = Literal["station", "radio", "style", "song", "artist", "album", "playlist"]
GOES_ON = ("station", "radio", "style", "artist")  # the others are over when they end


class MusicFailed(Exception):
    """The message is plain enough for Luca to say."""


class Dj:
    def __init__(
        self,
        radio: Radio,
        songs: Songs | None = None,
        start_within: float = START_WITHIN_S,
        sorter: Sorter | None = None,
    ) -> None:
        self._radio = radio
        self._songs = songs
        self._start_within = start_within
        self._sorter = sorter
        self._styles: dict[str, Style | None] = {}  # of the songs in the queue, as far as they are known
        self._queue: list[Station | Song] = []
        self._at = 0
        self._skips = 0
        self._asked_for = ""
        self._why = ""
        self._failed = False  # what you asked for was found, but did not play
        self._opening: tuple[str, asyncio.Future[bool]] | None = None
        self._goes_on = False  # after the last song come more like it
        self._on_since: float | None = None
        self._stopped = ""  # by the helper itself, so Luca's "paused" about it is no wish of yours
        self._wish = 0  # goes up with everything you ask for, so older work can tell it is late
        self._ahead: set[asyncio.Task[None]] = set()

    @property
    def has_songs(self) -> bool:
        return self._songs is not None

    @property
    def has_more_like_it(self) -> bool:
        """After a song that would not play, next() can find others."""
        return bool(self._queue) and self._failed

    async def warm_up(self) -> None:
        if self._songs:
            await self._songs.warm_up()

    async def play(self, query: str, kind: Kind, send: Send, style: Style | None = None) -> str:
        """Raises MusicFailed if nothing could be played. The style is what you know of the first one."""
        self._wish += 1
        wish = self._wish
        self._failed = False
        try:
            queue = await self._find(query, kind)
        except (RadioFailed, SongsFailed) as e:
            raise MusicFailed(str(e)) from e
        if wish != self._wish:
            raise MusicFailed("Something else was asked for.")
        self._goes_on = kind in GOES_ON
        self._queue, self._asked_for = queue, query
        self._at = self._skips = 0
        self._styles = {}
        songs = [e for e in queue if isinstance(e, Song)]
        if songs and style:
            self._styles[songs[0].id] = style
        elif isinstance(queue[0], Station) and style:
            self._styles = {e.id: style for e in queue}  # for those whose tags say nothing
        self._sort(songs)
        try:
            return await self._until_one_plays(send, or_another=kind != "song")
        except MusicFailed:
            if kind != "style" or not songs or wish != self._wish:
                raise
        log.info("no songs for that style, so radio plays")
        return await self.play(query, "radio", send, style)

    async def _find(self, query: str, kind: Kind) -> list[Station | Song]:
        if kind == "station" or kind == "radio":
            return [*await self._radio.find(query, "station" if kind == "station" else "style")]
        if self._songs:
            try:
                return [*await self._songs.find(query, kind)]
            except SongsFailed:
                if kind != "style":
                    raise
        elif kind != "style":
            raise MusicFailed("Songs are not set up on this helper, only radio.")
        return [*await self._radio.find(query, "style")]

    def _sort(self, songs: list[Song]) -> None:
        """Finds the styles meanwhile. A song that starts before has the ordinary music face."""
        songs = [s for s in songs if s.id not in self._styles]
        if not self._sorter or not songs:
            return
        styles = self._styles

        async def sort() -> None:
            assert self._sorter
            found = await self._sorter.sort([s.title for s in songs])
            styles.update(zip((s.id for s in songs), found, strict=True))

        self._meanwhile(sort())

    def _meanwhile(self, work: Coroutine[Any, Any, None]) -> None:
        task = asyncio.create_task(work)
        self._ahead.add(task)
        task.add_done_callback(self._ahead.discard)

    async def next(self, send: Send) -> str:
        self._wish += 1
        self._skips = 0
        self._goes_on = True  # you want more than what you named
        if not await self._step():
            raise MusicFailed("There is nothing after this one.")
        return await self._until_one_plays(send)

    async def _step(self) -> bool:
        """On to the next. After the last song come more like it, unless you named what to play."""
        if not self._queue:
            return False
        now = self._queue[self._at]
        if isinstance(now, Station):
            self._at = (self._at + 1) % len(self._queue)
            return len(self._queue) > 1
        if self._at + 1 >= len(self._queue) and self._goes_on:
            await self._add_more(now)
        if self._at + 1 >= len(self._queue):
            return False
        self._at += 1
        return True

    async def _add_more(self, song: Song) -> None:
        assert self._songs
        queue = self._queue
        had = {s.id for s in queue}
        try:
            more = await self._songs.like(song)
        except SongsFailed as e:
            log.warning("nothing more: %s", e)
            return
        if queue[-1] is song:  # nobody else was quicker
            new = [s for s in more if s.id not in had]
            queue += new
            self._sort(new)

    async def _until_one_plays(self, send: Send, or_another: bool = True) -> str:
        """or_another: if the first one fails, others may play in its place without a word."""
        wish = self._wish
        while True:
            entry = self._queue[self._at]
            self._opening = (entry.id, asyncio.get_running_loop().create_future())
            mine = self._opening
            playing = False
            self._why = "slow"
            try:
                if wish == self._wish:
                    await self._open(entry, send)
                    longer = SONG_LONGER_S if isinstance(entry, Song) else 0
                    async with asyncio.timeout(self._start_within + longer):
                        playing = await mine[1]
            except TimeoutError:
                pass
            finally:
                if self._opening is mine:
                    self._opening = None
            if playing:
                self._went_well(entry)
                return entry.title
            if wish != self._wish:
                raise MusicFailed("Something else was asked for.")
            if not or_another or not await self._skip(entry):
                await self._stop(entry, send)  # it may still be trying
                self._failed = isinstance(entry, Song)
                raise MusicFailed(
                    "The stations for that would not play."
                    if isinstance(entry, Station)
                    else f"{entry.title} would not play: {WHY.get(self._why, 'YouTube did not give it')}."
                )

    async def _stop(self, entry: Station | Song, send: Send) -> None:
        self._stopped = entry.id
        await send(MusicControl(action="stop"))

    async def _open(self, entry: Station | Song, send: Send) -> None:
        self._stopped = ""
        style = self._styles.get(entry.id)
        if isinstance(entry, Station):
            style = entry.style or style
            track, url = Track(track_id=entry.id, source="radio", title=entry.title, style=style), entry.url
        else:
            track = Track(
                track_id=entry.id, source="youtube", title=entry.title, seconds=entry.seconds, style=style
            )
            url = entry.link
        await send(MusicPlay(track=track, url=url))

    def _went_well(self, entry: Station | Song) -> None:
        self._on_since = time.monotonic()
        if self._goes_on and isinstance(entry, Song) and entry is self._queue[-1]:
            # The next one should follow at once.
            self._meanwhile(self._add_more(entry))

    async def _skip(self, entry: Station | Song) -> bool:
        self._skips += 1
        if isinstance(entry, Song):
            return self._skips < MOST_SONG_SKIPS and await self._step()
        return self._skips < min(MOST_SKIPS, len(self._queue)) and await self._step()

    async def heard(self, event: MusicEvent, send: Send) -> None:
        """From Luca: how the music is doing."""
        log.info("%s track=%s", event.name, event.track_id[:12])
        if event.name == "paused" and event.track_id == self._stopped:
            self._stopped = ""
            return
        if event.name == "paused":
            self._wish += 1  # paused or stopped: nothing should start by itself now
        if self._opening and self._opening[0] == event.track_id and not self._opening[1].done():
            self._why = event.why
            self._opening[1].set_result(event.name == "started")
            return
        if event.name == "paused":
            return
        if self._opening or not self._queue or self._queue[self._at].id != event.track_id:
            return
        entry = self._queue[self._at]
        wish = self._wish
        if event.name == "started":
            self._on_since = time.monotonic()  # you let it go on after a pause
            return
        if event.name == "ended" and isinstance(entry, Song):
            self._skips = 0
            more = await self._step()
        else:  # a station has no end of its own
            well = self._on_since is not None and time.monotonic() - self._on_since >= PLAYED_WELL_S
            if well:
                self._skips = 0
            # A station that was fine is most likely fine again: better than another one.
            more = (well and isinstance(entry, Station)) or await self._skip(entry)
            if not more and wish == self._wish and isinstance(entry, Song) and self._goes_on:
                await self._radio_instead(send)
                return
        if wish != self._wish:
            return
        if more:
            await self._go_on(send)
        else:
            await self._stop(entry, send)

    async def _go_on(self, send: Send) -> None:
        wish = self._wish
        try:
            await self._until_one_plays(send)
        except MusicFailed:
            if wish == self._wish and self._goes_on and isinstance(self._queue[self._at], Song):
                await self._radio_instead(send)

    async def _radio_instead(self, send: Send) -> None:
        wish = self._wish
        for query in (self._asked_for, "hits"):
            try:
                stations = await self._radio.find(query, "style")
            except RadioFailed:
                continue
            if wish != self._wish:
                return
            log.info("songs fail, so radio plays")
            self._queue, self._at, self._skips = [*stations], 0, 0
            try:
                await self._until_one_plays(send)
            except MusicFailed as e:
                log.warning("%s", e)
            return
