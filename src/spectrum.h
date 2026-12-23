/* spectrum.h - sound samples as 64 bands per channel, for pages and scenes that
 * move with sound. Shared by both systems' capture (src/audiocap.c and
 * linux/sound.c); one stream at a time, from one thread. */
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#define SPECTRUM_VALUES 128 /* 64 bands for the left channel, then 64 for the right */

void spectrum_setup(unsigned rate); /* before the first sample, and for a new device */
/* One sample of each channel. 1 when out has new values. */
int spectrum_feed(float l, float r, float out[SPECTRUM_VALUES]);

#ifdef __cplusplus
}
#endif
