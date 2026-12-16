/* config.c - ~/.config/livewall/config.ini. Same sections and keys as the
 * Windows version, so the format is documented in one place. */
#include "lw.h"
#include "builtin_shaders.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <stdarg.h>
#include <time.h>
#include <sys/stat.h>
#include <sys/file.h>
#include <fcntl.h>
#include <unistd.h>
#include <math.h>

const Builtin g_builtins[] = {
    {"builtin:aurora",   "Aurora",    SRC_AURORA,   false},
    {"builtin:dunes",    "Dunes",     SRC_DUNES,    false},
    {"builtin:nightsky", "Night Sky", SRC_NIGHTSKY, false},
    {"builtin:ripples",  "Ripples",   SRC_RIPPLES,  true},
    {"builtin:glowgrid", "Glow Grid", SRC_GLOWGRID, true},
};
const int g_builtin_count = sizeof g_builtins / sizeof g_builtins[0];

float phase_at(double t)
{
    double cyc = t / PERIOD_S;
    cyc -= floor(cyc);
    return (float)(cyc * 6.283185307179586);
}

const char *config_dir(void)
{
    static char dir[PATH_LEN];
    if (!dir[0]) {
        const char *x = getenv("XDG_CONFIG_HOME"), *h = getenv("HOME");
        if (x && *x) snprintf(dir, sizeof dir, "%s/livewall", x);
        else snprintf(dir, sizeof dir, "%s/.config/livewall", h ? h : ".");
        char parent[PATH_LEN];
        snprintf(parent, sizeof parent, "%s", dir);
        char *slash = strrchr(parent, '/');
        if (slash) { *slash = 0; mkdir(parent, 0755); }
        mkdir(dir, 0755);
    }
    return dir;
}

void lw_log(const char *fmt, ...)
{
    char path[PATH_LEN + 16];
    snprintf(path, sizeof path, "%s/livewall.log", config_dir());
    FILE *f = fopen(path, "a");
    va_list ap;
    time_t t = time(NULL);
    char ts[32];
    strftime(ts, sizeof ts, "%Y-%m-%d %H:%M:%S", localtime(&t));
    if (f) {
        fprintf(f, "%s ", ts);
        va_start(ap, fmt); vfprintf(f, fmt, ap); va_end(ap);
        fputc('\n', f);
        fclose(f);
    }
    if (getenv("LIVEWALL_DEBUG")) {
        va_start(ap, fmt); vfprintf(stderr, fmt, ap); va_end(ap);
        fputc('\n', stderr);
    }
}

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

static void defaults(Config *c)
{
    memset(c, 0, sizeof *c);
    snprintf(c->current, sizeof c->current, "%s", g_builtins[0].id);
    c->fps = 30;
    c->resolution = 0;
    c->speed = 100;
    c->brightness = 100;
    c->fit = FIT_COVER;
    c->pause_covered = c->pause_battery = c->autostart = true;
    c->rot_every = 60;
    c->update_check = true;
}

static unsigned to_u(const char *v) { return (unsigned)strtoul(v, NULL, 10); }

/* Lines appN / nameN / N: the number after the prefix, or -1. */
static int key_index(const char *k, const char *prefix, int max)
{
    size_t n = strlen(prefix);
    if (strncmp(k, prefix, n) || !k[n]) return -1;
    char *end;
    long i = strtol(k + n, &end, 10);
    return *end || i < 0 || i >= max ? -1 : (int)i;
}

bool config_load(Config *c)
{
    char path[PATH_LEN + 16], line[PATH_LEN + 64], section[32] = "";
    snprintf(path, sizeof path, "%s/config.ini", config_dir());
    defaults(c);
    FILE *f = fopen(path, "r");
    if (!f) return false;
    while (fgets(line, sizeof line, f)) {
        char *s = line, *e;
        while (*s == ' ' || *s == '\t') s++;
        if (!strncmp(s, "\xEF\xBB\xBF", 3)) s += 3;
        for (e = s + strlen(s); e > s && (e[-1] == '\n' || e[-1] == '\r' || e[-1] == ' '); ) *--e = 0;
        if (*s == ';' || *s == '#' || !*s) continue;
        if (*s == '[') {
            snprintf(section, sizeof section, "%.*s", (int)strcspn(s + 1, "]"), s + 1);
            continue;
        }
        char *eq = strchr(s, '=');
        if (!eq) continue;
        *eq = 0;
        const char *k = s, *v = eq + 1;
        int n = atoi(v);
        if (!strcmp(section, "wallpaper")) {
            if (!strcmp(k, "current")) snprintf(c->current, sizeof c->current, "%s", v);
            else if (!strcmp(k, "fit")) c->fit = (Fit)clampi(n, 0, 2);
            else if (!strcmp(k, "speed")) c->speed = clampi(n, 10, 400);
            else if (!strcmp(k, "brightness")) c->brightness = clampi(n, 10, 100);
        } else if (!strcmp(section, "engine")) {
            if (!strcmp(k, "fps")) c->fps = clampi(n, 1, 240);
            else if (!strcmp(k, "resolution")) c->resolution = clampi(n, 0, 4);
            else if (!strcmp(k, "pause_when_covered")) c->pause_covered = n != 0;
            else if (!strcmp(k, "pause_on_battery")) c->pause_battery = n != 0;
            else if (!strcmp(k, "autostart")) c->autostart = n != 0;
        } else if (!strcmp(section, "lockscreen")) {
            if (!strcmp(k, "wallpaper")) snprintf(c->lock, sizeof c->lock, "%s", v);
        } else if (!strcmp(section, "library")) {
            if (!strncmp(k, "item", 4) && c->lib_count < LIB_MAX)
                snprintf(c->lib[c->lib_count++], PATH_LEN, "%s", v);
        } else if (!strcmp(section, "rotation")) {
            int i;
            if (!strcmp(k, "on")) c->rot_on = n != 0;
            else if (!strcmp(k, "every")) c->rot_every = clampi(n, 0, 60 * 24 * 7);
            else if (!strcmp(k, "shuffle")) c->rot_shuffle = n != 0;
            else if (!strcmp(k, "changed")) c->rot_changed = to_u(v);
            else if (!strcmp(k, "count")) c->rot_count = clampi(n, 0, ROT_MAX);
            else if ((i = key_index(k, "", ROT_MAX)) >= 0) snprintf(c->rot[i], PATH_LEN, "%s", v);
        } else if (!strcmp(section, "pause_apps")) {
            int i;
            if (!strcmp(k, "count")) c->app_count = clampi(n, 0, APP_MAX);
            else if ((i = key_index(k, "app", APP_MAX)) >= 0) snprintf(c->app[i], APP_NAME, "%s", v);
            else if ((i = key_index(k, "name", APP_MAX)) >= 0) snprintf(c->app_label[i], APP_NAME, "%s", v);
        } else if (!strcmp(section, "screens")) {
            int i;
            if (!strcmp(k, "count")) c->screen_count = clampi(n, 0, SCREEN_MAX);
            else if ((i = key_index(k, "id", SCREEN_MAX)) >= 0) snprintf(c->screen_id[i], SCREEN_ID, "%s", v);
            else if ((i = key_index(k, "wall", SCREEN_MAX)) >= 0) snprintf(c->screen_wall[i], PATH_LEN, "%s", v);
        } else if (!strcmp(section, "update")) {
            if (!strcmp(k, "check")) c->update_check = n != 0;
            else if (!strcmp(k, "checked")) c->update_checked = to_u(v);
            else if (!strcmp(k, "latest")) snprintf(c->update_latest, sizeof c->update_latest, "%s", v);
            else if (!strcmp(k, "told")) snprintf(c->update_told, sizeof c->update_told, "%s", v);
        }
    }
    fclose(f);
    /* Drop empty slots and repeats (as Windows does), so a hand-edited file still works. */
    int r = 0;
    for (int i = 0; i < c->rot_count; i++) {
        bool seen = false;
        for (int j = 0; j < r && !seen; j++) seen = !strcmp(c->rot[j], c->rot[i]);
        if (c->rot[i][0] && !seen) { if (r != i) memcpy(c->rot[r], c->rot[i], PATH_LEN); r++; }
    }
    c->rot_count = r;
    r = 0;
    for (int i = 0; i < c->app_count; i++)
        if (c->app[i][0]) {
            if (r != i) { memcpy(c->app[r], c->app[i], APP_NAME); memcpy(c->app_label[r], c->app_label[i], APP_NAME); }
            if (!c->app_label[r][0]) memcpy(c->app_label[r], c->app[r], APP_NAME); /* no name given: show the program */
            r++;
        }
    c->app_count = r;
    r = 0;
    for (int i = 0; i < c->screen_count; i++)
        if (c->screen_id[i][0] && c->screen_wall[i][0]) { /* drop empty ones and repeats */
            bool seen = false;
            for (int j = 0; j < r && !seen; j++) seen = !strcmp(c->screen_id[j], c->screen_id[i]);
            if (seen) continue;
            if (r != i) { memcpy(c->screen_id[r], c->screen_id[i], SCREEN_ID); memcpy(c->screen_wall[r], c->screen_wall[i], PATH_LEN); }
            r++;
        }
    c->screen_count = r;
    return true;
}

void config_save(const Config *c)
{
    char path[PATH_LEN + 16], tmp[PATH_LEN + 32];
    snprintf(path, sizeof path, "%s/config.ini", config_dir());
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE *f = fopen(tmp, "w");
    if (!f) return;
    fprintf(f, "[wallpaper]\ncurrent=%s\nfit=%d\nspeed=%d\nbrightness=%d\n\n",
            c->current, (int)c->fit, c->speed, c->brightness);
    fprintf(f, "[engine]\nfps=%d\nresolution=%d\npause_when_covered=%d\npause_on_battery=%d\nautostart=%d\n\n",
            c->fps, c->resolution, c->pause_covered, c->pause_battery, c->autostart);
    if (c->lock[0]) fprintf(f, "[lockscreen]\nwallpaper=%s\n\n", c->lock);
    fprintf(f, "[library]\ncount=%d\n", c->lib_count);
    for (int i = 0; i < c->lib_count; i++) fprintf(f, "item%d=%s\n", i, c->lib[i]);
    fprintf(f, "\n[rotation]\non=%d\nevery=%d\nshuffle=%d\nchanged=%u\ncount=%d\n",
            c->rot_on, c->rot_every, c->rot_shuffle, c->rot_changed, c->rot_count);
    for (int i = 0; i < c->rot_count; i++) fprintf(f, "%d=%s\n", i, c->rot[i]);
    fprintf(f, "\n[pause_apps]\ncount=%d\n", c->app_count);
    for (int i = 0; i < c->app_count; i++) fprintf(f, "app%d=%s\nname%d=%s\n", i, c->app[i], i, c->app_label[i]);
    fprintf(f, "\n[screens]\ncount=%d\n", c->screen_count);
    for (int i = 0; i < c->screen_count; i++) fprintf(f, "id%d=%s\nwall%d=%s\n", i, c->screen_id[i], i, c->screen_wall[i]);
    fprintf(f, "\n[update]\ncheck=%d\nchecked=%u\nlatest=%s\ntold=%s\n",
            c->update_check, c->update_checked, c->update_latest, c->update_told);
    fclose(f);
    rename(tmp, path); /* atomic: the engine never reads half a file */
}

int config_lock(void)
{
    char path[PATH_LEN + 16];
    snprintf(path, sizeof path, "%s/config.lock", config_dir());
    int fd = open(path, O_RDWR | O_CREAT | O_CLOEXEC, 0644);
    if (fd >= 0) flock(fd, LOCK_EX);
    return fd;
}

void config_unlock(int fd)
{
    if (fd >= 0) { flock(fd, LOCK_UN); close(fd); }
}

bool config_edit(ConfigEditFn fn, void *arg)
{
    int fd = config_lock(); /* held for a moment: load, change, save */
    static Config c;        /* big (the lists): not on the stack */
    config_load(&c);
    fn(&c, arg);
    config_save(&c);
    config_unlock(fd);
    return fd >= 0;
}

/* 11644473600 s from 1601-01-01 to 1970-01-01: the Windows version's units. */
unsigned config_minutes(void) { return (unsigned)(time(NULL) / 60 + 11644473600LL / 60); }
unsigned config_day(void) { return (unsigned)(time(NULL) / 86400 + 11644473600LL / 86400); }

const char *screen_wall_of(const Config *c, const char *id)
{
    if (!*id) return NULL;
    for (int i = 0; i < c->screen_count; i++)
        if (!strcmp(c->screen_id[i], id)) return c->screen_wall[i];
    return NULL;
}

int rot_index(const Config *c, const char *id)
{
    for (int i = 0; i < c->rot_count; i++)
        if (!strcmp(c->rot[i], id)) return i;
    return -1;
}

static bool rot_usable(const char *id)
{
    if (!strncmp(id, "builtin:", 8)) return builtin_find(id) != NULL;
    return access(id, R_OK) == 0;
}

/* The same rule as Windows (config.c rot_next): shuffled, any usable one but
   the current; in order, the first usable one after the current, wrapping
   round, or from the start if the current one isn't in the list. */
const char *rot_next(const Config *c)
{
    static uint64_t seed;
    int at = rot_index(c, c->current), n = 0;
    bool ok[ROT_MAX];
    for (int i = 0; i < c->rot_count; i++) {
        ok[i] = i != at && rot_usable(c->rot[i]);
        n += ok[i];
    }
    if (!n) return NULL;
    if (c->rot_shuffle) {
        if (!seed) {
            struct timespec ts;
            clock_gettime(CLOCK_MONOTONIC, &ts);
            seed = ((uint64_t)ts.tv_sec * 1000000007u + (uint64_t)ts.tv_nsec) | 1;
        }
        seed ^= seed << 13; seed ^= seed >> 7; seed ^= seed << 17; /* xorshift64 */
        int pick = (int)(seed % (uint64_t)n);
        for (int i = 0; i < c->rot_count; i++)
            if (ok[i] && !pick--) return c->rot[i];
    }
    for (int i = 1; i <= c->rot_count; i++) {
        int k = (at + i + c->rot_count) % c->rot_count;
        if (ok[k]) return c->rot[k];
    }
    return NULL;
}

/* "1.2.3" or "v1.2.3" -> 0x010203; anything else (a beta, four parts) is 0,
   like the Windows version's update_parse. */
unsigned version_parse(const char *s)
{
    unsigned part[3] = {0, 0, 0};
    int i = 0, digits = 0;
    if (*s == 'v' || *s == 'V') s++;
    for (;; s++) {
        if (*s >= '0' && *s <= '9') {
            part[i] = part[i] * 10 + (unsigned)(*s - '0');
            if (++digits > 3 || part[i] > 255) return 0;
        } else if (*s == '.' && digits && i < 2) {
            i++;
            digits = 0;
        } else break;
    }
    if (*s || i != 2 || !digits) return 0;
    return part[0] << 16 | part[1] << 8 | part[2];
}

/* This program's own path, to start copies of it. By its path, not
   /proc/self/exe: the process name comes from the file run, and "exe" would
   hide the copies from ps, pgrep and pkill. /proc/self/exe if the file was
   replaced while running. */
const char *self_exe(void)
{
    static char exe[PATH_LEN];
    ssize_t len = readlink("/proc/self/exe", exe, sizeof exe - 1);
    exe[len > 0 ? len : 0] = 0;
    if (len <= 0 || strstr(exe, " (deleted)") || access(exe, X_OK)) strcpy(exe, "/proc/self/exe");
    return exe;
}

bool on_path(const char *prog)
{
    char buf[PATH_LEN];
    for (const char *p = getenv("PATH"); p && *p; ) {
        size_t n = strcspn(p, ":");
        snprintf(buf, sizeof buf, "%.*s/%s", (int)n, p, prog);
        if (n && access(buf, X_OK) == 0) return true;
        p += n + (p[n] == ':');
    }
    return false;
}

static bool ends_with(const char *s, const char *ext)
{
    size_t a = strlen(s), b = strlen(ext);
    return a >= b && !strcasecmp(s + a - b, ext);
}

Kind kind_of(const char *id)
{
    if (!strncmp(id, "builtin:", 8)) return builtin_find(id) ? KIND_SHADER : KIND_UNKNOWN;
    if (ends_with(id, ".glsl") || ends_with(id, ".frag")) return KIND_CUSTOM_SHADER;
    if (ends_with(id, ".hlsl") || ends_with(id, ".fx")) return KIND_CUSTOM_SHADER; /* Windows' kind, through kHlslNames (gl.c) */
    return media_kind(id) != MEDIA_NONE ? KIND_MEDIA : KIND_UNKNOWN;
}

MediaKind media_kind(const char *path)
{
    static const struct { const char *ext; MediaKind kind; } kTypes[] = {
        {".mp4", MEDIA_VIDEO}, {".mkv", MEDIA_VIDEO}, {".webm", MEDIA_VIDEO}, {".mov", MEDIA_VIDEO},
        {".avi", MEDIA_VIDEO}, {".wmv", MEDIA_VIDEO}, {".m4v", MEDIA_VIDEO},
        {".gif", MEDIA_GIF},
        {".png", MEDIA_PICTURE}, {".jpg", MEDIA_PICTURE}, {".jpeg", MEDIA_PICTURE}, {".webp", MEDIA_PICTURE},
        {".bmp", MEDIA_PICTURE}, {".avif", MEDIA_PICTURE}, {".jxl", MEDIA_PICTURE},
    };
    for (size_t i = 0; i < sizeof kTypes / sizeof *kTypes; i++)
        if (ends_with(path, kTypes[i].ext)) return kTypes[i].kind;
    return MEDIA_NONE;
}

const Builtin *builtin_find(const char *id)
{
    for (int i = 0; i < g_builtin_count; i++)
        if (!strcmp(g_builtins[i].id, id)) return &g_builtins[i];
    return NULL;
}

bool lib_add(Config *c, const char *path)
{
    for (int i = 0; i < c->lib_count; i++)
        if (!strcmp(c->lib[i], path)) return true;
    if (c->lib_count >= LIB_MAX) return false;
    snprintf(c->lib[c->lib_count++], PATH_LEN, "%s", path);
    return true;
}
