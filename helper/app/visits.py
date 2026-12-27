"""Who opens /health, and how often: the only way to tell that the monitor keeping Render awake still runs."""

import time
from collections import deque
from collections.abc import Callable
from statistics import median
from typing import Any

MOST_VISITORS = 8  # anyone may open /health, so what is kept has a limit
LAST = 12  # an hour, at one every 5 minutes


class Visits:
    def __init__(self, clock: Callable[[], float] = time.monotonic) -> None:
        self._clock = clock
        self._began = clock()
        self._seen: dict[str, deque[float]] = {}

    def note(self, who: str | None) -> None:
        """Render looks in every few seconds too, which does not keep it awake: hence the names."""
        name = (who or "unknown")[:60]
        times = self._seen.pop(name, None) or deque(maxlen=LAST)
        if len(self._seen) >= MOST_VISITORS:
            del self._seen[next(iter(self._seen))]  # the one not seen for longest
        times.append(self._clock())
        self._seen[name] = times

    def status(self) -> dict[str, Any]:
        now = self._clock()
        visitors = {}
        for name, times in self._seen.items():
            gaps = [b - a for a, b in zip(times, list(times)[1:], strict=False)]
            visitors[name] = {
                "last_s_ago": round(now - times[-1]),
                "every_s": round(median(gaps)) if gaps else None,
                "longest_gap_s": round(max(gaps)) if gaps else None,
            }
        return {"up_s": round(now - self._began), "health_visits": visitors}
