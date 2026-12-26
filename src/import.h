/* import.h - wallpapers made for other apps: Wallpaper Engine (project.json)
 * and Lively Wallpaper (LivelyInfo.json), as a folder or a .zip, .rar or .7z of one.
 * Only the kinds livewall can show are taken: their video, GIF, picture or
 * web page file is added to the library as an ordinary file. Used by the
 * settings window only; the engine never sees these packages. */
#pragma once
#include "common.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    IMPORT_NONE,        /* not a package: treat the path as an ordinary file */
    IMPORT_OK,          /* out holds the file to add */
    IMPORT_UNSUPPORTED, /* a package of a kind livewall can't show; why says which */
    IMPORT_BROKEN,      /* a package, but its description or file is missing; why says so */
} ImportResult;

/* path: a package folder, its project.json / LivelyInfo.json, or a .zip,
   .rar or .7z of either (unpacked to %APPDATA%\livewall\imported). out: MAX_PATH. */
ImportResult import_resolve(const WCHAR *path, WCHAR *out, WCHAR *why, int whymax);

/* The title of the package a library file came from ("title" in
   project.json, "Title" in LivelyInfo.json), found in the file's folder or
   up to two above it, and only if that package names this very file.
   FALSE for an ordinary file. Reads small files: callers should cache. */
BOOL import_title(const WCHAR *file, WCHAR *out, int cap);

/* The Workshop number of a Wallpaper Engine package ("workshopid" in its
   project.json; else the folder's name when it is all digits, as Steam names
   them). FALSE when it has none (made by hand, or not from the Workshop). */
BOOL import_workshop_id(const WCHAR *project_json, WCHAR *out, int cap);

/* What a scene (its project.json) has in it, from its scene file: a script that
   shows what another app is playing, and sounds of its own. Callers should cache. */
enum { SCENE_HAS_SONG = 1, SCENE_HAS_SOUND = 2 };
int import_scene_has(const WCHAR *project_json);

/* Steam's folders of subscribed Wallpaper Engine items: one for each drive Steam
   keeps games on that has any. out: cap folders of MAX_PATH. Returns how many. */
int import_workshop_dirs(WCHAR (*out)[MAX_PATH], int cap);
/* The first of them, if there is one. */
BOOL import_workshop_dir(WCHAR *out);
/* The fonts of the Wallpaper Engine that is installed here (MAX_PATH). FALSE: it isn't. */
BOOL import_engine_fonts(WCHAR *out);

#ifdef __cplusplus
}
#endif
