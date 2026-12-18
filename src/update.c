/* update.c - see update.h. */
#include "common.h"
#include "update.h"
#include "gallery.h"
#include "ipc.h"
#include <shellapi.h>

#define ANSWER_MAX (512u << 10) /* GitHub's answer: the release and its notes */

static void ini(WCHAR *p)
{
    app_dir(p);
    str_cat(p, L"\\config.ini", MAX_PATH);
}

UINT update_parse(const WCHAR *s)
{
    UINT part[3] = {0, 0, 0}, i = 0, digits = 0;
    if (*s == 'v' || *s == 'V')
        s++;
    for (;; s++) {
        if (*s >= '0' && *s <= '9') {
            part[i] = part[i] * 10 + (UINT)(*s - '0');
            if (++digits > 3 || part[i] > 255)
                return 0;
        } else if (*s == '.' && digits && i < 2) {
            i++;
            digits = 0;
        } else {
            break;
        }
    }
    if (*s || i != 2 || !digits)
        return 0; /* "0.5", "0.5.0-beta", "1.2.3.4": not a release this build can compare */
    return UPDATE_PACK(part[0], part[1], part[2]);
}

BOOL update_available(WCHAR *out)
{
    WCHAR p[MAX_PATH];
    ini(p);
    GetPrivateProfileStringW(L"update", L"latest", L"", out, 16, p);
    return update_parse(out) > UPDATE_THIS;
}

/* Today, in days since 1601 (UTC). */
static UINT today(void)
{
    FILETIME ft;
    ULARGE_INTEGER u;
    GetSystemTimeAsFileTime(&ft);
    u.LowPart = ft.dwLowDateTime;
    u.HighPart = ft.dwHighDateTime;
    return (UINT)(u.QuadPart / 864000000000ull);
}

/* The value of the top-level "tag_name" in GitHub's answer, as text. The
   release object is the only one in the answer with that key. */
static BOOL tag_name(const char *t, DWORD n, WCHAR *out, int cap)
{
    static const char key[] = "\"tag_name\"";
    DWORD i, k = sizeof key - 1;
    int o = 0;
    for (i = 0; i + k <= n; i++) {
        if (memcmp(t + i, key, k))
            continue;
        i += k;
        while (i < n && (t[i] == ' ' || t[i] == ':' || t[i] == '\t' || t[i] == '\r' || t[i] == '\n'))
            i++;
        if (i >= n || t[i++] != '"')
            return FALSE;
        while (i < n && t[i] != '"' && o < cap - 1) {
            if (t[i] < 0x20 || t[i] > 0x7e || t[i] == '\\')
                return FALSE; /* a version number is plain ASCII */
            out[o++] = (WCHAR)t[i++];
        }
        out[o] = 0;
        return i < n && t[i] == '"';
    }
    return FALSE;
}

/* Asks GitHub for the latest release and writes [update] checked and latest. */
UpdateResult update_check(void)
{
    WCHAR p[MAX_PATH], tag[32], num[16];
    BYTE *body = NULL;
    DWORD len = 0;
    UINT ver;

    ini(p);
    if (!net_get_https(L"api.github.com", L"/repos/manndevani/LiveWallpaper/releases/latest",
                       L"Accept: application/vnd.github+json\r\nX-GitHub-Api-Version: 2022-11-28", &body, &len,
                       ANSWER_MAX))
        return UPDATE_FAILED; /* offline, or no release yet */
    ver = tag_name((const char *)body, len, tag, 32) ? update_parse(tag) : 0;
    mem_free(body);
    wsprintfW(num, L"%u", today());
    WritePrivateProfileStringW(L"update", L"checked", num, p);
    if (!ver)
        return UPDATE_FAILED;
    wsprintfW(num, L"%u.%u.%u", ver >> 16, (ver >> 8) & 255, ver & 255);
    WritePrivateProfileStringW(L"update", L"latest", num, p);
    return ver > UPDATE_THIS ? UPDATE_NEWER : UPDATE_LATEST;
}

void update_told(void)
{
    WCHAR p[MAX_PATH], latest[16];
    ini(p);
    GetPrivateProfileStringW(L"update", L"latest", L"", latest, 16, p);
    WritePrivateProfileStringW(L"update", L"told", latest, p);
}

int update_run(const WCHAR *args)
{
    WCHAR p[MAX_PATH], told[16], latest[16];
    UINT ver;
    HWND engine;

    while (*args == ' ')
        args++;
    if (str_ieq(args, L"open")) {
        ShellExecuteW(NULL, L"open", UPDATE_PAGE, NULL, NULL, SW_SHOWNORMAL);
        return 0;
    }

    ini(p);
    if (!GetPrivateProfileIntW(L"update", L"check", 1, p))
        return 0; /* turned off in Settings */
    if (GetPrivateProfileIntW(L"update", L"checked", 0, p) == (int)today())
        return 0; /* once a day is plenty (Settings' "Check now" asks any time) */
    switch (update_check()) {
    case UPDATE_FAILED:
        return 1; /* try again at the next round */
    case UPDATE_LATEST:
        return 0;
    default:
        break;
    }
    GetPrivateProfileStringW(L"update", L"latest", L"", latest, 16, p);
    ver = update_parse(latest);
    GetPrivateProfileStringW(L"update", L"told", L"", told, 16, p);
    if (update_parse(told) >= ver)
        return 0; /* already told about this one (or a newer one) */
    engine = engine_window();
    if (engine && PostMessageW(engine, RegisterWindowMessageW(MSG_UPDATE), ver, 0))
        update_told();
    return 0;
}
