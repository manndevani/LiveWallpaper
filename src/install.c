/* install.c - see install.h. */
#include "common.h"
#include "install.h"
#include "ipc.h"
#include "autostart.h"
#include "lock.h"
#include "config.h"
#include "settings.h"
#include "version.h"
#include <shlobj.h>
#include <shellapi.h>

#ifdef LW_TEST_INSTALL /* test builds install into LW_INSTALL_DIR, under another name */
#define UNINSTALL_KEY L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\livewall_test"
#define LINK_NAME L"livewall test.lnk"
#else
#define UNINSTALL_KEY L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\livewall"
#define LINK_NAME L"livewall.lnk"
#endif

#ifdef LW_TEST_SCREENS
static const BOOL kRunInPlace = TRUE; /* test builds run where they are */
#else
static const BOOL kRunInPlace = FALSE;
#endif
#ifdef LW_TEST_INSTALL
static const BOOL kTestInstall = TRUE;
#else
static const BOOL kTestInstall = FALSE;
#endif

/* %LOCALAPPDATA%\Programs\livewall: Windows' folder for programs installed
   for one user (FOLDERID_UserProgramFiles). Read from the environment so
   the engine doesn't load the shell's folder code on every start. */
static BOOL install_dir(WCHAR *out)
{
#ifdef LW_TEST_INSTALL
    DWORD t = GetEnvironmentVariableW(L"LW_INSTALL_DIR", out, MAX_PATH);
    if (t && t < MAX_PATH)
        return TRUE;
#endif
    DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", out, MAX_PATH);
    if (!n || n >= MAX_PATH - 40)
        return FALSE;
    str_cat(out, L"\\Programs\\livewall", MAX_PATH);
    return TRUE;
}

static void join(WCHAR *out, const WCHAR *dir, const WCHAR *name)
{
    str_copy(out, dir, MAX_PATH);
    str_cat(out, L"\\", MAX_PATH);
    str_cat(out, name, MAX_PATH);
}

/* The whole file, or NULL. *size is set. */
static BYTE *read_all(const WCHAR *path, DWORD *size)
{
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    BYTE *b = NULL;
    DWORD got = 0;
    *size = 0;
    if (f == INVALID_HANDLE_VALUE)
        return NULL;
    *size = GetFileSize(f, NULL);
    if (*size != INVALID_FILE_SIZE && *size < 64u * 1024 * 1024)
        b = (BYTE *)mem_alloc(*size + 1);
    if (b && (!ReadFile(f, b, *size, &got, NULL) || got != *size)) {
        mem_free(b);
        b = NULL;
    }
    CloseHandle(f);
    return b;
}

static BOOL same_file(const WCHAR *a, const WCHAR *b)
{
    DWORD na, nb, i;
    BYTE *x = read_all(a, &na), *y = read_all(b, &nb);
    BOOL same = x && y && na == nb;
    for (i = 0; same && i < na; i++)
        same = x[i] == y[i];
    mem_free(x);
    mem_free(y);
    return same;
}

static void start_menu_link(WCHAR *out)
{
    PWSTR p = NULL;
    out[0] = 0;
    if (SUCCEEDED(SHGetKnownFolderPath(&FOLDERID_Programs, 0, NULL, &p)) && str_len(p) < MAX_PATH - 20)
        join(out, p, LINK_NAME);
    CoTaskMemFree(p);
}

static void make_shortcut(const WCHAR *exe, const WCHAR *dir)
{
    WCHAR lnk[MAX_PATH];
    IShellLinkW *sl = NULL;
    IPersistFile *pf = NULL;
    start_menu_link(lnk);
    if (!lnk[0] || FAILED(CoCreateInstance(&CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, &IID_IShellLinkW, (void **)&sl)))
        return;
    IShellLinkW_SetPath(sl, exe);
    IShellLinkW_SetWorkingDirectory(sl, dir);
    IShellLinkW_SetDescription(sl, L"Live wallpaper for your desktop");
    if (SUCCEEDED(IShellLinkW_QueryInterface(sl, &IID_IPersistFile, (void **)&pf)))
        IPersistFile_Save(pf, lnk, TRUE);
    RELEASE(pf);
    RELEASE(sl);
}

static void set_str(HKEY k, const WCHAR *name, const WCHAR *v)
{
    RegSetValueExW(k, name, 0, REG_SZ, (const BYTE *)v, (DWORD)(str_len(v) + 1) * sizeof(WCHAR));
}

static void set_dword(HKEY k, const WCHAR *name, DWORD v) { RegSetValueExW(k, name, 0, REG_DWORD, (const BYTE *)&v, 4); }

/* The entry in Settings > Apps > Installed apps. */
static void register_app(const WCHAR *exe, const WCHAR *dir, DWORD size)
{
    WCHAR v[MAX_PATH + 32];
    HKEY k;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, UNINSTALL_KEY, 0, NULL, 0, KEY_SET_VALUE, NULL, &k, NULL) != ERROR_SUCCESS)
        return;
    set_str(k, L"DisplayName", L"livewall");
    set_str(k, L"DisplayVersion", L"" LW_VERSION_STR);
    set_str(k, L"Publisher", L"livewall");
    set_str(k, L"URLInfoAbout", L"https://github.com/manndevani/LiveWallpaper");
    set_str(k, L"DisplayIcon", exe);
    set_str(k, L"InstallLocation", dir);
    wsprintfW(v, L"\"%s\" -" UNINSTALL_FLAG, exe);
    set_str(k, L"UninstallString", v);
    set_dword(k, L"NoModify", 1);
    set_dword(k, L"NoRepair", 1);
    set_dword(k, L"EstimatedSize", (size + 1023) / 1024);
    RegCloseKey(k);
}

/* Until 2026-12-26 a browser page could play Steam scenes: its files and that browser's own, about 120 MB, that nothing
   reads any more. */
static void drop_leftovers(void)
{
    static const WCHAR *const names[] = {L"player", L"web-snapshot"};
    static WCHAR local[MAX_PATH], from[MAX_PATH + 1]; /* a list that ends with an empty name */
    SHFILEOPSTRUCTW op;
    DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", local, MAX_PATH);
    UINT i;
    if (kTestInstall || !n || n >= MAX_PATH - 40)
        return;
    str_cat(local, L"\\livewall", MAX_PATH);
    for (i = 0; i < sizeof names / sizeof names[0]; i++) {
        memset(from, 0, sizeof from);
        join(from, local, names[i]);
        if (GetFileAttributesW(from) == INVALID_FILE_ATTRIBUTES)
            continue;
        memset(&op, 0, sizeof op);
        op.wFunc = FO_DELETE;
        op.pFrom = from;
        op.fFlags = FOF_NO_UI;
        SHFileOperationW(&op);
    }
}

static BOOL launch(const WCHAR *exe, const WCHAR *args)
{
    static WCHAR cmd[MAX_PATH * 2 + 64];
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    wsprintfW(cmd, L"\"%s\" %s", exe, args);
    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    if (!CreateProcessW(exe, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi))
        return FALSE;
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return TRUE;
}

/* A Settings window left open runs the old version's code, and opening
   Settings again would only bring that window forward. Close it (as its
   own close button would) and say whether there was one. */
static BOOL settings_close(void)
{
    HWND h = FindWindowW(SETTINGS_CLASS, NULL);
    DWORD pid = 0;
    HANDLE p;
    if (!h)
        return FALSE;
    GetWindowThreadProcessId(h, &pid);
    p = OpenProcess(SYNCHRONIZE, FALSE, pid);
    PostMessageW(h, WM_CLOSE, 0, 0);
    if (p) {
        WaitForSingleObject(p, 3000); /* if it doesn't end, the rename below still works */
        CloseHandle(p);
    }
    return TRUE;
}

BOOL install_handover(const WCHAR *args)
{
    BOOL reopen = FALSE, ok;
    static WCHAR me[MAX_PATH], dir[MAX_PATH], exe[MAX_PATH], old[MAX_PATH];
    WIN32_FILE_ATTRIBUTE_DATA fa;

    if (!GetModuleFileNameW(NULL, me, MAX_PATH) || !install_dir(dir))
        return FALSE;
    join(exe, dir, L"livewall.exe");
    join(old, dir, L"livewall.old.exe");
    if (str_ieq(me, exe)) {
        DeleteFileW(old); /* left by the last update; fails while still running */
        return FALSE;
    }
    if (kRunInPlace)
        return FALSE;

    if (!same_file(me, exe)) {
        /* A new or different version. An engine running from the old one
           stops first (it keeps the sign-in picture: this is an update).
           A running exe can't be overwritten but can be renamed. An open
           Settings window closes, and opens again from the new copy. */
        reopen = settings_close();
        engine_stop(FALSE);
        SHCreateDirectoryExW(NULL, dir, NULL);
        DeleteFileW(old);
        MoveFileExW(exe, old, MOVEFILE_REPLACE_EXISTING);
        if (!CopyFileW(me, exe, FALSE)) {
            log_line(L"could not copy livewall to %s (%u); running from %s", dir, GetLastError(), me);
            MoveFileExW(old, exe, 0);
            return FALSE;
        }
        log_line(L"installed version %s in %s", L"" LW_VERSION_STR, dir);
        drop_leftovers();
    }
    if (!GetFileAttributesExW(exe, GetFileExInfoStandard, &fa))
        fa.nFileSizeLow = 0;
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    make_shortcut(exe, dir);
    CoUninitialize();
    register_app(exe, dir, fa.nFileSizeLow);
    ok = launch(exe, args);
    if (ok && reopen)
        launch(exe, L"-settings");
    return ok;
}

/* ---- -uninstall --------------------------------------------------------- */

static Config ucfg;

int uninstall_run(void)
{
    static WCHAR dir[MAX_PATH], local[MAX_PATH], lnk[MAX_PATH], data[MAX_PATH], cmd[3 * MAX_PATH + 128],
        shell[MAX_PATH];
    static WCHAR sysdir[MAX_PATH];
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    LockState ls;
    HMODULE ue;
    DWORD n;

    app_dir(data);
    if (MessageBoxW(NULL,
                    L"Remove livewall from this PC?\n\nYour own Windows background is put back. Your settings and "
                    L"the wallpapers you downloaded stay in your AppData\\Roaming\\livewall folder; delete it "
                    L"too if you no longer need them.",
                    L"Uninstall livewall", MB_OKCANCEL | MB_ICONQUESTION | MB_DEFBUTTON2) != IDOK)
        return 1;

    engine_stop(TRUE); /* puts the user's own background back */
    if (!kTestInstall) { /* a test leaves the PC's real settings alone */
        autostart_apply(FALSE);
        lock_query(&ls);
        if (ls.ours)
            lock_apply(FALSE, ls.minutes, ls.secure);
        config_load(&ucfg);
        if (ucfg.grace_before[0])
            grace_restore_run(); /* asks for admin rights, as on Exit */
    }

    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    start_menu_link(lnk);
    CoUninitialize();
    if (lnk[0])
        DeleteFileW(lnk);
    RegDeleteKeyW(HKEY_CURRENT_USER, UNINSTALL_KEY);

    /* The video helper's sandbox profile (sandbox.c). */
    ue = LoadLibraryExW(L"userenv.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (ue) {
        typedef HRESULT(WINAPI * DeleteFn)(PCWSTR);
        DeleteFn del = (DeleteFn)(void *)GetProcAddress(ue, "DeleteAppContainerProfile");
        if (del)
            del(L"livewall.decoder");
    }

    /* The program folder (this exe is in it, so it goes once we have
       ended) and %LOCALAPPDATA%\livewall (the screen saver copy and the
       web page cache). */
    install_dir(dir);
    n = GetEnvironmentVariableW(L"LOCALAPPDATA", local, MAX_PATH);
    if (!n || n >= MAX_PATH - 16 || kTestInstall)
        local[0] = 0;
    else
        str_cat(local, L"\\livewall", MAX_PATH);
    GetSystemDirectoryW(shell, MAX_PATH);
    str_copy(sysdir, shell, MAX_PATH);
    str_cat(shell, L"\\cmd.exe", MAX_PATH);
    wsprintfW(cmd, L"\"%s\" /d /c ping -n 3 127.0.0.1 >nul & rmdir /s /q \"%s\"%s%s%s", shell, dir,
              local[0] ? L" & rmdir /s /q \"" : L"", local, local[0] ? L"\"" : L"");
    log_line(L"uninstalled");
    MessageBoxW(NULL, L"livewall was removed.", L"Uninstall livewall", MB_OK | MB_ICONINFORMATION);
    /* Last: the folders go a moment after this process has ended. */
    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    if (CreateProcessW(shell, cmd, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, sysdir, &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
    return 0;
}
