/* desktop.h - finding the spot behind the desktop icons, and checking
 * whether anybody can see it. */
#pragma once
#include "common.h"

/* Asks Explorer to split the wallpaper from the icon layer and returns the
   window to parent ours to. *icons is set to the icon layer when it is a
   sibling we must stay directly below (Windows 11 24H2+), else NULL. */
HWND desktop_host(HWND *icons);

/* TRUE when other windows cover every pixel of every monitor. */
BOOL desktop_covered(HWND self);

/* TRUE when the screen point is over the desktop, not an app window. */
BOOL desktop_under(POINT pt);

/* TRUE when other windows cover every pixel of area (screen coordinates);
   area NULL: every monitor. */
BOOL desktop_covered_area(HWND self, const RECT *area);

/* area (screen coordinates, or NULL for the whole desktop) in the host
   window's client coordinates. */
void desktop_area_in(HWND host, const RECT *area, RECT *out);

/* Keeps self in livewall's place right under the icon layer (24H2+): the
   windows that show one screen first, then the one for the whole desktop,
   which a one-screen window must stay above. Call after attaching and on
   every check; it does nothing while the order is right. */
void desktop_keep_order(HWND self, HWND icons, BOOL one_screen);

/* The clock's window (clock.h) goes above those, right under the icons. */
#define CLOCK_CLASS APP L"_clock"
void desktop_clock_order(HWND self, HWND icons);
