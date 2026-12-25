/* main.c - livewall entry point. One small executable, three roles:
 *
 *   livewall.exe                 the wallpaper engine (tray icon, always running)
 *   livewall.exe -startup        the engine, started at sign-in: never opens a window
 *   livewall.exe -settings       the settings window (separate, short-lived)
 *   livewall.exe -add            settings window, straight to "add files"
 *   livewall.exe -quit           stop the running engine
 *   livewall.exe -put-back-grace put back Windows' grace period (engine, on Exit)
 *   livewall.exe -snapshot <id> <out.png> [seconds]   render one frame to a PNG
 *   livewall.exe -scenetest <project.json> <out.png> <width> <height> <seconds> [player options]
 *                                the scene player's own frame, for comparing with Wallpaper Engine (tools/scenetest)
 *   livewall.exe -check <file> <out.png>   the gallery's safety check (preview.c)
 *   livewall.exe -bootstill      draw the sign-in picture (started by the engine, preview.c)
 *   livewall.exe -decode ...     the sandboxed video helper, started by livewall itself (decoder.c)
 *   livewall.exe -picture ...    the sandboxed picture and GIF helper, started by livewall itself (picdec.c)
 *   livewall.exe -scene ...      the sandboxed scene player, started by livewall itself (scenehelp.c)
 *   livewall.exe -model ...      the sandboxed 3D model helper, started by livewall itself (glbdec.c)
 *   livewall.exe -web <b> <area> <file> the web page helper, started by livewall itself (web.c)
 *   livewall.exe -screen <id> <pid> <paused>  one screen's own wallpaper, started by the engine (engine.c)
 *   livewall.exe -crash ...      save a report on a part that stopped unexpectedly (crash.c)
 *   livewall.exe -uninstall     remove livewall (from the list of installed apps, install.c)
 *   livewall.exe -update [open]  look for a new version (started by the engine), or open its page
 *   livewall.scr /s, /p <hwnd>, /c   the screen saver (see saver.c)
 *
 * Plain C, no C runtime: see util.c. */
#include "common.h"
#include "ipc.h"
#include "engine.h"
#include "settings.h"
#include "preview.h"
#include "autostart.h"
#include "lock.h"
#include "decoder.h"
#include "web.h"
#include "update.h"
#include "install.h"
#include "picdec.h"
#include "model.h"
#include "scenehelp.h"
#include "crash.h"
#include <objbase.h> /* CoInitializeEx, for -scenetest */

/* Copies the next (optionally quoted) argument into out; returns the rest. */
static const WCHAR *next_arg(const WCHAR *s, WCHAR *out, int cap)
{
    int n = 0;
    while (*s == ' ' || *s == '\t')
        s++;
    if (*s == '"') {
        for (s++; *s && *s != '"'; s++)
            if (n < cap - 1)
                out[n++] = *s;
        if (*s)
            s++;
    } else {
        for (; *s && *s != ' ' && *s != '\t'; s++)
            if (n < cap - 1)
                out[n++] = *s;
    }
    out[n] = 0;
    return s;
}

static BOOL is_flag(const WCHAR *arg, const WCHAR *name)
{
    if (*arg != '-' && *arg != '/')
        return FALSE;
    return str_ieq(arg + 1, name);
}

/* Screen saver arguments: /s, /p <hwnd>, /p:<hwnd>, /c, /c:<hwnd>. */
static BOOL is_saver_flag(const WCHAR *arg)
{
    WCHAR c = arg[1] | 0x20;
    return (arg[0] == '/' || arg[0] == '-') && (c == 's' || c == 'p' || c == 'c') && (arg[2] == 0 || arg[2] == ':');
}

/* Started as livewall.scr: Windows runs a screen saver with no arguments to
   configure it. */
static BOOL started_as_scr(void)
{
    WCHAR exe[MAX_PATH];
    return GetModuleFileNameW(NULL, exe, MAX_PATH) && str_ieq(path_ext(exe), L".scr");
}

static double parse_seconds(const WCHAR *s)
{
    double v = 0, scale = 0;
    for (; *s; s++) {
        if (*s >= '0' && *s <= '9') {
            if (scale) {
                v += (*s - '0') * scale;
                scale /= 10;
            } else {
                v = v * 10 + (*s - '0');
            }
        } else if (*s == '.') {
            scale = 0.1;
        }
    }
    return v;
}

void __stdcall entry(void)
{
    static WCHAR arg[MAX_PATH], id[MAX_PATH], out[MAX_PATH], secs[32];
    const WCHAR *rest = next_arg(GetCommandLineW(), arg, MAX_PATH); /* skip the exe */
    int code = 0;

    /* DLLs loaded by name from here on come from System32 only, never from
       livewall's own folder (the linked ones already are: see build.bat).
       Components that load by full path, such as codecs, are unaffected. */
    SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    rest = next_arg(rest, arg, MAX_PATH);

    /* Every part but the sandboxed decoders (the engine copes when one
       stops) and the crash helper itself: a fault is saved as a report. */
    if (!is_flag(arg, DECODE_FLAG) && !is_flag(arg, PICTURE_FLAG) && !is_flag(arg, MODEL_FLAG) &&
        !is_flag(arg, SCENE_FLAG) && !is_flag(arg, CRASH_FLAG))
        crash_watch(is_flag(arg, WEB_FLAG)                                  ? L"web"
                    : is_flag(arg, SCREEN_FLAG)                             ? L"screen"
                    : is_flag(arg, UPDATE_FLAG)                             ? L"update"
                    : is_flag(arg, L"settings") || is_flag(arg, L"add")     ? L"settings"
                    : is_saver_flag(arg) || (!arg[0] && started_as_scr())   ? L"saver"
                    : !arg[0] || is_flag(arg, AUTOSTART_FLAG)               ? L"engine"
                    : arg[0] == '-' || arg[0] == '/'                        ? arg + 1
                                                                            : L"engine");

    if (is_flag(arg, CRASH_FLAG)) {
        code = crash_run(rest);
    } else if (is_flag(arg, DECODE_FLAG)) {
        code = decoder_run(rest); /* first: the sandboxed helper does nothing else */
    } else if (is_flag(arg, PICTURE_FLAG)) {
        code = picdec_run(rest); /* the sandboxed picture helper, likewise */
    } else if (is_flag(arg, MODEL_FLAG)) {
        code = glbdec_run(rest); /* and the 3D model helper */
    } else if (is_flag(arg, SCENE_FLAG)) {
        code = scenehelp_run(rest); /* and the scene player in C */
    } else if (is_flag(arg, WEB_FLAG)) {
        code = web_run(rest);
    } else if (is_flag(arg, SCREEN_FLAG)) {
        DWORD pid = 0;
        const WCHAR *p;
        rest = next_arg(rest, id, MAX_PATH);
        rest = next_arg(rest, secs, 32);
        for (p = secs; *p >= '0' && *p <= '9'; p++)
            pid = pid * 10 + (*p - '0');
        next_arg(rest, secs, 32);
        code = engine_run_screen(id, pid, secs[0] == '1');
    } else if (is_flag(arg, UPDATE_FLAG)) {
        code = update_run(rest);
    } else if (is_flag(arg, UNINSTALL_FLAG)) {
        code = uninstall_run();
    } else if (is_flag(arg, L"quit")) {
        engine_stop(FALSE);
    } else if (is_flag(arg, L"settings")) {
        settings_run(SETTINGS_MAIN);
    } else if (is_flag(arg, L"add")) {
        settings_run(SETTINGS_ADD);
    } else if (is_flag(arg, L"check")) {
        rest = next_arg(rest, id, MAX_PATH);
        next_arg(rest, out, MAX_PATH);
        code = check_run(id, out);
    } else if (is_flag(arg, L"bootstill")) {
        code = bootstill_run();
    } else if (is_flag(arg, GRACE_RESTORE_FLAG)) {
        grace_restore_run();
    } else if (is_flag(arg, L"scenetest")) {
        static WCHAR size_w[16], size_h[16], options[1024];
        rest = next_arg(rest, id, MAX_PATH);
        rest = next_arg(rest, out, MAX_PATH);
        rest = next_arg(rest, size_w, 16);
        rest = next_arg(rest, size_h, 16);
        rest = next_arg(rest, secs, 32);
        next_arg(rest, options, 1024);
        CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
        code = web_snapshot_with(id, out, parse_seconds(secs), (UINT)parse_seconds(size_w), (UINT)parse_seconds(size_h),
                                 options);
    } else if (is_flag(arg, L"snapshot")) {
        rest = next_arg(rest, id, MAX_PATH);
        rest = next_arg(rest, out, MAX_PATH);
        next_arg(rest, secs, 32);
        code = snapshot_run(id, out, secs[0] ? parse_seconds(secs) : 8.0);
    } else if (is_saver_flag(arg) || (!arg[0] && started_as_scr())) {
        code = saver_run(arg, rest);
    } else {
        if (!install_handover(arg))
            engine_run(is_flag(arg, AUTOSTART_FLAG));
    }
    ExitProcess((UINT)code);
}
