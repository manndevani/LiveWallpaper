/* playing.h - what another app is playing (title, artist, playing or paused,
 * position, cover), for scenes that show it: the Linux twin of Windows'
 * nowplaying.h. Read from the players over D-Bus (MPRIS), only while such a
 * scene is on screen and [scene] media is on. Nothing leaves the process
 * except into the scene's own page. */
#pragma once

/* First thing in the program: only this file may reach the session's D-Bus.
   WebKit would tell the desktop that the wallpaper is a music player, so the
   media keys would pause it instead of the user's music. */
void playing_keep_bus(void);

void playing_start(void (*send)(const char *js)); /* send gets a script for the page at every change */
void playing_tell(void);                          /* everything again, for a page that has just started */
void playing_stop(void);
