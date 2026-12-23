/* playing.c - see playing.h. Players tell of their changes themselves
 * (PropertiesChanged), so nothing is asked on a timer. Only the position is
 * different: MPRIS never announces it, so it is asked for when a song starts,
 * stops or jumps, and counted on from there, once a second. */
#include "playing.h"
#include "lw.h"
#include <gio/gio.h>
#include <glib/gstdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define NAMES "org.mpris.MediaPlayer2"
#define PLAYER NAMES ".Player"
#define OBJECT "/org/mpris/MediaPlayer2"
#define PROPS "org.freedesktop.DBus.Properties"
#define BUS "org.freedesktop.DBus"
#define PLAYERS 16
#define COVER_MAX (8 << 20) /* larger covers are not read */
#define CALL_MS 3000

typedef struct {
    char *name, *owner;  /* org.mpris.MediaPlayer2.vlc, :1.42 */
    int state;           /* Wallpaper Engine's: 0 stopped, 1 playing, 2 paused */
    double rate;
    GVariant *meta;      /* a{sv}, or NULL */
    unsigned stamp;      /* when it last changed: the newest wins */
} Player;

static struct {
    void (*send)(const char *js);
    GCancellable *stop;   /* cancelled when we stop: answers after that are dropped */
    GDBusConnection *bus;
    guint subs[3], timer;
    Player p[PLAYERS];
    unsigned stamps;
    char *owner;          /* the player the scene was last told about, "" for none */
    int state;
    GVariant *meta;
    gint64 pos, at;       /* its position (µs) at this moment of the clock */
    double rate;
    int second;           /* the last position sent */
} M;

/* ---- writing the script --------------------------------------------------- */

static GString *begin(const char *kind)
{
    GString *o = g_string_new("window.livewallMedia&&livewallMedia({kind:'");
    g_string_append_printf(o, "%s'", kind);
    return o;
}

static void end(GString *o)
{
    g_string_append(o, "})");
    M.send(o->str);
    g_string_free(o, TRUE);
}

/* As a JavaScript string; also safe with the two line separators it treats as line ends. */
static void put_text(GString *o, const char *key, const char *t)
{
    g_string_append_printf(o, ",%s:\"", key);
    for (; *t; t = g_utf8_next_char(t)) {
        gunichar c = g_utf8_get_char(t);
        if (c == '"' || c == '\\') g_string_append_printf(o, "\\%c", (char)c);
        else if (c < 0x20 || c == 0x2028 || c == 0x2029) g_string_append_printf(o, "\\u%04x", c);
        else g_string_append_unichar(o, c);
    }
    g_string_append_c(o, '"');
}

/* A value of the song: text, or a list of texts joined. Some players send a
   text where the standard says a list. */
static char *meta_text(const char *key, const char *joint)
{
    GVariant *v = M.meta ? g_variant_lookup_value(M.meta, key, NULL) : NULL;
    char *t = NULL;
    if (v && g_variant_is_of_type(v, G_VARIANT_TYPE_STRING)) t = g_variant_dup_string(v, NULL);
    else if (v && g_variant_is_of_type(v, G_VARIANT_TYPE_STRING_ARRAY)) {
        const char **l = g_variant_get_strv(v, NULL);
        t = g_strjoinv(joint, (char **)l);
        g_free(l);
    }
    if (v) g_variant_unref(v);
    return t ? t : g_strdup("");
}

static gint64 meta_length(void)
{
    GVariant *v = M.meta ? g_variant_lookup_value(M.meta, "mpris:length", NULL) : NULL;
    gint64 n = 0;
    if (v && g_variant_is_of_type(v, G_VARIANT_TYPE_INT64)) n = g_variant_get_int64(v);
    else if (v && g_variant_is_of_type(v, G_VARIANT_TYPE_UINT64)) n = (gint64)g_variant_get_uint64(v);
    if (v) g_variant_unref(v);
    return MAX(n, 0);
}

/* ---- telling the scene ------------------------------------------------------ */

static void send_playback(void)
{
    GString *o = begin("playback");
    g_string_append_printf(o, ",state:%d", M.state);
    end(o);
}

/* Whole seconds, as Wallpaper Engine gives them. */
static void send_timeline(bool always)
{
    gint64 len = meta_length(), pos = M.pos;
    if (M.state == 1) pos += (gint64)((double)(g_get_monotonic_time() - M.at) * M.rate);
    pos = CLAMP(pos, 0, len ? len : G_MAXINT64);
    int s = (int)MIN(pos / G_USEC_PER_SEC, G_MAXINT);
    if (!always && s == M.second) return;
    M.second = s;
    GString *o = begin("timeline");
    g_string_append_printf(o, ",position:%d,duration:%d", s, (int)MIN(len / G_USEC_PER_SEC, G_MAXINT));
    end(o);
}

static void send_song(void)
{
    static const struct { const char *key, *mpris, *joint; } k[] = {
        {"title", "xesam:title", ""}, {"artist", "xesam:artist", ", "}, {"subTitle", "", ""}, {"albumTitle", "xesam:album", ""},
        {"albumArtist", "xesam:albumArtist", ", "}, {"genres", "xesam:genre", ","}, {"contentType", "", ""}};
    GString *o = begin("properties");
    for (size_t i = 0; i < G_N_ELEMENTS(k); i++) {
        char *t = meta_text(k[i].mpris, k[i].joint);
        put_text(o, k[i].key, t);
        g_free(t);
    }
    end(o);
}

static void send_cover(const char *base64) /* NULL: none */
{
    GString *o = begin("thumbnail");
    if (base64) {
        g_string_append(o, ",hasThumbnail:true,data:'");
        g_string_append(o, base64);
        g_string_append_c(o, '\'');
    } else g_string_append(o, ",hasThumbnail:false");
    end(o);
}

static void cover_read(GObject *f, GAsyncResult *r, gpointer d)
{
    char *bytes = NULL;
    gsize n = 0;
    GError *e = NULL;
    char *url = d;
    bool ok = g_file_load_contents_finish(G_FILE(f), r, &bytes, &n, NULL, &e);
    if (!g_error_matches(e, G_IO_ERROR, G_IO_ERROR_CANCELLED)) {
        char *now = meta_text("mpris:artUrl", "");
        if (!strcmp(url, now)) { /* else a newer song has asked for its own */
            char *t = ok && n && n <= COVER_MAX ? g_base64_encode((guchar *)bytes, n) : NULL;
            send_cover(t);
            g_free(t);
        }
        g_free(now);
    }
    g_clear_error(&e);
    g_free(bytes);
    g_free(url);
}

/* The cover, from a file of this PC or written into the address itself. One
   on the internet isn't fetched: a scene never uses the internet. */
static void ask_cover(void)
{
    char *url = meta_text("mpris:artUrl", ""), *path = g_filename_from_uri(url, NULL, NULL), *data;
    GStatBuf st;
    if (path && !g_stat(path, &st) && S_ISREG(st.st_mode) && st.st_size <= COVER_MAX) {
        GFile *f = g_file_new_for_path(path);
        g_file_load_contents_async(f, M.stop, cover_read, g_strdup(url));
        g_object_unref(f);
    } else if (g_str_has_prefix(url, "data:image/") && (data = strstr(url, ";base64,")) &&
               strlen(data += 8) <= COVER_MAX && !data[strspn(data, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/=")])
        send_cover(data);
    else send_cover(NULL);
    g_free(path);
    g_free(url);
}

static gboolean count_on(gpointer u) { (void)u; send_timeline(false); return G_SOURCE_CONTINUE; }

/* The position is known now: tell it, and count on while it plays. */
static void timeline_set(gint64 pos)
{
    M.pos = pos;
    M.at = g_get_monotonic_time();
    send_timeline(true);
    bool count = M.state == 1 && meta_length() > 0;
    if (count && !M.timer) M.timer = g_timeout_add_seconds(1, count_on, NULL);
    else if (!count && M.timer) { g_source_remove(M.timer); M.timer = 0; }
}

static void got_position(GObject *bus, GAsyncResult *r, gpointer d)
{
    GError *e = NULL;
    GVariant *a = g_dbus_connection_call_finish(G_DBUS_CONNECTION(bus), r, &e), *v = NULL;
    char *from = d;
    if (!g_error_matches(e, G_IO_ERROR, G_IO_ERROR_CANCELLED) && !strcmp(from, M.owner)) {
        if (a) g_variant_get(a, "(v)", &v);
        timeline_set(v && g_variant_is_of_type(v, G_VARIANT_TYPE_INT64) ? g_variant_get_int64(v) : 0);
        if (v) g_variant_unref(v);
    }
    if (a) g_variant_unref(a);
    g_clear_error(&e);
    g_free(from);
}

static void ask_position(void)
{
    if (!*M.owner) { timeline_set(0); return; }
    g_dbus_connection_call(M.bus, M.owner, OBJECT, PROPS, "Get", g_variant_new("(ss)", PLAYER, "Position"), G_VARIANT_TYPE("(v)"),
                           G_DBUS_CALL_FLAGS_NO_AUTO_START, CALL_MS, M.stop, got_position, g_strdup(M.owner));
}

/* ---- the players --------------------------------------------------------------- */

/* The one that plays; else a paused one. Of several, the one that changed last. */
static Player *current(void)
{
    Player *best = NULL;
    for (Player *p = M.p; p < M.p + PLAYERS; p++) {
        if (!p->name || !p->state) continue;
        if (!best || (p->state == 1) > (best->state == 1) || (p->state == best->state && p->stamp > best->stamp)) best = p;
    }
    return best;
}

/* Tells the scene what is different from what it was last told. */
static void update(bool all)
{
    Player *p = current();
    const char *owner = p ? p->owner : "";
    int state = p ? p->state : 0;
    double rate = p ? p->rate : 1;
    GVariant *meta = p ? p->meta : NULL;
    bool other = all || strcmp(owner, M.owner);
    bool song = all || (meta != M.meta && !(meta && M.meta && g_variant_equal(meta, M.meta)));
    bool played = other || state != M.state;
    bool moved = played || song || rate != M.rate;
    char *old = M.owner;
    M.owner = g_strdup(owner);
    g_free(old);
    if (meta) g_variant_ref(meta);
    if (M.meta) g_variant_unref(M.meta);
    M.meta = meta;
    M.state = state;
    M.rate = rate;
    if (played) send_playback();
    if (song) { send_song(); ask_cover(); }
    if (moved) ask_position();
}

/* Takes what a player says about itself; anything it leaves out stays. */
static void take(Player *p, GVariant *props)
{
    const char *s;
    GVariant *m = g_variant_lookup_value(props, "Metadata", G_VARIANT_TYPE_VARDICT);
    if (g_variant_lookup(props, "PlaybackStatus", "&s", &s)) p->state = !strcmp(s, "Playing") ? 1 : !strcmp(s, "Paused") ? 2 : 0;
    g_variant_lookup(props, "Rate", "d", &p->rate);
    if (m) {
        if (p->meta) g_variant_unref(p->meta);
        p->meta = m;
    }
    p->stamp = ++M.stamps;
}

static void forget(Player *p)
{
    g_free(p->name);
    g_free(p->owner);
    if (p->meta) g_variant_unref(p->meta);
    *p = (Player){0};
}

static Player *by_owner(const char *owner)
{
    for (Player *p = M.p; p < M.p + PLAYERS; p++) if (p->name && !strcmp(p->owner, owner)) return p;
    return NULL;
}

static void got_all(GObject *bus, GAsyncResult *r, gpointer d)
{
    GError *e = NULL;
    GVariant *a = g_dbus_connection_call_finish(G_DBUS_CONNECTION(bus), r, &e);
    char *owner = d;
    if (a) {
        Player *p = by_owner(owner);
        GVariant *props = g_variant_get_child_value(a, 0);
        if (p) { take(p, props); update(false); }
        g_variant_unref(props);
        g_variant_unref(a);
    }
    g_clear_error(&e);
    g_free(owner);
}

static void add_player(const char *name, const char *owner)
{
    if (!strcmp(name, NAMES ".playerctld")) return; /* only repeats what another player says */
    for (Player *p = M.p; p < M.p + PLAYERS; p++) {
        if (p->name) continue;
        p->name = g_strdup(name);
        p->owner = g_strdup(owner);
        p->rate = 1;
        g_dbus_connection_call(M.bus, owner, OBJECT, PROPS, "GetAll", g_variant_new("(s)", PLAYER), G_VARIANT_TYPE("(a{sv})"),
                               G_DBUS_CALL_FLAGS_NO_AUTO_START, CALL_MS, M.stop, got_all, g_strdup(owner));
        return;
    }
}

static void on_owner(GDBusConnection *b, const char *s, const char *o, const char *i, const char *n, GVariant *a, gpointer d)
{
    const char *name, *old, *new;
    (void)b; (void)s; (void)o; (void)i; (void)n; (void)d;
    g_variant_get(a, "(&s&s&s)", &name, &old, &new);
    for (Player *p = M.p; p < M.p + PLAYERS; p++) if (p->name && !strcmp(p->name, name)) forget(p);
    if (*new) add_player(name, new);
    update(false);
}

static void on_props(GDBusConnection *b, const char *from, const char *o, const char *i, const char *n, GVariant *a, gpointer d)
{
    (void)b; (void)o; (void)i; (void)n; (void)d;
    Player *p = by_owner(from);
    if (!p || !g_variant_is_of_type(a, G_VARIANT_TYPE("(sa{sv}as)"))) return;
    GVariant *props = g_variant_get_child_value(a, 1);
    take(p, props);
    g_variant_unref(props);
    update(false);
}

static void on_seeked(GDBusConnection *b, const char *from, const char *o, const char *i, const char *n, GVariant *a, gpointer d)
{
    (void)b; (void)o; (void)i; (void)n; (void)d;
    if (!strcmp(from, M.owner) && g_variant_is_of_type(a, G_VARIANT_TYPE("(x)"))) {
        gint64 pos;
        g_variant_get(a, "(x)", &pos);
        timeline_set(pos);
    }
}

static void got_owner(GObject *bus, GAsyncResult *r, gpointer d)
{
    GVariant *a = g_dbus_connection_call_finish(G_DBUS_CONNECTION(bus), r, NULL);
    char *name = d;
    if (a) {
        const char *owner;
        bool known = false;
        g_variant_get(a, "(&s)", &owner);
        for (Player *p = M.p; p < M.p + PLAYERS; p++) known |= p->name && !strcmp(p->name, name);
        if (!known) add_player(name, owner);
        g_variant_unref(a);
    }
    g_free(name);
}

static void got_names(GObject *bus, GAsyncResult *r, gpointer d)
{
    GVariant *a = g_dbus_connection_call_finish(G_DBUS_CONNECTION(bus), r, NULL);
    GVariantIter *it;
    const char *name;
    (void)d;
    if (!a) return;
    g_variant_get(a, "(as)", &it);
    while (g_variant_iter_next(it, "&s", &name))
        if (g_str_has_prefix(name, NAMES "."))
            g_dbus_connection_call(M.bus, BUS, "/org/freedesktop/DBus", BUS, "GetNameOwner", g_variant_new("(s)", name), G_VARIANT_TYPE("(s)"),
                                   G_DBUS_CALL_FLAGS_NONE, CALL_MS, M.stop, got_owner, g_strdup(name));
    g_variant_iter_free(it);
    g_variant_unref(a);
}

static void got_bus(GObject *o, GAsyncResult *r, gpointer d)
{
    GError *e = NULL;
    GDBusConnection *bus = g_dbus_connection_new_for_address_finish(r, &e);
    (void)o; (void)d;
    if (!bus) {
        if (!g_error_matches(e, G_IO_ERROR, G_IO_ERROR_CANCELLED)) lw_log("web: can't ask what is playing: %s", e->message);
        g_clear_error(&e);
        return;
    }
    M.bus = bus;
    M.subs[0] = g_dbus_connection_signal_subscribe(bus, BUS, BUS, "NameOwnerChanged", NULL, NAMES, G_DBUS_SIGNAL_FLAGS_MATCH_ARG0_NAMESPACE, on_owner, NULL, NULL);
    M.subs[1] = g_dbus_connection_signal_subscribe(bus, NULL, PROPS, "PropertiesChanged", OBJECT, PLAYER, G_DBUS_SIGNAL_FLAGS_NONE, on_props, NULL, NULL);
    M.subs[2] = g_dbus_connection_signal_subscribe(bus, NULL, PLAYER, "Seeked", OBJECT, NULL, G_DBUS_SIGNAL_FLAGS_NONE, on_seeked, NULL, NULL);
    g_dbus_connection_call(bus, BUS, "/org/freedesktop/DBus", BUS, "ListNames", NULL, G_VARIANT_TYPE("(as)"), G_DBUS_CALL_FLAGS_NONE, CALL_MS, M.stop, got_names, NULL);
    update(true);
}

/* ---- starting and stopping -------------------------------------------------------- */

static char *bus_address; /* NULL: this session has no bus */

void playing_keep_bus(void)
{
    const char *a = g_getenv("DBUS_SESSION_BUS_ADDRESS");
    char *at = g_build_filename(g_get_user_runtime_dir(), "bus", NULL);
    if (a && *a) bus_address = g_strdup(a);
    else if (!access(at, F_OK)) bus_address = g_strdup_printf("unix:path=%s", at);
    g_free(at);
    g_setenv("DBUS_SESSION_BUS_ADDRESS", "disabled:", TRUE);
}

static void say_on(void)
{
    GString *o = begin("status");
    g_string_append(o, ",enabled:true");
    end(o);
}

void playing_start(void (*send)(const char *js))
{
    if (M.stop) return;
    M.send = send;
    M.owner = g_strdup("");
    M.rate = 1;
    M.stop = g_cancellable_new();
    say_on();
    if (bus_address)
        g_dbus_connection_new_for_address(bus_address, G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_CLIENT | G_DBUS_CONNECTION_FLAGS_MESSAGE_BUS_CONNECTION,
                                          NULL, M.stop, got_bus, NULL);
}

void playing_tell(void)
{
    if (!M.stop) return;
    say_on();
    if (M.bus) update(true);
}

void playing_stop(void)
{
    if (!M.stop) return;
    g_cancellable_cancel(M.stop);
    g_object_unref(M.stop);
    for (int i = 0; i < 3 && M.bus; i++) g_dbus_connection_signal_unsubscribe(M.bus, M.subs[i]);
    if (M.timer) g_source_remove(M.timer);
    for (int i = 0; i < PLAYERS; i++) forget(&M.p[i]);
    if (M.meta) g_variant_unref(M.meta);
    g_free(M.owner);
    if (M.bus) g_object_unref(M.bus);
    memset(&M, 0, sizeof M);
}
