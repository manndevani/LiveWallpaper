/* media.c - videos, GIFs and pictures, the engine's side: the Linux twin of
 * Windows' src_video.c and src_image.c.
 *
 * The file is decoded by a sandboxed helper (decoder.c), never in the
 * engine: libmpv isn't even loaded here. media_open() opens the file, starts
 * `livewall -decode` with only that file and a socket, and takes frames
 * back (frames.c). A still picture's helper ends once its frame is here; the frame stays. */
#include "lw.h"
#include "frames.h"
#include <fcntl.h>
#include <unistd.h>

static struct Media {
    Fit fit;
    bool picture;
    int sent_w, sent_h;  /* the largest area drawn, as last told to the helper */
} S, next_s;
static Frames F = FRAMES_NONE, next_f = FRAMES_NONE; /* next: made ready while another wallpaper plays (media_swap) */

static void send_msg(const DecMsg *m) { frames_send(&F, m, NULL, 0, NULL, 0); }

bool media_open(const char *path, Fit fit, bool aloud)
{
    media_close();
    int file = open(path, O_RDONLY | O_CLOEXEC);
    if (file < 0) { lw_log("can't open %s", path); return false; }
    char *argv[] = {(char *)self_exe(), "-decode", NULL};
    bool ok = frames_start(&F, "video helper", argv, file);
    close(file);
    if (!ok) return false;
    media_aloud(aloud);
    F.want = 0; /* the last seek asked for: frames from before it are not wanted */
    S.fit = fit;
    S.picture = media_kind(path) == MEDIA_PICTURE;
    S.sent_w = S.sent_h = 0;
    lw_log("playing %s", path);
    return true;
}

void media_aloud(bool on)
{
    DecMsg m = {.type = DEC_ALOUD, .value = on};
    if (F.sock < 0 || F.aloud == on) return;
    F.aloud = on;
    send_msg(&m);
}

int media_fd(void) { return F.sock; }

void media_service(void)
{
    frames_service(&F, NULL, NULL);
    if (S.picture && F.ready) frames_stop(&F); /* the picture is here: its helper isn't needed */
}

bool media_has_frame(void)
{
    bool f = F.fresh;
    F.fresh = false;
    return f;
}

void media_swap(void)
{
    Frames f = F;
    struct Media s = S;
    F = next_f;
    S = next_s;
    next_f = f;
    next_s = s;
}

void media_size(int w, int h)
{
    if ((w <= S.sent_w && h <= S.sent_h) || F.sock < 0) return;
    S.sent_w = w > S.sent_w ? w : S.sent_w;
    S.sent_h = h > S.sent_h ? h : S.sent_h;
    DecMsg m = {.type = DEC_SIZE, .w = S.sent_w, .h = S.sent_h};
    send_msg(&m);
}

void media_draw(int fbo, int w, int h, bool flip_y)
{
    glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)fbo);
    glViewport(0, 0, w, h);
    media_size(w, h); /* the helper draws it no bigger than the largest area */
    GLuint t = frames_tex(&F);
    if (!t) {
        glClearColor(0, 0, 0, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        return;
    }
    tex_draw(t, F.w, F.h, w, h, S.fit, flip_y);
}

void media_pause(bool pause)
{
    DecMsg m = {.type = DEC_PAUSE, .value = pause};
    send_msg(&m);
}

void media_seek(double sec)
{
    if (S.picture) { F.fresh = F.ready; return; } /* a still picture is the same at any time */
    DecMsg m = {.type = DEC_SEEK, .t = sec, .value = ++F.want};
    send_msg(&m);
    F.fresh = false;
}

void media_close(void) { frames_close(&F); }
bool media_ready(void) { return F.ready; }
bool media_still(void) { return F.ready && S.picture; }
