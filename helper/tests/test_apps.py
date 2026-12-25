"""Calendar, email and health, without the network: what is asked for, and who gets to see what."""

import json
import re
from datetime import UTC, datetime, timedelta
from typing import Any

import httpx
import pytest

from app.apps.composio import ALLOWED, AppFailed, Composio
from app.apps.readers import app_tools
from app.apps.weather import weather_tool
from app.tools.base import RESULT_LIMIT, Risk, Tool, ToolFailed
from app.tools.catalogue import Catalogue
from app.tools.core import CORE
from tests.test_memory import ScriptedBrain

NOW = datetime(2026, 12, 25, 9, 30, tzinfo=UTC)


class Google:
    """Composio's address, with these answers behind it."""

    def __init__(self, *data: dict[str, Any] | None, sse: bool = False, status: int = 200) -> None:
        self.data, self.sse, self.status = data, sse, status
        self.asked: list[dict[str, Any]] = []

    def __call__(self, request: httpx.Request) -> httpx.Response:
        assert request.headers["x-consumer-api-key"] == "ck_test"
        [asked] = json.loads(request.content)["params"]["arguments"]["tools"]
        data = self.data[min(len(self.asked), len(self.data) - 1)]
        self.asked.append(asked)
        response = {
            "successful": data is not None,
            **(data if data and "data_preview" in data else {"data": data}),
        }
        inner = json.dumps({"successful": True, "data": {"results": [{"index": 0, "response": response}]}})
        text = json.dumps(
            {"jsonrpc": "2.0", "id": 1, "result": {"content": [{"type": "text", "text": inner}]}}
        )
        if self.sse:
            return httpx.Response(
                200, text=f"event: message\ndata: {text}\n\n", headers={"content-type": "text/event-stream"}
            )
        return httpx.Response(self.status, text=text)


def tool(name: str, google: Google, brain: ScriptedBrain) -> Tool[Any]:
    apps = Composio("ck_test", httpx.MockTransport(google))
    return next(t for t in app_tools(apps, brain, lambda: NOW) if t.name == name)


async def run(tool: Tool[Any], **args: Any) -> str:
    return await tool.run(tool.args.model_validate({"question": "What?", **args}), None)  # type: ignore[arg-type]


async def test_only_reading_is_possible() -> None:
    google = Google({})
    for name in ("GMAIL_SEND_EMAIL", "GOOGLECALENDAR_DELETE_EVENT", "COMPOSIO_REMOTE_BASH_TOOL"):
        with pytest.raises(AppFailed):
            await Composio("ck_test", httpx.MockTransport(google)).read((name, {}))
    assert not google.asked
    for name in ALLOWED:
        assert any(w in name for w in ("LIST", "FETCH", "ROLL_UP", "_GET")), name


@pytest.mark.parametrize("sse", [False, True])
async def test_the_next_meeting(sse: bool) -> None:
    events = [
        {
            "summary": "Standup",
            "start": {"dateTime": "2026-12-25T10:00:00+05:30"},
            "end": {"dateTime": "2026-12-25T10:15:00+05:30"},
            "attendees": [{"self": True, "responseStatus": "accepted"}, {"email": "p@x.com"}],
        },
        {
            "summary": "Said no to it",
            "start": {},
            "end": {},
            "attendees": [{"self": True, "responseStatus": "declined"}],
        },
        {"summary": "Off", "status": "cancelled"},
    ]
    google, brain = Google({"items": events}, sse=sse), ScriptedBrain(answer="Standup at ten.")
    assert await run(tool("calendar", google, brain), first_day="2026-12-25", days=2) == "Standup at ten."
    args = google.asked[0]["arguments"]
    assert args["timeMin"] == "2026-12-25T00:00:00+00:00"
    assert args["timeMax"] == "2026-12-27T00:00:00+00:00"
    assert "Standup" in brain.asked[0] and "09:30" in brain.asked[0]
    assert "Said no" not in brain.asked[0] and "Off" not in brain.asked[0]


async def test_emails_reach_only_the_second_brain_and_codes_nobody() -> None:
    mails: list[dict[str, Any]] = [
        {
            "sender": "Priya <p@x.com>",
            "subject": "Trip",
            "messageText": "<p>Flight 6E 2341, room 4312 &amp; more https://x.y/z</p>",
            "labelIds": ["UNREAD"],
        },
        {
            "messageId": "2",
            "sender": "Bank",
            "subject": "Your OTP",
            "messageText": "Use 482913 or 48 29 13 to sign in",
        },
    ]
    older = {"messageId": "3", "sender": "Shop", "subject": "Shipped", "preview": {"body": "On its way"}}
    # Long answers come shortened, under another name.
    google = Google(
        {"data_preview": {"messages": mails}}, {"messages": [{**mails[0], "messageText": ""}, older]}
    )
    brain = ScriptedBrain(answer="Priya wrote about the trip.")
    assert await run(tool("email", google, brain), search="is:unread") == "Priya wrote about the trip."
    assert google.asked[0]["arguments"]["query"] == "is:unread"
    seen = brain.asked[0]
    assert "Flight 6E 2341, room 4312 & more" in seen and "https" not in seen
    assert "On its way" in seen
    assert "482913" not in seen and "29 13" not in seen


async def test_answers_that_come_shortened() -> None:
    mail = {"messageId": "1", "sender": "Priya", "subject": "Trip", "labelIds": ["UNREAD", "...2 more items"]}
    cut = {"data_preview": {"messages": [mail, "...3 more items"]}}
    brain = ScriptedBrain(answer="Priya wrote.")
    assert await run(tool("email", Google(cut, cut), brain)) == "Priya wrote."
    assert "more items" not in brain.asked[0] and "There are more emails" in brain.asked[0]
    event = {"summary": "Standup", "start": {"dateTime": "2026-12-25T10:00:00+05:30"}}
    brain = ScriptedBrain(answer="Standup at ten.")
    google = Google({"data_preview": {"items": [event, "...9 more items"]}})
    assert await run(tool("calendar", google, brain)) == "Standup at ten."
    assert "There are more events" in brain.asked[0]


async def test_health_says_when_there_is_nothing_and_what_is_missing() -> None:
    brain = ScriptedBrain(answer="You slept seven hours.")
    empty: dict[str, Any] = {"items": []}
    assert "no data" in await run(tool("health", Google(*[empty] * 7), brain))
    assert not brain.asked
    steps = {"items": [{"count": 8000, "note": None}]}
    burned = {"items": [{"totalCalories": {"kcalSum": 1850}}]}
    google = Google(steps, None, empty, burned, empty, {"items": [{"minutes": 420}]}, empty)
    assert await run(tool("health", google, brain), days=1) == "You slept seven hours."
    assert google.asked[0]["arguments"]["range"] == {
        "start": {"date": {"year": 2026, "month": 12, "day": 25}},
        "end": {"date": {"year": 2026, "month": 12, "day": 26}},
    }
    assert "8000" in brain.asked[0] and "heart rate: could not be read" in brain.asked[0]
    assert re.search("calories burned in all.*1850", brain.asked[0])


async def test_what_luca_says_when_it_fails() -> None:
    with pytest.raises(ToolFailed, match="calendar is not answering"):
        await run(tool("calendar", Google({}, status=500), ScriptedBrain(answer="x")))
    with pytest.raises(ToolFailed, match="email is not answering"):
        await run(tool("email", Google(None), ScriptedBrain(answer="x")))
    with pytest.raises(ToolFailed, match="think it over"):
        await run(tool("calendar", Google({"items": []}), ScriptedBrain(error=1)))


def slot(at: datetime, temp: float, sky: str, rain: float) -> dict[str, Any]:
    return {"dt": int(at.timestamp()), "main": {"temp": temp}, "weather": [{"description": sky}], "pop": rain}


async def test_the_weather_in_the_towns_own_time() -> None:
    india = 19800
    now = {
        "name": "Pune",
        "timezone": india,
        "main": {"temp": 21.5, "feels_like": 21.4, "humidity": 40},
        "wind": {"speed": 2.5},
        "weather": [{"description": "clear sky"}],
        "sys": {"country": "IN", "sunset": int(datetime(2026, 12, 25, 12, 30, tzinfo=UTC).timestamp())},
    }
    ahead = {
        "city": {"timezone": india},
        "list": [
            slot(datetime(2026, 12, 25, 12, tzinfo=UTC), 24, "clear sky", 0),
            slot(datetime(2026, 12, 25, 18, tzinfo=UTC), 14.6, "clear sky", 0.1),
            slot(datetime(2026, 12, 25, 21, tzinfo=UTC), 12, "light rain", 0.65),  # already Saturday there
        ],
    }
    google = Google(now, ahead)
    weather = weather_tool(Composio("ck_test", httpx.MockTransport(google)))
    text = await weather.run(weather.args(place="Pune, Maharashtra, IN"), None)  # type: ignore[arg-type]
    assert "Now in Pune, IN: 22°C, feels like 21, clear sky, humidity 40%, wind 9 km/h, sunset 18:00." in text
    assert "Fri 17:30 24°C clear sky, rain 0%" in text
    assert "Friday 25 December: 15 to 24°C, clear sky, rain 10%." in text
    assert "Saturday 26 December: 12 to 12°C, light rain, rain 65%." in text
    assert all(a["arguments"] == {"q": "Pune,IN", "units": "metric"} for a in google.asked)


async def test_five_days_of_weather_fit() -> None:
    start = datetime(2026, 12, 25, 0, tzinfo=UTC)
    slots = [slot(start + timedelta(hours=3 * i), -10, "heavy intensity rain", 1) for i in range(42)]
    google = Google({"list": slots})  # and nothing useful about now
    weather = weather_tool(Composio("ck_test", httpx.MockTransport(google)))
    with pytest.raises(ToolFailed, match="web_search"):
        await weather.run(weather.args(place="Pune"), None)  # type: ignore[arg-type]
    google.data = (None, {"list": slots})
    google.asked.clear()
    text = await weather.run(weather.args(place="Pune"), None)  # type: ignore[arg-type]
    assert "Tuesday 29 December" in text and "Wednesday" not in text and len(text) < RESULT_LIMIT


async def test_no_weather_for_an_unknown_place() -> None:
    weather = weather_tool(Composio("ck_test", httpx.MockTransport(Google(None))))
    with pytest.raises(ToolFailed, match="Nowhere"):
        await weather.run(weather.args(place="Nowhere"), None)  # type: ignore[arg-type]


SENTENCES = [
    ("what's my next meeting", "calendar"),
    ("am I free on Saturday evening", "calendar"),
    ("do I have any appointments tomorrow", "calendar"),
    ("did Priya reply to my mail", "email"),
    ("any unread messages", "email"),
    ("find the invoice from the electricity company", "email"),
    ("how many steps did I walk today", "health"),
    ("how did I sleep last night", "health"),
    ("how many calories did I burn today", "health"),
    ("what was my heart rate", "health"),
    ("give me my morning brief", "job"),
    ("help me plan my day", "job"),
    ("research and compare three phones", "job"),
    ("wake me up at six", "alarm"),
    ("remind me in twenty minutes to stretch", "timer"),
    ("flip a coin", "roll"),
    ("make the screen a bit brighter", "settings"),
    ("put on some old Hindi songs", "music"),
    ("what's the weather in Pune", "weather"),
    ("who won the cricket match", "web_search"),
    ("time how long I hold my breath", "stopwatch"),
]


def every_tool() -> list[Tool[Any]]:
    from app.jobs.tool import job_tool
    from app.music.dj import Dj
    from app.music.radio import Radio
    from app.tools.core import music, tavily_search

    apps = app_tools(Composio("ck_test"), ScriptedBrain(), lambda: NOW)
    return [
        *CORE,
        music(Dj(Radio(), None)),
        tavily_search("k"),
        *apps,
        weather_tool(Composio("ck_test")),
        job_tool(None),  # type: ignore[arg-type]
    ]


def test_the_right_tool_is_among_the_best_three() -> None:
    catalogue = Catalogue(every_tool())
    missed = [
        (s, wanted, [t.name for t in catalogue.search(s)])
        for s, wanted in SENTENCES
        if wanted not in [t.name for t in catalogue.search(s)]
    ]
    assert len(missed) <= 2, missed
    assert catalogue.search("order a pizza") == []
    assert all(t.risk is Risk.READ for t in every_tool())
