/* ctl.c - the running engine as the commands and the Settings window see it:
 * its process, what it is doing, and starting it with the desktop. */
#include "lw.h"
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

/* The lock file: held by the engine while it runs. Line 1: its process id,
   line 2: its state (a word of kStates), line 3: engine_rate(). */
static void pid_path(char *out, size_t n)
{
    const char *rt = getenv("XDG_RUNTIME_DIR");
    snprintf(out, n, "%s/livewall.pid", rt && *rt ? rt : config_dir());
}

static const char *const kStates[] = {"off", "starting", "running", "paused", "covered", "battery", "app", "error"};
static int lock_fd = -1;

const char *engine_state_text(EngineState s)
{
    static const char *const t[] = {"Not running", "Starting", "Running", "Paused", "Paused while covered", "Paused on battery",
                                    "Paused for an app", "Can't play this file"};
    return t[s];
}

pid_t engine_pid(EngineState *state)
{
    char path[PATH_LEN + 16], buf[64] = {0};
    pid_path(path, sizeof path);
    if (state) *state = ENGINE_OFF;
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return 0;
    if (flock(fd, LOCK_SH | LOCK_NB) == 0) { close(fd); return 0; } /* nobody holds it: left over */
    pid_t pid = read(fd, buf, sizeof buf - 1) > 0 ? (pid_t)atoi(buf) : 0;
    close(fd);
    if (pid > 0 && state) {
        char *word = strchr(buf, '\n');
        *state = ENGINE_STARTING;
        if (word) word[1 + strcspn(word + 1, "\n")] = 0;
        for (int i = 0; word && i < (int)(sizeof kStates / sizeof *kStates); i++)
            if (!strcmp(word + 1, kStates[i])) *state = (EngineState)i;
    }
    return pid > 0 ? pid : 0;
}

bool engine_lock(void)
{
    char path[PATH_LEN + 16];
    pid_path(path, sizeof path);
    lock_fd = open(path, O_RDWR | O_CREAT | O_CLOEXEC, 0644);
    /* Someone asking (engine_pid) holds it for an instant: try again. */
    for (int i = 0; lock_fd >= 0 && flock(lock_fd, LOCK_EX | LOCK_NB) != 0; i++) {
        if (i == 5) return false;
        usleep(2000);
    }
    engine_say(ENGINE_STARTING);
    return lock_fd >= 0;
}

static char rate[40], rate_said[40]; /* line 3: frames a second, and the size they are drawn at */

void engine_say(EngineState state)
{
    static EngineState said = ENGINE_OFF;
    char buf[64];
    if (lock_fd < 0 || (state == said && !strcmp(rate, rate_said))) return;
    said = state;
    snprintf(rate_said, sizeof rate_said, "%s", rate);
    int n = snprintf(buf, sizeof buf, "%d\n%s\n%s\n", (int)getpid(), kStates[state], rate);
    if (pwrite(lock_fd, buf, (size_t)n, 0) == n && ftruncate(lock_fd, n) != 0) said = ENGINE_OFF; /* say it again next time */
}

void engine_rate_say(int fps, int w, int h) { snprintf(rate, sizeof rate, "%d %d %d", fps, w, h); }

bool engine_rate(int *fps, int *w, int *h)
{
    char path[PATH_LEN + 16], buf[96] = {0}, *line = buf;
    pid_t pid = engine_pid(NULL);
    *fps = *w = *h = 0;
    if (pid <= 0) return false;
    kill(pid, SIGURG); /* ignored by an engine that doesn't know it */
    pid_path(path, sizeof path);
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    ssize_t n = fd < 0 ? 0 : read(fd, buf, sizeof buf - 1);
    if (fd >= 0) close(fd);
    for (int i = 0; i < 2 && line && n > 0; i++) if ((line = strchr(line, '\n'))) line++;
    return n > 0 && line && sscanf(line, "%d %d %d", fps, w, h) == 3 && *fps > 0;
}

void engine_signal(int sig)
{
    pid_t pid = engine_pid(NULL);
    if (pid > 0) kill(pid, sig);
}

/* Beside this program, where it comes in the download; else its bare name,
   for PATH to find. */
const char *sibling(const char *name)
{
    static char path[PATH_LEN + 32];
    snprintf(path, sizeof path, "%s", self_exe());
    char *slash = strrchr(path, '/');
    if (slash) snprintf(slash + 1, sizeof path - (size_t)(slash + 1 - path), "%s", name);
    if (!slash || access(path, X_OK)) snprintf(path, sizeof path, "%s", name);
    return path;
}

/* XDG autostart: works on KDE, XFCE, Cinnamon, MATE… */
void set_autostart(bool on)
{
    char dir[PATH_LEN], path[PATH_LEN + 32];
    if (!user_dir("XDG_CONFIG_HOME", ".config", "autostart", dir, sizeof dir)) return;
    snprintf(path, sizeof path, "%s/livewall.desktop", dir);
    if (!on) { unlink(path); return; }
    FILE *f = fopen(path, "w");
    if (!f) return;
    fprintf(f, "[Desktop Entry]\nType=Application\nName=livewall\nComment=Live wallpaper\n"
               "Exec=\"%s\" -startup\nTerminal=false\nNoDisplay=true\nX-GNOME-Autostart-enabled=true\n", sibling("livewall"));
    fclose(f);
}

bool run_capture(char *const argv[], char *out, size_t cap, size_t *len)
{
    int p[2], st = 0;
    if (len) *len = 0;
    out[0] = 0;
    if (pipe2(p, O_CLOEXEC) < 0) return false;
    pid_t pid = fork();
    if (pid == 0) {
        dup2(p[1], 1);
        int null = open("/dev/null", O_RDWR);
        if (null >= 0) { dup2(null, 0); dup2(null, 2); }
        execvp(argv[0], argv);
        _exit(127);
    }
    close(p[1]);
    size_t got = 0;
    for (ssize_t r; pid > 0 && got < cap - 1 && (r = read(p[0], out + got, cap - 1 - got)) != 0; ) {
        if (r < 0 && errno != EINTR) break;
        if (r > 0) got += (size_t)r;
    }
    close(p[0]); /* more than fits: the program can't write the rest and fails */
    if (pid > 0) while (waitpid(pid, &st, 0) < 0 && errno == EINTR) {}
    out[got] = 0;
    if (len) *len = got;
    return pid > 0 && WIFEXITED(st) && WEXITSTATUS(st) == 0;
}
