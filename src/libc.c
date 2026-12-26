/* libc.c - what QuickJS and FreeType (third_party) need of a C library. livewall has none of its own: they get Windows'
 * (ucrtbase.dll, part of Windows 10 and 11), loaded only in the scene helper, before it locks itself in. The functions
 * its import library doesn't have are here. Nothing else in livewall may use these. */
#include "common.h"
#include "libc.h"
#include <delayimp.h>

extern IMAGE_DOS_HEADER __ImageBase;

/* One of the functions, found and written where its callers look. NULL: Windows doesn't have it. */
static FARPROC resolve(const ImgDelayDescr *d, ULONG_PTR *at)
{
    BYTE *base = (BYTE *)&__ImageBase;
    ULONG_PTR *iat = (ULONG_PTR *)(base + d->rvaIAT);
    IMAGE_THUNK_DATA *name = (IMAGE_THUNK_DATA *)(base + d->rvaINT) + (at - iat);
    HMODULE *mod = (HMODULE *)(base + d->rvaHmod);
    FARPROC f;
    if (!*mod)
        *mod = LoadLibraryExA((char *)base + d->rvaDLLName, NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!*mod)
        return NULL;
    f = GetProcAddress(*mod, IMAGE_SNAP_BY_ORDINAL(name->u1.Ordinal) ? (LPCSTR)IMAGE_ORDINAL(name->u1.Ordinal)
                                                                     : (LPCSTR)((IMAGE_IMPORT_BY_NAME *)(base + name->u1.AddressOfData))->Name);
    if (f)
        *at = (ULONG_PTR)f;
    return f;
}

/* The first call of a function the linker was told to load late (/DELAYLOAD in build.bat) comes here. */
FARPROC WINAPI __delayLoadHelper2(PCImgDelayDescr d, FARPROC *at)
{
    FARPROC f = resolve(d, (ULONG_PTR *)at);
    if (!f)
        RaiseException(0xC06D007F, EXCEPTION_NONCONTINUABLE, 0, NULL); /* libc_load() said no, and was not listened to */
    return f;
}

BOOL libc_load(void)
{
    BYTE *base = (BYTE *)&__ImageBase;
    const IMAGE_NT_HEADERS *nt = (const IMAGE_NT_HEADERS *)(base + ((IMAGE_DOS_HEADER *)base)->e_lfanew);
    const IMAGE_DATA_DIRECTORY *dir = &nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_DELAY_IMPORT];
    const ImgDelayDescr *d = (const ImgDelayDescr *)(base + dir->VirtualAddress);
    if (!dir->VirtualAddress)
        return FALSE;
    for (; d->rvaDLLName; d++) {
        ULONG_PTR *at = (ULONG_PTR *)(base + d->rvaIAT);
        for (; *at; at++)
            if (!resolve(d, at))
                return FALSE;
    }
    return TRUE;
}

#pragma function(memchr, memmove)

void *memchr(const void *p, int c, size_t n)
{
    const BYTE *b = p;
    for (; n--; b++)
        if (*b == (BYTE)c)
            return (void *)b;
    return NULL;
}

void *memmove(void *to, const void *from, size_t n) /* rep movsb backwards is slow: 8 bytes at a time */
{
    BYTE *d = to;
    const BYTE *s = from;
    if (d <= s || d >= s + n) {
        size_t gap = d <= s ? (size_t)(s - d) : n;
        if (gap >= 64)
            return memcpy(to, from, n);
        for (; n >= 8; n -= 8, d += 8, s += 8)
            *(UNALIGNED ULONG64 *)d = *(const UNALIGNED ULONG64 *)s;
        while (n--)
            *d++ = *s++;
        return to;
    }
    while (n & 7) {
        n--;
        d[n] = s[n];
    }
    while (n) {
        n -= 8;
        *(UNALIGNED ULONG64 *)(d + n) = *(const UNALIGNED ULONG64 *)(s + n);
    }
    return to;
}

char *strchr(const char *s, int c)
{
    for (;; s++) {
        if (*s == (char)c)
            return (char *)s;
        if (!*s)
            return NULL;
    }
}

char *strrchr(const char *s, int c)
{
    const char *last = NULL;
    do
        if (*s == (char)c)
            last = s;
    while (*s++);
    return (char *)last;
}

char *strstr(const char *s, const char *what)
{
    size_t n = strlen(what);
    for (; *s; s++)
        if (!memcmp(s, what, 1) && !strncmp(s, what, n))
            return (char *)s;
    return n ? NULL : (char *)s;
}
