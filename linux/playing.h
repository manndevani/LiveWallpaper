/* playing.h - what another app is playing (title, artist, playing or paused,
 * position, cover), for scenes that show it: the Linux twin of Windows'
 * nowplaying.h. Read from the players over D-Bus (MPRIS), only while such a
 * scene is on screen and [scene] media is on: by livewall-web for its page,
 * and by livewall-playing (songhelp.c) for the scene player in C. Nothing goes
 * anywhere but into the scene. */
#pragma once
#include <stddef.h>

/* First thing in the program: only this file may reach the session's D-Bus.
   WebKit would tell the desktop that the wallpaper is a music player, so the
   media keys would pause it instead of the user's music. */
void playing_keep_bus(void);

/* Each change, as an object for the scene player's livewallMedia (../src/scene/scripts.js), {"kind": ...}. The kinds
   are in the order of SONG_* in ../src/native/scene.h. */
enum { NOW_STATUS, NOW_PLAYBACK, NOW_PROPERTIES, NOW_TIMELINE, NOW_COVER, NOW_KINDS };
typedef void (*NowSend)(int kind, const char *json);
typedef void (*NowCover)(const unsigned char *file, size_t n); /* the song's cover, a picture file; n 0: it has none */

void playing_start(NowSend send, NowCover cover);
void playing_tell(void);                          /* everything again, for a page that has just started */
void playing_stop(void);
