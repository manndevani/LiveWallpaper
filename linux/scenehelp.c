/* scenehelp.c - livewall-scene: a Steam scene played by the scene player in C
 * (src/native, docs/NATIVE_SCENES.md), the Linux twin of Windows' scenehelp.c.
 *
 * Started by scene.c with the scene's package and a socket, and locked in like
 * the video helper (helper.h). It is a program of its own, so livewall stays
 * small. It draws a frame only when asked, so the engine's clock, frame cap and
 * pauses are the scene's too, and a paused scene costs nothing.
 *
 * What the C player can't show yet it says itself (SCN_CANNOT); the engine then
 * uses the browser player (livewall-web) and remembers that. */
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
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define STEP (1.0 / 30.0) /* previews play up to their moment in these steps, as the browser player does */
#define LONGEST_STEP 0.25 /* after a hiccup the scene moves on by this at most, as there */
#define SETTLE_S 5        /* playing: what only loading needed goes back to the system after this */
#define IDLE_MS 2000      /* paused: memory goes back after this */
#define TEXT_MOST (1 << 20) /* project.json's settings part and what the user chose are far smaller */
#define SOUND 128

extern const uint8_t scene_base[], scene_base_end[], scene_random[], scene_random_end[]; /* scenebase.S */

void *nat_alloc(size_t n) { return calloc(1, n ? n : 1); }
void nat_free(void *p) { free(p); }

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

/* The engine's next message; false: it is gone. fds: 3 at most. */
static bool hear(Said *s, int fds[3], int *nfds)
{
    char ctl[CMSG_SPACE(3 * sizeof(int))];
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
    Bytes b = pkg_get(&f->scene, name, len);
    return b.p ? b : pkg_get(&f->base, name, len);
}

/* The compiled shaders, for the engine to keep: this program may not write files. */
static void give_shaders(const Str *s)
{
    int fd = memfd_create("livewall-shaders", MFD_CLOEXEC);
    size_t n = 0;
    ssize_t r;
    while (fd >= 0 && n < s->n && (r = write(fd, s->p + n, s->n - n)) > 0) n += (size_t)r;
    DecMsg m = {.type = SCN_SHADERS};
    if (fd >= 0 && n == s->n) helper_send(&m, &fd, 1);
    if (fd >= 0) close(fd);
}

/* fds: project.json, the settings and, if there are any, the kept shaders. */
static bool load(const DecMsg *m, const int *fds, int nfds)
{
    static Files f; /* find() is asked for project.json while the scene plays */
    Bytes pkg = map_file(HELPER_FILE), kept = map_file(nfds > 2 ? fds[2] : -1), settings;
    Bytes base = {scene_base, (size_t)(scene_base_end - scene_base)};
    if (nfds < 2) return false;
    f.project = read_file(fds[0]);
    settings = read_file(fds[1]);
    if (!pkg.p || !f.project.p || !pkg_open(&f.scene, pkg) || !pkg_open(&f.base, base)) {
        helper_say(DEC_ERROR, "the scene's files can't be read");
        return false;
    }
    g = gfx_open_gles();
    if (!g) { helper_say(DEC_ERROR, "no OpenGL ES 3 for the scene helper"); return false; }
    SceneHost host = {.find = find, .with = &f, .gfx = g, .settings = (const char *)settings.p, .ultra = m->value != 0, .strict = 1,
                      .random = {scene_random, (size_t)(scene_random_end - scene_random)}};
    gfx_kept(g, kept);
    scene = scene_open(&host);
    if (!scene) { helper_say(DEC_ERROR, "the scene can't be opened"); return false; }
    const char *said = scene_cannot(scene);
    if (said[0]) {
        DecMsg no = {.type = SCN_CANNOT};
        snprintf(no.text, sizeof no.text, "%s", said);
        for (char *c = no.text; *c; c++) if ((unsigned char)*c < ' ') *c = c[1] ? ';' : ' ';
        helper_send(&no, NULL, 0);
        return false;
    }
    Str fresh = {0};
    if (gfx_keep(g, &fresh)) give_shaders(&fresh);
    str_free(&fresh);
    unmap(kept);
    pkg_close(&f.scene);
    pkg_close(&f.base);
    unmap(pkg);
    madvise((void *)((uintptr_t)scene_base & ~(uintptr_t)4095), (size_t)(scene_random_end - scene_base), MADV_DONTNEED); /* loading only */
    DecMsg ok = {.type = SCN_READY, .value = scene_hears(scene)};
    helper_send(&ok, NULL, 0);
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
    struct timespec ts;
    struct tm t;
    clock_gettime(CLOCK_REALTIME, &ts);
    localtime_r(&ts.tv_sec, &t);
    scene_clock(scene, (t.tm_hour * 3600 + t.tm_min * 60 + t.tm_sec + ts.tv_nsec * 1e-9) / 86400);
    at = to;
    scene_frame(scene, at, dt, into, (uint32_t)g_frames.w, (uint32_t)g_frames.h);
}

static void draw(const Said *s, int i)
{
    double dt = frames ? s->m.t - last : 0;
    last = s->m.t;
    if (!(dt > 0)) dt = 0;
    scene_pointer(scene, s->m.x, s->m.y);
    if (scene_hears(scene)) scene_sound(scene, s->sound);
    if (s->m.index) { /* a preview */
        int n = 0;
        while (at + STEP <= s->m.t + 1e-6) {
            step(at + STEP, STEP, out[i]);
            if (++n % 8 == 0) { glFinish(); gfx_rest(g); }
        }
        if (!n) step(at, 0, out[i]);
    } else {
        step(at + dt, dt < LONGEST_STEP ? dt : LONGEST_STEP, out[i]);
    }
    frames++;
    helper_done(i, s->m.value); /* finishes it */
    gfx_rest(g);
    if (g_frames.shm) gfx_forget(g);
}

int main(int argc, char **argv)
{
    static Said s, ask; /* ask: the frame wanted now, or the last one */
    bool want = false, settled = false, idle = false, loaded = false;
    int fds[3], nfds, w = 0, h = 0;
    double ready = 0;

    if (argc < 2 || strcmp(argv[1], LW_VERSION)) return 2; /* not started by the livewall it came with */
    helper_enter("scene helper");
    if (!egl_offscreen()) { helper_say(DEC_ERROR, "no OpenGL ES for the scene helper"); return 1; }
    for (;;) {
        if (loaded) {
            struct pollfd pf = {HELPER_SOCK, POLLIN, 0};
            int r = poll(&pf, 1, want || idle ? -1 : IDLE_MS);
            if (!r) { malloc_trim(0); idle = true; continue; } /* paused */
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
        case SCN_ULTRA: if (loaded) scene_ultra(scene, s.m.value); break;
        case SCN_SETTINGS:
            if (loaded && nfds) {
                Bytes b = read_file(fds[0]);
                nfds = 0;
                int said = b.p ? scene_set(scene, b) : 0;
                free((void *)b.p);
                if (said == 2) {
                    DecMsg m = {.type = SCN_AGAIN};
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
        draw(&ask, i);
        if (!settled && now_s() - ready > SETTLE_S) { malloc_trim(0); settled = true; }
    }
    return 0; /* ending the process frees the rest, faster than piece by piece */
}
