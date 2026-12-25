"""Composio, which holds the sign-ins to Google and the weather. It speaks MCP over HTTP.

The key can do far more than read, so what may be called is written down here, and nowhere else.
"""

import asyncio
import json
import logging
import re
from typing import Any

import httpx

log = logging.getLogger("luca.apps")

URL = "https://connect.composio.dev/mcp"

# Reading only. Nothing here can send, change or delete.
ALLOWED = frozenset(
    {
        "GOOGLECALENDAR_EVENTS_LIST",
        "GMAIL_FETCH_EMAILS",
        "GOOGLE_HEALTH_DAILY_ROLL_UP_DATA_POINTS",
        "GOOGLE_HEALTH_LIST_DATA_POINTS",
        "OPENWEATHER_API_GET_CURRENT_WEATHER",
        "OPENWEATHER_API_GET5_DAY_FORECAST",
    }
)


_LEFT_OUT = re.compile(r"\s*(\.\.\.|…)\s*\d+ more items?\s*")


class AppFailed(Exception):
    pass


class Composio:
    def __init__(self, key: str, transport: httpx.AsyncBaseTransport | None = None) -> None:
        self._key = key
        self._transport = transport

    async def read(self, *calls: tuple[str, dict[str, Any]]) -> list[dict[str, Any] | None]:
        """The answers in the same order, None for one that failed. Raises AppFailed if all did."""
        for name, _ in calls:
            if name not in ALLOWED:
                raise AppFailed(f"{name} is not allowed")
        # One by one, because an answer over about 30 KB comes back shortened, and all count together.
        answers = await asyncio.gather(*(self._read(name, args) for name, args in calls))
        found = [a for a in answers if isinstance(a, dict)]
        if not found:
            raise AppFailed(str(answers[0]) if answers else "nothing asked")
        return [a if isinstance(a, dict) else None for a in answers]

    async def _read(self, name: str, args: dict[str, Any]) -> dict[str, Any] | str:
        """What it found, or what went wrong."""
        try:
            result = (await self._ask([{"tool_slug": name, "arguments": args}]))["data"]["results"][0]
            response = result["response"]
            data = response.get("data") or _whole(response.get("data_preview")) or {}
            if response.get("successful") and isinstance(data, dict):
                return data
            failed = "it failed"
        except AppFailed as e:
            failed = str(e)
        except (LookupError, TypeError, AttributeError):
            failed = "an odd answer"
        log.warning("an app did not answer tool=%s detail=%s", name, failed)
        return failed

    async def _ask(self, tools: list[dict[str, Any]]) -> Any:
        request = {
            "jsonrpc": "2.0",
            "id": 1,
            "method": "tools/call",
            "params": {
                "name": "COMPOSIO_MULTI_EXECUTE_TOOL",
                "arguments": {"tools": tools, "sync_response_to_workbench": False},
            },
        }
        headers = {"x-consumer-api-key": self._key, "accept": "application/json, text/event-stream"}
        try:
            async with httpx.AsyncClient(timeout=15, headers=headers, transport=self._transport) as web:
                reply = await web.post(URL, json=request)
                reply.raise_for_status()
            text = reply.text
            if "event-stream" in reply.headers.get("content-type", ""):
                text = [line[5:] for line in text.splitlines() if line.startswith("data:")][-1]
            return json.loads(json.loads(text)["result"]["content"][0]["text"])
        except httpx.HTTPStatusError as e:
            raise AppFailed(str(e.response.status_code)) from e
        except (httpx.HTTPError, ValueError, LookupError, TypeError) as e:
            raise AppFailed(type(e).__name__) from e


def _whole(preview: Any) -> Any:
    """A shortened answer without the notes, such as "...3 more items", that end its lists. If the
    list of what was asked for is one of them, it says so: "shortened" is true."""
    if not isinstance(preview, dict):
        return preview
    cut = any(isinstance(v, list) and any(map(_is_note, v)) for v in preview.values())
    return _without_notes(preview) | ({"shortened": True} if cut else {})


def _is_note(value: Any) -> bool:
    return isinstance(value, str) and _LEFT_OUT.fullmatch(value) is not None


def _without_notes(value: Any) -> Any:
    if isinstance(value, dict):
        return {k: _without_notes(v) for k, v in value.items()}
    return [_without_notes(v) for v in value if not _is_note(v)] if isinstance(value, list) else value
