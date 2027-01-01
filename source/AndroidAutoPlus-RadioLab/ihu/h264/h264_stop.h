#pragma once
__attribute__((noreturn)) void ff_h264_stop(void);      /* h264.c: out of the decoder and back to where it was called */
#define abort ff_h264_stop
