"""What only Luca's owner may see and change, over HTTP."""

from collections.abc import Callable
from typing import Annotated, Any

from fastapi import APIRouter, Depends, Query
from pydantic import BaseModel, Field, ValidationError

from app.choices import Choices
from app.memory.keep import MOST_WORDS
from app.memory.memory import Memory
from app.store.base import Store

MOST_CHATS = 100


class Refused(Exception):
    def __init__(self, status: int, code: str, message: str, retry: bool = False) -> None:
        super().__init__(message)
        self.status, self.code, self.message, self.retry = status, code, message, retry


class AboutYou(BaseModel):
    text: str = Field(max_length=8000)


class Owner:
    """The settings as they are now, and what follows from a change."""

    def __init__(self, first: Choices, store: Store, memory: Memory) -> None:
        self._first = first
        self._store = store
        self._memory = memory
        self.choices = first

    async def load(self) -> None:
        kept = await self._store.settings()
        known = {k: v for k, v in kept.items() if k in Choices.model_fields}
        try:
            self._use(self._first.changed(known))
        except ValidationError:  # written by some other version
            self._use(self._first)

    async def change(self, changes: dict[str, Any]) -> None:
        back = {k: getattr(self._first, k, None) for k, v in changes.items() if v is None}
        try:
            wanted = self.choices.changed(changes | back)
        except ValidationError as e:
            first = e.errors(include_input=False, include_url=False)[0]
            where = ".".join(map(str, first["loc"]))
            raise Refused(400, "bad_request", f"{where}: {first['msg']}") from e
        await self._store.set_settings(changes)
        self._use(wanted)

    def _use(self, choices: Choices) -> None:
        self.choices = choices
        self._memory.on = choices.memory


def routes(owner: Owner, memory: Memory, store: Store, signed_in: Callable[..., None]) -> APIRouter:
    api = APIRouter(prefix="/v1", dependencies=[Depends(signed_in)])

    @api.get("/settings")
    async def settings() -> dict[str, Any]:
        return owner.choices.model_dump()

    @api.patch("/settings")
    async def change(changes: dict[str, Any]) -> dict[str, Any]:
        await owner.change(changes)
        return owner.choices.model_dump()

    @api.get("/memory")
    async def remembered() -> dict[str, Any]:
        chats = await store.chats(MOST_CHATS)
        return {
            "about_you": await store.about_you(),
            "chats": [
                {"id": c.id, "started_at": c.started_at.isoformat(), "summary": c.summary} for c in chats
            ],
        }

    @api.put("/memory/about-you")
    async def about_you(new: AboutYou) -> dict[str, str]:
        if len(new.text.split()) > MOST_WORDS:
            raise Refused(400, "bad_request", f"The note can have {MOST_WORDS} words at most.")
        return {"text": await memory.set_about_you(new.text)}

    @api.delete("/memory")
    async def forget_everything(confirm: Annotated[str, Query()] = "") -> dict[str, bool]:
        if confirm != "yes":
            raise Refused(400, "bad_request", "This forgets everything. Add ?confirm=yes")
        await memory.forget_everything()
        return {"ok": True}

    @api.delete("/memory/chats/{chat_id}")
    async def forget_chat(chat_id: int) -> dict[str, bool]:
        if not await memory.forget_chat(chat_id):
            raise Refused(404, "not_found", "There is no such chat.")
        return {"ok": True}

    return api
