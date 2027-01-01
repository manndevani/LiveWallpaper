/* common.h - shared by every module (C and C++). */
#pragma once
#ifndef _WIN32
#include "plain.h"
#else

#define WIN32_LEAN_AND_MEAN
#ifndef COBJMACROS
#define COBJMACROS
#endif
#include <windows.h>

#define APP L"livewall"
#ifdef LW_TEST_SCREENS /* a test copy runs beside the real engine and settings window */
#define ENGINE_CLASS APP L"_engine_test"
#define ENGINE_MUTEX L"Local\\livewall.engine_test"
#define SETTINGS_CLASS APP L"_settings_test"
#elif defined(LW_TEST_INSTALL) /* an install test updates its own copy, not the user's */
#define ENGINE_CLASS APP L"_engine_itest"
#define ENGINE_MUTEX L"Local\\livewall.engine_itest"
#define SETTINGS_CLASS APP L"_settings_itest"
#else
#define ENGINE_CLASS APP L"_engine"     /* hidden window of the wallpaper engine */
#define ENGINE_MUTEX L"Local\\livewall.engine" /* one engine per sign-in */
#define SETTINGS_CLASS APP L"_settings" /* the settings window */
#endif
#define MSG_RELOAD L"livewall.reload"   /* registered message: config.ini changed */
#define MSG_STATUS L"livewall.status"   /* registered message: returns packed status */
#define MSG_PAUSE L"livewall.pause"     /* registered message: wParam 0 resume, 1 pause, 2 toggle */
/* STARTUPINFO.dwFlags for a process livewall starts on its own (helpers, the
   copy for each screen, background checks). Without it Windows shows the
   "starting" cursor next to the mouse for up to a few seconds each time, for
   example on every video change (GitHub issue #2). */
#define QUIET_START STARTF_FORCEOFFFEEDBACK

#ifdef __cplusplus
#define RELEASE(p) do { if (p) { (p)->Release(); (p) = NULL; } } while (0)
extern "C" {
#else
#define RELEASE(p) do { if (p) { (p)->lpVtbl->Release(p); (p) = NULL; } } while (0)
#endif

typedef enum {
    ST_NOT_RUNNING = 0, /* also what a failed query returns */
    ST_RUNNING,
    ST_WAITING,         /* desktop not ready yet (early in boot, Explorer restarting) */
    ST_PAUSED,          /* paused by the user */
    ST_LOCKED,
    ST_DISPLAY_OFF,
    ST_BATTERY,
    ST_COVERED,
    ST_ERROR,           /* the chosen file failed; a built-in is shown instead */
    ST_STILL,           /* a still image: drawn once, nothing to animate */
    ST_APP,             /* one of the user's "pause for apps" is the window in front */
    ST_DRAWN,           /* livewall drew it once and nothing in it moves (a 3D model) */
} EngineStatus;

void *mem_alloc(SIZE_T n); /* zeroed */
void mem_free(void *p);

int str_len(const WCHAR *s);
void str_copy(WCHAR *dst, const WCHAR *src, int cap);
void str_cat(WCHAR *dst, const WCHAR *src, int cap);
BOOL str_ieq(const WCHAR *a, const WCHAR *b);
BOOL str_starts(const WCHAR *s, const WCHAR *prefix);
UINT64 parse_u64(const WCHAR **s); /* the next number, and past it (what a helper is started with) */
const WCHAR *path_file(const WCHAR *path);
const WCHAR *path_ext(const WCHAR *path); /* includes the dot, "" if none */

void app_dir(WCHAR *out); /* %APPDATA%\livewall, created if missing */
void config_path(WCHAR *out); /* config.ini there */
BOOL is_file(const WCHAR *path);
BOOL is_dir(const WCHAR *path);
int hex_digit(char c); /* 0..15, or -1 */
static __inline float clampf(float x, float a, float b) { return x < a ? a : x > b ? b : x; }

/* Starts a program. cmd: its whole command line; exe may be NULL (then cmd names it); startup: STARTUPINFO.dwFlags,
   such as QUIET_START; create: CREATE_NO_WINDOW and the like. process may be NULL; else the caller closes it. */
BOOL start_process(const WCHAR *exe, WCHAR *cmd, DWORD startup, DWORD create, HANDLE *process);
/* Hands the memory this process no longer touches back to Windows; what is needed again pages back in. */
void memory_back(void);

void log_line(const WCHAR *fmt, ...);
void log_text(const char *text, int len);
/* Reads a whole file of at most max bytes, with a 0 after it. The caller frees *text. */
BOOL file_read(const WCHAR *path, DWORD max, char **text, int *len);

HICON make_app_icon(int size);
void allow_dark_menus(void); /* popup menus follow the system dark mode */

#ifdef __cplusplus
}
#endif
#endif /* _WIN32 */
