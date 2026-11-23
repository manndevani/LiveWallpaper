/* screens.h - the monitors, each with an id that stays the same across
 * restarts and resolution changes (the display's device interface path,
 * the same one Windows' IDesktopWallpaper uses). */
#pragma once
#include "common.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SCREEN_MAX 8
#define SCREEN_ID_MAX 160

typedef struct {
    WCHAR id[SCREEN_ID_MAX];
    RECT rc;      /* in screen coordinates (the virtual desktop) */
    BOOL primary;
} Screen;

/* The monitors, left to right (then top to bottom). Returns the count.
   Test builds with LW_TEST_SCREENS split the primary monitor into a left
   and a right half, so two screens can be tried on one. */
int screens_list(Screen *out, int max);

/* The rectangle of the screen with this id; FALSE if it isn't connected. */
BOOL screens_find(const WCHAR *id, RECT *rc);

#ifdef __cplusplus
}
#endif
