/* wefind.h - where the user's copy of Wallpaper Engine is. Scenes lean on
 * files that ship with it (its "assets" folder: the basic shaders, the
 * common*.h files, a few textures), and livewall reads them from there at run
 * time; nothing of it is copied (docs/SCENES.md). */
#pragma once
#include "common.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Wallpaper Engine's assets folder ("...\wallpaper_engine\assets"), checked to
   hold shaders\common.h. FALSE if it isn't installed. Looked up once. */
BOOL we_assets_dir(WCHAR *out);

#ifdef __cplusplus
}
#endif
