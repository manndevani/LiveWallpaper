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
#include <dirent.h>
#include <sys/stat.h>
#include <sys/file.h>
#include <fcntl.h>
#include <unistd.h>
#include <math.h>

const Builtin g_builtins[] = {
    {"builtin:aurora",   "Aurora",    SRC_AURORA,   false, false},
    {"builtin:dunes",    "Dunes",     SRC_DUNES,    false, false},
    {"builtin:nightsky", "Night Sky", SRC_NIGHTSKY, false, false},
    {"builtin:wave",     "Wave",      SRC_WAVE,     false, false},
#ifndef __ANDROID__ /* not there: the app is declared to Google as having no health features (docs/PLAY_STORE.md) */
    {"builtin:halo",     "Halo",      SRC_HALO,     false, true},
#endif
    {"builtin:ripples",  "Ripples",   SRC_RIPPLES,  true,  false},
    {"builtin:glowgrid", "Glow Grid", SRC_GLOWGRID, true,  false},
};
const int g_builtin_count = sizeof g_builtins / sizeof g_builtins[0];

float phase_at(double t)
{
    double cyc = t / PERIOD_S;
    cyc -= floor(cyc);
    return (float)(cyc * 6.283185307179586);
}

float breath_at(double t, int rhythm)
{
    static const unsigned char kSeconds[BREATHS][4] = {{5, 0, 5, 0}, {4, 4, 4, 4}, {4, 7, 8, 0}}; /* in, hold, out, hold */
    const unsigned char *s = kSeconds[rhythm >= 0 && rhythm < BREATHS ? rhythm : BREATH_CALM];
    t = fmod(t, s[0] + s[1] + s[2] + s[3]);
    float x;
    if (t < s[0]) x = (float)t / s[0];
    else if (t < s[0] + s[1]) return 1.0f;
    else if (t < s[0] + s[1] + s[2]) x = 1.0f - (float)(t - s[0] - s[1]) / s[2];
    else return 0.0f;
    return x * x * (3.0f - 2.0f * x); /* no sudden start or stop */
}

bool user_dir(const char *env, const char *fallback, const char *sub, char *out, size_t cap)
{
    const char *x = getenv(env), *h = getenv("HOME");
    int n = x && *x ? snprintf(out, cap, "%s/%s", x, sub) : snprintf(out, cap, "%s/%s/%s", h ? h : ".", fallback, sub);
    if (n < 0 || (size_t)n >= cap) return false;
    for (char *p = out + 1; ; p++) /* each folder on the way that isn't there yet */
        if (*p == '/' || !*p) {
            char was = *p;
            *p = 0;
            mkdir(out, 0755);
            if (!(*p = was)) break;
        }
    return access(out, W_OK) == 0;
}

const char *config_dir(void)
{
    static char dir[PATH_LEN];
    if (!dir[0]) user_dir("XDG_CONFIG_HOME", ".config", "livewall", dir, sizeof dir);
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

/* The settings the lock screen can have of its own, by ShowKey. */
static const struct { const char *key; int lo, hi; } kShow[SHOW_KEYS] = {
    [SHOW_SPEED] = {"speed", 10, 400},
    [SHOW_BRIGHTNESS] = {"brightness", 10, 100},
    [SHOW_BREATH] = {"breathing", 0, BREATHS - 1},
    [SHOW_LOOK] = {"look", 0, LOOKS - 1},
};
const char *const g_looks[LOOKS] = {"studio", "dots", "letters", "pencil", "pixels"};

int look_named(const char *name)
{
    int i = LOOKS;
    while (i-- && strcasecmp(name, g_looks[i])) {}
    return i;
}

int show_clamp(ShowKey k, int v) { return clampi(v, kShow[k].lo, kShow[k].hi); }

int *config_show(Config *c, ShowKey k)
{
    return k == SHOW_SPEED ? &c->speed : k == SHOW_BRIGHTNESS ? &c->brightness : k == SHOW_LOOK ? &c->look : &c->breath;
}

void config_for_lock(Config *c)
{
    c->for_lock = true;
    for (int k = 0; k < SHOW_KEYS; k++)
        if (c->lock_show[k] != SHOW_SAME) *config_show(c, (ShowKey)k) = c->lock_show[k];
}

static int show_named(const char *key)
{
    int k = 0;
    while (k < SHOW_KEYS && strcmp(key, kShow[k].key)) k++;
    return k < SHOW_KEYS ? k : -1;
}

static void defaults(Config *c)
{
    memset(c, 0, sizeof *c);
    snprintf(c->current, sizeof c->current, "%s", g_builtins[0].id);
    c->fps = 60;
    c->resolution = 0;
    c->speed = 100;
    c->brightness = 100;
    for (int k = 0; k < SHOW_KEYS; k++) c->lock_show[k] = SHOW_SAME;
    c->fit = FIT_COVER;
    c->pause_covered = c->pause_battery = c->autostart = true;
    c->rot_every = 60;
    c->update_check = true;
    c->clock_size = 100;
    c->clock_x = c->clock_y = CLOCK_AUTO;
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
    size_t pages = 0;
    while (fgets(line, sizeof line, f)) {
        char *s = line, *e;
        while (*s == ' ' || *s == '\t') s++;
        if (!strncmp(s, "\xEF\xBB\xBF", 3)) s += 3;
        for (e = s + strlen(s); e > s && (e[-1] == '\n' || e[-1] == '\r' || e[-1] == ' '); ) *--e = 0;
        if (*s == ';' || *s == '#' || !*s) continue;
        if (*s == '[') {
            snprintf(section, sizeof section, "%.*s", (int)strcspn(s + 1, "]"), s + 1);
            if (strncmp(section, "page.", 5) && strncmp(section, "model.", 6)) continue;
        }
        if (!strncmp(section, "page.", 5) || !strncmp(section, "model.", 6)) { /* pages' and 3D models' own settings, kept as they are written (page_next, model_words) */
            size_t n = strlen(s);
            if (pages + n + 2 < sizeof c->pages) {
                memcpy(c->pages + pages, s, n);
                pages += n;
                c->pages[pages++] = '\n';
                c->pages[pages] = 0;
            }
            continue;
        }
        char *eq = strchr(s, '=');
        if (!eq) continue;
        *eq = 0;
        const char *k = s, *v = eq + 1;
        int n = atoi(v);
        int show = show_named(k);
        if (show == SHOW_LOOK) n = look_named(v);
        if (!strcmp(section, "wallpaper")) {
            if (!strcmp(k, "current")) snprintf(c->current, sizeof c->current, "%s", v);
            else if (!strcmp(k, "fit")) c->fit = (Fit)clampi(n, 0, 2);
            else if (show >= 0 && show != SHOW_LOOK) *config_show(c, (ShowKey)show) = show_clamp((ShowKey)show, n);
            else if (!strcmp(k, "sound")) c->own_sound = n != 0;
        } else if (!strcmp(section, "model")) {
            if (show == SHOW_LOOK) c->look = show_clamp(SHOW_LOOK, n);
        } else if (!strcmp(section, "engine")) {
            if (!strcmp(k, "fps")) c->fps = clampi(n, FPS_SCREEN, 240);
            else if (!strcmp(k, "resolution")) c->resolution = clampi(n, 0, 4);
            else if (!strcmp(k, "pause_when_covered")) c->pause_covered = n != 0;
            else if (!strcmp(k, "pause_on_battery")) c->pause_battery = n != 0;
            else if (!strcmp(k, "autostart")) c->autostart = n != 0;
        } else if (!strcmp(section, "lockscreen")) {
            if (!strcmp(k, "wallpaper")) snprintf(c->lock, sizeof c->lock, "%s", v);
            else if (show >= 0) c->lock_show[show] = show_clamp((ShowKey)show, n);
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
        } else if (!strcmp(section, "clock")) {
            if (!strcmp(k, "style")) c->clock = clampi(n, 0, CLOCK_STYLES - 1);
            else if (!strcmp(k, "size")) c->clock_size = clampi(n, CLOCK_SIZE_MIN, CLOCK_SIZE_MAX);
            else if (!strcmp(k, "x")) c->clock_x = clampi(n, 0, CLOCK_AUTO);
            else if (!strcmp(k, "y")) c->clock_y = clampi(n, 0, CLOCK_AUTO);
            else if (!strcmp(k, "screen")) snprintf(c->clock_screen, sizeof c->clock_screen, "%s", v);
        } else if (!strcmp(section, "web")) {
            if (!strcmp(k, "internet")) c->web_internet = n != 0;
        } else if (!strcmp(section, "scene")) {
            if (!strcmp(k, "ultra")) c->scene_ultra = n != 0;
            else if (!strcmp(k, "sound")) c->scene_sound = n != 0;
            else if (!strcmp(k, "media")) c->scene_media = n != 0;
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
    fprintf(f, "[wallpaper]\ncurrent=%s\nfit=%d\nspeed=%d\nbrightness=%d\nbreathing=%d\nsound=%d\n\n",
            c->current, (int)c->fit, c->speed, c->brightness, c->breath, c->own_sound);
    fprintf(f, "[engine]\nfps=%d\nresolution=%d\npause_when_covered=%d\npause_on_battery=%d\nautostart=%d\n\n",
            c->fps, c->resolution, c->pause_covered, c->pause_battery, c->autostart);
    fprintf(f, "[lockscreen]\n"); /* only what is its own: the rest goes with the desktop */
    if (c->lock[0]) fprintf(f, "wallpaper=%s\n", c->lock);
    for (int k = 0; k < SHOW_KEYS; k++)
        if (c->lock_show[k] != SHOW_SAME && k == SHOW_LOOK) fprintf(f, "look=%s\n", g_looks[c->lock_show[k]]);
        else if (c->lock_show[k] != SHOW_SAME) fprintf(f, "%s=%d\n", kShow[k].key, c->lock_show[k]);
    fputc('\n', f);
    fprintf(f, "[library]\ncount=%d\n", c->lib_count);
    for (int i = 0; i < c->lib_count; i++) fprintf(f, "item%d=%s\n", i, c->lib[i]);
    fprintf(f, "\n[rotation]\non=%d\nevery=%d\nshuffle=%d\nchanged=%u\ncount=%d\n",
            c->rot_on, c->rot_every, c->rot_shuffle, c->rot_changed, c->rot_count);
    for (int i = 0; i < c->rot_count; i++) fprintf(f, "%d=%s\n", i, c->rot[i]);
    fprintf(f, "\n[pause_apps]\ncount=%d\n", c->app_count);
    for (int i = 0; i < c->app_count; i++) fprintf(f, "app%d=%s\nname%d=%s\n", i, c->app[i], i, c->app_label[i]);
    fprintf(f, "\n[screens]\ncount=%d\n", c->screen_count);
    for (int i = 0; i < c->screen_count; i++) fprintf(f, "id%d=%s\nwall%d=%s\n", i, c->screen_id[i], i, c->screen_wall[i]);
    fprintf(f, "\n[clock]\nstyle=%d\nsize=%d\nx=%d\ny=%d\nscreen=%s\n", c->clock, c->clock_size, c->clock_x, c->clock_y, c->clock_screen);
    fprintf(f, "\n[update]\ncheck=%d\nchecked=%u\nlatest=%s\ntold=%s\n",
            c->update_check, c->update_checked, c->update_latest, c->update_told);
    fprintf(f, "\n[web]\ninternet=%d\n\n[scene]\nultra=%d\nsound=%d\nmedia=%d\n", c->web_internet, c->scene_ultra, c->scene_sound, c->scene_media);
    if (c->look) fprintf(f, "\n[model]\nlook=%s\n", g_looks[c->look]);
    if (c->pages[0]) fprintf(f, "\n%s", c->pages);
    fclose(f);
    rename(tmp, path); /* atomic: the engine never reads half a file */
}

/* ---- pages' own settings: [page.<hash of its path>], as on Windows (props.h), and 3D models': [model.<hash>] (pose.h) ---- */

static void page_head(const char *page, char *out, size_t cap)
{
    unsigned h = 2166136261u; /* FNV-1a */
    for (const unsigned char *p = (const unsigned char *)page; *p; p++) h = (h ^ *p) * 16777619u;
    snprintf(out, cap, "[%s.%08x]\n", kind_of(page) == KIND_MODEL ? "model" : "page", h);
}

/* The page's section in c->pages, after its [page.…] line, and its end. */
static char *page_section(const Config *c, const char *page, char **end)
{
    char head[32];
    page_head(page, head, sizeof head);
    char *s = strstr((char *)c->pages, head);
    if (!s) return NULL;
    s += strlen(head);
    char *e = strstr(s, "\n["); /* the next one's: a line of a section never starts with one */
    *end = e ? e + 1 : s + strlen(s);
    return s[0] == '[' ? (*end = s) : s; /* an empty section */
}

/* The next value picked for the page: "key" and its JSON. *at: 0 to start. */
bool page_next(const Config *c, const char *page, size_t *at, char *key, size_t kcap, char *lit, size_t lcap)
{
    char *end, *s = page_section(c, page, &end);
    if (!s) return false;
    if (*at) s = (char *)c->pages + *at;
    while (s < end) {
        char *nl = memchr(s, '\n', (size_t)(end - s)), *next = nl ? nl + 1 : end;
        char *eq = memchr(s, '=', (size_t)(next - s));
        *at = (size_t)(next - c->pages);
        if (!strncmp(s, "p.", 2) && eq && eq[1] == 'v') {
            snprintf(key, kcap, "%.*s", (int)(eq - s - 2), s + 2);
            snprintf(lit, lcap, "%.*s", (int)((nl ? nl : end) - eq - 2), eq + 2);
            return true;
        }
        s = next;
    }
    return false;
}

/* Keeps the value (JSON) for key, forgets it (lit NULL), or forgets them all
   (key NULL). False if there is no room. */
bool page_put(Config *c, const char *page, const char *key, const char *lit)
{
    char *end, *s = page_section(c, page, &end), head[32], line[PATH_LEN];
    size_t len = strlen(c->pages);
    page_head(page, head, sizeof head);
    if (!key) {
        if (s) { s -= strlen(head); memmove(s, end, strlen(end) + 1); }
        return true;
    }
    if (!s) {
        if (!lit) return true;
        int n = snprintf(c->pages + len, sizeof c->pages - len, "%spath=%s\n", head, page);
        if (n < 0 || (size_t)n >= sizeof c->pages - len) { c->pages[len] = 0; return false; }
        s = page_section(c, page, &end);
        len += (size_t)n;
    }
    bool model = kind_of(page) == KIND_MODEL;
    size_t k = (size_t)snprintf(line, sizeof line, model ? "%s=" : "p.%s=", key);
    if (k >= sizeof line) return false;
    for (char *p = s; p < end; ) { /* the old one goes */
        char *nl = memchr(p, '\n', (size_t)(end - p)), *next = nl ? nl + 1 : end;
        if (!strncmp(p, line, k)) { memmove(p, next, strlen(next) + 1); end -= next - p; len -= (size_t)(next - p); continue; }
        p = next;
    }
    if (!lit) return true;
    int n = snprintf(line + k, sizeof line - k, model ? "%s\n" : "v%s\n", lit);
    if (n < 0 || k + (size_t)n >= sizeof line || len + k + (size_t)n + 1 >= sizeof c->pages) return false;
    memmove(end + k + n, end, strlen(end) + 1);
    memcpy(end, line, k + (size_t)n);
    return true;
}

void model_words(const Config *c, const char *path, bool lock, char *out, size_t cap)
{
    char *end, *from = page_section(c, path, &end);
    size_t n = 0;
    out[0] = 0;
    for (int own = lock; from && own >= 0; own--) /* the lock screen's own first; the desktop's where it has none */
        for (char *s = from; s < end; ) {
            bool locks = !strncmp(s, "lock.", 5);
            size_t len = strcspn(s, "\n"), at = locks ? 5 : 0, k = strcspn(s + at, "=\n") + 1;
            bool take = len > at + k && locks == (own != 0) && strncmp(s, "path=", 5);
            for (const char *p = out; take && *p; p += strcspn(p, ","), p += *p == ',') take = strncmp(p, s + at, k) != 0;
            if (take && n + len - at + 2 < cap) n += (size_t)snprintf(out + n, cap - n, "%s%.*s", n ? "," : "", (int)(len - at), s + at);
            s += len + (s[len] == '\n');
        }
}

bool model_lock_own(const Config *c, const char *path)
{
    char *end, *s = page_section(c, path, &end);
    for (; s && s < end; s += strcspn(s, "\n") + 1) if (!strncmp(s, "lock.", 5)) return true;
    return false;
}

void model_forget(Config *c, const char *path, bool lock)
{
    char *end, *s = page_section(c, path, &end);
    while (s && s < end) {
        char *nl = memchr(s, '\n', (size_t)(end - s)), *next = nl ? nl + 1 : end;
        if (!strncmp(s, "path=", 5) || !strncmp(s, "lock.", 5) != lock) { s = next; continue; }
        memmove(s, next, strlen(next) + 1);
        end -= next - s;
    }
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

static void screen_drop(Config *c, int at)
{
    size_t rest = (size_t)(c->screen_count - at - 1);
    memmove(c->screen_id[at], c->screen_id[at + 1], rest * SCREEN_ID);
    memmove(c->screen_wall[at], c->screen_wall[at + 1], rest * PATH_LEN);
    c->screen_count--;
}

bool screen_put(Config *c, const char *screen, const char *id, char ids[][SCREEN_ID], int n)
{
    int at = -1;
    for (int i = 0; i < c->screen_count; i++) if (!strcmp(c->screen_id[i], screen)) at = i;
    if (!id) {
        if (at >= 0) screen_drop(c, at);
        return true;
    }
    if (at < 0) {
        if (c->screen_count >= SCREEN_MAX) return false;
        at = c->screen_count++;
        snprintf(c->screen_id[at], SCREEN_ID, "%s", screen);
    }
    snprintf(c->screen_wall[at], PATH_LEN, "%s", id);
    /* As on Windows: if every screen now has its own, the first one's becomes
       the main wallpaper, so the engine always has something to show. */
    for (int k = 0; k < n; k++) if (!screen_wall_of(c, ids[k])) return true;
    for (int i = 0; n > 0 && i < c->screen_count; i++)
        if (!strcmp(c->screen_id[i], ids[0])) {
            memmove(c->current, c->screen_wall[i], strlen(c->screen_wall[i]) + 1); /* same struct: no snprintf */
            screen_drop(c, i);
            break;
        }
    return true;
}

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
    if (strstr(id, "://")) return true; /* Android's name for a file of the user's: only opening it tells */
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

typedef struct {
    const char *showing;
    char *next;
    size_t cap;
    bool done;
} RotStep;

/* Under the config lock: if the user hasn't just picked one, move on. */
static void rot_step(Config *c, void *arg)
{
    RotStep *r = arg;
    const char *n = strcmp(c->current, r->showing) ? NULL : rot_next(c);
    c->rot_changed = config_minutes(); /* also when nothing could be picked: try again after a full wait */
    r->done = n != NULL;
    if (n) {
        snprintf(r->next, r->cap, "%s", n);
        memmove(c->current, n, strlen(n) + 1); /* n is one of c->rot: same struct, so no snprintf */
    }
}

bool rot_advance(const char *showing, char *next, size_t cap)
{
    RotStep r = {.showing = showing, .next = next, .cap = cap};
    config_edit(rot_step, &r);
    return r.done;
}

static void rot_touch(Config *c, void *arg) { c->rot_changed = *(unsigned *)arg; }
unsigned rot_restart(void)
{
    unsigned now = config_minutes();
    config_edit(rot_touch, &now);
    return now;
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

/* The file rel ("sub/Clip.mp4") under root, in out. Wallpapers are made on
   Windows, where capitals in names don't matter, so a name that isn't there
   as written is looked for in any case. */
bool path_any_case(const char *root, const char *rel, char *out, size_t cap)
{
    size_t n = (size_t)snprintf(out, cap, "%s/%s", root, rel);
    if (n >= cap) return false;
    if (!access(out, F_OK)) return true;
    n = (size_t)snprintf(out, cap, "%s", root);
    while (*rel) {
        while (*rel == '/') rel++;
        size_t len = strcspn(rel, "/");
        if (!len) break;
        if (n + len + 2 >= cap) return false;
        snprintf(out + n, cap - n, "/%.*s", (int)len, rel);
        if (access(out, F_OK)) {
            out[n] = 0;
            DIR *d = opendir(out);
            struct dirent *e;
            bool found = false;
            while (d && !found && (e = readdir(d)))
                if (strlen(e->d_name) == len && !strncasecmp(e->d_name, rel, len)) {
                    snprintf(out + n, cap - n, "/%s", e->d_name);
                    found = true;
                }
            if (d) closedir(d);
            if (!found) return false;
        }
        n += len + 1;
        rel += len;
    }
    return true;
}

Kind kind_of(const char *id)
{
    if (!strncmp(id, "builtin:", 8)) return builtin_find(id) ? KIND_SHADER : KIND_UNKNOWN;
    if (ends_with(id, ".glsl") || ends_with(id, ".frag")) return KIND_CUSTOM_SHADER;
    if (ends_with(id, ".hlsl") || ends_with(id, ".fx")) return KIND_CUSTOM_SHADER; /* Windows' kind, through kHlslNames (gl.c) */
    if (ends_with(id, ".html") || ends_with(id, ".htm")) return KIND_WEB;
#ifndef __ANDROID__ /* not there yet */
    if (ends_with(id, ".glb")) return KIND_MODEL;
#endif
    const char *name = strrchr(id, '/');
    if (!strcasecmp(name ? name + 1 : id, "project.json")) return KIND_SCENE;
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

bool breathes(const char *id)
{
    const Builtin *b = builtin_find(id);
    return b && b->breathes;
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
