/* settings.c - data\settings.txt: lines "name = value". The same file on a USB stick, in the folder AAProdigy, is taken over. */
#include "unit.h"

settings g_set = { 720, 30, 100, 1, 0, 0, 4, 0, 1, 1, 0, 748, 856, 1, 2, 0, 240, 1, "", "", 0, 1, 1, 0, 0, 0, 0 };
static const struct { const char *name; int *at, from, to; } all[] = {
  { "resolution", &g_set.resolution, 480, 1080 }, { "fps", &g_set.fps, 30, 60 }, { "size", &g_set.size, 60, 180 }, { "microphone", &g_set.mic, 0, 1 },
  { "night", &g_set.night, 0, 2 }, { "hide_clock", &g_set.hide_clock, 0, 1 }, { "pictures_ahead", &g_set.unacked, 1, 10 }, { "right_hand_drive", &g_set.right_hand_drive, 0, 1 },
  { "take_over", &g_set.take_over, 0, 2 }, { "guidance_over_radio", &g_set.radio_guidance, 0, 1 }, { "music_share", &g_set.music_share, 0, 1 }, { "keep_pictures", &g_set.sample, 0, 1 }, { "protocol", &g_set.protocol, 1, 7 },
  { "wireless", &g_set.wireless, 0, 1 }, { "driver_display", &g_set.display, 0, 2 }, { "driver_display_map", &g_set.map, 0, 3 }, { "map_dpi", &g_set.map_dpi, 120, 480 }, { "full_width", &g_set.full_w, 300, 768 }, { "full_height", &g_set.full_h, 300, 1024 },
  { "portrait", &g_set.portrait, 0, 1 }, { "full_screen", &g_set.full, 0, 1 }, { "small_layout", &g_set.small_layout, 0, 1 }, { "dpi", &g_set.dpi, 0, 400 },
  { "from_car_start", &g_set.from_car_start, 0, 2 }, { "decoder_30", &g_set.decoder_30, 0, 1 }, { "map_card", &g_set.map_card, 0, 1 } };
#define COUNT (int)(sizeof all / sizeof *all)

int settings_text(const char *t, u32 n)
{
  int known = 0;
  u32 i = 0;
  while (i < n) {
    char name[40], value[40];
    int a = 0, b = 0, k;
    while (i < n && t[i] != '=' && t[i] != '\n') { char c = t[i++]; if (c > ' ' && a < 39) name[a++] = c; }
    if (i < n && t[i] == '=') { i++; while (i < n && t[i] != '\n' && t[i] != ';') { char c = t[i++]; if (c > ' ' && b < 39) value[b++] = c; } }
    while (i < n && t[i] != '\n') i++;
    i++;
    name[a] = value[b] = 0;
    if (!b) continue;
    if (str_eq(name, "bluetooth_address") && b < 20) { memcpy(g_set.bluetooth, value, (size_t)b + 1); known++; continue; }
    if (str_eq(name, "phone_address") && b < 20) { memcpy(g_set.phone_address, value, (size_t)b + 1); known++; continue; }
    for (k = 0; k < COUNT; k++) if (str_eq(name, all[k].name)) {
      int v = str_int(value, -1);
      if (v >= all[k].from && v <= all[k].to) { *all[k].at = v; known++; } else LOGE("[settings] %s = %s is not possible (%d to %d)", name, value, all[k].from, all[k].to);
      break;
    }
    if (k == COUNT) LOGE("[settings] %s is not known", name);
  }
  if (g_set.resolution != 480 && g_set.resolution != 1080) g_set.resolution = 720;
  if (g_set.fps != 60) g_set.fps = 30;
  if (g_set.dpi && g_set.dpi < 60) { LOGE("[settings] dpi = %d is not possible (60 to 400, or 0)", g_set.dpi); g_set.dpi = 0; }
  return known;
}

static void path_of(wchar_t *w) { wsprintfW(w, L"%ssettings.txt", g_data); }

/* 1: an IHU 3.0, by the display driver, as the Store tells them apart. old_unit() asks for the decoder instead: what a 3.1 has there is not known */
int ihu30(void)
{
  if (ihu_file_exists(L"\\Windows\\DDI_SGX.dll")) return 1;
  return ihu_file_exists(L"\\Windows\\DDI_RGX.dll") ? 0 : old_unit();
}

void settings_load(void)
{
  wchar_t w[320];
  DWORD n = 0;
  g_set.map = -1;                                      /* not chosen yet */
  g_set.music_share = 0;                               /* on: the phone's music goes to Radio Lab Music when it listens; settings.txt or the Audio page can say 1 */
  path_of(w);
  char *t = ihu_file_exists(w) ? ihu_read_file(w, &n) : 0;
  if (t) { settings_text(t, n); ihu_free(t); }
  if (g_set.map < 0) g_set.map = g_set.display == 2 && !ihu30() ? MAP_LIVE : 0;
}

void settings_save(void)
{
  static char t[1200];
  wchar_t w[320];
  int o = 0;
  DWORD put;
  for (int k = 0; k < COUNT; k++) o += fmt(t + o, (int)sizeof t - o, "%s = %d\r\n", all[k].name, *all[k].at);
  if (g_set.bluetooth[0]) o += fmt(t + o, (int)sizeof t - o, "bluetooth_address = %s\r\n", g_set.bluetooth);
  if (g_set.phone_address[0]) o += fmt(t + o, (int)sizeof t - o, "phone_address = %s\r\n", g_set.phone_address);
  path_of(w);
  HANDLE h = CreateFileW(w, GENERIC_WRITE, 0, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
  if (h == INVALID_HANDLE_VALUE) { LOGE("[settings] cannot be saved, error %u", GetLastError()); return; }
  WriteFile(h, t, (DWORD)o, &put, 0);
  CloseHandle(h);
  LOG("[settings] picture %d at %d, size %d%%, dpi %d, microphone %d, night %d, wireless %d", g_set.resolution, g_set.fps, g_set.size, g_set.dpi, g_set.mic, g_set.night, g_set.wireless);
}
