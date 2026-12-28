/* scene.c - a Steam scene, played by the scene player in C in a sandboxed
 * helper program, livewall-scene (scenehelp.c): the Linux twin of Windows'
 * src_scene.c.
 *
 * This side opens the scene's files, starts a helper with them for each size of
 * screen (so each is sharp and framed for itself; screens of one size share),
 * and every tick shows the frames asked for a tick ago and asks for the next,
 * so nobody waits and the scene keeps to the frame cap and the pauses.
 *
 * What of a scene can't be shown is left out, and the log says so. One whose
 * helper crashes or hangs is opened once more, then given up.
 *
 * The helper has no files of its own: this side finds the fonts it asks for, and
 * keeps what the scene's scripts want to find again the next time. */
#include "lw.h"
#include "frames.h"
#include "playing.h"
#include "sound.h"
#include <dirent.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <math.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define PROGRAM "livewall-scene"
#define MODEL_PROGRAM "livewall-model"
#define SONG_PROGRAM "livewall-playing"
#define KEPT_MOST (32 << 20) /* compiled shaders kept for one scene: the most taken from a helper */
#define KEPT_FILES 80        /* shaders and answers together; the oldest go */
#define UNUSED_S 5.0         /* a size no screen has any more: a screen that wakes up finds its scene still there */
#define LISTEN_S 1.0         /* no frame asked for this long: nobody sees it, so nothing listens */
#define STORE_S 5.0          /* what scripts keep is written at most this often */
#define CLICK_S 0.1          /* a press lasts at least this long for the scene, or one between two frames would be missed */
#define FIND_S 10            /* looking for a font may take this long */
#ifndef STUCK_S
#define STUCK_S 60.0         /* no sign of life for so long: it counts as failed */
#endif
#define TRIES 2              /* a scene that fails is opened this often */
#define TRIES_S 600.0        /* unless the time before was longer ago */

typedef struct {
    Frames f;
    int w, h;                /* 0: not in use */
    int asked, got;          /* the last frame asked for */
    int same;                /* the last one that would have been no other than the one before (a 3D model) */
    bool done;               /* a 3D model that stands still: its picture is here, and its program has ended */
    bool ready, kept, hears, asks, redraw; /* redraw: something but the time changed, so a paused scene is drawn again too */
    float x, y;              /* the mouse, as a part of the screen */
    double clicked, up;      /* when its button was last pressed on the desktop there, and until when it counts as down */
    bool press, held;        /* the helper hasn't heard of that yet; it is still down */
    int by;                  /* on that screen */
    unsigned fonts;          /* the ones it has asked for, as bits */
    double used, looked, waited; /* waited: seconds without a sign of life */
    int seen;                /* the last frame it had drawn then */
} Copy;

static struct Scene {
    Copy copy[SCREEN_MAX];
    char path[PATH_LEN], pkg[PATH_LEN], *settings;
    bool model, early;       /* a 3D model, not a scene; it is shown while its room is still grainy */
    char words[MODEL_WORDS]; /* how it is set up */
    int look, speed, smaller;
    bool open, ultra, media, aloud, shown, listening, deaf, again;
    bool shot;               /* for one picture: what its scripts keep isn't written */
    char *stored;            /* what its scripts keep (JSON), or NULL */
    size_t stored_n;
    bool stored_new;         /* not written yet */
    double stored_at;        /* when it was last written */
    bool failed;
    double asked;            /* when a frame was last asked for */
    float heard[SPECTRUM_VALUES];
    Frames song;             /* the program that tells what another app plays */
    int news[NOW_KINDS];     /* the last it said of each kind, for a copy that starts later; 0: nothing */
    bool watching, blind;    /* blind: it can't be told */
} S, ahead;                  /* ahead: made ready while another wallpaper plays; scene_swap puts it in S's place to be worked on */

static struct { char path[PATH_LEN]; double at; int n; } bad; /* the scene that failed last, when, and how often in a row */

static double now_s(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec * 1e-9;
}

/* ---- what is kept: ~/.cache/livewall/scenes ------------------------------- */

static uint64_t hash(uint64_t h, const char *p, size_t n)
{
    while (n--) h = (h ^ (uint8_t)*p++) * 1099511628211ull;
    return h;
}

#define HASH0 14695981039346656037ull

static bool kept_dir(char *out, size_t cap) { return user_dir("XDG_CACHE_HOME", ".cache", "livewall/scenes", out, cap); }

static bool kept_file(const char *path, const char *kind, char *out, size_t cap)
{
    char dir[PATH_LEN];
    return kept_dir(dir, sizeof dir) &&
           (size_t)snprintf(out, cap, "%s/%016llx.%s", dir, (unsigned long long)hash(HASH0, path, strlen(path)), kind) < cap;
}

/* Written whole or not at all: a screen's own copy of livewall may write the same one. */
static bool write_whole(const char *file, const void *p, size_t n)
{
    char part[PATH_LEN + 96];
    snprintf(part, sizeof part, "%s.%d", file, (int)getpid());
    int fd = open(part, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (fd < 0) return false;
    bool ok = write(fd, p, n) == (ssize_t)n;
    ok = !close(fd) && ok && !rename(part, file);
    if (!ok) unlink(part);
    return ok;
}

static void keep(const char *path, const char *kind, const void *p, size_t n)
{
    char file[PATH_LEN + 64], dir[PATH_LEN], old[PATH_LEN + 300] = "", one[PATH_LEN + 300];
    if (!kept_file(path, kind, file, sizeof file) || !write_whole(file, p, n)) return;
    DIR *d = kept_dir(dir, sizeof dir) ? opendir(dir) : NULL;
    struct stat st;
    time_t first = 0;
    int count = 0;
    for (struct dirent *e; d && (e = readdir(d)); ) {
        snprintf(one, sizeof one, "%s/%s", dir, e->d_name);
        if (e->d_name[0] == '.' || stat(one, &st)) continue;
        if (!count++ || st.st_mtime < first) { first = st.st_mtime; memcpy(old, one, sizeof old); }
    }
    if (d) closedir(d);
    if (count > KEPT_FILES) unlink(old);
}

/* A file as text to free(), with a 0 after it; NULL when it is empty, larger than that, or no plain file. */
static char *taken(int fd, size_t most, size_t *n)
{
    struct stat st;
    char *p = !fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_size > 0 && (uint64_t)st.st_size <= most ? malloc((size_t)st.st_size + 1) : NULL;
    if (p && pread(fd, p, (size_t)st.st_size, 0) != st.st_size) { free(p); p = NULL; }
    if (p) { *n = (size_t)st.st_size; p[*n] = 0; }
    return p;
}

/* ---- what a scene's scripts keep: ~/.local/share/livewall/scenes ------------- */

static bool stored_file(char *out, size_t cap)
{
    char dir[PATH_LEN];
    return user_dir("XDG_DATA_HOME", ".local/share", "livewall/scenes", dir, sizeof dir) &&
           (size_t)snprintf(out, cap, "%s/%016llx.json", dir, (unsigned long long)hash(HASH0, S.path, strlen(S.path))) < cap;
}

static void stored_read(void)
{
    char file[PATH_LEN + 64];
    int fd = stored_file(file, sizeof file) ? open(file, O_RDONLY | O_CLOEXEC | O_NONBLOCK) : -1;
    if (fd < 0) return;
    S.stored = taken(fd, STORED_MOST, &S.stored_n);
    close(fd);
}

static void stored_write(bool now)
{
    char file[PATH_LEN + 64];
    if (!S.stored_new || S.shot || (!now && now_s() - S.stored_at < STORE_S)) return;
    if (!stored_file(file, sizeof file) || !write_whole(file, S.stored, S.stored_n)) lw_log("scene: what its scripts keep can't be written");
    S.stored_new = false;
    S.stored_at = now_s();
}

/* From a helper that may have been taken over: only its length is trusted, once checked, and it is only ever given back. */
static void stored_take(int fd)
{
    size_t n = 0;
    char *p = taken(fd, STORED_MOST, &n);
    if (!p || memchr(p, 0, n) || (S.stored && n == S.stored_n && !memcmp(p, S.stored, n))) { free(p); return; }
    free(S.stored);
    S.stored = p;
    S.stored_n = n;
    S.stored_new = true;
}

/* The scene's package: the one .pkg beside its project.json. */
static bool package_of(const char *path, char *out, size_t cap)
{
    char dir[PATH_LEN];
    snprintf(dir, sizeof dir, "%s", path);
    char *slash = strrchr(dir, '/');
    if (!slash) return false;
    *slash = 0;
    DIR *d = opendir(dir);
    bool found = false;
    for (struct dirent *e; d && !found && (e = readdir(d)); ) {
        size_t n = strlen(e->d_name);
        found = n > 4 && !strcasecmp(e->d_name + n - 4, ".pkg") && (size_t)snprintf(out, cap, "%s/%s", dir, e->d_name) < cap;
    }
    if (d) closedir(d);
    return found;
}

/* ---- the helpers ------------------------------------------------------------- */

static int text_file(const char *s) /* a text as a file in memory, for a helper to read */
{
    int fd = memfd_create("livewall-settings", MFD_CLOEXEC);
    size_t n = strlen(s);
    if (fd >= 0 && write(fd, s, n) != (ssize_t)n) { close(fd); fd = -1; }
    return fd;
}

/* A file inside the scene's folder, and a plain one: a scene could come with a link to something else. */
static int own_file(const char *path)
{
    char dir[PATH_MAX], real[PATH_MAX];
    struct stat st;
    snprintf(dir, sizeof dir, "%s", S.path);
    char *slash = strrchr(dir, '/');
    if (slash) *slash = 0;
    char *root = realpath(dir, NULL);
    size_t n = root ? strlen(root) : 0;
    bool ok = root && realpath(path, real) && !strncmp(real, root, n) && real[n] == '/';
    free(root);
    int fd = ok ? open(real, O_RDONLY | O_CLOEXEC | O_NONBLOCK) : -1;
    if (fd >= 0 && (fstat(fd, &st) || !S_ISREG(st.st_mode))) { close(fd); fd = -1; }
    return fd;
}

/* ---- fonts ---- */

/* The fonts scenes name by Windows' files, and what to look for (as serve_font in web.c); with a language, for letters
   a text's own font hasn't (font_with, src/native/text.c): one that has that language's. */
static const char *const kFonts[][3] = {
    {"arial.ttf", "Arial"}, {"calibri.ttf", "Calibri"}, {"cambria.ttc", "Cambria"}, {"comic.ttf", "Comic Sans MS"},
    {"consola.ttf", "Consolas"}, {"cour.ttf", "Courier New"}, {"framd.ttf", "Franklin Gothic Medium"},
    {"micross.ttf", "Microsoft Sans Serif"}, {"segoeui.ttf", "Segoe UI"}, {"verdana.ttf", "Verdana"},
    {"seguiemj.ttf", "Segoe UI Emoji", "und-zsye"}, {"seguisym.ttf", "Segoe UI Symbol", "und-zsym"},
    {"msyh.ttc", "Microsoft YaHei", "zh-cn"}, {"malgun.ttf", "Malgun Gothic", "ko"},
};
enum { FONTS = sizeof kFonts / sizeof *kFonts };

static int font_at(const char *name)
{
    for (int i = 0; i < FONTS; i++) if (!strcmp(name, kFonts[i][0])) return i;
    return -1;
}

/* The installed font closest to that one, opened; -1: none. Fontconfig is loaded only here, in a program that ends
   right after (as Pango is, clocktext.c), so livewall doesn't need it. */
static int font_open(const char *family, const char *lang)
{
    enum { MATCH_PATTERN = 0, MATCH = 0 }; /* FcMatchPattern, FcResultMatch */
    void *(*create)(void), *(*match)(void *, void *, int *);
    int (*add_text)(void *, const char *, const unsigned char *), (*add_yes)(void *, const char *, int);
    int (*substitute)(void *, void *, int), (*text)(const void *, const char *, int, unsigned char **);
    void (*defaults)(void *);
    const struct { const char *name; void *at; } fn[] = {
        {"FcPatternCreate", &create}, {"FcFontMatch", &match}, {"FcPatternAddString", &add_text}, {"FcPatternAddBool", &add_yes},
        {"FcConfigSubstitute", &substitute}, {"FcPatternGetString", &text}, {"FcDefaultSubstitute", &defaults},
    };
    void *lib = dlopen("libfontconfig.so.1", RTLD_NOW | RTLD_LOCAL), *want, *got;
    unsigned char *file = NULL;
    struct stat st;
    int said = 0, fd = -1;
    for (size_t i = 0; i < sizeof fn / sizeof *fn; i++) {
        void *f = lib ? dlsym(lib, fn[i].name) : NULL;
        if (!f) { lw_log("scene: its text needs Fontconfig (libfontconfig), which isn't installed"); return -1; }
        memcpy(fn[i].at, &f, sizeof f);
    }
    if (!(want = create())) return -1;
    add_text(want, "family", (const unsigned char *)family);
    if (lang) add_text(want, "lang", (const unsigned char *)lang);
    add_yes(want, "scalable", 1);
    substitute(NULL, want, MATCH_PATTERN);
    defaults(want);
    got = match(NULL, want, &said);
    if (got && text(got, "file", 0, &file) == MATCH) fd = open((const char *)file, O_RDONLY | O_CLOEXEC | O_NONBLOCK);
    if (fd >= 0 && (fstat(fd, &st) || !S_ISREG(st.st_mode))) { close(fd); fd = -1; }
    return fd;
}

/* livewall -scene-font <file>: finds it and hands it to the scene helper at the other end of HELPER_SOCK. */
int scene_font_run(int argc, char **argv)
{
    int i = argc > 2 ? font_at(argv[2]) : -1;
    if (i < 0) return 2;
    alarm(FIND_S); /* the helper doesn't wait longer either */
    int fd = font_open(kFonts[i][1], kFonts[i][2]);
    Frames to = {.sock = HELPER_SOCK};
    DecMsg m = {.type = SCN_FONT};
    snprintf(m.text, sizeof m.text, "%s", kFonts[i][0]);
    return frames_send(&to, &m, NULL, 0, &fd, fd >= 0 ? 1 : 0) ? 0 : 1;
}

/* A helper asks for a font. A short-lived copy of livewall looks for it and answers, so the engine neither waits for
   Fontconfig nor holds it. Only the fonts above, each once: a helper that was taken over gets nothing else. */
static void font_find(Copy *c, const char *name)
{
    int i = font_at(name);
    if (i < 0 || (c->fonts >> i & 1)) {
        DecMsg none = {.type = SCN_FONT};
        snprintf(none.text, sizeof none.text, "%s", name);
        frames_send(&c->f, &none, NULL, 0, NULL, 0);
        return;
    }
    c->fonts |= 1u << i;
    const char *exe = self_exe();
    pid_t pid = fork();
    if (pid == 0) {
        if (fork() != 0) _exit(0); /* so nobody has to wait for the one that looks */
        int sock = fcntl(c->f.sock, F_DUPFD, 10);
        dup2(sock, HELPER_SOCK);
        close(HELPER_FILE);
        syscall(SYS_close_range, HELPER_SOCK + 1, ~0U, 0);
        sigset_t none;
        sigemptyset(&none);
        sigprocmask(SIG_SETMASK, &none, NULL);
        execl(exe, "livewall", "-scene-font", kFonts[i][0], (char *)NULL);
        _exit(127);
    }
    while (pid > 0 && waitpid(pid, NULL, 0) < 0 && errno == EINTR) {}
}

static const char *what(void) { return S.model ? "model" : "scene"; } /* for the log */

/* The 3D model's file, and only a plain one. */
static int model_file(void)
{
    struct stat st;
    int fd = open(S.path, O_RDONLY | O_CLOEXEC | O_NONBLOCK);
    if (fd >= 0 && (fstat(fd, &st) || !S_ISREG(st.st_mode))) { close(fd); fd = -1; }
    return fd;
}

static bool model_start(Copy *c)
{
    char prog[PATH_LEN + 32];
    int file = model_file();
    DecMsg open = {.type = MDL_OPEN, .value = S.look, .count = S.speed, .planes = S.smaller, .index = S.early ? MDL_EARLY : 0, .w = c->w, .h = c->h}, size = {.type = DEC_SIZE, .w = c->w, .h = c->h};
    memcpy(open.text, S.words, sizeof S.words);
    snprintf(prog, sizeof prog, "%s", sibling(MODEL_PROGRAM));
    char *argv[] = {prog, LW_VERSION, NULL};
    bool ok = file >= 0 && frames_start(&c->f, "model helper", argv, file) && frames_send(&c->f, &open, NULL, 0, NULL, 0) &&
              frames_send(&c->f, &size, NULL, 0, NULL, 0);
    if (file >= 0) close(file);
    else lw_log("model: %s can't be opened", S.path);
    if (!ok) S.failed = true;
    return ok;
}

static bool copy_start(Copy *c, int w, int h)
{
    *c = (Copy){.f = FRAMES_NONE, .w = w, .h = h, .x = 0.5f, .y = 0.5f, .redraw = true, .used = now_s(), .looked = now_s(), .clicked = now_s()};
    if (S.model) return model_start(c);
    char file[PATH_LEN + 64], prog[PATH_LEN + 32];
    int pkg = S.pkg[0] ? own_file(S.pkg) : scenefold_pack(S.path), fds[HELPER_FDS] = {own_file(S.path), text_file(S.settings), text_file(S.stored ? S.stored : "{}"), -1};
    if (kept_file(S.path, "shaders", file, sizeof file)) fds[3] = open(file, O_RDONLY | O_CLOEXEC);
    c->f.aloud = S.aloud;
    for (int i = 0; i < SCREEN_MAX; i++) if (&S.copy[i] != c && S.copy[i].w) c->f.aloud = false; /* once is enough */
    snprintf(prog, sizeof prog, "%s", sibling(PROGRAM));
    char *argv[] = {prog, LW_VERSION, NULL};
    DecMsg open = {.type = SCN_OPEN, .t = !strcmp(bad.path, S.path) ? bad.n : 0, .value = S.ultra, .index = S.media, .count = c->f.aloud, .w = w, .h = h}, size = {.type = DEC_SIZE, .w = w, .h = h};
    bool ok = pkg >= 0 && fds[0] >= 0 && fds[1] >= 0 && fds[2] >= 0 && frames_start(&c->f, "scene helper", argv, pkg) &&
              frames_send(&c->f, &open, NULL, 0, fds, fds[3] >= 0 ? 4 : 3) && frames_send(&c->f, &size, NULL, 0, NULL, 0);
    if (pkg >= 0) close(pkg);
    for (int i = 0; i < HELPER_FDS; i++) if (fds[i] >= 0) close(fds[i]);
    if (!ok) S.failed = true;
    return ok;
}

static void copy_close(Copy *c)
{
    if (!c->w) return;
    frames_close(&c->f);
    c->w = 0;
}

/* What config.ini says about the 3D model. */
static void model_config(const Config *c)
{
    model_words(c, S.path, c->for_lock, S.words, sizeof S.words);
    S.look = c->look;
    S.speed = c->speed;
    S.smaller = pick_scale(c->resolution);
}

bool scene_open(const Config *c, const char *path)
{
    scene_close();
    if (!strcmp(bad.path, path) && bad.n >= TRIES) { bad.n = 0; return false; } /* choosing it once more tries again */
    snprintf(S.path, sizeof S.path, "%s", path);
    if ((S.model = kind_of(path) == KIND_MODEL)) {
        model_config(c);
        S.early = c->for_lock; /* it has nothing else to show */
        S.open = true;
        lw_log("model: opening %s", path);
        return true;
    }
    if (!package_of(path, S.pkg, sizeof S.pkg)) S.pkg[0] = 0; /* loose files (scenefold.c) */
    if (!(S.settings = props_page_json(c, path, NULL))) {
        lw_log("scene: %s can't be opened: its settings can't be read", path);
        return false;
    }
    S.ultra = c->scene_ultra;
    S.media = c->scene_media;
    S.aloud = c->own_sound;
    stored_read();
    S.open = true;
    lw_log("scene: opening %s", path); /* "Report it" takes what follows (settings.c) */
    return true;
}

static void listen(bool on)
{
    if (on == S.listening || (on && S.deaf)) return;
    S.listening = on;
    if (!on) { sound_stop(); memset(S.heard, 0, sizeof S.heard); }
    else if (!sound_start()) { S.listening = false; S.deaf = true; }
    else lw_log("scene: listening to the sound this PC plays");
}

/* ---- the playing song: livewall-playing reads it, and this passes it on ---- */

static void tell(Copy *c, int kind)
{
    DecMsg m = {.type = SCN_SONG, .value = kind};
    if (c->w && c->ready && c->asks && S.news[kind]) frames_send(&c->f, &m, NULL, 0, &S.news[kind], S.news[kind] > 0);
}

static bool on_song(void *with, const DecMsg *m, const int *fds, int nfds)
{
    int k = m->value;
    (void)with;
    if (m->type != SCN_SONG || k < 0 || k >= NOW_KINDS) return true;
    if (S.news[k] > 0) close(S.news[k]);
    S.news[k] = nfds ? fcntl(fds[0], F_DUPFD_CLOEXEC, 3) : -1; /* -1: this song has none */
    for (int i = 0; i < SCREEN_MAX; i++) tell(&S.copy[i], k);
    return true;
}

static void watch(bool on)
{
    if (on == S.watching || (on && S.blind)) return;
    S.watching = on;
    if (on) {
        char prog[PATH_LEN + 32];
        int none = open("/dev/null", O_RDONLY | O_CLOEXEC);
        snprintf(prog, sizeof prog, "%s", sibling(SONG_PROGRAM));
        char *argv[] = {prog, LW_VERSION, NULL};
        S.song = (Frames)FRAMES_NONE;
        if (none < 0 || !frames_start(&S.song, "program that reads the playing song", argv, none)) { S.watching = false; S.blind = true; }
        else lw_log("scene: showing what is playing on this PC");
        if (none >= 0) close(none);
    } else {
        frames_stop(&S.song);
        for (int i = 0; i < NOW_KINDS; i++) { if (S.news[i] > 0) close(S.news[i]); S.news[i] = 0; }
    }
}

void scene_swap(void)
{
    struct Scene s = S;
    S = ahead;
    ahead = s;
}

void scene_close(void)
{
    listen(false);
    watch(false);
    for (int i = 0; i < SCREEN_MAX; i++) copy_close(&S.copy[i]);
    stored_write(true);
    free(S.stored);
    free(S.settings);
    memset(&S, 0, sizeof S);
}

/* ---- playing -------------------------------------------------------------------- */

static Copy *copy_of(int w, int h)
{
    for (int i = 0; i < SCREEN_MAX; i++) if (S.copy[i].w == w && S.copy[i].h == h) return &S.copy[i];
    return NULL;
}

void scene_want(int w, int h)
{
    Copy *c = copy_of(w, h);
    if (c) { c->used = now_s(); return; }
    for (int i = 0; i < SCREEN_MAX && !c; i++) if (!S.copy[i].w) c = &S.copy[i];
    if (c && S.open && !S.failed && w > 0 && h > 0) copy_start(c, w, h);
}

bool scene_ready(void)
{
    bool all = true, any = false;
    for (int i = 0; i < SCREEN_MAX; i++)
        if (S.copy[i].w) { any |= S.copy[i].f.ready; all &= S.copy[i].f.ready; }
    if (any && all) S.shown = true; /* a screen that comes later doesn't hold up the others */
    return any && S.shown;
}

bool scene_fresh(void)
{
    for (int i = 0; i < SCREEN_MAX; i++) if (S.copy[i].w && S.copy[i].f.fresh) return true;
    return false;
}

void scene_drawn(void) { for (int i = 0; i < SCREEN_MAX; i++) S.copy[i].f.fresh = false; }

bool scene_moves(void)
{
    bool any = false;
    for (int i = 0; i < SCREEN_MAX; i++) if (S.copy[i].w) { any = true; if (!S.copy[i].done) return true; }
    return !any;
}

void scene_let_go(void) { for (int i = 0; i < SCREEN_MAX; i++) S.copy[i].held = false; }

void scene_mouse(int w, int h, float mx, float my)
{
    Copy *c = copy_of(w, h);
    if (c && mx >= 0 && mx <= 1 && my >= 0 && my <= 1) { c->x = mx; c->y = my; }
}

void scene_draw(int w, int h, float mx, float my, double clicked, bool held, int who)
{
    Copy *c = copy_of(w, h);
    scene_want(w, h);
    scene_mouse(w, h, mx, my);
    if (c && held) { c->held = true; c->by = who; }
    else if (c && c->by == who) c->held = false; /* two screens of one size share it */
    if (c && clicked > c->clicked + 1e-3) { /* a new press, not the last one again */
        c->clicked = clicked;
        c->up = clicked + CLICK_S;
        c->press = true;
    }
    for (int i = 0; i < SCREEN_MAX && (!c || !c->f.ready); i++) /* its own is still loading: another screen's, for now */
        if (S.copy[i].w && S.copy[i].f.ready) c = &S.copy[i];
    GLuint t = c ? frames_tex(&c->f) : 0;
    if (t) tex_draw(t, c->f.w, c->f.h, w, h, FIT_COVER, true);
}

void scene_ask(const Config *cfg, double t, bool tick)
{
    bool hears = false, asks = false, any = false;
    double now = now_s();
    if (tick && S.watching && !frames_service(&S.song, on_song, NULL)) { watch(false); S.blind = true; }
    for (int i = 0; i < SCREEN_MAX; i++) if (S.copy[i].w) { hears |= S.copy[i].hears; asks |= S.copy[i].asks; }
    for (int i = 0; i < SCREEN_MAX; i++) {
        Copy *c = &S.copy[i];
        if (!c->w || !c->ready || c->done || c->asked != c->got || !(tick || c->redraw)) continue;
        if (!any && tick) { S.asked = now_s(); listen(hears && cfg->scene_sound); if (S.listening) sound_read(S.heard); watch(asks && S.media); }
        any = true;
        /* A press reaches the scene for one frame at least, but not one from before a pause. */
        bool down = c->held || now < c->up || (c->press && now < c->up + 1);
        DecMsg m = {.type = SCN_ASK, .t = t, .x = c->x, .y = c->y, .value = c->asked + 1, .count = down};
        if (frames_send(&c->f, &m, S.model ? NULL : S.heard, sizeof S.heard, NULL, 0)) { c->asked++; c->redraw = c->press = false; }
    }
}

/* A helper that hangs (a graphics driver can). At most a second for each look, so a PC that slept doesn't count. */
static bool stuck(Copy *c, double now)
{
    if (c->ready && (c->got != c->seen || c->got == c->asked)) c->waited = 0;
    else c->waited += fmin(now - c->looked, 1);
    c->looked = now;
    c->seen = c->got;
    return c->waited > STUCK_S;
}

void scene_poll(void)
{
    double now = now_s();
    if (now - S.asked > LISTEN_S) { listen(false); watch(false); }
    stored_write(false);
    for (int i = 0; i < SCREEN_MAX; i++)
        if (S.copy[i].w && now - S.copy[i].used > UNUSED_S) copy_close(&S.copy[i]);
        else if (S.copy[i].w && !S.copy[i].done && !S.failed && stuck(&S.copy[i], now)) {
            lw_log("%s: the player for %s doesn't answer any more", what(), S.path);
            S.failed = true;
        }
}

int scene_fds(struct pollfd *pf)
{
    int n = 0;
    for (int i = 0; i < SCREEN_MAX; i++) if (S.copy[i].w && S.copy[i].f.sock >= 0) pf[n++] = (struct pollfd){S.copy[i].f.sock, POLLIN, 0};
    return n;
}

/* A helper compiled shaders: they are kept, so the next start is quick. */
static void keep_shaders(int fd)
{
    size_t n = 0;
    char *p = taken(fd, KEPT_MOST, &n);
    if (p) keep(S.path, "shaders", p, n);
    free(p);
}

static bool on_message(void *with, const DecMsg *m, const int *fds, int nfds)
{
    Copy *c = with;
    if (m->type == SCN_READY) {
        bool first = !c->asks && m->index;
        c->ready = true;
        c->hears = m->value != 0;
        c->asks = m->index != 0;
        for (int k = 0; first && k < NOW_KINDS; k++) tell(c, k); /* another screen's copy was there before */
    }
    else if (m->type == SCN_SHADERS && nfds > 0 && !c->kept) { c->kept = true; keep_shaders(fds[0]); }
    else if (m->type == SCN_STORE && nfds > 0) stored_take(fds[0]);
    else if (m->type == SCN_FONT) font_find(c, m->text);
    else if (m->type == SCN_CANNOT) lw_log("scene: %s is shown without: %.180s", S.path, m->text);
    else if (m->type == SCN_AGAIN) { S.again = true; return false; }
    else if (m->type == MDL_SAME) c->same = m->value;
    else if (m->type == MDL_DONE && c->f.ready) { /* not when its frame can't be used here: then it comes once more, another way */
        c->done = true;
        frames_settle(&c->f);
        return false;
    }
    return true;
}

SceneEvent scene_service(void)
{
    for (int i = 0; i < SCREEN_MAX && !S.failed && !S.again; i++) {
        Copy *c = &S.copy[i];
        if (!c->w || c->done) continue;
        if (!frames_service(&c->f, on_message, c) && !c->done) S.failed = true;
        c->got = c->f.ready ? c->f.value : c->got;
        if (c->same > c->got && c->same <= c->asked) c->got = c->same;
    }
    if (S.again) { S.again = false; return SCENE_ENDED; }
    if (!S.failed) return SCENE_PLAYS;
    /* A crash of a graphics driver can be a one-off, so it is opened again; the second time scene_open says no. */
    if (strcmp(bad.path, S.path) || now_s() - bad.at > TRIES_S) bad.n = 0;
    snprintf(bad.path, sizeof bad.path, "%s", S.path);
    bad.at = now_s();
    lw_log(++bad.n < TRIES ? "%s: %s stopped; trying once more" : "%s: %s stopped again; it is given up", what(), S.path);
    S.failed = false; /* said once */
    return SCENE_ENDED;
}

/* A 3D model's part of scene_again. Its program says so itself if it has to be opened again (SCN_AGAIN). */
static void model_again(const Config *c)
{
    char was[MODEL_WORDS];
    int look = S.look, speed = S.speed, smaller = S.smaller;
    memcpy(was, S.words, sizeof was);
    model_config(c);
    bool set = strcmp(was, S.words);
    DecMsg m = {.type = MDL_SET, .count = S.speed};
    memcpy(m.text, S.words, sizeof S.words);
    if (look != S.look) S.again = true;
    for (int i = 0; i < SCREEN_MAX; i++) {
        Copy *p = &S.copy[i];
        if (!p->w) continue;
        if (p->done ? set : smaller != S.smaller) S.again = true;
        else if (!p->done && (set || speed != S.speed)) { frames_send(&p->f, &m, NULL, 0, NULL, 0); p->redraw = true; }
    }
}

/* config.ini may have changed. */
void scene_again(const Config *c)
{
    if (S.model) { model_again(c); return; }
    char *now = props_page_json(c, S.path, NULL);
    bool other = now && S.settings && strcmp(now, S.settings), ultra = S.ultra != c->scene_ultra;
    S.deaf = false;
    if (!c->scene_sound) listen(false);
    S.ultra = c->scene_ultra;
    if (S.media != c->scene_media || S.aloud != c->own_sound) S.again = true; /* a scene asks for it while it opens; scene_service says so */
    if (other) { free(S.settings); S.settings = now; } else free(now);
    for (int i = 0; i < SCREEN_MAX; i++) {
        Copy *p = &S.copy[i];
        if (!p->w || !(other || ultra)) continue;
        if (ultra) frames_send(&p->f, &(DecMsg){.type = SCN_ULTRA, .value = S.ultra}, NULL, 0, NULL, 0);
        int fd = other ? text_file(S.settings) : -1;
        if (fd >= 0) { frames_send(&p->f, &(DecMsg){.type = SCN_SETTINGS}, NULL, 0, &fd, 1); close(fd); }
        p->redraw = true;
    }
}

bool scene_snapshot(const Config *cfg, const char *path, double at, int w, int h, int fbo)
{
    double load = now_s() + 60, until = load + 120;
    bool sent = false, ok = false;
    if (!scene_open(cfg, path)) return false;
    S.shot = true;
    S.early = false;
    scene_want(w, h);
    Copy *c = copy_of(w, h);
    while (c && now_s() < (sent ? until : load)) {
        struct pollfd pf[SCREEN_MAX];
        poll(pf, (nfds_t)scene_fds(pf), 100);
        if (scene_service() != SCENE_PLAYS) break;
        if (c->ready && !sent) {
            DecMsg m = {.type = SCN_ASK, .t = at, .x = 0.5f, .y = 0.5f, .value = 1, .index = 1};
            Frame f = {0};
            if (S.model) { fake_mouse(&f, w, h, at); m.x = f.mouse[0] / w; m.y = f.mouse[1] / h; } /* as Windows' pictures */
            sent = frames_send(&c->f, &m, S.model ? NULL : S.heard, sizeof S.heard, NULL, 0);
        }
        if (c->f.ready) {
            glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)fbo);
            glViewport(0, 0, w, h);
            tex_draw(frames_tex(&c->f), c->f.w, c->f.h, w, h, FIT_COVER, true);
            ok = true;
            break;
        }
    }
    scene_close();
    return ok;
}

/* Can this 3D model be shown? It is read as when it is shown, by the same locked-in program. */
bool model_check(const char *path, char *why, size_t cap)
{
    double until = now_s() + STUCK_S;
    scene_close();
    snprintf(S.path, sizeof S.path, "%s", path);
    S.open = S.model = true;
    S.speed = 100;
    S.smaller = 1;
    snprintf(why, cap, "the program that shows 3D models (" MODEL_PROGRAM ") couldn't do it");
    Copy *c = &S.copy[0];
    bool here = copy_start(c, 64, 64);
    if (!here && access(path, R_OK)) snprintf(why, cap, "the file can't be found or opened");
    while (here && !c->ready && now_s() < until) {
        struct pollfd pf = {c->f.sock, POLLIN, 0};
        poll(&pf, 1, 100);
        if (frames_service(&c->f, on_message, c) || c->ready) continue;
        if (c->f.why[0]) snprintf(why, cap, "%s", c->f.why);
        break;
    }
    bool ok = here && c->ready;
    scene_close();
    return ok;
}
