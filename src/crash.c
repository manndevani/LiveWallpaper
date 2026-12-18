/* crash.c - see crash.h. */
#include "common.h"
#include "crash.h"
#include "ipc.h"
#include "autostart.h"
#include "version.h"
#include <psapi.h>
#include <dbghelp.h>

#define KEEP_REPORTS 5       /* the newest few; older ones are deleted */
#define RESTART_AFTER_S 60   /* an engine that stops sooner isn't started again (it would just stop again) */
#define RESTARTS_PER_HOUR 3

/* ---- in the process that stops ----------------------------------------- */

static WCHAR g_role[16];
static ULONGLONG g_start;
static volatile LONG g_once;
static EXCEPTION_POINTERS *g_ep;
static DWORD g_tid;

/* Starts the -crash helper and waits for it. Runs on a new thread: the
   faulting thread may have no stack left (a stack overflow). */
static DWORD WINAPI start_helper(void *unused)
{
    static WCHAR exe[MAX_PATH], cmd[MAX_PATH + 128];
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    ULONG64 a = (ULONG64)(ULONG_PTR)g_ep;
    (void)unused;
    GetModuleFileNameW(NULL, exe, MAX_PATH);
    wsprintfW(cmd, L"\"%s\" -" CRASH_FLAG L" %lu %lu %08lx%08lx %s %lu", exe, GetCurrentProcessId(), g_tid,
              (DWORD)(a >> 32), (DWORD)a, g_role, (DWORD)((GetTickCount64() - g_start) / 1000));
    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    si.dwFlags = QUIET_START;
    if (CreateProcessW(exe, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) {
        CloseHandle(pi.hThread);
        WaitForSingleObject(pi.hProcess, 120 * 1000); /* it ends this process once the dump is saved */
        CloseHandle(pi.hProcess);
    }
    return 0;
}

static LONG WINAPI on_fault(EXCEPTION_POINTERS *ep)
{
    if (InterlockedExchange(&g_once, 1) == 0) {
        HANDLE t;
        g_ep = ep;
        g_tid = GetCurrentThreadId();
        t = CreateThread(NULL, 64 * 1024, start_helper, NULL, STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
        if (t) {
            WaitForSingleObject(t, INFINITE);
            CloseHandle(t);
        } else {
            start_helper(NULL);
        }
    } else if (g_tid != GetCurrentThreadId()) {
        Sleep(120 * 1000); /* another thread is being reported: the helper ends us */
    }
    /* No helper (or it failed): end quietly, without Windows' own dialog. */
    TerminateProcess(GetCurrentProcess(), ep->ExceptionRecord->ExceptionCode);
    return EXCEPTION_EXECUTE_HANDLER;
}

#ifdef LW_TEST_SCREENS
/* Test builds only: LW_TEST_CRASH=<role>:<av|stack>[:<seconds>] makes that
   part fault on purpose, on a thread of its own, to check all of the above.
   Only once: the variable is cleared, so a restarted engine doesn't inherit it. */
#pragma warning(disable : 4717) /* deeper() is meant to run out of stack */
static int __declspec(noinline) deeper(volatile char *up)
{
    volatile char pad[1024];
    pad[0] = up ? up[0] : 1;
    return deeper(pad) + pad[1];
}

static DWORD WINAPI test_fault(void *arg)
{
    ULONG_PTR a = (ULONG_PTR)arg;
    Sleep((DWORD)(a >> 1) * 1000);
    if (a & 1)
        return (DWORD)deeper(NULL);
    *(volatile int *)(ULONG_PTR)8 = 1;
    return 0;
}

static void test_crash(void)
{
    WCHAR v[64];
    const WCHAR *p;
    ULONG_PTR secs = 0;
    int n = str_len(g_role);
    if (!GetEnvironmentVariableW(L"LW_TEST_CRASH", v, 64) || n >= 60 || v[n] != ':')
        return;
    v[n] = 0;
    if (!str_ieq(v, g_role))
        return;
    SetEnvironmentVariableW(L"LW_TEST_CRASH", NULL);
    for (p = v + n + 1; *p && *p != ':'; p++) {}
    for (p += *p ? 1 : 0; *p >= '0' && *p <= '9'; p++)
        secs = secs * 10 + (*p - '0');
    CloseHandle(CreateThread(NULL, 0, test_fault, (void *)(((secs ? secs : 3) << 1) | (v[n + 1] == 's')), 0, NULL));
}
#endif

void crash_watch(const WCHAR *role)
{
    str_copy(g_role, role, 16);
    g_start = GetTickCount64();
    SetUnhandledExceptionFilter(on_fault);
#ifdef LW_TEST_SCREENS
    test_crash();
#endif
}

/* ---- the -crash helper -------------------------------------------------- */

typedef BOOL(WINAPI *DumpFn)(HANDLE, DWORD, HANDLE, MINIDUMP_TYPE, PMINIDUMP_EXCEPTION_INFORMATION,
                              PMINIDUMP_USER_STREAM_INFORMATION, PMINIDUMP_CALLBACK_INFORMATION);
typedef LONG(WINAPI *RtlGetVersionFn)(OSVERSIONINFOW *);

static void crash_dir(WCHAR *out)
{
    app_dir(out);
    str_cat(out, L"\\crashes", MAX_PATH);
    CreateDirectoryW(out, NULL);
}

static void ini_path(WCHAR *p)
{
    app_dir(p);
    str_cat(p, L"\\config.ini", MAX_PATH);
}

static const WCHAR *arg_next(const WCHAR *s, WCHAR *out, int cap)
{
    int n = 0;
    while (*s == ' ')
        s++;
    for (; *s && *s != ' '; s++)
        if (n < cap - 1)
            out[n++] = *s;
    out[n] = 0;
    return s;
}

static ULONG64 parse_num(const WCHAR *s, int base)
{
    ULONG64 v = 0;
    for (;; s++) {
        int d = *s >= '0' && *s <= '9' ? *s - '0' : (*s | 0x20) >= 'a' && (*s | 0x20) <= 'f' ? (*s | 0x20) - 'a' + 10 : 99;
        if (d >= base)
            return v;
        v = v * base + d;
    }
}

static void hex64(WCHAR *out, ULONG64 v)
{
    wsprintfW(out, L"0x%08lX%08lX", (DWORD)(v >> 32), (DWORD)v);
}

static const WCHAR *role_name(const WCHAR *role)
{
    static const WCHAR *const names[][2] = {
        {L"engine", L"the wallpaper (engine)"}, {L"screen", L"one screen's own wallpaper"},
        {L"settings", L"the Settings window"},  {L"web", L"the web page helper"},
        {L"saver", L"the screen saver"},         {L"update", L"the update check"},
    };
    int i;
    for (i = 0; i < (int)(sizeof names / sizeof names[0]); i++)
        if (str_ieq(role, names[i][0]))
            return names[i][1];
    return role;
}

static const WCHAR *code_name(DWORD code)
{
    switch (code) {
    case EXCEPTION_ACCESS_VIOLATION: return L"memory access violation";
    case EXCEPTION_STACK_OVERFLOW: return L"stack overflow";
    case EXCEPTION_IN_PAGE_ERROR: return L"a file it was reading went away";
    case EXCEPTION_ILLEGAL_INSTRUCTION: return L"illegal instruction";
    case EXCEPTION_INT_DIVIDE_BY_ZERO: return L"division by zero";
    case EXCEPTION_BREAKPOINT: return L"breakpoint";
    case 0xC0000409: return L"stopped by a safety check";
    case 0xC0000374: return L"memory heap damaged";
    default: return L"exception";
    }
}

/* "d3d11.dll+0x1A2B3": which module the address is in, and where. */
static void where(HANDLE proc, ULONG64 addr, WCHAR *out)
{
    static HMODULE mods[1024];
    DWORD bytes = 0, i;
    WCHAR name[64], off[24];
    if (EnumProcessModulesEx(proc, mods, sizeof mods, &bytes, LIST_MODULES_ALL)) {
        for (i = 0; i < bytes / sizeof(HMODULE) && i < 1024; i++) {
            MODULEINFO mi;
            ULONG64 base;
            if (!GetModuleInformation(proc, mods[i], &mi, sizeof mi))
                continue;
            base = (ULONG64)(ULONG_PTR)mi.lpBaseOfDll;
            if (addr >= base && addr < base + mi.SizeOfImage && GetModuleBaseNameW(proc, mods[i], name, 64)) {
                wsprintfW(out, L"%s+0x%lX", name, (DWORD)(addr - base));
                return;
            }
        }
    }
    hex64(off, addr);
    wsprintfW(out, L"%s (in no loaded module)", off);
}

static void write_utf8(const WCHAR *path, const WCHAR *text)
{
    static char buf[8192];
    DWORD w;
    int n = WideCharToMultiByte(CP_UTF8, 0, text, -1, buf, sizeof buf, NULL, NULL);
    HANDLE f = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE)
        return;
    if (n > 1)
        WriteFile(f, buf, (DWORD)(n - 1), &w, NULL);
    CloseHandle(f);
}

/* Deletes all but the newest KEEP_REPORTS reports (with their dumps), and
   counts the engine's reports from the last hour. Names sort by time. */
static int tidy(const WCHAR *dir)
{
    static WCHAR names[64][64], path[MAX_PATH];
    WIN32_FIND_DATAW fd;
    FILETIME now;
    ULONG64 hour_ago;
    HANDLE h;
    int n = 0, recent = 0, i, j;

    GetSystemTimeAsFileTime(&now);
    hour_ago = (((ULONG64)now.dwHighDateTime << 32) | now.dwLowDateTime) - 3600ULL * 10000000ULL;
    wsprintfW(path, L"%s\\crash-*.txt", dir);
    h = FindFirstFileW(path, &fd);
    if (h == INVALID_HANDLE_VALUE)
        return 0;
    do {
        ULONG64 t = ((ULONG64)fd.ftLastWriteTime.dwHighDateTime << 32) | fd.ftLastWriteTime.dwLowDateTime;
        int len = str_len(fd.cFileName);
        if (len < 11 || len >= 64)
            continue;
        if (t > hour_ago && str_ieq(fd.cFileName + len - 11, L"-engine.txt"))
            recent++;
        if (n < 64)
            str_copy(names[n++], fd.cFileName, 64);
    } while (FindNextFileW(h, &fd));
    FindClose(h);

    for (i = 1; i < n; i++) /* oldest first */
        for (j = i; j > 0 && CompareStringOrdinal(names[j - 1], -1, names[j], -1, FALSE) == CSTR_GREATER_THAN; j--) {
            WCHAR t[64];
            str_copy(t, names[j], 64);
            str_copy(names[j], names[j - 1], 64);
            str_copy(names[j - 1], t, 64);
        }
    for (i = 0; i < n - KEEP_REPORTS; i++) {
        wsprintfW(path, L"%s\\%s", dir, names[i]);
        DeleteFileW(path);
        str_copy(path + str_len(path) - 4, L".dmp", 5);
        DeleteFileW(path);
    }
    return recent;
}

int crash_run(const WCHAR *args)
{
    static WCHAR a[5][32], dir[MAX_PATH], base[MAX_PATH], path[MAX_PATH], ini[MAX_PATH], text[2048];
    WCHAR place[96], addr[24], ago[48], when[32], name[64];
    DWORD pid, tid, secs, code = 0;
    ULONG64 ep;
    HANDLE proc, f;
    HMODULE dbghelp;
    DumpFn dump;
    EXCEPTION_POINTERS ptrs;
    EXCEPTION_RECORD rec;
    OSVERSIONINFOW ov;
    RtlGetVersionFn rtl_ver;
    SYSTEMTIME t;
    BOOL dumped = FALSE, restart;
    int i, recent;

    for (i = 0; i < 5; i++)
        args = arg_next(args, a[i], 32);
    pid = (DWORD)parse_num(a[0], 10);
    tid = (DWORD)parse_num(a[1], 10);
    ep = parse_num(a[2], 16);
    secs = (DWORD)parse_num(a[4], 10);
    proc = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ | PROCESS_DUP_HANDLE | PROCESS_TERMINATE |
                           SYNCHRONIZE, FALSE, pid);
    if (!proc)
        return 1;

    /* What went wrong, and where, read from the stopped process. */
    memset(&rec, 0, sizeof rec);
    if (ReadProcessMemory(proc, (void *)(ULONG_PTR)ep, &ptrs, sizeof ptrs, NULL) &&
        ReadProcessMemory(proc, ptrs.ExceptionRecord, &rec, sizeof rec, NULL))
        code = rec.ExceptionCode;
    where(proc, (ULONG64)(ULONG_PTR)rec.ExceptionAddress, place);

    GetLocalTime(&t);
    crash_dir(dir);
    wsprintfW(name, L"crash-%04u%02u%02u-%02u%02u%02u-%s", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, a[3]);
    wsprintfW(base, L"%s\\%s", dir, name);

    /* The minidump: the threads' stacks and the list of loaded modules, a
       few hundred KB. It stays on this PC. */
    dbghelp = LoadLibraryExW(L"dbghelp.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    dump = dbghelp ? (DumpFn)(void *)GetProcAddress(dbghelp, "MiniDumpWriteDump") : NULL;
    wsprintfW(path, L"%s.dmp", base);
    f = dump ? CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL)
             : INVALID_HANDLE_VALUE;
    if (f != INVALID_HANDLE_VALUE) {
        MINIDUMP_EXCEPTION_INFORMATION mei;
        mei.ThreadId = tid;
        mei.ExceptionPointers = (EXCEPTION_POINTERS *)(ULONG_PTR)ep;
        mei.ClientPointers = TRUE;
        dumped = dump(proc, pid, f, (MINIDUMP_TYPE)(MiniDumpNormal | MiniDumpWithThreadInfo | MiniDumpWithUnloadedModules),
                      ep ? &mei : NULL, NULL, NULL);
        CloseHandle(f);
        if (!dumped)
            DeleteFileW(path);
    }

    /* Done with it: end it now, so nothing else of it runs. */
    TerminateProcess(proc, code ? code : 1);
    WaitForSingleObject(proc, 10 * 1000);
    CloseHandle(proc);

    /* The report: plain facts, no names of files or folders. */
    memset(&ov, 0, sizeof ov);
    ov.dwOSVersionInfoSize = sizeof ov;
    rtl_ver = (RtlGetVersionFn)(void *)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion");
    if (rtl_ver)
        rtl_ver(&ov);
    if (secs < 120)
        wsprintfW(ago, L"%lu seconds", secs);
    else if (secs < 2 * 3600)
        wsprintfW(ago, L"%lu minutes", secs / 60);
    else
        wsprintfW(ago, L"%lu hours", secs / 3600);
    wsprintfW(when, L"%04u-%02u-%02u %02u:%02u", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute);
    wsprintfW(text,
              L"livewall %s stopped unexpectedly.\r\n"
              L"When: %s, after running for %s\r\n"
              L"Part: %s\r\n"
              L"Problem: 0x%08lX, %s",
              L"" LW_VERSION_STR, when, ago, role_name(a[3]), code, code_name(code));
    if (code == EXCEPTION_ACCESS_VIOLATION && rec.NumberParameters >= 2) {
        WCHAR line[80];
        hex64(addr, rec.ExceptionInformation[1]);
        wsprintfW(line, L" %s address %s", rec.ExceptionInformation[0] == 1 ? L"writing" : rec.ExceptionInformation[0] == 8 ? L"running" : L"reading", addr);
        str_cat(text, line, 2048);
    }
    {
        WCHAR line[200];
        wsprintfW(line, L"\r\nWhere: %s\r\nWindows: %lu.%lu.%lu\r\n", place, ov.dwMajorVersion, ov.dwMinorVersion,
                  ov.dwBuildNumber);
        str_cat(text, line, 2048);
    }
    wsprintfW(path, L"%s.txt", base);
    write_utf8(path, text);

    recent = tidy(dir);
    restart = str_ieq(a[3], L"engine") && secs >= RESTART_AFTER_S && recent <= RESTARTS_PER_HOUR;
    log_line(L"%s stopped unexpectedly (0x%08lX at %s); saved crashes\\%s.txt%s%s", role_name(a[3]), code, place, name,
             dumped ? L" and .dmp" : L"",
             restart ? L"; starting it again"
             : str_ieq(a[3], L"engine") ? (secs < RESTART_AFTER_S ? L"; not starting it again: it had only just started"
                                                                    : L"; not starting it again: it stopped too often this hour")
                                        : L"");

    /* Settings shows it, and the engine says so once (crash_pending). */
    ini_path(ini);
    str_cat(name, L".txt", 64);
    WritePrivateProfileStringW(L"crash", L"report", name, ini);
    WritePrivateProfileStringW(L"crash", L"told", L"0", ini);

    if (restart)
        spawn_self_quiet(L"-" AUTOSTART_FLAG);
    return 0;
}

/* ---- telling the user ---------------------------------------------------- */

BOOL crash_pending(WCHAR *name, int cap, BOOL *told)
{
    static WCHAR ini[MAX_PATH], path[MAX_PATH];
    ini_path(ini);
    GetPrivateProfileStringW(L"crash", L"report", L"", name, (DWORD)cap, ini);
    if (!name[0] || str_len(name) > 64)
        return FALSE;
    crash_dir(path);
    str_cat(path, L"\\", MAX_PATH);
    str_cat(path, name, MAX_PATH);
    if (GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES) /* deleted by the user */
        return FALSE;
    if (told)
        *told = GetPrivateProfileIntW(L"crash", L"told", 1, ini) != 0;
    return TRUE;
}

void crash_mark_told(void)
{
    WCHAR ini[MAX_PATH];
    ini_path(ini);
    WritePrivateProfileStringW(L"crash", L"told", L"1", ini);
}

void crash_forget(void)
{
    WCHAR ini[MAX_PATH];
    ini_path(ini);
    WritePrivateProfileStringW(L"crash", NULL, NULL, ini);
}

int crash_read_report(const WCHAR *name, WCHAR *out, int cap)
{
    static char buf[4096];
    static WCHAR path[MAX_PATH];
    DWORD got = 0;
    HANDLE f;
    int n;
    crash_dir(path);
    str_cat(path, L"\\", MAX_PATH);
    str_cat(path, name, MAX_PATH);
    out[0] = 0;
    f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE)
        return 0;
    ReadFile(f, buf, sizeof buf - 1, &got, NULL);
    CloseHandle(f);
    n = got ? MultiByteToWideChar(CP_UTF8, 0, buf, (int)got, out, cap - 1) : 0;
    out[n] = 0;
    return n;
}
