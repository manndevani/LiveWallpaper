/* screens.c - see screens.h. */
#include "common.h"
#include "config.h"
#include "screens.h"

typedef struct {
    Screen *out;
    int max, n;
} Walk;

static BOOL CALLBACK add_one(HMONITOR m, HDC dc, LPRECT r, LPARAM lp)
{
    Walk *w = (Walk *)lp;
    MONITORINFOEXW mi;
    DISPLAY_DEVICEW dd;
    Screen *s;
    (void)dc;
    (void)r;
    if (w->n >= w->max)
        return FALSE;
    memset(&mi, 0, sizeof mi);
    mi.cbSize = sizeof mi;
    if (!GetMonitorInfoW(m, (MONITORINFO *)&mi))
        return TRUE;
    s = &w->out[w->n];
    memset(s, 0, sizeof *s);
    s->rc = mi.rcMonitor;
    s->primary = (mi.dwFlags & MONITORINFOF_PRIMARY) != 0;
    /* "\\?\DISPLAY#BOE08A8#...": stays the same when the monitor is
       plugged into another port, unlike "\\.\DISPLAY1". */
    memset(&dd, 0, sizeof dd);
    dd.cb = sizeof dd;
    if (EnumDisplayDevicesW(mi.szDevice, 0, &dd, EDD_GET_DEVICE_INTERFACE_NAME) && dd.DeviceID[0])
        str_copy(s->id, dd.DeviceID, SCREEN_ID_MAX);
    else
        str_copy(s->id, mi.szDevice, SCREEN_ID_MAX);
    w->n++;
    return TRUE;
}

int screens_list(Screen *out, int max)
{
    Walk w;
    int i, j;
    w.out = out;
    w.max = max;
    w.n = 0;
    EnumDisplayMonitors(NULL, NULL, add_one, (LPARAM)&w);
#ifdef LW_TEST_SCREENS
    for (i = 0; i < w.n && w.n < max; i++) {
        if (!out[i].primary)
            continue;
        out[w.n] = out[i];
        out[i].rc.right = out[w.n].rc.left = (out[i].rc.left + out[i].rc.right) / 2;
        str_copy(out[i].id, L"test-left", SCREEN_ID_MAX);
        str_copy(out[w.n].id, L"test-right", SCREEN_ID_MAX);
        out[w.n].primary = FALSE;
        w.n++;
        break;
    }
#endif
    for (i = 1; i < w.n; i++) { /* by position: left to right, then top to bottom */
        Screen t = out[i];
        for (j = i; j > 0 && (out[j - 1].rc.left > t.rc.left ||
                              (out[j - 1].rc.left == t.rc.left && out[j - 1].rc.top > t.rc.top));
             j--)
            out[j] = out[j - 1];
        out[j] = t;
    }
    return w.n;
}

BOOL screens_find(const WCHAR *id, RECT *rc)
{
    static Screen all[SCREEN_MAX];
    int i, n = screens_list(all, SCREEN_MAX);
    for (i = 0; i < n; i++) {
        if (str_ieq(all[i].id, id)) {
            *rc = all[i].rc;
            return TRUE;
        }
    }
    return FALSE;
}

typedef struct {
    const RECT *area;
    UINT hz;
} Fastest;

static BOOL CALLBACK add_hz(HMONITOR m, HDC dc, LPRECT r, LPARAM lp)
{
    Fastest *f = (Fastest *)lp;
    MONITORINFOEXW mi;
    DEVMODEW dm;
    RECT both;
    UINT hz;
    (void)dc;
    (void)r;
    memset(&mi, 0, sizeof mi);
    mi.cbSize = sizeof mi;
    memset(&dm, 0, sizeof dm);
    dm.dmSize = sizeof dm;
    if (!GetMonitorInfoW(m, (MONITORINFO *)&mi) || (f->area && !IntersectRect(&both, f->area, &mi.rcMonitor)) ||
        !EnumDisplaySettingsW(mi.szDevice, ENUM_CURRENT_SETTINGS, &dm))
        return TRUE;
    hz = dm.dmDisplayFrequency; /* 0 and 1: "the default" */
    if (hz > 1 && (hz + 1) % 12 == 0)
        hz++; /* Windows cuts 59.94 to 59 and 143.9 to 143: at 59 a frame would be missing every second */
    if (hz > f->hz)
        f->hz = hz;
    return TRUE;
}

UINT screen_hz(const RECT *area)
{
    Fastest f;
    f.area = area;
    f.hz = 0;
    EnumDisplayMonitors(NULL, NULL, add_hz, (LPARAM)&f);
#ifdef LW_TEST_HZ
    return LW_TEST_HZ; /* test builds: as if the screen were this fast */
#endif
    return f.hz > 1 ? f.hz : 60;
}

UINT screen_fps(UINT cap, const RECT *area) { return cap != FPS_SCREEN ? cap : screen_hz(area); }
