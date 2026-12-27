import asyncio
from typing import Any

import pytest

from app.device.messages import FromHelper, MusicPlay
from app.music.dj import Dj, MusicFailed
from app.music.songs import Song, Songs
from app.music.styles import Sorter, style_of_tags
from app.tools.base import ToolFailed
from app.tools.core import music
from tests.scripted import until
from tests.test_memory import ScriptedBrain
from tests.test_music import FakeLuca, FakeRadio


def row(id: str, **more: Any) -> dict[str, Any]:
    return {"videoId": id.ljust(11, "_"), "title": f"{id.upper()} Song", "artists": [{"name": "Xi"}], **more}


class FakeYouTube:
    """Answers like ytmusicapi."""

    def __init__(self) -> None:
        self.asked = list[str]()
        self.lists = dict[str, list[dict[str, Any]]]()

    def search(self, query: str, filter: str, limit: int) -> list[dict[str, Any]]:
        self.asked.append(filter)
        if filter.endswith("playlists"):
            return self.lists.get(filter, [])
        return (
            [{"browseId": None}, {"browseId": query}]
            if filter == "albums"
            else [row(i) for i in query.split()]
        )

    def get_album(self, id: str) -> dict[str, Any]:
        return {"tracks": [row(i) for i in id.split()]}

    def get_playlist(self, id: str, limit: int) -> dict[str, Any]:
        self.asked.append(id)
        if id == "shut":
            raise KeyError("contents")
        return {"tracks": [row(i) for i in id.split("-")[1:]]}

    def get_watch_playlist(self, id: str, limit: int) -> dict[str, Any]:
        self.asked.append("like")
        return {"tracks": [row(id), row(id.rstrip("_") + "-", title="Like it")]}


def dj_with() -> tuple[Dj, FakeYouTube]:
    service = FakeYouTube()
    return Dj(FakeRadio(), Songs(service)), service


def dead(*names: str) -> str:
    return " ".join(n.ljust(11, "_") for n in names)


def ids(luca: FakeLuca) -> list[str]:
    return [i.rstrip("_") for i in luca.sent]


@pytest.mark.parametrize(("kind", "query"), [("song", "a b"), ("album", "a"), ("playlist", "mine")])
async def test_what_you_named_is_all_that_plays(kind: Any, query: str) -> None:
    dj, service = dj_with()
    service.lists["playlists"] = [{"title": "Mine", "browseId": "VL-a"}]
    luca = FakeLuca(dj)
    await dj.play(query, kind, luca.send)
    await luca.says("ended", luca.sent[0])
    await asyncio.gather(*luca.jobs)
    assert ids(luca) == ["a", "stop"] and "like" not in service.asked
    await dj.next(luca.send)  # but you may ask for more
    assert ids(luca) == ["a", "stop", "a-"]


async def test_a_named_song_that_breaks_off_brings_nothing_else() -> None:
    dj, _ = dj_with()
    luca = FakeLuca(dj)
    await dj.play("a", "song", luca.send)
    await luca.says("failed", luca.sent[0])
    assert ids(luca) == ["a", "stop"]


async def test_a_playlist_plays_in_order_from_its_name_or_link() -> None:
    dj, service = dj_with()
    service.lists["playlists"] = [
        {"title": "Road", "browseId": "VL-x"},
        {"title": "Road Trip", "browseId": "VL-c-a-b"},
    ]
    luca = FakeLuca(dj)
    await dj.play("road trip", "playlist", luca.send)
    await luca.says("ended", luca.sent[0])
    assert ids(luca) == ["c", "a"]
    await dj.play("https://www.youtube.com/watch?v=abc&list=PL_________-d", "playlist", luca.send)
    assert ids(luca)[-1] == "d"


async def test_a_private_playlist_is_told() -> None:
    dj, service = dj_with()
    service.get_playlist = None  # type: ignore[method-assign, assignment]
    with pytest.raises(MusicFailed, match="may be private"):
        await dj.play("https://youtube.com/playlist?list=PL__________", "playlist", FakeLuca(dj).send)


async def test_a_mood_is_a_playlist_and_radio_only_if_there_is_none() -> None:
    dj, service = dj_with()
    service.lists["featured_playlists"] = [
        {"title": "Chill Christmas", "browseId": "VL-x"},
        {"title": "Chill Gone", "browseId": None},
        {"title": "Chill Shut", "browseId": "shut"},
        {"title": "Deep Chill", "browseId": "VL-a-b"},
    ]
    luca = FakeLuca(dj)
    await dj.play("chill", "style", luca.send)
    await luca.says("ended", luca.sent[0])
    assert sorted(ids(luca)) == ["a", "b"]
    luca.broken = dead("a", "b").split()
    assert await dj.play("chill", "style", luca.send) == "CHILL"
    assert luca.sent[-2:] == ["stop", "chill"]
    service.lists.clear()
    assert await dj.play("jazz", "style", luca.send) == "JAZZ"


async def test_songs_like_it_follow_and_are_found_in_time() -> None:
    dj, service = dj_with()
    luca = FakeLuca(dj)
    assert await dj.play("a", "artist", luca.send) == "A Song by Xi"
    await until(lambda: len(dj._queue) == 2)
    await luca.says("ended", luca.sent[0])
    assert ids(luca) == ["a", "a-"]
    assert service.asked[:2] == ["songs", "like"]


async def test_an_artist_is_a_queue() -> None:
    dj, _ = dj_with()
    luca = FakeLuca(dj)
    await dj.play("a b c", "artist", luca.send)
    await dj.next(luca.send)
    await luca.says("ended", luca.sent[1])
    assert ids(luca) == ["a", "b", "c"]


async def test_an_album_plays_in_order() -> None:
    dj, service = dj_with()
    luca = FakeLuca(dj)
    await dj.play("c a b", "album", luca.send)
    await dj.next(luca.send)
    assert ids(luca) == ["c", "a"] and service.asked == ["albums"]


async def test_luca_gets_the_song_by_its_id() -> None:
    assert Song("cI6ROc4YvZ4", "Khat", 212).link == "youtube:cI6ROc4YvZ4"


async def test_long_and_missing_ones_are_left_out() -> None:
    service = FakeYouTube()
    rows = [
        row("a", length="1:02:03"),
        row("b", isAvailable=False),
        {"title": "no id"},
        row("c", length="3:32"),
    ]
    service.search = lambda *a, **k: rows  # type: ignore[method-assign]
    found = await Songs(service).find("x", "artist")
    assert [(s.id[0], s.seconds) for s in found] == [("c", 212)]


async def test_youtube_not_answering_is_told() -> None:
    class Broken:
        def search(self, *_: Any, **__: Any) -> None:
            raise KeyError("changed again")

    with pytest.raises(MusicFailed, match="not answering"):
        await Dj(FakeRadio(), Songs(Broken())).play("a", "song", lambda _: asyncio.sleep(0))


async def test_a_dead_song_is_skipped_and_two_end_in_a_station() -> None:
    dj, _ = dj_with()
    luca = FakeLuca(dj, broken=dead("b", "c"))
    await dj.play("a b c", "artist", luca.send)
    await luca.says("ended", luca.sent[0])
    await until(lambda: len(luca.sent) >= 5)
    # "stop" ends the last try; the fake radio names its stations after the request, "a b c"
    assert luca.sent[0:3] == dead("a", "b", "c").split() and luca.sent[3:5] == ["stop", "a"]


async def test_a_dead_song_in_a_chat_is_told_and_nothing_else_plays_unasked() -> None:
    dj, _ = dj_with()
    luca = FakeLuca(dj, broken=dead("a"), why="robot")
    with pytest.raises(MusicFailed, match="A Song by Xi would not play: YouTube takes Luca for a robot"):
        await dj.play("a", "song", luca.send)
    assert luca.sent[1:] == ["stop"]


async def test_a_stop_while_more_songs_are_being_found_counts() -> None:
    dj, _ = dj_with()
    luca = FakeLuca(dj)
    going = asyncio.Event()

    async def slow(song: Song) -> None:
        await going.wait()
        dj._queue.append(Song("late_______", "Late", 200))

    dj._add_more = slow  # type: ignore[method-assign]
    await dj.play("a", "artist", luca.send)
    late = asyncio.create_task(luca.says("ended", luca.sent[0]))
    await asyncio.sleep(0.01)
    await luca.says("paused", luca.sent[0])
    going.set()
    await late
    assert ids(luca) == ["a"]


async def test_something_similar_is_offered_when_a_song_cannot_be_had() -> None:
    class Around:
        def __init__(self, luca: FakeLuca) -> None:
            self.send = luca.send

        def end_soon(self) -> None: ...

    async def ask(dj: Dj, luca: FakeLuca, **args: Any) -> str:
        tool = music(dj)
        return await tool.run(tool.args(**args), Around(luca))  # type: ignore[arg-type]

    wish = {"action": "play", "query": "a", "kind": "song", "instead": "bollywood"}
    dj, _ = dj_with()
    luca = FakeLuca(dj, broken=dead("a"))
    with pytest.raises(ToolFailed, match=r"ask if you should .* similar.*action next"):
        await ask(dj, luca, **wish)
    assert "Like it" in await ask(dj, luca, action="next")
    # The similar ones fail too, or the song was never found: then radio is offered.
    dj, _ = dj_with()
    luca = FakeLuca(dj, broken=dead("a", "a-", "a--"))
    with pytest.raises(ToolFailed, match="action next"):
        await ask(dj, luca, **wish)
    with pytest.raises(ToolFailed, match="kind radio"):
        await ask(dj, luca, action="next", instead="bollywood")
    dj, service = dj_with()
    service.search = lambda *a, **k: []  # type: ignore[method-assign]
    with pytest.raises(ToolFailed, match=r"Nothing was found.*query bollywood"):
        await ask(dj, FakeLuca(dj), **wish)


def test_a_stations_tags_pick_its_face() -> None:
    for tags, style in (
        ("bollywood,hindi", "pop"),
        ("jazz,smooth jazz", "lofi"),
        ("hard rock,80s", "rock"),
        ("Punjabi,Bhangra", "dance"),
        ("rap,hip-hop,pop", "hiphop"),
        ("classical", "focus"),
        ("love songs", "romantic"),
        ("trapani", None),
        ("", None),
    ):
        assert style_of_tags(tags) == style, tags


async def test_the_style_goes_with_each_song() -> None:
    brain = ScriptedBrain(styles=["sad"])
    dj = Dj(FakeRadio(), Songs(FakeYouTube()), sorter=Sorter(brain))
    luca = FakeLuca(dj)
    sent: list[MusicPlay] = []

    async def send(message: FromHelper) -> None:
        if isinstance(message, MusicPlay):
            sent.append(message)
        await luca.send(message)

    await dj.play("a", "artist", send, "rock")
    await until(lambda: len(dj._styles) == 2)
    assert brain.asked == ["1. Like it by Xi"]
    await dj.next(send)
    assert [m.track.style for m in sent] == ["rock", "sad"]


async def test_odd_styles_are_dropped() -> None:
    assert await Sorter(ScriptedBrain(styles=["polka", "pop"])).sort(["A", "B"]) == [None, "pop"]
    assert await Sorter(ScriptedBrain(styles=["pop"])).sort(["A", "B"]) == [None, None]
    assert await Sorter(ScriptedBrain(error=1)).sort(["A"]) == [None]
