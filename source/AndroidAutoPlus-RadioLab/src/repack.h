/* repack.c: the category changed by way of an update through QtArbiter */
#pragma once
enum { REPACK_IDLE, REPACK_WORKING, REPACK_HANDED, REPACK_NOT_PACKED, REPACK_REFUSED };
void repack_start(int category);
int repack_state(void);
int repack_build(const wchar_t *app, const wchar_t *zip_path, int category, unsigned *version);   /* app ends in a backslash; 1: done */
