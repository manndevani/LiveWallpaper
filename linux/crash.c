/* crash.c - crash reports, the same rules as the Windows version's src/crash.c:
 *   - The engine, a screen's own copy and the lock screen wallpaper watch for
 *     a fault (crash_watch). On one, the handler writes down what it can
 *     safely find out (the signal, the address, where in which file it
 *     happened and the calls that led there) and starts `livewall -crash`.
 *   - That helper, a healthy process, waits for the stopped one to end, writes
 *     a short report (no names of files or folders) to
 *     ~/.config/livewall/crashes, keeps the newest 5, says so with a desktop
 *     notification, and starts the engine again if it had run at least 60 s
 *     and hasn't stopped more than 3 times in the last hour.
 *   - `livewall -report` shows the newest report; `-report open` opens a new
 *     GitHub issue with it filled in. Nothing is sent until the user presses
 *     Submit there.
 * Windows saves a minidump too. Linux leaves that to the system (a core dump,
 * if the desktop keeps them: the signal is raised again once the report is
 * written). */
#include "lw.h"
#include <execinfo.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <time.h>
#include <ucontext.h>
#include <unistd.h>

#define KEEP_REPORTS 5       /* the newest few; older ones are deleted */
#define RESTART_AFTER_S 60   /* an engine that stops sooner isn't started again (it would just stop again) */
#define RESTARTS_PER_HOUR 3
#define FRAMES 24
#define ISSUE_PAGE "https://github.com/manndevani/LiveWallpaper/issues/new"

/* ---- in the process that stops ----------------------------------------- */

/* Everything the handler needs is ready before a fault: it may only call
   what is safe in a signal handler (open, write, fork, exec...). */
static char g_role[16], g_exe[PATH_LEN], g_pending[PATH_LEN + 32];
static struct timespec g_start;
static int g_once;
static char g_stack[64 * 1024]; /* the handler's own stack: the fault may be the stack running out */

typedef struct { char *p, *end; } Out;

static void put(Out *o, const char *s) { while (*s && o->p < o->end) *o->p++ = *s++; }
static void put_hex(Out *o, unsigned long v)
{
    char b[20];
    int n = 0;
    do b[n++] = "0123456789abcdef"[v & 15]; while ((v >>= 4) && n < 16);
    put(o, "0x");
    while (n && o->p < o->end) *o->p++ = b[--n];
}
static void put_dec(Out *o, long v)
{
    char b[24];
    int n = 0;
    if (v < 0) { put(o, "-"); v = -v; }
    do b[n++] = (char)('0' + v % 10); while ((v /= 10) && n < 20);
    while (n && o->p < o->end) *o->p++ = b[--n];
}
static unsigned long hex_at(const char **s)
{
    unsigned long v = 0;
    for (;; (*s)++) {
        char c = **s;
        if (c >= '0' && c <= '9') v = v * 16 + (unsigned long)(c - '0');
        else if (c >= 'a' && c <= 'f') v = v * 16 + (unsigned long)(c - 'a' + 10);
        else return v;
    }
}

/* Writes "name+0xoffset" for each address, from /proc/self/maps read in
   pieces (a process with a graphics driver loaded has thousands of lines). */
static void where_all(Out *o, void *const *addr, int n)
{
    static char names[FRAMES][48];
    static unsigned long offs[FRAMES];
    static char buf[4096], line[512];
    int fd = open("/proc/self/maps", O_RDONLY | O_CLOEXEC), len = 0;
    for (int i = 0; i < n; i++) names[i][0] = 0;
    for (ssize_t got; fd >= 0 && (got = read(fd, buf, sizeof buf)) > 0; ) {
        for (ssize_t k = 0; k < got; k++) {
            if (buf[k] != '\n') { if (len < (int)sizeof line - 1) line[len++] = buf[k]; continue; }
            line[len] = 0;
            len = 0;
            /* start-end perms offset dev inode path */
            const char *s = line;
            unsigned long start = hex_at(&s);
            if (*s++ != '-') continue;
            unsigned long end = hex_at(&s);
            while (*s == ' ') s++;
            while (*s && *s != ' ') s++;
            while (*s == ' ') s++;
            unsigned long off = hex_at(&s);
            const char *path = strchr(s, '/'), *base = path ? strrchr(path, '/') + 1 : "[anonymous]";
            if (!path && strchr(s, '[')) base = strchr(s, '[');
            for (int i = 0; i < n; i++) {
                unsigned long a = (unsigned long)addr[i];
                if (names[i][0] || a < start || a >= end) continue;
                int m = 0;
                while (base[m] && base[m] != ' ' && m < 47) { names[i][m] = base[m]; m++; }
                names[i][m] = 0;
                offs[i] = a - start + off;
            }
        }
    }
    if (fd >= 0) close(fd);
    for (int i = 0; i < n; i++) {
        put(o, i ? (i == 1 ? "\ncalled from " : ", ") : "at ");
        if (names[i][0]) { put(o, names[i]); put(o, "+"); put_hex(o, offs[i]); }
        else put_hex(o, (unsigned long)addr[i]);
    }
    put(o, "\n");
}

static void on_fault(int sig, siginfo_t *si, void *ctx)
{
    if (__atomic_exchange_n(&g_once, 1, __ATOMIC_SEQ_CST)) { for (;;) pause(); } /* another thread is being reported */
    static char text[4096];
    static void *frames[FRAMES], *list[FRAMES];
    Out o = {text, text + sizeof text};
    ucontext_t *uc = ctx;
    void *pc = NULL;
    long writing = -1;
#if defined(__x86_64__)
    pc = (void *)uc->uc_mcontext.gregs[REG_RIP];
    if (sig == SIGSEGV) writing = (uc->uc_mcontext.gregs[REG_ERR] & 2) ? 1 : 0;
#elif defined(__aarch64__)
    pc = (void *)uc->uc_mcontext.pc;
#else
    (void)uc;
#endif
    int n = backtrace(frames, FRAMES), from = 0, m = 0;
    for (int i = 0; i < n; i++) if (frames[i] == pc) from = i + 1; /* the calls before it are this handler's */
    if (pc) list[m++] = pc;
    for (int i = from; i < n && m < 9; i++) list[m++] = frames[i];

    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    long secs = (long)(now.tv_sec - g_start.tv_sec);
    put(&o, "signal "); put_dec(&o, sig);
    put(&o, "\ncode "); put_dec(&o, si->si_code);
    put(&o, "\naddress "); put_hex(&o, (unsigned long)si->si_addr);
    put(&o, "\nwriting "); put_dec(&o, writing);
    put(&o, "\n");
    where_all(&o, list, m);
    int fd = open(g_pending, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (fd >= 0) {
        ssize_t w = write(fd, text, (size_t)(o.p - text));
        (void)w;
        close(fd);
        /* The helper: livewall -crash <pid> <part> <seconds running> */
        static char pid_s[24], secs_s[24];
        Out a = {pid_s, pid_s + sizeof pid_s - 1}; put_dec(&a, (long)getpid()); *a.p = 0;
        Out b = {secs_s, secs_s + sizeof secs_s - 1}; put_dec(&b, secs); *b.p = 0;
        if (fork() == 0) {
            sigset_t none;
            sigemptyset(&none);
            sigprocmask(SIG_SETMASK, &none, NULL);
            char *const argv[] = {"livewall", "-crash", pid_s, g_role, secs_s, NULL};
            execv(g_exe, argv);
            _exit(127);
        }
    }
    /* Raised again with the system's own handling, so a core dump is made
       where the desktop keeps them. */
    signal(sig, SIG_DFL);
    raise(sig);
}

#ifdef LW_TEST
/* Test builds only (make CFLAGS+=-DLW_TEST): LW_TEST_CRASH=<part>:<av|stack>[:<seconds>]
   makes that part fault on purpose, as on Windows. Only once: the variable is
   cleared, so a restarted engine doesn't inherit it. */
#include <pthread.h>
#pragma GCC diagnostic ignored "-Winfinite-recursion" /* deeper() is meant to run out of stack */
#pragma GCC diagnostic ignored "-Warray-bounds"       /* and test_fault() to write to address 8 */
static int deeper(volatile char *up)
{
    volatile char pad[1024];
    pad[0] = up ? up[0] : 1;
    return deeper(pad) + pad[1];
}
static void *test_fault(void *arg)
{
    unsigned long a = (unsigned long)arg;
    /* The handler's stack is set per thread: the main thread has one (crash_watch), this one needs its own. */
    static char alt[64 * 1024];
    stack_t ss = {.ss_sp = alt, .ss_size = sizeof alt};
    sigaltstack(&ss, NULL);
    sleep((unsigned)(a >> 1));
    if (a & 1) return (void *)(long)deeper(NULL);
    *(volatile int *)8 = 1;
    return NULL;
}
static void test_crash(void)
{
    const char *v = getenv("LW_TEST_CRASH");
    size_t n = strlen(g_role);
    if (!v || strncmp(v, g_role, n) || v[n] != ':') return;
    bool stack = !strncmp(v + n + 1, "stack", 5);
    const char *p = strchr(v + n + 1, ':');
    unsigned long secs = p ? strtoul(p + 1, NULL, 10) : 3;
    unsetenv("LW_TEST_CRASH");
    pthread_t t;
    pthread_attr_t at;
    pthread_attr_init(&at);
    pthread_attr_setstacksize(&at, 256 * 1024);
    pthread_create(&t, &at, test_fault, (void *)(((secs ? secs : 3) << 1) | (stack ? 1 : 0)));
}
#endif

void crash_watch(const char *role)
{
    snprintf(g_role, sizeof g_role, "%s", role);
    clock_gettime(CLOCK_MONOTONIC, &g_start);
    ssize_t len = readlink("/proc/self/exe", g_exe, sizeof g_exe - 1);
    g_exe[len > 0 ? len : 0] = 0;
    if (len <= 0 || strstr(g_exe, " (deleted)")) strcpy(g_exe, "/proc/self/exe"); /* replaced while running */
    char dir[PATH_LEN];
    snprintf(dir, sizeof dir, "%s/crashes", config_dir());
    mkdir(dir, 0700);
    snprintf(g_pending, sizeof g_pending, "%s/.pending-%d", dir, (int)getpid());
    void *warm[2];
    backtrace(warm, 2); /* loads the unwinder now: loading it inside the handler isn't safe */
    stack_t ss = {.ss_sp = g_stack, .ss_size = sizeof g_stack};
    sigaltstack(&ss, NULL);
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_sigaction = on_fault;
    sa.sa_flags = SA_SIGINFO | SA_ONSTACK;
    sigemptyset(&sa.sa_mask);
    static const int sigs[] = {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT};
    for (size_t i = 0; i < sizeof sigs / sizeof *sigs; i++) sigaction(sigs[i], &sa, NULL);
#ifdef LW_TEST
    test_crash();
#endif
}

/* ---- the -crash helper --------------------------------------------------- */

static const struct { const char *role, *name; } kRoles[] = {
    {"engine", "the wallpaper"}, {"screen", "a screen's own wallpaper"}, {"lock", "the lock screen wallpaper"}};

static const char *role_name(const char *role)
{
    for (size_t i = 0; i < sizeof kRoles / sizeof *kRoles; i++) if (!strcmp(kRoles[i].role, role)) return kRoles[i].name;
    return role;
}

static const char *signal_name(int sig)
{
    switch (sig) {
    case SIGSEGV: return "SIGSEGV, a bad memory access";
    case SIGBUS: return "SIGBUS, a bad memory access";
    case SIGILL: return "SIGILL, an instruction the processor can't run";
    case SIGFPE: return "SIGFPE, a bad calculation";
    case SIGABRT: return "SIGABRT, stopped itself on a failed check";
    default: return "another signal";
    }
}

static int by_name(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }

/* Deletes all but the newest KEEP_REPORTS reports, and counts the engine's
   reports from the last hour. Names sort by time. */
static int tidy(const char *dir)
{
    static char names[64][64];
    char *order[64], path[PATH_LEN + 80];
    int n = 0, recent = 0;
    DIR *d = opendir(dir);
    time_t hour_ago = time(NULL) - 3600;
    for (struct dirent *e; d && (e = readdir(d)); ) {
        size_t len = strlen(e->d_name);
        if (strncmp(e->d_name, "crash-", 6) || len < 11 || len >= 64 || strcmp(e->d_name + len - 4, ".txt")) continue;
        struct stat st;
        snprintf(path, sizeof path, "%s/%s", dir, e->d_name);
        if (len >= 11 && !strcmp(e->d_name + len - 11, "-engine.txt") && !stat(path, &st) && st.st_mtime > hour_ago) recent++;
        if (n < 64) { snprintf(names[n], 64, "%s", e->d_name); order[n] = names[n]; n++; }
    }
    if (d) closedir(d);
    qsort(order, (size_t)n, sizeof *order, by_name);
    for (int i = 0; i < n - KEEP_REPORTS; i++) {
        snprintf(path, sizeof path, "%s/%s", dir, order[i]);
        unlink(path);
    }
    return recent;
}

static bool line_value(const char *text, const char *key, char *out, size_t cap)
{
    size_t k = strlen(key);
    for (const char *p = text; p && *p; p = strchr(p, '\n'), p = p ? p + 1 : NULL)
        if (!strncmp(p, key, k) && p[k] == ' ') {
            const char *e = strchr(p + k + 1, '\n');
            size_t n = e ? (size_t)(e - p - k - 1) : strlen(p + k + 1);
            if (n >= cap) n = cap - 1;
            memcpy(out, p + k + 1, n);
            out[n] = 0;
            return true;
        }
    return false;
}

static void notify(const char *title, const char *body)
{
    if (!on_path("notify-send")) return;
    pid_t pid = fork();
    if (pid == 0) {
        int null = open("/dev/null", O_WRONLY);
        if (null >= 0) { dup2(null, 1); dup2(null, 2); close(null); }
        execlp("notify-send", "notify-send", "-a", "livewall", title, body, (char *)NULL);
        _exit(127);
    }
    int st;
    if (pid > 0) waitpid(pid, &st, 0);
}

int crash_run(int argc, char **argv)
{
    if (argc < 5) return 1;
    pid_t pid = (pid_t)atoi(argv[2]);
    const char *role = argv[3];
    long secs = atol(argv[4]);
    char dir[PATH_LEN], path[PATH_LEN + 80], stat_path[64];
    snprintf(dir, sizeof dir, "%s/crashes", config_dir());

    /* Wait (up to 10 s) for the stopped process to end, so a new engine can
       take its place. */
    snprintf(stat_path, sizeof stat_path, "/proc/%d/stat", (int)pid);
    for (int i = 0; i < 100; i++) {
        char buf[256] = {0};
        int fd = open(stat_path, O_RDONLY);
        if (fd < 0) break;
        ssize_t r = read(fd, buf, sizeof buf - 1);
        close(fd);
        const char *s = r > 0 ? strrchr(buf, ')') : NULL;
        if (!s || s[2] == 'Z' || s[2] == 'X') break;
        usleep(100 * 1000);
    }

    /* What the handler wrote down. */
    static char raw[4096], text[4096];
    snprintf(path, sizeof path, "%s/.pending-%d", dir, (int)pid);
    int fd = open(path, O_RDONLY);
    ssize_t r = fd >= 0 ? read(fd, raw, sizeof raw - 1) : 0;
    if (fd >= 0) close(fd);
    raw[r > 0 ? r : 0] = 0;
    unlink(path);
    char v[512], at[256] = "", from[512] = "";
    int sig = line_value(raw, "signal", v, sizeof v) ? atoi(v) : 0;
    long writing = line_value(raw, "writing", v, sizeof v) ? atol(v) : -1;
    char address[32] = "";
    line_value(raw, "address", address, sizeof address);
    line_value(raw, "at", at, sizeof at);
    line_value(raw, "called from", from, sizeof from);

    /* The report: plain facts, no names of files or folders. */
    time_t t = time(NULL);
    struct tm lt;
    localtime_r(&t, &lt);
    char name[64], when[32], ago[48], problem[160];
    strftime(name, sizeof name, "crash-%Y%m%d-%H%M%S-", &lt);
    snprintf(name + strlen(name), sizeof name - strlen(name), "%s", role);
    strftime(when, sizeof when, "%Y-%m-%d %H:%M", &lt);
    if (secs < 120) snprintf(ago, sizeof ago, "%ld seconds", secs);
    else if (secs < 2 * 3600) snprintf(ago, sizeof ago, "%ld minutes", secs / 60);
    else snprintf(ago, sizeof ago, "%ld hours", secs / 3600);
    snprintf(problem, sizeof problem, "%s", sig ? signal_name(sig) : "unknown (the stopped part left no details)");
    if ((sig == SIGSEGV || sig == SIGBUS) && address[0])
        snprintf(problem + strlen(problem), sizeof problem - strlen(problem), " %s address %s",
                 writing == 1 ? "writing" : writing == 0 ? "reading" : "at", address);
    struct utsname u;
    if (uname(&u)) strcpy(u.release, "?"), strcpy(u.machine, "?");
    const char *desk = getenv("XDG_CURRENT_DESKTOP"), *wl = getenv("WAYLAND_DISPLAY");
    int n = snprintf(text, sizeof text,
                     "livewall %s stopped unexpectedly.\n"
                     "When: %s, after running for %s\n"
                     "Part: %s\n"
                     "Problem: %s\n"
                     "Where: %s\n",
                     LW_VERSION, when, ago, role_name(role), problem, at[0] ? at : "unknown");
    if (from[0] && n > 0 && n < (int)sizeof text) n += snprintf(text + n, sizeof text - (size_t)n, "Called from: %s\n", from);
    if (n > 0 && n < (int)sizeof text)
        snprintf(text + n, sizeof text - (size_t)n, "Linux: %s %s, %s on %s\n", u.release, u.machine,
                 desk && *desk ? desk : "unknown desktop", wl && *wl ? "Wayland" : "X11");
    snprintf(path, sizeof path, "%s/%s.txt", dir, name);
    FILE *f = fopen(path, "w");
    if (f) { fputs(text, f); fclose(f); }

    int recent = tidy(dir);
    bool engine = !strcmp(role, "engine");
    bool restart = engine && secs >= RESTART_AFTER_S && recent <= RESTARTS_PER_HOUR;
    const char *why = !engine ? "" : restart ? "; starting it again"
                    : secs < RESTART_AFTER_S ? "; not starting it again: it had only just started"
                                             : "; not starting it again: it stopped too often this hour";
    lw_log("%s stopped unexpectedly (%s)%s", role_name(role), name, why);

    /* A screen's own copy is started again by the engine (ARCHITECTURE.md "A wallpaper per screen"). */
    char body[256];
    snprintf(body, sizeof body, "%sTo tell us about it: livewall -report",
             !strcmp(role, "screen") || restart ? "It has started again. " : engine ? "Start it again with: livewall. " : "");
    notify("livewall stopped unexpectedly", body);

    if (restart) {
        /* This helper becomes the new engine. By its own path, so ps and pkill see "livewall". */
        char self[PATH_LEN];
        ssize_t len = readlink("/proc/self/exe", self, sizeof self - 1);
        self[len > 0 ? len : 0] = 0;
        execl(len > 0 && !strstr(self, " (deleted)") ? self : "/proc/self/exe", "livewall", (char *)NULL);
        return 1;
    }
    return 0;
}

/* ---- livewall -report [open] -------------------------------------------- */

static void url_add(char *url, size_t cap, const char *text)
{
    size_t at = strlen(url);
    for (const unsigned char *p = (const unsigned char *)text; *p && at + 4 < cap; p++) {
        if ((*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z') || (*p >= '0' && *p <= '9') || strchr("-_.~", *p)) url[at++] = (char)*p;
        else { url[at++] = '%'; url[at++] = "0123456789ABCDEF"[*p >> 4]; url[at++] = "0123456789ABCDEF"[*p & 15]; }
    }
    url[at] = 0;
}

int crash_report(bool open_page)
{
    char dir[PATH_LEN], path[PATH_LEN + 80], newest[64] = "";
    snprintf(dir, sizeof dir, "%s/crashes", config_dir());
    DIR *d = opendir(dir);
    for (struct dirent *e; d && (e = readdir(d)); ) {
        size_t len = strlen(e->d_name);
        if (!strncmp(e->d_name, "crash-", 6) && len < sizeof newest && len > 4 && !strcmp(e->d_name + len - 4, ".txt") &&
            strcmp(e->d_name, newest) > 0)
            snprintf(newest, sizeof newest, "%s", e->d_name);
    }
    if (d) closedir(d);
    if (!newest[0]) { puts("livewall hasn't stopped unexpectedly: there is no report."); return 0; }
    static char rep[4096], title[160], url[8192];
    snprintf(path, sizeof path, "%s/%s", dir, newest);
    FILE *f = fopen(path, "r");
    size_t n = f ? fread(rep, 1, sizeof rep - 1, f) : 0;
    if (f) fclose(f);
    rep[n] = 0;
    if (!open_page) {
        printf("%s\n%s\nTo send it: livewall -report open\n"
               "(opens a GitHub page with it filled in; nothing is sent until you press Submit there)\n", path, rep);
        return 0;
    }
    char where[128];
    snprintf(title, sizeof title, "livewall stopped unexpectedly");
    if (line_value(rep, "Where:", where, sizeof where)) snprintf(title + strlen(title), sizeof title - strlen(title), " at %s", where);
    snprintf(url, sizeof url, "%s?title=", ISSUE_PAGE);
    url_add(url, sizeof url, title);
    strncat(url, "&body=", sizeof url - strlen(url) - 1);
    url_add(url, sizeof url, "```\n");
    url_add(url, sizeof url, rep);
    url_add(url, sizeof url, "```\n\nWhat were you doing when it stopped? (you can leave this out)\n\n");
    if (getenv("LW_TEST_REPORT")) { puts(url); return 0; } /* tests read the address instead of opening a browser */
    execlp("xdg-open", "xdg-open", url, (char *)NULL);
    fprintf(stderr, "livewall: couldn't open the page (xdg-open is missing). The report is in %s\n", path);
    return 1;
}
