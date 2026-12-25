"""What the helper keeps, in one SQLite file. For running on your own computer."""

import json
import sqlite3
from datetime import UTC, datetime
from pathlib import Path
from typing import Any

from app.store.base import KEEP_CHATS, KEEP_JOBS, Chat, this_month

TABLES = """
create table if not exists settings (
  key text primary key, value text not null, updated_at text not null default current_timestamp);
create table if not exists about_you (
  id integer primary key check (id = 1), text text not null,
  updated_at text not null default current_timestamp);
create table if not exists chats (
  id integer primary key autoincrement, created_at text not null default current_timestamp,
  started_at text not null, ended_at text not null, summary text not null, delete_after text not null);
create table if not exists jobs (id text primary key, body text not null, delete_after text not null);
create table if not exists tool_misses (
  id integer primary key, created_at text not null default current_timestamp, request text not null);
create table if not exists usage (
  month text not null, kind text not null, amount integer not null, primary key (month, kind));
"""


class SqliteStore:
    def __init__(self, file: Path | str) -> None:
        if isinstance(file, Path):
            file.parent.mkdir(parents=True, exist_ok=True)
        self._db = sqlite3.connect(file)
        self._db.execute("pragma secure_delete = on")  # what is forgotten is gone from the file too
        self._db.executescript(TABLES)

    async def healthy(self) -> bool:
        try:
            self._db.execute("select 1 from usage limit 1")
        except sqlite3.Error:
            return False
        return True

    async def close(self) -> None:
        self._db.close()

    async def add_miss(self, request: str) -> None:
        with self._db:
            self._db.execute("insert into tool_misses (request) values (?)", (request[:300],))

    async def misses(self) -> list[str]:
        return [r[0] for r in self._db.execute("select request from tool_misses order by id desc limit 100")]

    async def add_usage(self, kind: str, amount: int) -> None:
        with self._db:
            self._db.execute(
                "insert into usage values (?, ?, ?) "
                "on conflict (month, kind) do update set amount = amount + excluded.amount",
                (this_month(), kind, amount),
            )

    async def usage(self) -> dict[str, int]:
        return dict(
            self._db.execute("select kind, amount from usage where month = ?", (this_month(),)).fetchall()
        )

    async def about_you(self) -> str:
        row = self._db.execute("select text from about_you").fetchone()
        return str(row[0]) if row else ""

    async def set_about_you(self, text: str) -> None:
        with self._db:
            self._db.execute("insert or replace into about_you (id, text) values (1, ?)", (text,))

    async def add_chat(self, started: datetime, ended: datetime, summary: str) -> None:
        with self._db:
            self._db.execute(
                "insert into chats (started_at, ended_at, summary, delete_after) values (?, ?, ?, ?)",
                (_utc(started), _utc(ended), summary, _utc(ended + KEEP_CHATS)),
            )

    async def chats(self, most: int) -> list[Chat]:
        rows = self._db.execute(
            "select id, started_at, summary from chats where delete_after > ? order by id desc limit ?",
            (_utc(datetime.now(UTC)), most),
        )
        return [Chat(id, datetime.fromisoformat(started), summary) for id, started, summary in rows]

    async def forget_chat(self, id: int) -> bool:
        with self._db:
            return self._db.execute("delete from chats where id = ?", (id,)).rowcount > 0

    async def forget_everything(self) -> None:
        with self._db:
            for table in ("about_you", "chats", "jobs", "tool_misses"):
                self._db.execute(f"delete from {table}")

    async def clean_up(self) -> None:
        with self._db:
            for table in ("chats", "jobs"):
                self._db.execute(f"delete from {table} where delete_after <= ?", (_utc(datetime.now(UTC)),))

    async def keep_job(self, id: str, body: dict[str, Any]) -> None:
        with self._db:
            self._db.execute(
                "insert or replace into jobs values (?, ?, ?)",
                (id, json.dumps(body), _utc(datetime.now(UTC) + KEEP_JOBS)),
            )

    async def jobs(self) -> list[dict[str, Any]]:
        return [json.loads(row[0]) for row in self._db.execute("select body from jobs")]

    async def settings(self) -> dict[str, Any]:
        return {key: json.loads(value) for key, value in self._db.execute("select key, value from settings")}

    async def set_settings(self, changes: dict[str, Any]) -> None:
        with self._db:
            for key, value in changes.items():
                if value is None:
                    self._db.execute("delete from settings where key = ?", (key,))
                else:
                    self._db.execute(
                        "insert or replace into settings (key, value) values (?, ?)", (key, json.dumps(value))
                    )


def _utc(time: datetime) -> str:
    return time.astimezone(UTC).isoformat()
