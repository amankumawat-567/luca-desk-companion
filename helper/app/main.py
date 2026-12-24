"""Starts the helper and routes requests. Run with: uv run python -m app.main"""

import asyncio
import contextlib
import logging
import os
from collections.abc import AsyncIterator, Coroutine
from contextlib import asynccontextmanager
from datetime import datetime
from typing import Any, Literal

import uvicorn
from fastapi import Depends, FastAPI, Query, Request, Response, WebSocket, WebSocketDisconnect
from fastapi.exceptions import RequestValidationError
from fastapi.responses import JSONResponse, StreamingResponse
from pydantic import BaseModel, Field

from app.auth import SignIn
from app.choices import Choices
from app.device.link import LucaLink
from app.device.messages import PROTOCOL, BadMessage, Hello, MusicControl, MusicEvent, Welcome, read_from_luca
from app.gate.gate import Gate
from app.memory.memory import Brain, Memory
from app.music.dj import Dj, Kind, MusicFailed
from app.music.radio import Radio
from app.music.songs import Songs, installed
from app.owner import Owner, Refused, routes
from app.second_brain import SecondBrain
from app.session.conversation import Conversation, Limits
from app.session.live import OpenLive, google_live
from app.settings import Settings, load_settings
from app.store.base import Store, StoreFailed
from app.store.sqlite import SqliteStore
from app.store.supabase import SupabaseStore
from app.tools.base import Tool
from app.tools.core import CORE, PRETEND, forget_everything, music, tavily_search

log = logging.getLogger("luca")

HELLO_WITHIN_S = 5
FINISH_WITHIN_S = 8  # when stopping: for a chat that is still being summed up
DAY_S = 24 * 60 * 60

NO_HELLO, BAD_TOKEN, REPLACED, TOO_OLD = 4001, 4003, 4008, 4010


def open_store(settings: Settings) -> Store:
    if settings.supabase_url and settings.supabase_secret_key:
        url = settings.supabase_url.rstrip("/") + "/rest/v1"
        return SupabaseStore(url, settings.supabase_secret_key.get_secret_value())
    return SqliteStore(settings.data_file)


class PlayThis(BaseModel):
    query: str = Field(min_length=1, max_length=100)
    kind: Kind = "song"


def core_tools(settings: Settings, memory: Memory, dj: Dj) -> list[Tool[Any]]:
    tools = [*CORE, music(dj), forget_everything(memory)]
    if settings.web_search == "tavily" and settings.tavily_api_key:
        tools.append(tavily_search(settings.tavily_api_key.get_secret_value()))
    if settings.pretend_tools:
        tools += PRETEND
    return tools


def create_app(
    settings: Settings,
    open_live: OpenLive | None = None,
    tools: list[Tool[Any]] | None = None,
    limits: Limits | None = None,
    hello_within: float = HELLO_WITHIN_S,
    brain: Brain | None = None,
    radio: Radio | None = None,
    songs: Any = None,
) -> FastAPI:
    store = open_store(settings)
    if brain is None and settings.groq_api_key:
        brain = SecondBrain(
            settings.groq_api_key.get_secret_value(),
            lambda: list(dict.fromkeys([owner.choices.job_model, owner.choices.job_model_backup])),
        )
    memory = Memory(store, brain)
    owner = Owner(Choices.at_first(settings), store, memory)
    song_service = songs or installed()
    all_songs = Songs(store, settings.device_token.get_secret_value(), song_service) if song_service else None
    dj = Dj(radio or Radio(), all_songs)
    open_live = open_live or google_live(settings, lambda: owner.choices.voice)
    tools = core_tools(settings, memory, dj) if tools is None else tools
    limits = limits or Limits()
    sign_in = SignIn()
    luca: LucaLink | None = None  # only one at a time
    loaded = False
    working: set[asyncio.Task[None]] = set()

    def meanwhile(work: Coroutine[Any, Any, None]) -> None:
        """Luca doesn't wait for it."""
        task = asyncio.create_task(work)
        working.add(task)
        task.add_done_callback(working.discard)

    async def load() -> None:
        """What was kept. Tried again whenever Luca connects, should the store not answer now."""
        nonlocal loaded
        try:
            await owner.load()
            await memory.load()
            loaded = True
        except StoreFailed as e:
            log.warning("going on without what was kept: %s", e)

    async def every_day() -> None:
        while True:  # this also keeps a free database awake
            with contextlib.suppress(StoreFailed):
                await store.clean_up()
            await asyncio.sleep(DAY_S)

    @asynccontextmanager
    async def lifespan(_: FastAPI) -> AsyncIterator[None]:
        await load()
        daily = asyncio.create_task(every_day())
        yield
        daily.cancel()
        if working:
            await asyncio.wait(working, timeout=FINISH_WITHIN_S)
        await store.close()

    app = FastAPI(title="Luca's helper", lifespan=lifespan, docs_url=None, redoc_url=None, openapi_url=None)

    def new_conversation(id: str, link: LucaLink) -> Conversation:
        models = list(dict.fromkeys([owner.choices.voice_model, owner.choices.voice_model_backup]))
        declared = [t.declaration() for t in tools]
        return Conversation(id, link, Gate(tools, link), open_live, models, declared, limits, memory.known())

    async def after(chat: Conversation) -> None:
        await store.add_usage("sessions", 1)
        await store.add_usage("voice_bytes", chat.bytes_sent)
        now = datetime.now().astimezone()
        await memory.learn(chat.you_said, chat.began, now, chat.luca_time(), chat.known.age)

    def ended(chat: Conversation) -> None:
        meanwhile(after(chat))

    def signed_in(request: Request) -> None:
        address = request.client.host if request.client else ""
        match sign_in.look(
            address, request.headers.get("authorization"), settings.owner_token.get_secret_value()
        ):
            case "slow_down":
                raise Refused(429, "slow_down", "Too many wrong tokens. Wait a minute.", True)
            case "wrong":
                raise Refused(401, "bad_token", "That token is not right.")

    @app.exception_handler(Refused)
    async def refused(_: Request, e: Refused) -> JSONResponse:
        return _error(e.status, e.code, e.message, e.retry)

    @app.exception_handler(StoreFailed)
    async def store_failed(_: Request, e: StoreFailed) -> JSONResponse:
        log.warning("the store failed: %s", e)
        return _error(503, "starting", "My memory is not answering. Try again in a minute.", True)

    @app.exception_handler(RequestValidationError)
    async def odd(_: Request, e: RequestValidationError) -> JSONResponse:
        first = e.errors()[0]
        return _error(400, "bad_request", f"{'.'.join(map(str, first['loc'][1:]))}: {first['msg']}", False)

    @app.get("/health")
    async def health() -> dict[str, bool]:
        return {"ok": True}

    @app.get("/health/db")
    async def health_db() -> JSONResponse:
        ok = await store.healthy()
        return JSONResponse({"ok": ok}, 200 if ok else 503)

    @app.get("/v1/status", dependencies=[Depends(signed_in)])
    async def status() -> dict[str, Any]:
        return {
            "online": luca is not None,
            "luca": luca.status() if luca else None,
            "usage": await store.usage(),
            "songs": (all_songs.problem or "ok") if all_songs else "not installed",
        }

    app.include_router(routes(owner, memory, store, signed_in))

    @app.post("/v1/music/player/play", dependencies=[Depends(signed_in)])
    async def play(what: PlayThis) -> dict[str, str]:
        if luca is None:
            raise Refused(409, "luca_offline", "Luca is not connected.", True)
        try:
            return {"title": await dj.play(what.query, what.kind, luca.send)}
        except MusicFailed as e:
            raise Refused(502, "music_failed", str(e), True) from e

    @app.post("/v1/music/player/{action}", dependencies=[Depends(signed_in)])
    async def player(action: Literal["pause", "resume", "stop", "next"]) -> dict[str, bool]:
        if luca is None:
            raise Refused(409, "luca_offline", "Luca is not connected.", True)
        if action == "next":
            try:
                await dj.next(luca.send)
            except MusicFailed as e:
                raise Refused(502, "music_failed", str(e), True) from e
        else:
            await luca.send(MusicControl(action=action))
        return {"ok": True}

    @app.get("/v1/music/stream/{id}.aac")
    async def stream(id: str, expires: int, sig: str, at: float = Query(0, ge=0, le=7200)) -> Response:
        if all_songs is None or not all_songs.signed(id, expires, sig):
            raise Refused(403, "bad_link", "That link is not right, or too old.")
        return StreamingResponse(all_songs.stream(id, at), media_type="audio/aac")

    @app.websocket("/v1/device")
    async def device(socket: WebSocket) -> None:
        nonlocal luca
        address = socket.client.host if socket.client else ""
        answer = sign_in.look(
            address, socket.headers.get("authorization"), settings.device_token.get_secret_value()
        )
        if answer == "slow_down":
            await socket.send_denial_response(
                _error(429, "slow_down", "Too many wrong tokens. Wait a minute.", True)
            )
            return
        await socket.accept()
        if answer == "wrong":
            log.warning("wrong device token")
            await socket.close(BAD_TOKEN, "bad token")
            return
        hello = await _hello(socket, hello_within)
        if hello is None:
            with contextlib.suppress(RuntimeError, WebSocketDisconnect):
                await socket.close(NO_HELLO, "no hello")
            return
        if hello.protocol < PROTOCOL:
            await socket.close(TOO_OLD, "protocol too old")
            return
        link = LucaLink(socket, hello.state, store, new_conversation, ended)

        async def on_music(event: MusicEvent) -> None:
            meanwhile(dj.heard(event, link.send))  # it may take a while, and Luca has more to say

        secure = socket.url.scheme == "wss" or socket.headers.get("x-forwarded-proto") == "https"
        dj.base = f"{'https' if secure else 'http'}://{socket.headers.get('host', '')}"
        link.on_music = on_music
        old, luca = luca, link
        if old:
            await old.close(REPLACED, "replaced by a newer connection")
        log.info("connected firmware=%s", hello.firmware)
        if not loaded:
            meanwhile(load())
        try:
            await link.send(Welcome(time=datetime.now().astimezone()))
            await link.serve()
        finally:
            if luca is link:
                luca = None
            log.info("disconnected")

    return app


async def _hello(socket: WebSocket, within: float) -> Hello | None:
    try:
        async with asyncio.timeout(within):
            message = read_from_luca(await socket.receive_text())
    except (TimeoutError, BadMessage, KeyError, WebSocketDisconnect):
        return None
    return message if isinstance(message, Hello) else None


def _error(status: int, code: str, message: str, retry: bool) -> JSONResponse:
    return JSONResponse({"error": {"code": code, "message": message, "retry": retry}}, status)


def main() -> None:
    logging.basicConfig(level=logging.INFO, format="%(asctime)s %(levelname)s %(name)s %(message)s")
    logging.getLogger("httpx").setLevel(logging.WARNING)
    settings = load_settings()
    app = create_app(settings)
    uvicorn.run(
        app,
        host=settings.host,
        port=settings.port,
        ws_ping_interval=25,
        ws_ping_timeout=25,
        log_level="warning",
        # Render stands in between, and says who is really calling.
        forwarded_allow_ips="*" if "RENDER" in os.environ else None,
        timeout_graceful_shutdown=FINISH_WITHIN_S,
    )


if __name__ == "__main__":
    main()
