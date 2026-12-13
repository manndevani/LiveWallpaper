/* wefind.c - see wefind.h.
 *
 * Two places say where Steam put Wallpaper Engine (Steam app 431960):
 *   1. Windows' list of installed programs: the key "Steam App 431960" under
 *      ...\CurrentVersion\Uninstall (32-bit view, as Steam is 32-bit), value
 *      InstallLocation, e.g. "C:\Program Files (x86)\Steam\steamapps\common\wallpaper_engine".
 *   2. Steam's own list of library folders, <Steam>\steamapps\libraryfolders.vdf
 *      ("path" "D:\\SteamLibrary" per library), with <library>\steamapps\common\wallpaper_engine.
 *      Steam's folder is HKCU\Software\Valve\Steam SteamPath (written with '/').
 * Either way the folder counts only if assets\shaders\common.h is in it.
 * A folder the user chose in Settings (config.ini [scene] we_folder) is tried
 * before both, for a copy Steam doesn't know about. */
#include "common.h"
#include "config.h"
#include "wefind.h"

#define UNINSTALL L"Microsoft\\Windows\\CurrentVersion\\Uninstall\\Steam App 431960"

static BOOL is_file(const WCHAR *p)
{
    DWORD a = GetFileAttributesW(p);
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

/* we: Wallpaper Engine's own folder. Fills out with its assets folder. */
static BOOL try_dir(const WCHAR *we, WCHAR *out)
{
    static WCHAR probe[MAX_PATH];
    int n;
    if (!we[0] || str_len(we) > MAX_PATH - 40)
        return FALSE;
    str_copy(out, we, MAX_PATH);
    for (n = str_len(out); n > 0 && (out[n - 1] == '\\' || out[n - 1] == '/'); n--)
        out[n - 1] = 0;
    str_cat(out, L"\\assets", MAX_PATH);
    str_copy(probe, out, MAX_PATH);
    str_cat(probe, L"\\shaders\\common.h", MAX_PATH);
    return is_file(probe);
}

/* The folder the user chose may be Wallpaper Engine's own or its assets. */
static BOOL try_chosen(const WCHAR *we, WCHAR *out)
{
    static WCHAR up[MAX_PATH];
    int n;
    if (try_dir(we, out))
        return TRUE;
    str_copy(up, we, MAX_PATH);
    n = str_len(up);
    while (n > 0 && (up[n - 1] == '\\' || up[n - 1] == '/'))
        up[--n] = 0;
    if (!str_ieq(path_file(up), L"assets"))
        return FALSE;
    up[path_file(up) - up] = 0;
    return try_dir(up, out);
}

BOOL we_folder_ok(const WCHAR *dir)
{
    static WCHAR out[MAX_PATH];
    return try_chosen(dir, out);
}

static BOOL reg_text(HKEY root, const WCHAR *key, const WCHAR *name, WCHAR *out)
{
    DWORD size = MAX_PATH * sizeof(WCHAR);
    out[0] = 0;
    return RegGetValueW(root, key, name, RRF_RT_REG_SZ, NULL, out, &size) == ERROR_SUCCESS && out[0];
}

static char *find_text(char *s, const char *what)
{
    for (; *s; s++) {
        int i = 0;
        while (what[i] && s[i] == what[i])
            i++;
        if (!what[i])
            return s;
    }
    return NULL;
}

/* Each library in libraryfolders.vdf, tried in turn. */
static BOOL from_libraries(const WCHAR *steam, WCHAR *out)
{
    static WCHAR path[MAX_PATH], lib[MAX_PATH];
    static char one[MAX_PATH * 2];
    char *text, *p;
    int len;
    BOOL found = FALSE;

    str_copy(path, steam, MAX_PATH);
    str_cat(path, L"\\steamapps\\libraryfolders.vdf", MAX_PATH);
    if (!file_read(path, 1024 * 1024, &text, &len))
        return FALSE;
    for (p = text; !found && (p = find_text(p, "\"path\"")) != NULL;) {
        int n = 0;
        p += 6;
        while (*p == ' ' || *p == '\t')
            p++;
        if (*p++ != '"')
            continue;
        while (*p && *p != '"' && n < (int)sizeof one - 1) {
            if (*p == '\\' && p[1]) /* "\\" in the file is one backslash */
                p++;
            one[n++] = *p++;
        }
        one[n] = 0;
        if (!MultiByteToWideChar(CP_UTF8, 0, one, -1, lib, MAX_PATH) || str_len(lib) > MAX_PATH - 60)
            continue;
        str_cat(lib, L"\\steamapps\\common\\wallpaper_engine", MAX_PATH);
        found = try_dir(lib, out);
    }
    mem_free(text);
    return found;
}

static int g_state; /* 0 not looked yet, 1 found, 2 not there */

void we_forget(void)
{
    g_state = 0;
}

BOOL we_assets_dir(WCHAR *out)
{
    static WCHAR found[MAX_PATH], dir[MAX_PATH];
    static Config c;
    int state = g_state;
    if (!state) {
        WCHAR *p;
        state = 2;
        config_load(&c);
        if (c.we_folder[0] && try_chosen(c.we_folder, found))
            state = 1;
        else if (reg_text(HKEY_LOCAL_MACHINE, L"SOFTWARE\\WOW6432Node\\" UNINSTALL, L"InstallLocation", dir) && try_dir(dir, found))
            state = 1;
        else if (reg_text(HKEY_LOCAL_MACHINE, L"SOFTWARE\\" UNINSTALL, L"InstallLocation", dir) && try_dir(dir, found))
            state = 1;
        else if (reg_text(HKEY_CURRENT_USER, L"Software\\Valve\\Steam", L"SteamPath", dir)) {
            for (p = dir; *p; p++)
                if (*p == '/')
                    *p = '\\';
            if (from_libraries(dir, found))
                state = 1;
        }
        log_line(state == 1 ? L"Wallpaper Engine's assets: %s" : L"Wallpaper Engine is not installed%s",
                 state == 1 ? found : L"");
    }
    g_state = state;
    if (state == 1)
        str_copy(out, found, MAX_PATH);
    return state == 1;
}
