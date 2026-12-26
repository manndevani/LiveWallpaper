/* scenefold.c - see scenefold.h. The package's layout: src\native\pkg.c. */
#include "scenefold.h"

#define DEEPEST 12               /* folders in folders */
#define MOST_FILES 8192
#define MOST_BYTES (1u << 30)    /* places in a package are 32 bits; the largest scene seen has 130 MB */

typedef struct { DWORD size, name; } Entry; /* then the name: so many bytes of UTF-8 */

typedef struct {
    WCHAR path[MAX_PATH];
    int root;                    /* the length of the scene's folder in it, with its last \ */
    BYTE *list;                  /* Entry after Entry */
    DWORD used, cap, files, stamp;
    UINT64 names, bytes;
} Folder;

static BOOL add(Folder *f, const WIN32_FIND_DATAW *d)
{
    const WCHAR *name = f->path + f->root;
    int n = WideCharToMultiByte(CP_UTF8, 0, name, -1, NULL, 0, NULL, NULL), i;
    Entry e;
    BYTE *more;
    if (n < 2 || d->nFileSizeHigh || f->files == MOST_FILES || f->bytes + d->nFileSizeLow > MOST_BYTES)
        return FALSE;
    if (f->cap - f->used < sizeof e + (DWORD)n) {
        DWORD cap = f->cap * 2 + 4096;
        more = (BYTE *)mem_alloc(cap);
        if (!more)
            return FALSE;
        if (f->list)
            memcpy(more, f->list, f->used);
        mem_free(f->list);
        f->list = more;
        f->cap = cap;
    }
    e.size = d->nFileSizeLow;
    e.name = (DWORD)n - 1;
    memcpy(f->list + f->used, &e, sizeof e);
    f->used += sizeof e;
    WideCharToMultiByte(CP_UTF8, 0, name, -1, (char *)f->list + f->used, n, NULL, NULL);
    for (i = 0; i < n - 1; i++) {
        BYTE *c = f->list + f->used + i;
        if (*c == '\\')
            *c = '/';
        f->stamp = (f->stamp ^ *c) * 16777619u;
    }
    f->used += e.name;
    f->stamp = (f->stamp ^ d->ftLastWriteTime.dwLowDateTime ^ d->nFileSizeLow) * 16777619u;
    f->files++;
    f->names += e.name;
    f->bytes += e.size;
    return TRUE;
}

/* f->path ends with a \ at `at`. FALSE: too much for a scene. Links to elsewhere are left out: a scene comes from strangers. */
static BOOL walk(Folder *f, int at, int depth)
{
    WIN32_FIND_DATAW d;
    HANDLE h;
    BOOL ok = TRUE;
    if (at + 2 > MAX_PATH)
        return TRUE;
    f->path[at] = '*';
    f->path[at + 1] = 0;
    h = FindFirstFileW(f->path, &d);
    if (h == INVALID_HANDLE_VALUE)
        return at != f->root;
    do {
        int n = str_len(d.cFileName);
        if ((d.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) || d.cFileName[0] == '.' || at + n + 2 > MAX_PATH)
            continue;
        str_copy(f->path + at, d.cFileName, MAX_PATH - at);
        if (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            f->path[at + n] = '\\';
            ok = depth == DEEPEST || walk(f, at + n + 1, depth + 1);
        } else {
            ok = add(f, &d);
        }
    } while (ok && FindNextFileW(h, &d));
    FindClose(h);
    return ok;
}

static BOOL look(Folder *f, const WCHAR *project)
{
    str_copy(f->path, project, MAX_PATH);
    f->root = (int)(path_file(f->path) - f->path);
    f->stamp = 2166136261u;
    return f->root > 0 && walk(f, f->root, 0) && f->files;
}

static BYTE *put(BYTE *to, DWORD v)
{
    memcpy(to, &v, 4);
    return to + 4;
}

static void read_whole(const WCHAR *path, BYTE *to, DWORD n) /* one that got shorter leaves zeros */
{
    DWORD got;
    HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    if (h == INVALID_HANDLE_VALUE)
        return;
    if (n)
        ReadFile(h, to, n, &got, NULL);
    CloseHandle(h);
}

HANDLE scenefold_pack(const WCHAR *project, UINT64 *size)
{
    SECURITY_ATTRIBUTES inh = {sizeof inh, NULL, TRUE};
    Folder *f = (Folder *)mem_alloc(sizeof *f); /* comes zeroed */
    HANDLE map = NULL;
    BYTE *p = NULL, *t, *data;
    DWORD at = 0, place = 0;
    *size = 0;
    if (f && look(f, project)) {
        *size = 16 + f->files * 12ull + f->names + f->bytes;
        map = CreateFileMappingW(INVALID_HANDLE_VALUE, &inh, PAGE_READWRITE, 0, (DWORD)*size, NULL);
        p = map ? (BYTE *)MapViewOfFile(map, FILE_MAP_WRITE, 0, 0, 0) : NULL;
    }
    if (p) {
        memcpy(put(p, 8), "PKGV0000", 8);
        t = put(p + 12, f->files);
        data = p + *size - f->bytes;
        while (at < f->used) {
            Entry e;
            const char *name = (const char *)f->list + at + sizeof e;
            int n, i;
            memcpy(&e, f->list + at, sizeof e);
            t = put(t, e.name);
            memcpy(t, name, e.name);
            t = put(put(t + e.name, place), e.size);
            n = MultiByteToWideChar(CP_UTF8, 0, name, (int)e.name, f->path + f->root, MAX_PATH - f->root - 1);
            f->path[f->root + n] = 0;
            for (i = f->root; f->path[i]; i++)
                if (f->path[i] == '/')
                    f->path[i] = '\\';
            if (n)
                read_whole(f->path, data + place, e.size);
            place += e.size;
            at += sizeof e + e.name;
        }
        UnmapViewOfFile(p);
    } else if (map) {
        CloseHandle(map);
        map = NULL;
    }
    if (f)
        mem_free(f->list);
    mem_free(f);
    return map;
}

DWORD scenefold_stamp(const WCHAR *project)
{
    Folder *f = (Folder *)mem_alloc(sizeof *f);
    DWORD h = 0;
    if (f) {
        look(f, project);
        h = f->stamp;
        mem_free(f->list);
    }
    mem_free(f);
    return h;
}
