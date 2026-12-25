"""The same tests for both places the helper can keep things. tests/postgres.sh starts the real Postgres."""

import os
from collections.abc import AsyncIterator
from datetime import UTC, datetime, timedelta

import httpx
import pytest

from app.store.base import Store, StoreFailed
from app.store.sqlite import SqliteStore
from app.store.supabase import SupabaseStore

SUPABASE = os.environ.get("TEST_SUPABASE")
NOW = datetime.now(UTC).replace(microsecond=0)


@pytest.fixture(params=["sqlite", "supabase"])
async def store(request: pytest.FixtureRequest) -> AsyncIterator[Store]:
    if request.param == "sqlite":
        found: Store = SqliteStore(":memory:")
    elif SUPABASE and SUPABASE.startswith("http://127.0.0.1"):  # never one with real memories in it
        async with httpx.AsyncClient(base_url=SUPABASE) as web:
            for table, key in (("settings", "key"), ("usage", "month")):
                (await web.delete(f"/{table}", params={key: "neq.x"})).raise_for_status()
        found = SupabaseStore(SUPABASE, "not-a-key")
        await found.forget_everything()
    else:
        pytest.skip("needs tests/postgres.sh")
    yield found
    await found.close()


async def test_counting(store: Store) -> None:
    assert await store.healthy()
    assert await store.usage() == {}
    for amount in (3, 4_000_000_000):
        await store.add_usage("voice_bytes", amount)
    await store.add_usage("sessions", 1)
    assert await store.usage() == {"voice_bytes": 4_000_000_003, "sessions": 1}
    await store.add_miss("order a pizza")
    await store.add_miss("पानी मँगाओ")
    assert await store.misses() == ["पानी मँगाओ", "order a pizza"]


async def test_the_note(store: Store) -> None:
    assert await store.about_you() == ""
    await store.set_about_you("Likes tea.\nSister: Priya, 'the best'; & more")
    await store.set_about_you("Likes coffee.\nSister: Priya, 'the best'; & more")
    assert await store.about_you() == "Likes coffee.\nSister: Priya, 'the best'; & more"


async def test_chats(store: Store) -> None:
    for days, summary in ((31, "too old"), (2, "about tea"), (1, "about trains")):
        start = NOW - timedelta(days=days)
        await store.add_chat(start, start, summary)
    latest, before = await store.chats(10)
    assert (latest.summary, before.summary) == ("about trains", "about tea")
    assert latest.started_at == NOW - timedelta(days=1)
    assert [c.summary for c in await store.chats(1)] == ["about trains"]
    await store.clean_up()
    assert await store.forget_chat(before.id)
    assert not await store.forget_chat(before.id)
    assert [c.summary for c in await store.chats(10)] == ["about trains"]


async def test_forgetting_everything(store: Store) -> None:
    await store.set_about_you("Likes tea.")
    await store.add_chat(NOW, NOW, "about tea")
    await store.add_miss("order tea")
    await store.set_settings({"voice": "Puck"})
    await store.forget_everything()
    assert (await store.about_you(), await store.chats(10), await store.misses()) == ("", [], [])
    assert await store.settings() == {"voice": "Puck"}  # not a memory of you


async def test_settings(store: Store) -> None:
    await store.set_settings({"voice": "Puck", "memory": False})
    await store.set_settings({"voice": "Kore"})
    assert await store.settings() == {"voice": "Kore", "memory": False}
    await store.set_settings({"voice": None})
    assert await store.settings() == {"memory": False}


@pytest.mark.skipif(not SUPABASE, reason="needs tests/postgres.sh")
async def test_nobody_else_gets_in() -> None:
    """The rights that supabase.sql leaves to Supabase's public roles: none."""
    import asyncio

    sql = (
        "select count(*) from information_schema.role_table_grants "
        "where table_schema = 'public' and grantee in ('anon', 'authenticated', 'PUBLIC');"
        "select count(*) from pg_proc p join pg_namespace n on n.oid = p.pronamespace, "
        "unnest(array['anon', 'authenticated']) r where n.nspname = 'public' "
        "and has_function_privilege(r, p.oid, 'execute');"
        "select count(*) from pg_class c join pg_namespace n on n.oid = c.relnamespace "
        "where n.nspname = 'public' and relkind = 'r' and not relrowsecurity;"
    )
    ask = ["docker", "exec", "luca-test-db", "psql", "-U", "postgres", "-tAc", sql]
    done = await asyncio.create_subprocess_exec(*ask, stdout=asyncio.subprocess.PIPE)
    out, _ = await done.communicate()
    assert out.split() == [b"0", b"0", b"0"]


async def test_a_store_that_is_away() -> None:
    store = SupabaseStore("http://127.0.0.1:9", "not-a-key")
    assert not await store.healthy()
    await store.add_usage("sessions", 1)  # only a warning
    await store.add_miss("a pizza")
    with pytest.raises(StoreFailed):
        await store.about_you()
    await store.close()


async def test_jobs(store: Store) -> None:
    await store.keep_job("a", {"id": "a", "status": "running", "name": "मेरा दिन"})
    await store.keep_job("a", {"id": "a", "status": "done", "steps": [{"id": 1}]})
    await store.clean_up()
    assert await store.jobs() == [{"id": "a", "status": "done", "steps": [{"id": 1}]}]
    await store.forget_everything()
    assert await store.jobs() == []
