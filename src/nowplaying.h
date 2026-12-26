/* nowplaying.h - what another app is playing on this PC (title, artist,
 * playing or paused, position, cover), for scenes that show it. Read from
 * Windows' media session, the one the volume flyout shows. The web helper uses it for
 * its page and the engine for the scene helper (src_scene.c), only while such
 * a scene is on screen and [scene] media is on (Settings, off by default).
 * Nothing goes anywhere but into the scene. */
#pragma once
#include "common.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Each change, as an object for the scene player's livewallMedia (src/scene/scripts.js), {"kind": ...}. The kinds
   are in the order of SONG_* in src/native/scene.h. */
enum { NOW_STATUS, NOW_PLAYBACK, NOW_PROPERTIES, NOW_TIMELINE, NOW_KINDS };
#define NOW_LETTERS 8192 /* the longest, with its 0 */
typedef void (*NowSend)(int kind, const WCHAR *json);
typedef void (*NowCover)(const BYTE *file, DWORD n); /* the song's cover, a picture file; n 0: it has none */

/* Starts watching. Windows reports changes on threads of its own; each one
   is posted to wnd as msg (wParam, lParam opaque) and handled by np_handle on
   the window's thread, which calls send and cover. */
BOOL np_start(HWND wnd, UINT msg, NowSend send, NowCover cover);
void np_stop(void);
void np_handle(WPARAM wp, LPARAM lp);

#ifdef __cplusplus
}
#endif
