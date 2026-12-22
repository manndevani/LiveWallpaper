/* import.c - wallpapers made for other apps, the same rules as the Windows
 * version's src/import.c:
 *   - Wallpaper Engine: a folder with project.json. "video" gives its video.
 *   - Lively: a folder with LivelyInfo.json. Video, GIF and picture give their file.
 *   - Either as a .zip, .rar or .7z (the package at the top or in one folder of it). Only
 *     the description is taken out first, then only the one file it names,
 *     so a big package livewall can't show is never unpacked.
 * The file a package names must stay inside its folder. Web pages and
 * Wallpaper Engine scenes aren't shown on Linux yet (docs/LINUX_PARITY.md),
 * so those are refused with the reason. */
#include "lw.h"
#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#define JSON_MAX (4 * 1024 * 1024) /* project.json can list hundreds of settings (317 KB seen) */

/* ---- a little JSON: the top-level value of one key ------------------------ */

typedef struct { const char *p, *end; } Json;

static void j_ws(Json *j)
{
    while (j->p < j->end && (*j->p == ' ' || *j->p == '\t' || *j->p == '\r' || *j->p == '\n')) j->p++;
}

static void put_utf8(char *out, size_t cap, size_t *n, unsigned c)
{
    char b[4];
    size_t k = 0;
    if (c < 0x80) b[k++] = (char)c;
    else if (c < 0x800) { b[k++] = (char)(0xC0 | c >> 6); b[k++] = (char)(0x80 | (c & 63)); }
    else { b[k++] = (char)(0xE0 | c >> 12); b[k++] = (char)(0x80 | ((c >> 6) & 63)); b[k++] = (char)(0x80 | (c & 63)); }
    for (size_t i = 0; i < k; i++) if (*n + 1 < cap) out[(*n)++] = b[i];
}

/* A string at j->p (on its quote). out may be NULL to skip it. */
static bool j_string(Json *j, char *out, size_t cap)
{
    size_t n = 0;
    if (j->p >= j->end || *j->p != '"') return false;
    for (j->p++; j->p < j->end && *j->p != '"'; j->p++) {
        char c = *j->p;
        if (c == '\\' && j->p + 1 < j->end) {
            c = *++j->p;
            if (c == 'u' && j->p + 4 < j->end) {
                unsigned v = 0;
                for (int i = 1; i <= 4; i++) {
                    char h = j->p[i];
                    v = v * 16 + (unsigned)(h >= '0' && h <= '9' ? h - '0' : h >= 'a' && h <= 'f' ? h - 'a' + 10 : h >= 'A' && h <= 'F' ? h - 'A' + 10 : 0);
                }
                j->p += 4;
                if (out) put_utf8(out, cap, &n, v);
                continue;
            }
            c = c == 'n' ? '\n' : c == 't' ? '\t' : c == 'r' ? '\r' : c == 'b' ? '\b' : c == 'f' ? '\f' : c;
        }
        if (out && n + 1 < cap) out[n++] = c;
    }
    if (out) out[n] = 0;
    if (j->p >= j->end) return false;
    j->p++;
    return true;
}

static bool j_skip(Json *j)
{
    j_ws(j);
    if (j->p >= j->end) return false;
    if (*j->p == '"') return j_string(j, NULL, 0);
    if (*j->p == '{' || *j->p == '[') {
        int depth = 0;
        while (j->p < j->end) {
            if (*j->p == '"') { if (!j_string(j, NULL, 0)) return false; continue; }
            if (*j->p == '{' || *j->p == '[') depth++;
            else if (*j->p == '}' || *j->p == ']') { if (--depth == 0) { j->p++; return true; } }
            j->p++;
        }
        return false;
    }
    while (j->p < j->end && *j->p != ',' && *j->p != '}' && *j->p != ']') j->p++;
    return true;
}

/* The top-level value for key (any case): a string goes to out; a number or
   true/false is written out as text. False if the key isn't there. */
static bool j_get(const char *text, size_t len, const char *key, char *out, size_t cap)
{
    char name[64];
    Json j = {text, text + len};
    if (len >= 3 && !memcmp(text, "\xEF\xBB\xBF", 3)) j.p += 3;
    j_ws(&j);
    if (j.p >= j.end || *j.p != '{') return false;
    j.p++;
    for (;;) {
        j_ws(&j);
        if (j.p >= j.end || *j.p == '}' || !j_string(&j, name, sizeof name)) return false;
        j_ws(&j);
        if (j.p >= j.end || *j.p != ':') return false;
        j.p++;
        j_ws(&j);
        if (!strcasecmp(name, key)) {
            if (j.p < j.end && *j.p == '"') return j_string(&j, out, cap);
            size_t n = 0;
            while (j.p < j.end && n + 1 < cap && !strchr(",} \t\r\n", *j.p)) out[n++] = *j.p++;
            out[n] = 0;
            return n > 0;
        }
        if (!j_skip(&j)) return false;
        j_ws(&j);
        if (j.p < j.end && *j.p == ',') j.p++;
    }
}

/* ---- files ------------------------------------------------------------- */

static char *read_small(const char *path, size_t *len)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    char *t = malloc(JSON_MAX);
    *len = t ? fread(t, 1, JSON_MAX, f) : 0;
    fclose(f);
    return t;
}

static bool is_dir(const char *p) { struct stat st; return !stat(p, &st) && S_ISDIR(st.st_mode); }
static bool is_file(const char *p) { struct stat st; return !lstat(p, &st) && S_ISREG(st.st_mode); } /* not a link out of the package */

static void join(char *out, size_t cap, const char *dir, const char *name)
{
    size_t d = strlen(dir);
    snprintf(out, cap, "%s%s%s", dir, d && dir[d - 1] != '/' ? "/" : "", name);
    for (char *p = out + d; *p; p++) if (*p == '\\') *p = '/'; /* "sub\\clip.mp4" as written on Windows */
}

/* A file name from a description must stay inside the package folder. */
static bool safe_relative(const char *name)
{
    if (!name[0] || name[0] == '/' || name[0] == '\\' || strchr(name, ':')) return false;
    for (const char *p = name; *p; p++)
        if (p[0] == '.' && p[1] == '.' && (p == name || p[-1] == '/' || p[-1] == '\\')) return false;
    return true;
}

static void say(char *why, size_t cap, const char *text) { snprintf(why, cap, "%s", text); }

/* ---- Wallpaper Engine ---------------------------------------------------- */

static ImportResult from_wallpaper_engine(const char *dir, char *out, size_t cap, char *why, size_t wcap)
{
    char path[PATH_LEN], type[32] = "", file[PATH_LEN] = "";
    size_t len;
    join(path, sizeof path, dir, "project.json");
    char *text = read_small(path, &len);
    if (!text) { say(why, wcap, "its project.json can't be read"); return IMPORT_BROKEN; }
    j_get(text, len, "type", type, sizeof type);
    j_get(text, len, "file", file, sizeof file);
    free(text);
    if (!strcasecmp(type, "scene")) { say(why, wcap, "it is a Wallpaper Engine scene, which livewall on Linux can't show yet"); return IMPORT_UNSUPPORTED; }
    if (!strcasecmp(type, "web")) { say(why, wcap, "it is a web page, which livewall on Linux can't show yet"); return IMPORT_UNSUPPORTED; }
    if (!strcasecmp(type, "application")) { say(why, wcap, "it is a program, and livewall doesn't run programs as wallpapers"); return IMPORT_UNSUPPORTED; }
    if (strcasecmp(type, "video")) { say(why, wcap, "its project.json doesn't say what kind of wallpaper it is"); return IMPORT_BROKEN; }
    join(path, sizeof path, dir, file);
    if (!safe_relative(file) || !is_file(path) || media_kind(path) != MEDIA_VIDEO) {
        say(why, wcap, "the file its project.json names isn't there");
        return IMPORT_BROKEN;
    }
    snprintf(out, cap, "%s", path);
    return IMPORT_OK;
}

/* ---- Lively ------------------------------------------------------------- */

enum { LIVELY_WEB = 1, LIVELY_WEBAUDIO = 2, LIVELY_VIDEO = 7, LIVELY_GIF = 8, LIVELY_PICTURE = 11, LIVELY_UNKNOWN = 99 };

static const char *lively_reason(unsigned type)
{
    switch (type) {
    case 0: case 5: case 6: case 9: return "it is a program, and livewall doesn't run programs as wallpapers";
    case LIVELY_WEB: case LIVELY_WEBAUDIO: return "it is a web page, which livewall on Linux can't show yet";
    case 3: return "it is a link to a website, which needs a web browser to run";
    case 4: return "it is a game emulator, and livewall doesn't run programs as wallpapers";
    case 10: return "it is an online video stream, and livewall only plays files on this PC";
    default: return "Lively's description doesn't say what kind of wallpaper it is";
    }
}

static unsigned lively_type(const char *t)
{
    static const char *names[] = {"app", "web", "webaudio", "url", "bizhawk", "unity", "godot",
                                  "video", "gif", "unityaudio", "videostream", "picture"};
    if (*t >= '0' && *t <= '9') return (unsigned)strtoul(t, NULL, 10);
    for (unsigned i = 0; i < sizeof names / sizeof *names; i++)
        if (!strcasecmp(t, names[i])) return i;
    return LIVELY_UNKNOWN;
}

static bool lively_usable(unsigned type) { return type == LIVELY_VIDEO || type == LIVELY_GIF || type == LIVELY_PICTURE; }

/* Reads the LivelyInfo.json in dir: type, and FileName as given. */
static bool lively_info(const char *dir, unsigned *type, char *file, size_t cap, bool *absolute)
{
    char path[PATH_LEN], t[32] = "", a[16] = "";
    size_t len;
    join(path, sizeof path, dir, "LivelyInfo.json");
    char *text = read_small(path, &len);
    if (!text) return false;
    file[0] = 0;
    j_get(text, len, "Type", t, sizeof t);
    j_get(text, len, "FileName", file, cap);
    j_get(text, len, "IsAbsolutePath", a, sizeof a);
    free(text);
    *type = t[0] ? lively_type(t) : LIVELY_WEB; /* Lively's own default is web */
    *absolute = !strcasecmp(a, "true");
    return true;
}

static ImportResult lively_check(unsigned type, const char *path, bool ok_file, char *out, size_t cap, char *why, size_t wcap)
{
    if (!lively_usable(type)) {
        say(why, wcap, lively_reason(type));
        return type == LIVELY_UNKNOWN ? IMPORT_BROKEN : IMPORT_UNSUPPORTED;
    }
    if (!ok_file || !is_file(path) || media_kind(path) == MEDIA_NONE) {
        say(why, wcap, "the file its LivelyInfo.json names isn't there, or isn't a video, GIF or picture");
        return IMPORT_BROKEN;
    }
    snprintf(out, cap, "%s", path);
    return IMPORT_OK;
}

static ImportResult from_lively_dir(const char *dir, char *out, size_t cap, char *why, size_t wcap)
{
    char file[PATH_LEN], path[PATH_LEN];
    unsigned type;
    bool absolute, ok;
    if (!lively_info(dir, &type, file, sizeof file, &absolute)) { say(why, wcap, "its LivelyInfo.json can't be read"); return IMPORT_BROKEN; }
    if (absolute) { snprintf(path, sizeof path, "%s", file); ok = file[0] == '/'; } /* a Windows path (C:\...) is no use here */
    else { join(path, sizeof path, dir, file); ok = safe_relative(file); }
    return lively_check(type, path, ok, out, cap, why, wcap);
}

/* ---- zips ---------------------------------------------------------------- */

static bool is_zip(const char *path)
{
    size_t n = strlen(path);
    return n > 4 && !strcasecmp(path + n - 4, ".zip");
}

/* .zip, .rar or .7z: what bsdtar (libarchive) opens, as Windows' tar.exe does. */
static bool is_archive(const char *path)
{
    const char *e = strrchr(path, '.');
    return e && strchr(e, '/') == NULL && (!strcasecmp(e, ".zip") || !strcasecmp(e, ".rar") || !strcasecmp(e, ".7z"));
}

/* Unpacks the named members of zip into dir with unzip (a .zip), else bsdtar.
   A name that isn't in it is not an error. False if no tool for it is there. */
static bool unpack(const char *zip, const char *dir, const char *const *members, int n)
{
    const char *argv[16];
    bool use_unzip = is_zip(zip) && on_path("unzip");
    if (!use_unzip && !on_path("bsdtar")) return false;
    int a = 0;
    if (use_unzip) { argv[a++] = "unzip"; argv[a++] = "-o"; argv[a++] = "-qq"; argv[a++] = zip; }
    else { argv[a++] = "bsdtar"; argv[a++] = "-xf"; argv[a++] = zip; argv[a++] = "-C"; argv[a++] = dir; }
    for (int i = 0; i < n && a < 13; i++) argv[a++] = members[i];
    if (use_unzip) { argv[a++] = "-d"; argv[a++] = dir; }
    argv[a] = NULL;
    pid_t pid = fork();
    if (pid == 0) {
        int null = open("/dev/null", O_WRONLY); /* the unpacker's own messages aren't shown */
        if (null >= 0) { dup2(null, 1); dup2(null, 2); close(null); }
        execvp(argv[0], (char *const *)argv);
        _exit(127);
    }
    int st;
    if (pid > 0) waitpid(pid, &st, 0);
    return pid > 0;
}

/* Where the description landed: in dir, or in one folder of it. pkg gets
   that folder, prefix its name in the zip ("Folder/" or ""). */
static bool zip_package(const char *dir, char *pkg, char *prefix, bool *lively)
{
    static const char *const desc[] = {"LivelyInfo.json", "project.json"}; /* Lively first, as on Windows */
    char probe[PATH_LEN];
    for (int d = 0; d < 2; d++) {
        join(probe, sizeof probe, dir, desc[d]);
        if (is_file(probe)) { snprintf(pkg, PATH_LEN, "%s", dir); prefix[0] = 0; *lively = d == 0; return true; }
    }
    DIR *dd = opendir(dir);
    struct dirent *e;
    while (dd && (e = readdir(dd))) {
        char sub[PATH_LEN];
        if (e->d_name[0] == '.') continue;
        join(sub, sizeof sub, dir, e->d_name);
        if (!is_dir(sub)) continue;
        for (int d = 0; d < 2; d++) {
            join(probe, sizeof probe, sub, desc[d]);
            if (is_file(probe)) {
                snprintf(pkg, PATH_LEN, "%s", sub);
                snprintf(prefix, PATH_LEN, "%s/", e->d_name);
                *lively = d == 0;
                closedir(dd);
                return true;
            }
        }
    }
    if (dd) closedir(dd);
    return false;
}

static ImportResult from_zip(const char *zip, char *out, size_t cap, char *why, size_t wcap)
{
    char dir[PATH_LEN], pkg[PATH_LEN], prefix[PATH_LEN], file[PATH_LEN], member[PATH_LEN], path[PATH_LEN];
    /* $XDG_DATA_HOME/livewall/imported/<archive name without its extension> (Windows: %APPDATA%\livewall\imported) */
    const char *x = getenv("XDG_DATA_HOME"), *home = getenv("HOME");
    if (x && *x) snprintf(dir, sizeof dir, "%s", x);
    else { snprintf(dir, sizeof dir, "%s/.local", home ? home : "."); mkdir(dir, 0755); strncat(dir, "/share", sizeof dir - strlen(dir) - 1); }
    mkdir(dir, 0755);
    strncat(dir, "/livewall", sizeof dir - strlen(dir) - 1);
    mkdir(dir, 0755);
    strncat(dir, "/imported", sizeof dir - strlen(dir) - 1);
    mkdir(dir, 0755);
    const char *name = strrchr(zip, '/');
    name = name ? name + 1 : zip;
    size_t n = strlen(dir);
    snprintf(dir + n, sizeof dir - n, "/%.*s", (int)(strrchr(name, '.') - name), name); /* without .zip, .rar or .7z */
    mkdir(dir, 0755);

    static const char *const descs[] = {"LivelyInfo.json", "project.json", "*/LivelyInfo.json", "*/project.json"};
    if (!unpack(zip, dir, descs, 4)) {
        rmdir(dir);
        say(why, wcap, is_zip(zip) ? "it is a .zip, and opening one needs unzip (or bsdtar) installed"
                                   : "it is a .rar or .7z, and opening one needs bsdtar (libarchive-tools) installed");
        return IMPORT_BROKEN;
    }
    bool lively, absolute;
    if (!zip_package(dir, pkg, prefix, &lively)) {
        rmdir(dir); /* only if empty */
        return IMPORT_NONE; /* not a package: an ordinary .zip */
    }
    if (lively) {
        unsigned type;
        if (!lively_info(pkg, &type, file, sizeof file, &absolute)) { say(why, wcap, "its LivelyInfo.json can't be read"); return IMPORT_BROKEN; }
        if (!lively_usable(type)) return lively_check(type, "", false, out, cap, why, wcap);
        if (absolute || !safe_relative(file)) { say(why, wcap, "the file its LivelyInfo.json names isn't inside the package"); return IMPORT_BROKEN; }
    } else {
        char type[32] = "";
        size_t len;
        join(path, sizeof path, pkg, "project.json");
        char *text = read_small(path, &len);
        file[0] = 0;
        if (text) { j_get(text, len, "type", type, sizeof type); j_get(text, len, "file", file, sizeof file); free(text); }
        if (strcasecmp(type, "video")) return from_wallpaper_engine(pkg, out, cap, why, wcap); /* says why it can't be shown */
        if (!safe_relative(file)) { say(why, wcap, "the file its project.json names isn't inside the package"); return IMPORT_BROKEN; }
    }
    join(path, sizeof path, pkg, file);
    if (!is_file(path)) {
        snprintf(member, sizeof member, "%s%s", prefix, file);
        for (char *p = member; *p; p++) if (*p == '\\') *p = '/';
        const char *one[] = {member};
        unpack(zip, dir, one, 1);
    }
    if (lively) return lively_check(LIVELY_UNKNOWN == 0 ? 0 : lively_type("video") * 0 + (unsigned)(media_kind(path) == MEDIA_VIDEO ? LIVELY_VIDEO : media_kind(path) == MEDIA_GIF ? LIVELY_GIF : LIVELY_PICTURE), path, true, out, cap, why, wcap);
    return from_wallpaper_engine(pkg, out, cap, why, wcap);
}

/* ---- public ------------------------------------------------------------- */

ImportResult import_resolve(const char *path, char *out, size_t cap, char *why, size_t wcap)
{
    char dir[PATH_LEN], probe[PATH_LEN];
    const char *name = strrchr(path, '/');
    name = name ? name + 1 : path;
    out[0] = why[0] = 0;
    if (is_dir(path)) snprintf(dir, sizeof dir, "%s", path);
    else if (!strcasecmp(name, "project.json") || !strcasecmp(name, "LivelyInfo.json")) snprintf(dir, sizeof dir, "%.*s", (int)(name - path), path);
    else if (is_archive(name)) return from_zip(path, out, cap, why, wcap);
    else return IMPORT_NONE;
    join(probe, sizeof probe, dir, "project.json");
    if (is_file(probe)) return from_wallpaper_engine(dir, out, cap, why, wcap);
    join(probe, sizeof probe, dir, "LivelyInfo.json");
    if (is_file(probe)) return from_lively_dir(dir, out, cap, why, wcap);
    return IMPORT_NONE;
}

/* The title of the package a file came from ("title" in project.json,
   "Title" in LivelyInfo.json), looked for in the file's folder and up to two
   above it, and only if that package names this very file. */
bool import_title(const char *file, char *out, size_t cap)
{
    char dir[PATH_LEN], probe[PATH_LEN], named[PATH_LEN], full[PATH_LEN];
    snprintf(dir, sizeof dir, "%s", file);
    for (int up = 0; up < 3; up++) {
        char *slash = strrchr(dir, '/');
        if (!slash || slash == dir) return false;
        *slash = 0;
        static const struct { const char *desc, *file_key, *title_key; } kDescs[] = {
            {"project.json", "file", "title"}, {"LivelyInfo.json", "FileName", "Title"}};
        for (size_t d = 0; d < sizeof kDescs / sizeof *kDescs; d++) {
            size_t len;
            join(probe, sizeof probe, dir, kDescs[d].desc);
            char *text = is_file(probe) ? read_small(probe, &len) : NULL;
            if (!text) continue;
            bool ok = j_get(text, len, kDescs[d].file_key, named, sizeof named) && safe_relative(named);
            if (ok) {
                join(full, sizeof full, dir, named);
                ok = !strcmp(full, file) && j_get(text, len, kDescs[d].title_key, out, cap) && out[0];
            }
            free(text);
            if (ok) return true;
        }
    }
    return false;
}
