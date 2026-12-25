"""Finds the tool for a wish, by its words. No model is asked, so it takes no time."""

import re
from collections import Counter
from math import log
from typing import Any

from pydantic import Field

from app.tools.base import Args, Around, Risk, Tool, ToolFailed

BEST = 3
_COMMON = frozenset(
    [
        "a",
        "an",
        "and",
        "any",
        "are",
        "at",
        "can",
        "could",
        "do",
        "does",
        "for",
        "from",
        "get",
        "give",
        "have",
        "how",
        "i",
        "in",
        "is",
        "it",
        "let",
        "luca",
        "make",
        "me",
        "my",
        "of",
        "on",
        "or",
        "order",
        "please",
        "put",
        "show",
        "some",
        "tell",
        "that",
        "the",
        "there",
        "this",
        "to",
        "up",
        "us",
        "want",
        "was",
        "what",
        "when",
        "where",
        "which",
        "who",
        "will",
        "with",
        "would",
        "you",
        "you're",
        "your",
        "did",
    ]
)


def words(text: str) -> list[str]:
    found = [w for w in re.findall(r"\w+", text.lower().replace("'s", "")) if w not in _COMMON]
    return [_stem(w) for w in found]


def _stem(word: str) -> str:
    for end in ("ings", "ing", "ies", "ed", "es", "s"):
        if word.endswith(end) and len(word) - len(end) >= 3:
            word = word[: -len(end)] + ("y" if end == "ies" else "")
            break
    return word.rstrip("e") if len(word) > 3 else word


class Catalogue:
    def __init__(self, tools: list[Tool[Any]]) -> None:
        self._tools = {t.name: t for t in tools if t.risk is not Risk.NEVER}
        self._weights = {t.name: _weigh(t) for t in self._tools.values()}
        self._in = Counter(word for weights in self._weights.values() for word in weights)

    def search(self, wish: str, most: int = BEST) -> list[Tool[Any]]:
        wanted = set(words(wish))
        scores: dict[str, float] = {}
        for name, weights in self._weights.items():
            # A word that many tools share says little.
            scores[name] = sum(
                weights[w] * log(1 + len(self._weights) / self._in[w]) for w in wanted if w in weights
            )
        best = sorted((n for n, s in scores.items() if s > 0), key=lambda n: -scores[n])
        return [self._tools[n] for n in best[:most]]


def _weigh(tool: Tool[Any]) -> dict[str, float]:
    found: dict[str, float] = {}
    inputs = " ".join(tool.args.model_fields).replace("_", " ")
    for text, weight in (
        (inputs, 0.5),
        (tool.description, 1.0),
        (" ".join(tool.phrases), 2.0),
        (tool.name.replace("_", " "), 3.0),
    ):
        for word in words(text):
            found[word] = max(weight, found.get(word, 0))
    return found


class FindArgs(Args):
    request: str = Field(max_length=300, description="What the user wants, in a few English words")


def find(tools: list[Tool[Any]]) -> Tool[FindArgs]:
    catalogue = Catalogue(tools)

    async def run(args: FindArgs, around: Around) -> str:
        found = catalogue.search(args.request)
        if not found:
            await around.misses.add_miss(args.request)
            raise ToolFailed("Luca cannot do that yet. Say so.")
        lines = [f"- {t.name}: {t.description}" for t in found]
        return (
            "These tools come closest. If one of them can do it, call that now. If none can, say that you "
            "can't do that yet. Don't call find again for this.\n" + "\n".join(lines)
        )

    return Tool(
        "find",
        "Looks for a way to do something when no other tool fits. Use it once, before saying you can't.",
        FindArgs,
        run,
        Risk.READ,
    )
