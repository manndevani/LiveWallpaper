/* voice_mpv.c - see voice.h, on Linux. libmpv decodes the sound into a pipe; a thread for each sound takes the samples
 * from there, at the volume wanted, and passes them on through a second pipe that voice_out() gave to livewall's engine,
 * which plays them (linux/sound.c). These helper programs are locked in and can't reach the desktop's sound themselves.
 *
 * mpv is only told where to start: it holds its own lock while it waits for room in the pipe, so it hears "pause" up to
 * a second late (measured 2026-12-26). A pause, the volume and the end are this thread's own work. */
#ifdef __linux__
#include "voice.h"
#include "mpv_lib.h"
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <sys/eventfd.h>
#include <unistd.h>

enum { ROOM = 16384, PIECE = 960, LOOK_MS = 20, QUIT_LOOKS = 100 }; /* bytes a pipe holds, about 40 ms; samples taken at once, 10 ms */

struct Voice {
    Bytes file;
    mpv_handle *m;
    pthread_t thread;
    int runs, wake, from, in, to; /* mpv's samples come from `from`, its other end is `in`; to: the engine */
    atomic_int on, quit, ended, seeks;
    _Atomic float volume;
    _Atomic double speed, at;   /* at: where the last voice_seek wants it */
};

static void wait_for(struct pollfd *p, int n, int ms) /* p[0] is the wake-up */
{
    uint64_t v;
    if (poll(p, (nfds_t)n, ms) > 0 && p[0].revents && read(p[0].fd, &v, sizeof v) < 0)
        return;
}

static void *run(void *with)
{
    Voice *v = with;
    float s[PIECE], a;
    size_t have = 0, given = 0; /* bytes of s */
    int seeks = 0, skip = 0, dry = 0, i; /* skip: old samples go, 1 asked to seek, 2 mpv began; dry: mpv said the end was reached */
    double speed = 1;
    while (!v->quit) {
        struct pollfd p[2] = { { v->wake, POLLIN, 0 }, { v->from, POLLIN, 0 } };
        mpv_event *e;
        ssize_t n;
        if (seeks != v->seeks) {
            char at[32];
            const char *seek[] = { "seek", at, "absolute+exact", NULL };
            seeks = v->seeks;
            snprintf(at, sizeof at, "%.4f", v->at);
            skip = M.later(v->m, 0, seek) >= 0;
            have = given = 0;
            dry = 0;
        }
        if (speed != v->speed) {
            speed = v->speed;
            M.set(v->m, 0, "speed", MPV_FORMAT_DOUBLE, &speed);
        }
        while ((e = M.event(v->m, 0))->event_id != MPV_EVENT_NONE)
            if (e->event_id == MPV_EVENT_END_FILE || e->event_id == MPV_EVENT_SHUTDOWN) {
                dry = 2; /* it can't be played */
                skip = 0;
            } else if (e->event_id == MPV_EVENT_SEEK && skip)
                skip = 2;
            else if ((e->event_id == MPV_EVENT_PLAYBACK_RESTART && skip == 2) || (e->event_id == MPV_EVENT_COMMAND_REPLY && e->error < 0))
                skip = 0;
            else if (e->event_id == MPV_EVENT_PROPERTY_CHANGE && dry < 2) {
                mpv_event_property *q = e->data;
                dry = !skip && q->format == MPV_FORMAT_FLAG && *(int *)q->data;
            }
        if (skip) { /* makes room, so mpv gets to it */
            while (read(v->from, s, sizeof s) > 0)
                ;
            wait_for(p, 2, LOOK_MS);
        } else if (!v->on || v->ended) {
            wait_for(p, 1, -1);
        } else if (given < have) {
            n = write(v->to, (char *)s + given, have - given);
            if (n > 0)
                given += (size_t)n;
            else if (errno != EAGAIN && errno != EINTR)
                v->ended = 1; /* the engine doesn't want it */
            else {
                p[1] = (struct pollfd){ v->to, POLLOUT, 0 };
                wait_for(p, 2, -1);
            }
        } else {
            n = read(v->from, s, sizeof s);
            given = 0;
            have = n > 0 ? (size_t)n : 0;
            for (i = 0, a = v->volume; i < (int)(have / sizeof *s); i++)
                s[i] *= a;
            if (!have && dry)
                v->ended = 1;
            else if (!have)
                wait_for(p, 2, LOOK_MS * 5);
        }
    }
    if (v->m) {
        const char *quit[] = { "quit", NULL };
        M.later(v->m, 0, quit);
        for (i = 0; i < QUIT_LOOKS && M.event(v->m, 0.005)->event_id != MPV_EVENT_SHUTDOWN; i++)
            while (read(v->from, s, sizeof s) > 0)
                ;
    }
    return NULL;
}

static int start(Voice *v, int loop)
{
    static const char *const kOption[][2] = { { "vid", "no" }, { "sid", "no" }, { "ao", "pcm" }, { "ao-pcm-waveheader", "no" }, { "audio-format", "float" },
        { "audio-samplerate", "48000" }, { "audio-channels", "stereo" }, { "audio-pitch-correction", "no" }, { "keep-open", "yes" }, { "keep-open-pause", "no" },
        { "osc", "no" }, { "terminal", "no" }, { "input-default-bindings", "no" }, { "config", "no" }, { "load-scripts", "no" }, { "ytdl", "no" },
        { "input-ipc-server", "" }, { "demuxer-max-bytes", "1MiB" }, { "demuxer-max-back-bytes", "512KiB" } };
    const char *load[] = { "loadfile", "livewall://sound", NULL };
    char path[40];
    int in[2], out[2], ok;
    uint32_t i;
    v->wake = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
    if (v->wake < 0 || !mpv_lib() || pipe2(in, O_CLOEXEC))
        return 0;
    v->from = in[0];
    v->in = in[1]; /* stays open: mpv opens the pipe by it a little later */
    fcntl(in[0], F_SETPIPE_SZ, ROOM);
    fcntl(in[0], F_SETFL, O_NONBLOCK);
    v->m = M.create();
    for (i = 0; v->m && i < sizeof kOption / sizeof *kOption; i++)
        M.option(v->m, kOption[i][0], kOption[i][1]);
    snprintf(path, sizeof path, "/proc/self/fd/%d", in[1]); /* a pipe has no path: this opens it once more */
    if (!v->m || M.option(v->m, "ao-pcm-file", path) < 0 || M.option(v->m, "loop-file", loop ? "inf" : "no") < 0 || M.initialize(v->m) < 0 ||
        M.stream(v->m, "livewall", &v->file, mpv_from_memory) < 0 || M.observe(v->m, 0, "eof-reached", MPV_FORMAT_FLAG) < 0 || M.command(v->m, load) < 0 ||
        pipe2(out, O_CLOEXEC))
        return 0;
    v->to = out[1];
    fcntl(out[1], F_SETPIPE_SZ, ROOM);
    fcntl(out[1], F_SETFL, O_NONBLOCK);
    ok = voice_out(out[0]);
    close(out[0]);
    v->runs = ok && !pthread_create(&v->thread, NULL, run, v);
    return v->runs;
}

Voice *voice_open(Bytes file, const char *ext, int loop, double speed)
{
    Voice *v = nat_alloc(sizeof *v);
    (void)ext;
    if (!v)
        return NULL;
    v->file = file;
    v->wake = v->from = v->in = v->to = -1;
    v->volume = 1;
    v->speed = speed;
    if (!start(v, loop)) {
        voice_close(v);
        return NULL;
    }
    return v;
}

static void wake(Voice *v)
{
    uint64_t one = 1;
    if (write(v->wake, &one, sizeof one) < 0)
        return; /* it is awake already */
}

void voice_play(Voice *v, int on)
{
    if (v && v->on != on) {
        v->on = on;
        wake(v);
    }
}

void voice_volume(Voice *v, float volume)
{
    if (!v)
        return;
    volume = volume > 0 ? volume < 1 ? volume : 1 : 0;
#ifdef LW_TEST
    volume *= 0.002f; /* tests are measured, not heard */
#endif
    v->volume = volume;
}

void voice_speed(Voice *v, double speed)
{
    if (v && speed > 0.1 && v->speed != speed) {
        v->speed = speed;
        wake(v);
    }
}

void voice_seek(Voice *v, double t)
{
    if (!v)
        return;
    v->at = t;
    v->ended = 0;
    v->seeks++;
    wake(v);
}

int voice_ended(Voice *v) { return !v || v->ended; }

void voice_close(Voice *v)
{
    if (!v)
        return;
    if (v->runs) {
        v->quit = 1;
        wake(v);
        pthread_join(v->thread, NULL);
    }
    if (v->from >= 0)
        close(v->from); /* first: with nobody reading, mpv isn't held up by a full pipe */
    if (v->m)
        M.destroy(v->m);
    if (v->in >= 0)
        close(v->in);
    if (v->to >= 0)
        close(v->to);
    if (v->wake >= 0)
        close(v->wake);
    nat_free(v);
}
#endif
