/* kwin.c - what covers the desktop, and which window is in front, on KDE
 * Plasma's Wayland session.
 *
 * Other compositors stop answering our frame callbacks while the desktop is
 * hidden; KWin answers them always. It tells other programs nothing about
 * windows, except through a script of theirs: we load a small one over D-Bus,
 * and it calls us when the answer changes. Nothing is asked in between.
 * The script only reads. It is taken out of KWin again when livewall ends; one
 * left by a crash is replaced at the next start (it has the same name).
 *
 * As on X11, a maximized window counts as covering, though the panel stays. */
#include "bus.h"
#include "lw.h"
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define KWIN "org.kde.KWin"
#define SCRIPTING_PATH "/Scripting"
#define SCRIPTING "org.kde.kwin.Scripting"
#define OUR_PATH "/livewall"
#define OUR_IFACE "livewall.Windows"
#define TRIES 5 /* the old script goes only after KWin's next round of events */

/* %s: our address on the bus. Says "<process in front>\n<covered screen>\n…". */
static const char kScript[] =
    "var last;\n"
    "function on(list, now) { return !list || !list.length || !now || list.some(function (x) { return x === now || (x.id && x.id === now.id); }); }\n"
    "function tell(gone) {\n"
    "  var front = workspace.activeWindow, hidden = {};\n"
    "  workspace.windowList().forEach(function (w) {\n"
    "    if (w !== gone && !w.deleted && !w.desktopWindow && (w.fullScreen || w.maximizeMode === 3) && !w.minimized && !w.hidden && w.opacity >= 1 &&\n"
    "        w.output && on(w.desktops, workspace.currentDesktop) && on(w.activities, workspace.currentActivity)) hidden[w.output.name] = 1;\n"
    "  });\n"
    /* The desktop itself is in front of a window that hides it: "Show Desktop". */
    "  if (front && front.desktopWindow && front.output && hidden[front.output.name]) hidden = {};\n"
    "  var now = [front && front !== gone ? front.pid : 0].concat(Object.keys(hidden)).join('\\n');\n"
    "  if (now !== last) callDBus('%s', '" OUR_PATH "', '" OUR_IFACE "', 'Changed', last = now);\n"
    "}\n"
    "function again() { tell(null); }\n"
    "function hear(o, names) { names.forEach(function (n) { if (o[n]) o[n].connect(again); }); }\n"
    "function watch(w) { hear(w, ['fullScreenChanged', 'maximizedChanged', 'minimizedChanged', 'hiddenChanged', 'opacityChanged', 'desktopsChanged', 'activitiesChanged', 'outputChanged']); }\n"
    "workspace.windowList().forEach(watch);\n"
    "workspace.windowAdded.connect(function (w) { watch(w); again(); });\n"
    "workspace.windowRemoved.connect(tell);\n"
    "hear(workspace, ['windowActivated', 'currentDesktopChanged', 'currentActivityChanged', 'screensChanged']);\n"
    "again();\n";

static struct {
    DBusConnection *bus;
    char name[SCREEN_ID + 16]; /* the script's, in KWin */
    char file[PATH_LEN];
    dbus_uint32_t asked;       /* the call whose answer says whether it was loaded */
    int tries;
    bool heard;
    int pid;
    char hidden[1024];         /* "\nDP-1\nDP-2\n" */
} K;

static void ask(const char *method, const char *a, const char *b, bool answer)
{
    DBusMessage *m = p_dbus_message_new_method_call(KWIN, SCRIPTING_PATH, SCRIPTING, method);
    if (!m) return;
    DBusMessageIter it;
    p_dbus_message_set_auto_start(m, FALSE);
    p_dbus_message_set_no_reply(m, !answer);
    p_dbus_message_iter_init_append(m, &it);
    if (a) p_dbus_message_iter_append_basic(&it, DBUS_TYPE_STRING, &a);
    if (b) p_dbus_message_iter_append_basic(&it, DBUS_TYPE_STRING, &b);
    p_dbus_connection_send(K.bus, m, answer ? &K.asked : NULL);
    p_dbus_message_unref(m);
}

static void load(void)
{
    ask("unloadScript", K.name, NULL, false);
    ask("loadScript", K.file, K.name, true);
}

void kwin_open(const char *screen)
{
    const char *why, *run = getenv("XDG_RUNTIME_DIR");
    if (!run || !*run || !(K.bus = bus_open(&why))) return;
    snprintf(K.name, sizeof K.name, "livewall%s%s", *screen ? "-" : "", screen);
    snprintf(K.file, sizeof K.file, "%s/livewall-kwin-%d.js", run, (int)getpid());
    int fd = open(K.file, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    FILE *f = fd >= 0 ? fdopen(fd, "w") : NULL;
    bool ok = f && fprintf(f, kScript, p_dbus_bus_get_unique_name(K.bus)) > 0;
    if (f && fclose(f)) ok = false;
    if (ok) load();
    else kwin_close();
}

int kwin_fd(void)
{
    int fd = -1;
    return K.bus && p_dbus_connection_get_unix_fd(K.bus, &fd) ? fd : -1;
}

short kwin_events(void) { return K.bus && p_dbus_connection_has_messages_to_send(K.bus) ? POLLIN | POLLOUT : POLLIN; }

/* The answer to loadScript: its number, or -1 while the old one is still there. */
static bool loaded(DBusMessage *m, int type)
{
    dbus_int32_t id = -1;
    DBusMessageIter it;
    if (type == DBUS_MESSAGE_TYPE_ERROR) return false; /* not KWin */
    if (p_dbus_message_has_signature(m, "i") && p_dbus_message_iter_init(m, &it)) p_dbus_message_iter_get_basic(&it, &id);
    if (id >= 0) { ask("start", NULL, NULL, false); return true; } /* by number, KWin can start another program's */
    if (++K.tries < TRIES) { load(); return true; }
    lw_log("KDE didn't take the script that tells what covers the desktop");
    return false;
}

/* True if something has changed. */
bool kwin_service(void)
{
    if (!K.bus) return false;
    bool changed = false, keep = true;
    p_dbus_connection_read_write(K.bus, 0);
    for (DBusMessage *m; (m = p_dbus_connection_pop_message(K.bus)); p_dbus_message_unref(m)) {
        int type = p_dbus_message_get_type(m);
        const char *iface = p_dbus_message_get_interface(m);
        if ((type == DBUS_MESSAGE_TYPE_METHOD_RETURN || type == DBUS_MESSAGE_TYPE_ERROR) && K.asked && p_dbus_message_get_reply_serial(m) == K.asked) {
            K.asked = 0;
            keep = loaded(m, type);
        } else if (type == DBUS_MESSAGE_TYPE_METHOD_CALL && iface && !strcmp(iface, OUR_IFACE) && p_dbus_message_has_signature(m, "s")) {
            const char *s = "";
            DBusMessageIter it;
            p_dbus_message_iter_init(m, &it);
            p_dbus_message_iter_get_basic(&it, &s);
            K.pid = atoi(s);
            snprintf(K.hidden, sizeof K.hidden, "%s\n", s + strcspn(s, "\n"));
            if (!K.heard) unlink(K.file); /* KWin has read it */
            K.heard = changed = true;
        }
    }
    if (!keep || !p_dbus_connection_get_is_connected(K.bus)) { changed = K.heard; kwin_close(); }
    return changed;
}

int kwin_pid(void) { return K.heard ? K.pid : -1; }

bool kwin_hides(const char *screen)
{
    char line[SCREEN_ID + 2];
    snprintf(line, sizeof line, "\n%s\n", screen);
    return K.heard && *screen && strstr(K.hidden, line);
}

void kwin_close(void)
{
    if (!K.bus) return;
    if (p_dbus_connection_get_is_connected(K.bus)) {
        ask("unloadScript", K.name, NULL, false);
        p_dbus_connection_flush(K.bus);
    }
    bus_close(K.bus);
    unlink(K.file);
    memset(&K, 0, sizeof K);
}
