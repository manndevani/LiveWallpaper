/* deskwall.c - see deskwall.h.
 *
 * What is saved, in config.ini [desktop]:
 *   ours=<path>       the picture livewall last gave Windows
 *   boot_for=<sig>    what the sign-in picture was made from (-bootstill)
 *   saved=picture|color|slideshow, position=, color=,
 *   monitors=N, mon<i>=<monitor id>, pic<i>=<path>   one picture per monitor
 *   shows=N, show<i>=<path>, show_options=, show_ms=  a slideshow
 * Windows Spotlight has no documented way to be turned back on, so it is
 * never replaced for the sign-in picture (see deskwall_spotlight). */
#include "common.h"
#include "deskwall.h"
#include <shlobj.h>

#define SEC L"desktop"
#define MAX_MON 16
#define MAX_SHOW 64
#define HOLD_MS 5000 /* making and setting a picture takes well under a second */

static void put(const WCHAR *key, const WCHAR *v)
{
    static WCHAR ini[MAX_PATH];
    config_path(ini);
    WritePrivateProfileStringW(SEC, key, v, ini);
}

static void put_u(const WCHAR *key, UINT v)
{
    WCHAR b[16];
    wsprintfW(b, L"%u", v);
    put(key, b);
}

static void get(const WCHAR *key, WCHAR *out, DWORD cap)
{
    static WCHAR ini[MAX_PATH];
    config_path(ini);
    GetPrivateProfileStringW(SEC, key, L"", out, cap, ini);
}

static UINT get_u(const WCHAR *key, UINT def)
{
    static WCHAR ini[MAX_PATH];
    config_path(ini);
    return GetPrivateProfileIntW(SEC, key, def, ini);
}

static IDesktopWallpaper *open_dw(void)
{
    IDesktopWallpaper *dw = NULL;
    if (FAILED(CoCreateInstance(&CLSID_DesktopWallpaper, NULL, CLSCTX_LOCAL_SERVER, &IID_IDesktopWallpaper,
                                (void **)&dw)))
        return NULL;
    return dw;
}

static DWORD reg_dword(const WCHAR *key, const WCHAR *value, DWORD def)
{
    DWORD v = 0, n = sizeof v;
    if (RegGetValueW(HKEY_CURRENT_USER, key, value, RRF_RT_REG_DWORD, NULL, &v, &n) != ERROR_SUCCESS)
        return def;
    return v;
}

/* Not documented by Microsoft: Settings writes BackgroundType 3 for
   Spotlight (0 picture, 1 solid colour, 2 slideshow), and the Spotlight
   service keeps EnabledState 1 while it runs the desktop (FINDINGS.md). */
BOOL deskwall_spotlight(void)
{
    return reg_dword(L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Wallpapers", L"BackgroundType", 0) == 3 ||
           reg_dword(L"Software\\Microsoft\\Windows\\CurrentVersion\\DesktopSpotlight\\Settings", L"EnabledState", 0) == 1;
}

BOOL deskwall_changed(void)
{
    WCHAR ours[MAX_PATH];
    get(L"ours", ours, MAX_PATH);
    return ours[0] != 0;
}

/* A picture livewall wrote itself: the sign-in picture or a dimmed copy. */
static BOOL is_ours(const WCHAR *path)
{
    const WCHAR *f = path_file(path);
    return str_starts(f, L"livewall_boot_") || str_starts(f, L"livewall_still_");
}

/* One process at a time changes the background and its [desktop] record: the
   engine and -bootstill would otherwise read each other's half-done work.
   Sent messages are still answered: Windows tells every window about a new
   background, and the other process may be waiting for that. */
static HANDLE turn(void)
{
    static HANDLE m;
    if (!m)
        m = CreateMutexW(NULL, FALSE, ENGINE_MUTEX L".background");
    return m;
}

BOOL deskwall_hold(void)
{
    HANDLE m = turn();
    DWORD start = GetTickCount(), gone, r;
    MSG msg;
    if (!m)
        return FALSE;
    while ((gone = GetTickCount() - start) < HOLD_MS) {
        r = MsgWaitForMultipleObjects(1, &m, FALSE, HOLD_MS - gone, QS_SENDMESSAGE);
        if (r == WAIT_OBJECT_0 || r == WAIT_ABANDONED_0)
            return TRUE;
        if (r != WAIT_OBJECT_0 + 1)
            return FALSE;
        PeekMessageW(&msg, NULL, 0, 0, PM_NOREMOVE | PM_QS_SENDMESSAGE);
    }
    return FALSE;
}

void deskwall_release(void) { ReleaseMutex(turn()); }

/* Does every monitor show `path`, or with NULL any picture livewall made
   (and no slideshow runs)? */
static BOOL shows(IDesktopWallpaper *dw, const WCHAR *path)
{
    DESKTOP_SLIDESHOW_STATE st = 0;
    UINT n = 0, i;
    BOOL all = TRUE;
    if (path && !path[0])
        return FALSE;
    if (SUCCEEDED(IDesktopWallpaper_GetStatus(dw, &st)) && (st & DSS_SLIDESHOW))
        return FALSE;
    if (FAILED(IDesktopWallpaper_GetMonitorDevicePathCount(dw, &n)) || !n)
        return FALSE;
    for (i = 0; i < n && all; i++) {
        LPWSTR id = NULL, cur = NULL;
        all = SUCCEEDED(IDesktopWallpaper_GetMonitorDevicePathAt(dw, i, &id)) &&
              SUCCEEDED(IDesktopWallpaper_GetWallpaper(dw, id, &cur)) && cur && (path ? str_ieq(cur, path) : is_ours(cur));
        CoTaskMemFree(cur);
        CoTaskMemFree(id);
    }
    return all;
}

BOOL deskwall_ours(void)
{
    WCHAR ours[MAX_PATH];
    IDesktopWallpaper *dw;
    BOOL r = FALSE;
    get(L"ours", ours, MAX_PATH);
    if (ours[0] && (dw = open_dw()) != NULL) {
        r = shows(dw, ours);
        IDesktopWallpaper_Release(dw);
    }
    return r;
}

/* Is the background still livewall's, so that the saved one is the user's?
   Also when the picture isn't the one noted last: livewall can be ended
   between giving Windows a picture and noting it. */
static BOOL still_ours(IDesktopWallpaper *dw, const WCHAR *ours)
{
    return ours[0] && (shows(dw, ours) || shows(dw, NULL));
}

static void clear(void) { put(NULL, NULL); } /* the whole [desktop] section */

/* Records what Windows shows now as the user's own background. */
static void save_original(IDesktopWallpaper *dw)
{
    static WCHAR key[16];
    DESKTOP_SLIDESHOW_STATE st = 0;
    DESKTOP_WALLPAPER_POSITION pos = DWPOS_FILL;
    COLORREF color = 0;
    UINT n = 0, i, kept = 0;
    BOOL any = FALSE, mine = FALSE;

    clear();
    IDesktopWallpaper_GetPosition(dw, &pos);
    IDesktopWallpaper_GetBackgroundColor(dw, &color);
    IDesktopWallpaper_GetStatus(dw, &st);
    put_u(L"position", (UINT)pos);
    put_u(L"color", (UINT)color);

    if (st & DSS_SLIDESHOW) {
        IShellItemArray *arr = NULL;
        DESKTOP_SLIDESHOW_OPTIONS opt = 0;
        UINT ms = 0;
        DWORD count = 0;
        if (SUCCEEDED(IDesktopWallpaper_GetSlideshow(dw, &arr)) && arr) {
            IShellItemArray_GetCount(arr, &count);
            for (i = 0; i < count && kept < MAX_SHOW; i++) {
                IShellItem *it = NULL;
                LPWSTR p = NULL;
                if (SUCCEEDED(IShellItemArray_GetItemAt(arr, i, &it)) &&
                    SUCCEEDED(IShellItem_GetDisplayName(it, SIGDN_FILESYSPATH, &p))) {
                    wsprintfW(key, L"show%u", kept++);
                    put(key, p);
                }
                CoTaskMemFree(p);
                RELEASE(it);
            }
            RELEASE(arr);
        }
        IDesktopWallpaper_GetSlideshowOptions(dw, &opt, &ms);
        put_u(L"shows", kept);
        put_u(L"show_options", (UINT)opt);
        put_u(L"show_ms", ms);
        put(L"saved", kept ? L"slideshow" : L"color");
        log_line(L"saved your Windows background: a slideshow of %u item(s)", kept);
        return;
    }

    IDesktopWallpaper_GetMonitorDevicePathCount(dw, &n);
    for (i = 0; i < n && kept < MAX_MON; i++) {
        LPWSTR id = NULL, cur = NULL;
        if (SUCCEEDED(IDesktopWallpaper_GetMonitorDevicePathAt(dw, i, &id)) &&
            SUCCEEDED(IDesktopWallpaper_GetWallpaper(dw, id, &cur)) && cur) {
            wsprintfW(key, L"mon%u", kept);
            put(key, id);
            wsprintfW(key, L"pic%u", kept++);
            put(key, cur);
            if (cur[0])
                any = TRUE;
            if (is_ours(cur))
                mine = TRUE;
        }
        CoTaskMemFree(cur);
        CoTaskMemFree(id);
    }
    put_u(L"monitors", kept);
    if (mine) {
        /* One of livewall's own pictures (from before livewall saved the
           background, or after it lost config.ini): not the user's, and
           livewall deletes those files. Nothing to put back. */
        put(L"saved", L"none");
        log_line(L"Windows shows a picture livewall made; there is no background of yours to save");
        return;
    }
    put(L"saved", any && (st & DSS_ENABLED) ? L"picture" : L"color");
    log_line(L"saved your Windows background (%s)", any && (st & DSS_ENABLED) ? L"picture" : L"solid colour");
}

HRESULT deskwall_set(const WCHAR *path, DESKTOP_WALLPAPER_POSITION pos)
{
    static WCHAR ours[MAX_PATH];
    IDesktopWallpaper *dw = open_dw();
    HRESULT hr;
    BOOL held;
    if (!dw)
        return E_FAIL;
    held = deskwall_hold();
    get(L"ours", ours, MAX_PATH);
    if (!still_ours(dw, ours))
        save_original(dw); /* first time, or the user picked another background since */
    IDesktopWallpaper_SetPosition(dw, pos);
    hr = IDesktopWallpaper_SetWallpaper(dw, NULL, path); /* NULL: every monitor */
    if (SUCCEEDED(hr)) {
        put(L"ours", path);
        put(L"boot_for", NULL); /* -bootstill writes it again for its own picture */
    }
    if (held)
        deskwall_release();
    IDesktopWallpaper_Release(dw);
    return hr;
}

static HRESULT restore_slideshow(IDesktopWallpaper *dw)
{
    static WCHAR key[16], p[MAX_PATH];
    PIDLIST_ABSOLUTE *ids;
    IShellItemArray *arr = NULL;
    UINT n = get_u(L"shows", 0), i, got = 0;
    HRESULT hr = E_FAIL;

    if (!n || n > MAX_SHOW)
        return E_FAIL;
    ids = (PIDLIST_ABSOLUTE *)mem_alloc(n * sizeof *ids);
    if (!ids)
        return E_OUTOFMEMORY;
    for (i = 0; i < n; i++) {
        wsprintfW(key, L"show%u", i);
        get(key, p, MAX_PATH);
        if (p[0] && SUCCEEDED(SHParseDisplayName(p, NULL, &ids[got], 0, NULL)))
            got++;
    }
    if (got && SUCCEEDED(SHCreateShellItemArrayFromIDLists(got, (PCIDLIST_ABSOLUTE_ARRAY)ids, &arr))) {
        hr = IDesktopWallpaper_SetSlideshow(dw, arr);
        if (SUCCEEDED(hr))
            IDesktopWallpaper_SetSlideshowOptions(dw, (DESKTOP_SLIDESHOW_OPTIONS)get_u(L"show_options", 0),
                                                 get_u(L"show_ms", 1800000));
        RELEASE(arr);
    }
    for (i = 0; i < got; i++)
        CoTaskMemFree(ids[i]);
    mem_free(ids);
    return hr;
}

static void restore(void)
{
    static WCHAR ours[MAX_PATH], saved[16], key[16], mon[MAX_PATH], pic[MAX_PATH];
    IDesktopWallpaper *dw;
    HRESULT hr = S_OK;
    UINT n, i;

    get(L"ours", ours, MAX_PATH);
    if (!ours[0])
        return;
    dw = open_dw();
    if (!dw)
        return;
    if (!still_ours(dw, ours)) {
        log_line(L"your Windows background was changed since livewall set it; leaving it as it is");
        IDesktopWallpaper_Release(dw);
        clear();
        return;
    }
    get(L"saved", saved, 16);
    IDesktopWallpaper_SetBackgroundColor(dw, (COLORREF)get_u(L"color", 0));
    IDesktopWallpaper_SetPosition(dw, (DESKTOP_WALLPAPER_POSITION)get_u(L"position", DWPOS_FILL));
    if (str_ieq(saved, L"slideshow")) {
        hr = restore_slideshow(dw);
    } else if (str_ieq(saved, L"none")) {
        hr = S_OK; /* nothing of the user's was saved: leave it */
    } else if (str_ieq(saved, L"picture")) {
        static WCHAR first[MAX_PATH];
        BOOL same = TRUE;
        n = get_u(L"monitors", 0);
        get(L"pic0", first, MAX_PATH);
        for (i = 1; i < n && i < MAX_MON && same; i++) {
            wsprintfW(key, L"pic%u", i);
            get(key, pic, MAX_PATH);
            same = str_ieq(pic, first);
        }
        /* The same picture everywhere: set it for all monitors at once, as
           Windows' own Settings does (one monitor-by-monitor set makes
           Windows keep a picture per monitor instead). */
        if (same && first[0]) {
            hr = IDesktopWallpaper_SetWallpaper(dw, NULL, first);
            n = 0;
        }
        for (i = 0; i < n && i < MAX_MON; i++) {
            wsprintfW(key, L"mon%u", i);
            get(key, mon, MAX_PATH);
            wsprintfW(key, L"pic%u", i);
            get(key, pic, MAX_PATH);
            /* A monitor that isn't connected any more fails: that's fine. */
            if (mon[0] && pic[0]) {
                HRESULT h1 = IDesktopWallpaper_SetWallpaper(dw, mon, pic);
                if (FAILED(h1))
                    log_line(L"could not put %s back on monitor %u (0x%08X)", pic, i, (UINT)h1);
            }
        }
    } else {
        hr = IDesktopWallpaper_Enable(dw, FALSE); /* solid colour only */
    }
    IDesktopWallpaper_Release(dw);
    if (FAILED(hr))
        log_line(L"could not put your Windows background back (0x%08X)", (UINT)hr);
    else
        log_line(L"put your Windows background back (%s)", saved[0] ? saved : L"colour");
    clear();
}

void deskwall_restore(void)
{
    BOOL held = deskwall_hold();
    restore();
    if (held)
        deskwall_release();
}

void deskwall_close(void)
{
    deskwall_hold();
    restore();
}
