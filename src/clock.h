/* clock.h - the desktop clock: a small window of its own between the
 * wallpaper and the icons, so it works over every kind of wallpaper, also a
 * still picture Windows shows itself, and the wallpaper is never redrawn for
 * it. Only the engine has one, never a -screen copy. */
#pragma once
#include "common.h"
#include "config.h"
#include "clockface.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The settings changed (or were first read): shows, moves or removes it. */
void clock_config(const Config *c);
/* On every poll. msg gets the WM_TIMER for the second hand; seen: somebody
   can see the desktop (not locked, the display is on). */
void clock_poll(HWND msg, BOOL seen);
#define CLOCK_TIMER 5
void clock_timer(HWND msg); /* WM_TIMER CLOCK_TIMER */
void clock_close(void);

/* The clock as it is now for a screen of this size (Settings' picture of it). */
BOOL clock_picture(const Config *c, int sw, int sh, ClockPic *out);

#ifdef __cplusplus
}
#endif
