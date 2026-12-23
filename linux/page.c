/* page.c - web page and scene wallpapers, the engine's side: starts
 * livewall-web (web.c), talks to it over a socket, and starts it again if it
 * stops. When the wallpaper changes, the page before stays on the screens
 * until the new wallpaper has drawn, so there is no black gap. */
#include "lw.h"
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define HELPER "livewall-web"
#define HELPER_FD 3
#define STOP_WAIT_MS 1000 /* for a helper to end by itself */

typedef struct { int sock; pid_t pid; bool reaped; int st; } Helper; /* reaped: it has ended, with status st */

static struct {
    Helper now, old;
    char path[PATH_LEN], screens[SCREEN_MAX * (SCREEN_ID + 1) + 16];
    bool paused;
    double starts[3];    /* the last three starts: at most 3 a minute */
} S = {.now = {.sock = -1}, .old = {.sock = -1}};

static double now_s(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec * 1e-9;
}

/* Runs the helper with these arguments; sock (or -1) becomes its HELPER_FD. */
static pid_t start(int sock, char *const argv[])
{
    const char *exe = sibling(HELPER);
    pid_t pid = fork();
    if (pid) return pid;
    if (sock >= 0) {
        int s = fcntl(sock, F_DUPFD, 10); /* dup2 onto itself would keep close-on-exec */
        dup2(s, HELPER_FD);
        syscall(SYS_close_range, HELPER_FD + 1, ~0U, 0);
    }
    sigset_t none;
    sigemptyset(&none);
    sigprocmask(SIG_SETMASK, &none, NULL);
    execvp(exe, argv);
    _exit(PAGE_EXIT_NO_WEBKIT);
}

static void say(const char *line)
{
    if (S.now.sock >= 0) while (send(S.now.sock, line, strlen(line), MSG_NOSIGNAL | MSG_DONTWAIT) < 0 && errno == EINTR) {}
}

/* Waits a moment for it to end by itself. */
static bool ended(Helper *h)
{
    for (int i = 0; i < STOP_WAIT_MS / 10 && !h->reaped; i++) {
        h->reaped = waitpid(h->pid, &h->st, WNOHANG) == h->pid;
        if (!h->reaped) usleep(10000);
    }
    return h->reaped;
}

/* The engine collects its children in one place (copies_sync) and may be first. */
void page_reaped(pid_t pid, int st)
{
    Helper *h = pid == S.now.pid ? &S.now : pid == S.old.pid ? &S.old : NULL;
    if (h) { h->reaped = true; h->st = st; }
}

static void end(Helper *h)
{
    if (h->sock >= 0) close(h->sock); /* it ends when its socket closes */
    h->sock = -1;
    if (h->pid > 0 && !ended(h)) {
        kill(h->pid, SIGKILL);
        waitpid(h->pid, NULL, 0);
    }
    *h = (Helper){.sock = -1};
}

static bool launch(void)
{
    int sv[2];
    double now = now_s();
    if (S.starts[0] && now - S.starts[0] < 60) {
        lw_log("the page stopped three times in a minute; not starting it again");
        return false;
    }
    if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, sv) != 0) return false;
    char *argv[] = {HELPER, "-show", S.path, NULL};
    pid_t pid = start(sv[1], argv);
    close(sv[1]);
    if (pid < 0) { close(sv[0]); return false; }
    S.now = (Helper){.sock = sv[0], .pid = pid};
    memmove(S.starts, S.starts + 1, 2 * sizeof S.starts[0]);
    S.starts[2] = now;
    say(S.screens[0] ? S.screens : "screens *");
    if (S.paused) say("pause 1");
    return true;
}

bool page_open(const char *path)
{
    page_leave();
    snprintf(S.path, sizeof S.path, "%s", path);
    memset(S.starts, 0, sizeof S.starts); /* chosen anew: a fresh count */
    return launch();
}

void page_leave(void)
{
    if (!page_running()) return;
    end(&S.old); /* changed again before the last change was done */
    S.old = S.now;
    S.now = (Helper){.sock = -1};
}

void page_drop_old(void) { end(&S.old); }
bool page_running(void) { return S.now.pid > 0; }
bool page_old(void) { return S.old.pid > 0; }
int page_fd(void) { return S.now.sock; }

PageEvent page_service(void)
{
    char buf[64];
    ssize_t n = recv(S.now.sock, buf, sizeof buf - 1, MSG_DONTWAIT);
    if (n > 0) {
        buf[n] = 0;
        return !strcmp(buf, "shown") ? PAGE_SHOWN : PAGE_NOTHING;
    }
    if (n < 0 && (errno == EAGAIN || errno == EINTR)) return PAGE_NOTHING;
    /* It closed its end: it stopped, by itself or not. */
    bool gone = ended(&S.now);
    int st = S.now.st;
    end(&S.now);
    if (gone && WIFEXITED(st) && WEXITSTATUS(st) == PAGE_EXIT_NO_WEBKIT) {
        char why[256];
        lw_log("can't show the page: %s", page_usable(why, sizeof why) ? "its helper didn't start" : why);
        return PAGE_ENDED;
    }
    lw_log("the page's helper stopped (%s %d); starting it again",
           gone && WIFSIGNALED(st) ? "signal" : "exit code",
           !gone ? -1 : WIFSIGNALED(st) ? WTERMSIG(st) : WEXITSTATUS(st));
    return launch() ? PAGE_NOTHING : PAGE_ENDED;
}

void page_pause(bool pause)
{
    if (pause == S.paused) return;
    S.paused = pause;
    say(pause ? "pause 1" : "pause 0");
}

void page_reload(void) { say("reload"); }

void page_screens(char ids[][SCREEN_ID], int n)
{
    char line[sizeof S.screens] = "screens";
    for (int i = 0; i < n; i++) { strcat(line, " "); strcat(line, ids[i]); }
    if (!strcmp(line, S.screens)) return;
    memcpy(S.screens, line, sizeof line);
    say(S.screens);
}

void page_close(void)
{
    end(&S.now);
    end(&S.old);
}

/* ---- for the commands ----------------------------------------------------- */

static int run(char *const argv[])
{
    int st = 0;
    pid_t pid = start(-1, argv);
    if (pid < 0 || waitpid(pid, &st, 0) != pid || !WIFEXITED(st)) return PAGE_EXIT_FAILED;
    return WEXITSTATUS(st);
}

bool page_usable(char *why, size_t cap)
{
    char *argv[] = {HELPER, "-check", NULL};
    bool here = strchr(sibling(HELPER), '/') || on_path(HELPER);
    if (here && !run(argv)) return true;
    snprintf(why, cap, "%s", here ? "web pages and scenes need WebKitGTK 4.1 and gtk-layer-shell. Install them:\n"
                                    "  Ubuntu, Debian, Mint:  sudo apt install libwebkit2gtk-4.1-0 libgtk-layer-shell0\n"
                                    "  Fedora:                sudo dnf install webkit2gtk4.1 gtk-layer-shell\n"
                                    "  Arch:                  sudo pacman -S webkit2gtk-4.1 gtk-layer-shell"
                                  : "web pages and scenes need livewall-web, which comes in the same download as livewall. "
                                    "Keep the two files in one folder");
    return false;
}

int page_snapshot(const char *path, const char *out, double at, int w, int h)
{
    char t[32], size[32];
    snprintf(t, sizeof t, "%.3f", at);
    snprintf(size, sizeof size, "%dx%d", w, h);
    char *argv[] = {HELPER, "-snapshot", (char *)path, (char *)out, t, size, NULL};
    return run(argv);
}
