/* update.h - telling the user when a new version of livewall is out.
 *
 * The engine never goes online itself: every few hours it starts
 * `livewall.exe -update`, which asks GitHub for the latest release at most
 * once a day and exits. Settings' "Check now" asks at once (update_check). When that release is newer than this build, and the
 * user hasn't been told about it yet, it posts MSG_UPDATE to the engine,
 * which shows one notification from its tray icon. The settings window shows
 * the same news, read from config.ini ([update] latest).
 *
 * Only the version number is read from the answer. Clicking the notice opens
 * UPDATE_PAGE, a fixed address, never one from the download. */
#pragma once
#include "common.h"
#include "version.h"

#ifdef __cplusplus
extern "C" {
#endif

#define UPDATE_FLAG L"update"
#define MSG_UPDATE L"livewall.update" /* registered message: wParam = packed new version */
#define UPDATE_PAGE L"https://github.com/manndevani/LiveWallpaper/releases/latest"

/* major.minor.patch as one number that compares the right way round. */
#define UPDATE_PACK(a, b, c) (((UINT)(a) << 16) | ((UINT)(b) << 8) | (UINT)(c))
#define UPDATE_THIS UPDATE_PACK(LW_VERSION_MAJOR, LW_VERSION_MINOR, LW_VERSION_PATCH)

/* "v0.5.0" or "0.5.0" -> packed; 0 if it isn't a plain version. */
UINT update_parse(const WCHAR *s);

/* The newest version seen by the last check, if newer than this build:
   writes "0.5.0" to out (16) and returns TRUE. Reads config.ini only. */
BOOL update_available(WCHAR *out);

typedef enum { UPDATE_FAILED, UPDATE_LATEST, UPDATE_NEWER } UpdateResult;

/* Asks GitHub now, whatever the time of the last check, and keeps the
   answer in config.ini ([update] checked, latest). Blocks for up to the
   network timeout: call it off the UI thread. */
UpdateResult update_check(void);

/* The user has seen the latest version (Settings showed it): the tray won't
   tell about it again. */
void update_told(void);

/* -update: the check described above. -update open: opens UPDATE_PAGE. */
int update_run(const WCHAR *args);

#ifdef __cplusplus
}
#endif
