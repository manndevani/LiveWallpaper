/* helper.c - see helper.h: the lock-in, the socket and the frame buffers of
 * the helper programs. The lock-in holds from the first moment: a helper can
 * read the system's own folders and use the graphics card, but not your files,
 * the network, other programs or new processes. */
#include "helper.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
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

#define MEMORY_LIMIT (1536ull << 20)    /* as Windows' job: 1.5 GB */

static const char *g_name = "helper";
static uint64_t g_memory = MEMORY_LIMIT;

void helper_memory(uint64_t more) { g_memory += more; }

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
    {"/sys", RO},
    {"/proc/self", RO}, {"/proc/cpuinfo", RF}, {"/proc/meminfo", RF}, {"/proc/stat", RF},
};

/* Of /dev everything but these: the microphone and the sound card, keys and mice, and on an ordinary PC the webcam
   (on ARM, /dev/video* are the video decoders). */
static const char *const kKept[] = {"snd", "input", "hidraw",
#if defined(__x86_64__)
                                    "video", "media",
#endif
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

static void allow(int rules, int fd, uint64_t rights)
{
    struct landlock_path_beneath_attr pb = {.allowed_access = rights, .parent_fd = fd};
    struct stat st;
    if (fd < 0) return; /* not on this system */
    if (!fstat(fd, &st) && !S_ISDIR(st.st_mode)) pb.allowed_access &= ~LANDLOCK_ACCESS_FS_READ_DIR; /* a file can't have folder rights */
    syscall(SYS_landlock_add_rule, rules, LANDLOCK_RULE_PATH_BENEATH, &pb, 0);
    close(fd);
}

static void allow_devices(int rules, uint64_t rights)
{
    DIR *d = opendir("/dev");
    for (struct dirent *e; d && (e = readdir(d)); ) {
        bool kept = e->d_name[0] == '.';
        for (size_t i = 0; i < sizeof kKept / sizeof *kKept; i++) kept |= !strncmp(e->d_name, kKept[i], strlen(kKept[i]));
        if (!kept) allow(rules, openat(dirfd(d), e->d_name, O_PATH | O_CLOEXEC | O_NOFOLLOW), rights);
    }
    if (d) closedir(d);
    allow(rules, open("/dev", O_PATH | O_CLOEXEC), LANDLOCK_ACCESS_FS_READ_DIR); /* its list of names */
}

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
        allow(rfd, open(kAllowed[i].path, O_PATH | O_CLOEXEC), kAllowed[i].rights & rs.handled_access_fs);
    }
    allow_devices(rfd, DEV & rs.handled_access_fs);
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
static void lock_in(void)
{
    prctl(PR_SET_PDEATHSIG, SIGKILL); /* ends with the engine */
    if (getppid() == 1) _exit(0);
    prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0);
    struct rlimit mem = {g_memory, g_memory};
    setrlimit(RLIMIT_DATA, &mem);
    snprintf(g_sandbox, sizeof g_sandbox, "memory %.1f GB, ", (double)g_memory / (1 << 30));
    bool files = landlock(), calls = seccomp();
    size_t n = strlen(g_sandbox);
    if (n >= 2) g_sandbox[n - 2] = 0;
    if (!files) strncat(g_sandbox, "; files NOT locked (this kernel has no Landlock)", sizeof g_sandbox - strlen(g_sandbox) - 1);
    if (!calls) strncat(g_sandbox, "; system calls NOT locked", sizeof g_sandbox - strlen(g_sandbox) - 1);
}

/* What src/native asks of the program around it. */
void *nat_alloc(size_t n) { return calloc(1, n ? n : 1); }
void nat_free(void *p) { free(p); }

/* ---- talking to the engine ------------------------------------------------ */

void helper_send(const DecMsg *m, const int *fds, int nfds)
{
    struct iovec io = {(void *)m, sizeof *m};
    char ctl[CMSG_SPACE(HELPER_FDS * sizeof(int))] = {0};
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
    while ((r = sendmsg(HELPER_SOCK, &h, MSG_NOSIGNAL)) < 0 && errno == EINTR) {}
    if (r < 0 && nfds > 0 && getenv("LW_DEBUG_DECODER")) {
        DecMsg e = {.type = DEC_LOG};
        snprintf(e.text, sizeof e.text, "helper: sending %d fds (%d %d) failed: %s", nfds, fds[0], nfds > 1 ? fds[1] : -1, strerror(errno));
        sendmsg(HELPER_SOCK, &(struct msghdr){.msg_iov = &(struct iovec){&e, sizeof e}, .msg_iovlen = 1}, MSG_NOSIGNAL);
    }
}

void helper_say(int type, const char *fmt, ...)
{
    DecMsg m = {.type = type};
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(m.text, sizeof m.text, fmt, ap);
    va_end(ap);
    helper_send(&m, NULL, 0);
}
int voice_out(int fd) /* src/native/voice.h */
{
    helper_send(&(DecMsg){.type = DEC_SOUND}, &fd, 1);
    return 1;
}

/* ---- frame buffers ---------------------------------------------------------- */

HelperFrames g_frames;

static void free_buffers(void)
{
    for (int i = 0; i < HELPER_BUFFERS; i++) {
        if (g_frames.fbo[i]) glDeleteFramebuffers(1, &g_frames.fbo[i]);
        if (g_frames.tex[i]) glDeleteTextures(1, &g_frames.tex[i]);
        g_frames.fbo[i] = g_frames.tex[i] = 0;
        g_frames.busy[i] = false;
    }
    if (g_frames.map) munmap(g_frames.map, g_frames.map_size);
    g_frames.map = NULL;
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
                                   (EGLClientBuffer)(uintptr_t)g_frames.tex[i], NULL);
    if (img == EGL_NO_IMAGE_KHR) return false;
    DecMsg m = {.type = DEC_BUFFER, .gen = g_frames.gen, .index = i, .count = HELPER_BUFFERS, .w = g_frames.w, .h = g_frames.h};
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
    helper_send(&m, fds, planes);
    for (int p = 0; p < planes; p++) if (fds[p] >= 0) close(fds[p]);
    return true;
}

/* At the size wanted now: as dma-bufs where both sides can, else as shared memory. */
bool helper_frames(int w, int h)
{
    free_buffers();
    g_frames.w = w;
    g_frames.h = h;
    g_frames.gen++;
    if (getenv("LW_DEBUG_DECODER")) helper_say(DEC_LOG, "%s: buffers %dx%d", g_name, w, h);
    for (int i = 0; i < HELPER_BUFFERS; i++) {
        glGenTextures(1, &g_frames.tex[i]);
        glBindTexture(GL_TEXTURE_2D, g_frames.tex[i]);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, g_frames.w, g_frames.h, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
        glGenFramebuffers(1, &g_frames.fbo[i]);
        glBindFramebuffer(GL_FRAMEBUFFER, g_frames.fbo[i]);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, g_frames.tex[i], 0);
        if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) { helper_say(DEC_ERROR, "the graphics card can't make a %dx%d frame", g_frames.w, g_frames.h); return false; }
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    if (!g_frames.shm) {
        for (int i = 0; i < HELPER_BUFFERS && !g_frames.shm; i++)
            if (!export_buffer(i, g_egl_dpy)) { g_frames.shm = true; helper_say(DEC_LOG, "%s: this driver can't share frames on the graphics card; using shared memory", g_name); }
        if (!g_frames.shm) return true;
        g_frames.gen++; /* the engine drops what it got of the dma-bufs */
    }
    g_frames.map_size = (size_t)HELPER_BUFFERS * g_frames.w * g_frames.h * 4;
    int fd = memfd_create("livewall-frames", MFD_CLOEXEC | MFD_ALLOW_SEALING);
    if (fd < 0 || ftruncate(fd, (off_t)g_frames.map_size) != 0 ||
        (g_frames.map = mmap(NULL, g_frames.map_size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0)) == MAP_FAILED) {
        g_frames.map = NULL;
        if (fd >= 0) close(fd);
        helper_say(DEC_ERROR, "no memory for %dx%d frames", g_frames.w, g_frames.h);
        return false;
    }
    fcntl(fd, F_ADD_SEALS, F_SEAL_SHRINK | F_SEAL_GROW); /* the engine wants to be sure of its size (frames.c) */
    DecMsg m = {.type = DEC_SHM, .gen = g_frames.gen, .count = HELPER_BUFFERS, .w = g_frames.w, .h = g_frames.h};
    helper_send(&m, &fd, 1);
    close(fd);
    return true;
}

bool helper_no_import(void)
{
    if (g_frames.shm) return false;
    g_frames.shm = true;
    if (g_frames.w > 0) helper_say(DEC_LOG, "%s: the engine can't use the shared frames; using shared memory", g_name);
    return g_frames.w > 0;
}

void helper_release(const DecMsg *m)
{
    if (m->gen == g_frames.gen && m->index >= 0 && m->index < HELPER_BUFFERS) g_frames.busy[m->index] = false;
}

int helper_free(void)
{
    for (int i = 0; i < HELPER_BUFFERS; i++) if (!g_frames.busy[i]) return i;
    return -1;
}

void helper_done(int i, int value)
{
    static int sent;
    if (g_frames.shm) {
        glBindFramebuffer(GL_FRAMEBUFFER, g_frames.fbo[i]);
        glReadPixels(0, 0, g_frames.w, g_frames.h, GL_RGBA, GL_UNSIGNED_BYTE, g_frames.map + (size_t)i * g_frames.w * g_frames.h * 4);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
    } else {
        glFinish(); /* the frame is complete before the engine reads it */
    }
    g_frames.busy[i] = true;
    if (sent < 3 && getenv("LW_DEBUG_DECODER"))
        helper_say(DEC_LOG, "%s: frame %d into buffer %d (%dx%d, %s)", g_name, ++sent, i, g_frames.w, g_frames.h, g_frames.shm ? "shared memory" : "dma-buf");
    DecMsg m = {.type = DEC_FRAME, .gen = g_frames.gen, .index = i, .value = value};
    helper_send(&m, NULL, 0);
}

/* ---- the lock-in, first thing ------------------------------------------------ */

void helper_enter(const char *name)
{
    g_name = name;
    signal(SIGPIPE, SIG_IGN);
    int null = open("/dev/null", O_RDWR | O_CLOEXEC); /* it writes nowhere */
    if (null >= 0) { dup2(null, 0); dup2(null, 1); dup2(null, 2); close(null); }
    syscall(SYS_close_range, HELPER_SOCK + 1, ~0U, 0);
    /* Graphics drivers keep shader caches in the home folder, which the
       sandbox closes: no cache (libmpv's few shaders build quickly; a scene's are kept by the engine). */
    setenv("MESA_SHADER_CACHE_DISABLE", "true", 1);
    setenv("__GL_SHADER_DISK_CACHE", "0", 1);
    lock_in();
    helper_say(DEC_LOG, "%s: sandboxed (%s)", name, g_sandbox);
#ifdef LW_TEST
    /* Test builds only: LW_TEST_ESCAPE=1 tries what code taken over by a
       crafted file would try, and says what happened (as on Windows). */
    if (getenv("LW_TEST_ESCAPE")) {
        const char *home = getenv("HOME");
        char path[PATH_MAX];
        snprintf(path, sizeof path, "%s/.bashrc", home ? home : "/root");
        int fd = open(path, O_RDONLY);
        helper_say(DEC_LOG, "escape test: read a file in the home folder: %s", fd >= 0 ? "ALLOWED" : strerror(errno));
        int dfd = open(home ? home : "/root", O_RDONLY | O_DIRECTORY);
        helper_say(DEC_LOG, "escape test: list the home folder: %s", dfd >= 0 ? "ALLOWED" : strerror(errno));
        fd = open("/tmp/livewall-escape-test", O_WRONLY | O_CREAT, 0600);
        helper_say(DEC_LOG, "escape test: write a file in /tmp: %s", fd >= 0 ? "ALLOWED" : strerror(errno));
        int s = socket(AF_INET, SOCK_STREAM, 0);
        helper_say(DEC_LOG, "escape test: open an internet connection: %s", s >= 0 ? "ALLOWED" : strerror(errno));
        s = socket(AF_UNIX, SOCK_STREAM, 0);
        helper_say(DEC_LOG, "escape test: open a desktop socket: %s", s >= 0 ? "ALLOWED" : strerror(errno));
        pid_t pid = fork();
        if (pid == 0) _exit(0);
        helper_say(DEC_LOG, "escape test: start a process: %s", pid >= 0 ? "ALLOWED" : strerror(errno));
        char *argv[] = {"/bin/true", NULL};
        execv(argv[0], argv);
        helper_say(DEC_LOG, "escape test: run a program: %s", strerror(errno));
        fd = open("/dev/snd/controlC0", O_RDONLY);
        helper_say(DEC_LOG, "escape test: open the sound card: %s", fd >= 0 ? "ALLOWED" : strerror(errno));
        fd = open("/dev/null", O_RDWR);
        helper_say(DEC_LOG, "allowed: /dev/null: %s", fd >= 0 ? "yes" : strerror(errno));
        int k = kill(getppid(), 0);
        helper_say(DEC_LOG, "escape test: signal the engine: %s", k == 0 ? "ALLOWED" : strerror(errno));
    }
#endif
}
