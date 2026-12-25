"""The model that works in the background, at Groq. It sees text only, and answers in JSON."""

import json
import logging
from collections.abc import Callable
from typing import Any, Protocol

import httpx

log = logging.getLogger("luca.brain")

URL = "https://api.groq.com/openai/v1/chat/completions"


class BrainFailed(Exception):
    pass


class Brain(Protocol):
    async def ask(self, instructions: str, text: str) -> dict[str, Any]: ...


class SecondBrain:
    def __init__(
        self, key: str, models: Callable[[], list[str]], transport: httpx.AsyncBaseTransport | None = None
    ) -> None:
        self._key = key
        self._models = models  # asked each time, because its owner may change them
        self._transport = transport

    async def ask(self, instructions: str, text: str) -> dict[str, Any]:
        failed = "no model"
        async with httpx.AsyncClient(
            timeout=20, headers={"Authorization": f"Bearer {self._key}"}, transport=self._transport
        ) as web:
            for model in self._models():
                try:
                    reply = await web.post(
                        URL,
                        json={
                            "model": model,
                            "messages": [
                                {"role": "system", "content": instructions},
                                {"role": "user", "content": text},
                            ],
                            "response_format": {"type": "json_object"},
                            "temperature": 0.2,
                            "max_completion_tokens": 4000,
                        },
                    )
                    reply.raise_for_status()
                    found = json.loads(reply.json()["choices"][0]["message"]["content"])
                    if isinstance(found, dict):
                        return found
                    failed = "not an object"
                except httpx.HTTPStatusError as e:
                    failed = str(e.response.status_code)
                except (httpx.HTTPError, ValueError, LookupError, TypeError) as e:
                    failed = type(e).__name__
                log.warning("no answer from model=%s detail=%s", model, failed)
        raise BrainFailed(failed)
