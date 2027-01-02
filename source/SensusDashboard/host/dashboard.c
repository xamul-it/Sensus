/* SPDX-License-Identifier: MIT
 * Read-only experimental Victoria CarSignal snapshot, requested by the user.
 * Field meanings and validity have not been confirmed on a vehicle. */
#include "tile.h"
#include "log.h"
#include "learn.h"

typedef void *(*instance_fn)(void);
typedef void (*initialize_fn)(void *);
typedef void *(*get_fn)(void *, void *);
static HANDLE dll;
static void *signal_object;
static get_fn get_info, get_extension;
static int active;
static unsigned beats;

/* Candidate offsets from sensus-homeassistant; not validated on a vehicle. */
static unsigned read_le32(const unsigned char *p)
{
  return (unsigned)p[0] | (unsigned)p[1] << 8 | (unsigned)p[2] << 16 | (unsigned)p[3] << 24;
}
static void show_candidate(const char *property, unsigned value)
{
  wchar_t text[16];
  int n = wsprintfW(text, L"%u", value);
  if (n > 0) tile_set_text(property, text, n);
}

static void *lookup(const wchar_t *name) { return dll ? GetProcAddressW(dll, name) : 0; }
static void show_bytes(const char *property, const unsigned char *data, unsigned length)
{
  static const wchar_t hex[] = L"0123456789ABCDEF";
  wchar_t text[160]; unsigned n = 0;
  for (unsigned i = 0; i < length && n + 4 < 160; i++) {
    text[n++] = hex[data[i] >> 4]; text[n++] = hex[data[i] & 15];
    if (i + 1 < length) text[n++] = (i % 8 == 7) ? '\n' : ' ';
  }
  text[n] = 0; tile_set_text(property, text, (int)n);
}
void dashboard_connect(void)
{
  if (active) return;
  if (!unit_car_calls()) { tile_set("status", 2); return; }
  dll = LoadLibraryW(L"QtVictoriaIF.dll");
  instance_fn instance = (instance_fn)lookup(L"?GetInstance@QVICIFCarSignal@@SAPAV1@XZ");
  initialize_fn init = (initialize_fn)lookup(L"?Initialize@QVICIFCarSignal@@QAAXXZ");
  get_info = (get_fn)lookup(L"?GetInfo@QVICIFCarSignal@@QBA?AUQVICIF_CarSignal_Info@@XZ");
  get_extension = (get_fn)lookup(L"?GetInfoExtension@QVICIFCarSignal@@QBA?AUQVICIF_CarSignal_Info_Extension@@XZ");
  if (!instance || !init || !get_info || !(signal_object = instance())) { tile_set("status", 3); return; }
  init(signal_object); active = 1; tile_set("status", 1);
  tile_set("extensionAvailable", get_extension ? 1 : 0);
  ihu_log(L"[dashboard] CarSignal connected; extension API %d", get_extension ? 1 : 0);
}
/* Fresh reading for Learn. Returns 0 when the interface is not connected. */
int dashboard_snapshot(unsigned char *car, unsigned char *ext, int *has_ext)
{
  if (!active || !signal_object || !get_info) return 0;
  memset(car, 0, 40); memset(ext, 0, 14);
  get_info(signal_object, car);
  *has_ext = get_extension ? 1 : 0;
  if (get_extension) get_extension(signal_object, ext);
  return 1;
}
void on_start(void) { learn_init(); }
void on_beat(void)
{
  learn_poll();
  if (!active) return;
  unsigned char info[40] = {0}, ext[14] = {0}; int has_ext = 0;
  get_info(signal_object, info);
  if (get_extension) { get_extension(signal_object, ext); has_ext = 1; }
  learn_live(info, ext, has_ext); /* status of mapped signals, every beat */
  beats++;
  if (beats % 50 || !tile_shown()) return;
  show_bytes("carData", info, sizeof info);
  show_candidate("gearCandidate", read_le32(info + 12));
  show_candidate("speedCandidate", read_le32(info + 28));
  if (has_ext) show_bytes("extensionData", ext, sizeof ext);
  tile_set("samples", (int)(beats / 50));
}
