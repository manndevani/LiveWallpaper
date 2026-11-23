/* engine.h - the always-running wallpaper process. */
#pragma once
#include "common.h"

#ifdef __cplusplus
extern "C" {
#endif

void engine_run(BOOL quiet); /* quiet: started at sign-in, never open a window */

/* -screen <id> <engine pid> <paused>: a copy of the engine that shows one
   screen's own wallpaper (engine.c). Started by the engine only. */
#define SCREEN_FLAG L"screen"
int engine_run_screen(const WCHAR *id, DWORD parent, BOOL paused);

#ifdef __cplusplus
}
#endif
