/* SPDX-License-Identifier: MIT — user-guided, local-only experimental observations. */
#include "tile.h"
#include "log.h"
#include "learn.h"
#include "learn_core.h"

static unsigned char phases[LEARN_SENSORS];
static struct LearnRecord first[LEARN_SENSORS], second[LEARN_SENSORS], third[LEARN_SENSORS];
static unsigned char completed[LEARN_SENSORS];
static unsigned short confirmed[LEARN_SENSORS]; /* one plus bit index; 0 means no selection */
static unsigned short rejected[LEARN_SENSORS];
static wchar_t summaries[LEARN_SENSORS][250];
static unsigned count, selected, choice;
static int damaged;
static volatile int export_result; /* 0 idle; 1 working; 2 success; -1 no USB; -2 error */
static wchar_t export_path[320];
static void filepath(wchar_t *w) { wsprintfW(w, L"%sdata\\learn-v1.bin", tile_base()); }
static unsigned candidates_for(unsigned sensor, unsigned *out, unsigned cap)
{
  return completed[sensor] ? learn_candidates(&first[sensor], &second[sensor], &third[sensor], out, cap) : 0;
}
static void tell(void)
{
  unsigned bits[432], n = candidates_for(selected, bits, 432);
  if (choice >= n) choice = 0;
  tile_set("learnSensor", (int)selected); tile_set("learnPhase", phases[selected]); tile_set("learnRecords", (int)count); tile_set("learnDamaged", damaged);
  tile_set("candidateCount", (int)n); tile_set("candidateIndex", (int)choice); tile_set("candidateBit", n ? (int)bits[choice] : -1);
  tile_set("confirmedBit", confirmed[selected] ? (int)confirmed[selected] - 1 : -1);
  tile_set("rejectedBit", rejected[selected] ? (int)rejected[selected] - 1 : -1);
  tile_set_text("learnSummary", summaries[selected], (int)ihu_wcslen(summaries[selected]));
}
static int apply(const struct LearnRecord *r)
{
  unsigned s = r->sensor;
  if (r->phase == 4) {
    phases[s] = 0; completed[s] = 0;
    wsprintfW(summaries[s], L"Sequenza interrotta: i dati precedenti restano nello storico.");
    return 1;
  }
  if (r->phase == 3 || r->phase == 5) {
    unsigned bits[432], n = candidates_for(s, bits, 432), want = (r->reserved[0] | (unsigned)r->reserved[1] << 8) - 1, i = 0;
    while (i < n && bits[i] != want) i++;
    if (i == n) return 0;
    if (r->phase == 3) { confirmed[s] = (unsigned short)(want + 1); if (rejected[s] == want + 1) rejected[s] = 0; }
    else { rejected[s] = (unsigned short)(want + 1); if (confirmed[s] == want + 1) confirmed[s] = 0; }
    return 1;
  }
  if (r->phase == 0) { first[s] = *r; completed[s] = 0; summaries[s][0] = 0; }
  if (r->phase == 1) second[s] = *r;
  if (r->phase == 2) {
    third[s] = *r; completed[s] = 1;
    unsigned c[3] = {0, 0, 0};
    unsigned n = learn_candidates(&first[s], &second[s], r, c, 3);
    if (n == 0) wsprintfW(summaries[s], L"Nessun candidato rilevato: ripeti la prova o controlla la lettura.");
    else if (n == 1) wsprintfW(summaries[s], L"1 bit candidato: %u:%u. Verificare con altre prove.", c[0] / 8, c[0] % 8);
    else if (n == 2) wsprintfW(summaries[s], L"2 bit candidati: %u:%u  %u:%u. Verificare con altre prove.", c[0] / 8, c[0] % 8, c[1] / 8, c[1] % 8);
    else wsprintfW(summaries[s], L"%u bit candidati. Primi: %u:%u  %u:%u  %u:%u. Verificare con altre prove.", n, c[0] / 8, c[0] % 8, c[1] / 8, c[1] % 8, c[2] / 8, c[2] % 8);
  }
  phases[s] = (unsigned char)((r->phase + 1) % 3);
  return 1;
}
void learn_init(void)
{
  wchar_t path[320]; DWORD got; struct LearnRecord r;
  filepath(path);
  HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
  if (f != INVALID_HANDLE_VALUE) {
    for (;;) {
      got = 0;
      if (!ReadFile(f, &r, sizeof r, &got, 0)) { damaged = 1; break; }
      if (!got) break;
      if (got != sizeof r || count >= LEARN_MAX || !learn_valid(&r, count, phases)) { damaged = 1; break; }
      if (!apply(&r)) { damaged = 1; break; }
      count++;
    }
    CloseHandle(f);
  } else if (GetLastError() != 2 && GetLastError() != 3) damaged = 1;
  tell();
}
void learn_select(int sensor)
{
  if (sensor < 0 || sensor >= LEARN_SENSORS || export_result == 1) return;
  selected = (unsigned)sensor;
  choice = 0;
  tile_set("learnMessage", 0); tell();
}
static int append(struct LearnRecord *r)
{
  wchar_t path[320]; DWORD put = 0;
  r->magic = LEARN_MAGIC; r->sequence = count; r->sensor = (unsigned char)selected; r->checksum = learn_checksum(r);
  filepath(path);
  HANDLE f = CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ, 0, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
  if (f == INVALID_HANDLE_VALUE) return 0;
  int ok = GetFileSize(f, 0) == count * sizeof *r && SetFilePointer(f, 0, 0, FILE_END) == count * sizeof *r &&
           WriteFile(f, r, sizeof *r, &put, 0) && put == sizeof *r && FlushFileBuffers(f);
  CloseHandle(f);
  if (!ok) { damaged = 1; return 0; }
  if (!apply(r)) { damaged = 1; return 0; }
  count++; return 1;
}
void learn_capture(int level)
{
  struct LearnRecord r; int ext = 0;
  if (damaged || export_result == 1 || count >= LEARN_MAX) { tile_set("learnMessage", -2); return; }
  if (selected == 8 && (level < -1 || level > 100)) { tile_set("learnMessage", -3); return; }
  memset(&r, 0, sizeof r);
  if (!dashboard_snapshot(r.car, r.ext, &ext)) { tile_set("learnMessage", -1); return; }
  r.phase = phases[selected]; r.level = (unsigned char)(selected == 8 && level >= 0 ? level : 101); r.extension = (unsigned char)ext;
  if (!append(&r)) { tile_set("learnMessage", -2); tell(); return; }
  tile_set("learnMessage", r.phase == 2 ? 2 : 1); tell();
}
void learn_candidate(int index)
{
  unsigned bits[432], n = candidates_for(selected, bits, 432);
  if (index >= 0 && (unsigned)index < n) { choice = (unsigned)index; tell(); }
}
static void choose(int phase)
{
  unsigned bits[432], n = candidates_for(selected, bits, 432); struct LearnRecord r;
  if (damaged || export_result == 1 || count >= LEARN_MAX || phases[selected] != 0 || !n || choice >= n) return;
  memset(&r, 0, sizeof r); r.phase = (unsigned char)phase; r.level = 101;
  unsigned bit = bits[choice] + 1; r.reserved[0] = (unsigned char)bit; r.reserved[1] = (unsigned char)(bit >> 8);
  if (!append(&r)) { tile_set("learnMessage", -2); tell(); return; }
  tile_set("learnMessage", phase == 3 ? 3 : 5); tell();
}
void learn_confirm(void) { choose(3); }
void learn_reject(void) { choose(5); }
void learn_abort(void)
{
  struct LearnRecord r;
  if (damaged || export_result == 1 || count >= LEARN_MAX || phases[selected] == 0) return;
  memset(&r, 0, sizeof r); r.phase = 4; r.level = 101;
  if (!append(&r)) { tile_set("learnMessage", -2); tell(); return; }
  tile_set("learnMessage", 4); tell();
}

/* Export uses a new file each time; it does not transmit or overwrite anything. */
static int emit(HANDLE f, const char *s, unsigned n)
{
  DWORD put = 0; return WriteFile(f, s, n, &put, 0) && put == n;
}
static unsigned number(char *out, unsigned n)
{
  char rev[12]; unsigned i = 0, j = 0;
  do { rev[i++] = (char)('0' + n % 10); n /= 10; } while (n && i < sizeof rev);
  while (i) out[j++] = rev[--i];
  return j;
}
static unsigned hexbytes(char *out, const unsigned char *p, unsigned n)
{
  static const char h[] = "0123456789abcdef";
  for (unsigned i = 0; i < n; ++i) { out[2*i] = h[p[i] >> 4]; out[2*i+1] = h[p[i] & 15]; }
  return n * 2;
}
static DWORD export_worker(void *arg)
{
  (void)arg; WIN32_FIND_DATAW entry; wchar_t path[320], folder[320];
  DWORD got = 0; struct LearnRecord r; unsigned char steps[LEARN_SENSORS] = {0}; unsigned seq = 0;
  HANDLE find = FindFirstFileW(L"\\UH*", &entry);
  if (find == INVALID_HANDLE_VALUE) { export_result = -1; return 0; }
  int found = 0;
  do { if (entry.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) { found = 1; break; } } while (FindNextFileW(find, &entry));
  FindClose(find);
  if (!found) { export_result = -1; return 0; }
  wsprintfW(folder, L"\\%s\\SensusDashboard", entry.cFileName);
  CreateDirectoryW(folder, 0);
  HANDLE out = INVALID_HANDLE_VALUE;
  for (unsigned i = 1; i <= 999; ++i) {
    wsprintfW(export_path, L"%s\\learn-%03u.csv", folder, i);
    out = CreateFileW(export_path, GENERIC_WRITE, 0, 0, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, 0);
    if (out != INVALID_HANDLE_VALUE) break;
    if (GetFileAttributesW(export_path) == INVALID_FILE_ATTRIBUTES) break;
  }
  if (out == INVALID_HANDLE_VALUE) { export_result = -2; return 0; }
  filepath(path);
  HANDLE in = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
  static const char header[] = "schema,sequence,sensor,phase,fuel_percent,extension,car_hex,extension_hex,selected_bit\r\n";
  int ok = in != INVALID_HANDLE_VALUE && emit(out, header, sizeof header - 1);
  while (ok) {
    got = 0;
    if (!ReadFile(in, &r, sizeof r, &got, 0)) { ok = 0; break; }
    if (!got) break;
    if (got != sizeof r || seq >= LEARN_MAX || !learn_valid(&r, seq, steps)) { ok = 0; break; }
    if (r.phase == 4) steps[r.sensor] = 0;
    else if (r.phase != 3 && r.phase != 5) steps[r.sensor] = (unsigned char)((r.phase + 1) % 3);
    char line[180]; unsigned n = 0;
    n += number(line+n, 1); line[n++] = ','; n += number(line+n, r.sequence); line[n++] = ',';
    n += number(line+n, r.sensor); line[n++] = ','; n += number(line+n, r.phase); line[n++] = ',';
    if (r.level <= 100) n += number(line+n, r.level);
    line[n++] = ',';
    n += number(line+n, r.extension); line[n++] = ','; if (r.phase < 3) n += hexbytes(line+n, r.car, 40); line[n++] = ',';
    if (r.extension) n += hexbytes(line+n, r.ext, 14);
    line[n++] = ',';
    if (r.phase == 3 || r.phase == 5) n += number(line+n, (r.reserved[0] | (unsigned)r.reserved[1] << 8) - 1);
    line[n++] = '\r'; line[n++] = '\n';
    ok = emit(out, line, n); seq++;
  }
  if (ok && seq == count) {
    char end[32] = "#end,"; unsigned n = 5;
    n += number(end+n, seq); end[n++] = '\r'; end[n++] = '\n';
    ok = emit(out, end, n);
  } else ok = 0;
  if (in != INVALID_HANDLE_VALUE) CloseHandle(in);
  if (!FlushFileBuffers(out)) ok = 0;
  CloseHandle(out);
  if (!ok) DeleteFileW(export_path);
  export_result = ok ? 2 : -2; return 0;
}
void learn_export(void)
{
  if (export_result == 1) return;
  if (!count || damaged) { tile_set("learnExportStatus", -2); return; }
  export_result = 1; tile_set("learnExportStatus", 1);
  if (!host_thread(export_worker, 0)) { export_result = -2; tile_set("learnExportStatus", -2); }
}
void learn_poll(void)
{
  int result = export_result;
  if (result == 2) tile_set_text("learnExportPath", export_path, (int)ihu_wcslen(export_path));
  if (result == 2 || result < 0) { tile_set("learnExportStatus", result); export_result = 0; }
}
