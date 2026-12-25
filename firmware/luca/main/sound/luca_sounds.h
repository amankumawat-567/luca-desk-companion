// Luca sound set. Each sound is a list of notes, played back to back.
// Voice per sample: (sin(p) + 0.22*sin(2p) + 0.08*sin(3p)) / 1.2
// Envelope: 4 ms fade in and out, times (1 - k)^1.4, k = 0..1 through the note.
// from_hz == 0 is a rest. Wobble: f *= 1 + wob_depth * sin(2*pi*wob_hz*t).
#pragma once

typedef struct {
  float from_hz, to_hz;
  int ms, gap_ms;
  float level;  // 0..1, before the volume setting
  float wob_hz, wob_depth;
} luca_note_t;

typedef struct {
  const luca_note_t *notes;
  int count;
} luca_sound_t;

#define LUCA_SOUND(a) {(a), (int)(sizeof(a) / sizeof((a)[0]))}

static const luca_note_t NOTES_PAT_A[] = {
    {880.0f, 1320.0f, 70, 18, 0.7f, 0.0f, 0.0f},
    {1175.0f, 1760.0f, 95, 0, 0.8f, 0.0f, 0.0f},
};
static const luca_note_t NOTES_PAT_B[] = {
    {1047.0f, 1568.0f, 75, 16, 0.7f, 0.0f, 0.0f},
    {1568.0f, 1319.0f, 80, 0, 0.75f, 0.0f, 0.0f},
};
static const luca_note_t NOTES_PAT_C[] = {
    {784.0f, 1175.0f, 55, 12, 0.6f, 0.0f, 0.0f},
    {1047.0f, 1568.0f, 55, 12, 0.7f, 0.0f, 0.0f},
    {1319.0f, 1760.0f, 95, 0, 0.8f, 0.0f, 0.0f},
};
static const luca_note_t NOTES_WAKE[] = {
    {330.0f, 523.0f, 280, 50, 0.6f, 0.0f, 0.0f},
    {784.0f, 1175.0f, 95, 0, 0.7f, 0.0f, 0.0f},
};
static const luca_note_t NOTES_COMFORT[] = {
    {523.0f, 523.0f, 110, 20, 0.6f, 0.0f, 0.0f},
    {659.0f, 659.0f, 110, 20, 0.65f, 0.0f, 0.0f},
    {784.0f, 880.0f, 200, 0, 0.7f, 0.0f, 0.0f},
};
static const luca_note_t NOTES_DIZZY[] = {
    {1047.0f, 392.0f, 800, 0, 0.75f, 9.0f, 0.12f},
};
static const luca_note_t NOTES_TAP[] = {
    {1319.0f, 1175.0f, 30, 0, 0.45f, 0.0f, 0.0f},
};
static const luca_note_t NOTES_FOCUS_START[] = {
    {784.0f, 784.0f, 90, 30, 0.6f, 0.0f, 0.0f},
    {1047.0f, 1047.0f, 220, 0, 0.7f, 0.0f, 0.0f},
};
static const luca_note_t NOTES_PAUSE[] = {
    {1047.0f, 784.0f, 120, 0, 0.55f, 0.0f, 0.0f},
};
static const luca_note_t NOTES_RESUME[] = {
    {784.0f, 1047.0f, 120, 0, 0.55f, 0.0f, 0.0f},
};
static const luca_note_t NOTES_CHIME[] = {
    {1047.0f, 1047.0f, 160, 40, 0.4f, 0.0f, 0.0f},
    {1319.0f, 1319.0f, 160, 40, 0.4f, 0.0f, 0.0f},
    {1568.0f, 1568.0f, 420, 0, 0.45f, 0.0f, 0.0f},
};
static const luca_note_t NOTES_NO_WIFI[] = {
    {330.0f, 220.0f, 360, 0, 0.6f, 0.0f, 0.0f},
};
static const luca_note_t NOTES_TIME_IS_UP[] = {
    {0.0f, 0.0f, 100, 0, 0.0f, 0.0f, 0.0f},
    {1047.0f, 1047.0f, 95, 20, 0.7f, 0.0f, 0.0f},
    {1319.0f, 1319.0f, 95, 20, 0.75f, 0.0f, 0.0f},
    {1568.0f, 1568.0f, 230, 80, 0.8f, 0.0f, 0.0f},
    {1319.0f, 1319.0f, 95, 20, 0.7f, 0.0f, 0.0f},
    {1568.0f, 1568.0f, 95, 20, 0.75f, 0.0f, 0.0f},
    {2093.0f, 2093.0f, 300, 530, 0.8f, 0.0f, 0.0f},
};
static const luca_note_t NOTES_BREAK_OVER[] = {
    {0.0f, 0.0f, 100, 0, 0.0f, 0.0f, 0.0f},
    {784.0f, 784.0f, 80, 20, 0.7f, 0.0f, 0.0f},
    {1047.0f, 1047.0f, 80, 20, 0.7f, 0.0f, 0.0f},
    {1319.0f, 1319.0f, 80, 20, 0.75f, 0.0f, 0.0f},
    {1568.0f, 1568.0f, 280, 1020, 0.8f, 0.0f, 0.0f},
};
static const luca_note_t NOTES_DICE[] = {
    {1700.0f, 900.0f, 14, 40, 0.6f, 0.0f, 0.0f},
    {1500.0f, 800.0f, 14, 48, 0.6f, 0.0f, 0.0f},
    {1750.0f, 900.0f, 14, 56, 0.6f, 0.0f, 0.0f},
    {1450.0f, 800.0f, 14, 68, 0.6f, 0.0f, 0.0f},
    {1650.0f, 900.0f, 14, 85, 0.55f, 0.0f, 0.0f},
    {1500.0f, 800.0f, 14, 110, 0.55f, 0.0f, 0.0f},
    {1600.0f, 900.0f, 14, 145, 0.5f, 0.0f, 0.0f},
    {523.0f, 392.0f, 70, 30, 0.8f, 0.0f, 0.0f},
    {1047.0f, 1047.0f, 160, 0, 0.65f, 0.0f, 0.0f},
};
// Two gentle calls, then a breath: exactly ALARM_CYCLE_MS.
#define ALARM_CYCLE_MS 2400
static const luca_note_t NOTES_ALARM[] = {
    {784.0f, 784.0f, 150, 30, 0.8f, 0.0f, 0.0f},
    {1047.0f, 1047.0f, 150, 30, 0.85f, 0.0f, 0.0f},
    {1319.0f, 1319.0f, 150, 30, 0.9f, 0.0f, 0.0f},
    {1568.0f, 1568.0f, 260, 200, 0.95f, 0.0f, 0.0f},
    {1319.0f, 1319.0f, 150, 30, 0.9f, 0.0f, 0.0f},
    {1568.0f, 1568.0f, 150, 30, 0.95f, 0.0f, 0.0f},
    {2093.0f, 2093.0f, 340, 700, 0.95f, 0.0f, 0.0f},
};

static const luca_sound_t SND_PAT_A = LUCA_SOUND(NOTES_PAT_A);
static const luca_sound_t SND_PAT_B = LUCA_SOUND(NOTES_PAT_B);
static const luca_sound_t SND_PAT_C = LUCA_SOUND(NOTES_PAT_C);
static const luca_sound_t SND_WAKE = LUCA_SOUND(NOTES_WAKE);
static const luca_sound_t SND_COMFORT = LUCA_SOUND(NOTES_COMFORT);
static const luca_sound_t SND_DIZZY = LUCA_SOUND(NOTES_DIZZY);
static const luca_sound_t SND_TAP = LUCA_SOUND(NOTES_TAP);
static const luca_sound_t SND_FOCUS_START = LUCA_SOUND(NOTES_FOCUS_START);
static const luca_sound_t SND_PAUSE = LUCA_SOUND(NOTES_PAUSE);
static const luca_sound_t SND_RESUME = LUCA_SOUND(NOTES_RESUME);
static const luca_sound_t SND_CHIME = LUCA_SOUND(NOTES_CHIME);
static const luca_sound_t SND_NO_WIFI = LUCA_SOUND(NOTES_NO_WIFI);
static const luca_sound_t SND_TIME_IS_UP = LUCA_SOUND(NOTES_TIME_IS_UP);
static const luca_sound_t SND_BREAK_OVER = LUCA_SOUND(NOTES_BREAK_OVER);
static const luca_sound_t SND_DICE = LUCA_SOUND(NOTES_DICE);
static const luca_sound_t SND_ALARM = LUCA_SOUND(NOTES_ALARM);
