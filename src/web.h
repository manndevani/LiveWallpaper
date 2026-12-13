/* web.h - web page wallpapers (.html), shown by Microsoft Edge WebView2 in a
 * separate helper process, so the engine stays as small as it is for every
 * other wallpaper. The engine starts `livewall.exe -web <file>` and talks to
 * it with two registered window messages. */
#pragma once
#include "common.h"

#ifdef __cplusplus
extern "C" {
#endif

#define WEB_FLAG L"web"
#define WEB_CLASS APP L"_web"       /* the helper's window, behind the desktop icons */
#define WEB_MSG_CLASS APP L"_webmsg" /* its message-only window: the engine finds it with
                                        FindWindowEx(HWND_MESSAGE, ...) and posts to it */
#define MSG_WEB_PAUSE L"livewall.web.pause"   /* wParam 1 pause, 0 run */
#define MSG_WEB_BRIGHT L"livewall.web.bright" /* wParam brightness, percent */
#define MSG_WEB_PROPS L"livewall.web.props"   /* the user changed the page's own settings (props.h) */

/* Exit codes of the helper. */
#define WEB_EXIT_OK 0
#define WEB_EXIT_NO_RUNTIME 2 /* WebView2 is not installed */
#define WEB_EXIT_FAILED 3     /* it could not start, or the page's process died */

int web_run(const WCHAR *args); /* the helper: "<brightness> <area> <internet> <file>", area "-" or "x,y,w,h[,1]", internet 0 or 1 */

/* -snapshot and -check: shows the page or scene in a window off the screen
   and saves its frame at `at` seconds to out (PNG). Returns an exit code. */
int web_snapshot(const WCHAR *file, const WCHAR *out, double at, UINT width, UINT height);

/* The same for a scene, with more of the player's options added to its
   address (e.g. "clock=<ms since 1970>&ptr=<x>,<y>"), for comparing with
   Wallpaper Engine: livewall -scenetest (main.c). */
int web_snapshot_with(const WCHAR *file, const WCHAR *out, double at, UINT width, UINT height, const WCHAR *options);

/* Is the WebView2 runtime installed? (Settings asks before adding a web page.) */
BOOL web_runtime_present(void);

/* A picture to stand for a web page wallpaper in thumbnails: the
   preview.jpg/png/gif Wallpaper Engine and Lively put next to it. */
BOOL web_preview_image(const WCHAR *html, WCHAR *out);

#ifdef __cplusplus
}
#endif
