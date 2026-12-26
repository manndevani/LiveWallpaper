/* scenehelp.c - livewall-scene: a Steam scene played by the scene player in C
 * (src/native, docs/NATIVE_SCENES.md), the Linux twin of Windows' scenehelp.c.
 *
 * Started by scene.c with the scene's package and a socket, and locked in like
 * the video helper (helper.h). It is a program of its own, so livewall stays
 * small. It draws a frame only when asked, so the engine's clock, frame cap and
 * pauses are the scene's too, and a paused scene costs nothing.
 *
 * What of a scene it can't show it leaves out and says (SCN_CANNOT), for the log.
 *
 * It can't open or write files. A font is asked of the engine when the scene
 * needs one (SCN_FONT), and what the scene's scripts keep is handed to it
 * (SCN_STORE). */
#include "helper.h"
#include "../src/native/scene.h"
#include <errno.h>
#include <GLES3/gl3.h>
#include <malloc.h>
#include <poll.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define STEP (1.0 / 30.0) /* previews play up to their moment in these steps */
#define LONGEST_STEP 0.25 /* after a hiccup the scene moves on by this at most */
#define SETTLE_S 5        /* playing: what only loading needed goes back to the system after this */
#define HUSH_MS 250       /* no frame asked for in this time: a pause, and its sounds stop */
#define IDLE_MS 2000      /* paused: memory goes back after this */
#define TEXT_MOST (1 << 20) /* project.json's settings part and what the user chose are far smaller */
#define SOUND 128
#define SCRIPTS_MEMORY (128ull << 20) /* what scripts may use (MEMORY in script.c), on top of what the scene does */
#define STACK_LEAST (2ul << 20) /* scripts may nest 400 KB deep (STACK there), and the graphics driver needs some too */
#define FONT_S 10.0       /* a font that isn't here by then: the scene goes on without it */
#define FONTS_MOST 24     /* different ones for one scene */
#define LATER_MOST 16     /* messages that may come while a font is waited for */
#define STORE_S 1.0       /* what scripts keep goes to the engine at most this often */
#define NOTES_MOST 10     /* lines for the log about what scripts did wrong */

extern const uint8_t scene_base[], scene_base_end[], scene_random[], scene_random_end[], scene_fonts[], scene_fonts_end[]; /* scenebase.S */


void lw_log(const char *fmt, ...)
{
    char s[200];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(s, sizeof s, fmt, ap);
    va_end(ap);
    helper_say(DEC_LOG, "scene helper: %s", s);
}

typedef struct { DecMsg m; float sound[SOUND]; } Said;

static Gfx *g;
static Scene *scene;
static GfxTex *out[HELPER_BUFFERS];
static double at, last; /* the scene's own time; the engine's at the last frame */
static int frames;

static double now_s(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec * 1e-9;
}

/* What the engine sends next; false: it is gone. */
static bool receive(Said *s, int fds[HELPER_FDS], int *nfds)
{
    char ctl[CMSG_SPACE(HELPER_FDS * sizeof(int))];
    struct iovec io = {s, sizeof *s};
    struct msghdr h = {.msg_iov = &io, .msg_iovlen = 1, .msg_control = ctl, .msg_controllen = sizeof ctl};
    ssize_t r;
    *nfds = 0;
    memset(s, 0, sizeof *s);
    while ((r = recvmsg(HELPER_SOCK, &h, MSG_CMSG_CLOEXEC)) < 0 && errno == EINTR) {}
    if (r < (ssize_t)sizeof s->m) return false;
    for (struct cmsghdr *c = CMSG_FIRSTHDR(&h); c; c = CMSG_NXTHDR(&h, c))
        if (c->cmsg_level == SOL_SOCKET && c->cmsg_type == SCM_RIGHTS) {
            *nfds = (int)((c->cmsg_len - CMSG_LEN(0)) / sizeof(int));
            memcpy(fds, CMSG_DATA(c), (size_t)*nfds * sizeof(int));
        }
    s->m.text[sizeof s->m.text - 1] = 0;
    return true;
}

/* Messages that came while a font was waited for: their turn is after that. */
static struct { DecMsg m; int fds[HELPER_FDS], nfds; } later[LATER_MOST];
static int laters;

/* The engine's next message; false: it is gone. */
static bool hear(Said *s, int fds[HELPER_FDS], int *nfds)
{
    if (!laters) return receive(s, fds, nfds);
    memset(s, 0, sizeof *s);
    s->m = later[0].m;
    *nfds = later[0].nfds;
    memcpy(fds, later[0].fds, sizeof later[0].fds);
    memmove(later, later + 1, (size_t)--laters * sizeof later[0]);
    return true;
}

/* A file as memory: its pages are the file's own, not this program's. Closes it. */
static Bytes map_file(int fd)
{
    Bytes b = {0};
    struct stat st;
    if (fd >= 0 && !fstat(fd, &st) && st.st_size > 0) {
        void *p = mmap(NULL, (size_t)st.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
        if (p != MAP_FAILED) { b.p = p; b.n = (size_t)st.st_size; }
    }
    if (fd >= 0) close(fd);
    return b;
}

static void unmap(Bytes b) { if (b.p) munmap((void *)b.p, b.n); }

/* The same, read: for what stays while the scene plays, as Steam may change the file. A 0 follows it. */
static Bytes read_file(int fd)
{
    Bytes b = {0};
    struct stat st;
    if (fd >= 0 && !fstat(fd, &st) && st.st_size > 0 && st.st_size <= TEXT_MOST) {
        uint8_t *p = malloc((size_t)st.st_size + 1);
        ssize_t r;
        while (p && b.n < (size_t)st.st_size && (r = pread(fd, p + b.n, (size_t)st.st_size - b.n, (off_t)b.n)) > 0) b.n += (size_t)r;
        if (p) p[b.n] = 0;
        b.p = p;
    }
    if (fd >= 0) close(fd);
    return b;
}

typedef struct { Bytes project; Pkg scene, base; } Files;

static Bytes find(void *with, const char *name, size_t len)
{
    Files *f = with;
    if (len == 12 && !memcmp(name, "project.json", 12)) return f->project;
    if (len > 9 && !memcmp(name, "livewall/", 9)) return pkg_get(&f->base, name, len); /* livewall's own, never the scene's */
    Bytes b = pkg_get(&f->scene, name, len);
    return b.p ? b : pkg_get(&f->base, name, len);
}

/* One of the free fonts that come with livewall (src/scene/fonts), as scenebase.S has them. */
static Bytes own_font(const char *name)
{
    Bytes b = {0};
    for (const uint8_t *p = scene_fonts; p < scene_fonts_end;) {
        size_t len = p[0] | (size_t)p[1] << 8;
        const uint8_t *size = p + 2 + len;
        size_t n = size[0] | (size_t)size[1] << 8 | (size_t)size[2] << 16 | (size_t)size[3] << 24;
        if (len == strlen(name) && !memcmp(p + 2, name, len)) return (Bytes){size + 4, n};
        p = size + 4 + n;
    }
    return b;
}

/* One of Windows' fonts by its file, or one of Wallpaper Engine's. The engine finds the one installed here that is closest to it, as this
   program may not look for it. Each is asked for once and stays mapped: a text may need it again, and its pages
   are the system's to take back. */
static struct { char name[32]; Bytes file; } font_had[FONTS_MOST];
static int fonts_had;
static bool no_answer; /* the engine didn't answer in time once: it isn't waited for again */

static Bytes font(void *with, const char *name, size_t len)
{
    static Said s;
    DecMsg ask = {.type = SCN_FONT};
    Bytes none = {0}, *to;
    int fds[HELPER_FDS], nfds;
    double until = now_s() + FONT_S, left;
    (void)with;
    if (scene || !len || len >= sizeof font_had[0].name) return none; /* scene: it is open already */
    memcpy(ask.text, name, len);
    for (int i = 0; i < fonts_had; i++) if (!strcmp(font_had[i].name, ask.text)) return font_had[i].file;
    if (no_answer || fonts_had == FONTS_MOST) return none;
    memcpy(font_had[fonts_had].name, ask.text, len + 1);
    to = &font_had[fonts_had++].file;
    helper_send(&ask, NULL, 0);
    while (laters < LATER_MOST && (left = until - now_s()) > 0) {
        struct pollfd pf = {HELPER_SOCK, POLLIN, 0};
        if (poll(&pf, 1, (int)(left * 1000) + 1) <= 0) continue;
        if (!receive(&s, fds, &nfds)) _exit(0); /* the engine is gone */
        if (s.m.type != SCN_FONT) {
            later[laters].m = s.m;
            later[laters].nfds = nfds;
            memcpy(later[laters++].fds, fds, sizeof fds);
            continue;
        }
        bool asked = !strcmp(s.m.text, ask.text); /* or one that came too late */
        if (asked && nfds) *to = map_file(fds[--nfds]);
        while (nfds > 0) close(fds[--nfds]);
        if (asked) { if (!to->p) *to = own_font(ask.text); return *to; }
    }
    no_answer = true;
    lw_log("no answer about the font %s", ask.text);
    return none;
}

/* Something for the engine to keep, as a file in memory: this program may not write files. */
static void give(int type, const void *p, size_t size)
{
    int fd = memfd_create("livewall-kept", MFD_CLOEXEC);
    size_t n = 0;
    ssize_t r;
    while (fd >= 0 && n < size && (r = write(fd, (const uint8_t *)p + n, size - n)) > 0) n += (size_t)r;
    DecMsg m = {.type = type};
    if (fd >= 0 && n == size) helper_send(&m, &fd, 1);
    if (fd >= 0) close(fd);
}

/* What the scene's scripts keep: only the newest counts, and a script may write it every frame. */
static struct { char *text; size_t n; bool waits; double sent; } stored;

static void store(void *with, const char *text, size_t n)
{
    (void)with;
    if (!n || n > STORED_MOST || (!stored.text && !(stored.text = malloc(STORED_MOST)))) return;
    memcpy(stored.text, text, n);
    stored.n = n;
    stored.waits = true;
}

static void store_give(bool now)
{
    if (!stored.waits || (!now && now_s() - stored.sent < STORE_S)) return;
    give(SCN_STORE, stored.text, stored.n);
    stored.waits = false;
    stored.sent = now_s();
}

/* What isn't shown, if there is something. */
static void say_cannot(void)
{
    const char *said = scene_cannot(scene);
    if (!said[0]) return;
    DecMsg no = {.type = SCN_CANNOT};
    snprintf(no.text, sizeof no.text, "%s", said);
    for (char *c = no.text; *c; c++) if ((unsigned char)*c < ' ') *c = c[1] ? ';' : ' ';
    helper_send(&no, NULL, 0);
}

static void say_ready(void)
{
    DecMsg ok = {.type = SCN_READY, .value = scene_hears(scene), .index = scene_asks(scene)};
    helper_send(&ok, NULL, 0);
}

/* What the scene's scripts did wrong, for the log. The words are the scene's: only what can be read, on lines of ours. */
static void say_notes(void)
{
    const char *p = scene_notes(scene);
    for (int left = NOTES_MOST; *p && left > 0; left--) {
        char line[180];
        size_t n = strcspn(p, "\n"), k = n < sizeof line ? n : sizeof line - 1;
        for (size_t i = 0; i < k; i++) line[i] = (unsigned char)p[i] < ' ' ? ' ' : p[i];
        line[k] = 0;
        if (k) helper_say(DEC_LOG, "scene: %s", line);
        p += n + (p[n] == '\n');
    }
}

static double day_now(void) /* the time of day, 0 to 1 */
{
    static time_t zone;
    struct timespec ts;
    struct tm t;
    clock_gettime(CLOCK_REALTIME, &ts);
    if (ts.tv_sec / 60 != zone) { zone = ts.tv_sec / 60; tzset(); } /* the PC's time zone can change */
    localtime_r(&ts.tv_sec, &t);
    return (t.tm_hour * 3600 + t.tm_min * 60 + t.tm_sec + ts.tv_nsec * 1e-9) / 86400;
}

/* fds: project.json, the settings, what its scripts kept and, if there are any, the kept shaders. */
static bool load(const DecMsg *m, const int *fds, int nfds)
{
    static Files f; /* find() is asked for project.json while the scene plays */
    Bytes pkg = map_file(HELPER_FILE), kept = map_file(nfds > 3 ? fds[3] : -1), settings, before;
    Bytes base = {scene_base, (size_t)(scene_base_end - scene_base)};
    if (nfds < 3) return false;
    f.project = read_file(fds[0]);
    settings = read_file(fds[1]);
    before = read_file(fds[2]);
    if (!pkg.p || !f.project.p || !pkg_open(&f.scene, pkg) || !pkg_open(&f.base, base)) {
        helper_say(DEC_ERROR, "the scene's files can't be read");
        return false;
    }
    g = gfx_open_gles();
    if (!g) { helper_say(DEC_ERROR, "no OpenGL ES 3 for the scene helper"); return false; }
    SceneHost host = {.find = find, .with = &f, .gfx = g, .settings = (const char *)settings.p, .ultra = m->value != 0, 
                      .w = m->w > 0 ? (uint32_t)m->w : 0, .h = m->h > 0 ? (uint32_t)m->h : 0, .day = day_now(), .media = m->index != 0, .aloud = m->count != 0,
                      .stored = (const char *)before.p, .store = store, .font = font,
                      .random = {scene_random, (size_t)(scene_random_end - scene_random)}};
    gfx_kept(g, kept);
    scene = scene_open(&host);
    if (!scene) { helper_say(DEC_ERROR, "the scene can't be opened"); return false; }
    /* Fontconfig can be slow the first time; the second time (m->t) the scene goes on without that text. */
    if (no_answer && !(m->t > 0) && scene_cannot(scene)[0]) { helper_say(DEC_ERROR, "a font didn't come in time"); return false; }
    say_cannot();
    Str fresh = {0};
    if (gfx_keep(g, &fresh)) give(SCN_SHADERS, fresh.p, fresh.n);
    str_free(&fresh);
    unmap(kept);
    free((void *)before.p);
    int keeps = scene_keeps_files(scene);
    if (keeps != KEEP_ALL) {
        pkg_close(&f.scene);
        pkg_close(&f.base);
    }
    if (!keeps) unmap(pkg);
    madvise((void *)((uintptr_t)scene_base & ~(uintptr_t)4095), (size_t)(scene_random_end - scene_base), MADV_DONTNEED); /* loading only */
    say_ready();
    return true;
}

/* The shared frames, as textures the scene player draws into. */
static bool surfaces(int w, int h)
{
    for (int i = 0; i < HELPER_BUFFERS; i++) { gfx_drop(out[i]); out[i] = NULL; }
    if (!helper_frames(w, h)) return false;
    gfx_forget(g);
    for (int i = 0; i < HELPER_BUFFERS; i++)
        if (!(out[i] = gfx_wrap(g, g_frames.tex[i], (uint32_t)w, (uint32_t)h))) { helper_say(DEC_ERROR, "can't draw a %dx%d scene", w, h); return false; }
    return true;
}

static void step(double to, double dt, GfxTex *into)
{
    scene_clock(scene, day_now());
    at = to;
    scene_frame(scene, at, dt, into, (uint32_t)g_frames.w, (uint32_t)g_frames.h);
}

static void draw(const Said *s, int i)
{
    double dt = frames ? s->m.t - last : 0;
    int heard = scene_hears(scene), asked = scene_asks(scene);
    last = s->m.t;
    if (!(dt > 0)) dt = 0;
    scene_pointer(scene, s->m.x, s->m.y);
    scene_button(scene, s->m.count != 0);
    if (heard) scene_sound(scene, s->sound);
    if (s->m.index) { /* a preview */
        int n = 0;
        while (at + STEP <= s->m.t + 1e-6) {
            scene_videos(scene, at + 2 * STEP <= s->m.t + 1e-6 ? VIDEOS_WAIT : VIDEOS_EXACT); /* only the last frame is seen */
            step(at + STEP, STEP, out[i]);
            if (++n % 8 == 0) { glFinish(); gfx_rest(g); }
        }
        if (!n) step(at, 0, out[i]);
        scene_videos(scene, VIDEOS_LIVE);
    } else {
        step(at + dt, dt < LONGEST_STEP ? dt : LONGEST_STEP, out[i]);
    }
    if ((!heard && scene_hears(scene)) || (!asked && scene_asks(scene))) say_ready();
    frames++;
    helper_done(i, s->m.value); /* finishes it */
    gfx_rest(g);
    if (g_frames.shm) gfx_forget(g);
    store_give(false);
}

/* The stack grows as it is used, up to a limit this program was started with: room enough for scripts. */
static void stack_room(void)
{
    struct rlimit l;
    if (getrlimit(RLIMIT_STACK, &l) || l.rlim_cur >= STACK_LEAST) return;
    l.rlim_cur = l.rlim_max < STACK_LEAST ? l.rlim_max : STACK_LEAST;
    setrlimit(RLIMIT_STACK, &l);
}

int main(int argc, char **argv)
{
    static Said s, ask; /* ask: the frame wanted now, or the last one */
    bool want = false, settled = false, idle = false, loaded = false, hushed = true;
    int fds[HELPER_FDS], nfds, w = 0, h = 0;
    double ready = 0;

    if (argc < 2 || strcmp(argv[1], LW_VERSION)) return 2; /* not started by the livewall it came with */
    stack_room();
    tzset(); /* reads the time zone's file */
    helper_memory(SCRIPTS_MEMORY);
    helper_enter("scene helper");
    if (!egl_offscreen()) { helper_say(DEC_ERROR, "no OpenGL ES for the scene helper"); return 1; }
    for (;;) {
        if (loaded && !laters) {
            struct pollfd pf = {HELPER_SOCK, POLLIN, 0};
            int r = poll(&pf, 1, want || idle ? -1 : hushed ? IDLE_MS : HUSH_MS);
            if (!r && !hushed) { scene_hush(scene, 1); hushed = true; continue; }
            if (!r) { scene_rest(scene); store_give(true); malloc_trim(0); idle = true; continue; } /* paused */
        }
        if (!hear(&s, fds, &nfds)) break;
        switch (s.m.type) {
        case SCN_OPEN:
            if (loaded || !load(&s.m, fds, nfds)) return 1;
            nfds = 0; /* taken */
            loaded = true;
            ready = now_s();
            break;
        case DEC_SIZE:
            if (s.m.w < 1 || s.m.h < 1 || s.m.w > HELPER_SIDE || s.m.h > HELPER_SIDE) return 1;
            w = s.m.w;
            h = s.m.h;
            if (loaded && !surfaces(w, h)) return 1;
            break;
        case DEC_NO_IMPORT:
            if (helper_no_import()) {
                if (!surfaces(w, h)) return 1;
                want = frames > 0; /* the frame it couldn't use, again */
            }
            break;
        case DEC_RELEASE: helper_release(&s.m); break;
        case SCN_SONG:
            if (loaded) {
                bool cover = s.m.value == SONG_COVER;
                Bytes b = !nfds ? (Bytes){0} : cover ? map_file(fds[0]) : read_file(fds[0]);
                nfds = 0;
                if (cover) { scene_cover(scene, b); unmap(b); }
                else { scene_song(scene, s.m.value, b); free((void *)b.p); }
            }
            break;
        case SCN_ULTRA: if (loaded) scene_ultra(scene, s.m.value); break;
        case SCN_SETTINGS:
            if (loaded && nfds) {
                Bytes b = read_file(fds[0]);
                nfds = 0;
                int said = b.p ? scene_set(scene, b) : 0;
                free((void *)b.p);
                if (said == 2) {
                    DecMsg m = {.type = SCN_AGAIN};
                    store_give(true);
                    helper_send(&m, NULL, 0);
                    return 0;
                }
            }
            break;
        case SCN_ASK: ask = s; want = true; break;
        }
        while (nfds > 0) close(fds[--nfds]);
        int i = helper_free();
        if (!want || !out[0] || i < 0) continue;
        want = idle = false;
        if (hushed) { scene_hush(scene, 0); hushed = false; }
        draw(&ask, i);
        if (!settled && now_s() - ready > SETTLE_S) { say_notes(); malloc_trim(0); settled = true; }
    }
    return 0; /* ending the process frees the rest, faster than piece by piece */
}
