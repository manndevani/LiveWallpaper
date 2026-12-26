/* clip_mpv.c - videos inside scenes on Linux, with the system's libmpv (clip.h), loaded when the first one is opened.
 * mpv decodes and keeps its own time, and draws into our picture when it has a new frame; it is put right when it is
 * off by more than can be seen. The video's bytes are read from memory: it opens no file. */
#include "clip.h"
#ifdef NAT_GLES
#include <EGL/egl.h>
#include <dlfcn.h>
#include <mpv/client.h>
#include <mpv/render_gl.h>
#include <mpv/stream_cb.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

static struct {
    void *lib;
    __typeof__(mpv_create) *create;
    __typeof__(mpv_initialize) *initialize;
    __typeof__(mpv_set_option_string) *option;
    __typeof__(mpv_set_property_async) *set;
    __typeof__(mpv_get_property) *get;
    __typeof__(mpv_command) *command;
    __typeof__(mpv_command_async) *later;
    __typeof__(mpv_wait_event) *event;
    __typeof__(mpv_terminate_destroy) *destroy;
    __typeof__(mpv_stream_cb_add_ro) *stream;
    __typeof__(mpv_render_context_create) *render_create;
    __typeof__(mpv_render_context_update) *render_update;
    __typeof__(mpv_render_context_render) *render;
    __typeof__(mpv_render_context_free) *render_free;
} M;

static int load(void)
{
    static const char *const kLib[] = { "libmpv.so.2", "libmpv.so.1", "libmpv.so" };
    static const struct { const char *name; void **to; } kSym[] = {
        { "mpv_create", (void **)&M.create }, { "mpv_initialize", (void **)&M.initialize }, { "mpv_set_option_string", (void **)&M.option },
        { "mpv_set_property_async", (void **)&M.set }, { "mpv_get_property", (void **)&M.get }, { "mpv_command", (void **)&M.command },
        { "mpv_command_async", (void **)&M.later }, { "mpv_wait_event", (void **)&M.event }, { "mpv_terminate_destroy", (void **)&M.destroy },
        { "mpv_stream_cb_add_ro", (void **)&M.stream }, { "mpv_render_context_create", (void **)&M.render_create },
        { "mpv_render_context_update", (void **)&M.render_update }, { "mpv_render_context_render", (void **)&M.render },
        { "mpv_render_context_free", (void **)&M.render_free } };
    uint32_t i;
    if (M.lib)
        return M.render_free != NULL;
    for (i = 0; !M.lib && i < sizeof kLib / sizeof *kLib; i++)
        M.lib = dlopen(kLib[i], RTLD_NOW | RTLD_LOCAL);
    for (i = 0; M.lib && i < sizeof kSym / sizeof *kSym; i++)
        if (!(*kSym[i].to = dlsym(M.lib, kSym[i].name))) {
            M.render_free = NULL;
            return 0;
        }
    return M.lib != NULL;
}

struct Clips { Clip *first; };
struct Clip {
    Clip *next;
    Clips *all;
    Gfx *g;
    GfxTex *tex;
    mpv_handle *m;
    mpv_render_context *r;
    Bytes file;
    uint32_t w, h;
    double length, fps, rate, from, since, checked; /* it was at `from` at the moment `since`, and goes on at `rate` */
    uint8_t playing, seeking, shown, ended;    /* seeking: 1 asked, 2 begun */
};

enum { OPEN_MOST = 10, FRAME_MOST = 5 };       /* seconds it may take to open, and to find one frame */
static const double kOff = 0.25;               /* seconds it may be off */

static double now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + t.tv_nsec * 1e-9;
}

/* ---- the file, from memory ---- */

typedef struct { Bytes b; uint64_t at; } Reader;
static int64_t reads(void *p, char *to, uint64_t n)
{
    Reader *r = p;
    uint64_t left = r->b.n - r->at;
    n = n < left ? n : left;
    memcpy(to, r->b.p + r->at, n);
    r->at += n;
    return (int64_t)n;
}
static int64_t seeks(void *p, int64_t to)
{
    Reader *r = p;
    if (to < 0 || (uint64_t)to > r->b.n)
        return MPV_ERROR_GENERIC;
    r->at = (uint64_t)to;
    return to;
}
static int64_t size(void *p) { return (int64_t)((Reader *)p)->b.n; }
static void closes(void *p) { nat_free(p); }
static int opens(void *with, char *uri, mpv_stream_cb_info *i)
{
    Reader *r = nat_alloc(sizeof *r);
    (void)uri;
    if (!r)
        return MPV_ERROR_LOADING_FAILED;
    r->b = ((Clip *)with)->file;
    i->cookie = r;
    i->read_fn = reads;
    i->seek_fn = seeks;
    i->size_fn = size;
    i->close_fn = closes;
    return 0;
}

static void *proc(void *with, const char *name)
{
    (void)with;
    return (void *)eglGetProcAddress(name);
}

/* ---- playing ---- */

static void hears(Clip *c, double wait) /* what mpv has to say, waiting for the first of it */
{
    mpv_event *e;
    for (; (e = M.event(c->m, wait))->event_id != MPV_EVENT_NONE; wait = 0)
        if (e->event_id == MPV_EVENT_END_FILE || e->event_id == MPV_EVENT_SHUTDOWN)
            c->ended = 1;
        else if (e->event_id == MPV_EVENT_SEEK && c->seeking)
            c->seeking = 2;
        else if (e->event_id == MPV_EVENT_PLAYBACK_RESTART && c->seeking == 2)
            c->seeking = 0;
}

static void play(Clip *c, int on)
{
    int pause = !on;
    if (c->playing == on)
        return;
    c->playing = (uint8_t)on;
    M.set(c->m, 0, "pause", MPV_FORMAT_FLAG, &pause);
}

static void go(Clip *c, double t)
{
    char at[32];
    const char *seek[] = { "seek", at, "absolute+exact", NULL };
    snprintf(at, sizeof at, "%.4f", c->fps > 0 ? nat_floor(t * c->fps + 0.001) / c->fps : t); /* mpv takes the frame after a moment, not the one before */
    if (M.later(c->m, 0, seek) >= 0)
        c->seeking = 1;
    c->from = t;
    c->since = c->checked = now();
}

static double off(const Clip *c, double a, double b) /* how far apart, on a loop */
{
    double d = a > b ? a - b : b - a;
    return c->length > 0 && d > c->length / 2 ? c->length - d : d;
}

static int draw(Clip *c, int again) /* the newest frame, if there is one that isn't drawn yet, or again */
{
    int flip = 0, wait = 0;
    mpv_opengl_fbo to = { 0 };
    mpv_render_param p[] = { { MPV_RENDER_PARAM_OPENGL_FBO, &to }, { MPV_RENDER_PARAM_FLIP_Y, &flip }, { MPV_RENDER_PARAM_BLOCK_FOR_TARGET_TIME, &wait },
        { MPV_RENDER_PARAM_INVALID, NULL } };
    if (!(M.render_update(c->r) & MPV_RENDER_UPDATE_FRAME) && !again)
        return 0;
    to.w = (int)c->w;
    to.h = (int)c->h;
    to.fbo = (int)gfx_lend(c->g, c->tex);
    M.render(c->r, p);
    gfx_forget(c->g);
    return 1;
}

int clip_show(Clip *c, double t, double rate, int exact)
{
    double at = now(), should = c->from + (at - c->since) * c->rate, is;
    c->shown = 1;
    if (exact) {
        play(c, 0);
        while (c->seeking && now() < at + FRAME_MOST && !c->ended)
            hears(c, 0.05);
        go(c, t);
        c->rate = 0;
        while (now() < at + FRAME_MOST && !c->ended && c->seeking) {
            hears(c, 0.005);
            draw(c, 0); /* mpv waits for that before it goes on */
        }
        draw(c, 1);
        return !c->ended;
    }
    hears(c, 0);
    if (c->ended)
        return 0;
    if (rate != c->rate) {
        if (rate > 0)
            M.set(c->m, 0, "speed", MPV_FORMAT_DOUBLE, &rate);
        c->rate = rate;
        c->from = t;
        c->since = at;
        c->checked = 0;
    } else if (c->length > 0) {
        while (should >= c->length)
            should -= c->length;
        if (off(c, should, t) > (rate > 0 ? kOff : 0)) /* a script moved it, or the scene stood still */
            c->checked = 0;
        c->from = t;
        c->since = at;
    }
    play(c, rate > 0);
    if (!c->seeking && at - c->checked > 1 && M.get(c->m, "time-pos", MPV_FORMAT_DOUBLE, &is) >= 0) {
        c->checked = at;
        if (off(c, is, t) > (rate > 0 ? kOff : 0.02))
            go(c, t);
    }
    draw(c, 0);
    return 1;
}

void clips_rest(Clips *all, int every)
{
    Clip *c;
    for (c = all ? all->first : NULL; c; c = c->next) {
        if (every || !c->shown)
            play(c, 0);
        c->shown = 0;
    }
}

static int start(Clip *c)
{
    static const char *const kOption[][2] = { { "vo", "libmpv" }, { "profile", "fast" }, { "hwdec", "auto-safe" }, { "loop-file", "inf" }, { "audio", "no" },
        { "sub", "no" }, { "keep-open", "yes" }, { "osc", "no" }, { "terminal", "no" }, { "input-default-bindings", "no" }, { "config", "no" },
        { "load-scripts", "no" }, { "ytdl", "no" }, { "input-ipc-server", "" }, { "demuxer-max-bytes", "1MiB" }, { "demuxer-max-back-bytes", "512KiB" },
        { "keepaspect", "no" }, { "pause", "yes" }, { "video-timing-offset", "0" }, { "dither-depth", "no" } };
    const char *file[] = { "loadfile", "livewall://video", NULL };
    mpv_opengl_init_params gl = { .get_proc_address = proc };
    mpv_render_param p[] = { { MPV_RENDER_PARAM_API_TYPE, (void *)MPV_RENDER_API_TYPE_OPENGL }, { MPV_RENDER_PARAM_OPENGL_INIT_PARAMS, &gl },
        { MPV_RENDER_PARAM_INVALID, NULL } };
    int64_t w = 0, h = 0;
    double until = now() + OPEN_MOST;
    uint32_t i;
    int ok;
    c->m = M.create();
    if (!c->m)
        return 0;
    for (i = 0; i < sizeof kOption / sizeof *kOption; i++)
        M.option(c->m, kOption[i][0], kOption[i][1]);
    if (M.initialize(c->m) < 0 || M.stream(c->m, "livewall", c, opens) < 0)
        return 0;
    gfx_lend(c->g, NULL);
    ok = M.render_create(&c->r, c->m, p) >= 0;
    gfx_forget(c->g);
    if (!ok || M.command(c->m, file) < 0)
        return 0;
    while (!c->ended && now() < until) {
        hears(c, 0.02);
        M.render_update(c->r);
        if (M.get(c->m, "dwidth", MPV_FORMAT_INT64, &w) >= 0 && M.get(c->m, "dheight", MPV_FORMAT_INT64, &h) >= 0 && w > 0 && h > 0)
            break;
    }
    if (c->ended || w < 1 || h < 1 || w > 16384 || h > 16384)
        return 0;
    if (M.get(c->m, "duration", MPV_FORMAT_DOUBLE, &c->length) < 0 || !(c->length > 0))
        c->length = 0;
    if (M.get(c->m, "container-fps", MPV_FORMAT_DOUBLE, &c->fps) < 0)
        c->fps = 0;
    c->w = (uint32_t)w;
    c->h = (uint32_t)h;
    c->tex = gfx_texture(c->g, c->w, c->h, TEX_RGBA8, NULL, 0, GFX_TARGET);
    c->since = now();
    while (c->tex && !c->ended && now() < until && !draw(c, 0)) /* its first frame */
        hears(c, 0.005);
    return c->tex && !c->ended;
}

Clip *clip_open(Clips **all, Gfx *g, Bytes mp4, GfxTex **tex, uint32_t *w, uint32_t *h, double *length)
{
    Clip *c;
    if (!load() || (!*all && !(*all = nat_alloc(sizeof **all))) || !(c = nat_alloc(sizeof *c)))
        return NULL;
    c->all = *all;
    c->g = g;
    c->file = mp4;
    c->next = c->all->first;
    c->all->first = c;
    if (!start(c)) {
        clip_close(c);
        return NULL;
    }
    *tex = c->tex;
    *w = c->w;
    *h = c->h;
    *length = c->length;
    return c;
}

void clip_close(Clip *c)
{
    Clip **p;
    if (!c)
        return;
    for (p = &c->all->first; *p && *p != c; p = &(*p)->next)
        ;
    if (*p)
        *p = c->next;
    if (c->r) {
        gfx_lend(c->g, NULL);
        M.render_free(c->r);
        gfx_forget(c->g);
    }
    if (c->m)
        M.destroy(c->m);
    gfx_drop(c->tex);
    nat_free(c);
}

void clips_close(Clips *all) { nat_free(all); }
#endif
