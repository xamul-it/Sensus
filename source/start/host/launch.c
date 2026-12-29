/* SPDX-License-Identifier: MIT
 * Open Android Auto+ Radio Lab through the unit's QtArbiter.
 *
 * The request runs in a thread of its own: the page must not wait for the unit, which may take up to 15 s to answer.
 * on_beat looks at the answer and sets launchState: 1 while the request is with QtArbiter,
 * 2 when it was refused or did not come, 3 when QtArbiter accepted it.
 */
#include "tile.h"
#include "log.h"

#define WAIT_BEATS 750                 /* 15 s, at one beat every 20 ms */

typedef struct { int (*open)(void *, int); void *id[2]; volatile int done; volatile int result; } OpenCall;

/* one per request: a late answer to an old request never reaches a new one */
static OpenCall calls[4];
static unsigned next_call;
static OpenCall *pending;              /* the request that is now with QtArbiter, or 0 */
static int beats_waited;
static unsigned char interface_storage[0x600];

static DWORD open_thread(void *arg)
{
  OpenCall *call = (OpenCall *)arg;
  call->result = call->open(call->id, 0);
  call->done = 1;
  return 0;
}

void launch_radio_lab(void)
{
  HANDLE standard, ipi;
  void *(*make_string)(void *, const wchar_t *);
  int (*activate)(void *, int);
  void *(*instance)(void);
  void (*make_interface)(void *);
  OpenCall *call;

  if (pending) return;                 /* a request is already with QtArbiter: the page does not allow a second one */
  standard = LoadLibraryW(L"NStandardLib.dll");
  ipi = LoadLibraryW(L"IPILib.dll");
  make_string = standard ? (void *(*)(void *, const wchar_t *))GetProcAddressW(standard, L"??0NString@@QAA@PB_W@Z") : 0;
  activate = ipi ? (int (*)(void *, int))GetProcAddressW(ipi, L"?RequestActivateQtApplication@IPI_QtArbiter@@SA?AW4IPI_RESULT@@VNString@@H@Z") : 0;
  instance = ipi ? (void *(*)(void))GetProcAddressW(ipi, L"?GetInstance@IPI_ExternalInterface@@KAPAV1@XZ") : 0;
  make_interface = ipi ? (void (*)(void *))GetProcAddressW(ipi, L"??_FIPI_ExternalInterface@@QAAXXZ") : 0;
  if (!make_string || !activate || !instance || !make_interface) goto failed;
  if (!instance()) { make_interface(interface_storage); if (!instance()) goto failed; }

  call = &calls[next_call++ % 4];
  call->open = activate;
  call->done = 0;
  call->result = -1;
  make_string(call->id, L"0x000000E9");
  if (!host_thread(open_thread, call)) goto failed;
  pending = call;
  beats_waited = 0;
  tile_set("launchState", 1);
  return;

failed:
  host_log(L"[start] QtArbiter could not activate Radio Lab (PackageID 0xE9)");
  tile_set("launchState", 2);
}

void on_beat(void)
{
  if (!pending) return;
  if (pending->done) {
    int accepted = pending->result == 0;
    pending = 0;
    if (accepted) {
      host_log(L"[start] QtArbiter accepted Radio Lab activation");
      tile_set("launchState", 3);
    } else {
      host_log(L"[start] QtArbiter refused Radio Lab activation (PackageID 0xE9)");
      tile_set("launchState", 2);
    }
    return;
  }
  if (++beats_waited < WAIT_BEATS) return;
  /* the late answer, if it comes, goes to the old call's slot, which is not reused for three more requests */
  host_log(L"[start] QtArbiter did not answer in 15 s (PackageID 0xE9)");
  pending = 0;
  tile_set("launchState", 2);
}
