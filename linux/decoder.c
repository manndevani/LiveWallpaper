/* decoder.c - the helper that decodes videos, GIFs and pictures
 * (livewall -decode), the Linux twin of Windows' decoder.c:
 *   - started by media.c with only the file (fd 3) and a socket (fd 4);
 *   - sandboxed first thing (helper_enter): it can read the system's own
 *     folders and use the graphics card, but not your files, the network,
 *     other programs or new processes;
 *   - decodes with the system's libmpv, drawn on the graphics card into a
 *     few frame buffers it shares with the engine as dma-bufs, so a frame
 *     never leaves the card. Where the driver can't share them, or the engine
 *     can't use them, it reads each frame back into shared memory instead;
 *   - writes no log: lines and errors go to the engine (DEC_LOG, DEC_ERROR);
 *   - ends when the engine closes the socket, or dies.
 * It draws a frame no bigger than needed: the video's own size, made smaller
 * (never larger) to just cover the largest area the engine draws (DEC_SIZE).
 * The engine fits it on each screen. */
#include "helper.h"
#include "../src/native/voice.h"
#include <mpv/client.h>
#include <mpv/render_gl.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/eventfd.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/socket.h>
#include <unistd.h>


/* ---- libmpv ---------------------------------------------------------------- */

static struct {
    void *lib;
    mpv_handle *(*create)(void);
    int (*initialize)(mpv_handle *);
    int (*set_option_string)(mpv_handle *, const char *, const char *);
    int (*set_property_string)(mpv_handle *, const char *, const char *);
    int (*get_property)(mpv_handle *, const char *, mpv_format, void *);
    int (*command)(mpv_handle *, const char **);
    int (*request_log_messages)(mpv_handle *, const char *);
    mpv_event *(*wait_event)(mpv_handle *, double);
    void (*set_wakeup_callback)(mpv_handle *, void (*)(void *), void *);
    int (*render_create)(mpv_render_context **, mpv_handle *, mpv_render_param *);
    void (*render_set_update)(mpv_render_context *, mpv_render_update_fn, void *);
    uint64_t (*render_update)(mpv_render_context *);
    int (*render_render)(mpv_render_context *, mpv_render_param *);
} M;

static bool load_mpv(void)
{
    const char *names[] = {"libmpv.so.2", "libmpv.so.1", "libmpv.so"};
    for (size_t i = 0; i < 3 && !M.lib; i++) M.lib = dlopen(names[i], RTLD_NOW | RTLD_LOCAL);
    if (!M.lib) { helper_say(DEC_ERROR, "libmpv not found: videos, GIFs and pictures need the libmpv package"); return false; }
#define SYM(field, name) if (!(*(void **)&M.field = dlsym(M.lib, name))) { helper_say(DEC_ERROR, "libmpv: missing %s", name); return false; }
    SYM(create, "mpv_create")
    SYM(initialize, "mpv_initialize")
    SYM(set_option_string, "mpv_set_option_string")
    SYM(set_property_string, "mpv_set_property_string")
    SYM(get_property, "mpv_get_property")
    SYM(command, "mpv_command")
    SYM(request_log_messages, "mpv_request_log_messages")
    SYM(wait_event, "mpv_wait_event")
    SYM(set_wakeup_callback, "mpv_set_wakeup_callback")
    SYM(render_create, "mpv_render_context_create")
    SYM(render_set_update, "mpv_render_context_set_update_callback")
    SYM(render_update, "mpv_render_context_update")
    SYM(render_render, "mpv_render_context_render")
#undef SYM
    return true;
}

static int g_wake = -1;

static void poke(void *ctx)
{
    (void)ctx;
    uint64_t one = 1;
    ssize_t r = write(g_wake, &one, sizeof one);
    (void)r;
}

static void *gl_proc(void *ctx, const char *name)
{
    (void)ctx;
    return (void *)eglGetProcAddress(name);
}

/* ---- frame size ---------------------------------------------------------------- */

static struct { int vw, vh, want_w, want_h; } B; /* the video, the largest area the engine draws */

/* The size to draw: the video's own, made smaller to just cover the largest
   area drawn, never larger. */
static void pick_size(int *w, int *h)
{
    double s = 1.0;
    if (B.want_w > 0 && B.want_h > 0) {
        double c = (double)B.want_w / B.vw > (double)B.want_h / B.vh ? (double)B.want_w / B.vw : (double)B.want_h / B.vh;
        if (c < s) s = c;
    }
    if (B.vw * s > HELPER_SIDE) s = (double)HELPER_SIDE / B.vw;
    if (B.vh * s > HELPER_SIDE) s = (double)HELPER_SIDE / B.vh;
    *w = (int)(B.vw * s + 0.5);
    *h = (int)(B.vh * s + 0.5);
    if (*w < 1) *w = 1;
    if (*h < 1) *h = 1;
}

static bool make_buffers(void)
{
    int w, h;
    pick_size(&w, &h);
    return helper_frames(w, h);
}

/* ---- the helper ---------------------------------------------------------- */

/* Its own sound, when the user wants to hear it: read beside the pictures, by another libmpv, so that the pictures
   never wait for it. It starts where they are, again on each loop. */
static Voice *voice;

static void aloud(bool on, bool paused)
{
    struct stat st;
    if (on == (voice != NULL)) return;
    if (!on) { voice_close(voice); voice = NULL; return; } /* the file stays mapped: this happens rarely */
    static Bytes file;
    if (!file.p && !fstat(HELPER_FILE, &st) && st.st_size > 0) {
        void *p = mmap(NULL, (size_t)st.st_size, PROT_READ, MAP_SHARED, HELPER_FILE, 0);
        if (p != MAP_FAILED) file = (Bytes){p, (size_t)st.st_size};
    }
    if (file.p) voice = voice_open(file, "", false, 1);
    voice_play(voice, !paused);
}

static void resound(mpv_handle *mpv)
{
    double at = 0;
    if (voice && M.get_property(mpv, "time-pos", MPV_FORMAT_DOUBLE, &at) >= 0) voice_seek(voice, at);
}

int decoder_run(void)
{
    helper_enter("video helper");
    if (!egl_offscreen()) {
        helper_say(DEC_ERROR, "no OpenGL ES for the video helper");
        return 1;
    }
    helper_say(DEC_LOG, "video helper: GPU %s", (const char *)glGetString(GL_RENDERER));
    if (!load_mpv()) return 1;
    g_wake = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);

    mpv_handle *mpv = M.create();
    if (!mpv) { helper_say(DEC_ERROR, "libmpv can't start"); return 1; }
    static const char *opts[][2] = {
        {"vo", "libmpv"}, {"profile", "fast"}, {"hwdec", "auto-safe"}, {"loop-file", "inf"}, {"aid", "no"},
        {"audio", "no"}, {"mute", "yes"}, {"image-display-duration", "inf"}, {"keep-open", "yes"},
        {"osc", "no"}, {"terminal", "no"}, {"input-default-bindings", "no"}, {"config", "no"},
        {"demuxer-max-bytes", "4MiB"}, {"demuxer-max-back-bytes", "1MiB"}, {"sub", "no"},
        {"keepaspect", "no"}, /* the frame has the video's own shape; the engine fits it */
        {"load-scripts", "no"}, {"ytdl", "no"}, {"input-ipc-server", ""},
    };
    for (size_t i = 0; i < sizeof opts / sizeof *opts; i++) M.set_option_string(mpv, opts[i][0], opts[i][1]);
    if (M.initialize(mpv) < 0) { helper_say(DEC_ERROR, "libmpv can't start"); return 1; }
    mpv_opengl_init_params gl = {.get_proc_address = gl_proc};
    mpv_render_param params[] = {
        {MPV_RENDER_PARAM_API_TYPE, (void *)MPV_RENDER_API_TYPE_OPENGL},
        {MPV_RENDER_PARAM_OPENGL_INIT_PARAMS, &gl},
        {MPV_RENDER_PARAM_INVALID, NULL},
    };
    mpv_render_context *rc = NULL;
    if (M.render_create(&rc, mpv, params) < 0) { helper_say(DEC_ERROR, "libmpv can't draw with this graphics card"); return 1; }
    M.set_wakeup_callback(mpv, poke, NULL);
    M.render_set_update(rc, poke, NULL);
    /* libmpv's fatal errors go to the engine's log (LW_DEBUG_DECODER=1: everything it says). Not its
       plain errors: it reports each hardware decoder it tries and can't use as one. */
    M.request_log_messages(mpv, getenv("LW_DEBUG_DECODER") ? "v" : "fatal");
    char url[32];
    snprintf(url, sizeof url, "fd://%d", HELPER_FILE); /* the one file it was given; it can open no other */
    const char *cmd[] = {"loadfile", url, NULL};
    M.command(mpv, cmd);

    /* Frames from before a seek are not wanted. 1: asked to seek, 2: libmpv started it (MPV_EVENT_SEEK);
       back to 0 on the PLAYBACK_RESTART after that. */
    int seeking = 0;
    int seek_id = 0;
    bool paused = false, drew = false, again = false, reconfig = false;
    for (;;) {
        struct pollfd pf[2] = {{HELPER_SOCK, POLLIN, 0}, {g_wake, POLLIN, 0}};
        if (poll(pf, 2, -1) < 0 && errno != EINTR) break;
        if (pf[0].revents & (POLLHUP | POLLERR)) break; /* the engine closed it */
        if (pf[0].revents & POLLIN) {
            DecMsg m;
            ssize_t r = recv(HELPER_SOCK, &m, sizeof m, MSG_DONTWAIT);
            if (r == 0) break;
            if (r == (ssize_t)sizeof m) {
                if (m.type == DEC_PAUSE) {
                    paused = m.value != 0;
                    M.set_property_string(mpv, "pause", paused ? "yes" : "no");
                    voice_play(voice, !paused);
                }
                else if (m.type == DEC_SEEK) {
                    char s[32];
                    snprintf(s, sizeof s, "%.3f", m.t);
                    const char *sk[] = {"seek", s, "absolute", NULL};
                    if (M.command(mpv, sk) >= 0) seeking = 1;
                    seek_id = m.value; /* even if it failed: frames carry the newest number the engine sent */
                } else if (m.type == DEC_ALOUD) {
                    aloud(m.value != 0, paused);
                } else if (m.type == DEC_RELEASE) {
                    helper_release(&m);
                } else if (m.type == DEC_SIZE && (m.w != B.want_w || m.h != B.want_h)) {
                    B.want_w = m.w;
                    B.want_h = m.h;
                    int w, h;
                    if (B.vw && (pick_size(&w, &h), w != g_frames.w || h != g_frames.h)) {
                        if (!make_buffers()) break;
                        again |= drew; /* a paused video: its frame, at the new size */
                    }
                } else if (m.type == DEC_NO_IMPORT && helper_no_import()) {
                    if (!make_buffers()) break;
                    again |= drew; /* the frame it couldn't use; a picture has only the one */
                }
            }
        }
        uint64_t v;
        while (read(g_wake, &v, sizeof v) > 0) {}
        bool stop = false;
        for (mpv_event *e; (e = M.wait_event(mpv, 0))->event_id != MPV_EVENT_NONE; ) {
            if (e->event_id == MPV_EVENT_VIDEO_RECONFIG) {
                reconfig = true; /* the size may not be known yet: asked below until it is */
            } else if (e->event_id == MPV_EVENT_END_FILE) {
                mpv_event_end_file *ef = e->data;
                if (ef && ef->reason == MPV_END_FILE_REASON_ERROR) { helper_say(DEC_ERROR, "libmpv can't play this file"); stop = true; }
            } else if (e->event_id == MPV_EVENT_LOG_MESSAGE) {
                mpv_event_log_message *lm = e->data;
                helper_say(DEC_LOG, "libmpv: [%s] %.150s", lm->prefix, lm->text);
            } else if (e->event_id == MPV_EVENT_SEEK && seeking) seeking = 2;
            else if (e->event_id == MPV_EVENT_PLAYBACK_RESTART && voice && !seeking) resound(mpv); /* from the start again */
            else if (e->event_id == MPV_EVENT_PLAYBACK_RESTART && seeking == 2) { seeking = 0; again = true; resound(mpv); } /* the frame it stopped on is the one wanted */
        }
        if (reconfig) {
            int64_t w = 0, h = 0;
            if (M.get_property(mpv, "dwidth", MPV_FORMAT_INT64, &w) >= 0 && M.get_property(mpv, "dheight", MPV_FORMAT_INT64, &h) >= 0 &&
                w > 0 && h > 0) {
                reconfig = false;
                if (w != B.vw || h != B.vh) {
                    B.vw = (int)w;
                    B.vh = (int)h;
                    if (!make_buffers()) stop = true;
                }
            }
        }
        if (stop) break;
        bool fresh = (M.render_update(rc) & MPV_RENDER_UPDATE_FRAME) || again;
        if (!fresh || !g_frames.tex[0]) continue;
        int i = helper_free();
        if (i < 0) continue; /* the engine has all of them: this frame is dropped */
        again = false;
        mpv_opengl_fbo target = {.fbo = (int)g_frames.fbo[i], .w = g_frames.w, .h = g_frames.h};
        int flip = 0;
        mpv_render_param rp[] = {{MPV_RENDER_PARAM_OPENGL_FBO, &target}, {MPV_RENDER_PARAM_FLIP_Y, &flip}, {MPV_RENDER_PARAM_INVALID, NULL}};
        M.render_render(rc, rp);
        if (seeking) continue;
        helper_done(i, seek_id);
        drew = true;
    }
    return 0;
}
