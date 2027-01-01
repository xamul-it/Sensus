/* cluster.h - the phone's own map on the display in front of the driver: a second video beside the main one.
 *
 *   core (a second video service, display type cluster) -> cluster.c: queue and thread -> clusterdec.c: H.264 in software
 *   -> clusterout.c: the driver display
 *
 * The main picture must never wait for any of this. Whatever fails here is logged and leaves the main picture, the sound and
 * the car's own driver display as they were. */
#pragma once
#include "unit.h"

enum { CLUSTER_W = 640, CLUSTER_H = 480 };              /* the driver display's surface on an IHU 3.0 */

/* cluster.c: called by session.c. None of them waits */
void cluster_start(int width, int height, int crop_x, int crop_y, int crop_w, int crop_h);
void cluster_push(const u8 *p, u32 n, u32 ts, int config);
void cluster_stop(void);
void cluster_end(int ms);                              /* stop, and wait at most that long until the driver display has been given back */

int  cluster_turn(void);                               /* puts the next turn into strip.c, for the thread that draws the map: map.c's on a 3.2. 1: there is one */

/* clusterdec.c: one thread uses it: cluster.c's on an IHU 3.0, map.c's on the others */
int  clusterdec_open(void);                             /* 1 = ready */
int  clusterdec_push(const u8 *p, u32 n, cluster_picture *out);     /* start codes in front. 1 = a picture, valid until the next call; 0 = none yet; -1 = broken: needs a key frame */
void clusterdec_close(void);

/* clusterout.c: one thread uses it, the same one from open to close */
int  clusterout_open(void);                             /* 1 = the surface is ours; nothing is shown yet */
int  clusterout_draw(const cluster_picture *p, int crop_x, int crop_y, int crop_w, int crop_h);     /* scales the part to the display. 1 = shown, 0 = this unit cannot */
void clusterout_close(void);                            /* the driver display is the car's again */
/* care, as video_check and video_dare: after a run that ended while the display was new to it, open says 0 until the user asks */
void clusterout_check(void);                            /* at the start; open does it too */
int  clusterout_held(void);                             /* 1 = left alone for that reason */
void clusterout_dare(void);                             /* the user wants it all the same; from any thread */
