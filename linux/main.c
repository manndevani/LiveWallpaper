/* main.c - livewall for Linux: commands, the engine loop, -snapshot.
 *
 *   livewall                     start the wallpaper (if it isn't running)
 *   livewall -settings           open the Settings window (livewall-settings, settings.c)
 *   livewall -startup            same, used by the autostart entry
 *   livewall -set <id|file>      switch wallpaper (builtin:aurora, a video, a .glsl…)
 *   livewall -list               show the built-in wallpapers and your library
 *   livewall -pause / -resume    pause or resume drawing
 *   livewall -autostart on|off   start with the desktop or not
 *   livewall -quit               stop the wallpaper
 *   livewall -snapshot <id|file> <out.png> [seconds] [WxH]   render one frame offscreen
 *   livewall -lock [-f]          lock through swaylock-plugin (live) or the desktop's locker
 *   livewall -lockbg             the lock screen background, run by swaylock-plugin
 *   livewall -lock-set <id|same> / -lock-picture [out.png] [WxH]
 *
 * The running engine re-reads config.ini on SIGHUP; the commands above write
 * the file and then send it. */
#include "lw.h"
#include "modelset.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <time.h>
#include <unistd.h>
#include <dirent.h>
#include <limits.h>
#include <sys/file.h>
#include <sys/signalfd.h>
#include <sys/stat.h>
#include <sys/timerfd.h>
#include <sys/wait.h>
#include <sys/prctl.h>
#include <math.h>

static double now_s(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec * 1e-9;
}

/* ---- battery ------------------------------------------------------------ */

static bool on_battery(void)
{
    DIR *d = opendir("/sys/class/power_supply");
    if (!d) return false;
    struct dirent *e;
    bool battery = false, mains_online = false;
    while ((e = readdir(d))) {
        if (e->d_name[0] == '.') continue;
        char p[512], buf[32] = {0};
        snprintf(p, sizeof p, "/sys/class/power_supply/%s/type", e->d_name);
        FILE *f = fopen(p, "r");
        if (!f) continue;
        if (!fgets(buf, sizeof buf, f)) buf[0] = 0;
        fclose(f);
        if (!strncmp(buf, "Battery", 7)) {
            battery = true;
        } else if (!strncmp(buf, "Mains", 5) || !strncmp(buf, "USB", 3)) {
            snprintf(p, sizeof p, "/sys/class/power_supply/%s/online", e->d_name);
            f = fopen(p, "r");
            if (f) { if (fgets(buf, sizeof buf, f) && buf[0] == '1') mains_online = true; fclose(f); }
        }
    }
    closedir(d);
    return battery && !mains_online;
}

/* ---- the engine --------------------------------------------------------- */

typedef struct {
    Config cfg;
    Kind kind;
    bool page;            /* a web page: page.c shows it */
    bool stand_in;        /* the wallpaper can't be shown: the first built-in is, in its place */
    Shader *shader;
    bool user_paused, paused;
    int app;              /* Pause for apps: the listed program in front, or -1 */
    double anim, last;
    char screen[SCREEN_ID]; /* a screen copy (-screen): the one screen it draws; "" for the engine */
    bool screen_gone;       /* the copy's screen has no wallpaper of its own any more */
    char shown[PATH_LEN];   /* the wallpaper that plays: cfg.current, unless the next one is still made ready (next_tick) */
    Kind next_kind;         /* a scene, or a video or picture */
    double next_since;
    int next_frames;        /* so many of a video's have come */
    bool next, next_ready;  /* one is being made ready; it is, and open_wallpaper takes it */
    bool page_shown;        /* a web page is on the screens (page.c): ours aren't needed */
    double page_left;       /* when a page gave way to another kind of wallpaper */
    bool held;                 /* a video's frame waits for the frame cap */
    double open;               /* when the cap lets the next one be drawn */
    int frames, draw_w, draw_h; /* since frames_from, and the size of the last (engine_rate) */
    double frames_from;
} Engine;

static Engine E;
static const Backend *B;

/* At most so many frames a second: the user's choice, or the screen's own rate. */
static double fps_cap(void)
{
    static int hz;
    static double asked = -1e9;
    if (E.cfg.fps != FPS_SCREEN) return E.cfg.fps;
    if (now_s() - asked > 2) { /* X11 has to ask the server: not for every frame */
        asked = now_s();
        hz = B->hz();
    }
    return hz > 0 ? hz : 60;
}

static bool screen_mine(const char *id);

static bool own_scene(void) { return KIND_PLAYED(E.kind); } /* a scene or a 3D model: a program of its own hands its frames over */

/* On X11 one surface covers every screen; a scene is drawn on each by itself. None: a surface is one screen. */
static struct { int x, y, w, h; } area[SCREEN_MAX];
static int areas;
static unsigned owed; /* the surfaces, as bits, that haven't shown the wallpaper yet, or the scene's newest frame */

/* Tells the scene which sizes of screens show it. */
static void scene_sizes(void)
{
    static int before[SCREEN_MAX][4];
    int now[SCREEN_MAX][4] = {{0}};
    char ids[SCREEN_MAX][SCREEN_ID];
    int n = B->part ? B->screens(ids, SCREEN_MAX) : 0, w, h;
    areas = 0;
    for (int k = 0; k < n; k++)
        if (screen_mine(ids[k]) && B->part(ids[k], &area[areas].x, &area[areas].y, &area[areas].w, &area[areas].h)) areas++;
    for (int k = 0; k < areas; k++) scene_want(area[k].w, area[k].h);
    for (int i = 0; i < B->outputs() && !areas; i++) if (B->target(i, &w, &h)) {
        scene_want(w, h);
        if (i < SCREEN_MAX) { now[i][2] = w; now[i][3] = h; }
    }
    if (areas) memcpy(now, area, (size_t)areas * sizeof area[0]);
    if (memcmp(now, before, sizeof now)) { memcpy(before, now, sizeof now); owed = ~0u; scene_let_go(); } /* a screen came, went or moved */
}

static int seen[SCREEN_MAX][2]; /* each surface's size when it was last drawn */

static void scene_on(int i, int w, int h, const Frame *f, double now, bool draw) /* on surface i. draw no: only the mouse */
{
    /* A drag that began on the desktop is followed off it. */
    bool on = f->mouse_on > 0 || f->held, click = f->click_age < 2; /* seconds; an older one was seen already */
    for (int k = 0; k < (areas ? areas : 1); k++) {
        int x = areas ? area[k].x : 0, y = areas ? area[k].y : 0, aw = areas ? area[k].w : w, ah = areas ? area[k].h : h;
        if (!draw) { scene_mouse(aw, ah, on ? (f->mouse[0] - x) / aw : -1, on ? (f->mouse[1] - y) / ah : -1); continue; }
        glViewport(x, h - y - ah, aw, ah);
        bool here = (click || f->held) && f->click[0] >= x && f->click[0] < x + aw && f->click[1] >= y && f->click[1] < y + ah;
        scene_draw(aw, ah, on ? (f->mouse[0] - x) / aw : -1, on ? (f->mouse[1] - y) / ah : -1, here ? now - f->click_age : 0, here && f->held, areas ? k : i);
    }
}

/* A 3D model that looks at the mouse draws nothing until that moves, and it is told of it with a frame. */
static void model_mouse(double now)
{
    for (int i = 0; i < B->outputs() && i < SCREEN_MAX; i++) {
        Frame f = {0};
        if (!seen[i][0]) continue;
        B->pointer(i, &f, now);
        scene_on(i, seen[i][0], seen[i][1], &f, now, false);
    }
}

/* The wallpaper as it is now, on surface i (already current), into fbo
   (0: the surface itself). */
static void draw_one(int i, int w, int h, double now, int fbo)
{
    Frame f = {0};
    f.time = E.anim;
    f.phase = phase_at(E.anim);
    f.breath = breath_at(E.anim, E.cfg.breath);
    B->pointer(i, &f, now);
    glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)fbo);
    if (E.kind == KIND_MEDIA) media_draw(fbo, w, h, true);
    else if (own_scene()) scene_on(i, w, h, &f, now, true);
    else shader_draw(E.shader, w, h, &f, pick_scale(E.cfg.resolution));
    if (!fbo && i < SCREEN_MAX) { seen[i][0] = w; seen[i][1] = h; }
    if (!i && !fbo) {
        int s = E.kind == KIND_MEDIA || own_scene() ? 1 : pick_scale(E.cfg.resolution);
        E.frames++;
        E.draw_w = (w + s - 1) / s;
        E.draw_h = (h + s - 1) / s;
    }
    glViewport(0, 0, w, h);
    dim_draw(E.cfg.brightness / 100.0f);
    if (fbo) glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

#define CAP_SLACK 0.25 /* of a frame: how early one may be drawn, as timers and videos aren't exact */

/* On KDE: is every screen this process shows behind a window? */
static bool kwin_hides_all(void)
{
    char ids[SCREEN_MAX][SCREEN_ID];
    int n = kwin_pid() < 0 ? 0 : B->screens(ids, SCREEN_MAX), mine = 0;
    for (int k = 0; k < n; k++) {
        if (!screen_mine(ids[k])) continue;
        if (!kwin_hides(ids[k])) return false;
        mine++;
    }
    return mine > 0;
}

/* Is there a wallpaper of ours on the screens, moving? */
static bool plays(void)
{
    return B && !E.paused && (E.shader || (E.kind == KIND_MEDIA && media_ready()) || (own_scene() && scene_ready()));
}

/* The old wallpaper's last frame on each screen. Only while it plays: a
   paused one has no frames to fade with. */
static void fade_start(bool to_page)
{
    double now = now_s();
    bool any = false;
    fade_stop();
    if (to_page || !plays()) return;
    for (int i = 0; i < B->outputs() && i < FADE_MAX; i++) {
        int w, h;
        if (!B->target(i, &w, &h)) continue;
        int fbo = fade_target(i, w, h); /* drawn again: the last one was swapped away */
        if (fbo < 0) continue;
        draw_one(i, w, h, now, fbo);
        any = true;
    }
    if (any) fade_keep(now);
}

/* Tells the page's helper which screens are this process's. */
static void page_screens_update(void)
{
    char ids[SCREEN_MAX][SCREEN_ID];
    int n = B->screens(ids, SCREEN_MAX), k = 0;
    if (!n) { page_screens(ids, 0); return; } /* a desktop that doesn't name them: all */
    for (int i = 0; i < n; i++)
        if (screen_mine(ids[i]) && k++ != i) memcpy(ids[k - 1], ids[i], SCREEN_ID);
    if (k) page_screens(ids, k); /* none: every screen is unplugged, or about to have its own */
}

/* ---- the next scene or video, made ready while this wallpaper plays on ----------- */

/* As on Windows (src/engine.c), without its timing: here a scene stays on one graphics card. */
#define NEXT_FRAMES 3

static void next_swap(void)
{
    if (KIND_PLAYED(E.next_kind)) scene_swap();
    else media_swap();
}

static void next_drop(void)
{
    if (!E.next) return;
    next_swap();
    if (KIND_PLAYED(E.next_kind)) scene_close();
    else media_close();
    next_swap();
    E.next = false;
}

static void media_sizes(void)
{
    int w, h;
    for (int i = 0; i < B->outputs(); i++) if (B->target(i, &w, &h)) media_size(w, h);
}

static void open_wallpaper(void);

static void next_show(void)
{
    E.next_ready = true;
    open_wallpaper();
}

/* now and then: also what is looked at less often */
static void next_tick(bool now_and_then)
{
    bool ok = true, ready;
    next_swap();
    if (KIND_PLAYED(E.next_kind)) {
        ok = scene_service() == SCENE_PLAYS;
        if (ok && now_and_then) { scene_sizes(); scene_poll(); }
        if (ok) scene_ask(&E.cfg, E.anim, false); /* its first frame, which nobody sees yet */
        ready = scene_ready();
    } else {
        media_service();
        E.next_frames += media_has_frame();
        /* After its first frame a video starts over in the size of the screen, which takes a moment too. */
        ready = media_still() || (media_ready() && E.next_frames >= NEXT_FRAMES) ||
                media_fd() < 0 || now_s() - E.next_since > FADE_WAIT_S; /* what can't be shown is said as before */
    }
    next_swap();
    if (!ok) open_wallpaper(); /* once more, or the stand-in */
    else if (ready || E.paused) next_show(); /* paused: nobody sees the old one move */
}

/* The user, or the timer, chose another wallpaper. */
static void change_wallpaper(void)
{
    if (E.next && !strcmp(E.shown, E.cfg.current)) { next_drop(); return; } /* back to the one that still plays */
    next_drop();
    E.next_kind = kind_of(E.cfg.current);
    E.next_since = now_s();
    E.next_frames = 0;
    if ((KIND_PLAYED(E.next_kind) || E.next_kind == KIND_MEDIA) && !E.stand_in && plays()) {
        next_swap();
        E.next = KIND_PLAYED(E.next_kind) ? scene_open(&E.cfg, E.cfg.current) : media_open(E.cfg.current, E.cfg.fit, false);
        if (E.next && KIND_PLAYED(E.next_kind)) scene_sizes();
        else if (E.next) media_sizes();
        next_swap();
    }
    if (!E.next) open_wallpaper();
}

#define STAND_IN "builtin:aurora" /* the first built-in, for what can't be shown */

static void open_wallpaper(void)
{
    Kind kind = kind_of(E.cfg.current);
    bool ready = E.next_ready;
    if (!ready) next_drop();
    E.next = E.next_ready = false;
    fade_start(kind == KIND_WEB);
    eglMakeCurrent(g_egl_dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, g_egl_ctx); /* GL objects are shared by every surface */
    shader_free(E.shader);
    E.shader = NULL;
    media_close();
    scene_close();
    if (E.page) { page_leave(); E.page_left = now_s(); } /* it stays until the new one has drawn */
    E.kind = kind;
    owed = ~0u;
    E.page = kind == KIND_WEB;
    snprintf(E.shown, sizeof E.shown, "%s", E.cfg.current);
    if (ready) next_swap();
    if (ready && KIND_PLAYED(kind)) scene_again(&E.cfg); /* a setting may have changed meanwhile */
    if (ready && kind == KIND_MEDIA) { media_aloud(E.cfg.own_sound); media_pause(E.paused); }
    E.stand_in = KIND_PLAYED(kind) && !ready && !scene_open(&E.cfg, E.cfg.current);
    if (E.page) fade_stop();
    if (!E.page && E.page_shown) {
        E.page_shown = false;
        B->refresh(); /* our own surfaces again */
    }
    if (E.stand_in) { /* as on Windows; scene.c said why */
        E.kind = KIND_SHADER;
        E.shader = shader_load(STAND_IN);
    } else if (E.kind == KIND_SHADER || E.kind == KIND_CUSTOM_SHADER) {
        E.shader = shader_load(E.cfg.current);
        if (!E.shader) lw_log("could not show %s", E.cfg.current);
    } else if (E.kind == KIND_MEDIA) {
        if (!ready && !media_open(E.cfg.current, E.cfg.fit, E.cfg.own_sound)) lw_log("could not show %s", E.cfg.current);
    } else if (own_scene()) {
        scene_sizes();
    } else if (E.page) {
        page_pause(E.paused);
        page_screens_update();
        if (!page_open(E.cfg.current)) lw_log("could not show %s", E.cfg.current);
    } else {
        lw_log("unknown wallpaper %s", E.cfg.current);
    }
    if (E.screen[0]) lw_log("wallpaper on %s: %s", E.screen, E.cfg.current);
    else lw_log("wallpaper: %s", E.cfg.current);
}

/* Is the chosen wallpaper working? (Settings says so if not.) */
static bool can_draw(void)
{
    if (E.page) return page_running();
    if (own_scene()) return true; /* one that failed has given way to the built-in */
    if (E.kind == KIND_MEDIA) return media_ready() || media_fd() >= 0;
    return E.shader && !E.stand_in;
}

static void draw_on(unsigned which, double now)
{
    if (E.page || (own_scene() && !scene_ready())) return; /* what is on the screens stays until then */
    float fade = fade_opacity(now);
    for (int i = 0; i < B->outputs(); i++) {
        int w, h;
        if (!(which >> i & 1) || !B->begin(i, &w, &h)) continue;
        owed &= ~(1u << i);
        draw_one(i, w, h, now, 0);
        if (fade > 0.0f) fade_draw(i, fade);
        clock_over(w, h);
        B->end(i);
        if (page_old() && !E.page) page_drop_old(); /* the new wallpaper is there */
    }
}

static void draw_all(double now) { draw_on(~0u, now); }

/* A scene's new frame, or a wallpaper chosen while paused, on the screens
   that can take it now; the others get it when they can. */
static void draw_owed(double now)
{
    if (own_scene() && scene_fresh()) { scene_drawn(); owed = ~0u; }
    owed &= (1u << B->outputs()) - 1;
    if (owed && (E.shader || own_scene()) && !B->waiting()) draw_on(owed, now);
}

#define HELD_S 0.5 /* no frame for longer than this: we were held, not just waiting for the screen */

/* The next frame at `due` and then every `interval` seconds; 0 turns the timer off. */
static void arm(int tfd, double interval, double due)
{
    struct itimerspec it = {0};
    if (interval > 0) {
        long ns = (long)(interval * 1e9), first = (long)((due - now_s()) * 1e9);
        if (first > ns) first = ns;
        if (first < 1) first = 1; /* due already; 0 would turn it off */
        it.it_interval.tv_sec = ns / 1000000000L;
        it.it_interval.tv_nsec = ns % 1000000000L;
        it.it_value.tv_sec = first / 1000000000L;
        it.it_value.tv_nsec = first % 1000000000L;
    }
    timerfd_settime(tfd, 0, &it, NULL);
}

/* The lock screen background (-lockbg) shows the lock wallpaper instead. */
static bool lock_bg;

/* Never an empty lock screen: the first built-in for what can't be shown. */
static void lock_builtin(void)
{
    lw_log("the lock screen can't show %s; showing Aurora instead", E.cfg.current);
    snprintf(E.cfg.current, sizeof E.cfg.current, STAND_IN);
}

static void load_config(void)
{
    config_load(&E.cfg);
    if (lock_bg) config_for_lock(&E.cfg);
    if (lock_bg) { /* "same as the desktop" means that screen's own wallpaper, if it has one */
        const char *out = getenv("SWAYLOCK_PLUGIN_OUTPUT_NAME"), *own = out ? screen_wall_of(&E.cfg, out) : NULL;
        if (E.cfg.lock[0]) own = E.cfg.lock;
        if (own) memmove(E.cfg.current, own, strlen(own) + 1);
        /* A page has a program of its own, which the locker gives no way in. */
        Kind k = kind_of(E.cfg.current);
        if (KIND_IN_PAGE(k) || k == KIND_UNKNOWN) lock_builtin();
    }
    if (E.screen[0]) { /* a screen copy shows its screen's own wallpaper */
        const char *w = screen_wall_of(&E.cfg, E.screen);
        E.screen_gone = !w;
        if (w) memmove(E.cfg.current, w, strlen(w) + 1);
    }
}

/* Does this process show the wallpaper on that screen? */
static bool screen_mine(const char *id)
{
    if (lock_bg) return true;                       /* the lock screen: every screen */
    if (E.screen[0]) return !strcmp(id, E.screen);  /* a copy: its own screen only */
    return !screen_wall_of(&E.cfg, id);             /* the engine: the screens without their own */
}

/* Does the backend need a surface there? Not under a page. */
bool screen_wanted(const char *id) { return !E.page_shown && screen_mine(id); }

/* ---- Change wallpaper (rotation), as on Windows (ARCHITECTURE.md) -------- */

/* Starts the wait for the next change again from now. */
static void rot_touch(void) { E.cfg.rot_changed = rot_restart(); }

static bool rotate_now(void)
{
    char next[PATH_LEN];
    bool done = rot_advance(E.cfg.current, next, sizeof next);
    if (done) lw_log("rotation: %s", next);
    return done; /* a pick by the user wins: its SIGHUP is on its way */
}

/* Every poll, but only arithmetic until it's due. A change waits while the
   wallpaper is paused, so it happens when it can be seen. */
static bool rot_due(void)
{
    if (lock_bg || E.screen[0] || !E.cfg.rot_on || !E.cfg.rot_every || E.cfg.rot_count < 2) return false;
    unsigned now = config_minutes();
    if (!E.cfg.rot_changed || now < E.cfg.rot_changed) { rot_touch(); return false; } /* never counted, or the clock went back */
    return now - E.cfg.rot_changed >= (unsigned)E.cfg.rot_every && !E.paused;
}

/* ---- New version notice --------------------------------------------------- */

/* Runs livewall again with these arguments, next to the engine. */
static pid_t spawn_self(const char *a, const char *b, const char *c)
{
    const char *exe = self_exe();
    pid_t pid = fork();
    if (pid != 0) return pid;
    sigset_t none;
    sigemptyset(&none);
    sigprocmask(SIG_SETMASK, &none, NULL);
    execl(exe, "livewall", a, b, c, (char *)NULL);
    _exit(127);
}

/* ---- A wallpaper per screen: one copy of livewall for each such screen,
        as on Windows (ARCHITECTURE.md "A wallpaper per screen") ----------- */

typedef struct {
    char id[SCREEN_ID];
    pid_t pid;
    double starts[3]; /* the last three starts: at most 3 a minute */
} Copy;
static Copy copies[SCREEN_MAX];

/* Starts the copies that are wanted and stops the others. Called on every
   poll: only string compares until something changed. */
static void copies_sync(double now)
{
    int st;
    for (pid_t p; (p = waitpid(-1, &st, WNOHANG)) > 0; ) { /* copies, helpers and -update */
        page_reaped(p, st);
        for (int i = 0; i < SCREEN_MAX; i++)
            if (copies[i].pid == p) {
                copies[i].pid = 0;
                lw_log("the wallpaper on %s stopped", copies[i].id);
            }
    }
    char ids[SCREEN_MAX][SCREEN_ID];
    int n = B->screens(ids, SCREEN_MAX);
    for (int i = 0; i < SCREEN_MAX; i++) { /* stop the ones no longer wanted */
        Copy *c = &copies[i];
        if (!c->id[0]) continue;
        bool connected = false;
        for (int k = 0; k < n; k++) connected |= !strcmp(ids[k], c->id);
        if (!connected || !screen_wall_of(&E.cfg, c->id)) {
            if (c->pid > 0) kill(c->pid, SIGTERM);
            memset(c, 0, sizeof *c);
        }
    }
    for (int k = 0; k < n; k++) { /* start the missing ones */
        if (!screen_wall_of(&E.cfg, ids[k])) continue;
        Copy *c = NULL, *free_slot = NULL;
        for (int i = 0; i < SCREEN_MAX && !c; i++) {
            if (!strcmp(copies[i].id, ids[k])) c = &copies[i];
            else if (!copies[i].id[0] && !free_slot) free_slot = &copies[i];
        }
        if (!c && !(c = free_slot)) continue;
        if (!c->id[0]) memcpy(c->id, ids[k], SCREEN_ID);
        if (c->pid > 0 || (c->starts[0] > 0 && now - c->starts[0] < 60)) continue; /* running, or 3 starts in the last minute */
        memmove(c->starts, c->starts + 1, 2 * sizeof c->starts[0]);
        c->starts[2] = now;
        c->pid = spawn_self("-screen", c->id, E.user_paused ? "1" : "0");
    }
}

static void copies_signal(int sig)
{
    for (int i = 0; i < SCREEN_MAX; i++)
        if (copies[i].pid > 0) kill(copies[i].pid, sig);
}

/* A copy ends when its screen is unplugged or has no wallpaper of its own. */
static bool copy_done(void)
{
    if (E.screen_gone) return true;
    char ids[SCREEN_MAX][SCREEN_ID];
    int n = B->screens(ids, SCREEN_MAX);
    for (int k = 0; k < n; k++)
        if (!strcmp(ids[k], E.screen)) return false;
    return true;
}

/* lockbg: run as the background of a screen locker (swaylock-plugin runs us
   inside its own small Wayland server). No single-instance lock, no
   autostart, and we exit when the locker closes its server on unlock. */
static int engine_run(bool lockbg, bool startup, const char *screen, bool paused)
{
    lock_bg = lockbg;
    crash_watch(lockbg ? "lock" : screen ? "screen" : "engine");
    if (screen) {
        snprintf(E.screen, sizeof E.screen, "%s", screen);
        E.user_paused = paused;
        prctl(PR_SET_PDEATHSIG, SIGTERM); /* ends with the engine, even if it crashes */
        if (getppid() == 1) return 0;
    }
    /* Block the signals we read through signalfd before anything starts a
       thread: threads (the graphics driver makes several) inherit the mask, and
       one that doesn't block SIGUSR1 would take "pause" and end the process. */
    sigset_t set;
    sigemptyset(&set);
    sigaddset(&set, SIGHUP); sigaddset(&set, SIGTERM); sigaddset(&set, SIGINT);
    sigaddset(&set, SIGUSR1); sigaddset(&set, SIGUSR2); sigaddset(&set, SIGURG);
    sigprocmask(SIG_BLOCK, &set, NULL);
    if (!lockbg && !screen) {
        if (engine_pid(NULL) > 0) return 0; /* already running: nothing to do */
        if (!engine_lock()) return 0;
        bool first = !config_load(&E.cfg);
        if (first) config_save(&E.cfg);
        if (first && E.cfg.autostart) set_autostart(true);
    }
    load_config();
    if (E.screen_gone) return 0;
    /* Change wallpaper "at each sign-in": once, before the first picture. */
    if (startup && !lockbg && !screen && E.cfg.rot_on && !E.cfg.rot_every && E.cfg.rot_count >= 2 && rotate_now()) load_config();

    /* swaylock-plugin hands its background a connection instead of a name. */
    const char *wl = getenv(lockbg && getenv("WAYLAND_SOCKET") ? "WAYLAND_SOCKET" : "WAYLAND_DISPLAY"), *x = getenv("DISPLAY");
    B = NULL;
    if (wl && *wl && wayland_backend.init()) B = &wayland_backend;
    else if (!lockbg && x && *x && x11_backend.init()) B = &x11_backend;
    if (!B) {
        fprintf(stderr, "livewall: can't draw behind the desktop here (see ~/.config/livewall/livewall.log)\n");
        lw_log("no usable desktop (needs Wayland with layer-shell, or X11)");
        return 1;
    }

    int sfd = signalfd(-1, &set, SFD_CLOEXEC);
    int tfd = timerfd_create(CLOCK_MONOTONIC, TFD_CLOEXEC);

    open_wallpaper();
    if (lockbg && !can_draw()) {
        lock_builtin();
        open_wallpaper();
    }
    E.last = now_s();
    E.app = -1;
    if (!lockbg && !screen) tray_open(&E.cfg);
    if (!lockbg && B == &wayland_backend) kwin_open(E.screen);
    bool hidden = false; /* a window covers the whole desktop, whatever "pause when covered" says */
    double due = E.last; /* when the next frame is */
    double next_poll = 0, next_update = E.last + 180; /* as on Windows: 3 minutes after start, then every 6 hours */
    int timer_on = -1; /* -1: neither, it has to be set again */
    bool quit = false;

    while (!quit) {
        double now = now_s();
        if (now >= next_poll) {
            hidden = (E.cfg.pause_covered || E.cfg.clock) && (B->covered() || kwin_hides_all());
            bool covered = E.cfg.pause_covered && hidden;
            bool battery = E.cfg.pause_battery && on_battery();
            int app = lockbg ? -1 : app_in_front(&E.cfg, B);
            bool p = E.user_paused || covered || battery || app >= 0;
            if (p != E.paused || app != E.app) {
                E.paused = p;
                E.app = app;
                if (p) fade_stop(); /* paused mid-fade: the next frame shows the new one alone */
                if (E.kind == KIND_MEDIA) media_pause(p);
                page_pause(p);
                lw_log(p ? "paused%s%s%s%s%s%s" : "running", E.user_paused ? " (by you)" : "",
                       covered ? " (desktop covered)" : "", battery ? " (on battery)" : "",
                       app >= 0 ? " (" : "", app >= 0 ? E.cfg.app_label[app] : "", app >= 0 ? " in use)" : "");
            }
            if (!screen && !lockbg) {
                EngineState st = !can_draw() ? ENGINE_ERROR : E.user_paused ? ENGINE_PAUSED : covered ? ENGINE_COVERED :
                                 battery ? ENGINE_BATTERY : app >= 0 ? ENGINE_APP : ENGINE_RUNNING;
                engine_say(st);
                tray_state(st, E.user_paused);
            }
            if (rot_due() && rotate_now()) {
                load_config();
                tray_config();
                change_wallpaper();
                if (E.kind == KIND_MEDIA) media_pause(E.paused);
                timer_on = -1;
                if (E.shader) draw_all(now);
            }
            if (!lockbg && !screen && now >= next_update) {
                next_update = now + 6 * 3600;
                if (E.cfg.update_check) spawn_self("-update", NULL, NULL);
            }
            if (own_scene()) {
                scene_sizes();
                scene_poll();
                if (scene_service() == SCENE_ENDED) open_wallpaper(), timer_on = -1; /* it couldn't even start */
            }
            if (E.next) { next_tick(true); timer_on = -1; }
            if (E.page) page_screens_update(); /* one was plugged in, or got its own wallpaper */
            else if (page_old() && now - E.page_left > FADE_WAIT_S) page_drop_old(); /* the new one never drew */
            if (screen && copy_done()) break;
            if (!screen && !lockbg) copies_sync(now);
            next_poll = now + 0.5;
        }
        /* Shaders tick on a timer; media draws when mpv has a new frame.
           The timer is off while paused or while the compositor holds us. */
        /* While fading, media ticks too: a picture has no more frames to come. */
        bool want_timer = !E.paused && (E.shader || (own_scene() && scene_moves()) || fade_on() || E.next) && !B->waiting();
        if (want_timer != timer_on) {
            /* On Wayland it goes off and on around every frame, so it goes on
               from when the next frame is due: starting over here would add the
               compositor's answer time to every frame (24 a second for 30). */
            arm(tfd, want_timer ? 1.0 / fps_cap() : 0, due);
            timer_on = want_timer;
            if (want_timer && now - E.last > HELD_S) E.last = now; /* paused or hidden: the animation stood still */
        }

        /* The clock is the engine's alone, and goes on while the wallpaper is paused. */
        bool mine = !lockbg && !screen, over = mine && clock_poll(&E.cfg, B, !hidden);
        if (!B->dispatch(false)) break;
        if (own_scene()) scene_ask(&E.cfg, E.anim, false);
        struct pollfd pf[8 + SCREEN_MAX] = {{B->fd(), POLLIN, 0}, {sfd, POLLIN, 0}, {tfd, POLLIN, 0}, {media_fd(), POLLIN, 0}, {page_fd(), POLLIN, 0},
                               {tray_fd(), tray_events(), 0}, {kwin_fd(), kwin_events(), 0}, {clock_fd(), POLLIN, 0}}; /* -1: not polled */
        /* While a scene plays, its frames are taken with the next tick: no waking up for each. */
        int scenes = own_scene() && (E.paused || !scene_ready()) ? scene_fds(pf + 8) : 0;
        bool scene_said = false;
        double wake = next_poll;
        if (E.held && E.kind == KIND_MEDIA && !E.paused && !B->waiting()) wake = fmin(wake, E.open - CAP_SLACK / fps_cap());
        if (mine) wake = fmin(wake, now + clock_wait());
        int timeout = (int)((wake - now) * 1000) + 1;
        if (poll(pf, 8 + (nfds_t)scenes, timeout < 1 ? 1 : timeout) < 0 && errno != EINTR) break;
        now = now_s();

        /* A closed connection (the desktop or the locker went away) ends the
           loop; without this, poll() would report it forever and spin. */
        if ((pf[0].revents & (POLLIN | POLLHUP | POLLERR)) && !B->dispatch(true)) break;
        if (pf[1].revents & POLLIN) {
            struct signalfd_siginfo si;
            if (read(sfd, &si, sizeof si) == sizeof si) {
                if (!screen && !lockbg && si.ssi_signo != SIGTERM && si.ssi_signo != SIGINT && si.ssi_signo != SIGURG)
                    copies_signal((int)si.ssi_signo); /* reload, pause and resume reach every screen */
                if (si.ssi_signo == SIGHUP) {
                    char old[PATH_LEN];
                    Fit old_fit = E.cfg.fit;
                    bool old_rot = E.cfg.rot_on;
                    int old_every = E.cfg.rot_every, old_fps = E.cfg.fps;
                    bool old_net = E.cfg.web_internet;
                    snprintf(old, sizeof old, "%s", E.cfg.current);
                    load_config();
                    tray_config();
                    B->refresh();
                    /* The user chose a wallpaper or changed the timing: a full wait from now. */
                    if (!lock_bg && !screen && E.cfg.rot_on && (strcmp(old, E.cfg.current) || !old_rot || old_every != E.cfg.rot_every))
                        rot_touch();
                    if (strcmp(old, E.cfg.current)) change_wallpaper();
                    else if ((!E.page && !can_draw()) || /* or try again: the file may be repaired */
                        (E.kind == KIND_MEDIA && old_fit != E.cfg.fit) ||
                        /* a page is given these when it starts, as on Windows */
                        (E.page && (old_fps != E.cfg.fps || old_net != E.cfg.web_internet))) open_wallpaper();
                    else if (E.page) page_reload();
                    else if (own_scene()) scene_again(&E.cfg);
                    if (E.kind == KIND_MEDIA) { media_aloud(E.cfg.own_sound); media_pause(E.paused); }
                    timer_on = -1; /* re-arm with the new fps */
                    next_poll = 0;
                    if (own_scene()) scene_sizes(); /* refresh() may have moved the surface */
                    if (E.shader || own_scene()) draw_all(now);
                } else if (si.ssi_signo == SIGUSR1) { E.user_paused = true; next_poll = 0; }
                else if (si.ssi_signo == SIGUSR2) { E.user_paused = false; next_poll = 0; }
                else if (si.ssi_signo == SIGURG) { /* Settings is open: how many frames since it last asked? */
                    double since = now - E.frames_from;
                    if (since > 0.4) {
                        engine_rate_say(since < 3 && !E.paused ? (int)(E.frames / since + 0.5) : 0, E.draw_w, E.draw_h);
                        E.frames = 0;
                        E.frames_from = now;
                    }
                }
                else quit = true;
            }
        }
        if (pf[2].revents & POLLIN) {
            uint64_t ticks;
            if (read(tfd, &ticks, sizeof ticks) > 0 && !E.paused) {
                E.anim += (now - E.last) * (breathes(E.shown) || E.kind == KIND_SCENE ? 100 : E.cfg.speed) / 100.0;
                E.last = now;
                due += 1.0 / fps_cap();
                if (due < now) due = now + 1.0 / fps_cap(); /* fell behind: no rush to catch up */
                if (E.next) next_tick(false);
                if (own_scene()) { /* the frame asked for a tick ago, then the next */
                    scene_said = scene_service() == SCENE_ENDED;
                    if (fade_on()) owed = ~0u;
                    draw_owed(now);
                    if (E.kind == KIND_MODEL) model_mouse(now);
                    scene_ask(&E.cfg, E.anim, true);
                }
                bool there = E.kind == KIND_MEDIA ? media_ready() : !own_scene() || scene_ready();
                if (there && !own_scene()) draw_all(now);
                else if (there) {}
                else if (fade_late(now)) fade_stop(); /* the new one never drew */
            }
        }
        if (pf[3].revents & (POLLIN | POLLHUP | POLLERR)) {
            media_service();
        }
        /* A frame that comes while paused or hidden is kept: a picture has only the one. */
        if (E.kind == KIND_MEDIA && !E.paused && !B->waiting()) {
            if (media_has_frame() || (media_still() && B->missed && B->missed())) E.held = true;
            if (E.held && media_ready() && now >= E.open - CAP_SLACK / fps_cap()) {
                E.held = false;
                E.open += 1.0 / fps_cap(); /* in step with the cap, not with when this one came: else 15 would give 20 */
                /* A slower video, or a pause: one frame of leeway, no more. With none, the
                   frames after a late one would count as early, and be dropped. */
                E.open = fmax(E.open, now - 1.0 / fps_cap());
                draw_all(now);
            }
        }
        for (int i = 0; i < scenes; i++) if (pf[8 + i].revents && !scene_said) scene_said = scene_service() == SCENE_ENDED;
        if (scene_said) { open_wallpaper(); timer_on = -1; next_poll = 0; }
        else if (E.paused || (own_scene() && !scene_moves())) draw_owed(now);
        if (pf[4].revents & (POLLIN | POLLHUP | POLLERR) && pf[4].fd == page_fd()) { /* not one that was closed just now */
            PageEvent ev = page_service();
            if (ev != PAGE_NOTHING) {
                page_drop_old();
                E.page_shown = ev == PAGE_SHOWN;
                B->refresh(); /* shown: our surfaces go, the page covers them */
            }
        }
        if (pf[6].revents && kwin_service()) next_poll = 0;
        if (pf[7].revents && clock_fd() >= 0) over |= clock_service(B);
        if (over && (E.shader || (E.kind == KIND_MEDIA && media_ready()) || own_scene())) draw_all(now); /* it is drawn into the wallpaper here */
        /* The next one is written to config.ini; read it as any other choice. */
        if (pf[5].revents && tray_service() && rotate_now()) kill(getpid(), SIGHUP);
    }

    if (!screen) {
        copies_signal(SIGTERM);
        lw_log("exiting");
    }
    tray_close();
    kwin_close();
    clock_close(B);
    media_close();
    next_drop();
    scene_close();
    page_close();
    B->shutdown();
    return 0;
}

/* ---- -snapshot ---------------------------------------------------------- */

static int snapshot_page(const char *id, const char *out, double at, int w, int h)
{
    char why[512];
    if (!page_usable(why, sizeof why)) { fprintf(stderr, "livewall: %s\n", why); return 1; }
    int r = page_snapshot(id, out, at, w, h);
    if (r) fprintf(stderr, "livewall: no picture of the page (see ~/.config/livewall/livewall.log)\n");
    return r;
}

/* first: a 3D model as every one starts, not as the user set it up: its picture in the library */
static int snapshot(const char *id, const char *out, double at, int w, int h, bool first)
{
    Kind k = kind_of(id);
    if (k == KIND_UNKNOWN) { fprintf(stderr, "livewall: unknown wallpaper %s\n", id); return 1; }
    if (k == KIND_WEB) return snapshot_page(id, out, at, w, h);
    if (!egl_offscreen()) {
        fprintf(stderr, "livewall: no OpenGL ES available\n");
        return 1;
    }
    GLuint fbo, tex;
    glGenFramebuffers(1, &fbo);
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) { fprintf(stderr, "livewall: no framebuffer\n"); return 1; }

    bool ok = false;
    if (k == KIND_MEDIA) {
        if (media_open(id, FIT_COVER, false)) {
            bool seeked = at <= 0.0;
            double until = now_s() + 10.0;
            while (now_s() < until && !ok) {
                struct pollfd pf = {media_fd(), POLLIN, 0};
                poll(&pf, 1, 100);
                media_service();
                if (media_has_frame()) {
                    if (!seeked) { media_pause(true); media_seek(at); seeked = true; continue; } /* paused: exactly that frame */
                    media_draw((int)fbo, w, h, true); /* drawn like the live wallpaper; the rows are turned over below */
                    ok = true;
                }
            }
            if (!ok) fprintf(stderr, "livewall: no frame from the video helper (see ~/.config/livewall/livewall.log)\n");
        } else {
            fprintf(stderr, "livewall: can't open %s\n", id);
        }
    } else if (KIND_PLAYED(k)) {
        config_load(&E.cfg); /* as the user set it up */
        if (first) {
            E.cfg.pages[0] = 0;
            E.cfg.speed = 100;
            E.cfg.look = E.cfg.resolution = 0;
        }
        if (lock_bg) config_for_lock(&E.cfg);
        ok = scene_snapshot(&E.cfg, id, at, w, h, (int)fbo);
        if (!ok) fprintf(stderr, "livewall: it can't be shown (see ~/.config/livewall/livewall.log)\n");
    } else {
        Shader *s = shader_load(id);
        if (s) {
            Frame f = {0};
            f.time = at;
            f.phase = phase_at(at);
            f.breath = breath_at(at, BREATH_CALM);
            fake_mouse(&f, w, h, at);
            glBindFramebuffer(GL_FRAMEBUFFER, fbo);
            shader_draw(s, w, h, &f, 1);
            ok = true;
        } else {
            fprintf(stderr, "livewall: shader error (see ~/.config/livewall/livewall.log)\n");
        }
    }
    if (!ok) return 1;

    uint8_t *px = malloc((size_t)w * h * 4), *flip = malloc((size_t)w * h * 4);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px);
    for (int y = 0; y < h; y++) {
        memcpy(flip + (size_t)y * w * 4, px + (size_t)(h - 1 - y) * w * 4, (size_t)w * 4);
        for (int x = 0; x < w; x++) flip[((size_t)y * w + x) * 4 + 3] = 255;
    }
    ok = png_write(out, flip, w, h);
    free(px);
    free(flip);
    media_close();
    return ok ? 0 : 1;
}

/* livewall -check <shader or 3D model>: can it be shown? Prints why not, for its
   author and for Settings. */
static int check(const char *file)
{
    char why[200];
    if (kind_of(file) == KIND_MODEL) {
        if (model_check(file, why, sizeof why)) return 0;
        puts(why);
        return 1;
    }
    if (kind_of(file) != KIND_CUSTOM_SHADER) { puts("not a shader or a 3D model"); return 1; }
    if (!egl_offscreen()) {
        puts("the graphics driver isn't available");
        return 1;
    }
    Shader *s = shader_load(file);
    if (!s) { puts(shader_why()); return 1; }
    shader_free(s);
    return 0;
}

/* ---- lock screen -------------------------------------------------------- */
/* livewall never asks for or checks a password: locking is always done by a
   real screen locker. With swaylock-plugin the locker draws the password
   box over livewall (run as its background with -lockbg); otherwise the
   desktop's own lock screen is used. */

static int lock_now(int argc, char **argv)
{
    const char *wl = getenv("WAYLAND_DISPLAY");
    if (wl && *wl && on_path("swaylock-plugin")) {
        static char exe[PATH_MAX], cmd[PATH_MAX * 4 + 32];
        char *o = cmd;
        ssize_t len = readlink("/proc/self/exe", exe, sizeof exe - 1);
        if (len <= 0) return 1;
        exe[len] = 0;
        /* swaylock-plugin runs --command through the shell: quote our path. */
        *o++ = '\'';
        for (const char *s = exe; *s; s++) {
            if (*s == '\'') { memcpy(o, "'\\''", 4); o += 4; }
            else *o++ = *s;
        }
        snprintf(o, sizeof cmd - (size_t)(o - cmd), "' -lockbg");
        char *args[64];
        int n = 0;
        args[n++] = "swaylock-plugin";
        for (int i = 2; i < argc && n < 60; i++) args[n++] = argv[i]; /* e.g. -f to return at once */
        /* It gives each program one connection, so a wallpaper per screen
           takes a program per screen. */
        static Config c;
        config_load(&c);
        args[n++] = !c.lock[0] && c.screen_count ? "--command-each" : "--command";
        args[n++] = cmd;
        args[n] = NULL;
        execvp(args[0], args);
        perror("livewall: swaylock-plugin");
    }
    fprintf(stderr, "livewall: locking with your desktop's own lock screen. For the live wallpaper on the\n"
                    "lock screen (Sway, Hyprland and similar), install swaylock-plugin: see docs/LINUX.md.\n");
    execlp("loginctl", "loginctl", "lock-session", (char *)NULL);
    perror("livewall: loginctl");
    return 1;
}

/* ---- -update: the once-a-day version check (Windows: update.c) ------------ */

#define RELEASES_API "https://api.github.com/repos/manndevani/LiveWallpaper/releases/latest"
#define RELEASES_PAGE "https://github.com/manndevani/LiveWallpaper/releases/latest"

/* The top-level "tag_name" of GitHub's answer. */
static bool tag_name(const char *t, char *out, size_t cap)
{
    const char *k = strstr(t, "\"tag_name\"");
    if (!k) return false;
    k += 10;
    while (*k == ' ' || *k == ':' || *k == '\t' || *k == '\n' || *k == '\r') k++;
    if (*k++ != '"') return false;
    size_t o = 0;
    while (*k && *k != '"' && o < cap - 1) {
        if (*k < 0x20 || *k > 0x7e || *k == '\\') return false; /* a version number is plain ASCII */
        out[o++] = *k++;
    }
    out[o] = 0;
    return *k == '"';
}

typedef struct { unsigned day; char latest[16]; bool told; } UpdateNote;

static void update_fn(Config *c, void *arg)
{
    UpdateNote *u = arg;
    c->update_checked = u->day;
    if (u->latest[0]) snprintf(c->update_latest, sizeof c->update_latest, "%s", u->latest);
    if (u->told) snprintf(c->update_told, sizeof c->update_told, "%s", u->latest);
}

/* now: livewall -updates check, asked by the user: at once, whatever the
   setting and the last check, and says what it found. */
static int update_run(bool now)
{
    static char body[512 << 10];
    Config c;
    signal(SIGCHLD, SIG_DFL);
    config_load(&c);
    if (!now && !c.update_check) return 0;          /* turned off: livewall -updates off */
    unsigned day = config_day();
    if (!now && c.update_checked == day) return 0;  /* once a day is plenty */
    char *curl[] = {"curl", "-fsSL", "--max-time", "20", "-H", "Accept: application/vnd.github+json", RELEASES_API, NULL};
    char *wget[] = {"wget", "-q", "-T", "20", "-O", "-", "--header=Accept: application/vnd.github+json", RELEASES_API, NULL};
    if (!run_capture(curl, body, sizeof body, NULL) && !run_capture(wget, body, sizeof body, NULL)) {
        lw_log("update check: no answer from GitHub (offline, or neither curl nor wget is installed)");
        if (now) fprintf(stderr, "livewall: couldn't reach GitHub to check (offline, or neither curl nor wget is installed)\n");
        return 1; /* try again at the next round */
    }
    UpdateNote u = {.day = day};
    char tag[32];
    unsigned ver = tag_name(body, tag, sizeof tag) ? version_parse(tag) : 0;
    if (ver) snprintf(u.latest, sizeof u.latest, "%u.%u.%u", ver >> 16, (ver >> 8) & 255, ver & 255);
    if (now) {
        if (!ver) fprintf(stderr, "livewall: GitHub's answer had no version in it\n");
        else if (ver > version_parse(LW_VERSION)) printf("Version %s is out. You have %s. Get it from %s\n", u.latest, LW_VERSION, RELEASES_PAGE);
        else printf("You have the latest version (%s)\n", LW_VERSION);
        u.told = ver > version_parse(LW_VERSION); /* seen now: no notification about it later */
    } else if (ver > version_parse(LW_VERSION) && version_parse(c.update_told) < ver) {
        char text[256];
        snprintf(text, sizeof text, "Version %s is ready. You have %s. Get it from github.com/manndevani/LiveWallpaper/releases",
                 u.latest, LW_VERSION);
        char *note[] = {"notify-send", "-a", "livewall", "A new version of livewall is out", text, NULL};
        char sink[64];
        u.told = on_path("notify-send") && run_capture(note, sink, sizeof sink, NULL);
        lw_log("new version %s (you have %s)%s", u.latest, LW_VERSION, u.told ? "" : "; no desktop notification (notify-send missing or failed)");
    }
    config_edit(update_fn, &u);
    return now && !ver ? 1 : 0;
}

/* ---- commands ----------------------------------------------------------- */

/* "dunes" -> builtin:dunes; a relative file or folder -> its full path. A Wallpaper
   Engine or Lively package (its folder, its project.json or LivelyInfo.json,
   or a .zip of it) -> the video, GIF or picture it shows (import.c), as
   Windows adds one. False, with the reason said, for a package livewall
   can't show. */
static bool resolve_id(const char *arg, char *id, size_t n)
{
    if (!strchr(arg, '/') && !strchr(arg, '.') && strncmp(arg, "builtin:", 8) && access(arg, F_OK)) {
        snprintf(id, n, "builtin:%s", arg); /* a plain word that isn't a file or folder here */
        return true;
    }
    if (arg[0] != '/' && strncmp(arg, "builtin:", 8)) {
        char *abs = realpath(arg, NULL);
        snprintf(id, n, "%s", abs ? abs : arg);
        free(abs);
    } else snprintf(id, n, "%s", arg);
    if (!strncmp(id, "builtin:", 8)) return true;
    char file[PATH_LEN], why[256];
    switch (import_resolve(id, file, sizeof file, why, sizeof why)) {
    case IMPORT_OK: snprintf(id, n, "%s", file); return true;
    case IMPORT_NONE: return true;
    default: {
        const char *name = strrchr(arg, '/');
        fprintf(stderr, "livewall can't show %s: %s.\n", name && name[1] ? name + 1 : arg, why);
        return false;
    }
    }
}

/* May id become a wallpaper? Says why not. */
static bool can_show(const char *id, const char *as_typed)
{
    char why[512];
    Kind k = kind_of(id);
    if (k == KIND_UNKNOWN) { fprintf(stderr, "livewall: don't know how to show %s\n", as_typed); return false; }
    if (k == KIND_WEB && !page_usable(why, sizeof why)) { fprintf(stderr, "livewall: %s\n", why); return false; }
    if (k == KIND_WEB) puts("This is a web page: it runs its own code while it is on. It can't use the internet unless you\n"
                            "allow it (livewall -web-internet on). Only use pages you trust.");
    return true;
}

static int breath_named(const char *name)
{
    static const char *names[BREATHS] = {"calm", "box", "4-7-8"};
    for (int i = 0; i < BREATHS; i++)
        if (!strcasecmp(name, names[i])) return i;
    if (strcmp(name, "same")) fprintf(stderr, "livewall: the rhythms are calm, box and 4-7-8\n");
    return -1;
}

static int look_typed(const char *name)
{
    int i = look_named(name);
    if (i < 0 && strcmp(name, "same")) fprintf(stderr, "livewall: the looks are studio, dots, letters, pencil and pixels\n");
    return i;
}

static void usage(void)
{
    puts("livewall " LW_VERSION " - live wallpaper\n\n"
         "  livewall                     start the wallpaper\n"
         "  livewall -settings           open the Settings window\n"
         "  livewall -set <id|file>      switch wallpaper (see -list), or a video, GIF, picture, 3D model (.glb),\n"
         "                               web page (.html) or .glsl file, or a Wallpaper Engine or Lively wallpaper (its folder or archive)\n"
         "  livewall -list               show the built-in wallpapers and your library\n"
         "  livewall -speed <10-400>     animation speed in percent\n"
         "  livewall -brightness <10-100>\n"
         "  livewall -breathing calm|box|4-7-8   Halo's rhythm: 5 s in and 5 out; 4 in, hold, out, hold; 4 in, hold 7, 8 out\n"
         "  livewall -fps <1-240|screen> frame rate cap; screen: as many as the screen shows\n"
         "  livewall -fit cover|contain|stretch   for videos and pictures\n"
         "  livewall -pause / -resume\n"
         "  livewall -autostart on|off   start with the desktop\n"
         "  livewall -quit               stop the wallpaper\n"
         "  livewall -lock [-f]          lock now, with the live wallpaper if swaylock-plugin is installed\n"
         "                               (-f: return right away; use it from swayidle or hypridle)\n"
         "  livewall -lock-set <id|file|same>   the lock screen wallpaper (same = as the desktop)\n"
         "  livewall -lock-speed / -lock-brightness / -lock-breathing / -lock-look <value|same>   the lock screen's own\n"
         "                               (same = as the desktop)\n"
         "  livewall -lock-picture [out.png] [WxH]   a still picture of it, for swaylock -i or hyprlock\n"
         "  livewall -snapshot <id|file> <out.png> [seconds] [WxH]\n"
         "  livewall -check <file>       can this shader be shown? Says why not\n"
         "\nA wallpaper per screen:\n"
         "  livewall -screens            show the screens and their wallpapers\n"
         "  livewall -set <id|file> -screen <name>   just this screen (e.g. DP-1)\n"
         "  livewall -set same -screen <name>        back to the wallpaper of the others\n"
         "  (a plain -set puts one wallpaper on every screen)\n"
         "\n3D models:\n"
         "  livewall -look studio|dots|letters|pencil|pixels   how every model is drawn\n"
         "  livewall -model              how this model is set up: movement, size, place, light, scene\n"
         "  livewall -model <setting> <value>     change one (-model <setting> default: put it back)\n"
         "  livewall -model reset        put them all back\n"
         "                               (add -screen <name> for a screen with its own wallpaper)\n"
         "  livewall -lock-model <setting> <value|same>   the lock screen's own (-lock-model reset: all as the desktop)\n"
         "\nChange wallpaper by itself:\n"
         "  livewall -change             show the list and the timing\n"
         "  livewall -change add|remove <id|file>\n"
         "  livewall -change on|off\n"
         "  livewall -change every <minutes>|signin\n"
         "  livewall -change order|shuffle\n"
         "  livewall -change next        the next one now\n"
         "\nWeb pages (they need WebKitGTK) and scenes:\n"
         "  livewall -page               the settings the wallpaper comes with, and their values\n"
         "  livewall -page <setting> <value>      change one (-page <setting> default: put it back)\n"
         "  livewall -page reset         put them all back\n"
         "                               (add -screen <name> for a screen with its own wallpaper)\n"
         "  livewall -web-internet on|off   let web pages use the internet (off: they can't)\n"
         "  livewall -sound on|off          play the sound that comes with a video, scene or web page\n"
         "  livewall -react-to-sound on|off let pages and scenes move with the sound this PC plays\n"
         "  livewall -show-playing on|off   let scenes show the song another app plays\n"
         "  livewall -ultra on|off       Ultra glow for scenes made for it (uses more graphics power)\n"
         "\nA clock on top of the wallpaper:\n"
         "  livewall -clock              show its settings\n"
         "  livewall -clock off|bold|thin|hands|small\n"
         "  livewall -clock size <50-200>           in percent\n"
         "  livewall -clock place <across> <down>   its middle, in percent of the screen (0 0: top left)\n"
         "  livewall -clock screen <name|main>      which screen it is on (see -screens)\n"
         "  livewall -clock reset        its own place again, on the main screen\n"
         "\nPause while a program is in front (X11, Sway, Hyprland):\n"
         "  livewall -pause-apps         show the list\n"
         "  livewall -pause-apps add|remove <program>   e.g. blender, steam\n"
         "\n  livewall -updates on|off     the once-a-day check for a new version (asks GitHub)\n"
         "  livewall -updates check      check for a new version now\n"
         "  livewall -report [open]      the newest report of livewall stopping unexpectedly\n"
         "                               (open: a GitHub page with it filled in, sent only if you press Submit)");
}

static int set_and_reload(Config *c);

static void show_rotation(const Config *c)
{
    printf("Change wallpaper: %s, ", c->rot_on ? "on" : "off");
    if (c->rot_every) printf("every %d minute%s", c->rot_every, c->rot_every == 1 ? "" : "s");
    else printf("at each sign-in");
    printf(", %s\n", c->rot_shuffle ? "shuffled" : "in order");
    for (int i = 0; i < c->rot_count; i++) printf("%s %s\n", strcmp(c->current, c->rot[i]) ? " " : "*", c->rot[i]);
    if (c->rot_count < 2) puts("Add at least two wallpapers: livewall -change add <id|file>");
}

static int change_cmd(Config *c, int argc, char **argv)
{
    const char *a = argc > 2 ? argv[2] : "";
    char id[PATH_LEN];
    if (!*a) { show_rotation(c); return 0; }
    if (!strcmp(a, "on") || !strcmp(a, "off")) c->rot_on = !strcmp(a, "on");
    else if (!strcmp(a, "order") || !strcmp(a, "shuffle")) c->rot_shuffle = !strcmp(a, "shuffle");
    else if (!strcmp(a, "every") && argc > 3) {
        if (!strcmp(argv[3], "signin")) c->rot_every = 0;
        else {
            int m = atoi(argv[3]);
            /* 5: the shortest choice in Settings on Windows. Times are kept in whole
               minutes (as on Windows), so a shorter wait could end up to a minute early. */
            if (m < 5 || m > 60 * 24 * 7) { fprintf(stderr, "livewall: every 5 to 10080 minutes, or signin\n"); return 1; }
            c->rot_every = m;
        }
    } else if ((!strcmp(a, "add") || !strcmp(a, "remove")) && argc > 3) {
        if (!resolve_id(argv[3], id, sizeof id)) return 1;
        int at = rot_index(c, id);
        if (!strcmp(a, "add")) {
            if (!can_show(id, argv[3])) return 1;
            if (at < 0 && c->rot_count >= ROT_MAX) { fprintf(stderr, "livewall: the list holds %d wallpapers\n", ROT_MAX); return 1; }
            if (at < 0) snprintf(c->rot[c->rot_count++], PATH_LEN, "%s", id);
            if (strncmp(id, "builtin:", 8)) lib_add(c, id);
        } else if (at >= 0) {
            memmove(c->rot[at], c->rot[at + 1], (size_t)(c->rot_count - at - 1) * PATH_LEN);
            c->rot_count--;
        }
    } else if (!strcmp(a, "next")) {
        const char *n = rot_next(c);
        if (!n) { fprintf(stderr, "livewall: no other wallpaper in the list to change to\n"); return 1; }
        memmove(c->current, n, strlen(n) + 1); /* n is one of c->rot: same struct, so no snprintf */
        c->rot_changed = config_minutes();
    } else { usage(); return 1; }
    set_and_reload(c);
    show_rotation(c);
    return 0;
}

static int pause_apps_cmd(Config *c, int argc, char **argv)
{
    const char *a = argc > 2 ? argv[2] : "";
    if ((!strcmp(a, "add") || !strcmp(a, "remove")) && argc > 3) {
        const char *name = strrchr(argv[3], '/');
        name = name ? name + 1 : argv[3]; /* a path works too: only the file name counts */
        int at = -1;
        for (int i = 0; i < c->app_count; i++) if (!strcasecmp(c->app[i], name)) at = i;
        if (!strcmp(a, "add") && at < 0) {
            if (c->app_count >= APP_MAX) { fprintf(stderr, "livewall: the list holds %d programs\n", APP_MAX); return 1; }
            snprintf(c->app[c->app_count], APP_NAME, "%s", name);
            snprintf(c->app_label[c->app_count], APP_NAME, "%s", name);
            c->app_count++;
        } else if (!strcmp(a, "remove") && at >= 0) {
            for (int i = at; i + 1 < c->app_count; i++) {
                memcpy(c->app[i], c->app[i + 1], APP_NAME);
                memcpy(c->app_label[i], c->app_label[i + 1], APP_NAME);
            }
            c->app_count--;
        }
        set_and_reload(c);
    } else if (*a) { usage(); return 1; }
    if (!c->app_count) puts("Pause for apps: no programs listed. Add one: livewall -pause-apps add <program>");
    else {
        puts("Pause while one of these is the window in front:");
        for (int i = 0; i < c->app_count; i++) printf("  %s\n", c->app[i]);
    }
    return 0;
}

/* livewall -page [<setting> <value>|<setting> default|reset] [-screen <name>] */
static int page_cmd(Config *c, int argc, char **argv)
{
    const char *page = c->current;
    if (argc > 3 && (!strcmp(argv[argc - 2], "-screen") || !strcmp(argv[argc - 2], "--screen"))) {
        page = screen_wall_of(c, argv[argc - 1]);
        if (!page) { fprintf(stderr, "livewall: %s has no wallpaper of its own (see livewall -screens)\n", argv[argc - 1]); return 1; }
        argc -= 2;
    }
    if (argc == 3 && !strcmp(argv[2], "reset")) page_put(c, page, NULL, NULL);
    else if (argc == 4) {
        if (!props_set(c, page, argv[2], strcmp(argv[3], "default") ? argv[3] : NULL)) return 1;
    } else if (argc != 2) { usage(); return 1; }
    if (argc > 2) set_and_reload(c);
    if (!KIND_IN_PAGE(kind_of(page)) || !props_show(c, page)) puts("This wallpaper has no settings of its own.");
    return 0;
}

/* livewall -model [<setting> <value>|<setting> default|reset] [-screen <name>], and -lock-model with "same" for "default" */
static int model_cmd(Config *c, int argc, char **argv, bool lock)
{
    const char *model = lock && c->lock[0] ? c->lock : c->current, *back = lock ? "same" : "default";
    char words[MODEL_WORDS], key[32];
    if (!lock && argc > 3 && (!strcmp(argv[argc - 2], "-screen") || !strcmp(argv[argc - 2], "--screen"))) {
        model = screen_wall_of(c, argv[argc - 1]);
        if (!model) { fprintf(stderr, "livewall: %s has no wallpaper of its own (see livewall -screens)\n", argv[argc - 1]); return 1; }
        argc -= 2;
    }
    if (kind_of(model) != KIND_MODEL) { fprintf(stderr, "livewall: the wallpaper isn't a 3D model\n"); return 1; }
    if (argc == 3 && !strcmp(argv[2], "reset")) model_forget(c, model, lock);
    else if (argc == 4) {
        int ok = !strcmp(argv[3], back) ? model_set_ok(argv[2], NULL) : model_set_ok(argv[2], argv[3]);
        if (ok < 1) {
            fprintf(stderr, ok ? "livewall: a 3D model has no setting \"%s\". These it has:\n" : "livewall: \"%s\" can't be that. What it can be:\n", argv[2]);
            model_words(c, model, lock, words, sizeof words);
            model_set_show(words);
            return 1;
        }
        snprintf(key, sizeof key, "%s%s", lock ? "lock." : "", argv[2]);
        if (!page_put(c, model, key, strcmp(argv[3], back) ? argv[3] : NULL)) { fprintf(stderr, "livewall: no room for more settings\n"); return 1; }
    } else if (argc != 2) { usage(); return 1; }
    if (argc > 2) set_and_reload(c);
    model_words(c, model, lock, words, sizeof words);
    model_set_show(words);
    return 0;
}

static int set_and_reload(Config *c)
{
    config_save(c);
    engine_signal(SIGHUP);
    return 0;
}

/* The connected screens, asked of the desktop this command runs in; -1 if none. */
static int list_screens(char ids[][SCREEN_ID])
{
    const char *wl = getenv("WAYLAND_DISPLAY"), *x = getenv("DISPLAY");
    int n = -1;
    if (wl && *wl) n = wayland_list_screens(ids, SCREEN_MAX);
    if (n < 0 && x && *x) n = x11_list_screens(ids, SCREEN_MAX);
    return n;
}

/* livewall -set <id|file|same> -screen <name> */
static int set_screen(Config *c, const char *screen, const char *what)
{
    char ids[SCREEN_MAX][SCREEN_ID], id[PATH_LEN];
    int n = list_screens(ids);
    bool connected = false;
    for (int k = 0; k < n; k++) connected |= !strcmp(ids[k], screen);
    if (!connected) {
        fprintf(stderr, "livewall: no screen called %s. The screens: ", screen);
        for (int k = 0; k < n; k++) fprintf(stderr, "%s%s", k ? ", " : "", ids[k]);
        fprintf(stderr, n > 0 ? "\n" : "none with a name (see livewall -screens)\n");
        return 1;
    }
    if (!strcmp(what, "same")) { /* back to the wallpaper of the other screens */
        screen_put(c, screen, NULL, ids, n);
        return set_and_reload(c);
    }
    if (!resolve_id(what, id, sizeof id)) return 1;
    if (!can_show(id, what)) return 1;
    if (strncmp(id, "builtin:", 8)) lib_add(c, id);
    if (!screen_put(c, screen, id, ids, n)) { fprintf(stderr, "livewall: at most %d screens can have their own wallpaper\n", SCREEN_MAX); return 1; }
    return set_and_reload(c);
}

/* livewall -clock … */
static int clock_cmd(Config *c, int argc, char **argv)
{
    static const char *names[CLOCK_STYLES] = {"off", "bold", "thin", "hands", "small"};
    const char *a = argc > 2 ? argv[2] : "";
    if (!*a) {
        ClockLook l = {.style = c->clock, .x = c->clock_x, .y = c->clock_y};
        int x, y;
        clock_place(&l, &x, &y);
        printf("clock: %s, size %d%%, %d%% across and %d%% down, on %s\n", names[c->clock], c->clock_size, (x + 5) / 10, (y + 5) / 10,
               c->clock_screen[0] ? c->clock_screen : "the main screen");
        return 0;
    }
    for (int i = 0; i < CLOCK_STYLES; i++)
        if (!strcasecmp(a, names[i])) { c->clock = i; return set_and_reload(c); }
    if (!strcmp(a, "size") && argc > 3) {
        int v = atoi(argv[3]);
        c->clock_size = v < CLOCK_SIZE_MIN ? CLOCK_SIZE_MIN : v > CLOCK_SIZE_MAX ? CLOCK_SIZE_MAX : v;
    } else if (!strcmp(a, "place") && argc > 4) {
        double x = atof(argv[3]), y = atof(argv[4]);
        c->clock_x = (int)(fmin(fmax(x, 0), 100) * 10 + 0.5);
        c->clock_y = (int)(fmin(fmax(y, 0), 100) * 10 + 0.5);
    } else if (!strcmp(a, "screen") && argc > 3) {
        snprintf(c->clock_screen, sizeof c->clock_screen, "%s", strcasecmp(argv[3], "main") ? argv[3] : "");
    } else if (!strcmp(a, "reset")) {
        c->clock_x = c->clock_y = CLOCK_AUTO;
        c->clock_screen[0] = 0;
    } else {
        fprintf(stderr, "livewall: the clock can be off, bold, thin, hands or small; see livewall -help\n");
        return 1;
    }
    return set_and_reload(c);
}

static int run(int argc, char **argv)
{
    const char *cmd = argc > 1 ? argv[1] : "";
    while (*cmd == '-') cmd++;
    static Config c; /* big (the lists): not on the stack */

    if (!*cmd || !strcmp(cmd, "startup")) return engine_run(false, !strcmp(cmd, "startup"), NULL, false);
    if (!strcmp(cmd, "screen") && argc > 2) /* started by the engine for a screen with its own wallpaper */
        return engine_run(false, false, argv[2], argc > 3 && !strcmp(argv[3], "1"));
    if (!strcmp(cmd, "crash")) return crash_run(argc, argv); /* started by a part that has just faulted */
    if (!strcmp(cmd, "clock-draw")) return clock_draw_run(argc, argv); /* started by clock.c */
    if (!strcmp(cmd, "scene-font")) return scene_font_run(argc, argv); /* started by scene.c */
    if (!strcmp(cmd, "decode")) return decoder_run();         /* started by media.c, sandboxed */
    if (!strcmp(cmd, "report")) return crash_report(argc > 2 && !strcmp(argv[2], "open"));
    if (!strcmp(cmd, "settings")) { /* the window: a program of its own (settings.c) */
        execlp(sibling("livewall-settings"), "livewall-settings", (char *)NULL);
        fprintf(stderr, "livewall: the Settings window needs livewall-settings, which comes in the same download as livewall.\n"
                        "Keep the files in one folder. Everything can also be set with commands (livewall -help).\n");
        return 1;
    }
    if (!strcmp(cmd, "screens")) {
        char ids[SCREEN_MAX][SCREEN_ID];
        int n = list_screens(ids);
        config_load(&c);
        if (n < 0) { fprintf(stderr, "livewall: no desktop to ask (run it from your desktop session)\n"); return 1; }
        if (!n) puts("This desktop doesn't name its screens, so every screen shows the same wallpaper.");
        for (int k = 0; k < n; k++) {
            const char *w = screen_wall_of(&c, ids[k]);
            printf("%-12s %s%s\n", ids[k], w ? w : c.current, w ? "  (its own)" : "");
        }
        return 0;
    }
    if (!strcmp(cmd, "update")) {
        if (argc > 2 && !strcmp(argv[2], "open")) { execlp("xdg-open", "xdg-open", RELEASES_PAGE, (char *)NULL); return 1; }
        return update_run(false);
    }
    /* Writes its answer itself (config_edit), so not under the lock below. */
    if (!strcmp(cmd, "updates") && argc > 2 && !strcmp(argv[2], "check")) return update_run(true);
    /* A command that changes settings holds the config lock until it ends (a
       moment), so it never loses a change the engine makes at the same time. */
    static const char *writers[] = {"set", "lock-set", "lock-speed", "lock-brightness", "lock-breathing", "lock-look", "lock-model", "look", "model", "speed", "breathing", "brightness", "fps", "resolution", "fit",
                                    "autostart", "change", "pause-apps", "updates", "page", "web-internet",
                                    "react-to-sound", "show-playing", "sound", "ultra", "clock"};
    for (size_t i = 0; i < sizeof writers / sizeof *writers; i++)
        if (!strcmp(cmd, writers[i])) { config_lock(); break; }
    if (!strcmp(cmd, "help") || !strcmp(cmd, "h") || !strcmp(cmd, "version")) { usage(); return 0; }
    if (!strcmp(cmd, "quit")) {
        pid_t pid = engine_pid(NULL);
        if (pid <= 0) return 0;
        kill(pid, SIGTERM);
        for (int i = 0; i < 50 && engine_pid(NULL) > 0; i++) usleep(100000);
        return 0;
    }
    if (!strcmp(cmd, "pause") || !strcmp(cmd, "resume")) { engine_signal(!strcmp(cmd, "pause") ? SIGUSR1 : SIGUSR2); return 0; }
    if (!strcmp(cmd, "list")) {
        config_load(&c);
        for (int i = 0; i < g_builtin_count; i++)
            printf("%s %-18s %s%s\n", strcmp(c.current, g_builtins[i].id) ? " " : "*", g_builtins[i].id,
                   g_builtins[i].name, g_builtins[i].interactive ? " (follows the mouse)" : "");
        for (int i = 0; i < c.lib_count; i++) {
            char title[256];
            if (import_title(c.lib[i], title, sizeof title)) printf("%s %s  (%s)\n", strcmp(c.current, c.lib[i]) ? " " : "*", c.lib[i], title);
            else printf("%s %s\n", strcmp(c.current, c.lib[i]) ? " " : "*", c.lib[i]);
        }
        return 0;
    }
    if ((!strcmp(cmd, "set") || !strcmp(cmd, "lock-set")) && argc > 2) {
        char id[PATH_LEN];
        bool lock = !strcmp(cmd, "lock-set");
        config_load(&c);
        if (lock && !strcmp(argv[2], "same")) { /* the lock screen follows the desktop */
            c.lock[0] = 0;
            config_save(&c);
            return 0;
        }
        if (!lock && argc > 4 && (!strcmp(argv[3], "-screen") || !strcmp(argv[3], "--screen")))
            return set_screen(&c, argv[4], argv[2]);
        if (!resolve_id(argv[2], id, sizeof id)) return 1;
        if (!can_show(id, argv[2])) return 1;
        if (!lock) c.screen_count = 0; /* as "All screens" on Windows: every screen shows it */
        if (lock) snprintf(c.lock, sizeof c.lock, "%s", id);
        else snprintf(c.current, sizeof c.current, "%s", id);
        if (strncmp(id, "builtin:", 8)) lib_add(&c, id);
        if (lock) { config_save(&c); return 0; } /* read by the next -lock */
        return set_and_reload(&c);
    }
    if (!strcmp(cmd, "lock")) return lock_now(argc, argv);
    if (!strcmp(cmd, "lockbg")) return engine_run(true, false, NULL, false);
    if (!strcmp(cmd, "change")) { config_load(&c); return change_cmd(&c, argc, argv); }
    if (!strcmp(cmd, "clock")) { config_load(&c); return clock_cmd(&c, argc, argv); }
    if (!strcmp(cmd, "pause-apps")) { config_load(&c); return pause_apps_cmd(&c, argc, argv); }
    if (!strcmp(cmd, "model") || !strcmp(cmd, "lock-model")) { config_load(&c); return model_cmd(&c, argc, argv, *cmd == 'l'); }
    if (!strcmp(cmd, "page")) { config_load(&c); return page_cmd(&c, argc, argv); }
    if ((!strcmp(cmd, "web-internet") || !strcmp(cmd, "react-to-sound") || !strcmp(cmd, "show-playing") || !strcmp(cmd, "sound") || !strcmp(cmd, "ultra")) && argc > 2) {
        config_load(&c);
        *(!strcmp(cmd, "web-internet") ? &c.web_internet : !strcmp(cmd, "ultra") ? &c.scene_ultra :
          !strcmp(cmd, "sound") ? &c.own_sound : !strcmp(cmd, "show-playing") ? &c.scene_media : &c.scene_sound) = !strcmp(argv[2], "on");
        return set_and_reload(&c);
    }
    if (!strcmp(cmd, "updates") && argc > 2) {
        config_load(&c);
        c.update_check = !strcmp(argv[2], "on");
        config_save(&c);
        printf("Checking for new versions: %s\n", c.update_check ? "on (asks GitHub once a day)" : "off");
        return 0;
    }
    if (!strcmp(cmd, "lock-picture")) {
        /* A still picture of the lock wallpaper, for lockers that take a
           picture (swaylock -i, hyprlock's background path). */
        char out[PATH_LEN], dir[PATH_LEN - 16];
        int w = 1920, h = 1080;
        config_load(&c);
        if (argc > 2) snprintf(out, sizeof out, "%s", argv[2]);
        else {
            if (!user_dir("XDG_CACHE_HOME", ".cache", "livewall", dir, sizeof dir)) return 1;
            snprintf(out, sizeof out, "%s/lock.png", dir);
        }
        if (argc > 3) sscanf(argv[3], "%dx%d", &w, &h);
        if (w < 16 || h < 16 || w > 7680 || h > 4320) { fprintf(stderr, "livewall: size must be between 16x16 and 7680x4320\n"); return 1; }
        const char *wall = c.lock[0] ? c.lock : c.current;
        lock_bg = true;
        int r = snapshot(wall, out, breathes(wall) ? 4.5 : 8.0, w, h, false);
        if (!r) puts(out);
        return r;
    }
    int own = -1; /* one of the lock screen's own settings */
    if (!strcmp(cmd, "lock-speed")) own = SHOW_SPEED;
    else if (!strcmp(cmd, "lock-brightness")) own = SHOW_BRIGHTNESS;
    else if (!strcmp(cmd, "lock-breathing")) own = SHOW_BREATH;
    else if (!strcmp(cmd, "lock-look")) own = SHOW_LOOK;
    if (own >= 0 && argc > 2) {
        int v = own == SHOW_BREATH ? breath_named(argv[2]) : own == SHOW_LOOK ? look_typed(argv[2]) : atoi(argv[2]);
        bool same = !strcmp(argv[2], "same");
        if (v < 0 && !same) return 1;
        config_load(&c);
        c.lock_show[own] = same ? SHOW_SAME : show_clamp((ShowKey)own, v);
        config_save(&c); /* read by the next -lock */
        return 0;
    }
    if ((!strcmp(cmd, "speed") || !strcmp(cmd, "brightness") || !strcmp(cmd, "fps") || !strcmp(cmd, "resolution")) && argc > 2) {
        config_load(&c);
        int v = atoi(argv[2]);
        if (!strcmp(cmd, "speed")) c.speed = show_clamp(SHOW_SPEED, v);
        else if (!strcmp(cmd, "brightness")) c.brightness = show_clamp(SHOW_BRIGHTNESS, v);
        else if (!strcmp(cmd, "fps")) c.fps = !strcmp(argv[2], "screen") ? FPS_SCREEN : v < 1 ? 1 : v > 240 ? 240 : v;
        else c.resolution = v < 0 ? 0 : v > 4 ? 4 : v;
        return set_and_reload(&c);
    }
    if ((!strcmp(cmd, "breathing") || !strcmp(cmd, "look")) && argc > 2) {
        int i = *cmd == 'l' ? look_typed(argv[2]) : breath_named(argv[2]);
        if (i < 0) return 1;
        config_load(&c);
        *(*cmd == 'l' ? &c.look : &c.breath) = i;
        return set_and_reload(&c);
    }
    if (!strcmp(cmd, "fit") && argc > 2) {
        config_load(&c);
        c.fit = !strcmp(argv[2], "contain") ? FIT_CONTAIN : !strcmp(argv[2], "stretch") ? FIT_STRETCH : FIT_COVER;
        return set_and_reload(&c);
    }
    if (!strcmp(cmd, "autostart") && argc > 2) {
        config_load(&c);
        c.autostart = !strcmp(argv[2], "on");
        set_autostart(c.autostart);
        return set_and_reload(&c); /* the tray's menu shows it */
    }
    if (!strcmp(cmd, "check") && argc > 2) return check(argv[2]);
    if (!strcmp(cmd, "snapshot") && argc > 3) {
        char id[PATH_LEN];
        if (!resolve_id(argv[2], id, sizeof id)) return 1;
        int w = 960, h = 540;
        if (argc > 5) sscanf(argv[5], "%dx%d", &w, &h);
        return snapshot(id, argv[3], argc > 4 ? atof(argv[4]) : 9.0, w, h, argc > 6 && !strcmp(argv[6], "first"));
    }
    usage();
    return 1;
}

int main(int argc, char **argv)
{
    int r = run(argc, argv);
    fflush(NULL);
    _exit(r); /* not exit(): a graphics driver can crash while it is taken down, with threads of its own still running (Mesa's D3D12) */
}
