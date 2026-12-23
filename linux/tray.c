/* tray.c - the icon in the panel's tray, with the menu of the Windows one.
 *
 * A StatusNotifierItem with a com.canonical.dbusmenu menu: the D-Bus way that
 * KDE, Xfce, Cinnamon, MATE, LXQt and Waybar show, and GNOME with the
 * AppIndicator extension. The panel draws the icon and the menu; livewall only
 * answers its questions, from the engine's own loop. libdbus is loaded at
 * runtime: without it, or without a tray, there is just no icon. A panel that
 * starts later (or again) gets the icon then.
 *
 * A choice does what the command for it does: change config.ini and signal
 * the engine, here itself. */
#include "bus.h"
#include "lw.h"
#include <math.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#define WATCHER "org.kde.StatusNotifierWatcher"
#define ITEM_IFACE "org.kde.StatusNotifierItem"
#define ITEM_PATH "/StatusNotifierItem"
#define MENU_IFACE "com.canonical.dbusmenu"
#define MENU_PATH "/MenuBar"
#define PROPS_IFACE "org.freedesktop.DBus.Properties"

typedef DBusMessageIter It;

typedef enum { ITEM_PLAIN, ITEM_LINE, ITEM_RADIO, ITEM_CHECK } ItemType;
typedef struct {
    int id;
    ItemType type;
    bool on;
    char label[160];
} Item;

/* The menu's item numbers. A wallpaper from the library is known by its path,
   so a menu that is open while the list changes can't pick another one. */
enum { ID_NEXT = 1, ID_ADD, ID_SETTINGS, ID_PAUSE, ID_AUTOSTART, ID_EXIT, ID_LINE = 0x40, ID_BUILTIN = 0x100, ID_LIBRARY = 0x10000000 };

static struct {
    DBusConnection *bus;
    const Config *cfg;
    EngineState state;
    bool paused, next;
    unsigned revision, seen;  /* the menu's version, and what it was made from */
    char name[64];            /* ours on the bus */
    char token[256];          /* the desktop's permission for the next window to come to the front */
    Item items[LIB_MAX + 24];
    int count;
} T;

static unsigned hash(unsigned h, const char *s)
{
    do h = (h ^ (unsigned char)*s) * 16777619u; while (*s++);
    return h;
}

static int library_id(const char *path) { return ID_LIBRARY | (int)(hash(2166136261u, path) & 0xfffffff); }

/* ---- writing messages ---------------------------------------------------- */

static void put(It *it, int type, const void *v) { p_dbus_message_iter_append_basic(it, type, v); }
static void put_str(It *it, const char *s) { put(it, DBUS_TYPE_STRING, &s); }
static void put_int(It *it, int v) { put(it, DBUS_TYPE_INT32, &v); }
static void put_uint(It *it, unsigned v) { put(it, DBUS_TYPE_UINT32, &v); }
static void put_bool(It *it, bool v) { dbus_bool_t b = v; put(it, DBUS_TYPE_BOOLEAN, &b); }
static void open_in(It *it, int type, const char *sig, It *sub) { p_dbus_message_iter_open_container(it, type, sig, sub); }
static void shut(It *it, It *sub) { p_dbus_message_iter_close_container(it, sub); }

static void put_variant(It *it, int type, const void *v)
{
    char sig[2] = {(char)type, 0};
    It sub;
    open_in(it, DBUS_TYPE_VARIANT, sig, &sub);
    put(&sub, type, v);
    shut(it, &sub);
}

/* One entry of an a{sv}. */
static void put_prop(It *dict, const char *key, int type, const void *v)
{
    It e;
    open_in(dict, DBUS_TYPE_DICT_ENTRY, NULL, &e);
    put_str(&e, key);
    put_variant(&e, type, v);
    shut(dict, &e);
}

static void send_off(DBusMessage *m)
{
    if (!m) return;
    p_dbus_connection_send(T.bus, m, NULL);
    p_dbus_message_unref(m);
}

static void tell(const char *path, const char *iface, const char *name, bool layout)
{
    DBusMessage *m = p_dbus_message_new_signal(path, iface, name);
    if (m && layout) {
        It it;
        p_dbus_message_iter_init_append(m, &it);
        put_uint(&it, T.revision);
        put_int(&it, 0); /* everything under the root */
    }
    send_off(m);
}

/* A call to the bus or the tray with one text argument (and flags); the
   answer isn't waited for. */
static void call(const char *dest, const char *path, const char *iface, const char *name, const char *arg, const unsigned *flags)
{
    DBusMessage *m = p_dbus_message_new_method_call(dest, path, iface, name);
    if (!m) return;
    It it;
    p_dbus_message_set_auto_start(m, FALSE);
    p_dbus_message_set_no_reply(m, TRUE);
    p_dbus_message_iter_init_append(m, &it);
    put_str(&it, arg);
    if (flags) put_uint(&it, *flags);
    send_off(m);
}

/* ---- the icon -------------------------------------------------------------- */

/* The same picture as make_app_icon() in src/util.c, as ARGB bytes. */
static void put_picture(It *list, int n)
{
    static uint8_t px[48 * 48 * 4];
    const uint8_t *p = px;
    uint8_t *o = px;
    for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++) {
            float u = (x + 0.5f) / n, v = (y + 0.5f) / n, r = 0.24f, half = 0.47f - r;
            float dx = fabsf(u - 0.5f) - half, dy = fabsf(v - 0.5f) - half;
            float ox = fmaxf(dx, 0), oy = fmaxf(dy, 0), in = fmaxf(dx, dy);
            float a = 0.5f - (sqrtf(ox * ox + oy * oy) + fminf(in, 0) - r) * n, t = (u + v) * 0.5f;
            float band = fmaxf(1 - fabsf(v - (0.78f - 0.62f * u)) / 0.11f, 0);
            band *= band * 0.75f;
            const float from[3] = {16, 150, 170}, to[3] = {124, 64, 214};
            *o++ = (uint8_t)(fminf(fmaxf(a, 0), 1) * 255);
            for (int c = 0; c < 3; c++) {
                float k = from[c] + (to[c] - from[c]) * t;
                *o++ = (uint8_t)(k + (255 - k) * band);
            }
        }
    It s, b;
    open_in(list, DBUS_TYPE_STRUCT, NULL, &s);
    put_int(&s, n);
    put_int(&s, n);
    open_in(&s, DBUS_TYPE_ARRAY, "y", &b);
    p_dbus_message_iter_append_fixed_array(&b, DBUS_TYPE_BYTE, &p, n * n * 4);
    shut(&s, &b);
    shut(list, &s);
}

static void put_tooltip(It *it)
{
    char text[64];
    It s, pics;
    snprintf(text, sizeof text, "livewall \u00b7 %s", engine_state_text(T.state));
    open_in(it, DBUS_TYPE_STRUCT, NULL, &s);
    put_str(&s, "");
    open_in(&s, DBUS_TYPE_ARRAY, "(iiay)", &pics);
    shut(&s, &pics);
    put_str(&s, text);
    put_str(&s, "");
    shut(it, &s);
}

typedef struct {
    const char *iface, *name;
    const char *sig;   /* of the value */
    const char *text;  /* for "s" and "o" */
    int number;        /* for the others; for a(iiay): 1 = the icon, 0 = none */
} Prop;
static const Prop kProps[] = {
    {ITEM_IFACE, "Category", "s", "ApplicationStatus", 0},
    {ITEM_IFACE, "Id", "s", "livewall", 0},
    {ITEM_IFACE, "Title", "s", "livewall", 0},
    {ITEM_IFACE, "Status", "s", "Active", 0},
    {ITEM_IFACE, "WindowId", "i", NULL, 0},
    {ITEM_IFACE, "IconName", "s", "", 0},
    {ITEM_IFACE, "IconThemePath", "s", "", 0}, /* KDE's addition; Sway's bar asks for it */
    {ITEM_IFACE, "IconPixmap", "a(iiay)", NULL, 1},
    {ITEM_IFACE, "OverlayIconName", "s", "", 0},
    {ITEM_IFACE, "OverlayIconPixmap", "a(iiay)", NULL, 0},
    {ITEM_IFACE, "AttentionIconName", "s", "", 0},
    {ITEM_IFACE, "AttentionIconPixmap", "a(iiay)", NULL, 0},
    {ITEM_IFACE, "ToolTip", "(sa(iiay)ss)", NULL, 0},
    {ITEM_IFACE, "ItemIsMenu", "b", NULL, 0},
    {ITEM_IFACE, "Menu", "o", MENU_PATH, 0},
    {MENU_IFACE, "Version", "u", NULL, 3},
    {MENU_IFACE, "TextDirection", "s", "ltr", 0},
    {MENU_IFACE, "Status", "s", "normal", 0},
    {MENU_IFACE, "IconThemePath", "as", NULL, 0},
};

static void put_value(It *it, const Prop *p)
{
    It v, list;
    dbus_bool_t b = p->number;
    open_in(it, DBUS_TYPE_VARIANT, p->sig, &v);
    switch (p->sig[0]) {
    case 'b': put(&v, DBUS_TYPE_BOOLEAN, &b); break;
    case '(': put_tooltip(&v); break;
    case 'a':
        open_in(&v, DBUS_TYPE_ARRAY, p->sig + 1, &list);
        if (p->number) { put_picture(&list, 24); put_picture(&list, 48); }
        shut(&v, &list);
        break;
    default: put(&v, p->sig[0], p->text ? (const void *)&p->text : (const void *)&p->number);
    }
    shut(it, &v);
}

/* ---- the menu --------------------------------------------------------------- */

/* A label: "_" marks a key in these menus, so it is doubled. Bytes that aren't
   UTF-8 (file names can hold any) become "?", as D-Bus takes nothing else. */
static void label_set(char *out, size_t cap, const char *s)
{
    size_t o = 0;
    while (*s && o + 5 < cap) {
        const unsigned char *u = (const unsigned char *)s;
        int n = u[0] < 0x80 ? 1 : u[0] >= 0xc2 && u[0] < 0xe0 ? 2 : (u[0] & 0xf0) == 0xe0 ? 3 : u[0] >= 0xf0 && u[0] < 0xf5 ? 4 : 0;
        for (int i = 1; i < n; i++) if ((u[i] & 0xc0) != 0x80) n = 0;
        if ((n == 3 && ((u[0] == 0xe0 && u[1] < 0xa0) || (u[0] == 0xed && u[1] >= 0xa0))) ||
            (n == 4 && ((u[0] == 0xf0 && u[1] < 0x90) || (u[0] == 0xf4 && u[1] >= 0x90)))) n = 0;
        if (!n || (n == 1 && (*s < 0x20 || *s == 0x7f))) { out[o++] = '?'; s++; continue; }
        if (*s == '_') out[o++] = '_';
        while (n--) out[o++] = *s++;
    }
    out[o] = 0;
}

static void item(int id, ItemType type, bool on, const char *label)
{
    if (T.count >= (int)(sizeof T.items / sizeof *T.items)) return;
    Item *i = &T.items[T.count++];
    i->id = id;
    i->type = type;
    i->on = on;
    label_set(i->label, sizeof i->label, label);
}

static bool have_settings(void)
{
    const char *p = sibling("livewall-settings");
    return *p == '/' ? access(p, X_OK) == 0 : on_path(p);
}

/* The Windows version's tray_menu(). */
static void menu_build(void)
{
    const Config *c = T.cfg;
    char text[256];
    int line = ID_LINE;
    T.count = 0;
    for (int i = 0; i < g_builtin_count; i++) {
        snprintf(text, sizeof text, "%s%s", g_builtins[i].name, g_builtins[i].interactive ? "  \u00b7  interactive" : "");
        item(ID_BUILTIN + i, ITEM_RADIO, !strcmp(c->current, g_builtins[i].id), text);
    }
    if (c->lib_count) item(line++, ITEM_LINE, false, "");
    for (int i = 0; i < c->lib_count; i++) {
        const char *path = c->lib[i], *name = strrchr(path, '/');
        if (!*path) continue;
        bool titled = kind_of(path) != KIND_CUSTOM_SHADER && import_title(path, text, sizeof text);
        item(library_id(path), ITEM_RADIO, !strcmp(c->current, path), titled ? text : name ? name + 1 : path);
    }
    item(line++, ITEM_LINE, false, "");
    if (c->rot_on && c->rot_count >= 2) item(ID_NEXT, ITEM_PLAIN, false, "Next wallpaper");
    if (have_settings()) {
        item(ID_ADD, ITEM_PLAIN, false, "Add wallpaper\u2026");
        item(ID_SETTINGS, ITEM_PLAIN, false, "Settings\u2026");
        item(line++, ITEM_LINE, false, "");
    }
    item(ID_PAUSE, ITEM_CHECK, T.paused, "Pause");
    item(ID_AUTOSTART, ITEM_CHECK, c->autostart, "Start with the desktop");
    item(line++, ITEM_LINE, false, "");
    item(ID_EXIT, ITEM_PLAIN, false, "Exit");
}

static void put_item_props(It *it, const Item *i) /* i NULL: the root */
{
    It d;
    open_in(it, DBUS_TYPE_ARRAY, "{sv}", &d);
    if (!i) {
        const char *sub = "submenu";
        put_prop(&d, "children-display", DBUS_TYPE_STRING, &sub);
    } else if (i->type == ITEM_LINE) {
        const char *sep = "separator";
        put_prop(&d, "type", DBUS_TYPE_STRING, &sep);
    } else {
        const char *label = i->label, *kind = i->type == ITEM_RADIO ? "radio" : "checkmark";
        int on = i->on;
        put_prop(&d, "label", DBUS_TYPE_STRING, &label);
        if (i->type != ITEM_PLAIN) {
            put_prop(&d, "toggle-type", DBUS_TYPE_STRING, &kind);
            put_prop(&d, "toggle-state", DBUS_TYPE_INT32, &on);
        }
    }
    shut(it, &d);
}

/* (ia{sv}av): an item, its properties, and the items under it. */
static void put_layout(It *it, const Item *i, bool children)
{
    It s, kids, v;
    open_in(it, DBUS_TYPE_STRUCT, NULL, &s);
    put_int(&s, i ? i->id : 0);
    put_item_props(&s, i);
    open_in(&s, DBUS_TYPE_ARRAY, "v", &kids);
    for (int k = 0; !i && children && k < T.count; k++) {
        open_in(&kids, DBUS_TYPE_VARIANT, "(ia{sv}av)", &v);
        put_layout(&v, &T.items[k], false);
        shut(&kids, &v);
    }
    shut(&s, &kids);
    shut(it, &s);
}

static const Item *item_find(int id)
{
    if (!T.count) menu_build();
    for (int k = 0; k < T.count; k++) if (T.items[k].id == id) return &T.items[k];
    return NULL;
}

/* ---- what a choice does ------------------------------------------------------ */

/* The Settings window, as a program of its own: not a child of the engine,
   which would count its memory as the wallpaper's. */
static void settings_open(bool add)
{
    if (!have_settings()) return;
    char exe[PATH_LEN + 32];
    snprintf(exe, sizeof exe, "%s", sibling("livewall-settings"));
    pid_t pid = fork();
    if (pid == 0) {
        sigset_t none;
        if (fork()) _exit(0);
        sigemptyset(&none);
        sigprocmask(SIG_SETMASK, &none, NULL);
        setsid();
        if (T.token[0]) { setenv("XDG_ACTIVATION_TOKEN", T.token, 1); setenv("DESKTOP_STARTUP_ID", T.token, 1); }
        execlp(exe, "livewall-settings", add ? "-add" : (char *)NULL, (char *)NULL);
        _exit(127);
    }
    if (pid > 0) waitpid(pid, NULL, 0);
    T.token[0] = 0;
}

static void choose_fn(Config *c, void *arg)
{
    int id = *(int *)arg;
    const char *to = NULL;
    if (id >= ID_LIBRARY) {
        for (int i = 0; i < c->lib_count && !to; i++) if (c->lib[i][0] && library_id(c->lib[i]) == id) to = c->lib[i];
    } else if (id - ID_BUILTIN < g_builtin_count) to = g_builtins[id - ID_BUILTIN].id;
    if (!to) return; /* taken off the list since */
    c->screen_count = 0; /* every screen shows it */
    snprintf(c->current, sizeof c->current, "%s", to);
}

static void autostart_fn(Config *c, void *arg) { (void)arg; c->autostart = !c->autostart; set_autostart(c->autostart); }

static void chosen(int id)
{
    if (id >= ID_BUILTIN) { config_edit(choose_fn, &id); kill(getpid(), SIGHUP); }
    else if (id == ID_NEXT) T.next = true;
    else if (id == ID_ADD || id == ID_SETTINGS) settings_open(id == ID_ADD);
    else if (id == ID_PAUSE) kill(getpid(), T.paused ? SIGUSR2 : SIGUSR1);
    else if (id == ID_AUTOSTART) { config_edit(autostart_fn, NULL); kill(getpid(), SIGHUP); }
    else if (id == ID_EXIT) kill(getpid(), SIGTERM);
}

/* ---- answering ----------------------------------------------------------------- */

static int next_int(It *it)
{
    int v = 0;
    p_dbus_message_iter_get_basic(it, &v);
    p_dbus_message_iter_next(it);
    return v;
}

static const char *next_str(It *it)
{
    const char *s = "";
    p_dbus_message_iter_get_basic(it, &s);
    p_dbus_message_iter_next(it);
    return s;
}

/* Reads (isvu), or the same three from the arguments themselves. */
static void event(It *it)
{
    int id = next_int(it);
    if (!strcmp(next_str(it), "clicked")) chosen(id);
}

/* Fills in the answer; false if there is no such call. in is at its first
   argument, and what it holds has been checked against sig(). */
static bool answer(const char *iface, const char *name, const char *sig, It *in, It *out)
{
    It sub, list, e;
#define IS(i, n, s) (!strcmp(iface, i) && !strcmp(name, n) && !strcmp(sig, s))
    if (IS(PROPS_IFACE, "Get", "ss")) {
        const char *of = next_str(in), *key = next_str(in);
        for (size_t i = 0; i < sizeof kProps / sizeof *kProps; i++)
            if (!strcmp(of, kProps[i].iface) && !strcmp(key, kProps[i].name)) { put_value(out, &kProps[i]); return true; }
        return false;
    }
    if (IS(PROPS_IFACE, "GetAll", "s")) {
        const char *of = next_str(in);
        open_in(out, DBUS_TYPE_ARRAY, "{sv}", &list);
        for (size_t i = 0; i < sizeof kProps / sizeof *kProps; i++)
            if (!strcmp(of, kProps[i].iface)) {
                open_in(&list, DBUS_TYPE_DICT_ENTRY, NULL, &e);
                put_str(&e, kProps[i].name);
                put_value(&e, &kProps[i]);
                shut(&list, &e);
            }
        shut(out, &list);
        return true;
    }
    /* ContextMenu comes from panels that can't show the menu (Sway's own bar). */
    if (IS(ITEM_IFACE, "Activate", "ii") || IS(ITEM_IFACE, "ContextMenu", "ii")) { settings_open(false); return true; }
    if (IS(ITEM_IFACE, "SecondaryActivate", "ii") || IS(ITEM_IFACE, "Scroll", "is")) return true;
    if (IS(ITEM_IFACE, "ProvideXdgActivationToken", "s")) { snprintf(T.token, sizeof T.token, "%s", next_str(in)); return true; }
    if (IS(MENU_IFACE, "GetLayout", "iias")) {
        int id = next_int(in), depth = next_int(in);
        if (!id) menu_build();
        const Item *i = id ? item_find(id) : NULL;
        if (id && !i) return false;
        put_uint(out, T.revision);
        put_layout(out, i, depth != 0);
        return true;
    }
    if (IS(MENU_IFACE, "GetGroupProperties", "aias")) {
        p_dbus_message_iter_recurse(in, &sub);
        bool all = p_dbus_message_iter_get_arg_type(&sub) != DBUS_TYPE_INT32;
        item_find(0); /* made, if it wasn't yet */
        open_in(out, DBUS_TYPE_ARRAY, "(ia{sv})", &list);
        for (int k = 0; all ? k < T.count : p_dbus_message_iter_get_arg_type(&sub) == DBUS_TYPE_INT32; k++) {
            int id = all ? T.items[k].id : next_int(&sub);
            const Item *i = item_find(id);
            if (id && !i) continue;
            open_in(&list, DBUS_TYPE_STRUCT, NULL, &e);
            put_int(&e, id);
            put_item_props(&e, i);
            shut(&list, &e);
        }
        shut(out, &list);
        return true;
    }
    if (IS(MENU_IFACE, "GetProperty", "is")) {
        const Item *i = item_find(next_int(in));
        const char *key = next_str(in), *label = i ? i->label : "";
        int on = i && i->on;
        if (i && !strcmp(key, "label")) put_variant(out, DBUS_TYPE_STRING, &label);
        else if (i && !strcmp(key, "toggle-state")) put_variant(out, DBUS_TYPE_INT32, &on);
        else return false;
        return true;
    }
    if (IS(MENU_IFACE, "Event", "isvu")) { event(in); return true; }
    if (IS(MENU_IFACE, "EventGroup", "a(isvu)")) {
        for (p_dbus_message_iter_recurse(in, &sub); p_dbus_message_iter_get_arg_type(&sub) == DBUS_TYPE_STRUCT; p_dbus_message_iter_next(&sub)) {
            p_dbus_message_iter_recurse(&sub, &e);
            event(&e);
        }
        open_in(out, DBUS_TYPE_ARRAY, "i", &list);
        shut(out, &list);
        return true;
    }
    /* Nothing to do before it is shown: every change was told (LayoutUpdated). */
    if (IS(MENU_IFACE, "AboutToShow", "i")) { put_bool(out, false); return true; }
    if (IS(MENU_IFACE, "AboutToShowGroup", "ai")) {
        for (int k = 0; k < 2; k++) { open_in(out, DBUS_TYPE_ARRAY, "i", &list); shut(out, &list); }
        return true;
    }
#undef IS
    return false;
}

/* The arguments each call must have, so answer() can read them unchecked. */
static const char *signature(DBusMessage *m)
{
    static const char *const kSigs[] = {"s", "ss", "ii", "is", "iias", "aias", "isvu", "a(isvu)", "i", "ai"};
    for (size_t i = 0; i < sizeof kSigs / sizeof *kSigs; i++) if (p_dbus_message_has_signature(m, kSigs[i])) return kSigs[i];
    return "";
}

static void handle(DBusMessage *m)
{
    const char *iface = p_dbus_message_get_interface(m), *name = p_dbus_message_get_member(m), *path = p_dbus_message_get_path(m);
    int type = p_dbus_message_get_type(m);
    It in, out;
    if (type == DBUS_MESSAGE_TYPE_SIGNAL) { /* a tray has started, or gone: NameOwnerChanged(name, old, new) */
        const char *from = p_dbus_message_get_sender(m);
        if (!from || strcmp(from, DBUS_SERVICE_DBUS) || strcmp(name, "NameOwnerChanged") || !p_dbus_message_has_signature(m, "sss")) return;
        p_dbus_message_iter_init(m, &in);
        if (strcmp(next_str(&in), WATCHER)) return;
        next_str(&in);
        if (*next_str(&in)) call(WATCHER, "/StatusNotifierWatcher", WATCHER, "RegisterStatusNotifierItem", T.name, NULL);
        return;
    }
    if (type != DBUS_MESSAGE_TYPE_METHOD_CALL) return;
    DBusMessage *r = p_dbus_message_new_method_return(m);
    if (!r) return;
    p_dbus_message_iter_init(m, &in);
    p_dbus_message_iter_init_append(r, &out);
    bool ours = path && (!strcmp(path, ITEM_PATH) || !strcmp(path, MENU_PATH));
    if (!ours || !iface || !answer(iface, name, signature(m), &in, &out)) {
        p_dbus_message_unref(r);
        r = p_dbus_message_new_error(m, DBUS_ERROR_UNKNOWN_METHOD, "not something livewall answers");
    }
    if (r && p_dbus_message_get_no_reply(m)) p_dbus_message_unref(r);
    else send_off(r);
}

/* ---- for the engine --------------------------------------------------------------- */

/* What the menu shows, apart from the titles. */
static unsigned menu_hash(void)
{
    const Config *c = T.cfg;
    unsigned h = hash(2166136261u, c->current);
    for (int i = 0; i < c->lib_count; i++) h = hash(h, c->lib[i]);
    char flags[] = {'0' + (c->rot_on && c->rot_count >= 2), '0' + c->autostart, '0' + T.paused, 0};
    return hash(h, flags);
}

static void menu_changed(void)
{
    unsigned h = menu_hash();
    if (h == T.seen) return;
    T.seen = h;
    T.revision++;
    tell(MENU_PATH, MENU_IFACE, "LayoutUpdated", true);
}

void tray_open(const Config *c)
{
    const char *why;
    if (!(T.bus = bus_open(&why))) { if (why) lw_log("tray: no icon (%s)", why); return; }
    T.cfg = c;
    T.state = ENGINE_STARTING;
    T.revision = 1;
    T.seen = menu_hash();
    const unsigned no_queue = DBUS_NAME_FLAG_DO_NOT_QUEUE;
    snprintf(T.name, sizeof T.name, ITEM_IFACE "-%d-1", (int)getpid());
    p_dbus_bus_add_match(T.bus, "type='signal',sender='" DBUS_SERVICE_DBUS "',member='NameOwnerChanged',arg0='" WATCHER "'", NULL);
    call(DBUS_SERVICE_DBUS, DBUS_PATH_DBUS, DBUS_INTERFACE_DBUS, "RequestName", T.name, &no_queue);
    call(WATCHER, "/StatusNotifierWatcher", WATCHER, "RegisterStatusNotifierItem", T.name, NULL);
}

int tray_fd(void)
{
    int fd = -1;
    return T.bus && p_dbus_connection_get_unix_fd(T.bus, &fd) ? fd : -1;
}

short tray_events(void) { return T.bus && p_dbus_connection_has_messages_to_send(T.bus) ? POLLIN | POLLOUT : POLLIN; }

/* True if "Next wallpaper" was chosen: only the engine can do that. */
bool tray_service(void)
{
    if (!T.bus) return false;
    p_dbus_connection_read_write(T.bus, 0);
    for (DBusMessage *m; (m = p_dbus_connection_pop_message(T.bus)); p_dbus_message_unref(m)) handle(m);
    if (!p_dbus_connection_get_is_connected(T.bus)) tray_close();
    bool next = T.next;
    T.next = false;
    return next;
}

void tray_config(void) { if (T.bus) menu_changed(); }

void tray_state(EngineState s, bool paused)
{
    if (!T.bus || (s == T.state && paused == T.paused)) return;
    if (s != T.state) { T.state = s; tell(ITEM_PATH, ITEM_IFACE, "NewToolTip", false); }
    T.paused = paused;
    menu_changed();
}

void tray_close(void)
{
    if (!T.bus) return;
    bus_close(T.bus);
    T.bus = NULL;
}
