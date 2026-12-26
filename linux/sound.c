/* sound.c - see sound.h. PulseAudio's simple interface (libpulse-simple,
 * loaded when needed), which PipeWire desktops answer too: the "monitor" of
 * the default output is what the speakers get. spectrum.c makes the bands. */
#include "lw.h"
#include "sound.h"
#include <dlfcn.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define RATE 48000
#define FRAMES 480    /* 10 ms at a time */
#define RETRY_S 1     /* no sound server, or it went away */

/* From pulse/simple.h and sample.h (their public, fixed interface), so
   building livewall doesn't need them. */
typedef struct { int format; uint32_t rate; uint8_t channels; } PaSpec;
typedef struct { uint32_t maxlength, tlength, prebuf, minreq, fragsize; } PaAttr;
#define PA_SAMPLE_FLOAT32LE 5
#define PA_STREAM_PLAYBACK 1
#define PA_STREAM_RECORD 2
static void *(*pa_new)(const char *, const char *, int, const char *, const char *, const PaSpec *, const void *, const PaAttr *, int *);
static int (*pa_write)(void *, const void *, size_t, int *);
static int (*pa_read)(void *, void *, size_t, int *);
static void (*pa_free)(void *);

static struct {
    pthread_mutex_t lock;
    bool want, running, fresh;
    float out[SPECTRUM_VALUES];
} g = {.lock = PTHREAD_MUTEX_INITIALIZER};

static bool wanted(void)
{
    pthread_mutex_lock(&g.lock);
    bool w = g.want;
    if (!w) g.running = false; /* the thread ends now; sound_start may make a new one */
    pthread_mutex_unlock(&g.lock);
    return w;
}

/* A read may wait for as long as nothing plays, so nobody waits for this
   thread: told to stop, it ends at its next piece of sound, or just carries
   on if it is wanted again before that. */
static void *listen_thread(void *arg)
{
    static float buf[FRAMES * 2], vals[SPECTRUM_VALUES];
    static const PaSpec spec = {PA_SAMPLE_FLOAT32LE, RATE, 2};
    static const PaAttr attr = {~0U, ~0U, ~0U, ~0U, sizeof buf};
    bool said = false;
    (void)arg;
    while (wanted()) {
        void *s = pa_new(NULL, "livewall", PA_STREAM_RECORD, "@DEFAULT_MONITOR@", "wallpaper", &spec, NULL, &attr, NULL);
        if (!s) {
            if (!said) lw_log("no sound output to listen to");
            said = true;
            sleep(RETRY_S);
            continue;
        }
        spectrum_setup(RATE);
        bool on = true;
        while ((on = wanted()) && pa_read(s, buf, sizeof buf, NULL) >= 0)
            for (int i = 0; i < FRAMES; i++)
                if (spectrum_feed(buf[i * 2], buf[i * 2 + 1], vals)) {
                    pthread_mutex_lock(&g.lock);
                    memcpy(g.out, vals, sizeof vals);
                    g.fresh = true;
                    pthread_mutex_unlock(&g.lock);
                }
        pa_free(s);
        if (!on) break;
        sleep(RETRY_S);
    }
    return NULL;
}

static bool load(void)
{
    if (!pa_new) {
        void *lib = dlopen("libpulse-simple.so.0", RTLD_NOW | RTLD_LOCAL);
        if (!lib) return false;
        pa_read = (int (*)(void *, void *, size_t, int *))dlsym(lib, "pa_simple_read");
        pa_free = (void (*)(void *))dlsym(lib, "pa_simple_free");
        pa_new = (void *(*)(const char *, const char *, int, const char *, const char *, const PaSpec *, const void *, const PaAttr *, int *))dlsym(lib, "pa_simple_new");
        pa_write = (int (*)(void *, const void *, size_t, int *))dlsym(lib, "pa_simple_write");
        if (!pa_new || !pa_read || !pa_write || !pa_free) { pa_new = NULL; return false; }
    }
    return true;
}

bool sound_start(void)
{
    if (!load()) return false;
    pthread_mutex_lock(&g.lock);
    bool make = !g.running;
    g.want = g.running = true;
    g.fresh = false;
    pthread_mutex_unlock(&g.lock);
    pthread_t t;
    if (make && pthread_create(&t, NULL, listen_thread, NULL)) { g.running = g.want = false; return false; }
    if (make) pthread_detach(t);
    return true;
}

void sound_stop(void)
{
    pthread_mutex_lock(&g.lock);
    g.want = g.fresh = false;
    pthread_mutex_unlock(&g.lock);
}

bool sound_read(float out[SPECTRUM_VALUES])
{
    pthread_mutex_lock(&g.lock);
    bool fresh = g.fresh;
    if (fresh) memcpy(out, g.out, sizeof g.out);
    g.fresh = false;
    pthread_mutex_unlock(&g.lock);
    return fresh;
}

/* ---- the wallpaper's own sound, from a helper --------------------------- */

#define PLAY_MOST 32        /* sounds at once */
#define REST_MS 1000        /* nothing came for this long: a pause, and the sound server is let go */

static pthread_mutex_t g_plays = PTHREAD_MUTEX_INITIALIZER;
static int g_playing;

static void *play_thread(void *arg)
{
    static const PaSpec spec = {PA_SAMPLE_FLOAT32LE, RATE, 2};
    static const PaAttr attr = {~0U, FRAMES * 2 * sizeof(float) * 10, ~0U, ~0U, ~0U}; /* 100 ms ahead */
    int fd = (int)(intptr_t)arg;
    float buf[FRAMES * 2];
    void *s = NULL;
    for (;;) {
        struct pollfd pf = {fd, POLLIN, 0};
        int r = poll(&pf, 1, s ? REST_MS : -1);
        if (!r) { pa_free(s); s = NULL; continue; }
        if (!s && !(s = pa_new(NULL, "livewall", PA_STREAM_PLAYBACK, NULL, "wallpaper", &spec, NULL, &attr, NULL))) {
            if (pf.revents & POLLHUP) break;
            sleep(RETRY_S);
            continue;
        }
        size_t n = 0;
        ssize_t k = 0;
        while (n < sizeof buf && (k = read(fd, (char *)buf + n, sizeof buf - n)) > 0) n += (size_t)k;
        if (n && pa_write(s, buf, n - n % (2 * sizeof(float)), NULL) < 0) { pa_free(s); s = NULL; }
        if (k <= 0) break;
    }
    if (s) pa_free(s);
    close(fd);
    pthread_mutex_lock(&g_plays);
    g_playing--;
    pthread_mutex_unlock(&g_plays);
    return NULL;
}

void sound_play(int pipe)
{
    struct stat st;
    pthread_attr_t small;
    pthread_t t;
    if (fstat(pipe, &st) || !S_ISFIFO(st.st_mode) || !load()) return; /* only a pipe ends when the helper does */
    pthread_mutex_lock(&g_plays);
    bool room = g_playing < PLAY_MOST;
    if (room) g_playing++;
    pthread_mutex_unlock(&g_plays);
    int fd = room ? fcntl(pipe, F_DUPFD_CLOEXEC, 0) : -1; /* the caller closes its own */
    if (!room) return;
    pthread_attr_init(&small);
    pthread_attr_setstacksize(&small, 256 << 10);
    if (fd < 0 || pthread_create(&t, &small, play_thread, (void *)(intptr_t)fd)) {
        if (fd >= 0) close(fd);
        pthread_mutex_lock(&g_plays);
        g_playing--;
        pthread_mutex_unlock(&g_plays);
    } else pthread_detach(t);
    pthread_attr_destroy(&small);
}
