/* scenepack.h - the scene player's files (src\scene), kept in livewall.exe as
 * one compressed resource (tools\pack.c, build.bat). Only the web helper
 * unpacks them, when it shows a scene (web.c); the engine never does. */
#pragma once
#include "common.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Writes the player's files into <data>\player (data: livewall's folder in
   %LOCALAPPDATA%), leaving files that are already the same alone, and fills
   out with that folder. FALSE if they couldn't be written. */
BOOL scene_player_unpack(const WCHAR *data, WCHAR *out);

#ifdef __cplusplus
}
#endif
