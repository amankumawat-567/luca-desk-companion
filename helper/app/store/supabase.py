"""What the helper keeps, in Supabase, over its web API. The tables are in supabase.sql."""

import logging
from datetime import UTC, datetime
from typing import Any

import httpx

from app.store.base import KEEP_CHATS, KEEP_JOBS, Chat, StoreFailed, this_month

log = logging.getLogger("luca.store")

UPSERT = {"Prefer": "resolution=merge-duplicates,return=minimal"}


class SupabaseStore:
    def __init__(self, url: str, key: str) -> None:
        self._web = httpx.AsyncClient(base_url=url, headers={"apikey": key}, timeout=5)

    async def _ask(self, method: str, path: str, **more: Any) -> Any:
        try:
            reply = await self._web.request(method, path, **more)
        except httpx.HTTPError as e:
            raise StoreFailed(type(e).__name__) from e
        if reply.is_error:
            # Only its code: the rest may repeat what was being saved.
            try:
                code = str(reply.json().get("code", ""))[:20]
            except (ValueError, AttributeError):
                code = ""
            raise StoreFailed(f"{reply.status_code} {code}".strip())
        return reply.json() if reply.content else None

    async def healthy(self) -> bool:
        try:
            await self._ask("GET", "/usage", params={"select": "month", "limit": 1})
        except StoreFailed as e:
            log.warning("not healthy: %s", e)
            return False
        return True

    async def close(self) -> None:
        await self._web.aclose()

    async def add_miss(self, request: str) -> None:
        try:
            await self._ask("POST", "/tool_misses", json={"request": request[:300]})
        except StoreFailed as e:
            log.warning("a miss was not kept: %s", e)

    async def misses(self) -> list[str]:
        rows = await self._ask(
            "GET", "/tool_misses", params={"select": "request", "order": "id.desc", "limit": 100}
        )
        return [row["request"] for row in rows]

    async def add_usage(self, kind: str, amount: int) -> None:
        what = {"in_month": this_month(), "in_kind": kind, "in_amount": amount}
        try:
            await self._ask("POST", "/rpc/add_usage", json=what)
        except StoreFailed as e:
            log.warning("use was not counted: %s", e)

    async def usage(self) -> dict[str, int]:
        rows = await self._ask(
            "GET", "/usage", params={"select": "kind,amount", "month": f"eq.{this_month()}"}
        )
        return {row["kind"]: row["amount"] for row in rows}

    async def about_you(self) -> str:
        rows = await self._ask("GET", "/about_you", params={"select": "text"})
        return str(rows[0]["text"]) if rows else ""

    async def set_about_you(self, text: str) -> None:
        await self._ask(
            "POST", "/about_you", json={"id": 1, "text": text, "updated_at": _now()}, headers=UPSERT
        )

    async def add_chat(self, started: datetime, ended: datetime, summary: str) -> None:
        row = {
            "started_at": started.astimezone(UTC).isoformat(),
            "ended_at": ended.astimezone(UTC).isoformat(),
            "summary": summary,
            "delete_after": (ended + KEEP_CHATS).astimezone(UTC).isoformat(),
        }
        await self._ask("POST", "/chats", json=row)

    async def chats(self, most: int) -> list[Chat]:
        rows = await self._ask(
            "GET",
            "/chats",
            params={
                "select": "id,started_at,summary",
                "delete_after": f"gt.{_now()}",
                "order": "id.desc",
                "limit": most,
            },
        )
        return [Chat(r["id"], datetime.fromisoformat(r["started_at"]), r["summary"]) for r in rows]

    async def forget_chat(self, id: int) -> bool:
        gone = await self._ask(
            "DELETE",
            "/chats",
            params={"id": f"eq.{id}", "select": "id"},
            headers={"Prefer": "return=representation"},
        )
        return bool(gone)

    async def forget_everything(self) -> None:
        await self._ask("POST", "/rpc/forget_everything", json={})

    async def clean_up(self) -> None:
        for table in ("/chats", "/jobs"):
            await self._ask("DELETE", table, params={"delete_after": f"lte.{_now()}"})

    async def keep_job(self, id: str, body: dict[str, Any]) -> None:
        row = {"id": id, "body": body, "delete_after": (datetime.now(UTC) + KEEP_JOBS).isoformat()}
        await self._ask("POST", "/jobs", json=row, headers=UPSERT)

    async def jobs(self) -> list[dict[str, Any]]:
        return [row["body"] for row in await self._ask("GET", "/jobs", params={"select": "body"})]

    async def settings(self) -> dict[str, Any]:
        rows = await self._ask("GET", "/settings", params={"select": "key,value"})
        return {row["key"]: row["value"] for row in rows}

    async def set_settings(self, changes: dict[str, Any]) -> None:
        keep = [
            {"key": key, "value": value, "updated_at": _now()}
            for key, value in changes.items()
            if value is not None
        ]
        if keep:
            await self._ask("POST", "/settings", json=keep, headers=UPSERT)
        for key in (key for key, value in changes.items() if value is None):
            await self._ask("DELETE", "/settings", params={"key": f"eq.{key}"})


def _now() -> str:
    return datetime.now(UTC).isoformat()
