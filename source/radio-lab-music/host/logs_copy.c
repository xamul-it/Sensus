/* SPDX-License-Identifier: MIT
 * logs_copy.c - the button "Copy logs to USB". Copies this app's log files (view.log, view.1.log, ...) from
 * \HDD3\homebrew\logs\FOLDER\ into \UHnn\FOLDER\ on every USB stick that is in. Nothing is deleted, on the stick or in the
 * unit. The logs of the kit are kept to ten files of 512 KB each, so the folder cannot grow without limit.
 * The text under the button says what happened. */
#include "tile.h"

#define FOLDER L"RadioLabMusic"
#define SOURCE L"\\HDD3\\homebrew\\logs\\" FOLDER L"\\"
#define CHUNK 4096

static int copy_one(const wchar_t *from, const wchar_t *to)
{
  static unsigned char buf[CHUNK];
  DWORD got = 0, put = 0;
  int ok = 1;
  HANDLE in = CreateFileW(from, GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
  HANDLE out;
  if (in == INVALID_HANDLE_VALUE) return 0;
  out = CreateFileW(to, GENERIC_WRITE, 0, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
  if (out == INVALID_HANDLE_VALUE) { CloseHandle(in); return 0; }
  while (ReadFile(in, buf, CHUNK, &got, 0) && got) {
    if (!WriteFile(out, buf, got, &put, 0) || put != got) { ok = 0; break; }
  }
  FlushFileBuffers(out);
  CloseHandle(out);
  CloseHandle(in);
  return ok;
}

static void set_status(const wchar_t *text)
{
  int n = 0;
  while (text[n]) n++;
  tile_set_text("stickStatus", text, n);
}

/* the page's "Copy logs to USB" button: on Qt's thread */
void logs_copy_button(void)
{
  static wchar_t text[200];
  wchar_t pattern[340], from[340], dir[340], to[340];
  WIN32_FIND_DATAW s;
  int sticks = 0, files = 0, failed = 0;
  HANDLE h, f;
  wsprintfW(pattern, L"%s*.log", SOURCE);
  f = FindFirstFileW(pattern, &s);
  if (f == INVALID_HANDLE_VALUE) { set_status(L"No log files yet."); host_log(L"[logs] button: no log files"); return; }
  FindClose(f);
  h = FindFirstFileW(L"\\UH*", &s);
  if (h != INVALID_HANDLE_VALUE) {
    do {
      if (!(s.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
      wsprintfW(dir, L"\\%s\\%s", s.cFileName, FOLDER);
      CreateDirectoryW(dir, 0);
      sticks++;
      f = FindFirstFileW(pattern, &s);
      if (f != INVALID_HANDLE_VALUE) {
        do {
          wsprintfW(from, L"%s%s", SOURCE, s.cFileName);
          wsprintfW(to, L"%s\\%s", dir, s.cFileName);
          if (copy_one(from, to)) files++; else failed++;
        } while (FindNextFileW(f, &s));
        FindClose(f);
      }
    } while (FindNextFileW(h, &s));
    FindClose(h);
  }
  if (!sticks) wsprintfW(text, L"No USB stick: put one in and try again.");
  else if (failed) wsprintfW(text, L"%d file(s) copied, %d failed, to %d stick(s).", files, failed, sticks);
  else wsprintfW(text, L"%d file(s) copied to %d stick(s), folder %s.", files, sticks, FOLDER);
  set_status(text);
  host_log(text);
}
