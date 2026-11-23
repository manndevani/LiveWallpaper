/* deskwall.h - Windows' own desktop wallpaper (the one Windows draws itself).
 *
 * livewall changes it in two cases: a still picture is handed to Windows
 * (still.c), and a frame of a live wallpaper is set so the desktop already
 * looks right at sign-in, before the engine starts (-bootstill). The first
 * time either happens, the user's own background is saved in config.ini
 * ([desktop]), and it is put back when they stop using livewall. */
#pragma once
#include "common.h"
#include <shobjidl.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Sets path as the wallpaper on every monitor. Saves the user's background
   first if Windows isn't showing what livewall set last. COM must be up. */
HRESULT deskwall_set(const WCHAR *path, DESKTOP_WALLPAPER_POSITION pos);
/* Puts the saved background back, if Windows still shows livewall's
   picture (a background the user chose since then is left alone). */
void deskwall_restore(void);
BOOL deskwall_ours(void);      /* Windows shows the picture livewall set last */
BOOL deskwall_changed(void);   /* livewall has set a picture that isn't put back yet */
BOOL deskwall_spotlight(void); /* the background is Windows Spotlight (can't be saved) */
void deskwall_ini(WCHAR *path); /* config.ini */

#ifdef __cplusplus
}
#endif
