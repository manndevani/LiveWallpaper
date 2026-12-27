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

/* One file of such a resource, only unpacked when it is asked for: "FONTS", the free fonts that come with livewall
   (src\scene\fonts), and "ROOMPS", the programs of the rooms for 3D models (room.c). NULL: there is none of that
   name. The caller frees it. */
BYTE *pack_file(const WCHAR *resource, const WCHAR *name, DWORD *size);

#ifdef __cplusplus
}
#endif
