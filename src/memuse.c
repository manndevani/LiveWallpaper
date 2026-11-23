/* memuse.c - see memuse.h. */
#include "common.h"
#include "memuse.h"
#include <tlhelp32.h>
#include <psapi.h>
#include <pdh.h>
#include <pdhmsg.h>

#define MAX_PROCS 64

/* PROCESS_MEMORY_COUNTERS_EX2 (Windows 11 22H2 and later). Declared here so
   it builds against any SDK; older Windows refuses the larger size, and the
   plain working set is used instead. */
typedef struct {
    DWORD cb, PageFaultCount;
    SIZE_T PeakWorkingSetSize, WorkingSetSize, QuotaPeakPagedPoolUsage, QuotaPagedPoolUsage,
        QuotaPeakNonPagedPoolUsage, QuotaNonPagedPoolUsage, PagefileUsage, PeakPagefileUsage, PrivateUsage,
        PrivateWorkingSetSize;
    ULONG64 SharedCommitUsage;
} Counters2;

typedef PDH_STATUS(WINAPI *OpenQueryFn)(LPCWSTR, DWORD_PTR, PDH_HQUERY *);
typedef PDH_STATUS(WINAPI *AddCounterFn)(PDH_HQUERY, LPCWSTR, DWORD_PTR, PDH_HCOUNTER *);
typedef PDH_STATUS(WINAPI *CollectFn)(PDH_HQUERY);
typedef PDH_STATUS(WINAPI *ArrayFn)(PDH_HCOUNTER, DWORD, LPDWORD, LPDWORD, PPDH_FMT_COUNTERVALUE_ITEM_W);
typedef PDH_STATUS(WINAPI *CloseFn)(PDH_HQUERY);

static struct {
    HMODULE dll;
    BOOL tried;
    PDH_HQUERY q;
    PDH_HCOUNTER dedicated, shared;
    CollectFn collect;
    ArrayFn array;
    CloseFn close;
    BYTE *buf;
    DWORD cap;
} pdh;

static BOOL pdh_open(void)
{
    OpenQueryFn open;
    AddCounterFn add;
    if (pdh.tried)
        return pdh.q != NULL;
    pdh.tried = TRUE;
    pdh.dll = LoadLibraryExW(L"pdh.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!pdh.dll)
        return FALSE;
    open = (OpenQueryFn)(void *)GetProcAddress(pdh.dll, "PdhOpenQueryW");
    add = (AddCounterFn)(void *)GetProcAddress(pdh.dll, "PdhAddEnglishCounterW");
    pdh.collect = (CollectFn)(void *)GetProcAddress(pdh.dll, "PdhCollectQueryData");
    pdh.array = (ArrayFn)(void *)GetProcAddress(pdh.dll, "PdhGetFormattedCounterArrayW");
    pdh.close = (CloseFn)(void *)GetProcAddress(pdh.dll, "PdhCloseQuery");
    if (!open || !add || !pdh.collect || !pdh.array || !pdh.close || open(NULL, 0, &pdh.q) != ERROR_SUCCESS) {
        pdh.q = NULL;
        return FALSE;
    }
    if (add(pdh.q, L"\\GPU Process Memory(*)\\Dedicated Usage", 0, &pdh.dedicated) != ERROR_SUCCESS ||
        add(pdh.q, L"\\GPU Process Memory(*)\\Shared Usage", 0, &pdh.shared) != ERROR_SUCCESS) {
        pdh.close(pdh.q);
        pdh.q = NULL;
        return FALSE;
    }
    return TRUE;
}

/* "pid_1234_luid_0x..._phys_0" -> 1234 */
static DWORD instance_pid(const WCHAR *name)
{
    DWORD v = 0;
    if (name[0] != 'p' || name[1] != 'i' || name[2] != 'd' || name[3] != '_')
        return 0;
    for (name += 4; *name >= '0' && *name <= '9'; name++)
        v = v * 10 + (*name - '0');
    return v;
}

static ULONG64 gpu_bytes(PDH_HCOUNTER c, const DWORD *pids, UINT n)
{
    DWORD size = pdh.cap, count = 0, i;
    ULONG64 sum = 0;
    PDH_STATUS st = pdh.array(c, PDH_FMT_LARGE, &size, &count, (PPDH_FMT_COUNTERVALUE_ITEM_W)pdh.buf);
    if (st == PDH_MORE_DATA) {
        mem_free(pdh.buf);
        pdh.cap = size + 4096;
        pdh.buf = (BYTE *)mem_alloc(pdh.cap);
        size = pdh.cap;
        st = pdh.buf ? pdh.array(c, PDH_FMT_LARGE, &size, &count, (PPDH_FMT_COUNTERVALUE_ITEM_W)pdh.buf) : st;
    }
    if (st != ERROR_SUCCESS || !pdh.buf)
        return 0;
    for (i = 0; i < count; i++) {
        PPDH_FMT_COUNTERVALUE_ITEM_W it = (PPDH_FMT_COUNTERVALUE_ITEM_W)pdh.buf + i;
        DWORD pid = instance_pid(it->szName);
        UINT k;
        for (k = 0; k < n; k++)
            if (pids[k] == pid && it->FmtValue.largeValue > 0)
                sum += (ULONG64)it->FmtValue.largeValue;
    }
    return sum;
}

/* The engine and its descendants. A parent id can be reused after the
   parent exits, so a child must also have started after its parent. */
static UINT family(DWORD root, DWORD *pids)
{
    static PROCESSENTRY32W all[512];
    UINT n = 0, total = 0, i, k;
    BOOL grew = TRUE;
    PROCESSENTRY32W pe;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE)
        return 0;
    pe.dwSize = sizeof pe;
    for (BOOL ok = Process32FirstW(snap, &pe); ok && total < 512; ok = Process32NextW(snap, &pe))
        all[total++] = pe;
    CloseHandle(snap);
    pids[n++] = root;
    while (grew && n < MAX_PROCS) {
        grew = FALSE;
        for (i = 0; i < total && n < MAX_PROCS; i++) {
            BOOL have = FALSE, parent = FALSE;
            for (k = 0; k < n; k++) {
                if (pids[k] == all[i].th32ProcessID)
                    have = TRUE;
                if (pids[k] == all[i].th32ParentProcessID)
                    parent = TRUE;
            }
            if (!have && parent && all[i].th32ProcessID) {
                pids[n++] = all[i].th32ProcessID;
                grew = TRUE;
            }
        }
    }
    return n;
}

static ULONG64 filetime(const FILETIME *f) { return ((ULONG64)f->dwHighDateTime << 32) | f->dwLowDateTime; }

BOOL memuse_measure(DWORD engine_pid, MemUse *out)
{
    static DWORD pids[MAX_PROCS], kept[MAX_PROCS];
    ULONG64 ram = 0, gpu = 0, root_start = 0;
    UINT n, i, m = 0;

    memset(out, 0, sizeof *out);
    if (!engine_pid)
        return FALSE;
    n = family(engine_pid, pids);
    for (i = 0; i < n; i++) {
        HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pids[i]);
        FILETIME c, x, k, u;
        Counters2 pc;
        if (!h)
            continue;
        if (GetProcessTimes(h, &c, &x, &k, &u)) {
            if (i == 0)
                root_start = filetime(&c);
            else if (filetime(&c) < root_start) { /* an old process whose parent id was reused */
                CloseHandle(h);
                continue;
            }
        }
        memset(&pc, 0, sizeof pc);
        if (GetProcessMemoryInfo(h, (PROCESS_MEMORY_COUNTERS *)&pc, sizeof pc))
            ram += pc.PrivateWorkingSetSize;
        else if (GetProcessMemoryInfo(h, (PROCESS_MEMORY_COUNTERS *)&pc, sizeof(PROCESS_MEMORY_COUNTERS)))
            ram += pc.WorkingSetSize;
        CloseHandle(h);
        kept[m++] = pids[i];
    }
    if (!m)
        return FALSE;
    if (pdh_open() && pdh.collect(pdh.q) == ERROR_SUCCESS)
        gpu = gpu_bytes(pdh.dedicated, kept, m) + gpu_bytes(pdh.shared, kept, m);
    out->ram_kb = (UINT)(ram >> 10);
    out->gpu_kb = (UINT)(gpu >> 10);
    out->procs = m;
    return TRUE;
}

void memuse_close(void)
{
    if (pdh.q)
        pdh.close(pdh.q);
    if (pdh.dll)
        FreeLibrary(pdh.dll);
    mem_free(pdh.buf);
    memset(&pdh, 0, sizeof pdh);
}
