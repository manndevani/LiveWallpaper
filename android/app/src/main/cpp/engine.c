/* engine.c - livewall on Android: draws the wallpaper on the surfaces Android
 * gives the wallpaper service (home screen, lock screen, preview).
 *
 * One thread draws all of them, with one OpenGL context, so nothing is held
 * twice. It sleeps in its looper and wakes once per drawn frame, just before
 * the screen refresh the frame is for; with no surface in sight it doesn't
 * wake at all. No Java runs and nothing is allocated for a frame.
 *
 * A surface's buffer is as large as the wallpaper is drawn. Where that is less
 * than the screen, the display hardware stretches it, which costs the graphics
 * chip nothing. */
#include "lw.h"
#include <android/bitmap.h>
#include <android/choreographer.h>
#include <android/log.h>
#include <android/looper.h>
#include <android/native_window_jni.h>
#include <jni.h>
#include <math.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define EARLY_S 0.004     /* wake this long before a frame is due; the refresh after that is the one */
#define TOUCH_FADE_S 0.4  /* the light under a finger goes out over this */
#define LONG_AGO 1e6f     /* no touch yet */

typedef struct Surf {
    ANativeWindow *win;
    EGLSurface egl;
    int w, h, bw, bh;       /* the surface, and the buffer drawn for it */
    bool visible;
    float x, y, click_x, click_y; /* in parts of the surface, 0..1; under R.lock, as all of the touch */
    bool down;
    double click_at, up_at;
    struct Surf *next;
} Surf;

typedef struct Job {
    void (*fn)(void *);
    void *arg;
    bool done;
    struct Job *next;
} Job;

static struct {
    pthread_mutex_t lock;
    pthread_cond_t done;
    ALooper *looper;
    AChoreographer *clock;
    Job *jobs, **tail;
    /* the drawing thread's own */
    EGLDisplay dpy;
    EGLConfig cfg;
    EGLContext ctx;
    EGLSurface none, current; /* none: 1x1, for when no surface is drawn on */
    Config conf;
    Shader *shader;
    char shown[PATH_LEN];
    int soft;               /* its Builtin's */
    Surf *surfs;
    bool scheduled;
    double anim, last;      /* last: the screen refresh the last frame was for */
} R = {.lock = PTHREAD_MUTEX_INITIALIZER, .done = PTHREAD_COND_INITIALIZER, .tail = &R.jobs};

static double now_s(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}

/* ---- drawing -------------------------------------------------------------- */

static bool use(EGLSurface s)
{
    if (R.current == s) return true;
    if (!eglMakeCurrent(R.dpy, s, s, R.ctx)) return false;
    R.current = s;
    return true;
}

static void let_go(Surf *s)
{
    if (s->egl == EGL_NO_SURFACE) return;
    if (R.current == s->egl) use(R.none);
    eglDestroySurface(R.dpy, s->egl);
    s->egl = EGL_NO_SURFACE;
}

static void size_buffer(Surf *s)
{
    int k = pick_scale(s->w, s->h, R.conf.resolution);
    if (R.conf.resolution == 0 && k < R.soft) k = R.soft;
    int w = (s->w + k - 1) / k, h = (s->h + k - 1) / k;
    if (w == s->bw && h == s->bh) return;
    s->bw = w;
    s->bh = h;
    let_go(s); /* its next buffer still has the old size */
    ANativeWindow_setBuffersGeometry(s->win, w, h, WINDOW_FORMAT_RGBX_8888);
}

static void draw(Surf *s, double now)
{
    if (s->w <= 0 || s->h <= 0) return;
    size_buffer(s);
    if (s->egl == EGL_NO_SURFACE) s->egl = eglCreateWindowSurface(R.dpy, R.cfg, s->win, NULL);
    if (s->egl == EGL_NO_SURFACE || !use(s->egl)) return;
    Frame f = {.time = R.anim, .phase = phase_at(R.anim)};
    float w = (float)s->bw, h = (float)s->bh;
    pthread_mutex_lock(&R.lock);
    f.mouse[0] = s->x * w;
    f.mouse[1] = s->y * h;
    f.click[0] = s->click_x * w;
    f.click[1] = s->click_y * h;
    f.click_age = s->click_at > 0 ? (float)(now - s->click_at) : LONG_AGO;
    f.mouse_on = s->down ? 1.0f : s->up_at > 0 ? fmaxf(0.0f, 1.0f - (float)((now - s->up_at) / TOUCH_FADE_S)) : 0.0f;
    pthread_mutex_unlock(&R.lock);
    shader_draw(R.shader, s->bw, s->bh, &f, 1);
    dim_draw(R.conf.brightness / 100.0f);
    if (eglSwapBuffers(R.dpy, s->egl)) return;
    EGLint e = eglGetError();
    if (e == EGL_CONTEXT_LOST) { /* the driver started over: so do we; Android starts the wallpaper again */
        lw_log("the graphics driver was reset");
        _exit(1);
    }
    let_go(s); /* made anew for the next frame */
}

static void tick(long t, void *arg);

/* Counted from the refresh the last frame was for, not from now: Android may
   wake us only as often as we draw, and then being a little late once would
   miss every other refresh. */
static void schedule(void)
{
    if (R.scheduled) return;
    R.scheduled = true;
    AChoreographer_postFrameCallbackDelayed(R.clock, tick, NULL, (long)fmax(0.0, (R.last + 1.0 / R.conf.fps - EARLY_S - now_s()) * 1000.0));
}

/* now: the refresh this frame is for. */
static void frame(double now)
{
    bool any = false;
    for (Surf *s = R.surfs; s; s = s->next) any |= s->visible;
    if (!any) { R.last = 0; return; }
    if (R.last > 0) R.anim += (now - R.last) * R.conf.speed / 100.0;
    R.last = now;
    for (Surf *s = R.surfs; s; s = s->next) if (s->visible) draw(s, now);
    schedule();
}

static void tick(long t, void *arg)
{
    (void)arg;
    double now = now_s();
    /* t is that refresh in nanoseconds, but only its low half where long is 32 bits */
    uint32_t late = (uint32_t)(uint64_t)(now * 1e9) - (uint32_t)t;
    R.scheduled = false;
    frame(late < 1000000000u ? now - late * 1e-9 : now);
}

/* ---- the drawing thread, and asking it for something ---------------------- */

static void load(void *arg)
{
    (void)arg;
    config_load(&R.conf);
    if (R.shader && !strcmp(R.shown, R.conf.current)) return;
    use(R.none);
    Shader *s = shader_load(R.conf.current);
    const Builtin *b = builtin_find(R.conf.current);
    if (!s && !R.shader) s = shader_load((b = &g_builtins[0])->id); /* never a black screen */
    if (!s) return;
    R.soft = b ? b->soft : 1;
    shader_free(R.shader);
    R.shader = s;
    strcpy(R.shown, R.conf.current);
}

static bool egl_open(void)
{
    static const EGLint want[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT, EGL_SURFACE_TYPE, EGL_WINDOW_BIT | EGL_PBUFFER_BIT,
                                  EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 0, EGL_DEPTH_SIZE, 0, EGL_STENCIL_SIZE, 0, EGL_NONE};
    static const EGLint es2[] = {EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE}, tiny[] = {EGL_WIDTH, 1, EGL_HEIGHT, 1, EGL_NONE};
    EGLint n = 0;
    R.dpy = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (!eglInitialize(R.dpy, NULL, NULL) || !eglChooseConfig(R.dpy, want, &R.cfg, 1, &n) || n < 1) return false;
    R.ctx = eglCreateContext(R.dpy, R.cfg, EGL_NO_CONTEXT, es2);
    R.none = eglCreatePbufferSurface(R.dpy, R.cfg, tiny);
    return use(R.none);
}

static void *run(void *arg)
{
    (void)arg;
    pthread_setname_np(pthread_self(), "livewall-draw");
    ALooper *l = ALooper_prepare(0);
    R.clock = AChoreographer_getInstance();
    if (!egl_open()) __android_log_print(ANDROID_LOG_ERROR, "livewall", "no OpenGL ES: 0x%x", eglGetError());
    load(NULL);
    pthread_mutex_lock(&R.lock);
    R.looper = l;
    for (;;) {
        Job *j = R.jobs;
        if (j) {
            R.jobs = j->next;
            if (!R.jobs) R.tail = &R.jobs;
            pthread_mutex_unlock(&R.lock);
            j->fn(j->arg);
            pthread_mutex_lock(&R.lock);
            j->done = true;
            pthread_cond_broadcast(&R.done);
            continue;
        }
        pthread_mutex_unlock(&R.lock);
        ALooper_pollOnce(-1, NULL, NULL, NULL);
        pthread_mutex_lock(&R.lock);
    }
    return NULL;
}

/* Runs fn on the drawing thread and waits for it. */
static void ask(void (*fn)(void *), void *arg)
{
    Job j = {.fn = fn, .arg = arg};
    pthread_mutex_lock(&R.lock);
    *R.tail = &j;
    R.tail = &j.next;
    if (R.looper) ALooper_wake(R.looper);
    while (!j.done) pthread_cond_wait(&R.done, &R.lock);
    pthread_mutex_unlock(&R.lock);
}

/* ---- what Java calls (Native.java) ---------------------------------------- */

#define JAVA(type, name) JNIEXPORT type JNICALL Java_io_github_manndevani_livewall_Native_##name
#define SURF(h) ((Surf *)(intptr_t)(h))

JAVA(void, start)(JNIEnv *env, jclass c, jstring dir)
{
    (void)c;
    const char *d = (*env)->GetStringUTFChars(env, dir, NULL);
    setenv("XDG_CONFIG_HOME", d, 1); /* config.c: config.ini is in <dir>/livewall */
    (*env)->ReleaseStringUTFChars(env, dir, d);
    pthread_t t;
    pthread_create(&t, NULL, run, NULL);
    pthread_detach(t);
}

static void add(void *arg) { Surf *s = arg; s->next = R.surfs; R.surfs = s; }
JAVA(jlong, attach)(JNIEnv *env, jclass c, jobject surface)
{
    (void)c;
    Surf *s = calloc(1, sizeof *s);
    s->win = ANativeWindow_fromSurface(env, surface);
    s->egl = EGL_NO_SURFACE;
    ask(add, s);
    return (jlong)(intptr_t)s;
}

static void drop(void *arg)
{
    Surf *s = arg;
    for (Surf **p = &R.surfs; *p; p = &(*p)->next) if (*p == s) { *p = s->next; break; }
    let_go(s);
    ANativeWindow_release(s->win);
}
JAVA(void, detach)(JNIEnv *env, jclass c, jlong h) { (void)env; (void)c; ask(drop, SURF(h)); free(SURF(h)); }

typedef struct { Surf *s; int w, h; } Size;
static void resize(void *arg) { Size *z = arg; z->s->w = z->w; z->s->h = z->h; if (z->s->visible) frame(now_s()); }
JAVA(void, size)(JNIEnv *env, jclass c, jlong h, jint w, jint ht) { (void)env; (void)c; Size z = {SURF(h), w, ht}; ask(resize, &z); }

static void show(void *arg) { Surf *s = arg; s->visible = true; frame(now_s()); }
static void hide(void *arg) { Surf *s = arg; s->visible = false; }
JAVA(void, visible)(JNIEnv *env, jclass c, jlong h, jboolean on) { (void)env; (void)c; ask(on ? show : hide, SURF(h)); }

/* One frame now, for a surface that must not be empty when it appears. */
static void once(void *arg) { draw(arg, now_s()); }
JAVA(void, redraw)(JNIEnv *env, jclass c, jlong h) { (void)env; (void)c; ask(once, SURF(h)); }

JAVA(void, touch)(JNIEnv *env, jclass c, jlong h, jfloat x, jfloat y, jboolean down, jboolean first)
{
    (void)env; (void)c;
    Surf *s = SURF(h);
    pthread_mutex_lock(&R.lock);
    s->x = x;
    s->y = y;
    if (first) { s->click_x = x; s->click_y = y; s->click_at = now_s(); }
    if (s->down && !down) s->up_at = now_s();
    s->down = down;
    pthread_mutex_unlock(&R.lock);
}

JAVA(jint, count)(JNIEnv *env, jclass c) { (void)env; (void)c; return g_builtin_count; }
JAVA(jstring, id)(JNIEnv *env, jclass c, jint i) { (void)c; return (*env)->NewStringUTF(env, g_builtins[i].id); }
JAVA(jstring, name)(JNIEnv *env, jclass c, jint i) { (void)c; return (*env)->NewStringUTF(env, g_builtins[i].name); }
JAVA(jboolean, interactive)(JNIEnv *env, jclass c, jint i) { (void)env; (void)c; return g_builtins[i].interactive; }

/* These two read config.ini themselves: asking the drawing thread would hold up
   the app's window until the graphics have started. */
static Config *settings(void)
{
    Config *c = malloc(sizeof *c);
    if (c) config_load(c);
    return c;
}
JAVA(jint, fps)(JNIEnv *env, jclass c)
{
    (void)env; (void)c;
    Config *s = settings();
    int n = s ? s->fps : 0;
    free(s);
    return n;
}
JAVA(jint, chosen)(JNIEnv *env, jclass c)
{
    (void)env; (void)c;
    Config *s = settings();
    const Builtin *b = s ? builtin_find(s->current) : NULL;
    free(s);
    return b ? (int)(b - g_builtins) : 0;
}

static void put(Config *c, void *id) { snprintf(c->current, sizeof c->current, "%s", (const char *)id); }
JAVA(void, reload)(JNIEnv *env, jclass c) { (void)env; (void)c; ask(load, NULL); }
JAVA(void, choose)(JNIEnv *env, jclass c, jint i)
{
    (void)env; (void)c;
    config_edit(put, (void *)g_builtins[i].id);
    ask(load, NULL);
}

typedef struct { const char *id; int w, h, stride; uint8_t *px; double at; bool ok; } Shot;
static void shoot(void *arg)
{
    Shot *z = arg;
    GLuint fbo, tex;
    use(R.none);
    Shader *s = shader_load(z->id);
    uint8_t *rows = malloc((size_t)z->w * (size_t)z->h * 4);
    glGenFramebuffers(1, &fbo);
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, z->w, z->h, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    if (s && rows && glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE) {
        Frame f = {.time = z->at, .phase = phase_at(z->at)};
        fake_mouse(&f, z->w, z->h, z->at);
        shader_draw(s, z->w, z->h, &f, 1);
        glReadPixels(0, 0, z->w, z->h, GL_RGBA, GL_UNSIGNED_BYTE, rows);
        for (int y = 0; y < z->h; y++) memcpy(z->px + (size_t)y * (size_t)z->stride, rows + (size_t)(z->h - 1 - y) * (size_t)z->w * 4, (size_t)z->w * 4);
        z->ok = true;
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &tex);
    shader_free(s);
    free(rows);
}
/* A picture of built-in i, seconds in, filling the bitmap (as livewall -snapshot). */
JAVA(jboolean, picture)(JNIEnv *env, jclass c, jint i, jobject bitmap, jdouble at)
{
    (void)c;
    AndroidBitmapInfo b;
    void *px;
    if (AndroidBitmap_getInfo(env, bitmap, &b) || b.format != ANDROID_BITMAP_FORMAT_RGBA_8888 || AndroidBitmap_lockPixels(env, bitmap, &px)) return false;
    Shot z = {.id = g_builtins[i].id, .w = (int)b.width, .h = (int)b.height, .stride = (int)b.stride, .px = px, .at = at};
    ask(shoot, &z);
    AndroidBitmap_unlockPixels(env, bitmap);
    return z.ok;
}
