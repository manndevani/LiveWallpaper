/* clock.c - see clock.h. The text is drawn with GDI, which the process has
 * loaded anyway, four times as large and scaled down, so its edges are smooth
 * at any size. */
#include "common.h"
#include "clock.h"
#include "desktop.h"

#define UP 4 /* text is drawn this many times larger */

static struct {
    HWND wnd, host, icons;
    int style, size, x, y;
    WCHAR screen[SCREEN_ID_MAX]; /* "" = the main screen */
    RECT rc;                     /* that screen */
    SYSTEMTIME shown;            /* the time it shows; wYear 0 = nothing yet */
    BOOL seen;                   /* somebody can see the desktop, at the last poll */
    BOOL logged;
} k;

/* ---- text --------------------------------------------------------------- */

/* Windows' own short time, without AM or PM. */
static void time_format(WCHAR *f, int cap)
{
    WCHAR in[80];
    int i, n = 0;
    BOOL quote = FALSE;
    if (!GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT, LOCALE_SSHORTTIME, in, 80))
        str_copy(in, L"HH:mm", 80);
    for (i = 0; in[i] && n < cap - 1; i++) {
        if (in[i] == L'\'')
            quote = !quote;
        if (in[i] == L't' && !quote)
            continue;
        if (n || in[i] != L' ')
            f[n++] = in[i];
    }
    while (n && f[n - 1] == L' ')
        n--;
    f[n] = 0;
}

static BOOL has(const WCHAR *s, WCHAR c)
{
    for (; *s; s++)
        if (*s == c)
            return TRUE;
    return FALSE;
}

/* "Thursday, 24 December", in the user's language and order. */
static void date_text(const SYSTEMTIME *t, BOOL brief, WCHAR *out, int cap)
{
    WCHAR day[64], md[80], lng[80];
    GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, 0, t, brief ? L"ddd" : L"dddd", day, 64, NULL);
    if (!GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, DATE_MONTHDAY, t, NULL, md, 80, NULL))
        GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, 0, t, L"d MMMM", md, 80, NULL);
    /* The day of the week goes last where the long date puts it last. */
    if (GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT, LOCALE_SLONGDATE, lng, 80) && (lng[0] == L'y' || lng[0] == L'g')) {
        str_copy(out, md, cap);
        str_cat(out, L" ", cap);
        str_cat(out, day, cap);
        return;
    }
    str_copy(out, day, cap);
    str_cat(out, brief ? L" " : L", ", cap);
    str_cat(out, md, cap);
}

static void what_text(ClockWhat what, const SYSTEMTIME *t, WCHAR *out, int cap)
{
    WCHAR f[80];
    if (what == CLOCK_DATE || what == CLOCK_DATE_SHORT) {
        date_text(t, what == CLOCK_DATE_SHORT, out, cap);
        return;
    }
    time_format(f, 80);
    if (what == CLOCK_HOUR)
        str_copy(f, has(f, L'H') ? L"HH" : L"%h", 80); /* two digits, except on a 12-hour clock */
    else if (what == CLOCK_MINUTE)
        str_copy(f, L"mm", 80);
    if (!GetTimeFormatEx(LOCALE_NAME_USER_DEFAULT, 0, t, f[0] == L'%' ? f + 1 : f, out, cap))
        wsprintfW(out, L"%02u:%02u", t->wHour, t->wMinute);
}

static int CALLBACK found(const LOGFONTW *l, const TEXTMETRICW *m, DWORD type, LPARAM lp)
{
    (void)l; (void)m; (void)type;
    *(BOOL *)lp = TRUE;
    return 0;
}

/* Windows 11's Segoe UI Variable, or Segoe UI. Their weights are families of
   their own for GDI. */
static const WCHAR *family(HDC dc, ClockWeight w)
{
    static const WCHAR *const name[3][2] = {{L"Segoe UI Variable Display Light", L"Segoe UI Light"},
                                            {L"Segoe UI Variable Display", L"Segoe UI"},
                                            {L"Segoe UI Variable Display Semib", L"Segoe UI Semibold"}};
    LOGFONTW lf;
    BOOL ok = FALSE;
    memset(&lf, 0, sizeof lf);
    lf.lfCharSet = DEFAULT_CHARSET;
    str_copy(lf.lfFaceName, name[w][0], LF_FACESIZE);
    EnumFontFamiliesExW(dc, &lf, found, (LPARAM)&ok, 0);
    return name[w][ok ? 0 : 1];
}

static int draw_text(void *ctx, ClockWhat what, ClockWeight weight, int px, ClockText *out)
{
    static const MAT2 same = {{0, 1}, {0, 0}, {0, 0}, {0, 1}};
    TEXTMETRICW tm;
    GLYPHMETRICS zero;
    struct { BITMAPINFOHEADER h; RGBQUAD pal[2]; } bi;
    const SYSTEMTIME *t = (const SYSTEMTIME *)ctx;
    WCHAR s[160];
    HDC dc = CreateCompatibleDC(NULL);
    HFONT font = NULL, old_font = NULL;
    HBITMAP bmp = NULL, old_bmp = NULL;
    BYTE *bits = NULL;
    SIZE sz;
    int n, bw, bh, i, j, ok = 0;

    if (!dc)
        return 0;
    what_text(what, t, s, 160);
    n = str_len(s);
    font = CreateFontW(-px * UP, 0, 0, 0, weight == CLOCK_LIGHT ? FW_LIGHT : weight == CLOCK_SEMIBOLD ? FW_SEMIBOLD : FW_NORMAL,
                       FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, NONANTIALIASED_QUALITY,
                       DEFAULT_PITCH, family(dc, weight));
    if (font)
        old_font = (HFONT)SelectObject(dc, font);
    if (!font || !GetTextExtentPoint32W(dc, s, n, &sz))
        goto done;
    memset(&tm, 0, sizeof tm);
    GetTextMetricsW(dc, &tm);
    memset(&zero, 0, sizeof zero);
    out->w = sz.cx / UP + 2;
    out->h = sz.cy / UP + 2;
    out->base = (tm.tmAscent + UP / 2) / UP;
    out->cap = GetGlyphOutlineW(dc, L'0', GGO_METRICS, &zero, 0, NULL, &same) != GDI_ERROR
                   ? (zero.gmptGlyphOrigin.y + UP / 2) / UP
                   : px * 7 / 10;
    bw = (out->w * UP + 31) & ~31;
    bh = out->h * UP;
    memset(&bi, 0, sizeof bi);
    bi.h.biSize = sizeof bi.h;
    bi.h.biWidth = bw;
    bi.h.biHeight = -bh;
    bi.h.biPlanes = 1;
    bi.h.biBitCount = 1; /* black and white: the smoothing is in the scaling down */
    bi.pal[1].rgbRed = bi.pal[1].rgbGreen = bi.pal[1].rgbBlue = 255;
    bmp = CreateDIBSection(dc, (BITMAPINFO *)&bi, DIB_RGB_COLORS, (void **)&bits, NULL, 0);
    out->px = (unsigned char *)clock_alloc((unsigned long long)out->w * out->h);
    if (!bmp || !out->px)
        goto done;
    old_bmp = (HBITMAP)SelectObject(dc, bmp);
    SetTextColor(dc, RGB(255, 255, 255));
    SetBkMode(dc, TRANSPARENT);
    TextOutW(dc, UP / 2, 0, s, n);
    GdiFlush();
    for (j = 0; j < out->h; j++)
        for (i = 0; i < out->w; i++) {
            static const BYTE ones[16] = {0, 1, 1, 2, 1, 2, 2, 3, 1, 2, 2, 3, 2, 3, 3, 4};
            const BYTE *p = bits + (SIZE_T)j * UP * (bw / 8) + i / 2;
            int c = 0, r;
            for (r = 0; r < UP; r++, p += bw / 8)
                c += ones[i & 1 ? *p & 15 : *p >> 4]; /* UP pixels are 4 bits */
            out->px[j * out->w + i] = (BYTE)(c * 255 / (UP * UP));
        }
    ok = 1;
done:
    if (old_bmp)
        SelectObject(dc, old_bmp);
    if (old_font)
        SelectObject(dc, old_font);
    if (bmp)
        DeleteObject(bmp);
    if (font)
        DeleteObject(font);
    DeleteDC(dc);
    return ok;
}

static BOOL picture(int style, int size, int x, int y, const SYSTEMTIME *t, int sw, int sh, ClockPic *out)
{
    ClockLook l;
    l.style = style;
    l.size = size;
    l.x = x;
    l.y = y;
    l.hour = t->wHour;
    l.minute = t->wMinute;
    l.second = t->wSecond;
    return clock_face(&l, sw, sh, draw_text, (void *)t, out) != 0;
}

BOOL clock_picture(const Config *c, int sw, int sh, ClockPic *out)
{
    SYSTEMTIME t;
    GetLocalTime(&t);
    return picture((int)c->clock, (int)c->clock_size, (int)c->clock_x, (int)c->clock_y, &t, sw, sh, out);
}

/* ---- the window ---------------------------------------------------------- */

static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (m == WM_NCHITTEST)
        return HTTRANSPARENT;
    if (m == WM_DESTROY && h == k.wnd) /* by Explorer, not by us */
        k.wnd = NULL;
    return DefWindowProcW(h, m, w, l);
}

static void drop(void)
{
    HWND w = k.wnd;
    k.wnd = NULL;
    if (w)
        DestroyWindow(w);
    k.shown.wYear = 0;
}

static BOOL find_screen(void)
{
    static Screen all[SCREEN_MAX];
    int i, n;
    if (k.screen[0] && screens_find(k.screen, &k.rc))
        return TRUE;
    n = screens_list(all, SCREEN_MAX); /* not connected: the main one */
    for (i = 0; i < n; i++)
        if (all[i].primary) {
            k.rc = all[i].rc;
            return TRUE;
        }
    return FALSE;
}

static BOOL attach(void)
{
    static BOOL registered;
    if (!registered) {
        WNDCLASSW wc;
        memset(&wc, 0, sizeof wc);
        wc.hInstance = GetModuleHandleW(NULL);
        wc.lpfnWndProc = proc;
        wc.lpszClassName = CLOCK_CLASS;
        RegisterClassW(&wc);
        registered = TRUE;
    }
    k.host = desktop_host(&k.icons);
    if (!k.host)
        return FALSE;
    k.wnd = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE, CLOCK_CLASS, L"", WS_CHILD | WS_DISABLED,
                            0, 0, 1, 1, k.host, NULL, GetModuleHandleW(NULL), NULL);
    if (!k.wnd) {
        if (!k.logged)
            log_line(L"the clock can't be shown (%u)", GetLastError());
        k.logged = TRUE;
        return FALSE;
    }
    k.shown.wYear = 0;
    return TRUE;
}

/* Draws the time and hands the picture to Windows, which keeps showing it. */
static void show(const SYSTEMTIME *t)
{
    ClockPic p;
    BITMAPINFO bi;
    HDC dc;
    HBITMAP bmp;
    void *bits = NULL;
    POINT zero = {0, 0}, at;
    SIZE sz;
    BLENDFUNCTION bf = {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};

    k.shown = *t;
    if (!picture(k.style, k.size, k.x, k.y, t, k.rc.right - k.rc.left, k.rc.bottom - k.rc.top, &p))
        return;
    memset(&bi, 0, sizeof bi);
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = p.w;
    bi.bmiHeader.biHeight = -p.h;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    dc = CreateCompatibleDC(NULL);
    bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    if (dc && bmp) {
        HBITMAP old = (HBITMAP)SelectObject(dc, bmp);
        memcpy(bits, p.px, (SIZE_T)p.w * p.h * 4);
        at.x = k.rc.left + p.x;
        at.y = k.rc.top + p.y;
        ScreenToClient(k.host, &at);
        sz.cx = p.w;
        sz.cy = p.h;
        if (!UpdateLayeredWindow(k.wnd, NULL, &at, &sz, dc, &zero, 0, &bf, ULW_ALPHA) && !k.logged) {
            log_line(L"the clock can't be drawn (%u)", GetLastError());
            k.logged = TRUE;
        }
        ShowWindow(k.wnd, SW_SHOWNA);
        SelectObject(dc, old);
    }
    if (bmp)
        DeleteObject(bmp);
    if (dc)
        DeleteDC(dc);
    clock_free(p.px);
}

/* Draws when the time it shows is no longer right and somebody can see it.
   The second hand moves on a timer set for the next full second; the other
   styles need no more than the poll. */
static void tick(HWND msg, BOOL seen)
{
    SYSTEMTIME t;
    BOOL due;
    if (!k.wnd)
        return;
    GetLocalTime(&t);
    due = !k.shown.wYear || t.wMinute != k.shown.wMinute || t.wHour != k.shown.wHour || t.wDay != k.shown.wDay ||
          (k.style == CLOCK_HANDS && t.wSecond != k.shown.wSecond);
    if (due && (!seen || (k.shown.wYear && desktop_covered_area(msg, &k.rc))))
        return; /* the next poll looks again */
    if (due)
        show(&t);
    if (k.style == CLOCK_HANDS && due)
        SetTimer(msg, CLOCK_TIMER, 1000 - t.wMilliseconds + 5, NULL);
}

void clock_config(const Config *c)
{
    BOOL moved = k.style != (int)c->clock || k.size != (int)c->clock_size || k.x != (int)c->clock_x ||
                 k.y != (int)c->clock_y || !str_ieq(k.screen, c->clock_screen);
    k.style = (int)c->clock;
    k.size = (int)c->clock_size;
    k.x = (int)c->clock_x;
    k.y = (int)c->clock_y;
    str_copy(k.screen, c->clock_screen, SCREEN_ID_MAX);
    if (!k.style)
        drop();
    else if (moved)
        k.shown.wYear = 0; /* the poll that follows draws it */
}

void clock_poll(HWND msg, BOOL seen)
{
    RECT was = k.rc;
    if (!k.style)
        return;
    if (k.wnd && (!IsWindow(k.wnd) || !IsWindow(k.host)))
        drop(); /* Explorer started again */
    if (!find_screen())
        return;
    if (!EqualRect(&was, &k.rc))
        k.shown.wYear = 0;
    if (!k.wnd && !attach())
        return;
    desktop_clock_order(k.wnd, k.icons);
    k.seen = seen;
    tick(msg, seen);
}

void clock_timer(HWND msg)
{
    KillTimer(msg, CLOCK_TIMER);
    if (k.wnd && IsWindow(k.wnd))
        tick(msg, k.seen);
}

void clock_close(void) { drop(); }
