/* sound.c - see sound.h. PulseAudio's simple interface (libpulse-simple,
 * loaded when needed), which PipeWire desktops answer too: the "monitor" of
 * the default output is what the speakers get. spectrum.c makes the bands. */
#include "lw.h"
#include "sound.h"
#include <dlfcn.h>
#include <pthread.h>
#include <string.h>
#include <unistd.h>

#define RATE 48000
#define FRAMES 480    /* 10 ms at a time */
#define RETRY_S 1     /* no sound server, or it went away */

/* From pulse/simple.h and sample.h (their public, fixed interface), so
   building livewall doesn't need them. */
typedef struct { int format; uint32_t rate; uint8_t channels; } PaSpec;
typedef struct { uint32_t maxlength, tlength, prebuf, minreq, fragsize; } PaAttr;
#define PA_SAMPLE_FLOAT32LE 5
#define PA_STREAM_RECORD 2
static void *(*pa_new)(const char *, const char *, int, const char *, const char *, const PaSpec *, const void *, const PaAttr *, int *);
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
            if (!said) lw_log("web: no sound output to listen to");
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

bool sound_start(void)
{
    if (!pa_new) {
        void *lib = dlopen("libpulse-simple.so.0", RTLD_NOW | RTLD_LOCAL);
        if (!lib) return false;
        pa_read = (int (*)(void *, void *, size_t, int *))dlsym(lib, "pa_simple_read");
        pa_free = (void (*)(void *))dlsym(lib, "pa_simple_free");
        pa_new = (void *(*)(const char *, const char *, int, const char *, const char *, const PaSpec *, const void *, const PaAttr *, int *))dlsym(lib, "pa_simple_new");
        if (!pa_new || !pa_read || !pa_free) { pa_new = NULL; return false; }
    }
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
