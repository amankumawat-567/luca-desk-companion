"""Is what you said a clear yes? Anything else counts as no."""

import unicodedata
from typing import Literal


def words(text: str) -> list[str]:
    """Lower-case words, without punctuation. Keeps the vowel signs of Hindi, which \\w would drop."""
    text = unicodedata.normalize("NFC", text).casefold()
    text = text.replace("'", "").replace("\N{RIGHT SINGLE QUOTATION MARK}", "")
    return "".join(c if unicodedata.category(c)[0] in "LMN" else " " for c in text).split()


_YES = """
yes, yep, yeah, yup, sure, ok, okay, absolutely, definitely, confirm, confirmed, go ahead, do it, send it,
please do, of course, sounds good, haan, haanji, han, ji, bilkul, theek hai, thik hai, kar do, kardo, bhej do,
हाँ, हां, हा, जी, बिल्कुल, ठीक है, कर दो, भेज दो
"""
_FILLER = "please luca hey um uh oh hmm thanks thank you प्लीज़ प्लीज लुका"
_NO = """
no nope nah not dont never stop cancel cancelled wait nahi nahin nai mat ruko
नहीं नही ना मत रुको रुकिए रद्द
"""

# Longest first, so "go ahead" does not leave an unknown "go".
YES = sorted((words(phrase) for phrase in _YES.split(",")), key=len, reverse=True)
FILLER = frozenset(words(_FILLER))
NO = frozenset(words(_NO))


def read_answer(text: str) -> Literal["yes", "no", "unclear", "nothing"]:
    left = words(text)
    if any(w in NO for w in left):
        return "no"
    said_yes = said_other = False
    while left:
        phrase = next((p for p in YES if left[: len(p)] == p), None)
        if phrase:
            said_yes = True
            left = left[len(phrase) :]
        else:
            said_other = said_other or left[0] not in FILLER
            left = left[1:]
    if said_other:
        return "unclear"
    return "yes" if said_yes else "nothing"
