/* voice.h - one sound out of the PC's speakers: a scene's sound layer (noise.c) or a video's own sound. One file per
 * system plays it: voice_mf.c on Windows (Media Foundation and WASAPI), voice_mpv.c on Linux (libmpv). */
#pragma once
#include "native.h"

typedef struct Voice Voice;

/* The file's bytes must stay until it is closed. ext: ".mp3". loop: over and over. speed: 1 as it is; the pitch goes with
 * it. It waits for voice_play. NULL: no memory; a file that can't be played ends at once. */
Voice *voice_open(Bytes file, const char *ext, int loop, double speed);
void voice_play(Voice *v, int on);        /* it goes on where it stood */
void voice_volume(Voice *v, float volume); /* 0 to 1 */
void voice_speed(Voice *v, double speed);
void voice_seek(Voice *v, double t);      /* seconds; an ended one plays again */
int voice_ended(Voice *v);                /* played to its end, or it can't be played */
void voice_close(Voice *v);

#ifdef __linux__
int voice_out(int fd); /* given by the program around it: hands this end of a pipe to the engine */
#endif
