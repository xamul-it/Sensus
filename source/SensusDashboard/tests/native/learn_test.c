#include "tile.h"
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <assert.h>

static unsigned char store[20000], usb[30000];
static size_t size, offset, usbsize, usboffset; static int exists, usbexists, usbpresent = 1, failwrite;
static int phase, records, candidate_count, candidate_bit, confirmed_bit, rejected_bit, damaged_ui, export_status, level_snapshot;
static DWORD last_error;
#define STORE ((HANDLE)1)
#define USB ((HANDLE)2)
#define FIND ((HANDLE)3)
const wchar_t *tile_base(void) { return L"\\HDD3\\Qt\\app\\"; }
int wsprintfW(wchar_t *out,const wchar_t *fmt,...) { va_list v; va_start(v,fmt); int n=vswprintf(out,320,fmt,v); va_end(v); return n; }
unsigned ihu_wcslen(const wchar_t *s) { return (unsigned)wcslen(s); }
void tile_set(const char *n,int v) {
  if (!strcmp(n,"learnPhase")) phase=v; else if (!strcmp(n,"learnRecords")) records=v;
  else if (!strcmp(n,"candidateCount")) candidate_count=v; else if (!strcmp(n,"candidateBit")) candidate_bit=v;
  else if (!strcmp(n,"confirmedBit")) confirmed_bit=v; else if (!strcmp(n,"learnDamaged")) damaged_ui=v;
  else if (!strcmp(n,"rejectedBit")) rejected_bit=v;
  else if (!strcmp(n,"learnExportStatus")) export_status=v;
}
void tile_set_text(const char *n,const wchar_t *s,int l) { (void)n;(void)s;(void)l; }
int dashboard_snapshot(unsigned char *a,unsigned char *b,int *has) { memset(a,0,40); memset(b,0,14); a[2] = level_snapshot ? 4 : 0; *has=1; return 1; }
HANDLE CreateFileW(const wchar_t *p,DWORD access,DWORD share,void *sa,DWORD disposition,DWORD flags,void *tmpl) {
  (void)access;(void)share;(void)sa;(void)flags;(void)tmpl;
  if (wcsstr(p,L"learn-v1.bin")) { if (!exists && disposition==OPEN_EXISTING) { last_error=2; return INVALID_HANDLE_VALUE; } exists=1; offset=0; return STORE; }
  if (wcsstr(p,L".csv")) { if (usbexists) { last_error=183; return INVALID_HANDLE_VALUE; } usbexists=1; usbsize=usboffset=0; return USB; }
  last_error=2; return INVALID_HANDLE_VALUE;
}
int ReadFile(HANDLE h,void *p,DWORD n,DWORD *got,void *ovl) { (void)ovl; assert(h==STORE); size_t remain=size-offset; if(n>remain)n=(DWORD)remain; memcpy(p,store+offset,n); offset+=n; *got=n; return 1; }
int WriteFile(HANDLE h,const void *p,DWORD n,DWORD *put,void *ovl) { (void)ovl; if(failwrite) { *put=0; return 0; } if(h==STORE) { assert(offset+n<sizeof store); memcpy(store+offset,p,n); offset+=n; if(offset>size)size=offset; } else { assert(h==USB && usboffset+n<sizeof usb); memcpy(usb+usboffset,p,n); usboffset+=n; usbsize=usboffset; } *put=n; return 1; }
DWORD GetFileSize(HANDLE h,DWORD *hi) { (void)hi; assert(h==STORE); return (DWORD)size; }
DWORD SetFilePointer(HANDLE h,LONG dist,LONG *hi,DWORD method) { (void)hi; assert(h==STORE && method==FILE_END && dist==0); return (DWORD)(offset=size); }
int FlushFileBuffers(HANDLE h) { (void)h; return 1; } int CloseHandle(HANDLE h) { (void)h; return 1; }
int DeleteFileW(const wchar_t *p) { (void)p; usbexists=0; return 1; }
int CreateDirectoryW(const wchar_t *p,void *s) { (void)p;(void)s; return 1; }
DWORD GetFileAttributesW(const wchar_t *p) { (void)p; return usbexists ? 0 : INVALID_FILE_ATTRIBUTES; }
DWORD GetLastError(void) { return last_error; }
HANDLE FindFirstFileW(const wchar_t *p,WIN32_FIND_DATAW *e) { (void)p; if(!usbpresent)return INVALID_HANDLE_VALUE; e->dwFileAttributes=FILE_ATTRIBUTE_DIRECTORY; wcscpy(e->cFileName,L"UH1"); return FIND; }
int FindNextFileW(HANDLE h,WIN32_FIND_DATAW *e) { (void)h;(void)e; return 0; } int FindClose(HANDLE h) { (void)h; return 1; }
int host_thread(DWORD (*f)(void *),void *arg) { f(arg); return 1; }
#include "../../host/learn.c"
static void restart(void) { memset(phases,0,sizeof phases); memset(first,0,sizeof first); memset(second,0,sizeof second); memset(third,0,sizeof third); memset(completed,0,sizeof completed); memset(confirmed,0,sizeof confirmed); memset(rejected,0,sizeof rejected); memset(summaries,0,sizeof summaries); selected=count=choice=0; damaged=export_result=0; learn_init(); }
int main(void) {
  learn_init(); assert(records==0 && phase==0);
  learn_select(0); level_snapshot=0; learn_capture(-1); assert(records==1 && phase==1);
  learn_select(1); learn_capture(-1); assert(records==2 && phase==1);
  restart(); learn_select(0); assert(records==2 && phase==1);
  level_snapshot=1; learn_capture(-1); assert(phase==2);
  level_snapshot=0; learn_capture(-1); assert(phase==0 && candidate_count==1 && candidate_bit==18);
  learn_confirm(); assert(records==5 && confirmed_bit==18);
  learn_reject(); assert(records==6 && confirmed_bit==-1 && rejected_bit==18);
  learn_confirm(); assert(records==7 && confirmed_bit==18 && rejected_bit==-1);
  restart(); learn_select(0); assert(records==7 && phase==0 && candidate_bit==18 && confirmed_bit==18 && rejected_bit==-1);
  learn_select(8); level_snapshot=0; learn_capture(30); level_snapshot=1; learn_capture(45); learn_capture(50);
  assert(records==10 && phase==0 && candidate_count==1 && candidate_bit==18);
  restart(); learn_select(8); assert(records==10 && phase==0 && candidate_bit==18);
  learn_select(1); assert(phase==1); learn_abort(); assert(records==11 && phase==0);
  restart(); learn_select(1); assert(records==11 && phase==0);
  usbpresent=0; learn_export(); learn_poll(); assert(export_status==-1 && !usbexists); usbpresent=1;
  learn_export(); learn_poll(); assert(export_status==2 && usbexists && usbsize>0); usb[usbsize]=0;
  assert(strstr((char *)usb,"schema,sequence,sensor,phase") && strstr((char *)usb,",3,,0,,,18\r\n"));
  assert(strstr((char *)usb,",8,0,30,1,") && strstr((char *)usb,",8,1,45,1,"));
  assert(strstr((char *)usb,"#end,11\r\n"));
  const char *path = getenv("SENSUS_TEST_EXPORT");
  if (path) { FILE *f = fopen(path, "wb"); assert(f && fwrite(usb, 1, usbsize, f) == usbsize); fclose(f); }
  store[12] ^= 1; restart(); assert(damaged_ui==1); size_t old=size; learn_capture(-1); assert(size==old);
  puts("PASS learn: independent phases, restart, comparison, manual selection, USB export, corrupted file");
  return 0;
}
