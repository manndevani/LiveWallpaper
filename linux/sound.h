/* sound.h - what this PC is playing, as a spectrum, for pages and scenes that
 * move with sound: the Linux twin of Windows' audiocap.h. Read from PulseAudio
 * or PipeWire on a thread of its own, only while such a page is on screen and
 * [scene] sound is on; it never leaves the process. */
#pragma once
#include <stdbool.h>
#include "../src/spectrum.h"

bool sound_start(void); /* false: libpulse isn't installed */
void sound_stop(void);
bool sound_read(float out[SPECTRUM_VALUES]); /* the newest values, if new since the last call */
