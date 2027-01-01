/* thread.h - CreateThread, with a start in ARM code (thread.s). The eight bytes stay taken: a program starts few threads. */
#pragma once
void ihu_arm_thread(void);
static inline HANDLE ihu_thread(DWORD stack, DWORD (*fn)(void *), void *arg, DWORD flags, DWORD *id)
{
  void **what = ihu_alloc(2 * sizeof *what);
  if (!what) return 0;
  what[0] = (void *)fn; what[1] = arg;
  return CreateThread(0, stack, (DWORD (*)(void *))((size_t)ihu_arm_thread & ~(size_t)1), what, flags, id);
}
