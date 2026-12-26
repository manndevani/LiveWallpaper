/* import.c - wallpapers made for other apps, the same rules as the Windows
 * version's src/import.c:
 *   - Wallpaper Engine: a folder with project.json. "video" gives its video,
 *     "web" its page, "scene" the project.json itself (shown by livewall-web).
 *   - Lively: a folder with LivelyInfo.json. Web page, video, GIF and picture
 *     give their file.
 *   - Either as a .zip, .rar or .7z (the package at the top or in one folder of it). Only
 *     the description is taken out first, then only the one file it names,
 *     so a big package livewall can't show is never unpacked.
 * The file a package names must stay inside its folder. A web page or a scene
 * needs the files beside it, so all of it is taken out of an archive. */
#include "lw.h"
#include "json.h"
#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

/* ---- files ------------------------------------------------------------- */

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

/* The file name in dir. Packages are made on Windows, where Clip.MP4 and
   clip.mp4 are the same file, so any case will do. */
static bool member(char *out, size_t cap, const char *dir, const char *name)
{
    char rel[PATH_LEN];
    join(rel, sizeof rel, "", name);
    return path_any_case(dir, rel, out, cap) && is_file(out);
}

static void say(char *why, size_t cap, const char *text) { snprintf(why, cap, "%s", text); }

/* ---- Wallpaper Engine ---------------------------------------------------- */

/* sub/scene.json -> sub/scene.pkg, the package it can be in. */
static void pkg_beside(char *out, size_t cap, const char *file)
{
    const char *dot = strrchr(file, '.');
    snprintf(out, cap, "%.*s.pkg", (int)(dot ? (size_t)(dot - file) : strlen(file)), file);
}

/* A scene: its scene file is either loose in the folder or inside a package
   of the same name, scene.pkg. The wallpaper is then the project.json itself. */
static ImportResult from_scene(const char *dir, const char *file, char *out, size_t cap, char *why, size_t wcap)
{
    char path[PATH_LEN], pkg[PATH_LEN];
    pkg_beside(pkg, sizeof pkg, file);
    if (!safe_relative(file) || (!member(path, sizeof path, dir, file) && !member(path, sizeof path, dir, pkg))) {
        say(why, wcap, "the scene its project.json names isn't there");
        return IMPORT_BROKEN;
    }
    join(out, cap, dir, "project.json");
    return IMPORT_OK;
}

#define PKG_INDEX (1024 * 1024)      /* the list of files at the start of a package: about 60 bytes a file */
#define SCENE_MAX (32 * 1024 * 1024) /* a scene file: 2.4 MB seen */

static size_t le32(const char *s)
{
    const unsigned char *p = (const unsigned char *)s;
    return (size_t)p[0] | (size_t)p[1] << 8 | (size_t)p[2] << 16 | (size_t)p[3] << 24;
}

/* n bytes of the file from there on, or as many as it has. The caller frees them. */
static char *read_part(FILE *f, size_t at, size_t n, size_t *got)
{
    char *b = fseeko(f, (off_t)at, SEEK_SET) ? NULL : malloc(n);
    *got = b ? fread(b, 1, n, f) : 0;
    return b;
}

/* One file out of a scene.pkg. The package is a version text, the number of
   files, each one's name, place and size, then the files; a text has its length
   first, and places count from the end of the list. The caller frees it. */
static char *pkg_file(const char *pkg, const char *name, size_t *len)
{
    FILE *f = fopen(pkg, "rb");
    if (!f) return NULL;
    size_t n, l, want = strlen(name), place = 0, size = 0;
    char *list = read_part(f, 0, PKG_INDEX, &n), *out = NULL;
    if (list && n >= 8 && le32(list) <= n - 8) {
        size_t at = 4 + le32(list), left = le32(list + at);
        for (at += 4; left && n - at >= 12; left--) {
            l = le32(list + at);
            if (l > n - at - 12) break;
            if (l == want && !memcmp(list + at + 4, name, l)) { place = le32(list + at + 4 + l); size = le32(list + at + 8 + l); }
            at += 12 + l;
        }
        if (!left && size && size <= SCENE_MAX) out = read_part(f, at + place, size, len); /* else damaged, or not in it */
    }
    free(list);
    fclose(f);
    return out;
}

int import_scene_has(const char *project_json)
{
    /* The events of scripts.js (MEDIA_CALLBACKS): a scene that shows the song handles one. */
    static const char *const events[] = {"mediaStatusChanged", "mediaPlaybackChanged", "mediaPropertiesChanged",
                                       "mediaThumbnailChanged", "mediaTimelineChanged"};
    char dir[PATH_LEN], path[PATH_LEN], pkg[PATH_LEN], file[PATH_LEN] = "";
    size_t len, n = 0;
    char *text = json_file(project_json, &len);
    if (text) j_get(text, len, "file", file, sizeof file);
    free(text);
    if (!safe_relative(file)) return 0;
    snprintf(dir, sizeof dir, "%s", project_json);
    char *slash = strrchr(dir, '/');
    if (!slash) return 0;
    *slash = 0;
    char *scene = NULL;
    if (member(path, sizeof path, dir, file)) {
        FILE *f = fopen(path, "rb");
        if (f) { scene = read_part(f, 0, SCENE_MAX, &n); fclose(f); }
    } else {
        pkg_beside(pkg, sizeof pkg, file);
        if (member(path, sizeof path, dir, pkg)) scene = pkg_file(path, file, &n);
    }
    int has = 0;
    for (size_t i = 0; scene && !has && i < sizeof events / sizeof *events; i++) has = memmem(scene, n, events[i], strlen(events[i])) ? SCENE_HAS_SONG : 0;
    if (scene && memmem(scene, n, "\"sounds/", 8)) has |= SCENE_HAS_SOUND;
    free(scene);
    return has;
}

static ImportResult from_wallpaper_engine(const char *dir, char *out, size_t cap, char *why, size_t wcap)
{
    char path[PATH_LEN], type[32] = "", file[PATH_LEN] = "";
    size_t len;
    join(path, sizeof path, dir, "project.json");
    char *text = json_file(path, &len);
    if (!text) { say(why, wcap, "its project.json can't be read"); return IMPORT_BROKEN; }
    j_get(text, len, "type", type, sizeof type);
    j_get(text, len, "file", file, sizeof file);
    free(text);
    if (!strcasecmp(type, "scene")) return from_scene(dir, file, out, cap, why, wcap);
    if (!strcasecmp(type, "application")) { say(why, wcap, "it is a program, and livewall doesn't run programs as wallpapers"); return IMPORT_UNSUPPORTED; }
    bool web = !strcasecmp(type, "web");
    if (!web && strcasecmp(type, "video")) { say(why, wcap, "its project.json doesn't say what kind of wallpaper it is"); return IMPORT_BROKEN; }
    if (!safe_relative(file) || !member(path, sizeof path, dir, file) || (web ? kind_of(path) != KIND_WEB : media_kind(path) != MEDIA_VIDEO)) {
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

static bool lively_web(unsigned type) { return type == LIVELY_WEB || type == LIVELY_WEBAUDIO; }
static bool lively_usable(unsigned type) { return lively_web(type) || type == LIVELY_VIDEO || type == LIVELY_GIF || type == LIVELY_PICTURE; }

/* Reads the LivelyInfo.json in dir: type, and FileName as given. */
static bool lively_info(const char *dir, unsigned *type, char *file, size_t cap, bool *absolute)
{
    char path[PATH_LEN], t[32] = "", a[16] = "";
    size_t len;
    join(path, sizeof path, dir, "LivelyInfo.json");
    char *text = json_file(path, &len);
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
    if (!ok_file || !is_file(path) || (media_kind(path) == MEDIA_NONE && kind_of(path) != KIND_WEB)) {
        say(why, wcap, "the file its LivelyInfo.json names isn't there, or isn't a video, GIF, picture or web page");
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
    else ok = safe_relative(file) && member(path, sizeof path, dir, file);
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

/* Unpacks the named members of zip (none: all of it) into dir with unzip (a .zip), else bsdtar.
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
    char dir[PATH_LEN], pkg[PATH_LEN], prefix[PATH_LEN], file[PATH_LEN], one[PATH_LEN], path[PATH_LEN];
    bool web = false; /* a page or a scene needs every file in the package */
    unsigned ltype = LIVELY_UNKNOWN;
    /* $XDG_DATA_HOME/livewall/imported/<archive name without its extension> (Windows: %APPDATA%\livewall\imported) */
    if (!user_dir("XDG_DATA_HOME", ".local/share", "livewall/imported", dir, sizeof dir)) {
        say(why, wcap, "there is no folder to unpack it in");
        return IMPORT_BROKEN;
    }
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
        if (!lively_info(pkg, &ltype, file, sizeof file, &absolute)) { say(why, wcap, "its LivelyInfo.json can't be read"); return IMPORT_BROKEN; }
        if (!lively_usable(ltype)) return lively_check(ltype, "", false, out, cap, why, wcap);
        if (absolute || !safe_relative(file)) { say(why, wcap, "the file its LivelyInfo.json names isn't inside the package"); return IMPORT_BROKEN; }
        web = lively_web(ltype);
    } else {
        char type[32] = "";
        size_t len;
        join(path, sizeof path, pkg, "project.json");
        char *text = json_file(path, &len);
        file[0] = 0;
        if (text) { j_get(text, len, "type", type, sizeof type); j_get(text, len, "file", file, sizeof file); free(text); }
        web = !strcasecmp(type, "web") || !strcasecmp(type, "scene");
        if (!web && strcasecmp(type, "video")) return from_wallpaper_engine(pkg, out, cap, why, wcap); /* says why it can't be shown */
        if (!safe_relative(file)) { say(why, wcap, "the file its project.json names isn't inside the package"); return IMPORT_BROKEN; }
    }
    if (!member(path, sizeof path, pkg, file)) {
        snprintf(one, sizeof one, "%s%s", prefix, file);
        for (char *p = one; *p; p++) if (*p == '\\') *p = '/';
        const char *names[] = {one};
        unpack(zip, dir, names, web ? 0 : 1);
        if (!member(path, sizeof path, pkg, file)) path[0] = 0;
    }
    if (lively) return lively_check(ltype, path, true, out, cap, why, wcap);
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
    if (kind_of(file) == KIND_SCENE) { /* the description itself */
        size_t len;
        char *text = json_file(file, &len);
        bool ok = text && j_get(text, len, "title", out, cap) && out[0];
        free(text);
        return ok;
    }
    for (int up = 0; up < 3; up++) {
        char *slash = strrchr(dir, '/');
        if (!slash || slash == dir) return false;
        *slash = 0;
        static const struct { const char *desc, *file_key, *title_key; } kDescs[] = {
            {"project.json", "file", "title"}, {"LivelyInfo.json", "FileName", "Title"}};
        for (size_t d = 0; d < sizeof kDescs / sizeof *kDescs; d++) {
            size_t len;
            join(probe, sizeof probe, dir, kDescs[d].desc);
            char *text = is_file(probe) ? json_file(probe, &len) : NULL;
            if (!text) continue;
            bool ok = j_get(text, len, kDescs[d].file_key, named, sizeof named) && safe_relative(named);
            if (ok) {
                ok = member(full, sizeof full, dir, named) && !strcmp(full, file) && j_get(text, len, kDescs[d].title_key, out, cap) && out[0];
            }
            free(text);
            if (ok) return true;
        }
    }
    return false;
}

/* As on Windows (web.c web_preview_image). */
bool import_preview(const char *file, char *out, size_t cap)
{
    static const char *const names[] = {"preview.jpg", "preview.png", "preview.gif", "thumbnail.jpg", "thumbnail.png"};
    char dir[PATH_LEN];
    const char *slash = strrchr(file, '/');
    if (!slash) return false;
    snprintf(dir, sizeof dir, "%.*s", (int)(slash - file), file);
    for (size_t i = 0; i < sizeof names / sizeof *names; i++) if (member(out, cap, dir, names[i])) return true;
    return false;
}

static bool digits(const char *s) { return *s && !s[strspn(s, "0123456789")]; }

/* "workshopid" in project.json, else the name of its folder, as Steam names them. */
bool import_workshop_id(const char *file, char *out, size_t cap)
{
    size_t len;
    char *text = json_file(file, &len);
    bool ok = text && j_get(text, len, "workshopid", out, cap) && digits(out);
    free(text);
    if (ok) return true;
    char dir[PATH_LEN];
    snprintf(dir, sizeof dir, "%s", file);
    char *slash = strrchr(dir, '/');
    if (slash) *slash = 0;
    char *name = strrchr(dir, '/');
    snprintf(out, cap, "%s", name ? name + 1 : "");
    if (digits(out) && strlen(out) > 6) return true;
    out[0] = 0;
    return false;
}

/* Adds this folder of a Steam library if it is there and new. */
static int in_library(const char *library, const char *folder, char (*out)[PATH_LEN], int n, int cap)
{
    struct stat a, b;
    if (n >= cap || library[0] != '/' || strlen(library) + strlen(folder) + 2 > PATH_LEN) return n;
    join(out[n], PATH_LEN, library, folder);
    if (stat(out[n], &a) || !S_ISDIR(a.st_mode)) return n;
    for (int i = 0; i < n; i++) if (!stat(out[i], &b) && a.st_dev == b.st_dev && a.st_ino == b.st_ino) return n; /* ~/.steam links to the same */
    return n + 1;
}

static int in_libraries(const char *folder, char (*out)[PATH_LEN], int cap)
{
    static const char *const steam[] = {".local/share/Steam", ".steam/steam", ".var/app/com.valvesoftware.Steam/.local/share/Steam",
                                        "snap/steam/common/.local/share/Steam"};
    const char *home = getenv("HOME");
    char root[PATH_LEN], file[PATH_LEN], word[PATH_LEN];
    int n = 0;
    for (size_t i = 0; home && i < sizeof steam / sizeof *steam; i++) {
        size_t len;
        join(root, sizeof root, home, steam[i]);
        n = in_library(root, folder, out, n, cap);
        /* Steam's own list of the folders it keeps games in: lines of
           "path"  "/mnt/games", with strings written as JSON writes them. */
        join(file, sizeof file, root, "steamapps/libraryfolders.vdf");
        char *text = json_file(file, &len);
        if (!text) continue;
        Json j = {text, text + len};
        bool path = false;
        while (j.p < j.end) {
            if (*j.p != '"') { j.p++; continue; }
            if (!j_string(&j, word, sizeof word)) break;
            if (path) n = in_library(word, folder, out, n, cap);
            path = !path && !strcmp(word, "path");
        }
        free(text);
    }
    return n;
}

int import_workshop_dirs(char (*out)[PATH_LEN], int cap) { return in_libraries("steamapps/workshop/content/431960", out, cap); }

bool import_engine_fonts(char (*out)[PATH_LEN]) { return in_libraries("steamapps/common/wallpaper_engine/assets/fonts", out, 1) > 0; }

bool import_workshop_dir(char *out, size_t cap)
{
    char dir[1][PATH_LEN];
    if (!import_workshop_dirs(dir, 1)) return false;
    snprintf(out, cap, "%s", dir[0]);
    return true;
}
