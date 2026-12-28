/* SPDX-License-Identifier: MIT
 * Open Android Auto+ Radio Lab through the unit's QtArbiter.
 */
#include "tile.h"
#include "log.h"

typedef struct { int (*open)(void *, int); void *id[2]; volatile int result; } OpenCall;
static DWORD open_thread(void *arg)
{
  OpenCall *call = (OpenCall *)arg;
  call->result = call->open(call->id, 0);
  return 0;
}

void launch_radio_lab(void)
{
  HANDLE standard = LoadLibraryW(L"NStandardLib.dll"), ipi = LoadLibraryW(L"IPILib.dll");
  void *(*make_string)(void *, const wchar_t *) = standard ? (void *(*)(void *, const wchar_t *))GetProcAddressW(standard, L"??0NString@@QAA@PB_W@Z") : 0;
  int (*activate)(void *, int) = ipi ? (int (*)(void *, int))GetProcAddressW(ipi, L"?RequestActivateQtApplication@IPI_QtArbiter@@SA?AW4IPI_RESULT@@VNString@@H@Z") : 0;
  void *(*instance)(void) = ipi ? (void *(*)(void))GetProcAddressW(ipi, L"?GetInstance@IPI_ExternalInterface@@KAPAV1@XZ") : 0;
  void (*make_interface)(void *) = ipi ? (void (*)(void *))GetProcAddressW(ipi, L"??_FIPI_ExternalInterface@@QAAXXZ") : 0;
  static unsigned char interface_storage[0x600];
  OpenCall call; DWORD tid; HANDLE thread;
  tile_set("launchState", 1);
  if (!make_string || !activate || !instance || !make_interface) goto failed;
  if (!instance()) { make_interface(interface_storage); if (!instance()) goto failed; }
  call.open = activate; call.result = -1; make_string(call.id, L"0x000000E9");
  thread = CreateThread(0, 0, open_thread, &call, 0, &tid);
  if (!thread) goto failed;
  if (WaitForSingleObject(thread, 15000) != 0) { CloseHandle(thread); goto failed; }
  CloseHandle(thread);
  if (call.result == 0) { host_log(L"[start] QtArbiter accepted Radio Lab activation"); return; }
failed:
  host_log(L"[start] QtArbiter could not activate Radio Lab (PackageID 0xE9)");
  tile_set("launchState", 2);
}
