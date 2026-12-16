/* decoder.c - the helper that decodes videos, GIFs and pictures
 * (livewall -decode), the Linux twin of Windows' decoder.c:
 *   - started by media.c with only the file (fd 3) and a socket (fd 4);
 *   - sandboxed first thing (sandbox_enter): it can read the system's own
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
#include "lw.h"
#include <mpv/client.h>
#include <mpv/render_gl.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/eventfd.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>
#include <linux/audit.h>
#include <linux/filter.h>
#include <linux/landlock.h>
#include <linux/seccomp.h>
#include <sched.h>

#define FILE_FD 3
#define SOCK_FD 4
#define BUFFERS 3                       /* the engine holds one, the helper draws into another, one spare */
#define MAX_SIDE 8192
#define MEMORY_LIMIT (1536ull << 20)    /* as Windows' job: 1.5 GB */

/* ---- the sandbox ---------------------------------------------------------- */

/* Rights Landlock knows, by version; absent from older kernel headers. */
#ifndef LANDLOCK_ACCESS_FS_REFER
#define LANDLOCK_ACCESS_FS_REFER (1ULL << 13)
#endif
#ifndef LANDLOCK_ACCESS_FS_TRUNCATE
#define LANDLOCK_ACCESS_FS_TRUNCATE (1ULL << 14)
#endif
#ifndef LANDLOCK_ACCESS_FS_IOCTL_DEV
#define LANDLOCK_ACCESS_FS_IOCTL_DEV (1ULL << 15)
#endif
#ifndef LANDLOCK_ACCESS_NET_BIND_TCP
#define LANDLOCK_ACCESS_NET_BIND_TCP (1ULL << 0)
#define LANDLOCK_ACCESS_NET_CONNECT_TCP (1ULL << 1)
#endif
#ifndef LANDLOCK_SCOPE_ABSTRACT_UNIX_SOCKET
#define LANDLOCK_SCOPE_ABSTRACT_UNIX_SOCKET (1ULL << 0)
#define LANDLOCK_SCOPE_SIGNAL (1ULL << 1)
#endif
#ifndef LANDLOCK_CREATE_RULESET_VERSION
#define LANDLOCK_CREATE_RULESET_VERSION (1U << 0)
#endif

typedef struct { /* the ruleset attribute as of Landlock 6; older kernels read only its start */
    uint64_t handled_access_fs, handled_access_net, scoped;
} Ruleset;

#define RO (LANDLOCK_ACCESS_FS_EXECUTE | LANDLOCK_ACCESS_FS_READ_FILE | LANDLOCK_ACCESS_FS_READ_DIR)
#define RF LANDLOCK_ACCESS_FS_READ_FILE
#define DEV (RO | LANDLOCK_ACCESS_FS_WRITE_FILE | LANDLOCK_ACCESS_FS_IOCTL_DEV)

/* What the helper may open: the system's programs, libraries, settings and
   graphics drivers (wherever a distribution or a package system keeps them),
   the graphics card, and a few facts about the machine. Not /home, /tmp,
   /run (it holds mounted network shares and desktop sockets), /media or /mnt. */
static const struct { const char *path; uint64_t rights; } kAllowed[] = {
    {"/usr", RO}, {"/lib", RO}, {"/lib32", RO}, {"/lib64", RO}, {"/bin", RO}, {"/sbin", RO},
    {"/etc", RO}, {"/opt", RO}, {"/snap", RO}, {"/nix", RO}, {"/gnu", RO}, {"/var/lib/flatpak", RO},
    {"/run/opengl-driver", RO}, {"/run/opengl-driver-32", RO}, /* NixOS's graphics drivers */
    {"/sys", RO}, {"/dev", DEV},
    {"/proc/self", RO}, {"/proc/cpuinfo", RF}, {"/proc/meminfo", RF}, {"/proc/stat", RF},
};

/* System calls a decoder never needs and an attacker would: starting
   programs or processes, any socket (the internet, the desktop's own
   sockets), reading or changing other processes, and kernel features that
   widen the attack surface. Everything else is allowed, so graphics drivers'
   own calls aren't broken (Firefox's decoder sandbox, which lists what is
   allowed instead, kept breaking hardware decoding: Mozilla bugs 1743926 and
   1743928). */
static const int kDenied[] = {
    __NR_execve, __NR_execveat, __NR_socket, __NR_ptrace, __NR_process_vm_readv, __NR_process_vm_writev,
    __NR_unshare, __NR_setns, __NR_mount, __NR_umount2, __NR_pivot_root, __NR_chroot, __NR_bpf,
    __NR_perf_event_open, __NR_userfaultfd, __NR_keyctl, __NR_add_key, __NR_request_key,
    __NR_init_module, __NR_finit_module, __NR_delete_module, __NR_kexec_load, __NR_io_uring_setup,
#ifdef __NR_fork
    __NR_fork,
#endif
#ifdef __NR_vfork
    __NR_vfork,
#endif
};

#if defined(__x86_64__)
#define THIS_ARCH AUDIT_ARCH_X86_64
#elif defined(__aarch64__)
#define THIS_ARCH AUDIT_ARCH_AARCH64
#endif

static char g_sandbox[160]; /* what the sandbox holds, for the engine's log */

static bool landlock(void)
{
    int abi = (int)syscall(SYS_landlock_create_ruleset, NULL, 0, LANDLOCK_CREATE_RULESET_VERSION);
    if (abi < 1) return false;
    Ruleset rs = {0};
    rs.handled_access_fs = RO | LANDLOCK_ACCESS_FS_WRITE_FILE | LANDLOCK_ACCESS_FS_REMOVE_DIR | LANDLOCK_ACCESS_FS_REMOVE_FILE |
                           LANDLOCK_ACCESS_FS_MAKE_CHAR | LANDLOCK_ACCESS_FS_MAKE_DIR | LANDLOCK_ACCESS_FS_MAKE_REG |
                           LANDLOCK_ACCESS_FS_MAKE_SOCK | LANDLOCK_ACCESS_FS_MAKE_FIFO | LANDLOCK_ACCESS_FS_MAKE_BLOCK |
                           LANDLOCK_ACCESS_FS_MAKE_SYM;
    if (abi >= 2) rs.handled_access_fs |= LANDLOCK_ACCESS_FS_REFER;
    if (abi >= 3) rs.handled_access_fs |= LANDLOCK_ACCESS_FS_TRUNCATE;
    if (abi >= 5) rs.handled_access_fs |= LANDLOCK_ACCESS_FS_IOCTL_DEV;
    if (abi >= 4) rs.handled_access_net = LANDLOCK_ACCESS_NET_BIND_TCP | LANDLOCK_ACCESS_NET_CONNECT_TCP;
    if (abi >= 6) rs.scoped = LANDLOCK_SCOPE_ABSTRACT_UNIX_SOCKET | LANDLOCK_SCOPE_SIGNAL;
    size_t size = abi >= 6 ? sizeof rs : abi >= 4 ? 2 * sizeof(uint64_t) : sizeof(uint64_t);
    int rfd = (int)syscall(SYS_landlock_create_ruleset, &rs, size, 0);
    if (rfd < 0) return false;
    for (size_t i = 0; i < sizeof kAllowed / sizeof *kAllowed; i++) {
        int pfd = open(kAllowed[i].path, O_PATH | O_CLOEXEC);
        if (pfd < 0) continue; /* not on this system */
        struct landlock_path_beneath_attr pb = {.allowed_access = kAllowed[i].rights & rs.handled_access_fs, .parent_fd = pfd};
        /* A file can't have folder rights. */
        struct stat st;
        if (!fstat(pfd, &st) && !S_ISDIR(st.st_mode)) pb.allowed_access &= RF | LANDLOCK_ACCESS_FS_WRITE_FILE | LANDLOCK_ACCESS_FS_EXECUTE;
        syscall(SYS_landlock_add_rule, rfd, LANDLOCK_RULE_PATH_BENEATH, &pb, 0);
        close(pfd);
    }
    bool ok = syscall(SYS_landlock_restrict_self, rfd, 0) == 0;
    close(rfd);
    if (ok) snprintf(g_sandbox + strlen(g_sandbox), sizeof g_sandbox - strlen(g_sandbox), "files (Landlock %d%s%s), ", abi,
                     abi >= 4 ? ", network" : "", abi >= 6 ? ", signals" : "");
    return ok;
}

static bool seccomp(void)
{
#ifdef THIS_ARCH
    enum { N = sizeof kDenied / sizeof *kDenied };
    struct sock_filter f[8 + 2 * N + 8], *p = f;
    *p++ = (struct sock_filter)BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, arch));
    *p++ = (struct sock_filter)BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, THIS_ARCH, 1, 0);
    *p++ = (struct sock_filter)BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_KILL_PROCESS);
    *p++ = (struct sock_filter)BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, nr));
#if defined(__x86_64__)
    *p++ = (struct sock_filter)BPF_JUMP(BPF_JMP | BPF_JGE | BPF_K, 0x40000000, 0, 1); /* the x32 calls: none */
    *p++ = (struct sock_filter)BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | EPERM);
#endif
    for (int i = 0; i < N; i++) {
        *p++ = (struct sock_filter)BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, (unsigned)kDenied[i], 0, 1);
        *p++ = (struct sock_filter)BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | EPERM);
    }
    /* clone3 hides its flags in memory a filter can't read: "not here" makes
       the C library fall back to clone, whose flags it can. */
    *p++ = (struct sock_filter)BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, __NR_clone3, 0, 1);
    *p++ = (struct sock_filter)BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | ENOSYS);
    /* clone: threads yes, new processes no. */
    *p++ = (struct sock_filter)BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, __NR_clone, 0, 3);
    *p++ = (struct sock_filter)BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, args[0]));
    *p++ = (struct sock_filter)BPF_JUMP(BPF_JMP | BPF_JSET | BPF_K, CLONE_THREAD, 1, 0);
    *p++ = (struct sock_filter)BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | EPERM);
    *p++ = (struct sock_filter)BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW);
    struct sock_fprog prog = {.len = (unsigned short)(p - f), .filter = f};
    if (prctl(PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &prog) != 0) return false;
    strncat(g_sandbox, "system calls, ", sizeof g_sandbox - strlen(g_sandbox) - 1);
    return true;
#else
    return false;
#endif
}

/* Locks the helper in. What can't be locked on this system (an older kernel)
   is said in the engine's log; the rest still holds. */
static void sandbox_enter(void)
{
    prctl(PR_SET_PDEATHSIG, SIGKILL); /* ends with the engine */
    if (getppid() == 1) _exit(0);
    prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0);
    struct rlimit mem = {MEMORY_LIMIT, MEMORY_LIMIT};
    setrlimit(RLIMIT_DATA, &mem);
    snprintf(g_sandbox, sizeof g_sandbox, "memory 1.5 GB, ");
    bool files = landlock(), calls = seccomp();
    size_t n = strlen(g_sandbox);
    if (n >= 2) g_sandbox[n - 2] = 0;
    if (!files) strncat(g_sandbox, "; files NOT locked (this kernel has no Landlock)", sizeof g_sandbox - strlen(g_sandbox) - 1);
    if (!calls) strncat(g_sandbox, "; system calls NOT locked", sizeof g_sandbox - strlen(g_sandbox) - 1);
}

/* ---- talking to the engine ------------------------------------------------ */

static void send_msg(const DecMsg *m, const int *fds, int nfds)
{
    struct iovec io = {(void *)m, sizeof *m};
    char ctl[CMSG_SPACE(4 * sizeof(int))] = {0};
    struct msghdr h = {.msg_iov = &io, .msg_iovlen = 1};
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
    while ((r = sendmsg(SOCK_FD, &h, MSG_NOSIGNAL)) < 0 && errno == EINTR) {}
    if (r < 0 && nfds > 0 && getenv("LW_DEBUG_DECODER")) {
        DecMsg e = {.type = DEC_LOG};
        snprintf(e.text, sizeof e.text, "video helper: sending %d fds (%d %d) failed: %s", nfds, fds[0], nfds > 1 ? fds[1] : -1, strerror(errno));
        sendmsg(SOCK_FD, &(struct msghdr){.msg_iov = &(struct iovec){&e, sizeof e}, .msg_iovlen = 1}, MSG_NOSIGNAL);
    }
}

static void say(int type, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void say(int type, const char *fmt, ...)
{
    DecMsg m = {.type = type};
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(m.text, sizeof m.text, fmt, ap);
    va_end(ap);
    send_msg(&m, NULL, 0);
}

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
    if (!M.lib) { say(DEC_ERROR, "libmpv not found: videos, GIFs and pictures need the libmpv package"); return false; }
#define SYM(field, name) if (!(*(void **)&M.field = dlsym(M.lib, name))) { say(DEC_ERROR, "libmpv: missing %s", name); return false; }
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

/* ---- frame buffers ---------------------------------------------------------- */

static struct {
    int gen, w, h, vw, vh, want_w, want_h; /* buffers, the video, the largest area the engine draws */
    bool shm;                              /* shared memory instead of dma-bufs */
    GLuint tex[BUFFERS], fbo[BUFFERS];
    bool busy[BUFFERS];                    /* the engine has it */
    uint8_t *map;
    size_t map_size;
} B;

static void free_buffers(void)
{
    for (int i = 0; i < BUFFERS; i++) {
        if (B.fbo[i]) glDeleteFramebuffers(1, &B.fbo[i]);
        if (B.tex[i]) glDeleteTextures(1, &B.tex[i]);
        B.fbo[i] = B.tex[i] = 0;
        B.busy[i] = false;
    }
    if (B.map) munmap(B.map, B.map_size);
    B.map = NULL;
}

/* The size to draw: the video's own, made smaller to just cover the largest
   area drawn, never larger. */
static void pick_size(int *w, int *h)
{
    double s = 1.0;
    if (B.want_w > 0 && B.want_h > 0) {
        double c = (double)B.want_w / B.vw > (double)B.want_h / B.vh ? (double)B.want_w / B.vw : (double)B.want_h / B.vh;
        if (c < s) s = c;
    }
    if (B.vw * s > MAX_SIDE) s = (double)MAX_SIDE / B.vw;
    if (B.vh * s > MAX_SIDE) s = (double)MAX_SIDE / B.vh;
    *w = (int)(B.vw * s + 0.5);
    *h = (int)(B.vh * s + 0.5);
    if (*w < 1) *w = 1;
    if (*h < 1) *h = 1;
}

static bool export_buffer(int i, EGLDisplay dpy)
{
    static PFNEGLCREATEIMAGEKHRPROC create_image;
    static PFNEGLDESTROYIMAGEKHRPROC destroy_image;
    static PFNEGLEXPORTDMABUFIMAGEQUERYMESAPROC query;
    static PFNEGLEXPORTDMABUFIMAGEMESAPROC export_image;
    if (!create_image) {
        const char *ext = eglQueryString(dpy, EGL_EXTENSIONS);
        if (!ext || !strstr(ext, "EGL_MESA_image_dma_buf_export") || !strstr(ext, "EGL_KHR_gl_texture_2D_image")) return false;
        create_image = (PFNEGLCREATEIMAGEKHRPROC)eglGetProcAddress("eglCreateImageKHR");
        destroy_image = (PFNEGLDESTROYIMAGEKHRPROC)eglGetProcAddress("eglDestroyImageKHR");
        query = (PFNEGLEXPORTDMABUFIMAGEQUERYMESAPROC)eglGetProcAddress("eglExportDMABUFImageQueryMESA");
        export_image = (PFNEGLEXPORTDMABUFIMAGEMESAPROC)eglGetProcAddress("eglExportDMABUFImageMESA");
        if (!create_image || !destroy_image || !query || !export_image) { create_image = NULL; return false; }
    }
    EGLImageKHR img = create_image(dpy, eglGetCurrentContext(), EGL_GL_TEXTURE_2D_KHR,
                                   (EGLClientBuffer)(uintptr_t)B.tex[i], NULL);
    if (img == EGL_NO_IMAGE_KHR) return false;
    DecMsg m = {.type = DEC_BUFFER, .gen = B.gen, .index = i, .count = BUFFERS, .w = B.w, .h = B.h};
    int fourcc = 0, planes = 0, fds[4] = {-1, -1, -1, -1};
    EGLuint64KHR mod = 0;
    EGLint strides[4] = {0}, offsets[4] = {0};
    bool ok = query(dpy, img, &fourcc, &planes, &mod) && planes >= 1 && planes <= 4 &&
              export_image(dpy, img, fds, strides, offsets);
    destroy_image(dpy, img);
    for (int p = 0; ok && p < planes; p++) ok = fds[p] >= 0; /* some drivers say yes and give no file (llvmpipe without a card) */
    if (!ok) {
        for (int p = 0; p < 4; p++) if (fds[p] >= 0) close(fds[p]);
        return false;
    }
    m.fourcc = (uint32_t)fourcc;
    m.planes = planes;
    m.modifier = mod;
    for (int p = 0; p < planes; p++) { m.stride[p] = strides[p]; m.offset[p] = offsets[p]; }
    /* Planes may share one fd: send each once (the engine maps them back). */
    send_msg(&m, fds, planes);
    for (int p = 0; p < planes; p++) if (fds[p] >= 0) close(fds[p]);
    return true;
}

/* (Re)makes the frame buffers at the size wanted now, and hands them to the
   engine: as dma-bufs where both sides can, else as shared memory. */
static bool make_buffers(EGLDisplay dpy)
{
    free_buffers();
    pick_size(&B.w, &B.h);
    B.gen++;
    if (getenv("LW_DEBUG_DECODER")) say(DEC_LOG, "video helper: buffers %dx%d for a %dx%d video", B.w, B.h, B.vw, B.vh);
    for (int i = 0; i < BUFFERS; i++) {
        glGenTextures(1, &B.tex[i]);
        glBindTexture(GL_TEXTURE_2D, B.tex[i]);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, B.w, B.h, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
        glGenFramebuffers(1, &B.fbo[i]);
        glBindFramebuffer(GL_FRAMEBUFFER, B.fbo[i]);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, B.tex[i], 0);
        if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) { say(DEC_ERROR, "the graphics card can't make a %dx%d frame", B.w, B.h); return false; }
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    if (!B.shm) {
        for (int i = 0; i < BUFFERS && !B.shm; i++)
            if (!export_buffer(i, dpy)) { B.shm = true; say(DEC_LOG, "video helper: this driver can't share frames on the graphics card; using shared memory"); }
        if (!B.shm) return true;
        B.gen++; /* the engine drops what it got of the dma-bufs */
    }
    B.map_size = (size_t)BUFFERS * B.w * B.h * 4;
    int fd = memfd_create("livewall-frames", MFD_CLOEXEC);
    if (fd < 0 || ftruncate(fd, (off_t)B.map_size) != 0 ||
        (B.map = mmap(NULL, B.map_size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0)) == MAP_FAILED) {
        B.map = NULL;
        if (fd >= 0) close(fd);
        say(DEC_ERROR, "no memory for %dx%d frames", B.w, B.h);
        return false;
    }
    DecMsg m = {.type = DEC_SHM, .gen = B.gen, .count = BUFFERS, .w = B.w, .h = B.h};
    send_msg(&m, &fd, 1);
    close(fd);
    return true;
}

/* ---- the helper ---------------------------------------------------------- */

int decoder_run(void)
{
    signal(SIGPIPE, SIG_IGN);
    int null = open("/dev/null", O_RDWR | O_CLOEXEC); /* it writes nowhere */
    if (null >= 0) { dup2(null, 0); dup2(null, 1); dup2(null, 2); close(null); }
    syscall(SYS_close_range, SOCK_FD + 1, ~0U, 0);
    /* Graphics drivers keep shader caches in the home folder, which the
       sandbox closes: no cache (the few shaders libmpv uses build quickly). */
    setenv("MESA_SHADER_CACHE_DISABLE", "true", 1);
    setenv("__GL_SHADER_DISK_CACHE", "0", 1);
    sandbox_enter();
    say(DEC_LOG, "video helper: sandboxed (%s)", g_sandbox);
#ifdef LW_TEST
    /* Test builds only: LW_TEST_ESCAPE=1 tries what code taken over by a
       crafted file would try, and says what happened (as on Windows). */
    if (getenv("LW_TEST_ESCAPE")) {
        const char *home = getenv("HOME");
        char path[PATH_LEN];
        snprintf(path, sizeof path, "%s/.bashrc", home ? home : "/root");
        int fd = open(path, O_RDONLY);
        say(DEC_LOG, "escape test: read a file in the home folder: %s", fd >= 0 ? "ALLOWED" : strerror(errno));
        int dfd = open(home ? home : "/root", O_RDONLY | O_DIRECTORY);
        say(DEC_LOG, "escape test: list the home folder: %s", dfd >= 0 ? "ALLOWED" : strerror(errno));
        fd = open("/tmp/livewall-escape-test", O_WRONLY | O_CREAT, 0600);
        say(DEC_LOG, "escape test: write a file in /tmp: %s", fd >= 0 ? "ALLOWED" : strerror(errno));
        int s = socket(AF_INET, SOCK_STREAM, 0);
        say(DEC_LOG, "escape test: open an internet connection: %s", s >= 0 ? "ALLOWED" : strerror(errno));
        s = socket(AF_UNIX, SOCK_STREAM, 0);
        say(DEC_LOG, "escape test: open a desktop socket: %s", s >= 0 ? "ALLOWED" : strerror(errno));
        pid_t pid = fork();
        if (pid == 0) _exit(0);
        say(DEC_LOG, "escape test: start a process: %s", pid >= 0 ? "ALLOWED" : strerror(errno));
        char *argv[] = {"/bin/true", NULL};
        execv(argv[0], argv);
        say(DEC_LOG, "escape test: run a program: %s", strerror(errno));
        int k = kill(getppid(), 0);
        say(DEC_LOG, "escape test: signal the engine: %s", k == 0 ? "ALLOWED" : strerror(errno));
    }
#endif
    if (!egl_setup(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY) && !egl_setup(0, EGL_DEFAULT_DISPLAY)) {
        say(DEC_ERROR, "no OpenGL ES for the video helper");
        return 1;
    }
    say(DEC_LOG, "video helper: GPU %s", (const char *)glGetString(GL_RENDERER));
    if (!load_mpv()) return 1;
    g_wake = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);

    mpv_handle *mpv = M.create();
    if (!mpv) { say(DEC_ERROR, "libmpv can't start"); return 1; }
    static const char *opts[][2] = {
        {"vo", "libmpv"}, {"profile", "fast"}, {"hwdec", "auto-safe"}, {"loop-file", "inf"}, {"aid", "no"},
        {"audio", "no"}, {"mute", "yes"}, {"image-display-duration", "inf"}, {"keep-open", "yes"},
        {"osc", "no"}, {"terminal", "no"}, {"input-default-bindings", "no"}, {"config", "no"},
        {"demuxer-max-bytes", "4MiB"}, {"demuxer-max-back-bytes", "1MiB"}, {"sub", "no"},
        {"keepaspect", "no"}, /* the frame has the video's own shape; the engine fits it */
        {"load-scripts", "no"}, {"ytdl", "no"}, {"input-ipc-server", ""},
    };
    for (size_t i = 0; i < sizeof opts / sizeof *opts; i++) M.set_option_string(mpv, opts[i][0], opts[i][1]);
    if (M.initialize(mpv) < 0) { say(DEC_ERROR, "libmpv can't start"); return 1; }
    mpv_opengl_init_params gl = {.get_proc_address = gl_proc};
    mpv_render_param params[] = {
        {MPV_RENDER_PARAM_API_TYPE, (void *)MPV_RENDER_API_TYPE_OPENGL},
        {MPV_RENDER_PARAM_OPENGL_INIT_PARAMS, &gl},
        {MPV_RENDER_PARAM_INVALID, NULL},
    };
    mpv_render_context *rc = NULL;
    if (M.render_create(&rc, mpv, params) < 0) { say(DEC_ERROR, "libmpv can't draw with this graphics card"); return 1; }
    M.set_wakeup_callback(mpv, poke, NULL);
    M.render_set_update(rc, poke, NULL);
    /* libmpv's fatal errors go to the engine's log (LW_DEBUG_DECODER=1: everything it says). Not its
       plain errors: it reports each hardware decoder it tries and can't use as one. */
    M.request_log_messages(mpv, getenv("LW_DEBUG_DECODER") ? "v" : "fatal");
    char url[32];
    snprintf(url, sizeof url, "fd://%d", FILE_FD); /* the one file it was given; it can open no other */
    const char *cmd[] = {"loadfile", url, NULL};
    M.command(mpv, cmd);

    /* Frames from before a seek are not wanted. 1: asked to seek, 2: libmpv started it (MPV_EVENT_SEEK);
       back to 0 on the PLAYBACK_RESTART after that. */
    int seeking = 0;
    int seek_id = 0;
    bool again = false, reconfig = false, debug = getenv("LW_DEBUG_DECODER") != NULL;
    int sent = 0;
    for (;;) {
        struct pollfd pf[2] = {{SOCK_FD, POLLIN, 0}, {g_wake, POLLIN, 0}};
        if (poll(pf, 2, -1) < 0 && errno != EINTR) break;
        if (pf[0].revents & (POLLHUP | POLLERR)) break; /* the engine closed it */
        if (pf[0].revents & POLLIN) {
            DecMsg m;
            ssize_t r = recv(SOCK_FD, &m, sizeof m, MSG_DONTWAIT);
            if (r == 0) break;
            if (r == (ssize_t)sizeof m) {
                if (m.type == DEC_PAUSE) M.set_property_string(mpv, "pause", m.value ? "yes" : "no");
                else if (m.type == DEC_SEEK) {
                    char s[32];
                    snprintf(s, sizeof s, "%.3f", m.t);
                    const char *sk[] = {"seek", s, "absolute", NULL};
                    if (M.command(mpv, sk) >= 0) seeking = 1;
                    seek_id = m.value; /* even if it failed: frames carry the newest number the engine sent */
                } else if (m.type == DEC_RELEASE && m.gen == B.gen && m.index >= 0 && m.index < BUFFERS) {
                    B.busy[m.index] = false;
                } else if (m.type == DEC_SIZE && (m.w != B.want_w || m.h != B.want_h)) {
                    B.want_w = m.w;
                    B.want_h = m.h;
                    int w, h;
                    if (B.vw && (pick_size(&w, &h), w != B.w || h != B.h) && !make_buffers(g_egl_dpy)) break;
                } else if (m.type == DEC_NO_IMPORT && !B.shm) {
                    B.shm = true;
                    say(DEC_LOG, "video helper: the engine can't use the shared frames; using shared memory");
                    if (B.vw && !make_buffers(g_egl_dpy)) break;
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
                if (ef && ef->reason == MPV_END_FILE_REASON_ERROR) { say(DEC_ERROR, "libmpv can't play this file"); stop = true; }
            } else if (e->event_id == MPV_EVENT_LOG_MESSAGE) {
                mpv_event_log_message *lm = e->data;
                say(DEC_LOG, "libmpv: [%s] %.150s", lm->prefix, lm->text);
            } else if (e->event_id == MPV_EVENT_SEEK && seeking) seeking = 2;
            else if (e->event_id == MPV_EVENT_PLAYBACK_RESTART && seeking == 2) { seeking = 0; again = true; } /* the frame it stopped on is the one wanted */
        }
        if (reconfig) {
            int64_t w = 0, h = 0;
            if (M.get_property(mpv, "dwidth", MPV_FORMAT_INT64, &w) >= 0 && M.get_property(mpv, "dheight", MPV_FORMAT_INT64, &h) >= 0 &&
                w > 0 && h > 0) {
                reconfig = false;
                if (w != B.vw || h != B.vh) {
                    B.vw = (int)w;
                    B.vh = (int)h;
                    if (!make_buffers(g_egl_dpy)) stop = true;
                }
            }
        }
        if (stop) break;
        bool fresh = (M.render_update(rc) & MPV_RENDER_UPDATE_FRAME) || again;
        if (!fresh || !B.tex[0]) continue;
        int i = 0;
        while (i < BUFFERS && B.busy[i]) i++;
        if (i == BUFFERS) continue; /* the engine has all of them: this frame is dropped */
        again = false;
        mpv_opengl_fbo target = {.fbo = (int)B.fbo[i], .w = B.w, .h = B.h};
        int flip = 0;
        mpv_render_param rp[] = {{MPV_RENDER_PARAM_OPENGL_FBO, &target}, {MPV_RENDER_PARAM_FLIP_Y, &flip}, {MPV_RENDER_PARAM_INVALID, NULL}};
        M.render_render(rc, rp);
        if (seeking) continue;
        if (B.shm) {
            glBindFramebuffer(GL_FRAMEBUFFER, B.fbo[i]);
            glReadPixels(0, 0, B.w, B.h, GL_RGBA, GL_UNSIGNED_BYTE, B.map + (size_t)i * B.w * B.h * 4);
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
        } else {
            glFinish(); /* the frame is complete before the engine reads it */
        }
        B.busy[i] = true;
        if (debug && sent++ < 3) say(DEC_LOG, "video helper: frame %d into buffer %d (%dx%d, %s)", sent, i, B.w, B.h, B.shm ? "shared memory" : "dma-buf");
        DecMsg m = {.type = DEC_FRAME, .gen = B.gen, .index = i, .value = seek_id};
        send_msg(&m, NULL, 0);
    }
    return 0;
}
