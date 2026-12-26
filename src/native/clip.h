/* clip.h - a video inside a scene: a texture whose file is a whole MP4. One file per system plays it:
 * clip_mf.c on Windows (Media Foundation), clip_mpv.c on Linux (libmpv). */
#pragma once
#include "gfx.h"

typedef struct Clip Clip;
typedef struct Clips Clips; /* what a scene's videos share, made with the first */

/* The video's bytes must stay until it is closed. tex: its picture, w by h, which clip_close drops. NULL: it can't be played. */
Clip *clip_open(Clips **all, Gfx *g, Bytes mp4, GfxTex **tex, uint32_t *w, uint32_t *h, double *length);
/* Its picture becomes the frame of t seconds. rate: how fast it is playing now, 0 when it stands still. exact: wait for
 * that very frame, where the system would rather keep its own time. 0: it stopped working. */
int clip_show(Clip *c, double t, double rate, int exact);
void clips_rest(Clips *all, int every); /* those not shown since the last call need not go on, or every one of them */
void clip_close(Clip *c);
void clips_close(Clips *all);
