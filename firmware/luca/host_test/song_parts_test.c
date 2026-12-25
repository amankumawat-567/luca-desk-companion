#include <assert.h>
#include <string.h>
#include "sound/song_parts.h"

static uint8_t b[600];
static size_t n;
static void u8(int v) { b[n++] = (uint8_t)v; }
static void u32(uint32_t v) { u8(v >> 24), u8(v >> 16), u8(v >> 8), u8(v); }
static void name(const char *s) { memcpy(b + n, s, 4), n += 4; }

static void links(void) {
  char id[SONG_ID + 1];
  uint32_t ms;
  assert(song_link("youtube:cI6ROc4YvZ4", id, &ms) && !strcmp(id, "cI6ROc4YvZ4") && ms == 0);
  assert(song_link("youtube:a-_ROc4YvZ4&at=30", id, &ms) && ms == 30000);
  assert(!song_link("youtube:short", id, &ms));
  assert(!song_link("youtube:cI6ROc4YvZ4\"},", id, &ms));
  assert(!song_link("https://x.example/a", id, &ms));
}

static void addresses(void) {
  char url[60];
  uint32_t bytes;
  assert(song_address("{\"itag\":140,\"url\":\"https://b/\",\"contentLength\":\"9\"},{\"itag\":139,\"url\":\"https://a/?x=1\\u0026y=2\",\"contentLength\":\"1292944\"}", url, sizeof(url), &bytes));
  assert(!strcmp(url, "https://a/?x=1&y=2") && bytes == 1292944);
  // One without an address of its own must not take the next one's.
  assert(song_address("{\"itag\":139,\"x\":\"\"},{\"itag\":140,\"url\":\"https://b/\",\"contentLength\":\"9\"}", url, sizeof(url), &bytes) && bytes == 9);
  assert(!song_address("{\"playabilityStatus\":{\"status\":\"LOGIN_REQUIRED\"}}", url, sizeof(url), &bytes));
  assert(!song_address("{\"itag\":139,\"url\":\"http://a/\",\"contentLength\":\"9\"}", url, sizeof(url), &bytes));
  assert(!song_address("{\"itag\":139,\"url\":\"https://much/too/long/for/the/room/that/there/is/for/it/here/\",\"contentLength\":\"9\"}", url, sizeof(url), &bytes));
  assert(!song_address("{\"itag\":139,\"url\":\"https://cut", url, sizeof(url), &bytes));
}

static void sounds(void) {
  n = 0;
  u32(99), name("esds"), u32(0);
  u8(3), u8(0x80), u8(25), u8(0), u8(1), u8(0);
  u8(4), u8(17), u8(0x40), u8(0x15);
  for (int i = 0; i < 11; i++) u8(0);
  u8(5), u8(2), u8(0x13), u8(0x90);  // plain AAC, 22050 Hz, stereo
  song_sound_t s;
  assert(song_sound(b, n, &s) && s.rate == 7 && s.channels == 2 && song_frame_us(&s) == 46439);
  assert(!song_sound(b, n - 1, &s));
  uint8_t head[ADTS_HEAD];
  song_adts(&(song_sound_t){7, 2}, 300, head);
  assert(head[0] == 0xFF && head[1] == 0xF1 && ((head[3] & 3) << 11 | head[4] << 3 | head[5] >> 5) == 307);
  assert((head[2] >> 2 & 15) == 7 && ((head[2] & 1) << 2 | head[3] >> 6) == 2);
}

static void seeks(void) {
  n = 0;
  u32(0), u32(1), u32(1000), u32(0), u32(0), u32(3);  // version, id, scale, start, offset, how many
  for (int i = 1; i <= 3; i++) u32(i * 100), u32(10000), u32(0);
  uint32_t bytes, left;
  assert(song_seek(b, n, 0, &bytes, &left) && bytes == 0 && left == 0);
  assert(song_seek(b, n, 12500, &bytes, &left) && bytes == 100 && left == 2500);
  assert(song_seek(b, n, 29999, &bytes, &left) && bytes == 300 && left == 9999);
  assert(song_seek(b, n, 90000, &bytes, &left) && bytes == 300);  // past the end: the last part
  assert(!song_seek(b, n - 1, 0, &bytes, &left));
}

static void frames(void) {
  n = 0;
  u32(16), name("mfhd"), u32(0), u32(1);
  u32(8 + 20 + 28), name("traf");
  u32(20), name("tfhd"), u32(0x020010), u32(1), u32(77);
  u32(28), name("trun"), u32(0x000201), u32(2), u32(500), u32(300), u32(400);
  uint16_t sizes[4];
  assert(song_frames(b, n, sizes, 4) == 2 && sizes[0] == 300 && sizes[1] == 400);
  assert(song_frames(b, n, sizes, 1) == -1);
  // Every way of cutting or spoiling it: an answer or none, but nothing past the end.
  for (size_t cut = 0; cut < n; cut++) song_frames(b, cut, sizes, 4);
  for (size_t i = 0; i < n; i++) {
    const uint8_t was = b[i];
    for (int v = 0; v < 256; v++) b[i] = (uint8_t)v, song_frames(b, n, sizes, 4);
    b[i] = was;
  }
}

int main(void) {
  links();
  addresses();
  sounds();
  seeks();
  frames();
  return 0;
}
