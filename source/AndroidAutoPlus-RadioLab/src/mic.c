/* mic.c - the car's microphone, 16 kHz mono, for as long as the phone wants it. A phone does not work with a unit that has none (Android
 * Auto 18.2 hangs up: "No audio/mic"), so one is always offered: switched off, or taken by the car, the phone gets silence. */
#include "unit.h"
typedef struct { WORD tag, channels; DWORD rate, bytes_per_second; WORD block, bits, extra; } wave_format;
typedef struct wave_header { char *data; DWORD length, recorded, user, flags, loops; struct wave_header *next; DWORD reserved; } wave_header;
#define DONE 1
#define SAMPLES 1024                                   /* 64 ms */
#define BUFFERS 4
DWORD sound_device(int type, const char *what);
static short samples[BUFFERS][SAMPLES];
static wave_header header[BUFFERS];
static volatile int wanted;
static HANDLE wake;
static int (*w_open)(HANDLE *, UINT, const wave_format *, DWORD, DWORD, DWORD);
static int (*w_prepare)(HANDLE, wave_header *, UINT), (*w_unprepare)(HANDLE, wave_header *, UINT), (*w_add)(HANDLE, wave_header *, UINT);
static int (*w_start)(HANDLE), (*w_reset)(HANDLE), (*w_close)(HANDLE);

static void silence(const char *why)
{
  static const short none[SAMPLES];
  LOG("[mic] the phone gets silence: %s", why);
  while (wanted) { session_mic(none, SAMPLES); Sleep(SAMPLES / 16); }
}

static void listen(void)
{
  HANDLE in = 0;
  wave_format f = { 1, 1, 16000, 32000, 2, 16, 0 };
  u32 sent = 0, t0 = GetTickCount(), last = t0;
  int e, peak = 0;
  int ours = sound_mic(1);
  DWORD device = sound_device(0, "the microphone");
  if (!ours) LOG("[mic] opened all the same, to see what comes");
  e = w_open(&in, device, &f, 0, 0, 0);
  LOG("[mic] waveInOpen, device %d: %d (0 is good)", (int)device, e);
  if (e && device != 0xFFFFFFFFu) { e = w_open(&in, 0xFFFFFFFFu, &f, 0, 0, 0); LOG("[mic] waveInOpen, any device: %d", e); }
  if (e) { sound_mic(0); silence("it cannot be opened"); return; }
  for (int i = 0; i < BUFFERS; i++) {
    memset(&header[i], 0, sizeof header[i]);
    header[i].data = (char *)samples[i]; header[i].length = SAMPLES * 2;
    int a = w_prepare(in, &header[i], sizeof header[i]), b = w_add(in, &header[i], sizeof header[i]);
    if (a || b) LOGE("[mic] buffer %d: %d %d", i, a, b);
  }
  e = w_start(in);
  LOGD("[mic] waveInStart: %d", e);
  int lost = 0;
  for (int i = 0; wanted && g_set.mic; ) {
    if (ours && !sound_mic_ours()) { lost = 1; LOG("[mic] the car has taken it"); break; }
    if (!(*(volatile DWORD *)&header[i].flags & DONE)) {
      if (GetTickCount() - last > 2000) { last = GetTickCount(); LOGE("[mic] nothing has come from it for two seconds"); }
      Sleep(5);
      continue;
    }
    last = GetTickCount();
    int n = (int)(header[i].recorded / 2);
    if (n > SAMPLES) n = SAMPLES;
    for (int k = 0; k < n; k += 7) { int v = samples[i][k]; if (v < 0) v = -v; if (v > peak) peak = v; }
    if (n) session_mic(samples[i], n);
    sent += (u32)n;
    header[i].flags &= ~(DWORD)DONE; header[i].recorded = 0;
    if ((e = w_add(in, &header[i], sizeof header[i]))) { LOGE("[mic] waveInAddBuffer: %d", e); break; }
    i = (i + 1) % BUFFERS;
  }
  w_reset(in);
  for (int i = 0; i < BUFFERS; i++) w_unprepare(in, &header[i], sizeof header[i]);
  w_close(in);
  LOG("[mic] closed: %u samples in %u ms, the loudest %d of 32767", sent, GetTickCount() - t0, peak);
  sound_mic(0);
  if (lost) silence("the car has taken it");
}

static DWORD mic_thread(void *unused)
{
  (void)unused;
  Sleep(1500);
  HANDLE dll = dll_load("coredll.dll");
  w_open = dll_function(dll, "waveInOpen"); w_close = dll_function(dll, "waveInClose"); w_prepare = dll_function(dll, "waveInPrepareHeader"); w_unprepare = dll_function(dll, "waveInUnprepareHeader");
  w_add = dll_function(dll, "waveInAddBuffer"); w_start = dll_function(dll, "waveInStart"); w_reset = dll_function(dll, "waveInReset");
  int can = w_open && w_close && w_prepare && w_unprepare && w_add && w_start && w_reset;
  for (;;) {
    WaitForSingleObject(wake, 1000);
    if (!wanted) continue;
    if (can && g_set.mic) listen(); else silence(can ? "it is switched off" : "the unit has none that we know");
  }
  return 0;
}
void mic_open(int on) { if (!!on == wanted) return; wanted = !!on; LOG("[mic] the phone %s the microphone", on ? "wants" : "no longer wants"); SetEvent(wake); }
void mic_start(void) { wake = CreateEventW(0, 0, 0, 0); thread_start("microphone", mic_thread, 0, 0, 240); }
