/* engine.c - livewall on Android: draws the wallpaper on the surfaces Android
 * gives the wallpaper service (home screen, lock screen, preview).
 *
 * One thread draws all of them, with one OpenGL context, so nothing is held
 * twice. It sleeps in its looper and wakes once per drawn frame, just before
 * the screen refresh the frame is for; with no surface in sight it doesn't
 * wake at all. No Java runs and nothing is allocated for a frame.
 *
 * The user's own pictures and videos are opened in Java (Media.java, Video.java)
 * and handed over as a picture or a stream of them. A video that needs nothing
 * done to it goes from the video chip to the surface without passing here.
 *
 * A surface's buffer is as large as the wallpaper is drawn. Where that is less
 * than the screen, the display hardware stretches it, which costs the graphics
 * chip nothing. */
#include "lw.h"
#include <GLES2/gl2ext.h>
#include <android/bitmap.h>
#include <android/choreographer.h>
#include <android/log.h>
#include <android/looper.h>
#include <android/native_window_jni.h>
#include <android/surface_texture.h>
#include <android/surface_texture_jni.h>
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

/* What is drawn here. NOTHING: a video goes straight to the surfaces, or a file is still being opened. */
typedef enum { SHOW_NOTHING, SHOW_SHADER, SHOW_IMAGE, SHOW_VIDEO } Show;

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
    Show show;
    bool paused;            /* each surface keeps the frame it has */
    GLuint tex;             /* the picture, or the video's current frame */
    int tex_w, tex_h;       /* its size as seen */
    ASurfaceTexture *video;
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
    s->bw = s->bh = 0;
}

static void size_buffer(Surf *s)
{
    int k = R.show == SHOW_SHADER ? pick_scale(s->w, s->h, R.conf.resolution) : 1;
    if (R.show == SHOW_SHADER && R.conf.resolution == 0 && k < R.soft) k = R.soft;
    int w = (s->w + k - 1) / k, h = (s->h + k - 1) / k;
    if (w == s->bw && h == s->bh) return;
    let_go(s); /* its next buffer still has the old size */
    s->bw = w;
    s->bh = h;
    ANativeWindow_setBuffersGeometry(s->win, w, h, WINDOW_FORMAT_RGBX_8888);
}

static void draw_video(int w, int h)
{
    static GLuint prog;
    static GLint u_m, u_scale;
    if (!prog) {
        prog = pass_program(
            "#extension GL_OES_EGL_image_external : require\n"
            "varying vec2 uv;\n"
            "uniform samplerExternalOES t;\n"
            "uniform mat4 m;\n"
            "uniform vec2 scale;\n"
            "void main() {\n"
            "    vec2 q = (uv - 0.5) * scale + 0.5;\n"
            "    bool inside = q.x >= 0.0 && q.x <= 1.0 && q.y >= 0.0 && q.y <= 1.0;\n"
            "    gl_FragColor = inside ? vec4(texture2D(t, (m * vec4(q, 0.0, 1.0)).xy).rgb, 1.0) : vec4(0.0, 0.0, 0.0, 1.0);\n"
            "}\n");
        u_m = glGetUniformLocation(prog, "m");
        u_scale = glGetUniformLocation(prog, "scale");
    }
    float m[16], sx, sy;
    ASurfaceTexture_getTransformMatrix(R.video, m); /* its crop and which way up it is */
    fit_scale(R.tex_w, R.tex_h, w, h, R.conf.fit, &sx, &sy);
    glUseProgram(prog);
    glUniformMatrix4fv(u_m, 1, GL_FALSE, m);
    glUniform2f(u_scale, sx, sy);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_EXTERNAL_OES, R.tex);
    pass_draw();
}

static void draw(Surf *s, double now)
{
    if (s->w <= 0 || s->h <= 0 || R.show == SHOW_NOTHING) return;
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
    glViewport(0, 0, s->bw, s->bh);
    glDisable(GL_BLEND);
    if (R.show == SHOW_IMAGE) tex_draw(R.tex, R.tex_w, R.tex_h, s->bw, s->bh, R.conf.fit, true);
    else if (R.show == SHOW_VIDEO) draw_video(s->bw, s->bh);
    else shader_draw(R.shader, s->bw, s->bh, &f, 1);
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

/* now: the refresh this frame is for. A picture is drawn once; a video's next
   frame comes from its decoder. */
static void frame(double now)
{
    bool moves = R.show == SHOW_SHADER && !R.paused;
    bool any = false;
    for (Surf *s = R.surfs; s; s = s->next) any |= s->visible;
    if (!any) { R.last = 0; return; }
    if (moves && R.last > 0) R.anim += (now - R.last) * R.conf.speed / 100.0;
    R.last = moves ? now : 0;
    for (Surf *s = R.surfs; s; s = s->next) if (s->visible) draw(s, now);
    if (moves) schedule();
}

static void tick(long t, void *arg)
{
    (void)arg;
    double now = now_s();
    /* t is that refresh in nanoseconds, but only its low half where long is 32 bits */
    uint32_t late = (uint32_t)(uint64_t)(now * 1e9) - (uint32_t)t;
    R.scheduled = false;
    if (R.show != SHOW_SHADER || R.paused) return;
    frame(late < 1000000000u ? now - late * 1e-9 : now);
}

/* ---- the drawing thread, and asking it for something ---------------------- */

/* Lets the picture, the video or the shader go. */
static void clear(void)
{
    use(R.none);
    if (R.video) {
        ASurfaceTexture_detachFromGLContext(R.video); /* deletes the texture too */
        ASurfaceTexture_release(R.video);
        R.video = NULL;
    } else if (R.tex) {
        glDeleteTextures(1, &R.tex);
    }
    R.tex = 0;
    R.tex_w = R.tex_h = 0;
    shader_free(R.shader);
    R.shader = NULL;
    R.show = SHOW_NOTHING;
}

static void show_shader(const Builtin *b)
{
    clear();
    R.shader = shader_load(b->id);
    R.soft = b->soft;
    R.show = SHOW_SHADER;
}

/* Nothing of ours may hold the surfaces while a video writes to them. */
static void step_aside(void *arg)
{
    (void)arg;
    clear();
    for (Surf *s = R.surfs; s; s = s->next) let_go(s);
}

/* config.ini has changed. One of the user's files is opened by Java, which hands it over then. */
static void load(void *arg)
{
    (void)arg;
    config_load(&R.conf);
    if (strcmp(R.shown, R.conf.current)) {
        const Builtin *b = builtin_find(R.conf.current);
        if (b) show_shader(b);
        else step_aside(NULL);
        strcpy(R.shown, R.conf.current);
    }
    frame(now_s());
}

/* The user's file can't be shown: never a black screen. */
static void fall_back(void *arg)
{
    (void)arg;
    show_shader(&g_builtins[0]);
    frame(now_s());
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

JAVA(void, reload)(JNIEnv *env, jclass c) { (void)env; (void)c; ask(load, NULL); }
JAVA(void, fallBack)(JNIEnv *env, jclass c) { (void)env; (void)c; ask(fall_back, NULL); }
JAVA(void, stepAside)(JNIEnv *env, jclass c) { (void)env; (void)c; ask(step_aside, NULL); }

static void pause_all(void *arg) { R.paused = *(bool *)arg; if (!R.paused) frame(now_s()); }
JAVA(void, pause)(JNIEnv *env, jclass c, jboolean on) { (void)env; (void)c; bool p = on; ask(pause_all, &p); }

typedef struct { int w, h; void *px; ASurfaceTexture *video; } Handed;

static void image_in(void *arg)
{
    Handed *z = arg;
    use(R.none);
    if (R.show != SHOW_IMAGE) {
        clear();
        glGenTextures(1, &R.tex);
        R.show = SHOW_IMAGE;
    }
    glBindTexture(GL_TEXTURE_2D, R.tex);
    if (z->w == R.tex_w && z->h == R.tex_h) glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, z->w, z->h, GL_RGBA, GL_UNSIGNED_BYTE, z->px);
    else {
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, z->w, z->h, 0, GL_RGBA, GL_UNSIGNED_BYTE, z->px);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        R.tex_w = z->w;
        R.tex_h = z->h;
    }
    frame(now_s());
}
JAVA(void, image)(JNIEnv *env, jclass c, jobject bitmap)
{
    (void)c;
    AndroidBitmapInfo b;
    Handed z = {0};
    if (AndroidBitmap_getInfo(env, bitmap, &b) || b.format != ANDROID_BITMAP_FORMAT_RGBA_8888 || b.stride != b.width * 4) return;
    if (AndroidBitmap_lockPixels(env, bitmap, &z.px)) return;
    z.w = (int)b.width;
    z.h = (int)b.height;
    ask(image_in, &z);
    AndroidBitmap_unlockPixels(env, bitmap);
}

static void video_in(void *arg)
{
    Handed *z = arg;
    clear();
    glGenTextures(1, &R.tex);
    if (ASurfaceTexture_attachToGLContext(z->video, R.tex)) lw_log("the video can't be drawn");
    R.video = z->video;
    R.tex_w = z->w;
    R.tex_h = z->h; /* shown from its first frame on */
}
JAVA(void, video)(JNIEnv *env, jclass c, jobject texture, jint w, jint h)
{
    (void)c;
    Handed z = {.w = w, .h = h, .video = ASurfaceTexture_fromSurfaceTexture(env, texture)};
    if (z.video) ask(video_in, &z);
}

static void video_frame(void *arg)
{
    (void)arg;
    if (!R.video || !use(R.none) || ASurfaceTexture_updateTexImage(R.video)) return;
    R.show = SHOW_VIDEO;
    frame(now_s());
}
JAVA(void, videoFrame)(JNIEnv *env, jclass c) { (void)env; (void)c; ask(video_frame, NULL); }

JAVA(jint, count)(JNIEnv *env, jclass c) { (void)env; (void)c; return g_builtin_count; }
JAVA(jstring, id)(JNIEnv *env, jclass c, jint i) { (void)c; return (*env)->NewStringUTF(env, g_builtins[i].id); }
JAVA(jstring, name)(JNIEnv *env, jclass c, jint i) { (void)c; return (*env)->NewStringUTF(env, g_builtins[i].name); }
JAVA(jboolean, interactive)(JNIEnv *env, jclass c, jint i) { (void)env; (void)c; return g_builtins[i].interactive; }

/* ---- config.ini ----
   Read and written on the caller's thread: asking the drawing thread would hold
   up the app's window until the graphics have started. */

static Config *settings(void)
{
    Config *c = malloc(sizeof *c);
    if (c) config_load(c);
    return c;
}

/* The settings that are a number, by their name in config.ini. */
static int *number(Config *c, const char *key, bool **sw)
{
    *sw = NULL;
    if (!strcmp(key, "speed")) return &c->speed;
    if (!strcmp(key, "brightness")) return &c->brightness;
    if (!strcmp(key, "fps")) return &c->fps;
    if (!strcmp(key, "resolution")) return &c->resolution;
    if (!strcmp(key, "fit")) return (int *)&c->fit;
    if (!strcmp(key, "pause_on_battery")) *sw = &c->pause_battery;
    return NULL;
}

JAVA(jint, get)(JNIEnv *env, jclass c, jstring key)
{
    (void)c;
    const char *k = (*env)->GetStringUTFChars(env, key, NULL);
    Config *s = settings();
    bool *sw = NULL;
    int *n = s ? number(s, k, &sw) : NULL, v = n ? *n : sw ? *sw : 0;
    free(s);
    (*env)->ReleaseStringUTFChars(env, key, k);
    return v;
}

typedef struct { const char *text; int value; bool ok; } Change;
static void change(jstring text, JNIEnv *env, int value, ConfigEditFn fn, Change *z)
{
    z->text = (*env)->GetStringUTFChars(env, text, NULL);
    z->value = value;
    config_edit(fn, z);
    (*env)->ReleaseStringUTFChars(env, text, z->text);
}

static void put_number(Config *c, void *arg)
{
    Change *z = arg;
    bool *sw;
    int *n = number(c, z->text, &sw);
    if (n) *n = z->value;
    else if (sw) *sw = z->value != 0;
}
JAVA(void, set)(JNIEnv *env, jclass c, jstring key, jint value) { (void)c; Change z = {0}; change(key, env, value, put_number, &z); }

static void put_current(Config *c, void *arg) { snprintf(c->current, sizeof c->current, "%s", ((Change *)arg)->text); }
JAVA(void, choose)(JNIEnv *env, jclass c, jstring id) { (void)c; Change z = {0}; change(id, env, 0, put_current, &z); }

JAVA(jstring, current)(JNIEnv *env, jclass c)
{
    (void)c;
    Config *s = settings();
    jstring id = (*env)->NewStringUTF(env, s ? s->current : g_builtins[0].id);
    free(s);
    return id;
}

/* The user's files, as Android names them (content://…). */
JAVA(jobjectArray, library)(JNIEnv *env, jclass c)
{
    (void)c;
    Config *s = settings();
    int n = s ? s->lib_count : 0;
    jobjectArray a = (*env)->NewObjectArray(env, n, (*env)->FindClass(env, "java/lang/String"), NULL);
    for (int i = 0; a && i < n; i++) {
        jstring t = (*env)->NewStringUTF(env, s->lib[i]);
        (*env)->SetObjectArrayElement(env, a, i, t);
        (*env)->DeleteLocalRef(env, t);
    }
    free(s);
    return a;
}

static void lib_put(Config *c, void *arg)
{
    Change *z = arg;
    z->ok = strlen(z->text) < PATH_LEN && lib_add(c, z->text);
}
/* False if there is no room for more. */
JAVA(jboolean, add)(JNIEnv *env, jclass c, jstring id) { (void)c; Change z = {0}; change(id, env, 0, lib_put, &z); return z.ok; }

static void lib_drop(Config *c, void *arg)
{
    const char *id = ((Change *)arg)->text;
    int r = 0;
    for (int i = 0; i < c->lib_count; i++)
        if (strcmp(c->lib[i], id)) { if (r != i) memcpy(c->lib[r], c->lib[i], PATH_LEN); r++; }
    c->lib_count = r;
    if (!strcmp(c->current, id)) snprintf(c->current, sizeof c->current, "%s", g_builtins[0].id);
}
JAVA(void, remove)(JNIEnv *env, jclass c, jstring id) { (void)c; Change z = {0}; change(id, env, 0, lib_drop, &z); }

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
