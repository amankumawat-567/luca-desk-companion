"""What must never be kept, whatever a model suggests: passwords, numbers of cards and papers, health.

It would rather drop too much. Whole sentences go, so nothing is left half said.
"""

import re

MOST_WORDS = 500

_SECRET = r"""
pass\s?words? passcodes? passphrases? pins? pin\s?codes? pin\s?numbers? otps? cvv cvc
api\s?keys? secret\s?keys? tokens? recovery\s?codes? security\s?codes? verification\s?codes?
credit\s?cards? debit\s?cards? card\s?numbers? account\s?numbers? iban ifsc upi
aadhaa?r pan\s?cards? passport\s?numbers? social\s?security ssn
पासवर्ड पिन ओटीपी आधार कार्ड\s?नंबर
"""
_HEALTH = r"""
health healthy ill illness(?:es)? sick sickness diseases? disorders? diagnos\w+ symptoms? medical medicines?
medications? medicated prescri\w+ tablets? pills? doses? dosage doctors? hospital\w* clinics? therap\w+
surger\w+ surgical injur\w+ allerg\w+ asthma\w* diabet\w+ insulin cancer\w* tumou?rs? epilep\w+ migraines?
headaches? fever\w* infection\w* infected covid hiv aids blood\s?pressure cholesterol thyroid
depress\w+ anxiety bipolar adhd autis\w+ ocd ptsd panic\s?attacks? suicid\w+ self[\s-]?harm addict\w+
pregnan\w+ miscarriages? periods? menstru\w+ fertility disab\w+ wheelchair pain vaccin\w+
bimar\w* beemar\w* bimari dawai\w* dawa dard bukhar aspatal
बीमार\w* बीमारी दवा दवाई दवाइयाँ दर्द बुखार डॉक्टर अस्पताल मधुमेह शुगर कैंसर गर्भवती
"""


def _any_of(phrases: str) -> str:
    return "|".join(phrases.split())


# \b goes wrong after the vowel signs of Hindi, so: not next to another letter or sign.
_NEVER = re.compile(rf"(?<![\wऀ-ॿ])(?:{_any_of(_SECRET)}|{_any_of(_HEALTH)})(?![\wऀ-ॿ])", re.IGNORECASE)
_LONG_NUMBER = re.compile(r"\d(?:[\s().-]?\d){7,}")  # cards, phones, accounts. A date has too few digits...
_DATE = re.compile(r"\b(?:\d{4}-\d\d-\d\d|\d\d?[-/.]\d\d?[-/.]\d{4})\b")  # ...almost
_CODE = re.compile(r"\b(?=\w*\d)(?=\w*[A-Za-z])\w{10,}\b")
_SENTENCE = re.compile(r"(?<=[.!?।])\s+")


def must_not_keep(text: str) -> bool:
    text = _DATE.sub(" ", text)
    return bool(_NEVER.search(text) or _LONG_NUMBER.search(text) or _CODE.search(text))


def safe(text: str, most_words: int = MOST_WORDS) -> str:
    """The sentences that may be kept, one line each as they came, and no more than this many words."""
    lines: list[str] = []
    left = most_words
    for line in text.splitlines():
        kept: list[str] = []
        for sentence in _SENTENCE.split(" ".join(line.split())):
            count = len(sentence.split())
            if count and count <= left and not must_not_keep(sentence):
                kept.append(sentence)
                left -= count
        if kept:
            lines.append(" ".join(kept))
    return "\n".join(lines)
