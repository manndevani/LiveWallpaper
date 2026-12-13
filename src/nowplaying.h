/* nowplaying.h - what another app is playing on this PC (title, artist,
 * playing or paused, position, cover), for scenes that show it. Read from
 * Windows' media session, the one the volume flyout shows. Only the web
 * helper uses it, only while such a scene is on screen and [scene] media is
 * on (Settings, off by default). Nothing leaves the process except into the
 * scene's own page. */
#pragma once
#include "common.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Starts watching. Windows reports changes on threads of its own; each one
   is posted to wnd as msg (wParam, lParam opaque) and handled by np_handle on
   the window's thread, which hands send() a script for the page. */
BOOL np_start(HWND wnd, UINT msg, void (*send)(const WCHAR *js));
void np_stop(void);
void np_handle(WPARAM wp, LPARAM lp);

#ifdef __cplusplus
}
#endif
