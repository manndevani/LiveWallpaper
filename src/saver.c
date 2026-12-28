/* saver.c - livewall as a Windows screen saver.
 *
 *   livewall.scr /s           full screen, until a key, a click or the mouse moves
 *   livewall.scr /p <hwnd>    the small preview in Windows' Screen Saver Settings
 *   livewall.scr /p <hwnd> <screen id>   the same, with that screen's own wallpaper:
 *                             /s starts one for each screen that has its own
 *   livewall.scr /c, no args  open livewall's settings on the Lock screen tab
 *
 * It draws the lock screen wallpaper (or the desktop one) with the same
 * sources as the engine. It never asks for a password: when "Ask for
 * password" is on, Windows locks the PC as this window closes, and the
 * normal Windows sign-in screen does the checking. */
#include "common.h"
#include "config.h"
#include "source.h"
#include "settings.h"
#include "lock.h"
#include "screens.h"

#define MOVE_PX 10     /* mouse movement that ends the screen saver */
#define GRACE_MS 600   /* ignore movement and keys right after starting (the Preview click, the shortcut keys) */

static Config cfg; /* large: keep it off the stack */

static const GUID kDisplayState = {0x6fe69556, 0x704a, 0x47a0, {0x8f, 0x24, 0xc2, 0x8d, 0x93, 0x6f, 0xda, 0x47}};

static struct {
    HWND wnd;
    BOOL preview;
    BOOL have_pos, display_off, animate, lost;
    BOOL trimmed;
    BOOL shown;    /* a frame of the wallpaper is up: a video's first one takes a moment */
    BOOL shortcut; /* started by the lock shortcut (Ctrl+Alt+L) */
    BOOL closing;  /* input came during Windows' grace period: closing when it ends */
    POINT start;
    DWORD started;
    WCHAR screen[SCREEN_ID_MAX]; /* show this screen's own wallpaper; empty: the main one */
    HWND box[SCREEN_MAX];        /* where the copies for screens with their own wallpaper draw */
    int boxes;
    const Source *src;
    SourceInfo info;
    LONGLONG qpf, last;
    double anim;
} v;

/* Ends the screen saver. When the PC asks for a password, Windows locks it
   as this process ends: it switches from the screen saver's own locked
   desktop straight to the lock screen, so the desktop never shows. livewall
   doesn't lock anything itself here. Started by the shortcut, the only gap is
   Windows' grace period, so input that comes inside it keeps the wallpaper
   up until the grace period is over (the engine also checks afterwards). */
static void finish(void)
{
    DWORD elapsed, grace;
    if (v.preview || v.closing)
        return;
    elapsed = GetTickCount() - v.started;
    grace = v.shortcut ? lock_grace_ms() : 0;
    if (grace && elapsed < grace + 500) { /* 500 ms: Windows starts counting before we run */
        v.closing = TRUE;
        SetTimer(v.wnd, 1, grace + 500 - elapsed, NULL);
        log_line(L"screen saver: input during the grace period, closing in %u ms", grace + 500 - elapsed);
        return;
    }
    PostMessageW(v.wnd, WM_CLOSE, 0, 0);
}

static void monitors_changed(void);

#ifdef LW_TEST_SCREENS
/* Test builds: LW_TEST_SAVER is a set of letters. s: half the width at first,
   as if a monitor came on later; b: on battery; l: the display counts as lit. */
static BOOL test_wants(WCHAR what)
{
    WCHAR t[8] = L"";
    int i;
    GetEnvironmentVariableW(L"LW_TEST_SAVER", t, 8);
    for (i = 0; t[i] && t[i] != what; i++)
        ;
    return t[i] != 0;
}
#endif

static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    switch (m) {
    case WM_SETCURSOR:
        if (!v.preview) {
            SetCursor(NULL);
            return TRUE;
        }
        break;
    case WM_MOUSEMOVE:
        if (!v.preview) {
            POINT p;
            GetCursorPos(&p);
            if (!v.have_pos || GetTickCount() - v.started < GRACE_MS) {
                v.start = p;
                v.have_pos = TRUE;
            } else if (p.x - v.start.x > MOVE_PX || v.start.x - p.x > MOVE_PX || p.y - v.start.y > MOVE_PX ||
                       v.start.y - p.y > MOVE_PX) {
                finish();
            }
        }
        return 0;
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
        /* Keys still held from the lock shortcut repeat; only a new press counts. */
        if ((l & (1 << 30)) || GetTickCount() - v.started < GRACE_MS)
            return 0;
        finish();
        return 0;
    case WM_LBUTTONDOWN:
    case WM_RBUTTONDOWN:
    case WM_MBUTTONDOWN:
    case WM_XBUTTONDOWN:
    case WM_MOUSEWHEEL:
        finish();
        return 0;
    case WM_ACTIVATEAPP:
        if (!w && GetTickCount() - v.started > GRACE_MS)
            finish();
        break;
    case WM_SYSCOMMAND:
        if (!v.preview && ((w & 0xFFF0) == SC_SCREENSAVE || (w & 0xFFF0) == SC_CLOSE))
            return 0;
        break;
    case WM_DISPLAYCHANGE:
        if (!v.preview)
            monitors_changed();
        return 0;
    case WM_POWERBROADCAST:
        if (w == PBT_POWERSETTINGCHANGE) {
            const POWERBROADCAST_SETTING *ps = (const POWERBROADCAST_SETTING *)l;
            if (IsEqualGUID(&ps->PowerSetting, &kDisplayState) && ps->DataLength >= sizeof(DWORD))
                v.display_off = *(const DWORD *)ps->Data == 0;
#ifdef LW_TEST_SCREENS
            if (test_wants('l'))
                v.display_off = FALSE;
#endif
        }
        return TRUE;
    case WM_TIMER:
        if (w == 1) { /* the grace period is over: Windows will now lock as we close */
            KillTimer(h, 1);
            PostMessageW(h, WM_CLOSE, 0, 0);
        }
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

/* Shows the first built-in instead of a wallpaper that doesn't work. */
static BOOL open_builtin(void)
{
    memset(&v.info, 0, sizeof v.info);
    v.src = &src_shader;
    return v.src->open(g_builtins[0].id, &v.info);
}

/* The timer fires at the next frame's time, `every` after the last one's (due). Fell behind: don't catch up. */
static void next_frame(HANDLE timer, LARGE_INTEGER *due, LONGLONG every)
{
    LARGE_INTEGER now, rel;
    QueryPerformanceCounter(&now);
    due->QuadPart += every;
    if (due->QuadPart < now.QuadPart)
        due->QuadPart = now.QuadPart + every;
    rel.QuadPart = -max((due->QuadPart - now.QuadPart) * 10000000 / v.qpf, 1);
    SetWaitableTimer(timer, &rel, 0, NULL, NULL, FALSE);
}

static void render(BOOL force)
{
    LARGE_INTEGER now;
    FrameInfo f;
    double dt;
    QueryPerformanceCounter(&now);
    dt = (double)(now.QuadPart - v.last) / (double)v.qpf;
    if (dt < 0 || dt > 0.25 || !v.animate) /* on battery it stands still, also while its scene gets finer */
        dt = 0;
    v.last = now.QuadPart;
    v.anim += v.info.breathes ? dt : dt * cfg.speed / 100.0;

    memset(&f, 0, sizeof f);
    f.time = v.anim;
    f.phase = phase_at(v.anim);
    f.click_age = 1.0e4f;
    gfx.dimmed = FALSE;
    if (v.src->draw(&f, force)) {
        HRESULT hr;
        v.shown = TRUE;
        gfx_dim(1.0f - cfg.brightness / 100.0f);
        hr = gfx_present();
        if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET)
            v.lost = TRUE; /* keep the last frame; a screen saver can simply stop */
    } else if (v.src->failed && v.src->failed()) {
        log_line(L"screen saver: the wallpaper can't be played; showing %s instead", g_builtins[0].name);
        v.src->close();
        v.shown = FALSE;
        if (!open_builtin() || !gfx_resize(gfx.ww, gfx.wh, v.info.full_res ? 1 : cfg.scale))
            v.lost = TRUE;
    }
}

static BOOL on_battery(void)
{
    SYSTEM_POWER_STATUS p;
#ifdef LW_TEST_SCREENS
    if (test_wants('b'))
        return TRUE;
#endif
    return GetSystemPowerStatus(&p) && p.ACLineStatus == 0;
}

/* Opens the lock screen wallpaper, or the first built-in if it fails. */
static BOOL open_source(void)
{
    const WCHAR *id = cfg.lock[0] ? cfg.lock : config_wall_for(&cfg, v.screen);
    Kind k = kind_of(id);
    RECT on;
    source_fit = cfg.fit;
    source_dim = 1.0f - cfg.brightness / 100.0f;
    source_speed = cfg.speed / 100.0f;
    source_model(id, TRUE, cfg.model_look);
    source_patient = source_early = TRUE;
    source_fps = screen_fps(cfg.fps, GetWindowRect(v.wnd, &on) ? &on : NULL);
    source_breath = cfg.breath;
    memset(&v.info, 0, sizeof v.info);
    if (k != KIND_UNKNOWN && !KIND_IN_HELPER(k)) { /* web pages: desktop only (web.h) */
        v.src = source_for(k);
        if (v.src->open(id, &v.info))
            return TRUE;
    }
    log_line(L"screen saver: could not show %s; showing %s instead", id, g_builtins[0].name);
    return open_builtin();
}

static HWND parse_hwnd(const WCHAR *s)
{
    ULONG_PTR n = 0;
    while (*s == ' ' || *s == ':')
        s++;
    for (; *s >= '0' && *s <= '9'; s++)
        n = n * 10 + (ULONG_PTR)(*s - '0');
    return (HWND)n;
}

/* The box around all monitors: left, top, width, height. */
static void whole_desktop(RECT *r)
{
    r->left = GetSystemMetrics(SM_XVIRTUALSCREEN);
    r->top = GetSystemMetrics(SM_YVIRTUALSCREEN);
    r->right = GetSystemMetrics(SM_CXVIRTUALSCREEN);
    r->bottom = GetSystemMetrics(SM_CYVIRTUALSCREEN);
#ifdef LW_TEST_SCREENS
    {
        static BOOL later;
        if (!later && test_wants('s'))
            r->right /= 2;
        later = TRUE;
    }
#endif
}

/* "Same as desktop" with a wallpaper per screen: this window shows the main
   one, and each screen with its own gets a copy of livewall drawing in a
   child window over that screen, as in the preview. The boxes are disabled,
   so keys and clicks still come to this window, and a copy ends when its box
   is destroyed. */
static void own_screens(void)
{
    static Screen all[SCREEN_MAX];
    static WCHAR exe[MAX_PATH], cmd[MAX_PATH + SCREEN_ID_MAX + 64];
    RECT whole;
    int i, n;
    while (v.boxes)
        DestroyWindow(v.box[--v.boxes]);
    if (cfg.lock[0] || !cfg.screen_count)
        return;
    GetWindowRect(v.wnd, &whole);
    GetModuleFileNameW(NULL, exe, MAX_PATH);
    n = screens_list(all, SCREEN_MAX);
    for (i = 0; i < n; i++) {
        const RECT *r = &all[i].rc;
        STARTUPINFOW si;
        PROCESS_INFORMATION pi;
        HWND box;
        if (str_ieq(config_wall_for(&cfg, all[i].id), cfg.current))
            continue;
        box = CreateWindowExW(0, L"Static", L"", WS_CHILD | WS_VISIBLE | WS_DISABLED | SS_BLACKRECT, r->left - whole.left,
                              r->top - whole.top, r->right - r->left, r->bottom - r->top, v.wnd, NULL,
                              GetModuleHandleW(NULL), NULL);
        if (!box)
            continue;
        wsprintfW(cmd, L"\"%s\" /p %u \"%s\"", exe, (UINT)(ULONG_PTR)box, all[i].id);
        memset(&si, 0, sizeof si);
        si.cb = sizeof si;
        si.dwFlags = QUIET_START;
        if (!CreateProcessW(exe, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) {
            log_line(L"screen saver: could not start the copy for screen %s (%u)", all[i].id, GetLastError());
            DestroyWindow(box); /* the main wallpaper shows there instead */
            continue;
        }
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        v.box[v.boxes++] = box;
    }
}

/* A monitor came, went or changed size: cover all of them again. */
static void monitors_changed(void)
{
    RECT r;
    whole_desktop(&r);
    v.have_pos = FALSE; /* Windows may have moved the pointer: that isn't the user */
    SetWindowPos(v.wnd, HWND_TOPMOST, r.left, r.top, r.right, r.bottom, SWP_NOACTIVATE);
    gfx_screens(v.wnd);
    if (v.src) {
        v.shown = FALSE;
        if (gfx_resize((UINT)r.right, (UINT)r.bottom, v.info.full_res ? 1 : cfg.scale))
            render(TRUE);
        else
            v.lost = TRUE;
    }
    own_screens();
}

static int run(HWND parent)
{
    HINSTANCE inst = GetModuleHandleW(NULL);
    WNDCLASSEXW wc;
    RECT r;
    HANDLE timer;
    HPOWERNOTIFY pn;
    LARGE_INTEGER q;
    UINT fps;
    LARGE_INTEGER due;
    BOOL ticking = FALSE;
    MSG msg;

    config_load(&cfg);
    config_for_lock(&cfg); /* its own speed, brightness, look ... */
    QueryPerformanceFrequency(&q);
    v.qpf = q.QuadPart;
    v.preview = parent != NULL;
    v.started = GetTickCount();

    memset(&wc, 0, sizeof wc);
    wc.cbSize = sizeof wc;
    wc.lpfnWndProc = proc;
    wc.hInstance = inst;
    wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    wc.lpszClassName = SAVER_CLASS;
    RegisterClassExW(&wc);

    if (parent) {
        GetClientRect(parent, &r);
        v.wnd = CreateWindowExW(0, SAVER_CLASS, L"", WS_CHILD | WS_VISIBLE | WS_DISABLED, 0, 0, r.right, r.bottom,
                                parent, NULL, inst, NULL);
    } else {
        whole_desktop(&r);
        v.wnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, SAVER_CLASS, APP, WS_POPUP | WS_VISIBLE, r.left,
                                r.top, r.right, r.bottom, NULL, NULL, inst, NULL);
        r.left = r.top = 0;
        ShowCursor(FALSE);
    }
    if (!v.wnd)
        return 1;
    if (!parent)
        SetForegroundWindow(v.wnd);
    pn = RegisterPowerSettingNotification(v.wnd, &kDisplayState, DEVICE_NOTIFY_WINDOW_HANDLE);
    if (!parent) { /* was it the lock shortcut? see finish() */
        HANDLE ev = OpenEventW(EVENT_MODIFY_STATE | SYNCHRONIZE, FALSE, LOCK_EVENT);
        if (ev) {
            v.shortcut = WaitForSingleObject(ev, 0) == WAIT_OBJECT_0;
            ResetEvent(ev);
            CloseHandle(ev);
        }
    }

    gfx_screens(v.wnd);
    /* A screen saver can't do much about a missing GPU: the black window
       still covers the screen and Windows still locks afterwards. */
    if (gfx_init(cfg.low_power ? CARD_SAVING : CARD_SCREEN) && open_source() &&
        gfx_attach(v.wnd, (UINT)r.right, (UINT)r.bottom, v.info.full_res ? 1 : cfg.scale)) {
        LARGE_INTEGER now;
        QueryPerformanceCounter(&now);
        v.last = now.QuadPart;
        /* Like the engine: on battery, show one still frame. */
        v.animate = v.info.animated && !(cfg.pause_battery && on_battery());
        render(TRUE);
    } else {
        log_line(L"screen saver: no graphics, showing black");
        v.src = NULL;
    }
    if (!parent)
        own_screens();

    fps = max(v.info.tick_fps, source_fps);
    timer = CreateWaitableTimerExW(NULL, NULL, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    if (!timer)
        timer = CreateWaitableTimerW(NULL, FALSE, NULL);

    for (;;) {
        /* Until its first frame is up, always: a video has none yet when it
           opens, and on battery that one is all it shows. A 3D model's scene is
           shown early and gets finer (source_early). */
        BOOL finer = v.src && v.src->waiting && v.src->waiting();
        BOOL want = v.src && !v.lost && timer && (!v.shown || finer || (v.animate && !v.display_off));
        DWORD wr;
        if (want != ticking) {
            if (want) {
                QueryPerformanceCounter(&due);
                next_frame(timer, &due, 0);
            } else {
                CancelWaitableTimer(timer);
            }
            ticking = want;
            if (v.src && v.src->play)
                v.src->play(want);
        }
        wr = MsgWaitForMultipleObjectsEx(ticking ? 1 : 0, &timer, ticking || v.trimmed ? INFINITE : 5500, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        if (ticking && wr == WAIT_OBJECT_0) {
            render(!v.shown);
            next_frame(timer, &due, v.qpf / fps);
        }
        if (!v.trimmed && GetTickCount() - v.started > 5000) {
            /* Like the engine: most of what start-up needed is not needed again. */
            HeapCompact(GetProcessHeap(), 0);
            SetProcessWorkingSetSize(GetCurrentProcess(), (SIZE_T)-1, (SIZE_T)-1);
            v.trimmed = TRUE;
        }
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT)
                goto done;
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
done:
    if (pn)
        UnregisterPowerSettingNotification(pn);
    if (timer)
        CloseHandle(timer);
    if (v.src)
        v.src->close();
    gfx_detach();
    gfx_free();
    if (!parent)
        ShowCursor(TRUE);
    return 0;
}

int saver_run(const WCHAR *arg, const WCHAR *rest)
{
    WCHAR c = arg[0] ? arg[1] : 'c';
    if (c == 's' || c == 'S')
        return run(NULL);
    if (c == 'p' || c == 'P') {
        HWND parent = parse_hwnd(arg[2] ? arg + 2 : rest);
        const WCHAR *id = rest;
        while (*id && *id != '"') /* only livewall itself adds a screen, in quotes */
            id++;
        if (*id) {
            int n = 0;
            for (id++; *id && *id != '"' && n < SCREEN_ID_MAX - 1; id++)
                v.screen[n++] = *id;
        }
        return IsWindow(parent) ? run(parent) : 1;
    }
    settings_run(SETTINGS_LOCK);
    return 0;
}
