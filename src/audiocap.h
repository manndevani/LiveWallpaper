/* audiocap.h - what this PC is playing, as a spectrum, for scenes that move
 * with sound. Only the web helper uses it, only while such a scene is on
 * screen and [scene] sound is on (Settings, off by default). The sound is
 * read with WASAPI loopback on a thread of its own and never leaves the
 * process. */
#pragma once
#include "common.h"

#ifdef __cplusplus
extern "C" {
#endif

#define AUDIOCAP_VALUES 128 /* 64 bands for the left channel, then 64 for the right */

BOOL audiocap_start(void); /* FALSE if no sound device could be opened */
void audiocap_stop(void);
/* The newest values, if new ones came since the last call. */
BOOL audiocap_read(float out[AUDIOCAP_VALUES]);

#ifdef __cplusplus
}
#endif
