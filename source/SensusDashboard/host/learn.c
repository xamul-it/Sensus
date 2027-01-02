/* SPDX-License-Identifier: MIT — user-guided, local-only observations. */
#include "tile.h"
#include "log.h"
#include "learn.h"
#include "learn_core.h"

/* Steps shown by the page for the selected sensor. */
enum { STEP_FIRST, STEP_SECOND, STEP_TEST, STEP_NO_CANDIDATE, STEP_MAPPED, STEP_FUEL };

static const char *const sensor_names[LEARN_SENSORS] = {
  "driver_door", "passenger_door", "rear_left_door", "rear_right_door",
  "driver_window", "passenger_window", "engine", "ready", "fuel"};
static const char *const kind_names[LEARN_KINDS] = {"state_a", "state_b", "confirm", "reset", "level"};
static const char *const state_tile[LEARN_BINARY] = {
  "state0", "state1", "state2", "state3", "state4", "state5", "state6", "state7"};

static struct LearnRecord snap[LEARN_BINARY][2]; /* [0] first recorded state, [1] second */
static unsigned char have[LEARN_BINARY][2];
static unsigned char mapped[LEARN_BINARY], map_value[LEARN_BINARY];
static unsigned map_bit[LEARN_BINARY];
static unsigned count, selected, choice;
static int damaged;
static volatile int export_result; /* 0 idle; 1 working; 2 success; -1 no USB; -2 error */
static wchar_t export_path[320];

static void filepath(wchar_t *w) { wsprintfW(w, L"%sdata\\learn-v2.bin", tile_base()); }
static int binary(unsigned s) { return s < LEARN_BINARY; }
static int is_mapped(unsigned s) { return binary(s) && mapped[s]; }

static unsigned candidates_for(unsigned s, unsigned *out, unsigned cap)
{
  if (!binary(s) || mapped[s] || !have[s][0] || !have[s][1]) return 0;
  return learn_candidates(&snap[s][0], &snap[s][1], out, cap);
}
static int step_of(unsigned s)
{
  unsigned bits[LEARN_BITS];
  if (!binary(s)) return STEP_FUEL;
  if (mapped[s]) return STEP_MAPPED;
  if (!have[s][0]) return STEP_FIRST;
  if (!have[s][1]) return STEP_SECOND;
  return candidates_for(s, bits, LEARN_BITS) ? STEP_TEST : STEP_NO_CANDIDATE;
}
static void tell(void)
{
  unsigned bits[LEARN_BITS], n = candidates_for(selected, bits, LEARN_BITS);
  if (choice >= n) choice = 0;
  tile_set("learnSensor", (int)selected);
  tile_set("learnStep", step_of(selected));
  tile_set("learnRecords", (int)count);
  tile_set("learnDamaged", damaged);
  tile_set("candidateCount", (int)n);
  tile_set("candidateIndex", (int)choice);
  tile_set("candidateBit", n ? (int)bits[choice] : is_mapped(selected) ? (int)map_bit[selected] : -1);
}
static void done(int code)
{
  tile_set("learnMessage", code);
  tell();
}
/* 1 when the bit differs from the value of the first state, 0 when it matches, -1 when it cannot be read. */
static int live_state(const unsigned char *car, const unsigned char *ext, int has_ext, unsigned bit, unsigned value)
{
  if (bit >= LEARN_CAR_BITS && !has_ext) return -1;
  return record_bit(car, ext, bit) != value;
}
static int selected_live(const unsigned char *car, const unsigned char *ext, int has_ext)
{
  unsigned bits[LEARN_BITS], n;
  if (!binary(selected)) return -1;
  if (mapped[selected]) return live_state(car, ext, has_ext, map_bit[selected], map_value[selected]);
  n = candidates_for(selected, bits, LEARN_BITS);
  if (!n || choice >= n) return -1;
  return live_state(car, ext, has_ext, bits[choice],
                    record_bit(snap[selected][0].car, snap[selected][0].ext, bits[choice]));
}

/* Applies one record to the in-memory state. Used both when a record is written and when the archive is loaded. */
static int apply(const struct LearnRecord *r)
{
  unsigned s = r->sensor, bit = r->bit_lo | (unsigned)r->bit_hi << 8, bits[LEARN_BITS], n = 0, i = 0;
  switch (r->kind) {
  case KIND_STATE_A:
  case KIND_STATE_B:
    if (!binary(s) || mapped[s]) return 0;
    snap[s][r->kind == KIND_STATE_B] = *r;
    have[s][r->kind == KIND_STATE_B] = 1;
    return 1;
  case KIND_CONFIRM:
    if (!binary(s) || mapped[s]) return 0;
    n = candidates_for(s, bits, LEARN_BITS);
    while (i < n && bits[i] != bit) i++;
    if (i == n || r->value != record_bit(snap[s][0].car, snap[s][0].ext, bit)) return 0;
    mapped[s] = 1; map_bit[s] = bit; map_value[s] = r->value;
    return 1;
  case KIND_RESET:
    if (!binary(s)) return 0;
    mapped[s] = 0;
    have[s][0] = have[s][1] = 0;
    return 1;
  case KIND_LEVEL:
    return s == LEARN_FUEL;
  }
  return 0;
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
  count++;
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
      if (got != sizeof r || count >= LEARN_MAX || !learn_valid(&r, count) || !apply(&r)) { damaged = 1; break; }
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
  done(0);
}
/* Records the sensor in its first (0) or second (1) state, from the current CarSignal snapshot. */
void learn_record_state(int state)
{
  struct LearnRecord r; int ext = 0;
  if (state != 0 && state != 1) return;
  if (!binary(selected) || damaged || export_result == 1 || count >= LEARN_MAX) { done(-2); return; }
  if (mapped[selected]) { done(-4); return; }
  memset(&r, 0, sizeof r);
  if (!dashboard_snapshot(r.car, r.ext, &ext)) { done(-1); return; }
  r.kind = (unsigned char)(state ? KIND_STATE_B : KIND_STATE_A);
  r.level = 101; r.extension = (unsigned char)ext;
  done(append(&r) ? state + 1 : -2);
}
/* Fuel level as data only: -1 unknown, 0-100 percent shown by the instrument panel. */
void learn_record_level(int level)
{
  struct LearnRecord r; int ext = 0;
  if (selected != LEARN_FUEL || damaged || export_result == 1 || count >= LEARN_MAX) { done(-2); return; }
  if (level < -1 || level > 100) { done(-3); return; }
  memset(&r, 0, sizeof r);
  if (!dashboard_snapshot(r.car, r.ext, &ext)) { done(-1); return; }
  r.kind = KIND_LEVEL; r.level = (unsigned char)(level >= 0 ? level : 101); r.extension = (unsigned char)ext;
  done(append(&r) ? 5 : -2);
}
void learn_candidate(int index)
{
  unsigned bits[LEARN_BITS], n = candidates_for(selected, bits, LEARN_BITS);
  if (index >= 0 && (unsigned)index < n) { choice = (unsigned)index; tell(); }
}
/* The user watched the sensor follow the change and confirms the candidate selected on screen. */
void learn_confirm(void)
{
  unsigned bits[LEARN_BITS], n = candidates_for(selected, bits, LEARN_BITS); struct LearnRecord r;
  if (damaged || export_result == 1 || count >= LEARN_MAX) { done(-2); return; }
  if (step_of(selected) != STEP_TEST || choice >= n) { done(-5); return; }
  memset(&r, 0, sizeof r);
  r.kind = KIND_CONFIRM; r.level = 101;
  r.bit_lo = (unsigned char)bits[choice]; r.bit_hi = (unsigned char)(bits[choice] >> 8);
  r.value = (unsigned char)record_bit(snap[selected][0].car, snap[selected][0].ext, bits[choice]);
  done(append(&r) ? 3 : -2);
}
/* Clears the mapping and the two recorded states of this sensor. The history stays in the archive. */
void learn_reset(void)
{
  struct LearnRecord r;
  if (!binary(selected)) return;
  if (damaged || export_result == 1 || count >= LEARN_MAX) { done(-2); return; }
  if (!mapped[selected] && !have[selected][0] && !have[selected][1]) return;
  memset(&r, 0, sizeof r);
  r.kind = KIND_RESET; r.level = 101;
  done(append(&r) ? 4 : -2);
}
/* Live state of every mapped binary signal, called once per beat with the current CarSignal snapshot. */
void learn_live(const unsigned char *car, const unsigned char *ext, int has_ext)
{
  for (unsigned s = 0; s < LEARN_BINARY; ++s)
    tile_set(state_tile[s], mapped[s] ? live_state(car, ext, has_ext, map_bit[s], map_value[s]) : -1);
  tile_set("liveState", selected_live(car, ext, has_ext));
}

/* Export writes a new file each time; it does not transmit or overwrite anything. */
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
static unsigned text(char *out, const char *s)
{
  unsigned n = (unsigned)strlen(s); memcpy(out, s, n); return n;
}
static unsigned csv_row(char *line, const struct LearnRecord *r)
{
  int car = r->kind != KIND_CONFIRM && r->kind != KIND_RESET;
  unsigned n = 0;
  n += number(line + n, LEARN_SCHEMA); line[n++] = ',';
  n += number(line + n, r->sequence); line[n++] = ',';
  n += text(line + n, sensor_names[r->sensor]); line[n++] = ',';
  n += text(line + n, kind_names[r->kind]); line[n++] = ',';
  if (r->kind == KIND_LEVEL && r->level <= 100) n += number(line + n, r->level);
  line[n++] = ','; n += number(line + n, r->extension); line[n++] = ',';
  if (car) n += hexbytes(line + n, r->car, 40);
  line[n++] = ',';
  if (car && r->extension) n += hexbytes(line + n, r->ext, 14);
  line[n++] = ',';
  if (r->kind == KIND_CONFIRM) n += number(line + n, r->bit_lo | (unsigned)r->bit_hi << 8);
  line[n++] = ',';
  if (r->kind == KIND_CONFIRM) n += number(line + n, r->value);
  line[n++] = '\r'; line[n++] = '\n';
  return n;
}
static DWORD export_worker(void *arg)
{
  (void)arg; WIN32_FIND_DATAW entry; wchar_t path[320], folder[320];
  DWORD got = 0; struct LearnRecord r; unsigned seq = 0;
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
  static const char header[] = "schema,sequence,sensor,kind,level,extension,car_hex,extension_hex,bit,value\r\n";
  int ok = in != INVALID_HANDLE_VALUE && emit(out, header, sizeof header - 1);
  while (ok) {
    got = 0;
    if (!ReadFile(in, &r, sizeof r, &got, 0)) { ok = 0; break; }
    if (!got) break;
    if (got != sizeof r || seq >= LEARN_MAX || !learn_valid(&r, seq)) { ok = 0; break; }
    char line[240];
    ok = emit(out, line, csv_row(line, &r)); seq++;
  }
  if (ok && seq == count) {
    char end[32] = "#end,"; unsigned n = 5;
    n += number(end + n, seq); end[n++] = '\r'; end[n++] = '\n';
    ok = emit(out, end, n);
  } else ok = 0;
  if (in != INVALID_HANDLE_VALUE) CloseHandle(in);
  if (!FlushFileBuffers(out)) ok = 0;
  CloseHandle(out);
  if (!ok) DeleteFileW(export_path);
  export_result = ok ? 2 : -2;
  return 0;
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
