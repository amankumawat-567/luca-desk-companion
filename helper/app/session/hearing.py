"""Is somebody speaking? Only by loudness: enough to time answers, and to not hang up mid-word."""

import array
import sys

from app.device.sound import UP_HZ

LOUD_AT_LEAST = 300.0
OVER_THE_ROOM = 3.0


class Hearing:
    def __init__(self) -> None:
        self._room = 100.0  # how loud it is when nobody speaks
        self.last_loud: float | None = None
        self.loud_s = 0.0  # in all, since somebody last set it back

    def hear(self, pcm: bytes, now: float) -> None:
        samples = array.array("h", pcm)
        if sys.byteorder == "big":
            samples.byteswap()
        if not samples:
            return
        level = (sum(s * s for s in samples) / len(samples)) ** 0.5
        if level > max(LOUD_AT_LEAST, OVER_THE_ROOM * self._room):
            self.last_loud = now
            self.loud_s += len(pcm) / 2 / UP_HZ
        # Settles to a quieter room quickly, and to a louder one slowly.
        self._room += (level - self._room) * (0.2 if level < self._room else 0.005)
