"""Starts the helper and routes requests. Run with: uv run python -m app.main"""

import asyncio
import contextlib
import logging
from collections.abc import AsyncIterator
from contextlib import asynccontextmanager
from datetime import datetime
from typing import Any

import uvicorn
from fastapi import FastAPI, Request, WebSocket, WebSocketDisconnect
from fastapi.responses import JSONResponse

from app.auth import SignIn
from app.device.link import LucaLink
from app.device.messages import PROTOCOL, BadMessage, Hello, Welcome, read_from_luca
from app.gate.gate import Gate
from app.session.conversation import Conversation, Limits
from app.session.live import OpenLive, google_live
from app.settings import Settings, load_settings
from app.store.sqlite import SqliteStore
from app.tools.base import Tool
from app.tools.core import CORE, PRETEND, tavily_search

log = logging.getLogger("luca")

HELLO_WITHIN_S = 5

NO_HELLO, BAD_TOKEN, REPLACED, TOO_OLD = 4001, 4003, 4008, 4010


def core_tools(settings: Settings) -> list[Tool[Any]]:
    tools = list(CORE)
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
) -> FastAPI:
    open_live = open_live or google_live(settings)
    tools = core_tools(settings) if tools is None else tools
    limits = limits or Limits()
    store = SqliteStore(settings.data_file)
    sign_in = SignIn()
    luca: LucaLink | None = None  # only one at a time

    @asynccontextmanager
    async def lifespan(_: FastAPI) -> AsyncIterator[None]:
        yield
        store.close()

    app = FastAPI(title="Luca's helper", lifespan=lifespan, docs_url=None, redoc_url=None, openapi_url=None)

    def new_conversation(id: str, link: LucaLink) -> Conversation:
        models = list(dict.fromkeys([settings.voice_model, settings.voice_model_backup]))
        declared = [t.declaration() for t in tools]
        return Conversation(id, link, Gate(tools, link), open_live, models, declared, limits)

    @app.get("/health")
    async def health() -> dict[str, bool]:
        return {"ok": True}

    @app.get("/health/db")
    async def health_db() -> JSONResponse:
        ok = await store.healthy()
        return JSONResponse({"ok": ok}, 200 if ok else 503)

    @app.get("/v1/status")
    async def status(request: Request) -> JSONResponse:
        address = request.client.host if request.client else ""
        if sign_in.locked_out(address):
            return _error(429, "slow_down", "Too many wrong tokens. Wait a minute.", True)
        if not sign_in.check(
            address, request.headers.get("authorization"), settings.owner_token.get_secret_value()
        ):
            return _error(401, "bad_token", "That token is not right.", False)
        return JSONResponse(
            {
                "online": luca is not None,
                "luca": luca.status() if luca else None,
                "usage": await store.usage(),
            }
        )

    @app.websocket("/v1/device")
    async def device(socket: WebSocket) -> None:
        nonlocal luca
        address = socket.client.host if socket.client else ""
        if sign_in.locked_out(address):
            await socket.send_denial_response(
                _error(429, "slow_down", "Too many wrong tokens. Wait a minute.", True)
            )
            return
        signed_in = sign_in.check(
            address, socket.headers.get("authorization"), settings.device_token.get_secret_value()
        )
        await socket.accept()
        if not signed_in:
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
        link = LucaLink(socket, hello.state, store, new_conversation)
        old, luca = luca, link
        if old:
            await old.close(REPLACED, "replaced by a newer connection")
        log.info("connected firmware=%s", hello.firmware)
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
    )


if __name__ == "__main__":
    main()
