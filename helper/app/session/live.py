"""The live model: what a conversation needs from it, and Google's version of that."""

from collections.abc import AsyncIterator, Callable
from contextlib import AbstractAsyncContextManager, asynccontextmanager
from dataclasses import dataclass
from typing import Any, Literal, Protocol

from google import genai
from google.genai import errors, types

from app.device.sound import UP_HZ
from app.settings import Settings


@dataclass(frozen=True)
class Speech:
    pcm: bytes  # 16-bit, 24 kHz


@dataclass(frozen=True)
class YouSaid:
    text: str


@dataclass(frozen=True)
class LucaSaid:
    text: str


@dataclass(frozen=True)
class Call:
    id: str
    name: str
    args: dict[str, Any]


@dataclass(frozen=True)
class CallsDropped:
    ids: list[str]


@dataclass(frozen=True)
class Interrupted:
    pass


@dataclass(frozen=True)
class SpeechDone:
    """All of this answer has been made, though perhaps not played yet."""


@dataclass(frozen=True)
class GoingAway:
    pass


LiveEvent = Speech | YouSaid | LucaSaid | Call | CallsDropped | Interrupted | SpeechDone | GoingAway


class LiveFailed(Exception):
    def __init__(self, code: Literal["limit_reached", "starting"], detail: str) -> None:
        super().__init__(detail)
        self.code = code


class Live(Protocol):
    async def hear(self, pcm: bytes) -> None: ...
    async def note(self, text: str) -> None:
        """Something from the helper itself, for Luca to speak about."""

    async def tell(self, text: str) -> None:
        """The same, but only to know: Luca says nothing."""

    async def answer(self, call: Call, result: dict[str, Any]) -> None: ...
    def events(self) -> AsyncIterator[LiveEvent]: ...


# A pause this long ends your turn. With Google's own choice, answers took about 0.3 s longer.
END_OF_SPEECH_MS = 500

# All of a chat is read again at each turn, and an exchange adds about 650 tokens. Google's free plan
# allows 65,000 a minute, which a long quick chat would pass. So once it has grown to the first of these,
# its oldest turns are dropped, down to the second. What Luca is told at the start is not counted (about
# 4,500) and always stays. Measured: a turn reads 10,000 at most, and mostly less.
CHAT_TOKENS_MOST = 5_000
CHAT_TOKENS_KEPT = 3_000

OpenLive = Callable[[str, str, list[dict[str, Any]]], AbstractAsyncContextManager[Live]]
"""Takes the model's name, the context and the tools."""


def google_live(settings: Settings, voice: Callable[[], str]) -> OpenLive:
    client = genai.Client(
        api_key=settings.google_api_key.get_secret_value(),
        http_options=types.HttpOptions(api_version="v1beta"),  # live conversations are not in v1
    )
    google_search = settings.web_search == "google"

    @asynccontextmanager
    async def open_live(model: str, context: str, tools: list[dict[str, Any]]) -> AsyncIterator[Live]:
        config = _config(context, tools, voice(), google_search)
        opening = client.aio.live.connect(model=model, config=config)
        try:
            session = await opening.__aenter__()
        except Exception as e:
            raise _failed(e) from e
        try:
            yield GoogleLive(session)
        finally:
            await opening.__aexit__(None, None, None)

    return open_live


def _config(
    context: str, tools: list[dict[str, Any]], voice: str, google_search: bool
) -> types.LiveConnectConfig:
    offered: list[Any] = [
        types.Tool(
            function_declarations=[
                types.FunctionDeclaration(**t, behavior=types.Behavior.BLOCKING) for t in tools
            ]
        )
    ]
    if google_search:
        offered.append(types.Tool(google_search=types.GoogleSearch()))
    return types.LiveConnectConfig(
        response_modalities=[types.Modality.AUDIO],
        system_instruction=context,
        tools=offered,
        speech_config=types.SpeechConfig(
            voice_config=types.VoiceConfig(prebuilt_voice_config=types.PrebuiltVoiceConfig(voice_name=voice))
        ),
        realtime_input_config=types.RealtimeInputConfig(
            automatic_activity_detection=types.AutomaticActivityDetection(
                silence_duration_ms=END_OF_SPEECH_MS
            )
        ),
        # With Google's own choice it said "setting your timer" one time in four, and set nothing.
        thinking_config=types.ThinkingConfig(thinking_level=types.ThinkingLevel.MINIMAL),
        context_window_compression=types.ContextWindowCompressionConfig(
            trigger_tokens=CHAT_TOKENS_MOST,
            sliding_window=types.SlidingWindow(target_tokens=CHAT_TOKENS_KEPT),
        ),
        input_audio_transcription=types.AudioTranscriptionConfig(),
        output_audio_transcription=types.AudioTranscriptionConfig(),
    )


class GoogleLive:
    def __init__(self, session: Any) -> None:
        self._session = session

    async def hear(self, pcm: bytes) -> None:
        await self._send(audio=types.Blob(data=pcm, mime_type=f"audio/pcm;rate={UP_HZ}"))

    async def note(self, text: str) -> None:
        await self._send(text=f"[helper] {text}")

    async def tell(self, text: str) -> None:
        turn = types.Content(role="user", parts=[types.Part(text=f"[helper] {text}")])
        try:
            await self._session.send_client_content(turns=turn, turn_complete=False)
        except Exception as e:
            raise _failed(e) from e

    async def _send(self, **what: Any) -> None:
        try:
            await self._session.send_realtime_input(**what)
        except Exception as e:
            raise _failed(e) from e

    async def answer(self, call: Call, result: dict[str, Any]) -> None:
        reply = types.FunctionResponse(id=call.id, name=call.name, response=result)
        try:
            await self._session.send_tool_response(function_responses=[reply])
        except Exception as e:
            raise _failed(e) from e

    async def events(self) -> AsyncIterator[LiveEvent]:
        try:
            while True:  # receive() stops after every turn
                async for message in self._session.receive():
                    for event in read(message):
                        yield event
        except (errors.APIError, OSError, ValueError) as e:
            raise _failed(e) from e


def read(message: types.LiveServerMessage) -> list[LiveEvent]:
    found: list[LiveEvent] = []
    if content := message.server_content:
        if content.input_transcription and content.input_transcription.text:
            found.append(YouSaid(content.input_transcription.text))
        if content.model_turn:
            for part in content.model_turn.parts or []:
                if part.inline_data and part.inline_data.data:
                    found.append(Speech(part.inline_data.data))
        if content.output_transcription and content.output_transcription.text:
            found.append(LucaSaid(content.output_transcription.text))
        if content.interrupted:
            found.append(Interrupted())
        if content.generation_complete or content.turn_complete:
            found.append(SpeechDone())
    if message.tool_call:
        found += [
            Call(c.id or "", c.name or "", c.args or {}) for c in message.tool_call.function_calls or []
        ]
    if message.tool_call_cancellation:
        found.append(CallsDropped(message.tool_call_cancellation.ids or []))
    if message.go_away:
        found.append(GoingAway())
    return found


def _failed(e: Exception) -> LiveFailed:
    if isinstance(e, LiveFailed):
        return e
    text = str(e)
    limit = getattr(e, "code", None) == 429 or "quota" in text.lower() or "RESOURCE_EXHAUSTED" in text
    return LiveFailed("limit_reached" if limit else "starting", f"{type(e).__name__}: {text[:300]}")
