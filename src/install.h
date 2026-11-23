/* install.h - livewall's own folder, %LOCALAPPDATA%\Programs\livewall.
 *
 * Started from anywhere else (Downloads, a build folder), the engine copies
 * itself there, adds a Start menu entry and an entry in Windows' list of
 * installed apps, and hands over to that copy. So the sign-in task and the
 * screen saver never point into Downloads, and deleting the download
 * doesn't break anything. Everything stays per user: no admin rights. */
#pragma once
#include "common.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Called by the engine before anything else. TRUE when the installed copy
   was started with the same arguments and this process should end. FALSE:
   carry on here (this is the installed copy, or installing failed). */
BOOL install_handover(const WCHAR *args);

/* -uninstall, from Windows' list of installed apps: asks, then stops the
   engine and removes everything but the user's settings and wallpapers. */
int uninstall_run(void);
#define UNINSTALL_FLAG L"uninstall"

#ifdef __cplusplus
}
#endif
