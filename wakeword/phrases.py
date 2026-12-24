"""What Luca should wake to, and what it shouldn't."""

# The voices read punctuation as rhythm, so these come out differently.
NAME = ["hey luca", "hey luca.", "hey luca!", "hey, luca.", "hey luca?", "hey, luca!"]

# Close to the name, or to half of it. "Hey Lucas" is left out on purpose: it
# starts with the whole name, so Luca has already reacted by the "s".
NEAR = [
    "lucas", "lucky", "look at that", "look at", "hey lucky", "hey luke", "hey look", "hey look at this", "hey lola",
    "hey luna", "hey laura", "hey leo", "hey you", "hey google", "hey siri", "hey jarvis", "hey there", "hey lisa",
    "hey lucy", "hey lego", "hey locker", "hey bazooka", "hey yoga", "they look at", "play lucas", "a lucky", "luke",
    "he looked", "they looked for", "hey do you", "hey let me", "hey could you", "hello lucas", "a new car", "loop",
    "say a lot", "hey rebecca", "hey monica", "pay luke a", "the lunar", "lukewarm", "luggage", "hey luggage",
    "way look a", "day look up", "okay look", "okay luke", "okay lucas", "hey", "a look around", "halleluja",
]

# Whole sentences, used only to evaluate.
SENTENCES = [
    "Look at the lucky number on the table.", "Lucas is happy to go now.", "Hey, look at this.", "Hey Luke, are you there?",
    "They looked for the car all day.", "Could you play a lucky song?", "Hey Google, set a timer.", "Hey, let us go home.",
    "I think Lucas has the book.", "He is lucky to have a day off.", "Okay, look, I will call you later.",
    "The luggage is on the way.", "Hey Lucy, dinner is ready.", "We looked at a new car today.", "Hello there, how are you?",
]
