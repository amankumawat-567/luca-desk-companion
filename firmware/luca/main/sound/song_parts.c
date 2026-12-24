#include "sound/song_parts.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

static const uint32_t RATES[] = {96000, 88200, 64000, 48000, 44100, 32000, 24000, 22050, 16000, 12000, 11025, 8000, 7350};

bool song_link(const char *link, char id[SONG_ID + 1], uint32_t *from_ms) {
  if (strncmp(link, "youtube:", 8)) return false;
  link += 8;
  for (int i = 0; i < SONG_ID; i++) {
    if (!isalnum((unsigned char)link[i]) && link[i] != '-' && link[i] != '_') return false;
    id[i] = link[i];
  }
  id[SONG_ID] = 0;
  link += SONG_ID;
  *from_ms = 0;
  if (!*link) return true;
  if (strncmp(link, "&at=", 4)) return false;
  *from_ms = strtoul(link + 4, NULL, 10) * 1000;
  return true;
}

// Copies the text after `key`, up to its closing quote, and undoes the escapes.
static bool text_after(const char *from, const char *to, const char *key, char *out, size_t size) {
  const char *p = strstr(from, key);
  if (!p || p >= to) return false;
  size_t n = 0;
  for (p += strlen(key); p < to && *p && *p != '"'; p++) {
    char c = *p;
    if (c == '\\') {
      c = *++p;
      if (c == 'u') {
        char hex[5] = {0};
        for (int i = 0; i < 4; i++) {
          if (!isxdigit((unsigned char)(hex[i] = p[1 + i]))) return false;
        }
        c = (char)strtoul(hex, NULL, 16);
        p += 4;
      }
    }
    if (n + 1 >= size || c < ' ') return false;
    out[n++] = c;
  }
  out[n] = 0;
  return n && p < to && *p == '"';
}

bool song_address(const char *answer, char *url, size_t url_size, uint32_t *bytes) {
  // About 48 kbps first: plenty for a small speaker.
  static const char *const KINDS[] = {"\"itag\":139,", "\"itag\":140,"};
  for (int k = 0; k < 2; k++) {
    const char *from = strstr(answer, KINDS[k]);
    if (!from) continue;
    const char *to = strstr(from + 8, "\"itag\":");
    if (!to) to = from + strlen(from);
    char size[12];
    if (!text_after(from, to, "\"url\":\"", url, url_size) || strncmp(url, "https://", 8)) continue;
    if (!text_after(from, to, "\"contentLength\":\"", size, sizeof(size))) continue;
    if ((*bytes = strtoul(size, NULL, 10))) return true;
  }
  return false;
}

static uint32_t u32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

// Steps into a descriptor: a tag, then its length in 1 to 4 bytes.
static const uint8_t *inside(const uint8_t *p, const uint8_t *end, uint8_t tag) {
  if (p >= end || *p++ != tag) return NULL;
  for (int i = 0; i < 4 && p < end; i++) {
    if (!(*p++ & 0x80)) return p;
  }
  return NULL;
}

bool song_sound(const uint8_t *moov, size_t n, song_sound_t *out) {
  const uint8_t *end = moov + n, *p = NULL;
  for (size_t i = 0; i + 8 < n && !p; i++) {
    if (!memcmp(moov + i, "esds", 4)) p = moov + i + 8;
  }
  if (!p || !(p = inside(p, end, 3)) || !(p = inside(p + 3, end, 4)) || !(p = inside(p + 13, end, 5)) || p + 2 > end) return false;
  const int type = p[0] >> 3;
  out->rate = (p[0] & 7) << 1 | p[1] >> 7;
  out->channels = p[1] >> 3 & 15;
  return (type == 2 || type == 5 || type == 29) && out->rate < sizeof(RATES) / sizeof(*RATES) && (out->channels == 1 || out->channels == 2);
}

bool song_seek(const uint8_t *b, size_t n, uint32_t ms, uint32_t *bytes, uint32_t *left_ms) {
  if (n < 24) return false;
  const uint32_t scale = u32(b + 8);
  const size_t at = b[0] ? 28 : 20;  // two times of 8 or 4 bytes
  if (!scale || n < at + 4) return false;
  const int count = b[at + 2] << 8 | b[at + 3];
  if (n < at + 4 + (size_t)count * 12) return false;
  *bytes = b[0] ? u32(b + 24) : u32(b + 16);
  *left_ms = ms;
  for (int i = 0; i < count; i++) {
    const uint8_t *e = b + at + 4 + i * 12;
    const uint32_t lasts = (uint32_t)((uint64_t)u32(e + 4) * 1000 / scale);
    if (*left_ms < lasts || i == count - 1) return true;
    *left_ms -= lasts;
    *bytes += u32(e) & 0x7FFFFFFF;
  }
  return false;
}

static bool frames_in(const uint8_t *b, size_t n, uint16_t *sizes, int room, int *count, uint32_t *usual) {
  size_t i = 0;
  while (i + 8 <= n) {
    const size_t size = u32(b + i);
    if (size < 8 || size > n - i) return false;
    const uint8_t *p = b + i + 8, *end = b + i + size;
    const uint32_t flags = size >= 12 ? u32(p) & 0xFFFFFF : 0;
    if (!memcmp(b + i + 4, "traf", 4)) {
      if (!frames_in(p, size - 8, sizes, room, count, usual)) return false;
    } else if (!memcmp(b + i + 4, "tfhd", 4)) {
      p += 8 + (flags & 1 ? 8 : 0) + (flags & 2 ? 4 : 0) + (flags & 8 ? 4 : 0);
      if (flags & 0x10) {
        if (p + 4 > end) return false;
        *usual = u32(p);
      }
    } else if (!memcmp(b + i + 4, "trun", 4)) {
      if (size < 16) return false;
      const uint32_t many = u32(p + 4);
      p += 8 + (flags & 1 ? 4 : 0) + (flags & 4 ? 4 : 0);
      const size_t each = 4 * (!!(flags & 0x100) + !!(flags & 0x200) + !!(flags & 0x400) + !!(flags & 0x800));
      if (many > (uint32_t)(room - *count) || p > end || many * each > (size_t)(end - p)) return false;
      for (uint32_t k = 0; k < many; k++, p += each) {
        const uint32_t s = flags & 0x200 ? u32(p + (flags & 0x100 ? 4 : 0)) : *usual;
        if (s > 0x1FFF - ADTS_HEAD) return false;  // more than its header can say
        sizes[(*count)++] = (uint16_t)s;
      }
    }
    i += size;
  }
  return true;
}

int song_frames(const uint8_t *moof, size_t n, uint16_t *sizes, int room) {
  int count = 0;
  uint32_t usual = 0;
  return frames_in(moof, n, sizes, room, &count, &usual) ? count : -1;
}

uint32_t song_frame_us(const song_sound_t *s) { return (uint32_t)(1024000000ull / RATES[s->rate]); }

void song_adts(const song_sound_t *s, size_t n, uint8_t head[ADTS_HEAD]) {
  const size_t all = n + ADTS_HEAD;
  head[0] = 0xFF;
  head[1] = 0xF1;
  head[2] = (uint8_t)(1 << 6 | s->rate << 2 | s->channels >> 2);
  head[3] = (uint8_t)((s->channels & 3) << 6 | all >> 11);
  head[4] = (uint8_t)(all >> 3);
  head[5] = (uint8_t)((all & 7) << 5 | 0x1F);
  head[6] = 0xFC;
}
