/* clock.c - the desktop clock (src/clockface.h draws it): a small surface of
 * its own over the wallpaper, as on Windows, so it works over every kind of
 * wallpaper and nothing is redrawn for it. On X11 without a compositor
 * see-through windows don't exist: there it is drawn into the wallpaper.
 *
 * The styles with text are drawn once a minute by a copy of livewall that
 * lives a moment (clocktext.c), so fonts never load into the engine. */
#include "lw.h"
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static struct {
    int style, size, x, y;
    char screen[SCREEN_ID];
    bool on;                 /* it is shown */
    bool again;              /* something changed: draw it now */
    long long shown, asked;  /* the minute (Hands: the second) it shows; the one being drawn */
    int fails;
    int sx, sy;              /* where its screen starts in the wallpaper's surface */
    /* the copy drawing it */
    int fd;
    pid_t pid;
    char *buf;
    size_t len, cap;
    /* drawn into the wallpaper */
    ClockPic over;
    bool fresh;
} K = {.fd = -1};

static long long stamp(void)
{
    time_t t = time(NULL);
    return K.style == CLOCK_HANDS ? (long long)t : (long long)t / 60;
}

static void job_end(void)
{
    if (K.fd >= 0) close(K.fd);
    free(K.buf);
    K.fd = -1;
    K.buf = NULL;
    K.len = K.cap = 0;
}

static void drop(const Backend *b)
{
    job_end();
    if (K.on) b->clock_show(NULL);
    clock_free(K.over.px);
    memset(&K.over, 0, sizeof K.over);
    K.on = false;
}

/* True: the wallpaper has to be drawn again to show it. */
static bool put(const Backend *b, ClockPic *p, long long at)
{
    K.on = true;
    K.again = false;
    K.shown = at;
    clock_free(K.over.px);
    memset(&K.over, 0, sizeof K.over);
    if (b->clock_show(p)) { clock_free(p->px); return false; }
    K.over = *p;
    K.fresh = true;
    return true;
}

static void job_start(int w, int h)
{
    int p[2];
    char a[6][16];
    const char *exe = self_exe();
    const int v[6] = {K.style, K.size, K.x, K.y, w, h};
    if (pipe2(p, O_CLOEXEC)) return;
    for (int i = 0; i < 6; i++) snprintf(a[i], sizeof a[i], "%d", v[i]);
    K.pid = fork();
    if (!K.pid) {
        sigset_t none;
        sigemptyset(&none);
        sigprocmask(SIG_SETMASK, &none, NULL);
        dup2(p[1], 1);
        execl(exe, "livewall", "-clock-draw", a[0], a[1], a[2], a[3], a[4], a[5], (char *)NULL);
        _exit(127);
    }
    close(p[1]);
    if (K.pid < 0) { close(p[0]); return; }
    fcntl(p[0], F_SETFL, O_NONBLOCK);
    K.fd = p[0];
}

void clock_again(void) { K.again = true; }
int clock_fd(void) { return K.fd; }

bool clock_poll(const Config *c, const Backend *b, bool seen)
{
    int w, h;
    if (!c->clock) {
        bool in = K.over.px != NULL; /* it was drawn into the wallpaper: that is drawn again, without it */
        if (K.on || K.fd >= 0) drop(b);
        K.style = CLOCK_OFF;
        return in;
    }
    if (K.style != c->clock || K.size != c->clock_size || K.x != c->clock_x || K.y != c->clock_y || strcmp(K.screen, c->clock_screen)) {
        job_end();
        K.style = c->clock;
        K.size = c->clock_size;
        K.x = c->clock_x;
        K.y = c->clock_y;
        snprintf(K.screen, sizeof K.screen, "%s", c->clock_screen);
        K.again = true;
        K.fails = 0;
    }
    if (K.fd >= 0 || !seen || K.fails > 2) return false;
    long long now = stamp();
    if (!K.again && K.on && now == K.shown) return false;
    if (!b->clock_size(K.screen, &K.sx, &K.sy, &w, &h)) return false; /* not now */
    if (K.style != CLOCK_HANDS) {
        K.asked = now;
        K.again = false;
        job_start(w, h);
        return false;
    }
    time_t t = (time_t)now;
    struct tm tm;
    tzset(); /* the time zone may have changed */
    localtime_r(&t, &tm);
    ClockLook l = {K.style, K.size, K.x, K.y, tm.tm_hour, tm.tm_min, tm.tm_sec};
    ClockPic p;
    return clock_face(&l, w, h, NULL, NULL, &p) && put(b, &p, now);
}

bool clock_service(const Backend *b)
{
    for (;;) {
        if (K.len == K.cap) {
            size_t cap = K.cap ? K.cap * 2 : 1 << 18;
            char *n = cap <= 1u << 28 ? realloc(K.buf, cap) : NULL;
            if (!n) { job_end(); K.fails = 3; return false; }
            K.buf = n;
            K.cap = cap;
        }
        ssize_t r = read(K.fd, K.buf + K.len, K.cap - K.len);
        if (r > 0) { K.len += (size_t)r; continue; }
        if (r < 0 && errno == EINTR) continue;
        if (r < 0 && errno == EAGAIN) return false;
        break;
    }
    ClockPic p;
    bool redraw = false, ok = K.len > sizeof p;
    if (ok) {
        memcpy(&p, K.buf, sizeof p);
        size_t n = p.w > 0 && p.h > 0 ? (size_t)p.w * (size_t)p.h * 4 : 0;
        ok = n && K.len == sizeof p + n && (p.px = clock_alloc(n)) != NULL;
        if (ok) memcpy(p.px, K.buf + sizeof p, n);
    }
    job_end();
    if (ok) { K.fails = 0; redraw = put(b, &p, K.asked); }
    else if (++K.fails > 2) lw_log("the clock can't be drawn, so it stays off until its settings change");
    else K.again = true;
    return redraw;
}

/* Seconds until the second hand moves; long for a clock that needs no more than the poll. */
double clock_wait(void)
{
    struct timespec ts;
    if (K.style != CLOCK_HANDS || !K.on) return 3600;
    clock_gettime(CLOCK_REALTIME, &ts);
    return (long long)ts.tv_sec == K.shown ? 1.0 - ts.tv_nsec * 1e-9 : 3600;
}

void clock_over(int w, int h)
{
    static GLuint prog, tex;
    if (!K.over.px) return;
    if (!prog) {
        prog = pass_program("varying vec2 uv;\nuniform sampler2D t;\n"
                            "void main() { gl_FragColor = texture2D(t, vec2(uv.x, 1.0 - uv.y)).bgra; }\n");
        glGenTextures(1, &tex);
    }
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, tex);
    if (K.fresh) {
        K.fresh = false;
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST); /* drawn pixel for pixel */
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, K.over.w, K.over.h, 0, GL_RGBA, GL_UNSIGNED_BYTE, K.over.px);
    }
    glUseProgram(prog);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glViewport(K.sx + K.over.x, h - (K.sy + K.over.y) - K.over.h, K.over.w, K.over.h);
    pass_draw();
    glDisable(GL_BLEND);
    glViewport(0, 0, w, h);
}

void clock_close(const Backend *b) { drop(b); }
