/* SPDX-License-Identifier: MIT
 * Radio Lab Music: plays the phone's music, which Radio Lab (another app, its own program) passes on through a named memory,
 * and sends the play/pause, next and previous buttons back to it. The memory's layout is written here from its description,
 * not copied from Radio Lab's code.
 *
 * The audio is asked for only once Radio Lab has opened the memory: no car sound is taken without music to play.
 * On the car's sound: it is asked for as music (entertainment) each second, and given back when there is nothing to play.
 * Nothing here runs as a service: the app lives while the car has it on screen.
 */
#include "tile.h"
#include "log.h"

#define SHARE_NAME L"RadioLabMusicShare"
#define FILE_MAP_WRITE_ 0x0002
#define MAGIC 0x524C4D31u                              /* "RLM1" */
#define HEAD 64                                        /* bytes before the ring */
#define RING (1u << 18)                                /* bytes; a power of two */
#define CHUNK 4096                                     /* bytes per buffer: 1024 stereo frames, about 21 ms at 48 kHz */
#define BUFFERS 4
#define WHDR_DONE 0x1
#define MEDIA_TYPE_MUSIC 4                             /* the wave device the car gives for music */
#define IDLE_GIVE_BACK 3000                            /* ms without music: the car's sound is given back */

typedef struct { volatile unsigned int magic, write, read, client, command, serial; } share_head;
typedef struct { WORD tag, channels; DWORD rate, bytes_per_second; WORD block, bits, extra; } wave_format;
typedef struct wave_header { char *data; DWORD length, recorded, user, flags, loops; struct wave_header *next; DWORD reserved; } wave_header;

/* state: the thread sets it, on_beat shows it */
enum { WAITING_FOR_RADIO_LAB, PLAYING, NO_OUTPUT };
static volatile int state = WAITING_FOR_RADIO_LAB, shown_state = -1;

static HANDLE map;
static share_head *head;
static volatile unsigned char *ring;
static int beats;

/* the memory is opened, never created: Radio Lab creates it. The two calls are looked up at run time, as the kit asks. */
typedef HANDLE (*open_map_fn)(DWORD, int, const wchar_t *);
typedef void *(*view_fn)(HANDLE, DWORD, DWORD, DWORD, DWORD);
static open_map_fn open_map;
static view_fn map_view;

static void try_open(void)
{
  static int looked;                                 /* the names are looked up once: a unit that lacks them says so once */
  if (head) return;
  if (!looked) {
    looked = 1;
    HANDLE core = LoadLibraryW(L"coredll.dll");
    open_map = core ? (open_map_fn)GetProcAddressW(core, L"OpenFileMappingW") : 0;
    map_view = core ? (view_fn)GetProcAddressW(core, L"MapViewOfFile") : 0;
    if (!open_map || !map_view) { ihu_log(L"[music] the memory calls are not there: no music"); open_map = 0; }
  }
  if (!open_map || !map_view) return;
  map = open_map(FILE_MAP_WRITE_, 0, SHARE_NAME);
  if (!map) return;
  unsigned char *view = map_view(map, FILE_MAP_WRITE_, 0, 0, 0);
  if (!view) return;
  share_head *h = (share_head *)view;
  if (h->magic != MAGIC) return;                     /* not made by Radio Lab yet */
  ring = view + HEAD;
  head = h;
  ihu_log(L"[music] Radio Lab's memory is open");
}

/* ---- the car's audio: the functions are looked up at run time, as the kit asks for names the unit has ---- */
typedef int (*ask_fn)(void *);
typedef int (*stopped_fn)(void *);
typedef void *(*instance_fn)(void);
typedef int (*device_fn)(void *, int, DWORD *);
typedef int (*open_fn)(HANDLE *, UINT, const wave_format *, DWORD, DWORD, DWORD);
typedef int (*call_fn)(HANDLE, wave_header *, UINT);
typedef int (*plain_fn)(HANDLE);

static struct { ask_fn ask; stopped_fn stopped; instance_fn resources, media; device_fn device; open_fn wave_open; call_fn prepare, unprepare, write; plain_fn reset, close; void *res, *med; } car;

static int load_car(void)
{
  if (car.ask) return 1;
  HANDLE qt = LoadLibraryW(L"QtVictoriaIF.dll"), core = LoadLibraryW(L"coredll.dll");
  if (!qt || !core) return 0;
  car.resources = (instance_fn)GetProcAddressW(qt, L"?GetInstance@QVICIFResourceStat@@SAPAV1@XZ");
  car.media = (instance_fn)GetProcAddressW(qt, L"?GetInstance@QVICIFMedia@@SAPAV1@XZ");
  car.ask = (ask_fn)GetProcAddressW(qt, L"?RequestAudioOutputEntertainment@QVICIFResourceStat@@QBA_NXZ");
  car.stopped = (stopped_fn)GetProcAddressW(qt, L"?ReportStoppedOutEntertainment@QVICIFResourceStat@@QBA_NXZ");
  car.device = (device_fn)GetProcAddressW(qt, L"?GetWaveDeviceId@QVICIFMedia@@QBA_NW4QVICIF_SOUND_WAVE_DEVICE_TYPE@1@PAK@Z");
  car.wave_open = (open_fn)GetProcAddressW(core, L"waveOutOpen");
  car.prepare = (call_fn)GetProcAddressW(core, L"waveOutPrepareHeader");
  car.unprepare = (call_fn)GetProcAddressW(core, L"waveOutUnprepareHeader");
  car.write = (call_fn)GetProcAddressW(core, L"waveOutWrite");
  car.reset = (plain_fn)GetProcAddressW(core, L"waveOutReset");
  car.close = (plain_fn)GetProcAddressW(core, L"waveOutClose");
  if (!car.resources || !car.media || !car.ask || !car.device || !car.wave_open || !car.prepare || !car.write || !car.close) {
    ihu_log(L"[music] the car's audio functions are not all there: no sound");
    car.ask = 0;
    return 0;
  }
  car.res = car.resources();
  car.med = car.media();
  return car.res && car.med;
}

static char buffers[BUFFERS][CHUNK];
static wave_header hdr[BUFFERS];
static char silence[CHUNK];

/* copies the next CHUNK bytes of music, or none: 0 when there was nothing */
static int take(char *to)
{
  unsigned int avail = head->write - head->read;
  if (avail < CHUNK) return 0;
  unsigned int at = head->read & (RING - 1), first = RING - at;
  if (first > CHUNK) first = CHUNK;
  memcpy(to, (const void *)(ring + at), first);
  memcpy(to + first, (const void *)ring, CHUNK - first);
  head->read += CHUNK;
  return 1;
}

static unsigned chunks, starved, failed_calls;

static void play(void)
{
  HANDLE out = 0;
  DWORD dev = 0;
  wave_format f = { 1, 2, 48000, 48000 * 4, 4, 16, 0 };
  int ask = car.ask(car.res) & 0xFF;
  int ok = car.device(car.med, MEDIA_TYPE_MUSIC, &dev) & 0xFF;
  ihu_log(L"[music] asked the car for its sound: %d; wave device %u known: %d", ask, dev, ok);
  if (!ok || car.wave_open(&out, dev, &f, 0, 0, 0)) { ihu_log(L"[music] the car's output does not open"); state = NO_OUTPUT; return; }
  for (int i = 0; i < BUFFERS; i++) {
    memset(&hdr[i], 0, sizeof hdr[i]);
    hdr[i].data = buffers[i];
    hdr[i].length = CHUNK;
    car.prepare(out, &hdr[i], sizeof hdr[i]);
    hdr[i].flags |= WHDR_DONE;                       /* free to fill: the first pass does not wait for the car */
  }
  head->read = head->write;                          /* start with what comes now, not with what was waiting */
  state = PLAYING;
  DWORD last_music = GetTickCount(), asked = GetTickCount();
  for (int i = 0; ; i = (i + 1) % BUFFERS) {
    while (!(hdr[i].flags & WHDR_DONE)) Sleep(2);
    if (take(buffers[i])) { last_music = GetTickCount(); chunks++; }
    else if (GetTickCount() - last_music > IDLE_GIVE_BACK) break;
    else { memcpy(buffers[i], silence, CHUNK); starved++; }
    if ((chunks + starved) % 500 == 0) ihu_log(L"[music] %u chunks played, %u silent, from Radio Lab's memory", chunks, starved);
    if (head->magic != MAGIC) break;
    if (GetTickCount() - asked > 1000) { car.ask(car.res); asked = GetTickCount(); }
    hdr[i].flags &= ~WHDR_DONE;
    if (car.write(out, &hdr[i], sizeof hdr[i])) { failed_calls++; ihu_log(L"[music] waveOutWrite failed"); break; }
  }
  if (car.reset) car.reset(out);
  for (int i = 0; i < BUFFERS; i++) if (car.unprepare) car.unprepare(out, &hdr[i], sizeof hdr[i]);
  car.close(out);
  if (car.stopped) car.stopped(car.res);
  ihu_log(L"[music] given back: %u chunks played, %u silent, %u calls failed", chunks, starved, failed_calls);
  chunks = starved = 0;
  state = WAITING_FOR_RADIO_LAB;
}

static DWORD audio_thread(void *unused)
{
  (void)unused;
  for (;;) {
    if (!head || head->magic != MAGIC) { Sleep(300); continue; }
    if (!load_car()) { state = NO_OUTPUT; Sleep(2000); continue; }
    play();
    Sleep(300);
  }
  return 0;
}

static int started;

/* ---- the moments of the kit: all of them on the Qt thread ---- */
void on_start(void) { ihu_log(L"[music] started: the app is in the car's media place"); }

void on_beat(void)
{
  if (!head) { if (++beats % 25 == 0) try_open(); }
  if (head) head->client = GetTickCount();            /* Radio Lab sees that someone listens */
  if (head && !started) { started = 1; host_thread(audio_thread, 0); }
  if (state != shown_state) { shown_state = state; tile_set("musicState", state); }
}

void on_shown(int shown) { ihu_log(L"[music] shown: %d", shown); }

/* the buttons: Android Auto's key codes, passed to Radio Lab, which presses them on the phone */
void button_send(int code)
{
  if (!head) { ihu_log(L"[music] button %d: Radio Lab is not there", code); return; }
  head->command = code;
  head->serial = head->serial + 1;
  ihu_log(L"[music] button %d sent", code);
}

/* the keys that the window may get: logged, so a button that reaches the app is seen */
void on_event(int type)
{
  if (type == 6 || type == 7) ihu_log(L"[music] key event %d", type);
}

void on_end(void) { ihu_log(L"[music] ended by the unit"); }
