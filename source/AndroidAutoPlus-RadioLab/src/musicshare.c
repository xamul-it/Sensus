/* musicshare.c - the phone's music for Radio Lab Music, a second app that the car has as its media source.
 *
 * Off unless settings.txt says music_share = 1. Radio Lab then gives the phone's music focus to the other app (it has
 * listened), copies the music bytes into a named memory it reads, and presses the buttons it sends back (play/pause,
 * next, previous) on the phone, as session_key does. The memory has a head of 6 words and a ring of bytes behind it:
 *
 *   word 0 magic "RLM1", 1 write (bytes, from Radio Lab), 2 read (bytes, from Radio Lab Music),
 *   3 client (tick count of the other app's last beat), 4 command (an Android key code), 5 serial (+1 per command)
 *
 * Both sides only count up; the ring is RING bytes, a power of two. Nothing here waits: a full ring drops the newest bytes. */
#include "unit.h"

#define SHARE_NAME L"RadioLabMusicShare"
#define MAGIC 0x524C4D31u                              /* "RLM1" */
#define HEAD 64                                        /* bytes before the ring */
#define RING (1u << 18)                                /* 256 kB: about 1.3 s of stereo 48 kHz 16-bit */
#define CLIENT_TIME 2000                               /* ms since its last beat: the other app is listening */

typedef struct { volatile u32 magic, write, read, client, command, serial; } share_head;

static HANDLE map;
static share_head *head;
static volatile unsigned char *ring;
static u32 last_serial;

int music_share_open(void)
{
  if (head) return 1;
  map = CreateFileMappingW(INVALID_HANDLE_VALUE, 0, PAGE_READWRITE, 0, HEAD + RING, SHARE_NAME);
  if (!map) { LOGE("[share] no memory for Radio Lab Music: error %u", GetLastError()); return 0; }
  unsigned char *view = MapViewOfFile(map, 0x0002 /* FILE_MAP_WRITE */, 0, 0, 0);
  if (!view) { LOGE("[share] Radio Lab Music's memory cannot be seen: error %u", GetLastError()); return 0; }
  head = (share_head *)view;
  ring = view + HEAD;
  if (head->magic != MAGIC) { memset(view, 0, HEAD); head->magic = MAGIC; }
  last_serial = head->serial;                          /* a command from before this start is not played */
  LOG("[share] memory for Radio Lab Music is open");
  return 1;
}

/* 1: the other app has beaten lately, so there is someone to give the music to */
int music_share_client(void)
{
  if (!head || !head->client) return 0;
  return GetTickCount() - head->client < CLIENT_TIME;
}

/* the music bytes, as they come from the phone: 16-bit stereo, little endian */
void music_share_data(const u8 *p, u32 n)
{
  if (!head || !g_set.music_share || !music_share_client()) return;
  u32 used = head->write - head->read, room = RING - used;
  if (n > room) { static int dropped; if (dropped++ < 5) LOGE("[share] %u bytes do not fit and are dropped", n - room); n = room; }
  u32 at = head->write & (RING - 1), first = RING - at;
  if (first > n) first = n;
  memcpy((void *)(ring + at), p, first);
  memcpy((void *)ring, p + first, n - first);
  head->write += n;
  static u32 total; static int said;
  total += n;
  if (!said) { said = 1; LOG("[share] the first music bytes go to Radio Lab Music: %u", n); }
  if (total / (1u << 22) != (total - n) / (1u << 22)) LOG("[share] %u MB of music given to Radio Lab Music", total >> 20);
}

/* the buttons that Radio Lab Music sends: one per serial, pressed on the phone once */
void music_share_poll(void)
{
  if (!head || !g_set.music_share) return;
  u32 serial = head->serial;
  if (serial == last_serial) return;
  last_serial = serial;
  int code = (int)head->command;
  LOG("[share] button %d from Radio Lab Music", code);
  if (code) session_key(code);
}
