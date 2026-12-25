"""Sound frames on Luca's socket: four bytes of header, then 16-bit sound."""

import struct
from dataclasses import dataclass

FROM_MICROPHONE = 1
VOICE = 2
PLAIN = 0

UP_HZ = 16_000
DOWN_HZ = 24_000
DOWN_FRAME = DOWN_HZ * 2 * 40 // 1000  # 40 ms
MOST_BYTES = 8_000  # far more than 60 ms of either kind

_HEADER = struct.Struct("<BBH")


@dataclass(frozen=True)
class SoundFrame:
    kind: int
    turn: int
    pcm: bytes


def pack(kind: int, turn: int, pcm: bytes) -> bytes:
    return _HEADER.pack(kind, PLAIN, turn & 0xFFFF) + pcm


def unpack(data: bytes) -> SoundFrame | None:
    """None for anything that isn't plain sound of a sensible size."""
    if not _HEADER.size < len(data) <= MOST_BYTES or len(data) % 2:
        return None
    kind, coding, turn = _HEADER.unpack_from(data)
    if kind not in (FROM_MICROPHONE, VOICE) or coding != PLAIN:
        return None
    return SoundFrame(kind, turn, data[_HEADER.size :])


def seconds(pcm_bytes: int, hz: int) -> float:
    return pcm_bytes / (2 * hz)
