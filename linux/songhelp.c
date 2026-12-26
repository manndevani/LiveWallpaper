/* songhelp.c - livewall-playing: tells the engine what another app plays, for
 * the scene player in C (scene.c starts it, only while a scene shows the song
 * and [scene] media is on). A program of its own because reading the players
 * (playing.c) needs GLib, which the engine doesn't load.
 *
 * It ends when the engine closes its socket. */
#include "playing.h"
#include "helper.h"
#include <errno.h>
#include <gio/gio.h>
#include <glib-unix.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <unistd.h>

static void say(DecMsg *m, int fd)
{
    char ctl[CMSG_SPACE(sizeof(int))] = {0};
    struct iovec io = {m, sizeof *m};
    struct msghdr h = {.msg_iov = &io, .msg_iovlen = 1};
    if (fd >= 0) {
        h.msg_control = ctl;
        h.msg_controllen = sizeof ctl;
        struct cmsghdr *c = CMSG_FIRSTHDR(&h);
        c->cmsg_level = SOL_SOCKET;
        c->cmsg_type = SCM_RIGHTS;
        c->cmsg_len = CMSG_LEN(sizeof(int));
        memcpy(CMSG_DATA(c), &fd, sizeof(int));
    }
    while (sendmsg(HELPER_SOCK, &h, MSG_NOSIGNAL) < 0 && errno == EINTR) {}
}

void lw_log(const char *fmt, ...)
{
    DecMsg m = {.type = DEC_LOG};
    va_list a;
    va_start(a, fmt);
    vsnprintf(m.text, sizeof m.text, fmt, a);
    va_end(a);
    say(&m, -1);
}

/* News goes as a file in memory: the engine only passes it on. */
static void give(int kind, const void *p, size_t n)
{
    DecMsg m = {.type = SCN_SONG, .value = kind};
    int fd = n ? memfd_create("livewall-song", MFD_CLOEXEC) : -1;
    size_t at = 0;
    ssize_t r;
    while (fd >= 0 && at < n && (r = write(fd, (const char *)p + at, n - at)) > 0) at += (size_t)r;
    if (fd < 0 || at == n) say(&m, fd);
    if (fd >= 0) close(fd);
}

static void send_text(int kind, const char *json) { give(kind, json, strlen(json)); }
static void send_cover(const unsigned char *file, size_t n) { give(NOW_COVER, file, n); }

static gboolean gone(gint fd, GIOCondition c, gpointer loop) { (void)fd; (void)c; g_main_loop_quit(loop); return G_SOURCE_REMOVE; }

int main(int argc, char **argv)
{
    if (argc < 2 || strcmp(argv[1], LW_VERSION)) return 2; /* not started by the livewall it came with */
    GMainLoop *loop = g_main_loop_new(NULL, FALSE);
    playing_keep_bus();
    g_unix_fd_add(HELPER_SOCK, G_IO_IN | G_IO_HUP | G_IO_ERR, gone, loop);
    playing_start(send_text, send_cover);
    g_main_loop_run(loop);
    return 0;
}
