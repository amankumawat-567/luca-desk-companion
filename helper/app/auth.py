"""Signing in: one token for Luca, one for its owner."""

import hmac
import time
from collections import defaultdict, deque
from collections.abc import Callable

WRONG_ALLOWED = 5
WINDOW_S = 60.0


class SignIn:
    """Checks tokens. Five wrong ones in a minute from one address lock it out for a minute."""

    def __init__(self, clock: Callable[[], float] = time.monotonic) -> None:
        self._clock = clock
        self._wrong: defaultdict[str, deque[float]] = defaultdict(deque)

    def locked_out(self, address: str) -> bool:
        wrong = self._wrong.get(address)
        if wrong is None:
            return False
        while wrong and self._clock() - wrong[0] >= WINDOW_S:
            wrong.popleft()
        if not wrong:
            del self._wrong[address]
        return len(wrong) >= WRONG_ALLOWED

    def check(self, address: str, header: str | None, token: str) -> bool:
        scheme, _, given = (header or "").partition(" ")
        if scheme.lower() == "bearer" and hmac.compare_digest(given.strip().encode(), token.encode()):
            return True
        self._wrong[address].append(self._clock())
        return False
