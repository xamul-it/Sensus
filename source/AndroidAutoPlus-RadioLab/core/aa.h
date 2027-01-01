/* aa.h - the head unit's side of Android Auto: messages, encryption and channels, without anything of the car or of Windows.
 *
 * Nothing here blocks and nothing is locked: the caller holds one lock around every call. The functions of aa_host are
 * called with that lock held, so they only take over what they are given and return. */
#pragma once
#include "util.h"
#ifdef __cplusplus
extern "C" {
#endif

enum { AA_ERROR, AA_INFO, AA_DETAIL };                 /* how much a line of the log matters */
enum aa_stage { AA_IDLE, AA_VERSION, AA_TLS, AA_AUTH, AA_DISCOVERY, AA_CHANNELS, AA_RUNNING, AA_ENDED, AA_FAILED };
enum { AA_MEDIA, AA_GUIDANCE, AA_SPEECH, AA_STREAMS }; /* the sounds from the phone: 48 kHz stereo, then twice 16 kHz mono */

enum aa_event {
  AA_EV_STAGE,                                         /* a: aa_stage, text: why, for ENDED and FAILED */
  AA_EV_PHONE,                                         /* text: the phone's name */
  AA_EV_VIDEO,                                         /* a: 1 the video starts, 0 it stops */
  AA_EV_VIDEO_FOCUS,                                   /* a: 1 the phone wants the screen, 0 the user leaves Android Auto */
  AA_EV_AUDIO,                                         /* a: stream, b: 1 starts, 0 stops */
  AA_EV_AUDIO_FOCUS,                                   /* a: 1 gain, 2 for a moment, 3 for a moment and others may go on softly, 4 release */
  AA_EV_MIC,                                           /* a: 1 open, 0 close */
  AA_EV_TURN,                                          /* a: aa_sign, b: 1 the phone guides, 0 it does not, text: what to do, or the street */
  AA_EV_DISTANCE,                                      /* text: how far it is to there, "350 m" */
  AA_EV_SONG,                                          /* a: 0 the title, 1 who plays it, 2 the album, text */
  AA_EV_PLAYING,                                       /* a: 1 it plays, 0 it does not */
  AA_EV_MAP,                                           /* a: 1 the small map starts, 0 it stops */
  AA_EV_LANES                                          /* text: the lanes before the next turn, from the left, a space between them. Of a lane each arrow, 1 to 9 (LaneShape:
                                                          straight, then left and right of slight, normal, sharp, U-turn; 0 unknown), and 'A' + this if it is one to take: "4 B1 B".
                                                          "": none. Only when it changes; an AA_EV_TURN with b 0 ends them too. */
};
enum aa_sign { AA_SIGN_NONE, AA_SIGN_STRAIGHT, AA_SIGN_LEFT, AA_SIGN_RIGHT, AA_SIGN_SLIGHT_LEFT, AA_SIGN_SLIGHT_RIGHT, AA_SIGN_SHARP_LEFT, AA_SIGN_SHARP_RIGHT,
               AA_SIGN_U_LEFT, AA_SIGN_U_RIGHT, AA_SIGN_FORK_LEFT, AA_SIGN_FORK_RIGHT, AA_SIGN_MERGE, AA_SIGN_ROUND_LEFT, AA_SIGN_ROUND_RIGHT, AA_SIGN_FERRY,
               AA_SIGN_THERE, AA_SIGNS };

typedef struct {
  void *ctx;
  void (*log)(void *ctx, int level, const char *text);
  void (*event)(void *ctx, int event, int a, int b, const char *text);
  void (*video)(void *ctx, const u8 *p, u32 n, u32 ts_ms, int config);  /* a part of the H.264 stream, one picture each; aa_video_done follows */
  void (*audio)(void *ctx, int stream, const u8 *p, u32 n);
  void (*wake)(void *ctx);                             /* aa_next_out has something */
  u32 (*ms)(void *ctx);
  void (*cover)(void *ctx, const u8 *p, u32 n);        /* the song's picture as a file, PNG or JPEG; n 0: it has none. After AA_EV_SONG. */
  void (*map)(void *ctx, const u8 *p, u32 n, int config);               /* as video, of the small map; aa_map_done follows */
} aa_host;

typedef struct {
  int width, height;                                   /* of the picture the phone sends: 800x480, 1280x720 or 1920x1080 */
  int fps;                                             /* 30 or 60 */
  int margin_w, margin_h;                              /* how much of it is left empty, both sides together */
  int dpi;
  int touch_w, touch_h;                                /* aa_touch counts in these */
  int unacked;                                         /* pictures the phone may send ahead */
  int right_hand_drive;
  int mic;                                             /* 1: offer the microphone */
  int hide_clock;
  int map_dpi;                                         /* 0: no second picture for a driver display is offered. Else AA_MAP_W x AA_MAP_H, of which the middle is used */
  int map_w;                                           /* how much of its width: AA_MAP_H for a square, AA_MAP_LIVE_W for the whole plane of a 12.3-inch display */
  int map_beside;                                       /* 1: it runs beside the big picture, from the start and during a call too, told to the phone as it was seen to work on an IHU 3.0 */
  int map_ahead;                                        /* so many of its pictures may be on their way unanswered; 0: one */
  int map_edge_x, map_edge_top, map_edge_y;            /* what is covered on it at each side, above and below: the map goes there, signs and text do not */
  int silence;                                         /* ms without a word from the phone, nor an answer to a ping, until it is given up */
  char bluetooth[20];                                  /* the car's address, "" to leave calls to the car's own Bluetooth */
  int protocol;                                        /* 1 to 7: version 1.x is asked for; from 10 on both numbers, 43 is 4.3. From there on the phone leaves its card with the next turn out of the map */
  char name[40], version[24];
  u8 seed[32];                                         /* random */
} aa_config;

#define AA_MAP_W 800
#define AA_MAP_H 480
#define AA_MAP_LIVE_W 640

typedef struct { int id, x, y; } aa_point;
enum { AA_DOWN = 0, AA_UP = 1, AA_MOVE = 2, AA_DOWN_MORE = 5, AA_UP_ONE = 6 };
enum { AA_KEY_HOME = 3, AA_KEY_BACK = 4, AA_KEY_CALL_END = 6, AA_KEY_SEARCH = 84, AA_KEY_PLAY_PAUSE = 85, AA_KEY_NEXT = 87, AA_KEY_PREVIOUS = 88, AA_KEY_PLAY = 126, AA_KEY_PAUSE = 127, AA_KEY_ASSIST = 219 };
enum { AA_FOCUS_GAIN = 1, AA_FOCUS_GAIN_TRANSIENT = 2, AA_FOCUS_LOSS = 3, AA_FOCUS_LOSS_DUCK = 4, AA_FOCUS_LOSS_TRANSIENT = 5, AA_FOCUS_GUIDANCE = 7 };
enum { AA_DRIVE_FREE = 0, AA_DRIVE_RESTRICTED = 1 | 2 | 8 | 16 };       /* no moving pictures, typing or settings, short messages; the voice stays */

typedef struct aa aa;
aa *aa_new(const aa_host *host, void *(*alloc)(size_t), void (*release)(void *));   /* alloc: zeroed */
/* the certificate and key as PEM; returns 0, or -1 with a line in the log */
int aa_identity(aa *s, const u8 *cert, u32 cert_n, const u8 *key, u32 key_n);
void aa_start(aa *s, const aa_config *c);              /* the cable is there: greet the phone */
void aa_feed(aa *s, const u8 *p, u32 n);               /* what the phone sent */
int aa_next_out(aa *s, u8 *out, int cap);              /* one frame for the phone (at most AA_FRAME_OUT), 0: none */
#define AA_FRAME_OUT 0x4000                            /* the most the unit's USB driver takes at once */
void aa_tick(aa *s);                                   /* a few times a second */
void aa_bye(aa *s);                                    /* says goodbye; the phone's answer ends it */
void aa_drop(aa *s, const char *why);                  /* the cable is gone */
int aa_stage_of(const aa *s);

void aa_touch(aa *s, int action, int index, const aa_point *p, int n);
void aa_key(aa *s, int code, int down);
int aa_voice(aa *s);                                   /* starts the assistant, as the voice button held in a car: 1 asked, -1 it listens already, 0 no phone */
void aa_video_focus(aa *s, int ours);                  /* 1: show us, 0: the screen is another's */
void aa_layout(aa *s, int below);                      /* so many lines at the bottom of what is shown are hidden from now on: the phone is asked to do without them */
void aa_video_done(aa *s, int frames);                 /* so many have been decoded */
void aa_map(aa *s, int on);                            /* 0: the phone stops drawing it; it is on after aa_start */
void aa_map_again(aa *s);                              /* asks for a whole picture */
void aa_map_done(aa *s, int frames);
void aa_audio_focus(aa *s, int state, int by_itself);  /* AA_FOCUS_..., by_itself: not the answer to a wish of the phone */
void aa_driving(aa *s, int bits);
void aa_night(aa *s, int night);
void aa_mic(aa *s, const short *pcm, int samples);
typedef struct { u32 in_bytes, out_bytes, in_frames, video_frames, video_bytes, audio_bytes[AA_STREAMS], mic_bytes, mic_left_out, touches, ping_ms, queued, foreign; } aa_counts;      /* foreign: signs, before TLS is up, that another program reads or writes as well */
void aa_get_counts(const aa *s, aa_counts *c);
#ifdef __cplusplus
}
#endif
