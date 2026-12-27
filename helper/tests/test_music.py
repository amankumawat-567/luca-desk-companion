import asyncio
from typing import Any

import httpx
import pytest

from app.device.messages import FromHelper, MusicControl, MusicEvent, MusicPlay
from app.music.dj import Dj, MusicFailed
from app.music.radio import Radio, RadioFailed, Station, rank, title


def row(id: str, name: str, **more: Any) -> dict[str, Any]:
    return {
        "stationuuid": id, "name": name, "url_resolved": f"http://{id}.example/live", "codec": "MP3",
        "bitrate": 128, "hls": 0, "lastcheckok": 1, "clickcount": 10, "tags": "", "language": "",
    } | more  # fmt: skip


def test_the_named_station_comes_before_a_popular_one() -> None:
    rows = [
        row("a", "Best of City Radio Mirchi Fans", clickcount=90000),
        row("b", "Radio Mirchi", clickcount=5),
    ]
    assert [s.id for s in rank(["Radio Mirchi"], "station", rows)] == ["b", "a"]


def test_a_style_prefers_stations_that_are_about_it() -> None:
    everything = ",".join(["jazz", *(f"tag{i}" for i in range(15))])
    rows = [row("a", "Hits FM", tags=everything, clickcount=5000), row("b", "Smooth Jazz", tags="jazz")]
    assert [s.id for s in rank(["jazz"], "style", rows)] == ["b", "a"]


@pytest.mark.parametrize(
    "more",
    [
        {"codec": "OGG"},
        {"hls": 1},
        {"lastcheckok": 0},
        {"bitrate": 320},
        {"url_resolved": "ftp://x/y", "url": ""},
    ],
)
def test_what_luca_cannot_play_is_left_out(more: dict[str, Any]) -> None:
    assert rank(["x"], "station", [row("a", "X", **more)]) == []


def test_titles_fit_the_screen() -> None:
    assert title("Radio City 91.1 FM | Mumbai | 128k") == "Radio City 91.1 FM"
    assert title("  Café   del Mar ") == "Cafe del Mar"
    assert title("रेडियो") == ""
    assert len(title("a" * 90)) == 40


def web(rows: dict[str, list[dict[str, Any]]], dead: set[str] = frozenset()) -> httpx.MockTransport:  # type: ignore[assignment]
    async def answer(request: httpx.Request) -> httpx.Response:
        host = request.url.host
        if "radio-browser" in host:
            q = next(v for k, v in request.url.params.items() if k in ("name", "tag", "language"))
            return httpx.Response(200, json=rows.get(q, []))
        if host.split(".")[0] in dead:
            return httpx.Response(404)
        if host == "moved.example" and request.url.path == "/live":
            return httpx.Response(302, headers={"location": "/new"})
        return httpx.Response(
            200,
            headers={"content-type": "audio/mpeg"},
            content=bytes(1 if host == "slow.example" else 20_000),
        )

    return httpx.MockTransport(answer)


async def test_only_stations_that_answer_are_offered() -> None:
    rows = {"jazz": [row(id, id, tags="jazz") for id in ("a", "slow", "moved")]}
    found = await Radio(web(rows, dead={"a"}), outside_only=False).find("jazz", "style")
    assert [(s.id, s.url) for s in found] == [("moved", "http://moved.example/new")]


async def test_old_hindi_songs_are_hindi() -> None:
    radio = Radio(web({"hindi": [row("h", "Hindi Gold", tags="hindi")]}), outside_only=False)
    assert [s.id for s in await radio.find("old hindi songs", "style")] == ["h"]


async def test_a_style_of_two_words_falls_back_to_one() -> None:
    radio = Radio(web({"piano": [row("p", "Piano", tags="piano")]}), outside_only=False)
    assert [s.id for s in await radio.find("relaxing piano", "style")] == ["p"]
    with pytest.raises(RadioFailed, match="No station"):
        await radio.find("relaxing piano", "station")


@pytest.mark.parametrize(
    "url", ["http://192.168.1.1/a", "http://127.0.0.1/a", "http://169.254.169.254/a", "http://[::1]/a"]
)
async def test_a_station_cannot_point_into_the_home(url: str) -> None:
    with pytest.raises(RadioFailed):
        await Radio(web({"x": [row("a", "X", url_resolved=url)]})).find("x", "station")


class FakeRadio(Radio):
    async def find(self, query: str, kind: Any) -> list[Station]:
        return [Station(i, i.upper(), f"http://{i}.example") for i in query.split()]


class FakeLuca:
    """Plays what it is given, except the broken ones."""

    def __init__(self, dj: Dj, broken: str = "", silent: bool = False, why: str = "") -> None:
        self.why = why
        self.dj, self.broken, self.silent = dj, broken.split(), silent
        self.sent: list[str] = []
        self.jobs: list[asyncio.Task[None]] = []
        self.playing = ""

    async def send(self, message: FromHelper) -> None:
        if isinstance(message, MusicControl):
            self.sent.append(message.action)
            if message.action == "stop" and self.playing:  # the real one says so too
                self.jobs.append(asyncio.create_task(self.says("paused", self.playing)))
                self.playing = ""
        elif isinstance(message, MusicPlay):
            id = message.track.track_id
            self.sent.append(id)
            self.playing = id
            if not self.silent:
                self.jobs.append(
                    asyncio.create_task(self.says("failed" if id in self.broken else "started", id))
                )

    async def says(self, name: Any, id: str) -> None:
        await self.dj.heard(
            MusicEvent(type="music.event", name=name, track_id=id, at=0, why=self.why), self.send
        )


async def test_a_dead_station_is_skipped() -> None:
    dj = Dj(FakeRadio())
    luca = FakeLuca(dj, broken="a")
    assert await dj.play("a b c", "style", luca.send) == "B"
    assert luca.sent == ["a", "b"]
    assert await dj.next(luca.send) == "C"


async def test_it_gives_up_after_three_and_tells_luca() -> None:
    dj = Dj(FakeRadio())
    luca = FakeLuca(dj, broken="a b c d")
    with pytest.raises(MusicFailed):
        await dj.play("a b c d", "style", luca.send)
    assert luca.sent == ["a", "b", "c", "stop"]


async def test_no_word_from_luca_counts_as_failed() -> None:
    dj = Dj(FakeRadio(), start_within=0.02)
    luca = FakeLuca(dj, silent=True)
    with pytest.raises(MusicFailed):
        await dj.play("a", "style", luca.send)


async def test_a_station_that_drops_later_is_replaced() -> None:
    dj = Dj(FakeRadio())
    luca = FakeLuca(dj)
    await dj.play("a b", "style", luca.send)
    await luca.says("failed", "a")
    await asyncio.gather(*luca.jobs)
    assert luca.sent == ["a", "b"]
    await luca.says("failed", "a")  # old news
    await luca.says("paused", "b")
    assert luca.sent == ["a", "b"]


async def test_bad_stations_do_not_follow_each_other_for_ever() -> None:
    dj = Dj(FakeRadio())
    luca = FakeLuca(dj)
    await dj.play("a b c d e", "radio", luca.send)
    for id in ("a", "b", "c"):
        await luca.says("failed", id)
    assert luca.sent == ["a", "b", "c", "stop"]


async def test_a_station_that_was_fine_is_opened_again(monkeypatch: pytest.MonkeyPatch) -> None:
    dj = Dj(FakeRadio())
    luca = FakeLuca(dj)
    await dj.play("a b", "radio", luca.send)
    monkeypatch.setattr("app.music.dj.PLAYED_WELL_S", 0)
    await luca.says("failed", "a")
    assert luca.sent == ["a", "a"]
