/* scenefold.h - a scene kept as loose files in its folder, as Wallpaper Engine's
 * editor leaves it (and as its own sample scenes are), handed to the scene
 * helper as one package in memory: the helper can't open files itself. */
#pragma once
#include "common.h"

/* The folder of that project.json as a scene.pkg in memory, which the helper may inherit. NULL: it can't be. */
HANDLE scenefold_pack(const WCHAR *project, UINT64 *size);

/* Changes when one of its files does. */
DWORD scenefold_stamp(const WCHAR *project);
