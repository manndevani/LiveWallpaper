/* import.c - see import.h.
 *
 * Wallpaper Engine: <folder or .zip>\project.json, e.g.
 *     { "type": "video", "file": "clip.mp4", "title": "...", "general": {...} }
 *   Types are "video", "scene", "web" and "application" (any case). Video,
 *   web and scene are taken (pages and scenes are shown by the web helper,
 *   web.h; see we_scene for scenes),
 *   and programs aren't run.
 * Lively: <folder or .zip>\LivelyInfo.json, e.g.
 *     { "Title": "...", "Type": 7, "FileName": "clip.mp4", "IsAbsolutePath": false }
 *   Type is Lively's WallpaperType: 0 app, 1 web, 2 webaudio, 3 url,
 *   4 bizhawk, 5 unity, 6 godot, 7 video, 8 gif, 9 unityaudio,
 *   10 videostream, 11 picture.
 * Either can come as a .zip (as Lively exports, or as sites hand out
 * Wallpaper Engine wallpapers), with the package at the top or in one
 * folder; see from_zip. */
#include "common.h"
#include "config.h"
#include "import.h"

/* ---- a small JSON reader: top-level keys only -------------------------- */

typedef struct {
    const char *p, *end;
} Json;

static void j_ws(Json *j)
{
    while (j->p < j->end && (*j->p == ' ' || *j->p == '\t' || *j->p == '\r' || *j->p == '\n'))
        j->p++;
}

static int hexval(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/* Reads a string at j->p (which is '"') into out as UTF-16. FALSE if broken. */
static BOOL j_string(Json *j, WCHAR *out, int cap)
{
    int n = 0;
    if (j->p >= j->end || *j->p != '"')
        return FALSE;
    j->p++;
    while (j->p < j->end && *j->p != '"') {
        UINT c = (BYTE)*j->p++;
        if (c == '\\') {
            if (j->p >= j->end)
                return FALSE;
            c = (BYTE)*j->p++;
            switch (c) {
            case 'n': c = '\n'; break;
            case 't': c = '\t'; break;
            case 'r': c = '\r'; break;
            case 'b': c = '\b'; break;
            case 'f': c = '\f'; break;
            case 'u': {
                int i, v = 0;
                if (j->end - j->p < 4)
                    return FALSE;
                for (i = 0; i < 4; i++) {
                    int h = hexval(j->p[i]);
                    if (h < 0)
                        return FALSE;
                    v = v * 16 + h;
                }
                j->p += 4;
                c = (UINT)v;
                break;
            }
            default: break; /* \" \\ \/ */
            }
        } else if (c >= 0x80) { /* UTF-8 */
            int more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0, k;
            BOOL ok = more > 0 && j->end - j->p >= more;
            for (k = 0; ok && k < more; k++)
                ok = ((BYTE)j->p[k] & 0xC0) == 0x80;
            if (!ok) {
                /* Not UTF-8: a file saved in the PC's own code page (é as
                   one byte). Take the byte as Latin-1 and go on, rather
                   than eat the letters after it. */
                if (out && n < cap - 1)
                    out[n++] = (WCHAR)c;
                continue;
            }
            c &= more == 3 ? 0x07 : more == 2 ? 0x0F : 0x1F;
            for (; more > 0; more--)
                c = (c << 6) | ((BYTE)*j->p++ & 0x3F);
            if (c >= 0x10000) { /* a pair of UTF-16 units */
                c -= 0x10000;
                if (out && n < cap - 1)
                    out[n++] = (WCHAR)(0xD800 + (c >> 10));
                c = 0xDC00 + (c & 0x3FF);
            }
        }
        if (out && n < cap - 1)
            out[n++] = (WCHAR)c;
    }
    if (j->p >= j->end)
        return FALSE;
    j->p++; /* closing quote */
    if (out)
        out[n] = 0;
    return TRUE;
}

/* Skips any value: string, number, literal, object or array. */
static BOOL j_skip(Json *j)
{
    int depth = 0;
    j_ws(j);
    do {
        if (j->p >= j->end)
            return FALSE;
        if (*j->p == '"') {
            if (!j_string(j, NULL, 0))
                return FALSE;
        } else if (*j->p == '{' || *j->p == '[') {
            depth++;
            j->p++;
        } else if (*j->p == '}' || *j->p == ']') {
            if (--depth < 0)
                return FALSE;
            j->p++;
        } else if (depth == 0) {
            while (j->p < j->end && *j->p != ',' && *j->p != '}' && *j->p != ']')
                j->p++;
        } else {
            j->p++;
        }
    } while (depth > 0);
    return TRUE;
}

static BOOL ieq_ascii(const WCHAR *a, const char *b)
{
    for (; *a && *b; a++, b++) {
        WCHAR x = *a >= 'A' && *a <= 'Z' ? *a + 32 : *a;
        char y = *b >= 'A' && *b <= 'Z' ? *b + 32 : *b;
        if (x != (WCHAR)y)
            return FALSE;
    }
    return *a == 0 && *b == 0;
}

/* The top-level value for key (any case): a string goes to out; a number
   or true/false is written out as text. FALSE if the key is not there. */
static BOOL j_get(const char *text, int len, const char *key, WCHAR *out, int cap)
{
    static WCHAR name[64];
    Json j;
    j.p = text;
    j.end = text + len;
    if (len >= 3 && (BYTE)text[0] == 0xEF && (BYTE)text[1] == 0xBB && (BYTE)text[2] == 0xBF)
        j.p += 3;
    j_ws(&j);
    if (j.p >= j.end || *j.p != '{')
        return FALSE;
    j.p++;
    for (;;) {
        j_ws(&j);
        if (j.p >= j.end || *j.p == '}')
            return FALSE;
        if (!j_string(&j, name, 64))
            return FALSE;
        j_ws(&j);
        if (j.p >= j.end || *j.p != ':')
            return FALSE;
        j.p++;
        j_ws(&j);
        if (ieq_ascii(name, key)) {
            if (j.p < j.end && *j.p == '"')
                return j_string(&j, out, cap);
            {
                int n = 0;
                while (j.p < j.end && n < cap - 1 && *j.p != ',' && *j.p != '}' && *j.p != ' ' &&
                       *j.p != '\t' && *j.p != '\r' && *j.p != '\n')
                    out[n++] = (WCHAR)*j.p++;
                out[n] = 0;
                return n > 0;
            }
        }
        if (!j_skip(&j))
            return FALSE;
        j_ws(&j);
        if (j.p < j.end && *j.p == ',')
            j.p++;
    }
}

/* ---- files ------------------------------------------------------------- */

#define JSON_MAX (4 * 1024 * 1024) /* project.json can list hundreds of settings (317 KB seen) */

static BOOL read_small(const WCHAR *path, char **text, int *len) { return file_read(path, JSON_MAX, text, len); }

static BOOL is_dir(const WCHAR *p)
{
    DWORD a = GetFileAttributesW(p);
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

static BOOL exists(const WCHAR *p)
{
    DWORD a = GetFileAttributesW(p);
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

static void join(WCHAR *out, const WCHAR *dir, const WCHAR *name)
{
    WCHAR *p;
    str_copy(out, dir, MAX_PATH);
    if (out[0] && out[str_len(out) - 1] != '\\')
        str_cat(out, L"\\", MAX_PATH);
    p = out + str_len(out);
    str_cat(out, name, MAX_PATH);
    for (; *p; p++) /* "sub/clip.mp4" as written by Lively */
        if (*p == '/')
            *p = '\\';
}

/* A file name from a description must stay inside the package folder. */
static BOOL safe_relative(const WCHAR *name)
{
    const WCHAR *p;
    if (!name[0] || name[0] == '\\' || name[0] == '/')
        return FALSE;
    for (p = name; *p; p++) {
        if (*p == ':')
            return FALSE;
        if (p[0] == '.' && p[1] == '.' && (p == name || p[-1] == '\\' || p[-1] == '/'))
            return FALSE;
    }
    return TRUE;
}

static void say(WCHAR *why, int max, const WCHAR *text) { str_copy(why, text, max); }

/* ---- Wallpaper Engine ---------------------------------------------------- */

/* sub\scene.json -> sub\scene.pkg, the package it can be in. */
static void pkg_beside(WCHAR *path)
{
    int dot = (int)(path_ext(path) - path);
    if (dot < MAX_PATH - 5) {
        path[dot] = 0;
        str_cat(path, L".pkg", MAX_PATH);
    }
}

/* A scene: its scene file (project.json's "file", e.g. scene.json) is either
   loose in the folder or inside a package of the same name, scene.pkg. The
   scene player (docs/SCENES.md) uses its own versions of the files scenes
   take from Wallpaper Engine's assets folder, never that folder itself
   (docs/BASE_FILES.md). The wallpaper is then the project.json itself
   (KIND_SCENE). */
static ImportResult we_scene(const WCHAR *dir, const WCHAR *file, WCHAR *out, WCHAR *why, int max)
{
    static WCHAR path[MAX_PATH], pkg[MAX_PATH];
    join(path, dir, file);
    str_copy(pkg, path, MAX_PATH);
    pkg_beside(pkg);
    if (!file[0] || !safe_relative(file) || (!exists(path) && !exists(pkg))) {
        say(why, max, L"the scene its project.json names isn't there");
        return IMPORT_BROKEN;
    }
    join(out, dir, L"project.json");
    return IMPORT_OK;
}

#define PKG_INDEX (1024 * 1024)      /* the list of files at the start of a package: about 60 bytes a file */
#define SCENE_MAX (32 * 1024 * 1024) /* a scene file: 2.4 MB seen */

static DWORD le32(const BYTE *p) { return (DWORD)p[0] | (DWORD)p[1] << 8 | (DWORD)p[2] << 16 | (DWORD)p[3] << 24; }

/* n bytes of the file from there on, or as many as it has. The caller frees them. */
static BYTE *read_part(HANDLE f, LONGLONG at, DWORD n, DWORD *got)
{
    LARGE_INTEGER p;
    BYTE *b = (BYTE *)mem_alloc(n);
    p.QuadPart = at;
    *got = 0;
    if (b && SetFilePointerEx(f, p, NULL, FILE_BEGIN) && ReadFile(f, b, n, got, NULL))
        return b;
    mem_free(b);
    return NULL;
}

/* One file out of a scene.pkg. The package is a version text, the number of
   files, each one's name, place and size, then the files; a text has its length
   first, and places count from the end of the list. The caller frees it. */
static BYTE *pkg_file(const WCHAR *pkg, const char *name, DWORD *len)
{
    HANDLE f = CreateFileW(pkg, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    BYTE *list, *out = NULL;
    DWORD n, at, left, l, want = (DWORD)lstrlenA(name), place = 0, size = 0;

    if (f == INVALID_HANDLE_VALUE)
        return NULL;
    list = read_part(f, 0, PKG_INDEX, &n);
    if (list && n >= 8 && le32(list) <= n - 8) {
        at = 4 + le32(list);
        left = le32(list + at);
        for (at += 4; left && n - at >= 12; left--) {
            l = le32(list + at);
            if (l > n - at - 12)
                break;
            if (l == want && !memcmp(list + at + 4, name, l)) {
                place = le32(list + at + 4 + l);
                size = le32(list + at + 8 + l);
            }
            at += 12 + l;
        }
        if (!left && size && size <= SCENE_MAX) /* else damaged, or not in it */
            out = read_part(f, (LONGLONG)at + place, size, len);
    }
    mem_free(list);
    CloseHandle(f);
    return out;
}

static BOOL has_text(const BYTE *b, DWORD n, const char *what)
{
    DWORD l = (DWORD)lstrlenA(what), i;
    for (i = 0; l <= n && i <= n - l; i++)
        if (b[i] == (BYTE)what[0] && !memcmp(b + i, what, l))
            return TRUE;
    return FALSE;
}

int import_scene_has(const WCHAR *project_json)
{
    /* The events of scripts.js (MEDIA_CALLBACKS): a scene that shows the song handles one. */
    static const char *const events[] = {"mediaStatusChanged", "mediaPlaybackChanged", "mediaPropertiesChanged",
                                       "mediaThumbnailChanged", "mediaTimelineChanged"};
    static WCHAR dir[MAX_PATH], path[MAX_PATH], file[MAX_PATH];
    static char name[MAX_PATH * 3];
    char *text;
    BYTE *scene = NULL;
    int len, i;
    DWORD n = 0;
    int has = 0;

    if (!read_small(project_json, &text, &len))
        return 0;
    file[0] = 0;
    j_get(text, len, "file", file, MAX_PATH);
    mem_free(text);
    if (!safe_relative(file))
        return 0;
    str_copy(dir, project_json, MAX_PATH);
    dir[path_file(dir) - dir] = 0;
    join(path, dir, file);
    if (file_read(path, SCENE_MAX, &text, &len)) {
        scene = (BYTE *)text;
        n = (DWORD)len;
    } else {
        WideCharToMultiByte(CP_UTF8, 0, file, -1, name, sizeof name, NULL, NULL);
        pkg_beside(path);
        scene = pkg_file(path, name, &n);
    }
    for (i = 0; scene && !has && i < (int)(sizeof events / sizeof events[0]); i++)
        if (has_text(scene, n, events[i]))
            has = SCENE_HAS_SONG;
    if (scene && has_text(scene, n, "\"sounds/"))
        has |= SCENE_HAS_SOUND;
    mem_free(scene);
    return has;
}

static ImportResult from_wallpaper_engine(const WCHAR *dir, WCHAR *out, WCHAR *why, int max)
{
    static WCHAR path[MAX_PATH], type[32], file[MAX_PATH];
    char *text;
    int len;
    ImportResult r = IMPORT_BROKEN;

    join(path, dir, L"project.json");
    if (!read_small(path, &text, &len)) {
        say(why, max, L"its project.json can't be read");
        return IMPORT_BROKEN;
    }
    type[0] = file[0] = 0;
    j_get(text, len, "type", type, 32);
    j_get(text, len, "file", file, MAX_PATH);
    mem_free(text);

    if (ieq_ascii(type, "scene"))
        return we_scene(dir, file, out, why, max);
    if (!ieq_ascii(type, "video") && !ieq_ascii(type, "web")) {
        r = IMPORT_UNSUPPORTED;
        if (ieq_ascii(type, "application"))
            say(why, max, L"it is a program, and livewall doesn't run programs as wallpapers");
        else {
            say(why, max, L"its project.json doesn't say what kind of wallpaper it is");
            r = IMPORT_BROKEN;
        }
        return r;
    }
    join(path, dir, file);
    if (!safe_relative(file) || !exists(path) ||
        kind_of(path) != (ieq_ascii(type, "web") ? KIND_WEB : KIND_VIDEO)) {
        say(why, max, L"the file its project.json names isn't there");
        return IMPORT_BROKEN;
    }
    str_copy(out, path, MAX_PATH);
    return IMPORT_OK;
}

/* ---- Lively ------------------------------------------------------------- */

static const WCHAR *lively_reason(UINT type)
{
    switch (type) {
    case 0: case 5: case 6: case 9: return L"it is a program, and livewall doesn't run programs as wallpapers";
    case 3: return L"it is a link to a website, which needs a web browser to run";
    case 4: return L"it is a game emulator, and livewall doesn't run programs as wallpapers";
    case 10: return L"it is an online video stream, and livewall only plays files on this PC";
    default: return L"Lively's description doesn't say what kind of wallpaper it is";
    }
}

static UINT lively_type(const WCHAR *t)
{
    static const char *names[] = {"app", "web", "webaudio", "url", "bizhawk", "unity", "godot",
                                  "video", "gif", "unityaudio", "videostream", "picture"};
    UINT i, v = 0;
    if (t[0] >= '0' && t[0] <= '9') {
        for (; *t >= '0' && *t <= '9'; t++)
            v = v * 10 + (*t - '0');
        return v;
    }
    for (i = 0; i < sizeof names / sizeof names[0]; i++)
        if (ieq_ascii(t, names[i]))
            return i;
    return 99;
}

/* Reads the LivelyInfo.json in dir. Fills type and file (FileName as given). */
static BOOL lively_info(const WCHAR *dir, UINT *type, WCHAR *file, BOOL *absolute)
{
    static WCHAR path[MAX_PATH], t[32], a[16];
    char *text;
    int len;
    join(path, dir, L"LivelyInfo.json");
    if (!read_small(path, &text, &len))
        return FALSE;
    t[0] = a[0] = file[0] = 0;
    j_get(text, len, "Type", t, 32);
    j_get(text, len, "FileName", file, MAX_PATH);
    j_get(text, len, "IsAbsolutePath", a, 16);
    mem_free(text);
    *type = t[0] ? lively_type(t) : 1; /* Lively's own default is web */
    *absolute = ieq_ascii(a, "true");
    return TRUE;
}

/* 1 web, 2 web with sound (shown without it), 7 video, 8 GIF, 11 picture */
static BOOL lively_usable(UINT type) { return type == 1 || type == 2 || type == 7 || type == 8 || type == 11; }

static ImportResult lively_check(UINT type, const WCHAR *path, BOOL ok_file, WCHAR *out, WCHAR *why, int max)
{
    Kind k;
    if (!lively_usable(type)) {
        say(why, max, lively_reason(type));
        return type == 99 ? IMPORT_BROKEN : IMPORT_UNSUPPORTED;
    }
    k = kind_of(path);
    if (!ok_file || !exists(path) || (k != KIND_VIDEO && k != KIND_GIF && k != KIND_IMAGE && k != KIND_WEB)) {
        say(why, max, L"the file its LivelyInfo.json names isn't there, or isn't a video, GIF, picture or web page");
        return IMPORT_BROKEN;
    }
    str_copy(out, path, MAX_PATH);
    return IMPORT_OK;
}

static ImportResult from_lively_dir(const WCHAR *dir, WCHAR *out, WCHAR *why, int max)
{
    static WCHAR file[MAX_PATH], path[MAX_PATH];
    UINT type;
    BOOL absolute, ok;
    if (!lively_info(dir, &type, file, &absolute)) {
        say(why, max, L"its LivelyInfo.json can't be read");
        return IMPORT_BROKEN;
    }
    if (absolute) {
        str_copy(path, file, MAX_PATH);
        ok = file[0] != 0;
    } else {
        join(path, dir, file);
        ok = safe_relative(file);
    }
    return lively_check(type, path, ok, out, why, max);
}

/* Runs System32\tar.exe with args, hidden; TRUE if it exited with 0. */
static BOOL run_tar(const WCHAR *args)
{
    static WCHAR exe[MAX_PATH], cmd[3 * MAX_PATH + 64];
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    DWORD code = 1;
    if (!GetSystemDirectoryW(exe, MAX_PATH))
        return FALSE;
    str_cat(exe, L"\\tar.exe", MAX_PATH);
    if (!exists(exe))
        return FALSE;
    wsprintfW(cmd, L"\"%s\" %s", exe, args);
    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    if (!CreateProcessW(exe, cmd, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi))
        return FALSE;
    if (WaitForSingleObject(pi.hProcess, 120000) != WAIT_OBJECT_0)
        TerminateProcess(pi.hProcess, 1);
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return code == 0;
}

/* A name from a description, as a member of the zip: under prefix
   ("Folder/" or ""), with '/' as zips write it. */
static void zip_member(WCHAR *out, const WCHAR *prefix, const WCHAR *file)
{
    int i, n;
    str_copy(out, prefix, MAX_PATH);
    n = str_len(out);
    for (i = 0; file[i] && n < MAX_PATH - 1; i++)
        out[n++] = file[i] == '\\' ? '/' : file[i];
    out[n] = 0;
}

/* Where the package's description landed: right in dir, or in one folder
   of it (a zip made from the package's folder). pkg gets that folder and
   prefix its name inside the zip ("Folder/" or ""). lively: which kind. */
static BOOL zip_package(const WCHAR *dir, WCHAR *pkg, WCHAR *prefix, BOOL *lively)
{
    static WCHAR probe[MAX_PATH], sub[MAX_PATH];
    static const WCHAR *const desc[] = {L"LivelyInfo.json", L"project.json"}; /* Lively first, as before */
    WIN32_FIND_DATAW fd;
    HANDLE h;
    int d;
    for (d = 0; d < 2; d++) {
        join(probe, dir, desc[d]);
        if (exists(probe)) {
            str_copy(pkg, dir, MAX_PATH);
            prefix[0] = 0;
            *lively = d == 0;
            return TRUE;
        }
    }
    join(probe, dir, L"*");
    h = FindFirstFileW(probe, &fd);
    if (h == INVALID_HANDLE_VALUE)
        return FALSE;
    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == '.')
            continue;
        join(sub, dir, fd.cFileName);
        for (d = 0; d < 2; d++) {
            join(probe, sub, desc[d]);
            if (exists(probe)) {
                FindClose(h);
                str_copy(pkg, sub, MAX_PATH);
                str_copy(prefix, fd.cFileName, MAX_PATH - 1);
                str_cat(prefix, L"/", MAX_PATH);
                *lively = d == 0;
                return TRUE;
            }
        }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return FALSE;
}

/* A Lively or Wallpaper Engine package in a .zip. Windows' own tar.exe
   takes out only the description first, so a package livewall can't show
   is never unpacked; then the one file it names, or all
   of it for a web page or scene, which need the files beside them. */
static ImportResult from_zip(const WCHAR *zip, WCHAR *out, WCHAR *why, int max)
{
    static WCHAR dir[MAX_PATH], pkg[MAX_PATH], prefix[MAX_PATH], file[MAX_PATH], member[MAX_PATH],
        args[3 * MAX_PATH], path[MAX_PATH], type[32];
    const WCHAR *name = path_file(zip);
    UINT ltype = 0;
    BOOL absolute, lively, web;
    char *text;
    int n, len;

    /* %APPDATA%\livewall\imported\<zip name without .zip> */
    app_dir(dir);
    str_cat(dir, L"\\imported", MAX_PATH);
    CreateDirectoryW(dir, NULL);
    str_cat(dir, L"\\", MAX_PATH);
    n = str_len(dir);
    str_cat(dir, name, MAX_PATH);
    dir[n + (path_ext(name) - name)] = 0;
    CreateDirectoryW(dir, NULL);

    /* The descriptions only, at the top or in a folder (tar's * matches
       a folder name too). A name that isn't in the zip is not an error. */
    wsprintfW(args, L"-xf \"%s\" -C \"%s\" LivelyInfo.json project.json \"*/LivelyInfo.json\" \"*/project.json\"", zip,
              dir);
    run_tar(args);
    if (!zip_package(dir, pkg, prefix, &lively)) {
        RemoveDirectoryW(dir); /* only if empty */
        return IMPORT_NONE;    /* not a package: an ordinary .zip */
    }

    if (lively) {
        if (!lively_info(pkg, &ltype, file, &absolute)) {
            say(why, max, L"its LivelyInfo.json can't be read");
            return IMPORT_BROKEN;
        }
        if (!lively_usable(ltype))
            return lively_check(ltype, L"", FALSE, out, why, max);
        if (absolute || !safe_relative(file)) {
            say(why, max, L"the file its LivelyInfo.json names isn't inside the package");
            return IMPORT_BROKEN;
        }
        web = ltype == 1 || ltype == 2;
    } else {
        type[0] = file[0] = 0;
        join(path, pkg, L"project.json");
        if (read_small(path, &text, &len)) {
            j_get(text, len, "type", type, 32);
            j_get(text, len, "file", file, MAX_PATH);
            mem_free(text);
        }
        if (!ieq_ascii(type, "video") && !ieq_ascii(type, "web") && !ieq_ascii(type, "scene"))
            return from_wallpaper_engine(pkg, out, why, max); /* says why it can't be shown */
        if (!safe_relative(file)) {
            say(why, max, L"the file its project.json names isn't inside the package");
            return IMPORT_BROKEN;
        }
        web = !ieq_ascii(type, "video"); /* a page or a scene needs every file in it */
    }

    join(path, pkg, file);
    if (!exists(path)) {
        zip_member(member, prefix, file);
        if (web) /* a page needs the files beside it: take out everything */
            wsprintfW(args, L"-xf \"%s\" -C \"%s\"", zip, dir);
        else
            wsprintfW(args, L"-xf \"%s\" -C \"%s\" \"%s\"", zip, dir, member);
        run_tar(args);
    }
    if (lively)
        return lively_check(ltype, path, TRUE, out, why, max);
    return from_wallpaper_engine(pkg, out, why, max);
}

/* ---- public ------------------------------------------------------------- */

/* The archives Windows' own tar.exe (libarchive) opens. Packages are shared
   as .rar and .7z too (sites that repost Workshop wallpapers use .rar). */
static BOOL is_archive(const WCHAR *path)
{
    static const WCHAR *const ext[] = {L".zip", L".rar", L".7z"};
    UINT i;
    for (i = 0; i < sizeof ext / sizeof ext[0]; i++)
        if (str_ieq(path_ext(path), ext[i]))
            return TRUE;
    return FALSE;
}

ImportResult import_resolve(const WCHAR *path, WCHAR *out, WCHAR *why, int whymax)
{
    static WCHAR dir[MAX_PATH], probe[MAX_PATH];
    const WCHAR *name = path_file(path);
    out[0] = why[0] = 0;

    if (is_dir(path)) {
        str_copy(dir, path, MAX_PATH);
    } else if (str_ieq(name, L"project.json") || str_ieq(name, L"LivelyInfo.json")) {
        str_copy(dir, path, MAX_PATH);
        dir[name - path] = 0;
    } else if (is_archive(path)) {
        return from_zip(path, out, why, whymax);
    } else {
        return IMPORT_NONE;
    }
    join(probe, dir, L"project.json");
    if (exists(probe))
        return from_wallpaper_engine(dir, out, why, whymax);
    join(probe, dir, L"LivelyInfo.json");
    if (exists(probe))
        return from_lively_dir(dir, out, why, whymax);
    return IMPORT_NONE;
}

BOOL import_workshop_id(const WCHAR *project_json, WCHAR *out, int cap)
{
    static WCHAR dir[MAX_PATH];
    const WCHAR *name;
    char *text;
    int len, i;
    BOOL ok = FALSE;

    out[0] = 0;
    if (read_small(project_json, &text, &len)) {
        ok = j_get(text, len, "workshopid", out, cap);
        mem_free(text);
    }
    for (i = 0; ok && out[i]; i++)
        if (out[i] < '0' || out[i] > '9')
            ok = FALSE;
    if (ok && out[0])
        return TRUE;
    /* else the name of the folder it is in */
    str_copy(dir, project_json, MAX_PATH);
    {
        WCHAR *cut = NULL, *q;
        for (q = dir; *q; q++)
            if (*q == '\\' || *q == '/')
                cut = q;
        if (!cut)
            return FALSE;
        *cut = 0;
        for (q = dir, cut = NULL; *q; q++)
            if (*q == '\\' || *q == '/')
                cut = q;
        name = cut ? cut + 1 : dir;
    }
    for (i = 0; name[i]; i++)
        if (name[i] < '0' || name[i] > '9')
            return FALSE;
    if (i < 6 || i >= cap)
        return FALSE;
    str_copy(out, name, cap);
    return TRUE;
}

BOOL import_title(const WCHAR *file, WCHAR *out, int cap)
{
    static const WCHAR *const desc[] = {L"project.json", L"LivelyInfo.json"};
    static WCHAR dir[MAX_PATH], probe[MAX_PATH], shows[MAX_PATH], why[8], title[128];
    int up, d, n = 0, i;

    out[0] = 0;
    str_copy(dir, file, MAX_PATH);
    for (up = 0; up < 3; up++) {
        WCHAR *cut = NULL, *p;
        for (p = dir; *p; p++)
            if (*p == '\\' || *p == '/')
                cut = p;
        if (!cut)
            return FALSE;
        *cut = 0;
        for (d = 0; d < 2; d++) {
            char *text;
            int len;
            join(probe, dir, desc[d]);
            if (!exists(probe))
                continue;
            /* The nearest package decides: it must be the one showing this file. */
            if (import_resolve(dir, shows, why, 8) != IMPORT_OK || !str_ieq(shows, file) ||
                !read_small(probe, &text, &len))
                return FALSE;
            title[0] = 0;
            j_get(text, len, "title", title, 128);
            mem_free(text);
            for (i = 0; title[i] && n < cap - 1; i++)
                if (title[i] >= 0x20 && !(n == 0 && title[i] == ' '))
                    out[n++] = title[i]; /* no line breaks or tabs in a card's name */
            while (n && out[n - 1] == ' ')
                n--;
            out[n] = 0;
            return n > 0;
        }
    }
    return FALSE;
}

/* Adds this folder of a Steam library if it is there and new. */
static int in_library(const WCHAR *library, const WCHAR *folder, WCHAR (*out)[MAX_PATH], int n, int cap)
{
    int i;
    if (n >= cap || !library[0])
        return n;
    join(out[n], library, folder);
    for (i = 0; i < n; i++)
        if (str_ieq(out[i], out[n]))
            return n;
    return is_dir(out[n]) ? n + 1 : n;
}

static int in_libraries(const WCHAR *folder, WCHAR (*out)[MAX_PATH], int cap)
{
    static WCHAR steam[MAX_PATH], list[MAX_PATH], word[MAX_PATH];
    DWORD type, size = MAX_PATH * sizeof(WCHAR);
    WCHAR *p;
    char *text;
    int len, n;
#ifdef LW_TEST_SCREENS /* a made-up Steam folder, so tests leave the real one alone */
    if (GetEnvironmentVariableW(L"LW_TEST_STEAM", steam, MAX_PATH) == 0)
#endif
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Valve\\Steam", L"SteamPath", RRF_RT_REG_SZ, &type, steam, &size) !=
        ERROR_SUCCESS)
        return 0;
    for (p = steam; *p; p++)
        if (*p == '/')
            *p = '\\';
    n = in_library(steam, folder, out, 0, cap);
    /* Steam's own list of the folders it keeps games in: lines of
       "path"  "D:\\SteamLibrary", with strings written as JSON writes them. */
    join(list, steam, L"steamapps\\libraryfolders.vdf");
    if (read_small(list, &text, &len)) {
        Json j = {text, text + len};
        BOOL path = FALSE;
        while (j.p < j.end) {
            if (*j.p != '"') {
                j.p++;
                continue;
            }
            if (!j_string(&j, word, MAX_PATH))
                break;
            if (path)
                n = in_library(word, folder, out, n, cap);
            path = !path && str_ieq(word, L"path");
        }
        mem_free(text);
    }
    return n;
}

int import_workshop_dirs(WCHAR (*out)[MAX_PATH], int cap) { return in_libraries(L"steamapps\\workshop\\content\\431960", out, cap); }

BOOL import_engine_fonts(WCHAR *out)
{
    return in_libraries(L"steamapps\\common\\wallpaper_engine\\assets\\fonts", (WCHAR(*)[MAX_PATH])out, 1) > 0;
}

BOOL import_workshop_dir(WCHAR *out) { return import_workshop_dirs((WCHAR(*)[MAX_PATH])out, 1) > 0; }
