import asyncio
import time
from collections.abc import AsyncIterator
from dataclasses import dataclass
from pathlib import Path
from typing import Any

import httpx
import pytest

from app.main import create_app
from app.music.dj import Dj, MusicFailed
from app.music.songs import Songs
from app.store.sqlite import SqliteStore
from app.tools.base import ToolFailed
from app.tools.core import music
from tests.scripted import settings, until
from tests.test_music import FakeLuca, FakeRadio


@dataclass
class Found:
    id: str
    title: str
    artist: str = "Xi"
    seconds: int = 200


class FakeService:
    def __init__(self, dead: str = "") -> None:
        self.dead, self.prepared = dead.split(), list[str]()

    async def songs(self, query: str) -> list[Found]:
        return [Found(i, i.upper() + " Song") for i in query.split()]

    async def like(self, id: str) -> list[Found]:
        return [Found(id + "+", id.upper() + "+ Song")]

    async def prepare(self, id: str) -> None:
        self.prepared.append(id)
        if id in self.dead:
            raise RuntimeError

    def forget(self, id: str) -> None: ...

    async def stream(self, id: str, at: float) -> AsyncIterator[bytes]:
        yield b"sound" * 100


def dj_with(tmp_path: Path, dead: str = "") -> tuple[Dj, FakeService, SqliteStore]:
    service, store = FakeService(dead), SqliteStore(tmp_path / "l.db")
    return Dj(FakeRadio(), Songs(store, "secret", service)), service, store


async def test_songs_like_it_follow_and_are_ready_in_time(tmp_path: Path) -> None:
    dj, service, _ = dj_with(tmp_path)
    luca = FakeLuca(dj)
    assert await dj.play("a b", "song", luca.send) == "A Song by Xi"
    await until(lambda: "a+" in service.prepared)
    await luca.says("ended", "a")
    assert luca.sent == ["a", "a+"]


async def test_an_artist_is_a_queue(tmp_path: Path) -> None:
    dj, _, _ = dj_with(tmp_path)
    luca = FakeLuca(dj)
    await dj.play("a b c", "artist", luca.send)
    await dj.next(luca.send)
    await luca.says("ended", "b")
    assert luca.sent == ["a", "b", "c"]


async def test_two_dead_songs_end_in_a_station(tmp_path: Path) -> None:
    dj, _, _ = dj_with(tmp_path, dead="b c")
    luca = FakeLuca(dj)
    dj._get_ahead = lambda song: asyncio.sleep(0)  # type: ignore[method-assign]  # it would weed them out
    await dj.play("a b c", "artist", luca.send)
    await luca.says("ended", "a")
    await asyncio.gather(*luca.jobs)
    assert [x for x in luca.sent if x != "stop"] == [
        "a",
        "a",
    ]  # the fake radio names its stations after the request, "a b c"


async def test_a_dead_song_in_a_chat_is_told(tmp_path: Path) -> None:
    dj, _, _ = dj_with(tmp_path, dead="a a+")
    with pytest.raises(MusicFailed, match="Offer a station"):
        await dj.play("a", "song", FakeLuca(dj).send)


async def test_a_stop_while_the_next_one_is_being_found_counts(tmp_path: Path) -> None:
    dj, service, _ = dj_with(tmp_path)
    luca = FakeLuca(dj)
    await dj.play("a b", "artist", luca.send)
    going = asyncio.Event()

    async def slow(id: str) -> None:
        await going.wait()

    service.prepare = slow  # type: ignore[method-assign]
    late = asyncio.create_task(luca.says("ended", "a"))
    await asyncio.sleep(0.01)
    await luca.says("paused", "a")
    going.set()
    await late
    assert luca.sent == ["a"]


async def test_songs_stop_before_the_free_data_does(tmp_path: Path) -> None:
    dj, _, store = dj_with(tmp_path)
    await store.add_usage("song_bytes", 3_900_000_000)
    await store.add_usage("voice_bytes", 100_000_000)
    with pytest.raises(MusicFailed, match="Radio still works"):
        await dj.play("a", "song", FakeLuca(dj).send)


async def test_only_a_signed_link_gives_sound(tmp_path: Path) -> None:
    config = settings(data_file=tmp_path / "l.db")
    app = create_app(config, songs=FakeService())
    signer = Songs(SqliteStore(tmp_path / "l.db"), config.device_token.get_secret_value())
    link = signer.link(type("S", (), {"id": "abcdefghijk"})(), "http://x")
    async with httpx.AsyncClient(transport=httpx.ASGITransport(app)) as web:
        good = await web.get(link + "&at=12")
        assert good.status_code == 200 and good.content == b"sound" * 100
        assert (await web.get(link.replace("abcdefghijk", "abcdefghijX"))).status_code == 403
        assert (await web.get(link.replace("expires=1", "expires=2"))).status_code == 403
        old = int(time.time()) - 1
        assert (
            await web.get(
                f"http://x/v1/music/stream/abcdefghijk.aac?expires={old}&sig={signer._sign('abcdefghijk', old)}"
            )
        ).status_code == 403
        assert (await web.get(link + "&at=-1")).status_code == 400


def test_skipping_drops_whole_frames() -> None:
    skip_class: Any = pytest.importorskip("microytmusic").Skip
    size = 100
    head = bytes(
        [0xFF, 0xF1, 0x40 | 7 << 2, 0x80 | size >> 11, size >> 3 & 255, (size & 7) << 5, 0xFC]
    )  # 22 kHz
    frames = b"".join(head + bytes([n]) * (size - 7) for n in range(100))
    skip = skip_class(2.0)
    out = b"".join(skip.feed(frames[i : i + 33]) for i in range(0, len(frames), 33))
    assert len(out) % size == 0 and out[:7] == head and out[7] == 44  # 44 frames of 46 ms
    assert skip_class(0).feed(b"x") == b"x"


async def test_radio_like_it_when_a_song_cannot_be_had(tmp_path: Path) -> None:
    dj, _, _ = dj_with(tmp_path, dead="a a+")
    luca = FakeLuca(dj)

    class Around:
        send = staticmethod(luca.send)

        def end_soon(self) -> None: ...

    tool = music(dj)
    args = tool.args(action="play", query="a", kind="song", instead="bollywood")
    assert "BOLLYWOOD" in await tool.run(args, Around())  # type: ignore[arg-type]
    with pytest.raises(ToolFailed):
        await tool.run(tool.args(action="play", query="a", kind="song"), Around())  # type: ignore[arg-type]
