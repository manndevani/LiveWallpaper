/* main.c - livewall for Linux: commands, the engine loop, -snapshot.
 *
 *   livewall                     start the wallpaper (if it isn't running)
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

#ifndef EGL_PLATFORM_SURFACELESS_MESA
#define EGL_PLATFORM_SURFACELESS_MESA 0x31DD
#endif

EGLDisplay g_egl_dpy;
EGLContext g_egl_ctx;
EGLConfig g_egl_cfg;

static double now_s(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec * 1e-9;
}

/* ---- EGL ---------------------------------------------------------------- */

bool egl_setup(EGLenum platform, void *native)
{
    PFNEGLGETPLATFORMDISPLAYEXTPROC get_dpy =
        (PFNEGLGETPLATFORMDISPLAYEXTPROC)eglGetProcAddress("eglGetPlatformDisplayEXT");
    g_egl_dpy = get_dpy && platform ? get_dpy(platform, native, NULL) : eglGetDisplay((EGLNativeDisplayType)native);
    if (g_egl_dpy == EGL_NO_DISPLAY || !eglInitialize(g_egl_dpy, NULL, NULL)) {
        lw_log("EGL: no display");
        return false;
    }
    eglBindAPI(EGL_OPENGL_ES_API);
    EGLint want[] = {
        EGL_SURFACE_TYPE, platform == EGL_PLATFORM_SURFACELESS_MESA ? EGL_PBUFFER_BIT : EGL_WINDOW_BIT,
        EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT,
        EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 0,
        EGL_NONE,
    };
    EGLint n = 0;
    if (!eglChooseConfig(g_egl_dpy, want, &g_egl_cfg, 1, &n) || n < 1) {
        want[1] = 0; /* surfaceless drivers may list no pbuffer configs */
        if (!eglChooseConfig(g_egl_dpy, want, &g_egl_cfg, 1, &n) || n < 1) {
            lw_log("EGL: no suitable config");
            return false;
        }
    }
    EGLint es3[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE}, es2[] = {EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE};
    g_egl_ctx = eglCreateContext(g_egl_dpy, g_egl_cfg, EGL_NO_CONTEXT, es3);
    if (g_egl_ctx == EGL_NO_CONTEXT) g_egl_ctx = eglCreateContext(g_egl_dpy, g_egl_cfg, EGL_NO_CONTEXT, es2);
    if (g_egl_ctx == EGL_NO_CONTEXT) { lw_log("EGL: can't create an OpenGL ES context"); return false; }
    eglMakeCurrent(g_egl_dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, g_egl_ctx);
    lw_log("GPU: %s (%s)", (const char *)glGetString(GL_RENDERER), (const char *)glGetString(GL_VERSION));
    return true;
}

/* ---- single instance ---------------------------------------------------- */

static void pid_path(char *out, size_t n)
{
    const char *rt = getenv("XDG_RUNTIME_DIR");
    if (rt && *rt) snprintf(out, n, "%s/livewall.pid", rt);
    else snprintf(out, n, "%s/livewall.pid", config_dir());
}

static pid_t running_pid(void)
{
    char path[PATH_LEN];
    pid_path(path, sizeof path);
    int fd = open(path, O_RDONLY);
    if (fd < 0) return 0;
    pid_t pid = 0;
    if (flock(fd, LOCK_EX | LOCK_NB) == 0) { flock(fd, LOCK_UN); close(fd); return 0; } /* stale */
    char buf[32] = {0};
    if (read(fd, buf, sizeof buf - 1) > 0) pid = (pid_t)atoi(buf);
    close(fd);
    return pid;
}

static int lock_fd = -1;

static bool take_lock(void)
{
    char path[PATH_LEN];
    pid_path(path, sizeof path);
    lock_fd = open(path, O_RDWR | O_CREAT | O_CLOEXEC, 0644);
    if (lock_fd < 0 || flock(lock_fd, LOCK_EX | LOCK_NB) != 0) return false;
    char buf[32];
    int n = snprintf(buf, sizeof buf, "%d\n", (int)getpid());
    if (ftruncate(lock_fd, 0) == 0 && write(lock_fd, buf, (size_t)n) != n) return false;
    return true;
}

static void signal_engine(int sig)
{
    pid_t pid = running_pid();
    if (pid > 0) kill(pid, sig);
}

/* ---- autostart (XDG: works on KDE, GNOME on X11, XFCE, Cinnamon, MATE…) ---- */

static void set_autostart(bool on)
{
    char dir[PATH_LEN], path[PATH_LEN + 32], exe[PATH_MAX] = {0};
    const char *x = getenv("XDG_CONFIG_HOME"), *h = getenv("HOME");
    if (x && *x) snprintf(dir, sizeof dir, "%s/autostart", x);
    else snprintf(dir, sizeof dir, "%s/.config/autostart", h ? h : ".");
    snprintf(path, sizeof path, "%s/livewall.desktop", dir);
    if (!on) { unlink(path); return; }
    mkdir(dir, 0755);
    if (readlink("/proc/self/exe", exe, sizeof exe - 1) <= 0) return;
    FILE *f = fopen(path, "w");
    if (!f) return;
    fprintf(f, "[Desktop Entry]\nType=Application\nName=livewall\nComment=Live wallpaper\n"
               "Exec=\"%s\" -startup\nTerminal=false\nNoDisplay=true\nX-GNOME-Autostart-enabled=true\n", exe);
    fclose(f);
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

static int pick_scale(int w, int h, int res)
{
    if (res == 1) return 1;
    if (res >= 2) return res;
    long px = (long)w * h, budget = 2560L * 1600L; /* Auto: full resolution up to 2560x1600 */
    int s = 1;
    while (px / ((long)s * s) > budget) s++;
    return s;
}

typedef struct {
    Config cfg;
    Kind kind;
    Shader *shader;
    bool user_paused, paused;
    int app;              /* Pause for apps: the listed program in front, or -1 */
    double anim, last;
    char screen[SCREEN_ID]; /* a screen copy (-screen): the one screen it draws; "" for the engine */
    bool screen_gone;       /* the copy's screen has no wallpaper of its own any more */
    bool fade_on, fade_began; /* the fade between wallpapers (gl.c): copies saved; the new one has drawn */
    double fade_saved, fade_last, fade_done; /* when saved, its last frame, seconds of it shown */
} Engine;

static Engine E;
static const Backend *B;

/* A change of wallpaper fades from the old one's last frame to the new one
   over FADE_S, as on Windows (engine.c), instead of a hard cut. The fade waits
   for the new one's first frame (a video's helper needs a moment to start)
   and gives up after FADE_WAIT_S. A frame that came late moves it on by
   FADE_STEP_S at most, so a busy moment can't turn it into a cut. */
#define FADE_S 0.5
#define FADE_WAIT_S 5.0
#define FADE_STEP_S 0.1

/* The wallpaper as it is now, on surface i (already current), into fbo
   (0: the surface itself). */
static void draw_one(int i, int w, int h, double now, int fbo)
{
    Frame f = {0};
    f.time = E.anim;
    f.phase = phase_at(E.anim);
    B->pointer(i, &f, now);
    glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)fbo);
    if (E.kind == KIND_MEDIA) media_draw(fbo, w, h, true);
    else shader_draw(E.shader, w, h, &f, pick_scale(w, h, E.cfg.resolution));
    glViewport(0, 0, w, h);
    dim_draw(E.cfg.brightness / 100.0f);
    if (fbo) glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

static void fade_stop(void)
{
    fade_free();
    E.fade_on = false;
}

/* The old wallpaper's last frame on each screen. Only while it plays: a
   paused one has no frames to fade with. */
static void fade_start(void)
{
    double now = now_s();
    bool any = false;
    fade_stop();
    if (!B || E.paused || !(E.shader || (E.kind == KIND_MEDIA && media_ready()))) return;
    for (int i = 0; i < B->outputs() && i < FADE_MAX; i++) {
        int w, h;
        if (!B->target(i, &w, &h)) continue;
        int fbo = fade_target(i, w, h); /* drawn again: the last one was swapped away */
        if (fbo < 0) continue;
        draw_one(i, w, h, now, fbo);
        any = true;
    }
    if (!any) return;
    E.fade_on = true;
    E.fade_began = false;
    E.fade_saved = now;
}

/* How much of the old frame shows in this frame: 1 at first, 0 when done. */
static float fade_opacity(double now)
{
    if (!E.fade_on) return 0.0f;
    if (!E.fade_began) {
        E.fade_began = true;
        E.fade_done = 0;
    } else {
        double dt = now - E.fade_last;
        E.fade_done += dt < FADE_STEP_S ? dt : FADE_STEP_S;
    }
    E.fade_last = now;
    double x = E.fade_done / FADE_S;
    if (x >= 1.0) {
        fade_stop();
        return 0.0f;
    }
    return (float)(1.0 - x * x * (3.0 - 2.0 * x)); /* smoothstep: eases in and out */
}

static void open_wallpaper(void)
{
    fade_start();
    eglMakeCurrent(g_egl_dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, g_egl_ctx); /* GL objects are shared by every surface */
    shader_free(E.shader);
    E.shader = NULL;
    media_close();
    E.kind = kind_of(E.cfg.current);
    if (E.kind == KIND_SHADER || E.kind == KIND_CUSTOM_SHADER) {
        E.shader = shader_load(E.cfg.current);
        if (!E.shader) lw_log("could not show %s", E.cfg.current);
    } else if (E.kind == KIND_MEDIA) {
        if (!media_open(E.cfg.current, E.cfg.fit)) lw_log("could not show %s", E.cfg.current);
    } else {
        lw_log("unknown wallpaper %s", E.cfg.current);
    }
    if (E.screen[0]) lw_log("wallpaper on %s: %s", E.screen, E.cfg.current);
    else lw_log("wallpaper: %s", E.cfg.current);
}

static void draw_all(double now)
{
    float fade = fade_opacity(now);
    for (int i = 0; i < B->outputs(); i++) {
        int w, h;
        if (!B->begin(i, &w, &h)) continue;
        draw_one(i, w, h, now, 0);
        if (fade > 0.0f) fade_draw(i, fade);
        B->end(i);
    }
}

static void arm(int tfd, double interval)
{
    struct itimerspec it = {0};
    if (interval > 0) {
        long ns = (long)(interval * 1e9);
        it.it_interval.tv_sec = ns / 1000000000L;
        it.it_interval.tv_nsec = ns % 1000000000L;
        it.it_value = it.it_interval;
    }
    timerfd_settime(tfd, 0, &it, NULL);
}

/* The lock screen background (-lockbg) shows the lock wallpaper instead. */
static bool lock_bg;

static void load_config(void)
{
    config_load(&E.cfg);
    if (lock_bg && E.cfg.lock[0]) snprintf(E.cfg.current, sizeof E.cfg.current, "%s", E.cfg.lock);
    if (E.screen[0]) { /* a screen copy shows its screen's own wallpaper */
        const char *w = screen_wall_of(&E.cfg, E.screen);
        E.screen_gone = !w;
        if (w) memmove(E.cfg.current, w, strlen(w) + 1);
    }
}

bool screen_wanted(const char *id)
{
    if (lock_bg) return true;                       /* the lock screen: every screen */
    if (E.screen[0]) return !strcmp(id, E.screen);  /* a copy: its own screen only */
    return !screen_wall_of(&E.cfg, id);             /* the engine: the screens without their own */
}

/* ---- Change wallpaper (rotation), as on Windows (ARCHITECTURE.md) -------- */

static void touch_fn(Config *c, void *arg) { c->rot_changed = *(unsigned *)arg; }

/* Starts the wait for the next change again from now. */
static void rot_touch(void)
{
    unsigned now = config_minutes();
    E.cfg.rot_changed = now;
    config_edit(touch_fn, &now);
}

typedef struct {
    const char *expect; /* the wallpaper the engine shows */
    char next[PATH_LEN];
    bool done;
} RotStep;

/* Under the config lock: if the user hasn't just picked one, move on. */
static void rot_step(Config *c, void *arg)
{
    RotStep *r = arg;
    const char *n = strcmp(c->current, r->expect) ? NULL : rot_next(c);
    c->rot_changed = config_minutes(); /* also when nothing could be picked: try again after a full wait */
    r->done = n != NULL;
    if (n) {
        snprintf(r->next, sizeof r->next, "%s", n);
        memmove(c->current, n, strlen(n) + 1); /* n is one of c->rot: same struct, so no snprintf */
    }
}

static bool rotate_now(void)
{
    RotStep r = {.expect = E.cfg.current};
    config_edit(rot_step, &r);
    if (r.done) lw_log("rotation: %s", r.next);
    return r.done; /* a pick by the user wins: its SIGHUP is on its way */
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
    for (pid_t p; (p = waitpid(-1, &st, WNOHANG)) > 0; ) /* copies and the -update helper */
        for (int i = 0; i < SCREEN_MAX; i++)
            if (copies[i].pid == p) {
                copies[i].pid = 0;
                lw_log("the wallpaper on %s stopped", copies[i].id);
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
        if (c->pid > 0 || now - c->starts[0] < 60) continue; /* running, or 3 starts in the last minute */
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
    sigaddset(&set, SIGUSR1); sigaddset(&set, SIGUSR2);
    sigprocmask(SIG_BLOCK, &set, NULL);
    if (!lockbg && !screen) {
        if (running_pid() > 0) return 0; /* already running: nothing to do */
        if (!take_lock()) return 0;
        bool first = !config_load(&E.cfg);
        if (first) config_save(&E.cfg);
        if (first && E.cfg.autostart) set_autostart(true);
    }
    load_config();
    if (E.screen_gone) return 0;
    /* Change wallpaper "at each sign-in": once, before the first picture. */
    if (startup && !lockbg && !screen && E.cfg.rot_on && !E.cfg.rot_every && E.cfg.rot_count >= 2 && rotate_now()) load_config();

    const char *wl = getenv("WAYLAND_DISPLAY"), *x = getenv("DISPLAY");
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
    E.last = now_s();
    E.app = -1;
    double next_poll = 0, next_update = E.last + 180; /* as on Windows: 3 minutes after start, then every 6 hours */
    bool timer_on = false, quit = false;

    while (!quit) {
        double now = now_s();
        if (now >= next_poll) {
            bool covered = E.cfg.pause_covered && B->covered();
            bool battery = E.cfg.pause_battery && on_battery();
            int app = lockbg ? -1 : app_in_front(&E.cfg, B);
            bool p = E.user_paused || covered || battery || app >= 0;
            if (p != E.paused || app != E.app) {
                E.paused = p;
                E.app = app;
                if (p) fade_stop(); /* paused mid-fade: the next frame shows the new one alone */
                if (E.kind == KIND_MEDIA) media_pause(p);
                lw_log(p ? "paused%s%s%s%s%s%s" : "running", E.user_paused ? " (by you)" : "",
                       covered ? " (desktop covered)" : "", battery ? " (on battery)" : "",
                       app >= 0 ? " (" : "", app >= 0 ? E.cfg.app_label[app] : "", app >= 0 ? " in use)" : "");
            }
            if (rot_due() && rotate_now()) {
                load_config();
                open_wallpaper();
                if (E.kind == KIND_MEDIA) media_pause(E.paused);
                timer_on = false;
                if (E.kind != KIND_MEDIA) draw_all(now);
            }
            if (!lockbg && !screen && now >= next_update) {
                next_update = now + 6 * 3600;
                if (E.cfg.update_check) spawn_self("-update", NULL, NULL);
            }
            if (screen && copy_done()) break;
            if (!screen && !lockbg) copies_sync(now);
            next_poll = now + 0.5;
        }
        /* Shaders tick on a timer; media draws when mpv has a new frame.
           The timer is off while paused or while the compositor holds us. */
        /* While fading, media ticks too: a picture has no more frames to come. */
        bool want_timer = !E.paused && ((E.kind != KIND_MEDIA && E.shader) || E.fade_on) && !B->waiting();
        if (want_timer != timer_on) { arm(tfd, want_timer ? 1.0 / E.cfg.fps : 0); timer_on = want_timer; E.last = now; }

        if (!B->dispatch(false)) break;
        struct pollfd pf[4] = {{B->fd(), POLLIN, 0}, {sfd, POLLIN, 0}, {tfd, POLLIN, 0}, {media_fd(), POLLIN, 0}}; /* -1: not polled */
        int timeout = (int)((next_poll - now) * 1000) + 1;
        if (poll(pf, 4, timeout < 1 ? 1 : timeout) < 0 && errno != EINTR) break;
        now = now_s();

        /* A closed connection (the desktop or the locker went away) ends the
           loop; without this, poll() would report it forever and spin. */
        if ((pf[0].revents & (POLLIN | POLLHUP | POLLERR)) && !B->dispatch(true)) break;
        if (pf[1].revents & POLLIN) {
            struct signalfd_siginfo si;
            if (read(sfd, &si, sizeof si) == sizeof si) {
                if (!screen && !lockbg && si.ssi_signo != SIGTERM && si.ssi_signo != SIGINT)
                    copies_signal((int)si.ssi_signo); /* reload, pause and resume reach every screen */
                if (si.ssi_signo == SIGHUP) {
                    char old[PATH_LEN];
                    Fit old_fit = E.cfg.fit;
                    bool old_rot = E.cfg.rot_on;
                    int old_every = E.cfg.rot_every;
                    snprintf(old, sizeof old, "%s", E.cfg.current);
                    load_config();
                    B->refresh();
                    /* The user chose a wallpaper or changed the timing: a full wait from now. */
                    if (!lock_bg && !screen && E.cfg.rot_on && (strcmp(old, E.cfg.current) || !old_rot || old_every != E.cfg.rot_every))
                        rot_touch();
                    if (strcmp(old, E.cfg.current) || (E.kind == KIND_MEDIA && old_fit != E.cfg.fit)) open_wallpaper();
                    if (E.kind == KIND_MEDIA) media_pause(E.paused);
                    timer_on = false; /* re-arm with the new fps */
                    next_poll = 0;
                    if (E.kind != KIND_MEDIA) draw_all(now);
                } else if (si.ssi_signo == SIGUSR1) { E.user_paused = true; next_poll = 0; }
                else if (si.ssi_signo == SIGUSR2) { E.user_paused = false; next_poll = 0; }
                else quit = true;
            }
        }
        if (pf[2].revents & POLLIN) {
            uint64_t ticks;
            if (read(tfd, &ticks, sizeof ticks) > 0 && !E.paused) {
                E.anim += (now - E.last) * E.cfg.speed / 100.0;
                if (E.anim > 86400.0) E.anim -= 86400.0;
                E.last = now;
                if (E.kind != KIND_MEDIA || media_ready()) draw_all(now);
                else if (E.fade_on && now - E.fade_saved > FADE_WAIT_S) fade_stop(); /* the new one never drew */
            }
        }
        if (pf[3].revents & (POLLIN | POLLHUP | POLLERR)) {
            media_service();
            if (media_has_frame() && !E.paused) draw_all(now);
        }
    }

    if (!screen) {
        copies_signal(SIGTERM);
        lw_log("exiting");
    }
    media_close();
    B->shutdown();
    return 0;
}

/* ---- -snapshot ---------------------------------------------------------- */

/* A pretend cursor, the same as the Windows version's preview.c: it drifts
   around the middle and clicks every 3 s, so frame series show the
   interactive wallpapers reacting. */
static void fake_mouse(Frame *f, int w, int h, double at)
{
    double t = at - 8.4, age = fmod(fmod(t, 3.0) + 3.0, 3.0), c = t - age;
    f->mouse[0] = w * 0.5f + w * 0.25f * (float)sin(2 * M_PI * t / 6.0);
    f->mouse[1] = h * 0.5f + h * 0.15f * (float)sin(2 * M_PI * t / 3.0);
    f->click[0] = w * 0.5f + w * 0.25f * (float)sin(2 * M_PI * c / 6.0);
    f->click[1] = h * 0.5f + h * 0.15f * (float)sin(2 * M_PI * c / 3.0);
    f->click_age = (float)age;
    f->mouse_on = 1.0f;
}

static int snapshot(const char *id, const char *out, double at, int w, int h)
{
    Kind k = kind_of(id);
    if (k == KIND_UNKNOWN) { fprintf(stderr, "livewall: unknown wallpaper %s\n", id); return 1; }
    if (!egl_setup(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY) &&
        !egl_setup(0, EGL_DEFAULT_DISPLAY)) {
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
        if (media_open(id, FIT_COVER)) {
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
    } else {
        Shader *s = shader_load(id);
        if (s) {
            Frame f = {0};
            f.time = at;
            f.phase = phase_at(at);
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
        args[n++] = "--command";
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

/* Runs argv[0] from PATH and keeps up to cap-1 bytes of what it prints.
   True if it ran and ended with exit code 0. */
static bool run_capture(char *const argv[], char *out, size_t cap)
{
    int p[2];
    if (pipe(p) < 0) return 0;
    pid_t pid = fork();
    if (pid == 0) {
        dup2(p[1], 1);
        int null = open("/dev/null", O_RDWR);
        if (null >= 0) { dup2(null, 0); dup2(null, 2); }
        close(p[0]);
        execvp(argv[0], argv);
        _exit(127);
    }
    close(p[1]);
    size_t got = 0;
    for (ssize_t r; pid > 0 && got < cap - 1 && (r = read(p[0], out + got, cap - 1 - got)) > 0; ) got += (size_t)r;
    close(p[0]);
    int st = 0;
    if (pid > 0) waitpid(pid, &st, 0);
    out[got] = 0;
    return pid > 0 && WIFEXITED(st) && WEXITSTATUS(st) == 0;
}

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
    if (!run_capture(curl, body, sizeof body) && !run_capture(wget, body, sizeof body)) {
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
        u.told = on_path("notify-send") && run_capture(note, sink, sizeof sink);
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

static void usage(void)
{
    puts("livewall " LW_VERSION " - live wallpaper\n\n"
         "  livewall                     start the wallpaper\n"
         "  livewall -set <id|file>      switch wallpaper (see -list), or a video, GIF, picture or .glsl file,\n"
         "                               or a Wallpaper Engine or Lively wallpaper (its folder or .zip)\n"
         "  livewall -list               show the built-in wallpapers and your library\n"
         "  livewall -speed <10-400>     animation speed in percent\n"
         "  livewall -brightness <10-100>\n"
         "  livewall -fps <1-240>        frame rate cap\n"
         "  livewall -fit cover|contain|stretch   for videos and pictures\n"
         "  livewall -pause / -resume\n"
         "  livewall -autostart on|off   start with the desktop\n"
         "  livewall -quit               stop the wallpaper\n"
         "  livewall -lock [-f]          lock now, with the live wallpaper if swaylock-plugin is installed\n"
         "                               (-f: return right away; use it from swayidle or hypridle)\n"
         "  livewall -lock-set <id|file|same>   the lock screen wallpaper (same = as the desktop)\n"
         "  livewall -lock-picture [out.png] [WxH]   a still picture of it, for swaylock -i or hyprlock\n"
         "  livewall -snapshot <id|file> <out.png> [seconds] [WxH]\n"
         "\nA wallpaper per screen:\n"
         "  livewall -screens            show the screens and their wallpapers\n"
         "  livewall -set <id|file> -screen <name>   just this screen (e.g. DP-1)\n"
         "  livewall -set same -screen <name>        back to the wallpaper of the others\n"
         "  (a plain -set puts one wallpaper on every screen)\n"
         "\nChange wallpaper by itself:\n"
         "  livewall -change             show the list and the timing\n"
         "  livewall -change add|remove <id|file>\n"
         "  livewall -change on|off\n"
         "  livewall -change every <minutes>|signin\n"
         "  livewall -change order|shuffle\n"
         "  livewall -change next        the next one now\n"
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
            if (kind_of(id) == KIND_UNKNOWN) { fprintf(stderr, "livewall: don't know how to show %s\n", argv[3]); return 1; }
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

static int set_and_reload(Config *c)
{
    config_save(c);
    signal_engine(SIGHUP);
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
    int n = list_screens(ids), at = -1;
    bool connected = false;
    for (int k = 0; k < n; k++) connected |= !strcmp(ids[k], screen);
    if (!connected) {
        fprintf(stderr, "livewall: no screen called %s. The screens: ", screen);
        for (int k = 0; k < n; k++) fprintf(stderr, "%s%s", k ? ", " : "", ids[k]);
        fprintf(stderr, n > 0 ? "\n" : "none with a name (see livewall -screens)\n");
        return 1;
    }
    for (int i = 0; i < c->screen_count; i++) if (!strcmp(c->screen_id[i], screen)) at = i;
    if (!strcmp(what, "same")) { /* back to the wallpaper of the other screens */
        if (at >= 0) {
            memmove(c->screen_id[at], c->screen_id[at + 1], (size_t)(c->screen_count - at - 1) * SCREEN_ID);
            memmove(c->screen_wall[at], c->screen_wall[at + 1], (size_t)(c->screen_count - at - 1) * PATH_LEN);
            c->screen_count--;
        }
        return set_and_reload(c);
    }
    if (!resolve_id(what, id, sizeof id)) return 1;
    if (kind_of(id) == KIND_UNKNOWN) { fprintf(stderr, "livewall: don't know how to show %s\n", what); return 1; }
    if (strncmp(id, "builtin:", 8)) lib_add(c, id);
    if (at < 0) {
        if (c->screen_count >= SCREEN_MAX) { fprintf(stderr, "livewall: at most %d screens can have their own wallpaper\n", SCREEN_MAX); return 1; }
        at = c->screen_count++;
        snprintf(c->screen_id[at], SCREEN_ID, "%s", screen);
    }
    snprintf(c->screen_wall[at], PATH_LEN, "%s", id);
    /* As on Windows: if every screen now has its own, the first one's becomes
       the main wallpaper, so the engine always has something to show. */
    bool all_own = true;
    for (int k = 0; k < n; k++) all_own &= screen_wall_of(c, ids[k]) != NULL;
    if (all_own) {
        int f = -1;
        for (int i = 0; i < c->screen_count; i++) if (!strcmp(c->screen_id[i], ids[0])) f = i;
        memmove(c->current, c->screen_wall[f], strlen(c->screen_wall[f]) + 1); /* same struct: no snprintf */
        memmove(c->screen_id[f], c->screen_id[f + 1], (size_t)(c->screen_count - f - 1) * SCREEN_ID);
        memmove(c->screen_wall[f], c->screen_wall[f + 1], (size_t)(c->screen_count - f - 1) * PATH_LEN);
        c->screen_count--;
    }
    return set_and_reload(c);
}

int main(int argc, char **argv)
{
    const char *cmd = argc > 1 ? argv[1] : "";
    while (*cmd == '-') cmd++;
    static Config c; /* big (the lists): not on the stack */

    if (!*cmd || !strcmp(cmd, "startup")) return engine_run(false, !strcmp(cmd, "startup"), NULL, false);
    if (!strcmp(cmd, "screen") && argc > 2) /* started by the engine for a screen with its own wallpaper */
        return engine_run(false, false, argv[2], argc > 3 && !strcmp(argv[3], "1"));
    if (!strcmp(cmd, "crash")) return crash_run(argc, argv); /* started by a part that has just faulted */
    if (!strcmp(cmd, "decode")) return decoder_run();         /* started by media.c, sandboxed */
    if (!strcmp(cmd, "report")) return crash_report(argc > 2 && !strcmp(argv[2], "open"));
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
    static const char *writers[] = {"set", "lock-set", "speed", "brightness", "fps", "resolution", "fit",
                                    "autostart", "change", "pause-apps", "updates"};
    for (size_t i = 0; i < sizeof writers / sizeof *writers; i++)
        if (!strcmp(cmd, writers[i])) { config_lock(); break; }
    if (!strcmp(cmd, "help") || !strcmp(cmd, "h") || !strcmp(cmd, "version")) { usage(); return 0; }
    if (!strcmp(cmd, "quit")) {
        pid_t pid = running_pid();
        if (pid <= 0) return 0;
        kill(pid, SIGTERM);
        for (int i = 0; i < 50 && running_pid() > 0; i++) usleep(100000);
        return 0;
    }
    if (!strcmp(cmd, "pause") || !strcmp(cmd, "resume")) { signal_engine(!strcmp(cmd, "pause") ? SIGUSR1 : SIGUSR2); return 0; }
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
        if (kind_of(id) == KIND_UNKNOWN) { fprintf(stderr, "livewall: don't know how to show %s\n", argv[2]); return 1; }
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
    if (!strcmp(cmd, "pause-apps")) { config_load(&c); return pause_apps_cmd(&c, argc, argv); }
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
        char out[PATH_LEN], dir[PATH_LEN];
        int w = 1920, h = 1080;
        config_load(&c);
        if (argc > 2) snprintf(out, sizeof out, "%s", argv[2]);
        else {
            const char *x = getenv("XDG_CACHE_HOME"), *home = getenv("HOME");
            if (x && *x) snprintf(dir, sizeof dir, "%s", x);
            else snprintf(dir, sizeof dir, "%s/.cache", home ? home : ".");
            mkdir(dir, 0700); /* ~/.cache (or XDG_CACHE_HOME) may not exist yet */
            strncat(dir, "/livewall", sizeof dir - strlen(dir) - 1);
            mkdir(dir, 0755);
            snprintf(out, sizeof out, "%s/lock.png", dir);
        }
        if (argc > 3) sscanf(argv[3], "%dx%d", &w, &h);
        if (w < 16 || h < 16 || w > 7680 || h > 4320) { fprintf(stderr, "livewall: size must be between 16x16 and 7680x4320\n"); return 1; }
        int r = snapshot(c.lock[0] ? c.lock : c.current, out, 8.0, w, h);
        if (!r) puts(out);
        return r;
    }
    if ((!strcmp(cmd, "speed") || !strcmp(cmd, "brightness") || !strcmp(cmd, "fps") || !strcmp(cmd, "resolution")) && argc > 2) {
        config_load(&c);
        int v = atoi(argv[2]);
        if (!strcmp(cmd, "speed")) c.speed = v < 10 ? 10 : v > 400 ? 400 : v;
        else if (!strcmp(cmd, "brightness")) c.brightness = v < 10 ? 10 : v > 100 ? 100 : v;
        else if (!strcmp(cmd, "fps")) c.fps = v < 1 ? 1 : v > 240 ? 240 : v;
        else c.resolution = v < 0 ? 0 : v > 4 ? 4 : v;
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
        config_save(&c);
        return 0;
    }
    if (!strcmp(cmd, "snapshot") && argc > 3) {
        char id[PATH_LEN];
        if (!resolve_id(argv[2], id, sizeof id)) return 1;
        int w = 960, h = 540;
        if (argc > 5) sscanf(argv[5], "%dx%d", &w, &h);
        return snapshot(id, argv[3], argc > 4 ? atof(argv[4]) : 9.0, w, h);
    }
    usage();
    return 1;
}
