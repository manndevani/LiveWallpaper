/* desktop.c - see desktop.h and docs/FINDINGS.md for the window layouts. */
#include "common.h"
#include "desktop.h"
#include <dwmapi.h>

static HWND legacy_host;

static BOOL CALLBACK find_legacy(HWND h, LPARAM lp)
{
    (void)lp;
    if (FindWindowExW(h, NULL, L"SHELLDLL_DefView", NULL)) {
        legacy_host = FindWindowExW(NULL, h, L"WorkerW", NULL);
        return FALSE;
    }
    return TRUE;
}

HWND desktop_host(HWND *icons)
{
    DWORD_PTR r;
    HWND progman = FindWindowW(L"Progman", NULL);
    *icons = NULL;
    if (!progman)
        return NULL;

    /* Undocumented: makes Explorer split the wallpaper from the icon layer. */
    SendMessageTimeoutW(progman, 0x052C, 0xD, 0x1, SMTO_NORMAL, 1000, &r);
    SendMessageTimeoutW(progman, 0x052C, 0, 0, SMTO_NORMAL, 1000, &r);

    if (FindWindowExW(progman, NULL, L"WorkerW", NULL)) {
        /* Windows 11 24H2+: the icons and a WorkerW are children of Progman.
           We become a Progman child placed directly under the icon layer. */
        *icons = FindWindowExW(progman, NULL, L"SHELLDLL_DefView", NULL);
        return progman;
    }
    /* Older builds: the icons move to their own top-level WorkerW and an
       empty WorkerW appears behind it. That one is our canvas. */
    legacy_host = NULL;
    EnumWindows(find_legacy, 0);
    return legacy_host;
}

static BOOL CALLBACK add_monitor(HMONITOR m, HDC dc, LPRECT r, LPARAM lp)
{
    HRGN t = CreateRectRgnIndirect(r);
    (void)m;
    (void)dc;
    CombineRgn((HRGN)lp, (HRGN)lp, t, RGN_OR);
    DeleteObject(t);
    return TRUE;
}

static HWND cover_self;

static BOOL CALLBACK sub_window(HWND h, LPARAM lp)
{
    WCHAR cls[16];
    DWORD cloaked = 0;
    RECT r;
    HRGN t;
    int left;

    if (h == cover_self || !IsWindowVisible(h) || IsIconic(h))
        return TRUE;
    if (GetWindowLongW(h, GWL_EXSTYLE) & WS_EX_TRANSPARENT)
        return TRUE; /* click-through overlays */
    if (SUCCEEDED(DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cloaked, sizeof cloaked)) && cloaked)
        return TRUE; /* other virtual desktops, hidden UWP windows */
    if (GetClassNameW(h, cls, 16) && (!lstrcmpW(cls, L"Progman") || !lstrcmpW(cls, L"WorkerW")))
        return TRUE; /* the desktop itself */
    if (FAILED(DwmGetWindowAttribute(h, DWMWA_EXTENDED_FRAME_BOUNDS, &r, sizeof r)))
        GetWindowRect(h, &r);

    t = CreateRectRgnIndirect(&r);
    left = CombineRgn((HRGN)lp, (HRGN)lp, t, RGN_DIFF);
    DeleteObject(t);
    return left != NULLREGION; /* stop as soon as nothing is visible */
}

BOOL desktop_covered(HWND self)
{
    RECT box;
    BOOL covered;
    HRGN rgn = CreateRectRgn(0, 0, 0, 0);
    cover_self = self;
    EnumDisplayMonitors(NULL, NULL, add_monitor, (LPARAM)rgn);
    EnumWindows(sub_window, (LPARAM)rgn);
    covered = GetRgnBox(rgn, &box) == NULLREGION;
    DeleteObject(rgn);
    return covered;
}

BOOL desktop_under(POINT pt)
{
    WCHAR cls[16];
    HWND h = WindowFromPoint(pt), root;
    if (!h)
        return FALSE;
    root = GetAncestor(h, GA_ROOT);
    if (!root || !GetClassNameW(root, cls, 16))
        return FALSE;
    return !lstrcmpW(cls, L"Progman") || !lstrcmpW(cls, L"WorkerW");
}

BOOL desktop_covered_area(HWND self, const RECT *area)
{
    RECT box;
    BOOL covered;
    HRGN rgn;
    if (!area)
        return desktop_covered(self);
    rgn = CreateRectRgnIndirect(area);
    cover_self = self;
    EnumWindows(sub_window, (LPARAM)rgn);
    covered = GetRgnBox(rgn, &box) == NULLREGION;
    DeleteObject(rgn);
    return covered;
}

void desktop_area_in(HWND host, const RECT *area, RECT *out)
{
    if (!area) {
        GetClientRect(host, out);
        return;
    }
    *out = *area;
    MapWindowPoints(NULL, host, (POINT *)out, 2);
}

/* livewall's windows under the icons: the clock on top, then the wallpaper
   (livewall_wall) and a web page (livewall_web), from the engine or from a
   -screen copy. */
#define ONE_SCREEN L"livewall.one_screen"

static BOOL ours(HWND h)
{
    WCHAR cls[24];
    return GetClassNameW(h, cls, 24) && (!lstrcmpW(cls, L"livewall_wall") || !lstrcmpW(cls, L"livewall_web"));
}

static BOOL is_clock(HWND h)
{
    WCHAR cls[24];
    return h && GetClassNameW(h, cls, 24) && !lstrcmpW(cls, CLOCK_CLASS);
}

void desktop_clock_order(HWND self, HWND icons)
{
    HWND h = icons ? GetWindow(icons, GW_HWNDNEXT) : GetWindow(self, GW_HWNDFIRST);
    while (h != self && is_clock(h)) /* a test copy's */
        h = GetWindow(h, GW_HWNDNEXT);
    if (h != self)
        SetWindowPos(self, icons ? icons : HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}

void desktop_keep_order(HWND self, HWND icons, BOOL one_screen)
{
    HWND h, after = icons, top = icons;
    if (!icons) {
        /* The older layout: our windows are the host's only children. A
           one-screen window goes on top, the whole-desktop one at the bottom. */
        h = GetWindow(self, one_screen ? GW_HWNDPREV : GW_HWNDNEXT);
        if (one_screen && is_clock(h))
            return;
        if (one_screen && is_clock(GetWindow(self, GW_HWNDFIRST)))
            top = GetWindow(self, GW_HWNDFIRST);
        if (h)
            SetWindowPos(self, one_screen ? (top ? top : HWND_TOP) : HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        return;
    }
    if (one_screen && !GetPropW(self, ONE_SCREEN))
        SetPropW(self, ONE_SCREEN, (HANDLE)1);
    while (is_clock(GetWindow(top, GW_HWNDNEXT)))
        after = top = GetWindow(top, GW_HWNDNEXT);
    /* Walk down from there over the one-screen windows. */
    for (h = GetWindow(top, GW_HWNDNEXT); h && ours(h) && GetPropW(h, ONE_SCREEN); h = GetWindow(h, GW_HWNDNEXT)) {
        if (h == self)
            return; /* a one-screen window among the others on top */
        after = h;
    }
    if (one_screen)
        after = top; /* above the whole-desktop wallpaper */
    else if (h == self)
        return; /* right below the one-screen windows */
    SetWindowPos(self, after, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}
