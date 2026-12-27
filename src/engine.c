/* engine.c - the always-running wallpaper process.
 *
 * Owns the window behind the desktop icons, the frame timer, the tray icon
 * and the pause rules. What gets drawn comes from a Source (source.h).
 * Single-threaded: the thread sleeps in MsgWaitForMultipleObjects until the
 * frame timer fires or a message arrives, and the timer is only armed while
 * the wallpaper is visible and animated. */
#include "common.h"
#include "config.h"
#include "autostart.h"
#include "ipc.h"
#include "desktop.h"
#include "source.h"
#include "engine.h"
#include "settings.h"
#include "still.h"
#include "lock.h"
#include "web.h"
#include "deskwall.h"
#include "preview.h"
#include "update.h"
#include "import.h"
#include "crash.h"
#include "clock.h"
#include <shellapi.h>
#include <dwmapi.h>
#include <wtsapi32.h>

#define WM_TRAY (WM_APP + 1)
#define WM_ROTATE (WM_APP + 2) /* the rotation is due (rotate_now) */
#define WM_MENU_DONE (WM_APP + 3) /* the tray menu closed. wParam: the command or 0, lParam: the menu */
#define POLL_MS 500
#define NO_CLICK 1.0e4f

enum { CMD_PAUSE = 1, CMD_EXIT, CMD_ADD, CMD_SETTINGS, CMD_AUTOSTART, CMD_NEXT, CMD_BUILTIN = 100, CMD_LIBRARY = 200 };

static const GUID kDisplayState = {0x6fe69556, 0x704a, 0x47a0, {0x8f, 0x24, 0xc2, 0x8d, 0x93, 0x6f, 0xda, 0x47}};
static const GUID kPowerSource = {0x5d3e9a59, 0xe9d5, 0x4b00, {0xa6, 0xbd, 0xff, 0x34, 0xff, 0x51, 0x65, 0x48}};

static Config cfg; /* large: keep it off the stack */

static struct {
    HWND msg;   /* hidden top-level window: tray, IPC, power and session events */
    HWND wall;  /* our window behind the icons */
    HWND host;  /* the Explorer window it is a child of */
    HWND old;   /* the last window, still showing its last frame while the next card is made ready */
    IDXGISwapChain1 *old_sc; /* keeps that frame there */
    WCHAR shown[MAX_PATH];   /* the wallpaper that plays: cfg.current, unless the next one is still made ready (next_tick) */
    const Source *next_src;  /* what plays it */
    BOOL next, next_ready;   /* one is being made ready; it is, and load_source takes it */
    enum { SPARE_NONE, SPARE_OPEN, SPARE_READY, SPARE_FAILED } spare; /* the next scene on the fastest card too, in case it is needed there */
    BOOL next_timed, next_alone, next_elsewhere, hold; /* to be timed; timed alone now; on another card; the old one stands still for that */
    UINT next_n, next_good, next_all;
    LONGLONG next_since, next_from;
    BOOL polling;            /* in poll(), or something else it may not interrupt */
    HWND icons; /* icon layer we stay directly under (24H2+) */
    HICON icon;
    UINT wm_taskbar, wm_reload, wm_status, wm_pause;
    UINT lock_waited; /* ms since the lock shortcut started the screen saver */

    const Source *src;
    SourceInfo info;
    BOOL error; /* the chosen wallpaper failed, a built-in is showing */
    BOOL lost;  /* GPU device lost; rebuild at the next safe point */
    UINT losses;                /* device losses in a row while showing lost_for */
    DWORD lost_tick;
    WCHAR lost_for[MAX_PATH];
    BOOL still; /* a still picture was handed to Windows: no device, no window */

    /* A web page is shown by the -web helper (web.h): no device, no window
       here either. The engine still decides when it pauses. */
    BOOL web;
    HANDLE web_proc;
    BOOL web_paused, web_told; /* told: the helper got the current pause state */
    UINT web_restarts;
    DWORD web_restart_tick;
    UINT wm_web_pause, wm_web_bright, wm_web_props;
    UINT wm_update; /* from -update: a new version is out (update.h) */

    BOOL parked;            /* the source freed its decoder during a long pause */
    BOOL trimmed;           /* memory handed back since we last drew */
    BOOL waiting;           /* the source needs more ticks before it has a picture (Source.waiting) */
    BOOL settled;           /* startup-only memory handed back since drawing began */
    LONGLONG idle_since, trimmed_at, run_since;

    HANDLE timer;
    LONGLONG qpf, interval, due, last;
    LONGLONG fade_saved, fade_start, fade_last; /* the fade between wallpapers (gfx.fade): when saved, when the new one first drew (0 = not yet), its last frame */
    double fade_done;                         /* seconds of the fade shown so far */
    double anim; /* seconds of animation */

    BOOL running, user_paused, covered, locked, display_off, on_battery;
    BOOL app_front; /* one of cfg.pause_app is the window in front */
    BOOL rot_posted, rotating; /* WM_ROTATE is on its way; rotate_now is reloading */
    EngineStatus status;

    BOOL was_down, has_click;
    BOOL held;                   /* the button was pressed on the desktop and is still down */
    float click[2];
    double click_at;

    UINT frames, fps;  /* presented frames, and the rate over the last second */
    UINT ease;         /* speed guard level, 0..3 (see speed_guard) */
    WCHAR ease_for[MAX_PATH]; /* the wallpaper that level is for */
    UINT heavy;        /* seconds in a row the shader or scene was too heavy */
    BOOL gpu_logged;   /* GPU cost of this wallpaper logged once */
    LONGLONG fps_since;

    /* Startup timing, until the window is first on the desktop: ms since
       the engine started (0 = not yet). See start_quiet(). */
    DWORD start_tick, gpu_ms, progman_ms;
    BOOL quiet_mode;

    /* Different wallpapers on different screens. The engine shows
       cfg.current on the screens that don't have their own wallpaper, and
       starts one copy of itself (-screen) for each screen that does. A copy
       has no tray icon and never writes config.ini; it reads its screen's
       wallpaper into cfg.current and stops when that is gone. */
    WCHAR screen[SCREEN_ID_MAX]; /* a -screen copy: the screen it shows; "" in the engine */
    HANDLE parent;               /* a -screen copy: the engine, to stop together with it */
    RECT area;                   /* what the window covers, in screen coordinates */
    BOOL has_area;               /* FALSE: the whole desktop */
    BOOL no_area;                /* every screen has its own wallpaper: nothing to show here */
    RECT parts[SCREEN_MAX];      /* the screens in area, for the "covered" check */
    UINT part_count;             /* 0: the whole desktop */
    LONG host_w, host_h;         /* the desktop's size when area was worked out */
    BOOL notice_crash;           /* the notification shown is about a crash (a click opens Settings) */
} e;

/* The engine's -screen copies (see e.screen). */
static struct {
    WCHAR id[SCREEN_ID_MAX];
    HANDLE proc;
    UINT restarts;
    DWORD tick;
} kids[SCREEN_MAX];

/* ---- tray -------------------------------------------------------------- */

/* The version check (update.h): first a few minutes after start, then every
   few hours. The check itself runs in its own short-lived process. */
#define UPDATE_TIMER 4
#define UPDATE_FIRST_MS (3 * 60 * 1000)
#define UPDATE_EVERY_MS (6 * 60 * 60 * 1000)

static void tray(DWORD op);

/* One Windows notification from the tray icon: a new version is out.
   Clicking it opens the releases page (WM_TRAY, NIN_BALLOONUSERCLICK). */
static void tell_update(UINT ver)
{
    NOTIFYICONDATAW n;
    if (ver <= UPDATE_THIS)
        return;
    e.notice_crash = FALSE;
    memset(&n, 0, sizeof n);
    n.cbSize = sizeof n;
    n.hWnd = e.msg;
    n.uID = 1;
    n.uFlags = NIF_INFO;
    n.dwInfoFlags = NIIF_INFO | NIIF_RESPECT_QUIET_TIME;
    str_copy(n.szInfoTitle, L"A new version of livewall is out", 64);
    wsprintfW(n.szInfo, L"Version %u.%u.%u is ready. Click here to get it. You have %s.", ver >> 16,
              (ver >> 8) & 255, ver & 255, L"" LW_VERSION_STR);
    if (!Shell_NotifyIconW(NIM_MODIFY, &n)) {
        tray(NIM_ADD);
        Shell_NotifyIconW(NIM_MODIFY, &n);
    }
    log_line(L"version %u.%u.%u is out (this is %s)", ver >> 16, (ver >> 8) & 255, ver & 255, L"" LW_VERSION_STR);
}

/* livewall stopped unexpectedly last time (crash.h): say so once. A click
   opens Settings, which shows it with "Report it". */
static void tell_crash(void)
{
    NOTIFYICONDATAW n;
    WCHAR name[80];
    BOOL told;
    if (e.screen[0] || !crash_pending(name, 80, &told) || told)
        return;
    crash_mark_told();
    e.notice_crash = TRUE;
    memset(&n, 0, sizeof n);
    n.cbSize = sizeof n;
    n.hWnd = e.msg;
    n.uID = 1;
    n.uFlags = NIF_INFO;
    n.dwInfoFlags = NIIF_WARNING | NIIF_RESPECT_QUIET_TIME;
    str_copy(n.szInfoTitle, L"livewall stopped unexpectedly", 64);
    str_copy(n.szInfo, L"It saved a report on this PC. Click here to see it and, if you like, send it to us.", 256);
    if (!Shell_NotifyIconW(NIM_MODIFY, &n)) {
        tray(NIM_ADD);
        Shell_NotifyIconW(NIM_MODIFY, &n);
    }
}

static void tray(DWORD op)
{
    NOTIFYICONDATAW n;
    if (e.screen[0])
        return; /* a -screen copy has no icon of its own */
    memset(&n, 0, sizeof n);
    n.cbSize = sizeof n;
    n.hWnd = e.msg;
    n.uID = 1;
    n.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    n.uCallbackMessage = WM_TRAY;
    n.hIcon = e.icon;
    wsprintfW(n.szTip, APP L" \x00B7 %s", status_text(e.status));
    if (!Shell_NotifyIconW(op, &n) && op == NIM_MODIFY)
        Shell_NotifyIconW(NIM_ADD, &n);
}

/* ---- timing ------------------------------------------------------------ */

static void arm_timer(LONGLONG due)
{
    LARGE_INTEGER now, rel;
    LONGLONG wait;
    QueryPerformanceCounter(&now);
    wait = due - now.QuadPart;
    if (wait < 0)
        wait = 0;
    rel.QuadPart = -(wait * 10000000 / e.qpf); /* relative, 100 ns units */
    SetWaitableTimerEx(e.timer, &rel, 0, NULL, NULL, NULL, 0);
}

/* What the speed guard does to a wallpaper that is too heavy, step by step: at most so many frames a second (0: as
   set). Never a smaller picture: that looks blurry, and is the user's own choice in Settings (the user, 2026-12-27). */
static const UINT kGuardFps[] = {0, 30, 20, 15};
#define GUARD_STEPS (sizeof kGuardFps / sizeof kGuardFps[0])

static void update_interval(void)
{
    UINT fps = e.info.tick_fps ? max(e.info.tick_fps, cfg.fps) : cfg.fps;
    UINT most = kGuardFps[e.ease];
    if (most && fps > most)
        fps = most;
    e.interval = e.qpf / (fps ? fps : 30);
}

/* The ones the engine draws itself, frame by frame: what they cost the graphics card is timed (speed_guard). */
static BOOL timed(const Source *s) { return s == &src_shader || (s == &src_model && e.info.animated); }

static UINT want_scale(void) { return e.info.full_res ? 1 : cfg.scale; }

/* ---- drawing ----------------------------------------------------------- */

/* A change of wallpaper fades from the old one's last frame to the new one
   over FADE_S, as Windows' own slideshow does, instead of a hard cut. The
   fade waits for the new one's first frame (a video's helper needs a moment
   to start), and gives up after FADE_WAIT_S. */
#define FADE_S 0.5
#define FADE_WAIT_S 5.0

static void update_state(void);
static void unsettle(void);
static void poll(void);

#ifdef LW_TEST_FADE
/* Test builds: log every fade frame, and keep every presented frame (the
   last REC_N) with its time. 1.5 s after the first fade ends they are saved
   to %APPDATA%\livewall\rec\NNNN.png, with times.txt (ms after the change),
   to make a recording of it. */
BOOL gfx_test_grab(BYTE *dst, SIZE_T cap, UINT *w, UINT *h);
#define REC_N 150
#define REC_CAP ((SIZE_T)1920 * 1080 * 4)
static BYTE *rec_px[REC_N];
static LONGLONG rec_t[REC_N];
static UINT rec_next, rec_count, test_fade_n;
static LONGLONG rec_stop, rec_change;
static BOOL rec_done;
static void test_fade(float opacity, LONGLONG now)
{
    log_line(L"fade test: %u ms after the change, opacity %u%%", (UINT)((now - e.fade_saved) * 1000 / e.qpf),
             (UINT)(opacity * 100.0f + 0.5f));
    if (opacity <= 0.0f && !rec_stop && !rec_done) {
        rec_stop = now + e.qpf * 3 / 2;
        rec_change = e.fade_saved;
    }
}
static void test_record(LONGLONG now)
{
    static WCHAR p[MAX_PATH], dir[MAX_PATH];
    static char line[64];
    UINT w = 0, h = 0, i, slot;
    HANDLE f;
    DWORD put;
    if (rec_done)
        return;
    slot = rec_next;
    if (!rec_px[slot])
        rec_px[slot] = (BYTE *)mem_alloc(REC_CAP);
    if (gfx_test_grab(rec_px[slot], REC_CAP, &w, &h)) {
        rec_t[slot] = now;
        rec_next = (rec_next + 1) % REC_N;
        if (rec_count < REC_N)
            rec_count++;
    }
    if (!rec_stop || now < rec_stop)
        return;
    rec_done = TRUE;
    app_dir(dir);
    str_cat(dir, L"\\rec", MAX_PATH);
    CreateDirectoryW(dir, NULL);
    wsprintfW(p, L"%s\\times.txt", dir);
    f = CreateFileW(p, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    for (i = 0; i < rec_count; i++) {
        slot = (rec_next + REC_N - rec_count + i) % REC_N;
        wsprintfW(p, L"%s\\%04u.png", dir, i);
        preview_save_png(p, w, h, rec_px[slot]);
        wsprintfA(line, "%d\r\n", (int)((rec_t[slot] - rec_change) * 1000 / e.qpf));
        if (f != INVALID_HANDLE_VALUE)
            WriteFile(f, line, (DWORD)lstrlenA(line), &put, NULL);
    }
    if (f != INVALID_HANDLE_VALUE)
        CloseHandle(f);
    log_line(L"fade test: saved %u frames to %s", rec_count, dir);
}
#else
#define test_fade(o, t) ((void)0)
#define test_record(t) ((void)0)
#endif

static void fade_end(void)
{
    if (!gfx.fade)
        return;
    gfx_fade_free();
    if (!e.info.animated)
        update_state(); /* a still picture: no more frames to draw */
}

/* Lays the old frame over the new one, more see-through each frame. A frame
   that came late (the PC was busy) moves the fade on by FADE_STEP_S at most,
   so a stall can't turn the fade into a cut. */
#define FADE_STEP_S 0.1

static void fade_over(LONGLONG now)
{
    double x, dt;
    if (!e.fade_start) {
        e.fade_start = now;
        e.fade_done = 0;
    } else {
        dt = (double)(now - e.fade_last) / (double)e.qpf;
        e.fade_done += dt < FADE_STEP_S ? dt : FADE_STEP_S;
    }
    e.fade_last = now;
    x = e.fade_done / FADE_S;
    if (x >= 1.0) {
        test_fade(0.0f, now);
        fade_end();
        return;
    }
    gfx_fade_draw((float)(1.0 - x * x * (3.0 - 2.0 * x))); /* smoothstep: eases in and out */
    test_fade((float)(1.0 - x * x * (3.0 - 2.0 * x)), now);
}

/* Draws one frame into the back buffer, brightness included. FALSE: the
   source had nothing new (a video between frames) or nothing yet. */
static BOOL draw_frame(BOOL advance, BOOL force, LONGLONG *at)
{
    LARGE_INTEGER now;
    FrameInfo f;
    double dt;
    BOOL drew;

    QueryPerformanceCounter(&now);
    *at = now.QuadPart;
    if (advance) {
        dt = (double)(now.QuadPart - e.last) / (double)e.qpf;
        if (dt < 0 || dt > 0.25)
            dt = 0; /* after a pause, continue where we stopped */
        e.anim += e.info.breathes ? dt : dt * cfg.speed / 100.0;
    }
    e.last = now.QuadPart;

    memset(&f, 0, sizeof f);
    f.time = e.anim;
    f.phase = phase_at(e.anim);
    f.click_age = NO_CLICK;
    if (e.info.interactive && e.wall) {
        POINT pt, c;
        BOOL down;
        GetCursorPos(&pt);
        c = pt;
        ScreenToClient(e.wall, &c);
        f.mouse[0] = c.x * (float)gfx.bw / (float)gfx.ww;
        f.mouse[1] = c.y * (float)gfx.bh / (float)gfx.wh;
        f.mouse_on = desktop_under(pt) && (!e.has_area || PtInRect(&e.area, pt)) ? 1.0f : 0.0f;
        /* Poll the button instead of hooking the mouse: no system-wide hook. */
        down = (GetAsyncKeyState(GetSystemMetrics(SM_SWAPBUTTON) ? VK_RBUTTON : VK_LBUTTON) & 0x8000) != 0;
        if (down && !e.was_down && f.mouse_on > 0) {
            e.click[0] = f.mouse[0];
            e.click[1] = f.mouse[1];
            e.click_at = e.anim;
            e.has_click = TRUE;
            e.held = TRUE;
        }
        if (!down)
            e.held = FALSE;
        f.held = e.held;
        e.was_down = down;
        if (e.has_click) {
            f.click[0] = e.click[0];
            f.click[1] = e.click[1];
            f.click_age = (float)(e.anim - e.click_at);
        }
    }

    gfx.dimmed = FALSE;
    drew = e.src->draw(&f, force);
    e.waiting = !drew && e.src->waiting && e.src->waiting();
    if (!drew)
        return FALSE;
    gfx_dim(1.0f - cfg.brightness / 100.0f);
    return TRUE;
}

static void render(BOOL advance, BOOL force)
{
    LONGLONG now;
    BOOL fading = gfx.fade != NULL, waited = e.waiting;

    if (!e.src || !gfx.sc)
        return;
    if (e.hold) { /* the next one is timed alone */
        LARGE_INTEGER t;
        QueryPerformanceCounter(&t);
        e.last = t.QuadPart;
        return;
    }
    if (timed(e.src) && !waited) /* what is done once says nothing about a frame */
        gfx_time_begin();
    /* Once the fade has begun every tick draws, also between a video's
       frames (force takes its last one again), so the fade stays smooth. */
    if (draw_frame(advance, force || (fading && e.fade_start), &now)) {
        HRESULT hr;
        if (fading)
            fade_over(now);
        test_record(now);
        gfx_time_end();
        hr = gfx_present();
#ifdef LW_TEST_LOST
        { /* pretend the GPU was reset every 90 frames */
            static UINT n;
            if (++n % 90 == 0)
                hr = DXGI_ERROR_DEVICE_REMOVED;
        }
#endif
        if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET)
            e.lost = TRUE;
        else
            e.frames++;
    } else {
        gfx_time_end(); /* nothing drawn: the timing covers an empty frame */
        if (fading && !e.fade_start && !e.waiting && (double)(now - e.fade_saved) / (double)e.qpf > FADE_WAIT_S)
            fade_end(); /* the new one never drew: don't keep the copy */
    }
    if (waited && !e.waiting) {
        unsettle();
        update_state(); /* one that stands still, or is paused, has its picture now */
    }
}

/* ---- web pages (web.h) ------------------------------------------------- */

/* Our own helper's window: with a wallpaper per screen, each -screen copy
   may have a helper of its own. */
static HWND web_window(void)
{
    HWND h = NULL;
    DWORD pid = e.web_proc ? GetProcessId(e.web_proc) : 0, p;
    if (!pid)
        return NULL;
    while ((h = FindWindowExW(HWND_MESSAGE, h, WEB_MSG_CLASS, NULL)) != NULL) {
        p = 0;
        GetWindowThreadProcessId(h, &p);
        if (p == pid)
            return h;
    }
    return NULL;
}

/* Sends the helper the pause state. Until its window exists (it is still
   starting), web_told stays FALSE and the poll tries again. */
static void web_tell(void)
{
    HWND h = web_window();
    if (h)
        e.web_told = PostMessageW(h, e.wm_web_pause, e.web_paused ? 1 : 0, 0);
}

static BOOL web_start(void)
{
    static WCHAR exe[MAX_PATH], cmd[2 * MAX_PATH + 128], area[64];
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    if (e.no_area)
        return TRUE; /* nothing to show it on; the area coming back starts it */
    GetModuleFileNameW(NULL, exe, MAX_PATH);
    if (e.has_area)
        wsprintfW(area, L"%d,%d,%d,%d%s", e.area.left, e.area.top, e.area.right - e.area.left,
                  e.area.bottom - e.area.top, e.screen[0] ? L",1" : L"");
    else
        str_copy(area, L"-", 64);
    wsprintfW(cmd, L"\"%s\" -" WEB_FLAG L" %u %s %u %u \"%s\"", exe, cfg.brightness, area, cfg.web_internet ? 1 : 0,
              cfg.fps, cfg.current);
    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    si.dwFlags = QUIET_START;
    if (!CreateProcessW(exe, cmd, NULL, NULL, FALSE, BELOW_NORMAL_PRIORITY_CLASS, NULL, NULL, &si, &pi))
        return FALSE;
    CloseHandle(pi.hThread);
    e.web_proc = pi.hProcess;
    e.web_paused = FALSE; /* it starts running; update_state tells it otherwise */
    e.web_told = TRUE;
    return TRUE;
}

static void web_stop(void)
{
    HWND h = web_window();
    if (!e.web_proc)
        return;
    if (h)
        PostMessageW(h, WM_CLOSE, 0, 0);
    if (WaitForSingleObject(e.web_proc, 3000) != WAIT_OBJECT_0)
        TerminateProcess(e.web_proc, 1);
    CloseHandle(e.web_proc);
    e.web_proc = NULL;
}

/* ---- state ------------------------------------------------------------- */

static void update_state(void)
{
    EngineStatus st;
    BOOL run;

    if (e.still)                                    st = ST_STILL;
    else if (!e.wall && !e.web)                     st = ST_WAITING;
    else if (e.user_paused)                         st = ST_PAUSED;
    else if (e.locked)                              st = ST_LOCKED;
    else if (e.display_off)                         st = ST_DISPLAY_OFF;
    else if (e.on_battery && cfg.pause_battery)     st = ST_BATTERY;
    else if (e.covered && cfg.pause_covered)        st = ST_COVERED;
    else if (e.app_front)                           st = ST_APP;
    else                                            st = ST_RUNNING;

    if (e.web && (st != ST_RUNNING) != e.web_paused) {
        e.web_paused = st != ST_RUNNING;
        e.web_told = FALSE;
    }
    if (e.web && !e.web_told)
        web_tell();
    run = e.src && ((st == ST_RUNNING && (e.info.animated || gfx.fade)) || /* also a paused one gets its first picture */
                    (e.waiting && e.wall && !e.locked && !e.display_off));
    if (run != e.running) {
        if (run) {
            LARGE_INTEGER now;
            if (e.parked) {
                e.parked = FALSE;
                e.src->park(FALSE);
            }
            QueryPerformanceCounter(&now);
            e.last = e.due = e.run_since = now.QuadPart;
            e.was_down = TRUE; /* a button already held when we start is not a press here */
            e.settled = FALSE;
            arm_timer(e.due);
        } else {
            LARGE_INTEGER now;
            CancelWaitableTimer(e.timer);
            gfx_fade_free(); /* paused mid-fade: the next frame shows the new one alone */
            QueryPerformanceCounter(&now);
            e.idle_since = now.QuadPart;
        }
        e.running = run;
        e.trimmed = FALSE;
        if (e.src && e.src->play)
            e.src->play(run);
    }
    if (st == ST_RUNNING && e.src && !e.info.animated)
        st = ST_DRAWN;
    if (st == ST_RUNNING && e.error)
        st = ST_ERROR;
    if (st != e.status) {
        e.status = st;
        tray(NIM_MODIFY);
    }
}

static void wall_detach(void)
{
    HWND w = e.wall;
    gfx_detach();
    e.wall = NULL; /* clear first so wall_proc knows this is us */
    if (w)
        DestroyWindow(w);
    if (e.host && IsWindow(e.host))
        RedrawWindow(e.host, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
    e.host = e.icons = NULL;
}

/* Lets go of the window from before a change of card. */
static void old_drop(void)
{
    HWND w = e.old;
    e.old = NULL;
    if (w)
        DestroyWindow(w);
    RELEASE(e.old_sc);
}

static BOOL wall_make(HWND host, HWND icons)
{
    RECT rc;
    desktop_area_in(host, e.has_area ? &e.area : NULL, &rc);
    e.wall = CreateWindowExW(WS_EX_NOACTIVATE, APP L"_wall", L"",
                             WS_CHILD | (e.old ? 0 : WS_VISIBLE) | WS_DISABLED, rc.left, rc.top,
                             rc.right - rc.left, rc.bottom - rc.top, host, NULL, GetModuleHandleW(NULL), NULL);
    if (!e.wall)
        return FALSE;
    e.host = host;
    e.icons = icons;
    if (e.old) /* behind it until there is something to see */
        SetWindowPos(e.wall, e.old, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    else
        desktop_keep_order(e.wall, icons, e.screen[0] != 0);
    gfx_screens(e.wall);
    if (!gfx_attach(e.wall, rc.right - rc.left, rc.bottom - rc.top, want_scale())) {
        wall_detach();
        return FALSE;
    }
    log_line(L"attached to the desktop (%s layout, %ux%u at %d,%d)", icons ? L"24H2" : L"legacy", rc.right - rc.left,
             rc.bottom - rc.top, rc.left, rc.top);
    return TRUE;
}

static BOOL wall_attach(void)
{
    HWND icons = NULL, host = e.no_area ? NULL : desktop_host(&icons);
    if (!host || !wall_make(host, icons))
        return FALSE;
    render(FALSE, TRUE); /* show a frame right away, even if we start paused */
    return TRUE;
}

/* The other card's window takes over from the old one, with the same picture in it, so nothing is seen of the change. */
static void wall_swap(void)
{
    HWND host = e.host, icons = e.icons;
    BOOL was = e.polling;
    e.polling = TRUE; /* making a window lets messages in */
    if (IsWindow(host) && wall_make(host, icons)) {
        gfx.dimmed = FALSE;
        gfx_clear();
        gfx_fade_draw(1.0f);
        gfx_present();
        DwmFlush(); /* on the screen before the old one goes */
        DwmFlush();
    }
    old_drop();
    if (e.wall)
        desktop_keep_order(e.wall, icons, e.screen[0] != 0);
    e.polling = was;
}

static void trim_now(void)
{
    HeapCompact(GetProcessHeap(), 0);
    SetProcessWorkingSetSize(GetCurrentProcess(), (SIZE_T)-1, (SIZE_T)-1);
}

/* Another wallpaper, or the same one set up differently: what getting it ready took is handed back too. */
static void unsettle(void)
{
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    e.run_since = now.QuadPart;
    e.settled = FALSE;
}

/* Hands memory back to Windows. Whatever is needed again comes back on the
   next frame (from RAM, if Windows still has it, which it usually does).

   While drawing: once, 5 s after drawing starts or something else is shown (unsettle). Most of the ~14 MB a fresh
   D3D device holds (shader compilation, driver setup) is never touched again;
   the per-frame set is ~2-3 MB, and it stays at that (FINDINGS.md).

   While idle: after 2 s, and again once a minute, since the 500 ms poll
   touches a few pages. */
static void trim_memory(void)
{
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    if (e.running) {
        if (!e.settled && now.QuadPart - e.run_since >= 5 * e.qpf) {
            trim_now();
            e.settled = TRUE;
        }
        return;
    }
    if (now.QuadPart - e.idle_since < 2 * e.qpf)
        return; /* wait a little: covering and uncovering often come in quick pairs */
    if (!e.parked && e.src && e.src->park && now.QuadPart - e.idle_since >= 10 * e.qpf) {
        e.src->park(TRUE); /* e.g. video: drop the whole decoder pipeline */
        e.parked = TRUE;
        e.trimmed = FALSE;
    }
    if (e.trimmed && now.QuadPart - e.trimmed_at < 60 * e.qpf)
        return;
    trim_now();
    e.trimmed = TRUE;
    e.trimmed_at = now.QuadPart;
}

/* Hands a web page to the -web helper and drops everything graphical. */
static BOOL go_web(void)
{
    if (!web_start()) {
        log_line(L"could not start the web page helper (%u)", GetLastError());
        return FALSE;
    }
    wall_detach();
    gfx_free();
    e.web = TRUE;
    e.still = FALSE;
    e.running = FALSE;
    CancelWaitableTimer(e.timer);
    e.idle_since = 0; /* trim at the next poll */
    e.trimmed = FALSE;
    update_state();
    return TRUE;
}

/* The helper stopped by itself: start it again, unless it keeps stopping
   or WebView2 isn't installed; then show a built-in instead. */
static void load_source(BOOL fallback);
static void web_check(void)
{
    DWORD code = 1, t = GetTickCount();
    if (!e.web || !e.web_proc || WaitForSingleObject(e.web_proc, 0) != WAIT_OBJECT_0)
        return;
    GetExitCodeProcess(e.web_proc, &code);
    CloseHandle(e.web_proc);
    e.web_proc = NULL;
    if (t - e.web_restart_tick > 60000)
        e.web_restarts = 0;
    e.web_restart_tick = t;
    if (code != WEB_EXIT_NO_RUNTIME && ++e.web_restarts <= 3 && web_start()) {
        log_line(L"the web page helper stopped (%u); started it again", code);
        return;
    }
    log_line(code == WEB_EXIT_NO_RUNTIME ? L"%s needs Microsoft Edge WebView2 Runtime, which is not installed"
                                         : L"%s keeps stopping",
             cfg.current);
    load_source(TRUE);
}

/* Gives a still picture to Windows and drops everything graphical. */
static BOOL go_still(void)
{
    if (!still_apply(&cfg))
        return FALSE;
    wall_detach();
    gfx_free();
    e.still = TRUE;
    e.running = FALSE;
    CancelWaitableTimer(e.timer);
    e.idle_since = 0; /* trim at the next poll */
    e.trimmed = FALSE;
    update_state();
    return TRUE;
}

/* Windows' own wallpaper (deskwall.h), checked after start-up and after
   every change. With "Start with Windows" on, it should be the first frame of
   the live wallpaper, so the desktop looks right at sign-in before the engine
   runs: -bootstill makes it, in its own process, 3 s after the last change.
   Otherwise the user's own background is put back. A still picture is
   Windows' wallpaper anyway (still.c). */
#define BOOT_TIMER 3

static void boot_sync(void)
{
    static WCHAR sig[MAX_PATH + 64], had[MAX_PATH + 64], ini[MAX_PATH];
    Kind k = kind_of(cfg.current);
    BOOL want = cfg.autostart && e.src && !e.error && !e.still && k != KIND_IMAGE && k != KIND_UNKNOWN && !KIND_IN_HELPER(k);

    if (!e.quiet_mode || e.still || e.screen[0])
        return; /* not during start-up; pictures are handed over by go_still; the engine does this, not a copy */
    if (want && !deskwall_changed() && deskwall_spotlight())
        want = FALSE; /* Spotlight can't be put back: leave it */
    if (want) {
        bootstill_sig(&cfg, sig);
        deskwall_ini(ini);
        GetPrivateProfileStringW(L"desktop", L"boot_for", L"", had, MAX_PATH + 64, ini);
        if (!str_ieq(had, sig) || !deskwall_ours())
            SetTimer(e.msg, BOOT_TIMER, 3000, NULL);
    } else {
        KillTimer(e.msg, BOOT_TIMER);
        if (k != KIND_IMAGE && deskwall_changed())
            deskwall_restore();
    }
}

static void next_drop(void)
{
    if (e.next_src)
        e.next_src->next_drop();
    gfx_early_drop();
    e.next_src = NULL;
    e.next = e.next_ready = e.hold = FALSE;
}

static Card card_for(const WCHAR *id)
{
    return kind_of(id) == KIND_SCENE && scene_on_fast(id) ? CARD_FAST : cfg.low_power ? CARD_SAVING : CARD_SCREEN;
}

/* Open cfg.current, or a built-in if that fails (or fallback is set). */
static void load_source(BOOL fallback)
{
    const WCHAR *id = cfg.current;
    const Source *s = NULL;
    Kind k = kind_of(id);
    Card card;
    LONGLONG at;
    BYTE *px = NULL;
    UINT pw = 0, ph = 0;

    if (!e.next_ready || fallback)
        next_drop();
    e.next_src = NULL; /* its open() takes it */
    e.next = e.next_ready = e.hold = FALSE;
    str_copy(e.shown, id, MAX_PATH);
    /* The old wallpaper's last frame, for the fade. Only while it plays: a
       paused one would have no frames to fade with. When the one before
       never came on screen, the frame that is still there stays. */
    if (gfx.fade && !e.fade_start && e.running) {
        LARGE_INTEGER now;
        QueryPerformanceCounter(&now);
        e.fade_saved = now.QuadPart;
    } else {
        gfx_fade_free();
    }
    if (!gfx.fade && e.src && e.running && gfx.sc && draw_frame(FALSE, TRUE, &at) && gfx_fade_save()) {
        e.fade_saved = at;
        e.fade_start = 0;
#ifdef LW_TEST_FADE
        test_fade_n++;
#endif
    }
    if (e.src) {
        e.src->close();
        e.parked = FALSE;
        e.src = NULL;
    }
    e.waiting = FALSE;
    unsettle();
    if (e.web) {
        web_stop();
        e.web = FALSE;
    }
    memset(&e.info, 0, sizeof e.info);
    e.error = FALSE;
    e.has_click = e.held = FALSE;
    source_fit = cfg.fit;
    source_dim = 1.0f - cfg.brightness / 100.0f;
    source_speed = cfg.speed / 100.0f;
    source_fps = cfg.fps;
    source_breath = cfg.breath;
    source_ultra = cfg.scene_ultra;
    source_sound = cfg.scene_sound;
    source_media = cfg.scene_media;
    source_aloud = cfg.own_sound;
    source_model(id, FALSE, cfg.model_look);
    source_patient = TRUE;
    source_w = (UINT)(e.has_area ? e.area.right - e.area.left : GetSystemMetrics(SM_CXVIRTUALSCREEN));
    source_h = (UINT)(e.has_area ? e.area.bottom - e.area.top : GetSystemMetrics(SM_CYVIRTUALSCREEN));

    /* A wallpaper that made Windows reset the graphics card twice (a shader
       too heavy for this GPU) isn't loaded again: each reset freezes the
       screen for a few seconds, and Windows may block GPU use after many. */
    if (e.losses >= 2 && str_ieq(id, e.lost_for))
        fallback = TRUE;
    /* A -screen copy draws pictures itself: Windows' wallpaper is the
       engine's, behind every screen. */
    /* Windows (a picture) or the page helper (its own window) shows these:
       there is nothing here to fade into. */
    if (!fallback && k == KIND_IMAGE && !e.screen[0] && go_still()) {
        gfx_fade_free();
        return;
    }
    if (!fallback && k == KIND_WEB && go_web()) {
        gfx_fade_free();
        return;
    }
    e.still = FALSE;
    card = fallback ? (cfg.low_power ? CARD_SAVING : CARD_SCREEN) : card_for(id);
    if (gfx.dev && gfx.card != card) { /* the other card: the next poll attaches the window again */
        px = e.wall && gfx.sc ? gfx_fade_lift(&pw, &ph) : NULL;
        if (px) {
            e.old = e.wall;
            e.old_sc = gfx.sc;
            IDXGISwapChain1_AddRef(e.old_sc);
            e.wall = NULL;
        } else {
            wall_detach();
        }
        gfx_free();
    }
    if (!gfx.dev && !gfx_init(card)) {
        mem_free(px);
        old_drop();
        update_state(); /* the poll tries again */
        return;
    }
    if (px)
        gfx_fade_put(px, pw, ph);
    mem_free(px);
    gfx_early_drop(); /* not needed after all */

    if (!fallback && k != KIND_UNKNOWN && k != KIND_WEB) {
        s = source_for(k);
        if (!s->open(id, &e.info))
            s = NULL;
    }
    if (!s) {
        log_line(L"could not show %s; showing %s instead", id, g_builtins[0].name);
        e.error = TRUE;
        memset(&e.info, 0, sizeof e.info);
        s = &src_shader;
        if (!s->open(g_builtins[0].id, &e.info))
            s = NULL;
    }
    e.src = s;
    /* The speed guard starts over for another wallpaper (or a fallback),
       but keeps its level when the same one is loaded again (a setting
       changed, the GPU was reset). */
    if (!timed(s) || e.error || !str_ieq(e.ease_for, cfg.current)) {
        e.ease = 0;
        e.gpu_logged = FALSE;
    }
    str_copy(e.ease_for, timed(s) && !e.error ? cfg.current : L"", MAX_PATH);
    e.heavy = 0;
    gfx.gpu_sum = 0;
    gfx.gpu_n = 0;
    update_interval();
    /* A switch can leave the old wallpaper's memory behind (a video's
       decoder, ~15 MB): hand it back soon, also while paused. */
    {
        LARGE_INTEGER now;
        QueryPerformanceCounter(&now);
        e.idle_since = now.QuadPart;
        e.trimmed = FALSE;
    }
    /* Re-evaluate running for the new source (and start/stop its decoder). */
    e.running = FALSE;
    CancelWaitableTimer(e.timer);
    if (e.old)
        wall_swap();
    if (gfx.sc && !gfx_resize(gfx.ww, gfx.wh, want_scale()))
        wall_detach();
    render(FALSE, TRUE);
    update_state();
    boot_sync();
}

/* Starts over with a new graphics device. */
static void rebuild(void)
{
    log_line(L"rebuilding the graphics device");
    e.lost = FALSE;
    next_drop();
    if (e.src) {
        e.src->close();
        e.parked = FALSE;
        e.src = NULL;
    }
    wall_detach();
    gfx_free();
    e.running = FALSE;
    CancelWaitableTimer(e.timer);
    load_source(FALSE); /* the next poll attaches the window again */
}

/* After a reset of the graphics card. A wallpaper that keeps causing them is
   given up (load_source). */
static void recover(void)
{
    DWORD t = GetTickCount();
    if (!str_ieq(e.lost_for, cfg.current) || t - e.lost_tick > 120000) {
        str_copy(e.lost_for, cfg.current, MAX_PATH);
        e.losses = 0;
    }
    e.lost_tick = t;
    if (++e.losses == 2)
        log_line(L"the graphics card was reset twice in 2 minutes while showing %s; it won't be shown again "
                 L"until livewall restarts",
                 cfg.current);
    rebuild();
}

/* At sign-in the PC is busy and Explorer is still building the desktop.
   Until the wallpaper is first on screen, the engine runs at normal priority
   and checks every STARTUP_POLL_MS; after that it goes back to its quiet
   settings: below-normal priority, efficiency mode (EcoQoS), POLL_MS. */
#define STARTUP_POLL_MS 100

static void start_quiet(BOOL attached)
{
    PROCESS_POWER_THROTTLING_STATE eco;
    WCHAR cmd[MAX_PATH + 16];
    e.quiet_mode = TRUE;
    log_line(attached ? L"on the desktop %u ms after start (graphics ready at %u ms, desktop found at %u ms)"
                      : L"still not on the desktop %u ms after start (graphics ready at %u ms, desktop found at %u ms)",
             GetTickCount() - e.start_tick, e.gpu_ms, e.progman_ms);

    /* Housekeeping that can wait until the wallpaper shows. The startup
       task is registered again only on the first run, when the exe moved,
       or for a task from before -startup existed. */
    if (!e.screen[0]) {
        autostart_command(cmd);
        if (cfg.autostart && !str_ieq(cfg.autostart_exe, cmd) && autostart_apply(TRUE)) {
            str_copy(cfg.autostart_exe, cmd, MAX_PATH + 16);
            config_save(&cfg);
        }
        lock_refresh(); /* the screen saver copy follows this exe after an update */
    }

    SetPriorityClass(GetCurrentProcess(), BELOW_NORMAL_PRIORITY_CLASS);
    memset(&eco, 0, sizeof eco);
    eco.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
    eco.ControlMask = PROCESS_POWER_THROTTLING_EXECUTION_SPEED;
    eco.StateMask = PROCESS_POWER_THROTTLING_EXECUTION_SPEED;
    SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &eco, sizeof eco);
    SetCoalescableTimer(e.msg, 1, POLL_MS, NULL, 100);
    boot_sync();
}

/* Speed guard, once a second: a shader or moving model that keeps the graphics card busy
   more than GUARD_BUSY_PCT of the time for GUARD_SECS seconds in a row is
   drawn less often (kGuardFps).
   It drains the battery and spins up the fans otherwise, and a wallpaper
   should never be what makes the PC feel slow.
   The limit is high on purpose: a lightly loaded card lowers its own clock,
   so the same frame can measure 3x slower a few seconds later (FINDINGS).
   Only a card that stays half busy is really working hard. */
#define GUARD_BUSY_PCT 50
#define GUARD_SECS 5

static BOOL next_start(void);

/* A Steam scene may keep the card busy, but not lag: when fewer than nine in ten of its frames come in time for
   GUARD_SECS seconds in a row, the PC's fastest card draws it, now and the next time. Where it is drawn there already
   nothing is done: drawing it smaller was tried and didn't help, as its effects keep their own size (FINDINGS). */
static void scene_faster(void)
{
    log_line(L"%s shows only %u of %u frames a second here; the faster graphics card draws it now", cfg.current, e.fps,
             (UINT)(e.qpf / e.interval));
    scene_to_fast(cfg.current);
    if (!next_start()) { /* it plays on here until it is ready there */
        load_source(FALSE);
        poll(); /* its window now, not in half a second */
    }
}

/* ---- the next scene or video, made ready while this wallpaper plays on ----------- */

/* A scene takes a third of a second to open, a large one a second. It is opened, and its first frames are drawn unseen,
   while the wallpaper before it goes on moving; the change itself is then a matter of one frame. A scene not timed yet
   is timed meanwhile: NEXT_GOOD frames in a row in NEXT_EASY_PCT of the time there is, with the other wallpaper drawn
   too, and it keeps up. One that takes over NEXT_HOPELESS times as long as there is doesn't, even without the other
   (two that share a card at most double each other's time). When NEXT_BOTH_S didn't tell, the old wallpaper is held
   still for a moment and the new one timed alone, until ALONE_SURE frames in a row from the start came in time, or none
   of them, and otherwise for ALONE_S: then ALONE_PCT must have. One that lags goes to the fastest card before anyone
   sees it stutter; scene_guard finds the closer calls later.
   Opening it there only then made the wait twice as long. So a scene that shows no picture after NEXT_SPARE_MS, or
   whose first timed frames are slow, is opened on the fastest card meanwhile too: whichever it will be, it is ready. */
#define NEXT_SKIP 2 /* the first frames also load */
#define NEXT_GOOD 6
#define NEXT_EASY_PCT 70
#define NEXT_HOPELESS 3
#define NEXT_BOTH_S 0.3
#define NEXT_SPARE_MS 600
#define ALONE_SURE 5
#define ALONE_S 0.5
#define ALONE_PCT 75

static BOOL next_start(void)
{
    LARGE_INTEGER now;
    LUID luid;
    const WCHAR *id = cfg.current;
    Card card;
    const Source *s = source_for(kind_of(id));
    next_drop();
    if (!s->next_open || !e.running || !e.src || !gfx.dev || !gfx.sc || (gfx.fade && !e.fade_start) ||
        (e.losses >= 2 && str_ieq(id, e.lost_for)))
        return FALSE;
    card = card_for(id);
    e.next_elsewhere = gfx.card != card;
    e.next_alone = e.next_elsewhere; /* the other wallpaper is drawn on another card */
    e.spare = SPARE_NONE;
    if (e.next_elsewhere && !gfx_card(card, &luid))
        return FALSE;
    if (e.next_elsewhere)
        gfx_early(card);
    e.next_src = s;
    if (!s->next_open(id, e.next_elsewhere ? &luid : NULL))
        return FALSE;
    QueryPerformanceCounter(&now);
    e.next_since = now.QuadPart;
    e.next_n = e.next_good = e.next_all = 0;
    e.next_timed = s == &src_scene && !scene_was_fine(id) &&
                   (e.next_elsewhere ? card != CARD_FAST && gfx_faster_than(&luid) : gfx_has_faster());
    e.next = TRUE;
    return TRUE;
}

static void next_show(void)
{
    e.next_ready = TRUE;
    load_source(FALSE);
    if (e.src && e.src->again)
        e.src->again(); /* a setting may have changed meanwhile */
    if (!e.wall)
        poll(); /* another card: its window now, not in half a second */
}

static void next_slow(UINT us)
{
    if (us)
        log_line(L"%s takes %u ms a frame here; the faster graphics card will draw it", cfg.current, us / 1000);
    else
        log_line(L"%s is ready first on the faster graphics card, which will draw it", cfg.current);
    scene_to_fast(cfg.current);
    if (scene_spare_take()) {
        e.next_elsewhere = gfx.card != CARD_FAST;
        e.next_timed = e.hold = FALSE;
        e.spare = SPARE_NONE;
    } else if (!next_start()) {
        load_source(FALSE);
        poll();
    }
}

static void spare_open(void)
{
    LUID luid;
    BOOL other = gfx.card != CARD_FAST;
    e.spare = gfx_card(CARD_FAST, &luid) && scene_spare_open(cfg.current, other ? &luid : NULL) ? SPARE_OPEN : SPARE_FAILED;
    if (e.spare == SPARE_OPEN && other)
        gfx_early(CARD_FAST);
}

static void next_tick(void)
{
    LARGE_INTEGER now;
    UINT us = 0, room = 1000000 / cfg.fps;
    double s, at;
    NextState n, spare;
    QueryPerformanceCounter(&now);
    s = (double)(now.QuadPart - e.next_since) / (double)e.qpf;
    at = e.anim + s;
    n = e.next_src->next_step(at, &us);
    if (n == NEXT_FAILED) {
        load_source(FALSE); /* once more, or a built-in in its place (src_scene.c) */
        return;
    }
    if (e.spare == SPARE_OPEN && (spare = scene_spare_step(at)) != NEXT_WAIT) {
        e.spare = spare == NEXT_DREW ? SPARE_READY : SPARE_FAILED;
        if (spare == NEXT_FAILED)
            scene_spare_drop();
    }
    if (e.next_timed && e.spare == SPARE_NONE && !e.next_n && s * 1000 >= NEXT_SPARE_MS)
        spare_open();
    if (n != NEXT_DREW) {
        if (e.next_timed && !e.next_n && e.spare == SPARE_READY)
            next_slow(0); /* opened later, and there first */
        return;
    }
    if (!e.next_timed) {
        next_show();
        return;
    }
    if (++e.next_n <= NEXT_SKIP) {
        e.next_from = now.QuadPart;
        return;
    }
    if (e.spare == SPARE_NONE && us > room)
        spare_open();
    s = (double)(now.QuadPart - e.next_from) / (double)e.qpf;
    if (!e.next_alone) {
        e.next_good = us * 100 <= room * NEXT_EASY_PCT ? e.next_good + 1 : 0;
        if (e.next_good == NEXT_GOOD) {
            scene_is_fine(cfg.current);
            next_show();
        } else if (us > room * NEXT_HOPELESS && e.next_n > NEXT_SKIP + 1) {
            next_slow(us);
        } else if (s >= NEXT_BOTH_S) {
            e.next_alone = TRUE;
            e.hold = !e.next_elsewhere;
            e.next_from = now.QuadPart;
            e.next_good = e.next_all = 0;
        }
        return;
    }
    e.next_all++;
    e.next_good += us <= room;
    if (s < ALONE_S && (e.next_all < ALONE_SURE || (e.next_good && e.next_good < e.next_all)))
        return;
    if (e.next_good * 100 < e.next_all * ALONE_PCT) {
        e.hold = FALSE;
        next_slow(us);
    } else {
        scene_is_fine(cfg.current);
        next_show();
    }
}

/* The user, or the timer, chose another wallpaper. */
static void change_source(void)
{
    if (e.next && !e.error && str_ieq(e.shown, cfg.current)) { /* back to the one that still plays */
        next_drop();
    } else if (!next_start()) {
        load_source(FALSE);
    }
}

static void scene_guard(void)
{
    UINT want = (UINT)(e.qpf / e.interval);
    if (!e.running || !gfx.sc || !e.fps || e.fps * 10 >= want * 9) { /* 0: it is still loading */
        e.heavy = 0;
        return;
    }
    if (++e.heavy != GUARD_SECS || !gfx_has_faster()) /* asked once, not every few seconds */
        return;
    scene_faster();
}

static void speed_guard(void)
{
    UINT level;
    UINT n = gfx.gpu_n, us, pct;
    double per;

    if (e.next) { /* two are drawn, and cfg.current isn't the one that shows */
        e.heavy = 0;
        return;
    }
    gfx.gpu_n = 0;
    per = n ? gfx.gpu_sum / n : 0;
    gfx.gpu_sum = 0;
    if (e.src == &src_scene) {
        scene_guard();
        return;
    }
    if (!timed(e.src) || !e.running || n < 5 || !e.fps)
        return;
    us = (UINT)(per * 1e6);
    pct = (UINT)(per * e.fps * 100.0 + 0.5);
    if (!e.gpu_logged) {
        e.gpu_logged = TRUE;
        log_line(L"graphics card: %u us per frame at %ux%u, %u fps (%u%% busy)", us, gfx.bw, gfx.bh, e.fps, pct);
    }
    if (pct <= GUARD_BUSY_PCT) {
        e.heavy = 0;
        return;
    }
    if (++e.heavy < GUARD_SECS || e.ease >= GUARD_STEPS - 1)
        return;
    e.heavy = 0;
    for (level = e.ease + 1; level < GUARD_STEPS - 1 && kGuardFps[level] >= cfg.fps; level++)
        ; /* past those that change nothing: 30 fps when that is what is set */
    if (kGuardFps[level] >= cfg.fps)
        return;
    e.ease = level;
    log_line(L"%s keeps the graphics card %u%% busy (%u us per frame at %ux%u); now drawing at %u fps",
             cfg.current, pct, us, gfx.bw, gfx.bh, kGuardFps[level]);
    update_interval();
    e.gpu_logged = FALSE; /* log the cost at the new level too */
}

/* ---- a wallpaper per screen -------------------------------------------- */

/* Reads config.ini. In a -screen copy, cfg.current becomes the screen's own
   wallpaper; FALSE when it has none any more (the copy then stops). */
static BOOL read_config(void)
{
    const WCHAR *own;
    config_load(&cfg);
    if (!e.screen[0])
        return TRUE;
    own = config_wall_for(&cfg, e.screen);
    if (own == cfg.current || str_ieq(own, cfg.current))
        return FALSE;
    str_copy(cfg.current, own, MAX_PATH);
    return TRUE;
}

/* Works out what this process shows: the whole desktop, one screen (a
   -screen copy), or the screens without a wallpaper of their own (the
   engine). TRUE when that changed. Called at start, after a reload and when
   the screens change, not on every check. */
static BOOL area_update(void)
{
    static Screen all[SCREEN_MAX];
    RECT a, host;
    BOOL has = FALSE, none = FALSE, changed;
    int i, n;

    SetRectEmpty(&a);
    e.part_count = 0;
    if (e.screen[0]) {
        if (screens_find(e.screen, &a)) {
            has = TRUE;
            e.parts[e.part_count++] = a;
        } else {
            none = TRUE;
        }
    } else if (cfg.screen_count) {
        n = screens_list(all, SCREEN_MAX);
        for (i = 0; i < n; i++)
            if (str_ieq(config_wall_for(&cfg, all[i].id), cfg.current)) {
                UnionRect(&a, &a, &all[i].rc);
                e.parts[e.part_count++] = all[i].rc;
            }
        if (e.part_count == (UINT)n) { /* the screens with their own are not connected */
            SetRectEmpty(&a);
            e.part_count = 0;
        } else if (!e.part_count) {
            none = TRUE;
        } else {
            has = TRUE;
        }
    }
    changed = has != e.has_area || none != e.no_area || (has && !EqualRect(&a, &e.area));
    e.area = a;
    e.has_area = has;
    e.no_area = none;
    SetRectEmpty(&host);
    if (e.host && IsWindow(e.host))
        GetClientRect(e.host, &host);
    e.host_w = host.right;
    e.host_h = host.bottom;
    if (e.wall)
        gfx_screens(e.wall); /* the screens may have changed places inside the same area */
    if (changed)
        log_line(none ? L"nothing to show: every screen has its own wallpaper"
                      : has ? L"showing %d,%d %dx%d" : L"showing the whole desktop",
                 a.left, a.top, a.right - a.left, a.bottom - a.top);
    return changed;
}

static void kid_start(int i, BOOL paused)
{
    static WCHAR exe[MAX_PATH], cmd[MAX_PATH + SCREEN_ID_MAX + 64];
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    GetModuleFileNameW(NULL, exe, MAX_PATH);
    wsprintfW(cmd, L"\"%s\" -" SCREEN_FLAG L" \"%s\" %u %u", exe, kids[i].id, GetCurrentProcessId(), paused ? 1 : 0);
    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    si.dwFlags = QUIET_START;
    if (!CreateProcessW(exe, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) {
        log_line(L"could not start the copy for screen %s (%u)", kids[i].id, GetLastError());
        return;
    }
    CloseHandle(pi.hThread);
    kids[i].proc = pi.hProcess;
}

/* Starts a copy for each connected screen with its own wallpaper, and again
   for one that stopped while it is still wanted (at most 3 times a minute:
   a wallpaper that keeps crashing it isn't retried for ever). */
static void kids_sync(void)
{
    static Screen all[SCREEN_MAX];
    int n = 0, i, j, free_slot;
    DWORD t = GetTickCount();

    if (e.screen[0])
        return;
    for (i = 0; i < SCREEN_MAX; i++)
        if (kids[i].proc && WaitForSingleObject(kids[i].proc, 0) == WAIT_OBJECT_0) {
            CloseHandle(kids[i].proc);
            kids[i].proc = NULL;
        }
    if (cfg.screen_count)
        n = screens_list(all, SCREEN_MAX);
    for (j = 0; j < n; j++) {
        if (str_ieq(config_wall_for(&cfg, all[j].id), cfg.current))
            continue;
        free_slot = -1;
        for (i = 0; i < SCREEN_MAX; i++) {
            if (str_ieq(kids[i].id, all[j].id))
                break;
            if (free_slot < 0 && !kids[i].proc)
                free_slot = i;
        }
        if (i == SCREEN_MAX) {
            if (free_slot < 0)
                continue;
            i = free_slot;
            str_copy(kids[i].id, all[j].id, SCREEN_ID_MAX);
            kids[i].restarts = 0;
            kids[i].tick = t;
        } else if (kids[i].proc) {
            continue; /* running */
        } else {
            if (t - kids[i].tick > 60000)
                kids[i].restarts = 0;
            kids[i].tick = t;
            if (++kids[i].restarts > 3) {
                if (kids[i].restarts == 4)
                    log_line(L"the copy for screen %s keeps stopping", kids[i].id);
                continue;
            }
        }
        kid_start(i, e.user_paused);
    }
}

/* Cheap enough for every check: only a copy that stopped needs the full
   kids_sync. */
static void kids_check(void)
{
    int i;
    for (i = 0; i < SCREEN_MAX; i++)
        if (kids[i].proc && WaitForSingleObject(kids[i].proc, 0) == WAIT_OBJECT_0) {
            kids_sync();
            return;
        }
}

static void kids_post(UINT m, WPARAM w)
{
    int i;
    for (i = 0; i < SCREEN_MAX; i++)
        if (kids[i].proc) {
            HWND h = FindWindowW(APP L"_screen", kids[i].id);
            if (h)
                PostMessageW(h, m, w, 0);
        }
}

static void kids_stop(void)
{
    int i;
    kids_post(WM_CLOSE, 0);
    for (i = 0; i < SCREEN_MAX; i++)
        if (kids[i].proc) {
            if (WaitForSingleObject(kids[i].proc, 3000) != WAIT_OBJECT_0)
                TerminateProcess(kids[i].proc, 1);
            CloseHandle(kids[i].proc);
            kids[i].proc = NULL;
        }
}

static void set_paused(BOOL paused)
{
    e.user_paused = paused;
    kids_post(e.wm_pause, paused ? 1 : 0);
    update_state();
}

/* The screens changed (plugged in, unplugged, moved, resized). */
static void screens_changed(void)
{
    if (area_update() && e.web)
        load_source(FALSE); /* the page helper starts again on the new area */
    if (e.screen[0] && e.no_area)
        PostMessageW(e.msg, WM_CLOSE, 0, 0); /* our screen is gone */
    kids_sync();
}

/* Whether the window in front belongs to one of the user's "pause for apps"
   (config.h). The program's name is looked up only when the window in front
   changes; otherwise this is one GetForegroundWindow call per poll. */
static BOOL front_app_listed(void)
{
    static HWND last_win;
    static DWORD last_pid;
    static WCHAR name[MAX_PATH];
    HWND h = GetForegroundWindow();
    DWORD pid = 0;
    UINT i;

    if (!h)
        return FALSE;
    GetWindowThreadProcessId(h, &pid);
    if (h != last_win || pid != last_pid) {
        WCHAR path[MAX_PATH], cls[32];
        DWORD n = MAX_PATH;
        HANDLE p = NULL;
        name[0] = 0;
        GetClassNameW(h, cls, 32);
        /* The desktop and the taskbar belong to explorer.exe too, but using
           them isn't using File Explorer. */
        if (!str_ieq(cls, L"Progman") && !str_ieq(cls, L"WorkerW") && !str_ieq(cls, L"Shell_TrayWnd") &&
            !str_ieq(cls, L"Shell_SecondaryTrayWnd"))
            p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        if (p) {
            if (QueryFullProcessImageNameW(p, 0, path, &n))
                str_copy(name, path_file(path), MAX_PATH);
            CloseHandle(p);
        }
        last_win = h;
        last_pid = pid;
    }
    if (!name[0])
        return FALSE;
    for (i = 0; i < cfg.pause_app_count; i++)
        if (str_ieq(name, cfg.pause_app[i]))
            return TRUE;
    return FALSE;
}

/* ---- rotation (config.h: rot_*) ---------------------------------------- */

/* Starts the wait for the next change again from now. */
static void rot_touch(void)
{
    config_rotated(NULL);
    cfg.rot_changed = config_minutes();
}

/* Every poll, but only arithmetic: the files are looked at when it's due. A
   change waits while the wallpaper is paused, so it happens when it can be
   seen. Only the engine rotates, never a -screen copy. */
static void rot_check(void)
{
    UINT now;
    if (e.screen[0] || !cfg.rot_on || !cfg.rot_every || cfg.rot_count < 2 || e.rot_posted)
        return;
    now = config_minutes();
    if (!cfg.rot_changed || now < cfg.rot_changed) { /* never counted yet, or the clock went back */
        rot_touch();
        return;
    }
    if (now - cfg.rot_changed < cfg.rot_every)
        return;
    if (e.user_paused || e.locked || e.display_off)
        return;
    if (e.status != ST_RUNNING && e.status != ST_STILL && e.status != ST_DRAWN && e.status != ST_ERROR)
        return;
    e.rot_posted = TRUE; /* not from inside poll: reload() polls itself */
    PostMessageW(e.msg, WM_ROTATE, 0, 0);
}

/* The next wallpaper in the rotation, now (also from the tray, paused or not). */
static void reload(void);
static void rotate_now(void)
{
    static WCHAR disk[MAX_PATH];
    const WCHAR *next;
    e.rot_posted = FALSE;
    config_current_on_disk(disk);
    if (!str_ieq(disk, cfg.current)) { /* the user just chose one: that wins, and the wait starts again */
        reload();
        return;
    }
    next = rot_next(&cfg);
    if (!next) { /* fewer than two still exist: try again after another wait */
        rot_touch();
        return;
    }
    log_line(L"rotation: %s", next);
    config_rotated(next);
    e.rotating = TRUE;
    reload();
    e.rotating = FALSE;
}

static void poll(void)
{
    /* SendMessageTimeout and CreateWindow dispatch incoming messages while
       they wait, which could re-enter here and attach twice. */
    LARGE_INTEGER now;
    RECT rc;
    if (e.polling)
        return;
    e.polling = TRUE;

    if (e.parent && WaitForSingleObject(e.parent, 0) == WAIT_OBJECT_0) {
        PostMessageW(e.msg, WM_CLOSE, 0, 0); /* the engine stopped */
        e.polling = FALSE;
        return;
    }
    kids_check();
    web_check();
    if (!gfx.dev && !e.still && !e.web)
        load_source(FALSE); /* creates the device, e.g. once the GPU is ready at sign-in */
    if (e.wall && (!IsWindow(e.host) || !IsWindow(e.wall)))
        wall_detach(); /* Explorer restarted */
    if (!e.quiet_mode) { /* still starting: note when each piece became ready */
        DWORD t = GetTickCount() - e.start_tick;
        if (!e.gpu_ms && gfx.dev)
            e.gpu_ms = t ? t : 1;
        if (!e.progman_ms && FindWindowW(L"Progman", NULL))
            e.progman_ms = t ? t : 1;
    }
    if (!e.wall && gfx.dev && wall_attach() && !e.quiet_mode)
        start_quiet(TRUE);
    if (!e.quiet_mode && GetTickCount() - e.start_tick > 60000)
        start_quiet(FALSE); /* never wait at full speed for long */
    if (e.wall) {
        GetClientRect(e.host, &rc);
        if (rc.right != e.host_w || rc.bottom != e.host_h)
            screens_changed(); /* the desktop changed size: the screens did too */
    }
    if (e.wall && e.no_area)
        wall_detach();
    if (e.wall) {
        RECT have;
        desktop_area_in(e.host, e.has_area ? &e.area : NULL, &rc);
        GetWindowRect(e.wall, &have);
        MapWindowPoints(NULL, e.host, (POINT *)&have, 2);
        if (!EqualRect(&rc, &have)) {
            UINT w = rc.right - rc.left, h = rc.bottom - rc.top;
            SetWindowPos(e.wall, NULL, rc.left, rc.top, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
            gfx_screens(e.wall);
            if (w == gfx.ww && h == gfx.wh)
                ; /* only moved */
            else if (gfx_resize(w, h, want_scale()))
                render(FALSE, TRUE);
            else
                wall_detach();
        }
    }
    if (e.wall)
        desktop_keep_order(e.wall, e.icons, e.screen[0] != 0);
    e.covered = FALSE;
    if (((e.wall && e.info.animated) || e.web) && cfg.pause_covered && !e.locked && !e.display_off) {
        if (!e.part_count) {
            e.covered = desktop_covered(e.msg);
        } else { /* covered when each of its screens is */
            UINT i;
            for (i = 0; i < e.part_count && desktop_covered_area(e.msg, &e.parts[i]); i++)
                ;
            e.covered = i == e.part_count;
        }
    }
    e.app_front = cfg.pause_app_count && ((e.wall && e.info.animated) || e.web) && !e.locked && !e.display_off &&
                  front_app_listed();
    if (e.src && e.src->failed && e.src->failed()) {
        if (gfx.dev && ID3D11Device_GetDeviceRemovedReason(gfx.dev) != S_OK) {
            e.lost = TRUE; /* the graphics card was reset: start over below */
        } else if (e.src == &src_scene) {
            load_source(FALSE); /* once more, or a built-in in its place (src_scene.c) */
        } else {
            log_line(L"playback of %s failed", cfg.current);
            load_source(TRUE);
        }
    }

    QueryPerformanceCounter(&now);
    if (now.QuadPart - e.fps_since >= e.qpf) {
        e.fps = (UINT)(e.frames * e.qpf / (now.QuadPart - e.fps_since));
        e.frames = 0;
        e.fps_since = now.QuadPart;
        speed_guard();
    }

    update_state();
    if (e.next && !e.running) { /* paused: nobody sees the old one move */
        e.next_ready = TRUE;
        load_source(FALSE);
    }
    rot_check();
    if (!e.screen[0] && (e.wall || e.still || e.web || e.no_area)) /* it goes above the wallpaper */
        clock_poll(e.msg, !e.locked && !e.display_off);
    if (e.lost)
        recover();
    trim_memory();
    e.polling = FALSE;
}

/* Ctrl+Alt+L: see lock_now(). Another app may own the keys already. */
static void update_hotkey(void)
{
    static BOOL on;
    if (e.screen[0])
        return;
    if (cfg.lock_hotkey == on)
        return;
    if (cfg.lock_hotkey) {
        on = RegisterHotKey(e.msg, 1, LOCK_HOTKEY_MODS | MOD_NOREPEAT, LOCK_HOTKEY_KEY);
        if (!on)
            log_line(L"Ctrl+Alt+L is already used by another app (%u)", GetLastError());
    } else {
        UnregisterHotKey(e.msg, 1);
        on = FALSE;
    }
}

/* The model that is showing has to be opened again to stand as it is set up
   now: one that stands still kept only its picture, and one that no longer
   moves gives its memory back. Otherwise it goes on from where it is
   (src_model.c, md_again). */
static BOOL model_anew(const Pose *was)
{
    return memcmp(was, &source_pose, sizeof *was) &&
           (!e.info.animated || (!e.info.moves && source_pose.v[POSE_MOVE] == MOVE_STATIC));
}

static void reload(void)
{
    WCHAR prev[MAX_PATH];
    UINT scale = cfg.scale, speed = cfg.speed, bright = cfg.brightness;
    BOOL low = cfg.low_power, net = cfg.web_internet;
    UINT fps = cfg.fps, rot_every = cfg.rot_every;
    Fit fit = cfg.fit;
    BOOL moved, rot_was_on = cfg.rot_on, aloud = cfg.own_sound;
    UINT look = cfg.model_look;
    Pose pose = source_pose;

    str_copy(prev, cfg.current, MAX_PATH);
    if (!read_config()) {
        PostMessageW(e.msg, WM_CLOSE, 0, 0); /* a -screen copy whose screen shows the rest again */
        return;
    }
    if (!e.screen[0] && !e.rotating && cfg.rot_on &&
        (!str_ieq(prev, cfg.current) || !rot_was_on || rot_every != cfg.rot_every))
        rot_touch(); /* the user chose a wallpaper or changed the timing: a full wait from now */
    moved = area_update();
    if (!e.screen[0]) {
        UINT i;
        for (i = 0; i < SCREEN_MAX; i++)
            if (!kids[i].proc)
                kids[i].id[0] = 0; /* a fresh choice: start counting restarts again */
        kids_sync();
        kids_post(e.wm_reload, 0);
    }
    update_hotkey();
    source_fit = cfg.fit;
    source_dim = 1.0f - cfg.brightness / 100.0f;
    source_speed = cfg.speed / 100.0f;
    source_fps = cfg.fps;
    source_breath = cfg.breath;
    source_ultra = cfg.scene_ultra;
    source_sound = cfg.scene_sound;
    source_media = cfg.scene_media;
    source_aloud = cfg.own_sound;
    source_model(cfg.current, FALSE, cfg.model_look);
    if (!e.screen[0])
        clock_config(&cfg);
    if (e.web && str_ieq(prev, cfg.current) && !moved && net == cfg.web_internet && fps == cfg.fps) {
        HWND h = web_window();
        if (bright != cfg.brightness && h)
            PostMessageW(h, e.wm_web_bright, cfg.brightness, 0);
        if (h) /* the page's own settings may have changed (props.h); it checks */
            PostMessageW(h, e.wm_web_props, 0, 0);
    } else if (e.web) {
        load_source(FALSE); /* another page, area, internet setting or frame cap: the helper starts again */
    } else if (e.still && str_ieq(prev, cfg.current)) {
        if (fit != cfg.fit || bright != cfg.brightness)
            load_source(FALSE); /* hand the picture over again with the new look */
    } else if (low != cfg.low_power && !e.still) {
        e.losses = 0; /* resets on the one say nothing about the other */
        rebuild();    /* move to the other GPU */
    } else if (!str_ieq(prev, cfg.current) || (e.error && kind_of(cfg.current) != KIND_UNKNOWN) ||
               (aloud != cfg.own_sound && (e.src == &src_video || e.src == &src_scene)) || /* their helpers are told at the start */
               (e.src == &src_model && (look != cfg.model_look || model_anew(&pose)))) {
        if (str_ieq(prev, cfg.current))
            load_source(FALSE);
        else
            change_source();
    } else {
        if (e.src == &src_model)
            e.info.interactive = source_pose.v[POSE_MOVE] == MOVE_MOUSE; /* may have changed without opening it again */
        update_interval();
        if (scale != cfg.scale && gfx.sc && !gfx_resize(gfx.ww, gfx.wh, want_scale()))
            wall_detach();
        if (e.src && e.src->again)
            e.src->again();
        unsettle();
        if (speed != cfg.speed && e.running && e.src && e.src->play)
            e.src->play(TRUE); /* applies the new playback rate */
        render(FALSE, TRUE);   /* fit, brightness, quality */
    }
    if (e.running)
        update_interval();
    poll();
    boot_sync(); /* "Start with Windows" or the look may have changed */
}

/* From the tray menu: the wallpaper for every screen. */
static void select_wallpaper(const WCHAR *id)
{
    config_set_wall(&cfg, NULL, id);
    config_save(&cfg);
    if (cfg.rot_on)
        rot_touch();
    area_update();
    change_source();
    kids_post(e.wm_reload, 0); /* the copies see they aren't needed and stop */
}

static void menu_label(WCHAR *out, const WCHAR *name, const WCHAR *suffix)
{
    int n = 0;
    for (; *name && n < MAX_PATH - 2; name++) { /* '&' is a menu accelerator: double it */
        if (*name == '&')
            out[n++] = '&';
        out[n++] = *name;
    }
    out[n] = 0;
    str_cat(out, suffix, MAX_PATH + 32);
}

/* An open menu runs a message loop of its own, which would stop the frames:
   it gets a thread for as long as it is open. */
static struct {
    BOOL open;
    POINT at;
} menu;

static DWORD WINAPI menu_thread(void *param)
{
    HMENU m = (HMENU)param;
    /* A menu belongs to a window of the thread that shows it. */
    HWND h = CreateWindowExW(WS_EX_TOOLWINDOW, L"Static", NULL, WS_POPUP, 0, 0, 0, 0, NULL, NULL,
                             GetModuleHandleW(NULL), NULL);
    UINT cmd = 0;
    if (h) {
        SetForegroundWindow(h); /* else a click elsewhere wouldn't close the menu */
        cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_NONOTIFY, menu.at.x, menu.at.y, 0, h, NULL);
        if (cmd)
            SetForegroundWindow(e.msg); /* stay in front, so a window we open now does too */
        DestroyWindow(h);
    }
    PostMessageW(e.msg, WM_MENU_DONE, cmd, (LPARAM)m);
    return 0;
}

static void tray_menu(void)
{
    WCHAR label[MAX_PATH + 32];
    HMENU m;
    HANDLE t;
    UINT i, cur = 0;

    if (menu.open)
        return;
    GetCursorPos(&menu.at);
    m = CreatePopupMenu();
    for (i = 0; i < g_builtin_count; i++) {
        menu_label(label, g_builtins[i].name, g_builtins[i].interactive ? L"  \x00B7  interactive" : L"");
        AppendMenuW(m, MF_STRING, CMD_BUILTIN + i, label);
        if (str_ieq(cfg.current, g_builtins[i].id))
            cur = CMD_BUILTIN + i;
    }
    if (cfg.lib_count)
        AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    for (i = 0; i < cfg.lib_count; i++) {
        static WCHAR title[64]; /* a package's own title, read only when the menu opens */
        Kind k = kind_of(cfg.lib[i]);
        BOOL titled = k != KIND_CUSTOM_SHADER && import_title(cfg.lib[i], title, 64);
        menu_label(label, titled ? title : path_file(cfg.lib[i]), L"");
        AppendMenuW(m, MF_STRING, CMD_LIBRARY + i, label);
        if (str_ieq(cfg.current, cfg.lib[i]))
            cur = CMD_LIBRARY + i;
    }
    if (cur)
        CheckMenuRadioItem(m, CMD_BUILTIN, CMD_LIBRARY + LIB_MAX, cur, MF_BYCOMMAND);
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    if (cfg.rot_on && cfg.rot_count >= 2)
        AppendMenuW(m, MF_STRING, CMD_NEXT, L"Next wallpaper");
    AppendMenuW(m, MF_STRING, CMD_ADD, L"Add wallpaper\x2026");
    AppendMenuW(m, MF_STRING, CMD_SETTINGS, L"Settings\x2026");
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    AppendMenuW(m, MF_STRING | (e.user_paused ? MF_CHECKED : 0), CMD_PAUSE, L"Pause");
    AppendMenuW(m, MF_STRING | (cfg.autostart ? MF_CHECKED : 0), CMD_AUTOSTART, L"Start with Windows");
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    AppendMenuW(m, MF_STRING, CMD_EXIT, L"Exit");
    SetMenuDefaultItem(m, CMD_SETTINGS, FALSE);

    menu.open = TRUE;
    t = CreateThread(NULL, 0, menu_thread, m, 0, NULL);
    if (t)
        CloseHandle(t);
    else
        PostMessageW(e.msg, WM_MENU_DONE, 0, (LPARAM)m);
}

static void menu_done(HMENU m, UINT cmd)
{
    DestroyMenu(m);
    menu.open = FALSE;
    if (cmd >= CMD_BUILTIN && cmd < CMD_BUILTIN + g_builtin_count) {
        select_wallpaper(g_builtins[cmd - CMD_BUILTIN].id);
    } else if (cmd >= CMD_LIBRARY && cmd < CMD_LIBRARY + cfg.lib_count) {
        WCHAR id[MAX_PATH];
        str_copy(id, cfg.lib[cmd - CMD_LIBRARY], MAX_PATH);
        select_wallpaper(id);
    } else if (cmd == CMD_NEXT) {
        rotate_now();
    } else if (cmd == CMD_PAUSE) {
        set_paused(!e.user_paused);
    } else if (cmd == CMD_AUTOSTART) {
        BOOL on = !cfg.autostart;
        if (autostart_apply(on)) {
            cfg.autostart = on;
            if (on)
                autostart_command(cfg.autostart_exe);
            config_save(&cfg);
            boot_sync();
        }
    } else if (cmd == CMD_ADD) {
        spawn_self(L"-add");
    } else if (cmd == CMD_SETTINGS) {
        spawn_self(L"-settings");
    } else if (cmd == CMD_EXIT) {
        /* Put back Windows' grace period if the settings window set it to 0
           ("Ask for PIN right away"). Re-read: the engine doesn't reload for
           lock screen settings. A separate process asks for admin rights. */
        config_load(&cfg);
        if (cfg.grace_before[0])
            spawn_self_quiet(L"-" GRACE_RESTORE_FLAG);
        deskwall_restore(); /* the user's own Windows background */
        DestroyWindow(e.msg);
    }
}

/* ---- window procedures ------------------------------------------------- */

static LRESULT CALLBACK wall_proc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    switch (m) {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: ValidateRect(h, NULL); return 0;
    case WM_NCHITTEST: return HTTRANSPARENT;
    case WM_DESTROY:
        if (h == e.wall) { /* destroyed by Explorer, not by us */
            gfx_detach();
            e.wall = e.host = e.icons = NULL;
        }
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

static LRESULT CALLBACK msg_proc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (m && m == e.wm_reload) {
        reload();
        return 0;
    }
    if (m && m == e.wm_status) {
        return (LRESULT)e.status | ((LRESULT)(e.running ? e.fps : 0) << 8) | ((LRESULT)gfx.bw << 24) |
               ((LRESULT)gfx.bh << 40) | ((LRESULT)e.ease << 56);
    }
    if (m && m == e.wm_pause) {
        set_paused(w == 2 ? !e.user_paused : w != 0);
        return 0;
    }
    if (m && m == e.wm_update) {
        tell_update((UINT)w);
        return 0;
    }
    if (m && m == e.wm_taskbar) { /* Explorer restarted */
        tray(NIM_ADD);
        poll();
        return 0;
    }
    switch (m) {
    case WM_ROTATE:
        rotate_now();
        return 0;
    case WM_MENU_DONE:
        menu_done((HMENU)l, (UINT)w);
        return 0;
    case WM_HOTKEY:
        if (w == 1 && lock_now()) {
            e.lock_waited = 0;
            SetTimer(h, 2, 100, NULL);
        }
        return 0;
    case WM_TIMER:
        if (w == BOOT_TIMER) {
            KillTimer(h, BOOT_TIMER);
            spawn_self_quiet(L"-bootstill");
            return 0;
        }
        if (w == UPDATE_TIMER) {
            /* -update itself checks at most once a day; this only gives it
               the chance, also on a PC that sleeps instead of restarting. */
            SetTimer(h, UPDATE_TIMER, UPDATE_EVERY_MS, NULL);
            if (cfg.update_check)
                spawn_self_quiet(L"-" UPDATE_FLAG);
            return 0;
        }
        if (w == CLOCK_TIMER) {
            clock_timer(h);
            return 0;
        }
        if (w == 2) {
            e.lock_waited += 100;
            if (lock_check(e.lock_waited))
                KillTimer(h, 2);
            return 0;
        }
        poll();
        return 0;
    case WM_DISPLAYCHANGE:
        screens_changed();
        poll();
        boot_sync(); /* the picture is made at the size of the desktop */
        return 0;
    case WM_WTSSESSION_CHANGE:
        if (w == WTS_SESSION_LOCK) {
            e.locked = TRUE;
            lock_note_locked();
        }
        if (w == WTS_SESSION_UNLOCK) e.locked = FALSE;
        if (w == WTS_SESSION_LOCK || w == WTS_SESSION_UNLOCK)
            log_line(w == WTS_SESSION_LOCK ? L"PC locked" : L"PC unlocked");
        poll();
        return 0;
    case WM_POWERBROADCAST:
        if (w == PBT_POWERSETTINGCHANGE) {
            POWERBROADCAST_SETTING *s = (POWERBROADCAST_SETTING *)l;
            DWORD v = *(DWORD *)s->Data;
            if (!memcmp(&s->PowerSetting, &kDisplayState, sizeof(GUID))) e.display_off = v == 0;
            if (!memcmp(&s->PowerSetting, &kPowerSource, sizeof(GUID))) e.on_battery = v != 0;
            poll();
        }
        return TRUE;
    case WM_TRAY:
        if (LOWORD(l) == WM_RBUTTONUP || LOWORD(l) == WM_CONTEXTMENU)
            tray_menu();
        else if (LOWORD(l) == WM_LBUTTONUP)
            spawn_self(L"-settings");
        else if (LOWORD(l) == NIN_BALLOONUSERCLICK)
            spawn_self(e.notice_crash ? L"-settings" : L"-" UPDATE_FLAG L" open"); /* tell_update, tell_crash */
        return 0;
    case WM_CLOSE:
        /* wParam ENGINE_STOP_BY_USER: stopped in Settings by the user, who is
           done with livewall for now. -quit (updates, rebuilds) and shutting
           down keep the sign-in picture. */
        if (w == ENGINE_STOP_BY_USER && !e.screen[0])
            deskwall_restore();
        DestroyWindow(h);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

/* ---- entry ------------------------------------------------------------- */

/* The engine and its -screen copies. quiet: never open a window. */
static void run(BOOL quiet)
{
    HINSTANCE inst = GetModuleHandleW(NULL);
    HPOWERNOTIFY pn1, pn2;
    LARGE_INTEGER f;
    WNDCLASSW wc;
    BOOL first = FALSE;
    MSG m;

    e.start_tick = GetTickCount();
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    allow_dark_menus();
    /* Below-normal priority and EcoQoS come once the wallpaper is on the
       desktop (start_quiet), so they don't slow down the start. */

    if (e.screen[0]) {
        if (!read_config()) {
            CoUninitialize();
            return; /* this screen shows the same as the rest now */
        }
    } else {
        first = !config_load(&cfg);
        if (first)
            config_save(&cfg); /* the startup task is added once the wallpaper shows (start_quiet) */
        if (quiet && cfg.rot_on && !cfg.rot_every && cfg.rot_count >= 2) { /* "Each sign-in" */
            const WCHAR *next = rot_next(&cfg);
            if (next) {
                log_line(L"rotation at sign-in: %s", next);
                config_rotated(next);
                config_load(&cfg);
            }
        }
    }
    area_update();

    QueryPerformanceFrequency(&f);
    e.qpf = f.QuadPart;
    e.fps_since = 0;
    /* High-resolution timer without raising the system-wide timer rate. */
    e.timer = CreateWaitableTimerExW(NULL, NULL, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    if (!e.timer)
        e.timer = CreateWaitableTimerW(NULL, FALSE, NULL);

    memset(&wc, 0, sizeof wc);
    wc.hInstance = inst;
    wc.lpfnWndProc = wall_proc;
    wc.lpszClassName = APP L"_wall";
    RegisterClassW(&wc);
    wc.lpfnWndProc = msg_proc;
    wc.lpszClassName = e.screen[0] ? APP L"_screen" : ENGINE_CLASS;
    RegisterClassW(&wc);
    e.wm_taskbar = RegisterWindowMessageW(L"TaskbarCreated");
    e.wm_reload = RegisterWindowMessageW(MSG_RELOAD);
    e.wm_status = RegisterWindowMessageW(MSG_STATUS);
    e.wm_pause = RegisterWindowMessageW(MSG_PAUSE);
    e.wm_web_pause = RegisterWindowMessageW(MSG_WEB_PAUSE);
    e.wm_web_bright = RegisterWindowMessageW(MSG_WEB_BRIGHT);
    e.wm_web_props = RegisterWindowMessageW(MSG_WEB_PROPS);
    e.wm_update = RegisterWindowMessageW(MSG_UPDATE);
    e.msg = CreateWindowExW(WS_EX_TOOLWINDOW, wc.lpszClassName, e.screen[0] ? e.screen : APP, WS_POPUP, 0, 0, 0, 0,
                            NULL, NULL, inst, NULL);
    update_hotkey();
    if (!e.screen[0])
        clock_config(&cfg);

    e.icon = make_app_icon(GetSystemMetrics(SM_CXSMICON));
    e.status = ST_WAITING;
    tray(NIM_ADD);
    tell_crash();
    if (e.screen[0])
        log_line(L"screen %s: %s", e.screen, cfg.current);
    else
        log_line(L"engine started: %s (%u ms)", cfg.current, GetTickCount() - e.start_tick);

    load_source(FALSE); /* a still picture never even creates a graphics device */
    if (gfx.dev)
        e.gpu_ms = GetTickCount() - e.start_tick + 1;
    if (!gfx.dev && !e.still && !e.web)
        log_line(L"Direct3D 11 is not available yet; will retry");

    WTSRegisterSessionNotification(e.msg, NOTIFY_FOR_THIS_SESSION);
    pn1 = RegisterPowerSettingNotification(e.msg, &kDisplayState, DEVICE_NOTIFY_WINDOW_HANDLE);
    pn2 = RegisterPowerSettingNotification(e.msg, &kPowerSource, DEVICE_NOTIFY_WINDOW_HANDLE);
    SetCoalescableTimer(e.msg, 1, STARTUP_POLL_MS, NULL, 0);
    if (!e.screen[0])
        SetTimer(e.msg, UPDATE_TIMER, UPDATE_FIRST_MS, NULL); /* not during sign-in */
    kids_sync();
    poll();
    if ((e.still || e.web) && !e.quiet_mode)
        start_quiet(TRUE); /* a still picture never attaches a window */
    if (first && !quiet)
        spawn_self(L"-settings"); /* first launch by the user: show what it is */

    /* Sleep until the frame timer fires or a message arrives. */
    for (;;) {
        DWORD n = e.running ? 1 : 0;
        DWORD r = MsgWaitForMultipleObjectsEx(n, &e.timer, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        if (n && r == WAIT_OBJECT_0 && e.running) {
            LARGE_INTEGER now;
            if (e.next)
                next_tick(); /* first: the last frame asked for is finished by now */
            render(TRUE, FALSE);
            if (e.lost) {
                recover();
            } else {
                QueryPerformanceCounter(&now);
                e.due += e.interval;
                if (e.due < now.QuadPart)
                    e.due = now.QuadPart + e.interval; /* fell behind: don't catch up */
                arm_timer(e.due);
            }
        }
        while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) {
            if (m.message == WM_QUIT)
                goto done;
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
    }

done:
    log_line(e.screen[0] ? L"screen %s: stopped" : L"engine stopped", e.screen);
    kids_stop();
    UnregisterPowerSettingNotification(pn1);
    UnregisterPowerSettingNotification(pn2);
    WTSUnRegisterSessionNotification(e.msg);
    tray(NIM_DELETE);
    web_stop();
    clock_close();
    next_drop();
    gfx_early_end();
    if (e.src)
        e.src->close();
    wall_detach();
    gfx_free();
    if (e.icon)
        DestroyIcon(e.icon);
    CoUninitialize();
}

/* quiet: started by the sign-in task (-startup): never open a window. */
void engine_run(BOOL quiet)
{
    HANDLE mutex = CreateMutexW(NULL, TRUE, ENGINE_MUTEX);
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        /* Already running. Opened again by the user: show settings.
           Started again at sign-in: nothing to do. */
        if (mutex)
            CloseHandle(mutex);
        if (!quiet)
            settings_run(SETTINGS_MAIN);
        return;
    }
    run(quiet);
    ReleaseMutex(mutex);
    CloseHandle(mutex);
}

int engine_run_screen(const WCHAR *id, DWORD parent, BOOL paused)
{
    str_copy(e.screen, id, SCREEN_ID_MAX);
    e.parent = OpenProcess(SYNCHRONIZE, FALSE, parent);
    if (!e.screen[0] || !e.parent)
        return 1;
    e.user_paused = paused;
    run(TRUE);
    CloseHandle(e.parent);
    return 0;
}
