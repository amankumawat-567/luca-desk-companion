// Luca — reading what YouTube answers: where a song is, and what its file (an
// MP4 cut into pieces of about 10s) holds. No network here, so it is tested on
// a computer.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SONG_ID 11       // letters in a song's name at YouTube
#define ADTS_HEAD 7

// "youtube:cI6ROc4YvZ4", or with "&at=30" behind it for 30s into it.
bool song_link(const char *link, char id[SONG_ID + 1], uint32_t *from_ms);

// The sound's address and size, from the answer about a song. False if there is none.
bool song_address(const char *answer, char *url, size_t url_size, uint32_t *bytes);

typedef struct {
  uint8_t rate;      // its number in the AAC standard
  uint8_t channels;
} song_sound_t;

bool song_sound(const uint8_t *moov, size_t n, song_sound_t *out);

// Where `ms` is: so many bytes after the index, and then so many ms further.
bool song_seek(const uint8_t *sidx, size_t n, uint32_t ms, uint32_t *bytes, uint32_t *left_ms);

// The sizes of the frames that follow a "moof" box; -1 if it makes no sense.
int song_frames(const uint8_t *moof, size_t n, uint16_t *sizes, int room);

uint32_t song_frame_us(const song_sound_t *s);  // how long one lasts
void song_adts(const song_sound_t *s, size_t n, uint8_t head[ADTS_HEAD]);  // goes before a frame of n bytes
