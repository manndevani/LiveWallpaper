/* scenepack.c - see scenepack.h.
 *
 * The resource is LZMS-compressed with Windows' Compression API; cabinet.dll
 * is loaded here only, so the engine never maps it. Inside, per file: name
 * length (2 bytes), the name, size (4 bytes), the bytes (tools\pack.c). */
#include "common.h"
#include "scenepack.h"
#include <compressapi.h>

typedef BOOL(WINAPI *CreateDecompressorFn)(DWORD, PCOMPRESS_ALLOCATION_ROUTINES, PDECOMPRESSOR_HANDLE);
typedef BOOL(WINAPI *DecompressFn)(DECOMPRESSOR_HANDLE, LPCVOID, SIZE_T, PVOID, SIZE_T, PSIZE_T);
typedef BOOL(WINAPI *CloseDecompressorFn)(DECOMPRESSOR_HANDLE);

/* The resource, decompressed. The caller frees it. */
static BYTE *player_bytes(SIZE_T *size)
{
    HRSRC res = FindResourceW(NULL, L"PLAYER", MAKEINTRESOURCEW(10) /* RT_RCDATA */);
    HGLOBAL g = res ? LoadResource(NULL, res) : NULL;
    const void *src = g ? LockResource(g) : NULL;
    DWORD n = res ? SizeofResource(NULL, res) : 0;
    HMODULE cab;
    CreateDecompressorFn create;
    DecompressFn decompress;
    CloseDecompressorFn close;
    DECOMPRESSOR_HANDLE d = NULL;
    BYTE *out = NULL;

    *size = 0;
    if (!src || !n)
        return NULL;
    cab = LoadLibraryExW(L"cabinet.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    create = cab ? (CreateDecompressorFn)(void *)GetProcAddress(cab, "CreateDecompressor") : NULL;
    decompress = cab ? (DecompressFn)(void *)GetProcAddress(cab, "Decompress") : NULL;
    close = cab ? (CloseDecompressorFn)(void *)GetProcAddress(cab, "CloseDecompressor") : NULL;
    if (create && decompress && close && create(COMPRESS_ALGORITHM_LZMS, NULL, &d)) {
        decompress(d, src, n, NULL, 0, size); /* asks for the size */
        out = *size ? (BYTE *)mem_alloc(*size) : NULL;
        if (out && !decompress(d, src, n, out, *size, size)) {
            mem_free(out);
            out = NULL;
        }
        close(d);
    }
    if (cab)
        FreeLibrary(cab);
    return out;
}

/* Writes the file unless it already holds exactly these bytes. */
static BOOL put_file(const WCHAR *path, const BYTE *data, DWORD n)
{
    char *had;
    int len;
    DWORD wrote = 0;
    HANDLE f;
    if (file_read(path, n, &had, &len)) {
        BOOL same = (DWORD)len == n && !memcmp(had, data, n);
        mem_free(had);
        if (same)
            return TRUE;
    }
    f = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE)
        return FALSE;
    WriteFile(f, data, n, &wrote, NULL);
    CloseHandle(f);
    return wrote == n;
}

BOOL scene_player_unpack(const WCHAR *data, WCHAR *out)
{
    static WCHAR path[MAX_PATH];
    SIZE_T size, at = 0;
    BYTE *all = player_bytes(&size);
    BOOL ok = all != NULL;
    int dir;

    str_copy(out, data, MAX_PATH);
    str_cat(out, L"\\player", MAX_PATH);
    CreateDirectoryW(out, NULL);
    str_copy(path, out, MAX_PATH);
    str_cat(path, L"\\", MAX_PATH);
    dir = str_len(path);
    while (ok && at + 6 <= size) {
        WORD nlen = (WORD)(all[at] | all[at + 1] << 8);
        DWORD n;
        int i;
        if (at + 2 + nlen + 4 > size || nlen == 0 || dir + nlen >= MAX_PATH) {
            ok = FALSE;
            break;
        }
        for (i = 0; i < nlen; i++) {
            BYTE c = all[at + 2 + i];
            path[dir + i] = (c == '\\' || c == '/' || c == ':' || c < 0x20) ? '_' : c; /* a plain file name */
        }
        path[dir + nlen] = 0;
        at += 2 + nlen;
        n = (DWORD)all[at] | (DWORD)all[at + 1] << 8 | (DWORD)all[at + 2] << 16 | (DWORD)all[at + 3] << 24;
        at += 4;
        if (at + n > size || !put_file(path, all + at, n)) {
            ok = FALSE;
            break;
        }
        at += n;
    }
    if (!ok)
        log_line(L"web: the scene player could not be unpacked into %s", out);
    mem_free(all);
    return ok;
}
