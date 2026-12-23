/* apps.c - Pause for apps: which program owns the window in front.
 *
 * Windows asks GetForegroundWindow. Linux has no one way:
 *   - X11: _NET_ACTIVE_WINDOW and its _NET_WM_PID (x11.c, Backend.focused_pid).
 *   - Hyprland: "j/activewindow" on its command socket gives the pid.
 *   - Sway (and i3-compatible IPC): GET_TREE, the node with "focused": true.
 *   - KDE Plasma: our script in KWin says it (kwin.c).
 *   - Other Wayland desktops (river, niri…) don't tell other
 *     programs which window is in front; there the list does nothing, and
 *     the log says so once.
 * Asked only while the list isn't empty, on the engine's 500 ms poll. */
#include "lw.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/time.h>

#define ANSWER_MAX (4 << 20) /* a very busy Sway tree is a few hundred KB */

static int connect_to(const char *path)
{
    struct sockaddr_un a = {.sun_family = AF_UNIX};
    if (strlen(path) >= sizeof a.sun_path) return -1;
    strcpy(a.sun_path, path);
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return -1;
    struct timeval tv = {0, 300000}; /* never hold up the engine for long */
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
    if (connect(fd, (struct sockaddr *)&a, sizeof a) < 0) { close(fd); return -1; }
    return fd;
}

static bool read_all(int fd, char *buf, size_t n)
{
    size_t got = 0;
    while (got < n) {
        ssize_t r = read(fd, buf + got, n - got);
        if (r <= 0) return false;
        got += (size_t)r;
    }
    return true;
}

/* A small JSON walk: the "pid" of the object that also has "focused": true
   (want_focused) or of the outermost object. Strings and nesting are
   followed properly; nothing is allocated. */
static int pid_in_json(const char *s, size_t n, bool want_focused)
{
    enum { DEPTH = 256 };
    int pid[DEPTH], depth = 0;
    bool focused[DEPTH];
    char key[16] = "";
    bool in_key = false;
    for (size_t i = 0; i < n; i++) {
        char ch = s[i];
        if (ch == '"') { /* a string: a key if a ':' follows */
            size_t st = ++i;
            while (i < n && s[i] != '"') i += s[i] == '\\' ? 2 : 1;
            size_t len = i - st, j = i + 1;
            while (j < n && (s[j] == ' ' || s[j] == '\n' || s[j] == '\t' || s[j] == '\r')) j++;
            in_key = j < n && s[j] == ':';
            if (in_key) snprintf(key, sizeof key, "%.*s", (int)(len < sizeof key ? len : sizeof key - 1), s + st);
            continue;
        }
        if (ch == '{') {
            if (depth < DEPTH) { pid[depth] = 0; focused[depth] = false; }
            depth++;
        } else if (ch == '}') {
            depth--;
            if (depth >= 0 && depth < DEPTH) {
                if (!want_focused && depth == 0) return pid[0];
                if (want_focused && focused[depth] && pid[depth] > 0) return pid[depth];
            }
        } else if (ch == ':' && depth > 0 && depth <= DEPTH && in_key) {
            const char *v = s + i + 1;
            while (*v == ' ') v++;
            if (!strcmp(key, "pid")) pid[depth - 1] = atoi(v);
            else if (!strcmp(key, "focused")) focused[depth - 1] = !strncmp(v, "true", 4);
            in_key = false;
        }
    }
    return 0;
}

static int hyprland_pid(void)
{
    const char *sig = getenv("HYPRLAND_INSTANCE_SIGNATURE"), *rt = getenv("XDG_RUNTIME_DIR");
    if (!sig || !*sig) return -1;
    char path[PATH_LEN];
    int fd = -1;
    if (rt && *rt) { snprintf(path, sizeof path, "%s/hypr/%s/.socket.sock", rt, sig); fd = connect_to(path); }
    if (fd < 0) { snprintf(path, sizeof path, "/tmp/hypr/%s/.socket.sock", sig); fd = connect_to(path); } /* before 0.40 */
    if (fd < 0) return 0;
    static char buf[64 << 10];
    size_t got = 0;
    if (write(fd, "j/activewindow", 14) == 14)
        for (ssize_t r; got < sizeof buf - 1 && (r = read(fd, buf + got, sizeof buf - 1 - got)) > 0; ) got += (size_t)r;
    close(fd);
    return pid_in_json(buf, got, false);
}

static int sway_pid(void)
{
    const char *sock = getenv("SWAYSOCK");
    if (!sock || !*sock) sock = getenv("I3SOCK");
    if (!sock || !*sock) return -1;
    int fd = connect_to(sock);
    if (fd < 0) return 0;
    /* i3-ipc: magic, payload length, message type (4 = GET_TREE), little-endian. */
    char head[14] = "i3-ipc";
    uint32_t len = 0, type = 4;
    memcpy(head + 6, &len, 4);
    memcpy(head + 10, &type, 4);
    int pid = 0;
    if (write(fd, head, 14) == 14 && read_all(fd, head, 14) && !memcmp(head, "i3-ipc", 6)) {
        memcpy(&len, head + 6, 4);
        char *body = len && len < ANSWER_MAX ? malloc(len) : NULL;
        if (body && read_all(fd, body, len)) pid = pid_in_json(body, len, true);
        free(body);
    }
    close(fd);
    return pid;
}

/* The program's file name: what the user types in the list ("blender"). */
static bool program_name(int pid, char *out, size_t n)
{
    char p[64], exe[PATH_LEN];
    snprintf(p, sizeof p, "/proc/%d/exe", pid);
    ssize_t len = readlink(p, exe, sizeof exe - 1);
    if (len > 0) {
        exe[len] = 0;
        char *del = strstr(exe, " (deleted)"); /* updated while running */
        if (del && !del[10]) *del = 0;
        const char *b = strrchr(exe, '/');
        snprintf(out, n, "%s", b ? b + 1 : exe);
        return true;
    }
    snprintf(p, sizeof p, "/proc/%d/comm", pid); /* another user's program: the short name */
    FILE *f = fopen(p, "r");
    if (!f) return false;
    bool ok = fgets(out, (int)n, f) != NULL;
    fclose(f);
    out[strcspn(out, "\n")] = 0;
    return ok && *out;
}

/* "blender", "Blender" and "blender.exe" (a list copied from Windows) all match. */
static bool same_program(const char *listed, const char *name)
{
    size_t a = strlen(listed);
    if (!strcasecmp(listed, name)) return true;
    return a > 4 && !strcasecmp(listed + a - 4, ".exe") && strlen(name) == a - 4 && !strncasecmp(listed, name, a - 4);
}

int app_in_front(const Config *c, const Backend *b)
{
    static int last_pid = -1, last_hit = -1;
    static bool told;
    if (!c->app_count) return -1;
    int pid = b->focused_pid ? b->focused_pid() : -1;
    if (pid < 0) pid = hyprland_pid();
    if (pid < 0) pid = sway_pid();
    if (pid < 0) pid = kwin_pid();
    if (pid < 0) {
        if (!told) lw_log("Pause for apps: this desktop doesn't tell which window is in front (works on X11, Sway, Hyprland and KDE Plasma)");
        told = true;
        return -1;
    }
    /* The name is looked up only when the window in front or the list changes. */
    unsigned sig = (unsigned)c->app_count;
    for (int i = 0; i < c->app_count; i++)
        for (const char *s = c->app[i]; *s; s++) sig = sig * 31u + (unsigned char)*s;
    static unsigned last_sig;
    if (pid == last_pid && sig == last_sig) return last_hit;
    last_pid = pid;
    last_sig = sig;
    last_hit = -1;
    char name[PATH_LEN];
    if (pid > 0 && program_name(pid, name, sizeof name))
        for (int i = 0; i < c->app_count; i++)
            if (same_program(c->app[i], name)) { last_hit = i; break; }
    return last_hit;
}
