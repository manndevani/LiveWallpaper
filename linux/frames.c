/* frames.c - see frames.h. */
#include "frames.h"
#include "sound.h"
#include <GLES2/gl2ext.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>

#ifndef FRAMES_PIXELS
static PFNEGLCREATEIMAGEKHRPROC create_image;
static PFNEGLDESTROYIMAGEKHRPROC destroy_image;
static PFNGLEGLIMAGETARGETTEXTURE2DOESPROC image_target;
#endif

bool frames_send(Frames *f, const DecMsg *m, const void *more, size_t size, const int *fds, int nfds)
{
    struct iovec io[2] = {{(void *)m, sizeof *m}, {(void *)more, size}};
    char ctl[CMSG_SPACE(4 * sizeof(int))] = {0};
    struct msghdr h = {.msg_iov = io, .msg_iovlen = more ? 2 : 1};
    if (f->sock < 0) return false;
    if (nfds > 0) {
        h.msg_control = ctl;
        h.msg_controllen = CMSG_SPACE((size_t)nfds * sizeof(int));
        struct cmsghdr *c = CMSG_FIRSTHDR(&h);
        c->cmsg_level = SOL_SOCKET;
        c->cmsg_type = SCM_RIGHTS;
        c->cmsg_len = CMSG_LEN((size_t)nfds * sizeof(int));
        memcpy(CMSG_DATA(c), fds, (size_t)nfds * sizeof(int));
    }
    ssize_t r;
    while ((r = sendmsg(f->sock, &h, MSG_NOSIGNAL | MSG_DONTWAIT)) < 0 && errno == EINTR) {}
    return r >= 0;
}

static void drop_buffers(Frames *f)
{
#ifndef FRAMES_PIXELS
    for (int i = 0; i < HELPER_BUFFERS; i++) {
        if (f->img[i] && destroy_image) destroy_image(g_egl_dpy, f->img[i]);
        if (f->tex[i]) glDeleteTextures(1, &f->tex[i]);
        f->img[i] = NULL;
        f->tex[i] = 0;
    }
#endif
    if (f->map) munmap(f->map, f->map_size);
    f->map = NULL;
    f->shown = -1;
}

void frames_stop(Frames *f)
{
    if (f->sock >= 0) close(f->sock);
    f->sock = -1;
    if (f->pid > 0) {
        kill(f->pid, SIGKILL);
        waitpid(f->pid, NULL, 0); /* the engine's own reaping may have been first: then this just returns */
    }
    f->pid = 0;
}

#ifndef FRAMES_PIXELS
void frames_settle(Frames *f)
{
    GLuint t = f->shm ? 0 : frames_tex(f);
    int i = f->shown;
    frames_stop(f);
    if (f->map) munmap(f->map, f->map_size);
    f->map = NULL;
    if (!t) return;
    EGLImageKHR img = f->img[i];
    f->tex[i] = 0;
    f->img[i] = NULL;
    drop_buffers(f);
    f->shown = i;
    f->tex[i] = t;
    f->img[i] = img;
}
#endif

void frames_close(Frames *f)
{
    frames_stop(f);
    drop_buffers(f);
    f->ready = f->fresh = false;
}

bool frames_start(Frames *f, const char *name, char *const argv[], int file)
{
    int sv[2];
    frames_close(f);
    if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, sv) != 0) return false;
    pid_t pid = fork();
    if (pid == 0) {
        int a = fcntl(file, F_DUPFD, 10), b = fcntl(sv[1], F_DUPFD, 10); /* not onto each other */
        dup2(a, HELPER_FILE);
        dup2(b, HELPER_SOCK);
        syscall(SYS_close_range, HELPER_SOCK + 1, ~0U, 0);
        sigset_t none;
        sigemptyset(&none);
        sigprocmask(SIG_SETMASK, &none, NULL);
        execvp(argv[0], argv);
        _exit(127);
    }
    close(sv[1]);
    if (pid < 0) { close(sv[0]); return false; }
    f->sock = sv[0];
    f->pid = pid;
    f->name = name;
    f->gen = -1;
    f->lines = 0;
    f->why[0] = 0;
#ifndef FRAMES_PIXELS
    if (!create_image) {
        const char *ext = eglQueryString(g_egl_dpy, EGL_EXTENSIONS);
        if (ext && strstr(ext, "EGL_EXT_image_dma_buf_import")) {
            create_image = (PFNEGLCREATEIMAGEKHRPROC)eglGetProcAddress("eglCreateImageKHR");
            destroy_image = (PFNEGLDESTROYIMAGEKHRPROC)eglGetProcAddress("eglDestroyImageKHR");
            image_target = (PFNGLEGLIMAGETARGETTEXTURE2DOESPROC)eglGetProcAddress("glEGLImageTargetTexture2DOES");
        }
    }
#endif
    return true;
}

#ifndef FRAMES_PIXELS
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
static bool import(Frames *f, const DecMsg *m, const int *fds, int nfds)
{
    if (!create_image || !destroy_image || !image_target || m->index < 0 || m->index >= HELPER_BUFFERS ||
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
    f->tex[m->index] = t;
    f->img[m->index] = img;
    return true;
}
#endif

/* Shared memory of this size, that can't be made smaller under us: reading past its end would end the engine. */
static bool holds(int fd, size_t size)
{
    struct stat st;
    int seals = fcntl(fd, F_GET_SEALS);
    return seals >= 0 && (seals & F_SEAL_SHRINK) && !fstat(fd, &st) && st.st_size >= 0 && (size_t)st.st_size >= size;
}

static void release(Frames *f, int gen, int index)
{
    DecMsg r = {.type = DEC_RELEASE, .gen = gen, .index = index};
    frames_send(f, &r, NULL, 0, NULL, 0);
}

/* A set of buffers, or one of them. False: it can't be right. */
static bool buffers(Frames *f, const DecMsg *m, const int *fds, int nfds)
{
    if (m->gen != f->gen) { /* a new set replaces the old */
        drop_buffers(f);
        f->gen = m->gen;
        f->fresh = f->ready = false; /* it is empty: what is on the screens stays until its first frame */
    }
    if (m->w < 1 || m->h < 1 || m->w > HELPER_SIDE || m->h > HELPER_SIDE) return false;
    f->w = m->w;
    f->h = m->h;
    f->shm = m->type == DEC_SHM;
    if (f->shm) {
        size_t size = (size_t)HELPER_BUFFERS * (size_t)m->w * (size_t)m->h * 4;
        if (nfds < 1 || m->count != HELPER_BUFFERS || f->map || !holds(fds[0], size)) return false;
        void *p = mmap(NULL, size, PROT_READ, MAP_SHARED, fds[0], 0);
        if (p == MAP_FAILED) return false;
        f->map = p;
        f->map_size = size;
#ifdef FRAMES_PIXELS
    }
#else
        f->tex[0] = new_texture();
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, f->w, f->h, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    } else if (f->map || (m->index >= 0 && m->index < HELPER_BUFFERS && f->tex[m->index])) {
        return false; /* there already: the old one would never be freed */
    } else if (!import(f, m, fds, nfds)) {
        lw_log("can't use the %s's frames on the graphics card; asking for shared memory", f->name);
        drop_buffers(f);
        DecMsg no = {.type = DEC_NO_IMPORT};
        frames_send(f, &no, NULL, 0, NULL, 0);
    }
#endif
    return true;
}

static void frame(Frames *f, const DecMsg *m)
{
    if (m->gen != f->gen || m->index < 0 || m->index >= HELPER_BUFFERS) return;
    if (f->want >= 0 && m->value != f->want) { release(f, m->gen, m->index); return; } /* unseen */
#ifdef FRAMES_PIXELS
    if (!f->map) return;
    if (f->shown >= 0 && f->shown != m->index) release(f, f->gen, f->shown);
    f->shown = m->index;
#else
    if (f->shm) {
        if (!f->map || !f->tex[0]) return;
        glBindTexture(GL_TEXTURE_2D, f->tex[0]);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, f->w, f->h, GL_RGBA, GL_UNSIGNED_BYTE, f->map + (size_t)m->index * f->w * f->h * 4);
        release(f, m->gen, m->index);
    } else {
        if (!f->tex[m->index]) return;
        if (f->shown >= 0 && f->shown != m->index) release(f, f->gen, f->shown);
        f->shown = m->index;
    }
#endif
    f->value = m->value;
    f->fresh = f->ready = true;
}

#define AT_ONCE 64   /* messages taken in one go: a helper that never stops talking doesn't hold up the engine */
#define LINES_MOST 200 /* for the log, from one helper */

bool frames_service(Frames *f, FramesOther other, void *with)
{
    for (int left = AT_ONCE; f->sock >= 0 && left > 0; left--) {
        DecMsg m;
        char ctl[CMSG_SPACE(4 * sizeof(int))];
        struct iovec io = {&m, sizeof m};
        struct msghdr h = {.msg_iov = &io, .msg_iovlen = 1, .msg_control = ctl, .msg_controllen = sizeof ctl};
        ssize_t r = recvmsg(f->sock, &h, MSG_DONTWAIT | MSG_CMSG_CLOEXEC);
        if (r < 0 && (errno == EINTR || errno == ECONNRESET)) continue; /* reset: it ended without reading all of ours; its last words follow */
        if (r < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) break;
        int fds[4], nfds = 0;
        for (struct cmsghdr *c = r > 0 ? CMSG_FIRSTHDR(&h) : NULL; c; c = CMSG_NXTHDR(&h, c))
            if (c->cmsg_level == SOL_SOCKET && c->cmsg_type == SCM_RIGHTS)
                for (size_t k = 0; k < (c->cmsg_len - CMSG_LEN(0)) / sizeof(int); k++) {
                    int fd;
                    memcpy(&fd, CMSG_DATA(c) + k * sizeof(int), sizeof fd);
                    if (nfds < 4) fds[nfds++] = fd;
                    else close(fd);
                }
        bool ok = true;
        if (r <= 0) {
            lw_log("the %s stopped", f->name);
            ok = false;
        } else if (r == (ssize_t)sizeof m) {
            m.text[sizeof m.text - 1] = 0;
            if (m.type == DEC_LOG) { if (f->lines++ < LINES_MOST) lw_log("%s", m.text); }
            else if (m.type == DEC_ERROR) { lw_log("can't show it: %s", m.text); memcpy(f->why, m.text, sizeof f->why); ok = false; }
            else if (m.type == DEC_BUFFER || m.type == DEC_SHM) ok = buffers(f, &m, fds, nfds);
            else if (m.type == DEC_FRAME) frame(f, &m);
#ifndef FRAMES_PIXELS
            else if (m.type == DEC_SOUND) { if (f->aloud && nfds == 1) sound_play(fds[0]); }
#endif
            else if (other) ok = other(with, &m, fds, nfds);
        }
        for (int k = 0; k < nfds; k++) close(fds[k]); /* an imported or mapped buffer keeps its own reference */
        if (!ok) frames_stop(f); /* the frames already here stay */
    }
    return f->sock >= 0;
}

#ifdef FRAMES_PIXELS
const uint8_t *frames_pixels(const Frames *f) { return f->ready && f->map && f->shown >= 0 ? f->map + (size_t)f->shown * f->w * f->h * 4 : NULL; }
#else
GLuint frames_tex(const Frames *f) { return !f->ready ? 0 : f->shm ? f->tex[0] : f->shown >= 0 ? f->tex[f->shown] : 0; }
#endif
