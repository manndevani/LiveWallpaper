/* scenepack.h - livewall's own scene files (src\native\base.pkg) and the random
 * pictures (src\scene\base_random.bin), kept in livewall.exe as one compressed
 * resource (tools\pack.c, build.bat). Only the scene helper unpacks them. */
#pragma once
#include "common.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Both in memory. mem_free(all) when the scene has loaded. */
typedef struct {
    BYTE *all;
    const BYTE *base, *random;
    DWORD base_size, random_size;
} SceneBase;
BOOL scene_base_open(SceneBase *b);

/* One of the free fonts that come with livewall (src\scene\fonts), a resource of their own, so that only a scene that
   asks for one unpacks them. NULL: there is none of that name. The caller frees it. */
BYTE *scene_font(const WCHAR *name, DWORD *size);

#ifdef __cplusplus
}
#endif
