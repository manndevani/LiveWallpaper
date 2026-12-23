/* media.c - videos, GIFs and pictures, the engine's side: the Linux twin of
 * Windows' src_video.c and src_image.c.
 *
 * The file is decoded by a sandboxed helper (decoder.c), never in the
 * engine: libmpv isn't even loaded here. media_open() opens the file, starts
 * `livewall -decode` with only that file and a socket, and takes frames
 * back: on the graphics card as dma-bufs (imported once, then just drawn), or
 * in shared memory where that isn't possible (copied into one texture). A
 * still picture's helper ends once its frame is here; the frame stays. */
#include "lw.h"
#include <GLES2/gl2ext.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>

#define BUFFERS 4 /* at most what a helper sends (it uses 3) */

static struct {
    int sock;            /* -1: no helper */
    pid_t pid;
    Fit fit;
    bool picture, new_frame, closing_helper, ready; /* ready: a frame has arrived */
    int gen, w, h, shown; /* the buffers' generation and size; the buffer held now (-1: none) */
    bool shm;
    GLuint tex[BUFFERS]; /* dma-bufs: one texture each; shared memory: tex[0] only */
    EGLImageKHR img[BUFFERS];
    uint8_t *map;
    size_t map_size;
    int sent_w, sent_h;  /* the largest area drawn, as last told to the helper */
    int seek_id;         /* the last seek asked for: frames from before it are not wanted */
} S = {.sock = -1, .shown = -1};

static PFNEGLCREATEIMAGEKHRPROC create_image;
static PFNEGLDESTROYIMAGEKHRPROC destroy_image;
static PFNGLEGLIMAGETARGETTEXTURE2DOESPROC image_target;

static void send_msg(const DecMsg *m)
{
    if (S.sock >= 0) while (send(S.sock, m, sizeof *m, MSG_NOSIGNAL | MSG_DONTWAIT) < 0 && errno == EINTR) {}
}

static void drop_buffers(void)
{
    for (int i = 0; i < BUFFERS; i++) {
        if (S.img[i] && destroy_image) destroy_image(g_egl_dpy, S.img[i]);
        if (S.tex[i]) glDeleteTextures(1, &S.tex[i]);
        S.img[i] = NULL;
        S.tex[i] = 0;
    }
    if (S.map) munmap(S.map, S.map_size);
    S.map = NULL;
    S.shown = -1;
}

static void end_helper(void)
{
    if (S.sock >= 0) close(S.sock);
    S.sock = -1;
    if (S.pid > 0) {
        kill(S.pid, SIGKILL);
        waitpid(S.pid, NULL, 0); /* the engine's own reaping may have been first: then this just returns */
    }
    S.pid = 0;
}

bool media_open(const char *path, Fit fit)
{
    media_close();
    int file = open(path, O_RDONLY | O_CLOEXEC), sv[2];
    if (file < 0) { lw_log("can't open %s", path); return false; }
    if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, sv) != 0) { close(file); return false; }
    const char *exe = self_exe();
    pid_t pid = fork();
    if (pid == 0) {
        /* The helper gets the file on fd 3 and its socket on fd 4, nothing else. */
        int f = fcntl(file, F_DUPFD, 10), s = fcntl(sv[1], F_DUPFD, 10);
        dup2(f, 3);
        dup2(s, 4);
        syscall(SYS_close_range, 5, ~0U, 0);
        sigset_t none;
        sigemptyset(&none);
        sigprocmask(SIG_SETMASK, &none, NULL);
        execl(exe, "livewall", "-decode", (char *)NULL);
        _exit(127);
    }
    close(file);
    close(sv[1]);
    if (pid < 0) { close(sv[0]); return false; }
    S.sock = sv[0];
    S.pid = pid;
    S.fit = fit;
    S.picture = media_kind(path) == MEDIA_PICTURE;
    S.gen = -1;
    S.sent_w = S.sent_h = 0;
    S.seek_id = 0;
    if (!create_image) {
        const char *ext = eglQueryString(g_egl_dpy, EGL_EXTENSIONS);
        if (ext && strstr(ext, "EGL_EXT_image_dma_buf_import")) {
            create_image = (PFNEGLCREATEIMAGEKHRPROC)eglGetProcAddress("eglCreateImageKHR");
            destroy_image = (PFNEGLDESTROYIMAGEKHRPROC)eglGetProcAddress("eglDestroyImageKHR");
            image_target = (PFNGLEGLIMAGETARGETTEXTURE2DOESPROC)eglGetProcAddress("glEGLImageTargetTexture2DOES");
        }
    }
    lw_log("playing %s", path);
    return true;
}

int media_fd(void) { return S.sock; }

static GLuint new_texture(void)
{
    GLuint t;
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    return t;
}

/* A dma-buf frame buffer: imported once as a texture. */
static bool import(const DecMsg *m, const int *fds, int nfds)
{
    if (!create_image || !destroy_image || !image_target || m->index < 0 || m->index >= BUFFERS ||
        m->planes < 1 || m->planes > 4 || nfds < 1)
        return false;
    EGLint a[64], n = 0;
    a[n++] = EGL_WIDTH; a[n++] = m->w;
    a[n++] = EGL_HEIGHT; a[n++] = m->h;
    a[n++] = EGL_LINUX_DRM_FOURCC_EXT; a[n++] = (EGLint)m->fourcc;
    static const EGLint kFd[] = {EGL_DMA_BUF_PLANE0_FD_EXT, EGL_DMA_BUF_PLANE1_FD_EXT, EGL_DMA_BUF_PLANE2_FD_EXT, EGL_DMA_BUF_PLANE3_FD_EXT};
    static const EGLint kOff[] = {EGL_DMA_BUF_PLANE0_OFFSET_EXT, EGL_DMA_BUF_PLANE1_OFFSET_EXT, EGL_DMA_BUF_PLANE2_OFFSET_EXT, EGL_DMA_BUF_PLANE3_OFFSET_EXT};
    static const EGLint kPitch[] = {EGL_DMA_BUF_PLANE0_PITCH_EXT, EGL_DMA_BUF_PLANE1_PITCH_EXT, EGL_DMA_BUF_PLANE2_PITCH_EXT, EGL_DMA_BUF_PLANE3_PITCH_EXT};
    static const EGLint kModLo[] = {EGL_DMA_BUF_PLANE0_MODIFIER_LO_EXT, EGL_DMA_BUF_PLANE1_MODIFIER_LO_EXT, EGL_DMA_BUF_PLANE2_MODIFIER_LO_EXT, EGL_DMA_BUF_PLANE3_MODIFIER_LO_EXT};
    static const EGLint kModHi[] = {EGL_DMA_BUF_PLANE0_MODIFIER_HI_EXT, EGL_DMA_BUF_PLANE1_MODIFIER_HI_EXT, EGL_DMA_BUF_PLANE2_MODIFIER_HI_EXT, EGL_DMA_BUF_PLANE3_MODIFIER_HI_EXT};
    const char *ext = eglQueryString(g_egl_dpy, EGL_EXTENSIONS);
    bool mods = ext && strstr(ext, "EGL_EXT_image_dma_buf_import_modifiers") && m->modifier != 0x00ffffffffffffffULL; /* DRM_FORMAT_MOD_INVALID */
    for (int p = 0; p < m->planes; p++) {
        a[n++] = kFd[p]; a[n++] = fds[p < nfds ? p : nfds - 1];
        a[n++] = kOff[p]; a[n++] = m->offset[p];
        a[n++] = kPitch[p]; a[n++] = m->stride[p];
        if (mods) {
            a[n++] = kModLo[p]; a[n++] = (EGLint)(m->modifier & 0xffffffffu);
            a[n++] = kModHi[p]; a[n++] = (EGLint)(m->modifier >> 32);
        }
    }
    a[n++] = EGL_NONE;
    EGLImageKHR img = create_image(g_egl_dpy, EGL_NO_CONTEXT, EGL_LINUX_DMA_BUF_EXT, NULL, a);
    if (img == EGL_NO_IMAGE_KHR) return false;
    GLuint t = new_texture();
    while (glGetError() != GL_NO_ERROR) {}
    image_target(GL_TEXTURE_2D, (GLeglImageOES)img);
    if (glGetError() != GL_NO_ERROR) { glDeleteTextures(1, &t); destroy_image(g_egl_dpy, img); return false; }
    S.tex[m->index] = t;
    S.img[m->index] = img;
    return true;
}

static void handle(const DecMsg *m, int *fds, int nfds)
{
    if (m->type == DEC_LOG) { lw_log("%s", m->text); return; }
    if (m->type == DEC_ERROR) { lw_log("can't show it: %s", m->text); S.closing_helper = true; return; }
    if (m->type == DEC_BUFFER || m->type == DEC_SHM) {
        if (m->gen != S.gen) { /* a new set replaces the old */
            drop_buffers();
            S.gen = m->gen;
            S.new_frame = S.ready = false; /* it is empty: what is on the screens stays until its first frame */
        }
        if (m->w < 1 || m->h < 1 || m->w > 8192 || m->h > 8192) { S.closing_helper = true; return; }
        S.w = m->w;
        S.h = m->h;
        S.shm = m->type == DEC_SHM;
        if (S.shm) {
            S.map_size = (size_t)m->count * m->w * m->h * 4;
            if (nfds < 1 || m->count < 1 || m->count > BUFFERS ||
                (S.map = mmap(NULL, S.map_size, PROT_READ, MAP_SHARED, fds[0], 0)) == MAP_FAILED) {
                S.map = NULL;
                S.closing_helper = true;
                return;
            }
            S.tex[0] = new_texture();
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, S.w, S.h, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
        } else if (!import(m, fds, nfds)) {
            lw_log("can't use the video helper's frames on the graphics card; asking for shared memory");
            drop_buffers();
            DecMsg no = {.type = DEC_NO_IMPORT};
            send_msg(&no);
        }
        return;
    }
    if (m->type == DEC_FRAME && m->gen == S.gen && m->index >= 0 && m->index < BUFFERS) {
        if (m->value != S.seek_id) { /* from before the last seek: give it back unseen */
            DecMsg r = {.type = DEC_RELEASE, .gen = m->gen, .index = m->index};
            send_msg(&r);
            return;
        }
        if (S.shm) {
            if (!S.map || !S.tex[0]) return;
            glBindTexture(GL_TEXTURE_2D, S.tex[0]);
            glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, S.w, S.h, GL_RGBA, GL_UNSIGNED_BYTE, S.map + (size_t)m->index * S.w * S.h * 4);
            DecMsg r = {.type = DEC_RELEASE, .gen = m->gen, .index = m->index};
            send_msg(&r);
        } else {
            if (!S.tex[m->index]) return;
            if (S.shown >= 0 && S.shown != m->index) {
                DecMsg r = {.type = DEC_RELEASE, .gen = S.gen, .index = S.shown};
                send_msg(&r);
            }
            S.shown = m->index;
        }
        S.new_frame = S.ready = true;
        if (S.picture) S.closing_helper = true; /* the picture is here: its helper isn't needed */
    }
}

void media_service(void)
{
    while (S.sock >= 0) {
        DecMsg m;
        char ctl[CMSG_SPACE(4 * sizeof(int))];
        struct iovec io = {&m, sizeof m};
        struct msghdr h = {.msg_iov = &io, .msg_iovlen = 1, .msg_control = ctl, .msg_controllen = sizeof ctl};
        ssize_t r = recvmsg(S.sock, &h, MSG_DONTWAIT | MSG_CMSG_CLOEXEC);
        if (r < 0 && errno == EINTR) continue;
        if (r < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) break;
        int fds[4], nfds = 0;
        for (struct cmsghdr *c = CMSG_FIRSTHDR(&h); c; c = CMSG_NXTHDR(&h, c))
            if (c->cmsg_level == SOL_SOCKET && c->cmsg_type == SCM_RIGHTS)
                for (size_t k = 0; k < (c->cmsg_len - CMSG_LEN(0)) / sizeof(int); k++) {
                    int fd;
                    memcpy(&fd, CMSG_DATA(c) + k * sizeof(int), sizeof fd);
                    if (nfds < 4) fds[nfds++] = fd;
                    else close(fd);
                }
        if (r <= 0) { /* the helper ended */
            if (!S.closing_helper) lw_log("the video helper stopped");
            S.closing_helper = true;
        } else if (r == (ssize_t)sizeof m) {
            m.text[sizeof m.text - 1] = 0;
            handle(&m, fds, nfds);
        }
        for (int k = 0; k < nfds; k++) close(fds[k]); /* an imported or mapped buffer keeps its own reference */
        if (S.closing_helper) break;
    }
    if (S.closing_helper) {
        end_helper(); /* the frames already here stay */
        S.closing_helper = false;
    }
}

bool media_has_frame(void)
{
    bool f = S.new_frame;
    S.new_frame = false;
    return f;
}

void media_draw(int fbo, int w, int h, bool flip_y)
{
    glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)fbo);
    glViewport(0, 0, w, h);
    if ((w > S.sent_w || h > S.sent_h) && S.sock >= 0) { /* draw it no bigger than the largest area */
        S.sent_w = w > S.sent_w ? w : S.sent_w;
        S.sent_h = h > S.sent_h ? h : S.sent_h;
        DecMsg m = {.type = DEC_SIZE, .w = S.sent_w, .h = S.sent_h};
        send_msg(&m);
    }
    GLuint t = S.shm ? S.tex[0] : S.shown >= 0 ? S.tex[S.shown] : 0;
    if (!t) {
        glClearColor(0, 0, 0, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        return;
    }
    tex_draw(t, S.w, S.h, w, h, S.fit, flip_y);
}

void media_pause(bool pause)
{
    DecMsg m = {.type = DEC_PAUSE, .value = pause};
    send_msg(&m);
}

void media_seek(double sec)
{
    if (S.picture) { S.new_frame = S.shm ? S.tex[0] != 0 : S.shown >= 0; return; } /* a still picture is the same at any time */
    DecMsg m = {.type = DEC_SEEK, .t = sec, .value = ++S.seek_id};
    send_msg(&m);
    S.new_frame = false;
}

void media_close(void)
{
    end_helper();
    drop_buffers();
    S.new_frame = S.closing_helper = S.ready = false;
}

bool media_ready(void) { return S.ready; }

bool media_still(void) { return S.ready && S.picture; }
