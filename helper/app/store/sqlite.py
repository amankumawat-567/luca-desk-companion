"""What the helper keeps, in one SQLite file. For running on your own computer."""

import sqlite3
from datetime import UTC, datetime
from pathlib import Path

TABLES = """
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
        self._db.executescript(TABLES)

    async def healthy(self) -> bool:
        try:
            self._db.execute("select 1 from usage limit 1")
        except sqlite3.Error:
            return False
        return True

    async def add_miss(self, request: str) -> None:
        with self._db:
            self._db.execute("insert into tool_misses (request) values (?)", (request[:300],))

    async def misses(self) -> list[str]:
        return [
            row[0] for row in self._db.execute("select request from tool_misses order by id desc limit 100")
        ]

    async def add_usage(self, kind: str, amount: int) -> None:
        with self._db:
            self._db.execute(
                "insert into usage values (?, ?, ?) "
                "on conflict (month, kind) do update set amount = amount + excluded.amount",
                (_month(), kind, amount),
            )

    async def usage(self) -> dict[str, int]:
        return dict(
            self._db.execute("select kind, amount from usage where month = ?", (_month(),)).fetchall()
        )

    def close(self) -> None:
        self._db.close()


def _month() -> str:
    return datetime.now(UTC).strftime("%Y-%m")
