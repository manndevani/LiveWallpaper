/* crash.h - when livewall stops unexpectedly.
 *
 * Every part of livewall (except the sandboxed decoders, which the engine
 * already copes with) installs crash_watch() first thing. If it then hits a
 * fault, it starts "livewall.exe -crash ..." and waits: that helper, a
 * healthy process, saves a small report and a minidump of the stopped one in
 * %APPDATA%\livewall\crashes, ends it, and starts the wallpaper again if it
 * was the engine (not in a loop). Writing the dump from outside is the safe
 * way: the stopped process's own memory and heap can't be trusted.
 *
 * Nothing is sent anywhere. The engine says once, in a notification, that
 * it stopped; Settings shows it with "Report it", which opens a GitHub issue
 * the user can read and send themselves. [crash] in config.ini holds which
 * report that is (report=) and whether the notification was shown (told=). */
#pragma once

#define CRASH_FLAG L"crash"

#ifdef __cplusplus
extern "C" {
#endif

void crash_watch(const WCHAR *role); /* role: a few words, e.g. L"engine" */
int crash_run(const WCHAR *args);    /* -crash <pid> <tid> <pointers> <role> <seconds running> */

/* The newest report Settings hasn't been told to forget: its file name
   (crash-...txt in crashes\), else FALSE. told: the notification was shown. */
BOOL crash_pending(WCHAR *name, int cap, BOOL *told);
void crash_mark_told(void);
void crash_forget(void);                                  /* "Dismiss" in Settings */
int crash_read_report(const WCHAR *name, WCHAR *out, int cap); /* the text, for "Report it" */

#ifdef __cplusplus
}
#endif
