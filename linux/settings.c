/* settings.c - livewall-settings: the Settings window (GTK 3), the Linux twin of
 * the Windows version's settings.cpp, with the same layout and words.
 *
 * A program of its own, so the wallpaper engine never loads GTK. It changes
 * config.ini the way the commands do (load, change and save under the file
 * lock, then SIGHUP to the engine) and reads what the engine is doing from
 * its lock file (ctl.c). Pictures of the wallpapers are made by
 * `livewall -snapshot`, one at a time, and kept in ~/.cache/livewall.
 *
 * Reading order: small helpers, the library (cards), the community gallery,
 * the side panels, the bottom line, the window. */
#include "props.h"
#include "gallery.h"
#include "modelset.h"
#include "frames.h"
#include <gtk/gtk.h>
#include <glib/gstdio.h>
#include <glib-unix.h>
#ifdef GDK_WINDOWING_X11
#include <gdk/gdkx.h>
#include <X11/Xatom.h>
#endif
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/utsname.h>
#include <unistd.h>

#define THUMB_W 320 /* as rendered: twice the size shown, for sharp screens */
#define THUMB_H 200
#define RELEASES_PAGE "https://github.com/manndevani/LiveWallpaper/releases/latest"
extern const char icon_start[], icon_end[], entry_start[], entry_end[], rooms_start[], rooms_end[]; /* docs/images/logo.png, livewall-settings.desktop and src/rooms/small.jpg (files.S) */
#define COUNT(a) ((int)(sizeof(a) / sizeof *(a)))

typedef enum { F_ALL, F_ANIMATED, F_VIDEOS, F_PICTURES, F_SCENES, F_MODELS, F_STEAM, F_COMMUNITY } Filter;
/* The settings that the desktop and the lock screen each have. */
typedef struct {
    GtkWidget *speed, *speed_v, *breath_box, *breath, *breath_v, *bright, *bright_v;
    GtkWidget *view_at, *model, *move, *spin, *spin_v, *scale, *scale_v, *model2, *look, *place_v, *room_v, *light_v; /* a 3D model's */
} ShowRows;
/* How a 3D model is set up: as shown, and as config.ini has it. own: some of it is the lock screen's alone. */
typedef struct { char id[PATH_LEN]; int v[SET_KEYS], kept[SET_KEYS]; bool own; } ModelPose;
typedef enum { V_DESKTOP, V_RULES, V_APPS, V_ROT, V_SCENES, V_CLOCK, V_PLACE, V_ROOMS, V_APPSET, V_LOCK, VIEWS } View;

static const char *const kFilters[] = {"All", "Animated", "Videos", "Pictures", "Scenes", "3D", "Steam", "Community"};
static const char *const kTabs[] = {"Desktop", "Lock screen"};
static const char *const kFpsLabel[] = {"15", "30", "60", "Screen"};
static const int kFps[] = {15, 30, 60, FPS_SCREEN};
static const char *const kQuality[] = {"Full", "Half"};
static const char *const kBreath[] = {"Calm", "Box", "4-7-8"}; /* lw.h, Breath */
static const char *const kBreathSay[] = {"In 5 s, out 5 s", "In, hold, out, hold: 4 s each", "In 4 s, hold 7 s, out 8 s"};
static const char *const kClock[] = {"Off", "Bold", "Thin", "Hands", "Small"}; /* clockface.h, ClockStyle */
static const char *const kFit[] = {"Cover", "Contain", "Stretch"};
static const char *const kOrder[] = {"In order", "Shuffle"};
static const struct { int minutes; const char *label, *brief; } kEvery[] = {
    {5, "5 minutes", "Every 5 min"}, {15, "15 minutes", "Every 15 min"}, {30, "30 minutes", "Every 30 min"},
    {60, "1 hour", "Every hour"}, {180, "3 hours", "Every 3 hours"}, {1440, "1 day", "Every day"}, {0, "Each sign-in", "Each sign-in"}};

typedef struct {
    GtkWidget *box, *pic, *dot, *check, *remove, *name, *kind, *sub;
    char id[PATH_LEN];  /* a wallpaper; "" for the add and share tiles */
    int g;              /* community cards: which item, else -1 */
    bool model;         /* the add tile for 3D models */
} Card;

/* What the desktop shows: kept for undoing a removal. */
typedef struct { char current[PATH_LEN]; int n; char id[SCREEN_MAX][SCREEN_ID], wall[SCREEN_MAX][PATH_LEN]; } Shown;

static struct {
    Config c;                   /* config.ini as last read */
    int lock;
    bool quiet;                 /* the widgets are being set, not used */
    GtkApplication *app;
    GtkWidget *win, *side, *left, *library, *lib_scroll, *community, *com_scroll, *com_text, *com_retry, *com_hint;
    GtkWidget *steam, *steam_scroll, *steam_text, *steam_hint; /* Wallpaper Engine's wallpapers from Steam */
    GtkWidget *filter[COUNT(kFilters)], *tab[2], *gear, *screens;
    Filter show;
    View view, before_appset, before_model; /* before_model: the tab that "Position & Rotation" or "Scene" was opened from */
    int screen;                 /* 0: all, else S.ids[screen - 1] */
    char ids[SCREEN_MAX][SCREEN_ID];
    int nscreens;
    char *lib_sig;              /* the library as the cards show it */
    /* Desktop */
    GtkWidget *badge, *badge_dot, *type, *title, *pause, *stop;
    ShowRows rows[2];           /* the desktop's and the lock screen's (lock_tab) */
    int show_moved;             /* whose slider moved last */
    GtkWidget *author, *author_rows, *author_reset, *rules_v, *rot_v;
    guint slide;                /* a slider moved: saved when it rests a moment */
    Props props;
    char props_page[PATH_LEN];
    guint props_sig;
    GtkWidget **prop_row, **prop_val;
    int prop_moved;             /* the author's slider waiting to be saved, or -1 */
    /* a 3D model, for the desktop and for the lock screen */
    ModelPose pose[2];
    bool pose_moved, pose_keys, pose_lock; /* a slider moved, or the keys turn it: saved when that rests. pose_lock: for the lock screen */
    GtkWidget *place[5], *place_v[5], *place_reset, *place_at, *rooms, *rooms_at;
    /* Clock */
    GtkWidget *clock_v, *clock_style, *clock_box, *clock_map, *clock_reset, *clock_size, *clock_size_v;
    bool size_moved;            /* its size waits to be saved (slide) */
    struct { int n, on; char id[SCREEN_MAX][SCREEN_ID]; GdkRectangle at[SCREEN_MAX]; } map; /* the screens on its picture */
    GdkRectangle clock_r;       /* the clock there */
    bool clock_held, clock_keys; /* being dragged; moved with the keys, not saved yet */
    double clock_dx, clock_dy;  /* from the pointer to its middle */
    /* Playback rules and the panels it opens */
    GtkWidget *covered, *battery, *apps_v, *fps, *fit_box, *fit, *quality_box, *quality, *scenes_row, *scenes_v, *web_box, *web_net, *web_sound, *web_song;
    GtkWidget *apps_list, *apps_add, *rot_on, *rot_every, *rot_order, *rot_count, *rot_clear, *rot_hint;
    int drawn_fps, draw_w, draw_h; /* what the engine draws, while it is shown here */
    GtkWidget *own;  /* the switch for the wallpaper's own sound */
    GtkWidget *song; /* the same switch as media, on the main panel for scenes with a place for the song */
    GtkWidget *ultra, *sound, *media, *autostart, *updates, *update_v;
    GtkWidget *lock_title, *lock_hint, *lock_same, *lock_follow;
    /* the bottom line */
    GtkWidget *status, *undo_b, *crash_b, *crash_no, *new_b;
    EngineState state;
    long mem_kb;
    int ticks, checking;        /* checking: 0 not asked, 1 asking, 2 up to date, 3 couldn't */
    char crash[80];
    struct { bool on, lock; char path[PATH_LEN]; int index, rot; Shown before, after; } undo;
    /* pictures of the wallpapers */
    GQueue *want;
    GHashTable *thumbs, *names; /* id -> cairo surface, or NULL once tried */
    bool drawing;
    /* the community gallery */
    int gstate;                 /* 0 not loaded, 1 loading, 2 here, else why not (GALLERY_…) */
    GalleryItem items[GALLERY_MAX];
    int gcount, installing;
    /* the Steam page: read from Steam's folders, nothing of it is saved */
    GFileMonitor *steam_watch[8];
    char *steam_sig;            /* the wallpapers its cards show */
    guint steam_soon, steam_look; /* a read, and a look at what is in view, that are due */
    bool steam_busy, steam_more; /* being read; to be read again after that */
    bool adding;
} S = {.prop_moved = -1, .installing = -1};

/* The preview of a 3D model: livewall-model draws it (view_sync). */
static struct {
    GtkWidget *box, *frame, *area, *icon, *reset, *spin, *big, *hint, *wide;
    GtkWidget *at;              /* the panel, or the library's place (wide), that it is in now; NULL: no model is shown */
    bool large;
    Frames f;
    guint watch, tick;
    char id[PATH_LEN], words[MODEL_WORDS]; /* what it shows, and how */
    int look, speed, w, h;
    bool on, failed, dirty, waiting; /* dirty: the picture is out of date; waiting: a new one was asked for */
    int asked;
    double time;
    gint64 last;
    float mouse[2];
    cairo_surface_t *pic;
    char moves_of[PATH_LEN];    /* the model that "moves" is about: it has an animation of its own */
    bool moves, told;
    bool round;                 /* once around, to look at it */
    double spun;
    int held;                   /* the mouse button that turns or moves it */
    bool moving;
    double x, y;                /* where it was pressed, and how the model stood then */
    ModelPose from;
} P = {.f = FRAMES_NONE};

static void refresh(void);
static void show_view(View v);
static void pick(const char *id);
static void rebuild_library(void);

/* ---- small helpers ------------------------------------------------------- */

static Config *edit(void)
{
    S.lock = config_lock();
    config_load(&S.c);
    return &S.c;
}

static void saved(bool reload)
{
    config_save(&S.c);
    config_unlock(S.lock);
    if (reload) engine_signal(SIGHUP);
    S.undo.on = false; /* any change ends the Undo of a removal */
    refresh();
}

static void css(GtkWidget *w, const char *name) { gtk_style_context_add_class(gtk_widget_get_style_context(w), name); }
static void css_set(GtkWidget *w, const char *name, bool on)
{
    GtkStyleContext *c = gtk_widget_get_style_context(w);
    if (on) gtk_style_context_add_class(c, name);
    else gtk_style_context_remove_class(c, name);
}
static void set_shown(GtkWidget *w, bool on) { gtk_widget_set_visible(w, on); }
static void set_label(GtkWidget *l, const char *t) { if (strcmp(gtk_label_get_text(GTK_LABEL(l)), t)) gtk_label_set_text(GTK_LABEL(l), t); }
static void set_name(GtkWidget *w, const char *t) { atk_object_set_name(gtk_widget_get_accessible(w), t); }
static void add(GtkWidget *box, GtkWidget *w) { gtk_box_pack_start(GTK_BOX(box), w, FALSE, FALSE, 0); }

/* For screen readers, which don't notice the bottom line changing. */
static void announce(const char *t)
{
    AtkObject *a = gtk_widget_get_accessible(S.win);
    if (g_signal_lookup("notification", G_OBJECT_TYPE(a))) g_signal_emit_by_name(a, "notification", t);
    else if (g_signal_lookup("announcement", G_OBJECT_TYPE(a))) g_signal_emit_by_name(a, "announcement", t);
}

static bool ask(GtkMessageType type, const char *title, const char *text, const char *yes)
{
    GtkWidget *d = gtk_message_dialog_new(GTK_WINDOW(S.win), GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT, type, GTK_BUTTONS_NONE, "%s", title);
    gtk_message_dialog_format_secondary_text(GTK_MESSAGE_DIALOG(d), "%s", text);
    gtk_window_set_title(GTK_WINDOW(d), "livewall");
    if (yes) gtk_dialog_add_buttons(GTK_DIALOG(d), "_Cancel", GTK_RESPONSE_CANCEL, yes, GTK_RESPONSE_OK, NULL);
    else gtk_dialog_add_button(GTK_DIALOG(d), "_OK", GTK_RESPONSE_CANCEL);
    gtk_dialog_set_default_response(GTK_DIALOG(d), GTK_RESPONSE_CANCEL);
    bool ok = gtk_dialog_run(GTK_DIALOG(d)) == GTK_RESPONSE_OK;
    gtk_widget_destroy(d);
    return ok;
}
static void tell(const char *title, const char *text) { ask(GTK_MESSAGE_INFO, title, text, NULL); }

static void open_uri(const char *uri)
{
    if (getenv("LW_TEST_OPEN")) { g_print("open: %s\n", uri); return; } /* tests read the address instead */
    GError *e = NULL;
    if (!gtk_show_uri_on_window(GTK_WINDOW(S.win), uri, GDK_CURRENT_TIME, &e)) {
        tell("Couldn't open this address", uri);
        g_clear_error(&e);
    }
}

static void open_folder(const char *dir)
{
    char *uri = g_filename_to_uri(dir, NULL, NULL);
    if (uri) open_uri(uri);
    g_free(uri);
}

static bool builtin(const char *id) { return !strncmp(id, "builtin:", 8); }

static const char *file_name(const char *path)
{
    const char *n = strrchr(path, '/');
    return n && n[1] ? n + 1 : path;
}

/* A built-in's own name, the title of the package a file came from, or the
   file's name without its ending. */
static const char *wall_name(const char *id)
{
    char *n = g_hash_table_lookup(S.names, id), title[256];
    if (n) return n;
    const Builtin *b = builtin_find(id);
    Kind k = kind_of(id);
    if (b) n = g_strdup(b->name);
    else if (k != KIND_CUSTOM_SHADER && k != KIND_UNKNOWN && import_title(id, title, sizeof title)) n = g_utf8_make_valid(title, -1);
    else {
        char *all = g_filename_display_basename(id), *dot = all[0] ? strrchr(all + 1, '.') : NULL;
        if (dot) *dot = 0;
        n = all;
    }
    g_hash_table_insert(S.names, g_strdup(id), n);
    return n;
}

static const char *type_label(const char *id)
{
    const Builtin *b = builtin_find(id);
    if (b && b->interactive) return "Interactive";
    switch (kind_of(id)) {
    case KIND_SHADER: return "Animated";
    case KIND_CUSTOM_SHADER: return "Yours";
    case KIND_WEB: return "Web page";
    case KIND_SCENE: return "Scene";
    case KIND_MODEL: return "3D model";
    case KIND_MEDIA: return media_kind(id) == MEDIA_VIDEO ? "Video" : media_kind(id) == MEDIA_GIF ? "GIF" : "Picture";
    default: return "";
    }
}

static const char *type_icon(const char *id)
{
    switch (kind_of(id)) {
    case KIND_WEB: return "web-browser-symbolic";
    case KIND_MEDIA: return media_kind(id) == MEDIA_VIDEO ? "video-x-generic-symbolic" : "image-x-generic-symbolic";
    default: return "applications-graphics-symbolic";
    }
}

static const char *screen_id(void) { return S.screen > 0 && S.screen <= S.nscreens ? S.ids[S.screen - 1] : NULL; }
static const char *desk_wall(void)
{
    const char *w = screen_id() ? screen_wall_of(&S.c, screen_id()) : NULL;
    return w ? w : S.c.current;
}
/* The tab a view belongs to. */
static View tab_of(View v)
{
    if (v == V_APPSET) v = S.before_appset;
    if (v == V_PLACE || v == V_ROOMS) v = S.before_model;
    return v;
}
static bool lock_tab(void) { return tab_of(S.view) == V_LOCK; }
static const char *shown_wall(void) { return lock_tab() && S.c.lock[0] ? S.c.lock : desk_wall(); }

/* ---- the engine ---------------------------------------------------------- */

static void engine_ended(GPid pid, gint status, gpointer began)
{
    g_spawn_close_pid(pid);
    if (WIFEXITED(status) && WEXITSTATUS(status) && g_get_monotonic_time() - *(gint64 *)began < 10 * G_USEC_PER_SEC)
        tell("The wallpaper couldn't start",
             "livewall can't draw behind the desktop here. It works on X11 desktops (Cinnamon, MATE, Xfce) and on Wayland desktops "
             "such as KDE Plasma, Sway and Hyprland. GNOME doesn't let apps draw behind the windows.\n\n"
             "The reason is in livewall.log (Open folder).");
    g_free(began);
}

static void own_session(gpointer d) { (void)d; setsid(); } /* the wallpaper stays when this window closes */

static void run_detached(char **argv, GChildWatchFunc ended)
{
    GPid pid;
    GError *e = NULL;
    if (g_spawn_async(NULL, argv, NULL, G_SPAWN_SEARCH_PATH | G_SPAWN_DO_NOT_REAP_CHILD | G_SPAWN_STDOUT_TO_DEV_NULL | G_SPAWN_STDERR_TO_DEV_NULL,
                      own_session, NULL, &pid, &e)) {
        gint64 *began = g_new(gint64, 1);
        *began = g_get_monotonic_time();
        g_child_watch_add(pid, ended, began);
    } else {
        tell("livewall wasn't found", "The Settings window needs livewall itself, which comes in the same download. Keep the files in one folder.");
        g_error_free(e);
    }
}

static void engine_start(void)
{
    char *argv[] = {(char *)sibling("livewall"), NULL};
    if (!engine_pid(NULL)) run_detached(argv, engine_ended);
}

/* What livewall and the programs it started use, shared memory counted once. */
static long memory_of(pid_t pid, int depth)
{
    char path[64], line[256], *kids;
    long kb = 0, part = 0, n;
    snprintf(path, sizeof path, "/proc/%d/smaps_rollup", (int)pid);
    FILE *f = fopen(path, "r");
    while (f && fgets(line, sizeof line, f)) if (sscanf(line, "Pss: %ld", &n) == 1) kb = n;
    if (f) fclose(f);
    if (!kb) { /* a sandboxed helper may not let itself be looked at that closely */
        snprintf(path, sizeof path, "/proc/%d/status", (int)pid);
        f = fopen(path, "r");
        while (f && fgets(line, sizeof line, f))
            if (sscanf(line, "RssAnon: %ld", &n) == 1 || sscanf(line, "RssShmem: %ld", &n) == 1) part += n;
        if (f) fclose(f);
        kb = part;
    }
    snprintf(path, sizeof path, "/proc/%d/task", (int)pid);
    GDir *d = depth < 8 ? g_dir_open(path, 0, NULL) : NULL;
    for (const char *t; d && (t = g_dir_read_name(d)); ) {
        char *file = g_strdup_printf("%s/%s/children", path, t);
        if (g_file_get_contents(file, &kids, NULL, NULL)) {
            for (char *p = kids, *e; (n = strtol(p, &e, 10)) > 0; p = e) kb += memory_of((pid_t)n, depth + 1);
            g_free(kids);
        }
        g_free(file);
    }
    if (d) g_dir_close(d);
    return kb;
}

/* ---- pictures of the wallpapers ------------------------------------------ */

static cairo_surface_t *load_picture(const char *path)
{
    GdkPixbuf *raw = gdk_pixbuf_new_from_file(path, NULL), *b;
    if (!raw) return NULL;
    int w = gdk_pixbuf_get_width(raw), h = gdk_pixbuf_get_height(raw);
    double k = MAX((double)THUMB_W / w, (double)THUMB_H / h); /* fills the card, the middle kept */
    b = gdk_pixbuf_new(GDK_COLORSPACE_RGB, TRUE, 8, THUMB_W, THUMB_H);
    gdk_pixbuf_scale(raw, b, 0, 0, THUMB_W, THUMB_H, (THUMB_W - w * k) / 2, (THUMB_H - h * k) / 2, k, k, GDK_INTERP_BILINEAR);
    cairo_surface_t *s = gdk_cairo_surface_create_from_pixbuf(b, 2, NULL);
    g_object_unref(b);
    g_object_unref(raw);
    return s;
}

/* A card's picture: as wide as the card, its height always 10/16 of that. An
   image until the picture is there: the icon of its kind. */
typedef GtkImage CardPic;
typedef GtkImageClass CardPicClass;
G_DEFINE_TYPE(CardPic, card_pic, GTK_TYPE_IMAGE)

static GtkSizeRequestMode pic_mode(GtkWidget *w) { (void)w; return GTK_SIZE_REQUEST_HEIGHT_FOR_WIDTH; }
static void pic_width(GtkWidget *w, int *min, int *want) { (void)w; *min = *want = THUMB_W / 2; }
static void pic_height_for(GtkWidget *w, int width, int *min, int *want) { (void)w; *min = *want = width * THUMB_H / THUMB_W; }
static void pic_height(GtkWidget *w, int *min, int *want) { pic_height_for(w, THUMB_W / 2, min, want); }

static gboolean pic_draw(GtkWidget *w, cairo_t *g)
{
    cairo_surface_t *s = g_object_get_data(G_OBJECT(w), "picture");
    if (!s) return GTK_WIDGET_CLASS(card_pic_parent_class)->draw(w, g);
    double x = gtk_widget_get_allocated_width(w), y = gtk_widget_get_allocated_height(w), r = 4, k = MAX(x / (THUMB_W / 2), y / (THUMB_H / 2));
    cairo_arc(g, x - r, r, r, -G_PI / 2, 0);
    cairo_arc(g, x - r, y - r, r, 0, G_PI / 2);
    cairo_arc(g, r, y - r, r, G_PI / 2, G_PI);
    cairo_arc(g, r, r, r, G_PI, 3 * G_PI / 2);
    cairo_close_path(g);
    cairo_translate(g, (x - k * THUMB_W / 2) / 2, (y - k * THUMB_H / 2) / 2); /* fills it, the middle kept */
    cairo_scale(g, k, k);
    cairo_set_source_surface(g, s, 0, 0); /* the surface is twice its size, for sharp screens */
    cairo_pattern_set_extend(cairo_get_source(g), CAIRO_EXTEND_PAD);
    cairo_fill(g);
    return FALSE;
}

static void card_pic_class_init(CardPicClass *c)
{
    GtkWidgetClass *w = GTK_WIDGET_CLASS(c);
    w->get_request_mode = pic_mode;
    w->get_preferred_width = pic_width;
    w->get_preferred_height = pic_height;
    w->get_preferred_height_for_width = pic_height_for;
    w->draw = pic_draw;
}
static void card_pic_init(CardPic *p) { (void)p; }

static Card *card_of(GtkWidget *child) { return child ? g_object_get_data(G_OBJECT(child), "card") : NULL; }

static void put_picture(Card *c, cairo_surface_t *s)
{
    g_object_set_data_full(G_OBJECT(c->pic), "picture", cairo_surface_reference(s), (GDestroyNotify)cairo_surface_destroy);
    gtk_widget_queue_draw(c->pic);
    css_set(c->pic, "blank", false);
}

static void thumb_ready(const char *id, const char *file)
{
    cairo_surface_t *s = load_picture(file);
    g_hash_table_insert(S.thumbs, g_strdup(id), s);
    GtkWidget *grids[] = {S.library, S.steam};
    for (int i = 0; s && i < 2; i++) {
        GList *all = gtk_container_get_children(GTK_CONTAINER(grids[i]));
        for (GList *l = all; l; l = l->next) {
            Card *c = card_of(l->data);
            if (c && !strcmp(c->id, id)) put_picture(c, s);
        }
        g_list_free(all);
    }
}

static void thumb_next(void);
typedef struct { char *id, *file; } ThumbJob;

static void thumb_done(GObject *p, GAsyncResult *r, gpointer data)
{
    ThumbJob *j = data;
    char tmp[PATH_LEN + 160];
    snprintf(tmp, sizeof tmp, "%s.new", j->file);
    if (g_subprocess_wait_check_finish(G_SUBPROCESS(p), r, NULL)) rename(tmp, j->file);
    else unlink(tmp);
    thumb_ready(j->id, j->file);
    g_free(j->id);
    g_free(j->file);
    g_free(j);
    S.drawing = false;
    thumb_next();
}

/* The next picture that is wanted, from the cache or drawn by livewall. */
static void thumb_next(void)
{
    char *id;
    while (!S.drawing && (id = g_queue_pop_head(S.want))) {
        char src[PATH_LEN], dir[PATH_LEN], key[PATH_LEN + 96];
        struct stat st = {0};
        Kind k = kind_of(id);
        bool ok = !g_hash_table_contains(S.thumbs, id);
        g_strlcpy(src, id, sizeof src);
        if (KIND_IN_PAGE(k)) ok = ok && import_preview(id, src, sizeof src); /* its package's own picture */
        else ok = ok && k != KIND_UNKNOWN;
        if (ok && !builtin(src)) ok = !stat(src, &st);
        if (ok && user_dir("XDG_CACHE_HOME", ".cache", "livewall/thumbnails", dir, sizeof dir)) {
            snprintf(key, sizeof key, "%s|%lld|%lld|%s", src, (long long)st.st_mtime, (long long)st.st_size, builtin(src) ? LW_VERSION : "");
            char *sum = g_compute_checksum_for_string(G_CHECKSUM_SHA256, key, -1), *file = g_strdup_printf("%s/%.32s.png", dir, sum);
            g_free(sum);
            if (!access(file, R_OK)) { thumb_ready(id, file); g_free(file); }
            else {
                char *tmp = g_strconcat(file, ".new", NULL);
                const char *at = breathes(src) ? "4.5" : kind_of(src) != KIND_MEDIA ? "9" : media_kind(src) == MEDIA_VIDEO ? "1" : "0";
                GSubprocess *p = g_subprocess_new(G_SUBPROCESS_FLAGS_STDOUT_SILENCE | G_SUBPROCESS_FLAGS_STDERR_SILENCE, NULL,
                                                  sibling("livewall"), "-snapshot", src, tmp, at, G_STRINGIFY(THUMB_W) "x" G_STRINGIFY(THUMB_H), "first", NULL);
                if (p) {
                    ThumbJob *j = g_new(ThumbJob, 1);
                    *j = (ThumbJob){g_strdup(id), file};
                    S.drawing = true;
                    g_subprocess_wait_check_async(p, NULL, thumb_done, j);
                    g_object_unref(p);
                } else g_free(file);
                g_free(tmp);
            }
        } else if (!g_hash_table_contains(S.thumbs, id)) g_hash_table_insert(S.thumbs, g_strdup(id), NULL);
        g_free(id);
    }
}

/* ---- cards --------------------------------------------------------------- */

static GtkWidget *text_label(const char *t, const char *style)
{
    GtkWidget *l = gtk_label_new(t);
    gtk_label_set_xalign(GTK_LABEL(l), 0);
    if (style) css(l, style);
    return l;
}

static void card_free(gpointer c) { g_free(c); }

/* A tile of the library or the gallery. */
static Card *card_new(const char *icon, const char *name, const char *kind, bool two_lines)
{
    Card *c = g_new0(Card, 1);
    c->g = -1;
    c->box = gtk_flow_box_child_new();
    g_object_set_data_full(G_OBJECT(c->box), "card", c, card_free);
    css(c->box, "card");
    GtkWidget *v = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4), *over = gtk_overlay_new(), *h = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    c->pic = g_object_new(card_pic_get_type(), "icon-name", icon, "icon-size", GTK_ICON_SIZE_DND, NULL);
    css(c->pic, "blank");
    gtk_container_add(GTK_CONTAINER(over), c->pic);
    c->dot = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0); /* in use */
    c->check = gtk_image_new_from_icon_name("object-select-symbolic", GTK_ICON_SIZE_MENU); /* in the Change wallpaper list */
    gtk_widget_set_halign(c->dot, GTK_ALIGN_END);
    gtk_widget_set_halign(c->check, GTK_ALIGN_START);
    GtkWidget *marks[] = {c->dot, c->check};
    for (int i = 0; i < 2; i++) {
        css(marks[i], i ? "mark" : "inuse");
        gtk_widget_set_valign(marks[i], GTK_ALIGN_START);
        gtk_widget_set_no_show_all(marks[i], TRUE);
        gtk_overlay_add_overlay(GTK_OVERLAY(over), marks[i]);
        gtk_overlay_set_overlay_pass_through(GTK_OVERLAY(over), marks[i], TRUE);
    }
    gtk_box_pack_start(GTK_BOX(v), over, FALSE, FALSE, 0);
    c->name = text_label(name, NULL);
    gtk_label_set_ellipsize(GTK_LABEL(c->name), PANGO_ELLIPSIZE_END);
    gtk_label_set_width_chars(GTK_LABEL(c->name), 6); gtk_label_set_max_width_chars(GTK_LABEL(c->name), 6); /* a long name is cut short, not a wider card */
    c->kind = text_label(kind, "faint");
    gtk_box_pack_start(GTK_BOX(h), c->name, TRUE, TRUE, 0);
    gtk_box_pack_end(GTK_BOX(h), c->kind, FALSE, FALSE, 0);
    add(v, h);
    if (two_lines) {
        c->sub = text_label("", "faint");
        gtk_label_set_ellipsize(GTK_LABEL(c->sub), PANGO_ELLIPSIZE_END);
        gtk_label_set_width_chars(GTK_LABEL(c->sub), 6); gtk_label_set_max_width_chars(GTK_LABEL(c->sub), 6);
        add(v, c->sub);
    }
    gtk_container_add(GTK_CONTAINER(c->box), v);
    g_object_set_data(G_OBJECT(c->box), "over", over);
    return c;
}

/* Lights up the tile under the pointer (and shows its remove button). */
static gboolean grid_hover(GtkWidget *grid, GdkEvent *e, gpointer d)
{
    (void)d;
    static GtkWidget *lit; /* only compared, and cleared by its own weak pointer */
    GtkWidget *now = NULL;
    if (e->type == GDK_LEAVE_NOTIFY && e->crossing.detail == GDK_NOTIFY_INFERIOR) return FALSE; /* onto the remove button */
    if (e->type == GDK_MOTION_NOTIFY) now = GTK_WIDGET(gtk_flow_box_get_child_at_pos(GTK_FLOW_BOX(grid), (int)e->motion.x, (int)e->motion.y));
    if (now == lit) return FALSE;
    if (lit) {
        gtk_widget_unset_state_flags(lit, GTK_STATE_FLAG_PRELIGHT);
        g_object_remove_weak_pointer(G_OBJECT(lit), (gpointer *)&lit);
    }
    lit = now;
    if (lit) {
        g_object_add_weak_pointer(G_OBJECT(lit), (gpointer *)&lit);
        gtk_widget_set_state_flags(lit, GTK_STATE_FLAG_PRELIGHT, FALSE);
    }
    return FALSE;
}

static GtkWidget *grid_new(GCallback activated)
{
    GtkWidget *g = gtk_flow_box_new();
    gtk_flow_box_set_selection_mode(GTK_FLOW_BOX(g), GTK_SELECTION_NONE); /* a click uses the wallpaper; the one in use is marked */
    gtk_flow_box_set_homogeneous(GTK_FLOW_BOX(g), TRUE);
    gtk_flow_box_set_column_spacing(GTK_FLOW_BOX(g), 10);
    gtk_flow_box_set_row_spacing(GTK_FLOW_BOX(g), 10);
    gtk_flow_box_set_max_children_per_line(GTK_FLOW_BOX(g), 12);
    gtk_widget_set_valign(g, GTK_ALIGN_START);
    gtk_container_set_border_width(GTK_CONTAINER(g), 14);
    gtk_widget_add_events(g, GDK_POINTER_MOTION_MASK | GDK_LEAVE_NOTIFY_MASK);
    g_signal_connect(g, "motion-notify-event", G_CALLBACK(grid_hover), NULL);
    g_signal_connect(g, "leave-notify-event", G_CALLBACK(grid_hover), NULL);
    g_signal_connect(g, "child-activated", activated, NULL);
    return g;
}

/* ---- using, adding and removing wallpapers ------------------------------- */

static void set_wall(Config *c, const char *id)
{
    if (screen_id()) screen_put(c, screen_id(), strcmp(id, c->current) ? id : NULL, S.ids, S.nscreens);
    else { g_strlcpy(c->current, id, sizeof c->current); c->screen_count = 0; } /* all screens show it */
}

static void rot_toggle(Config *c, const char *id)
{
    int at = rot_index(c, id);
    if (at >= 0) {
        memmove(c->rot[at], c->rot[at + 1], (size_t)(c->rot_count - at - 1) * PATH_LEN);
        c->rot_count--;
    } else if (c->rot_count < ROT_MAX) g_strlcpy(c->rot[c->rot_count++], id, PATH_LEN);
}

static bool page_ok(const char *id)
{
    char why[512];
    if (kind_of(id) != KIND_WEB || page_usable(why, sizeof why)) return true;
    why[0] = g_ascii_toupper(why[0]);
    tell("livewall can't show this one yet", why);
    return false;
}

/* A click on a wallpaper. */
static void pick(const char *asked)
{
    char id[PATH_LEN];
    g_strlcpy(id, asked, sizeof id); /* the card may go while this runs */
    if (!page_ok(id)) return;
    Config *c = edit();
    if (lock_tab()) {
        g_strlcpy(c->lock, id, sizeof c->lock);
        saved(false); /* read by the next lock */
    } else if (S.view == V_ROT) {
        rot_toggle(c, id);
        saved(true);
    } else {
        set_wall(c, id);
        saved(true);
        if (S.view != V_DESKTOP) show_view(V_DESKTOP);
        engine_start();
    }
}

static void display_get(const Config *c, Shown *d)
{
    memcpy(d->current, c->current, sizeof d->current);
    d->n = c->screen_count;
    memcpy(d->id, c->screen_id, sizeof d->id);
    memcpy(d->wall, c->screen_wall, sizeof d->wall);
}

static bool display_same(const Shown *a, const Shown *b)
{
    bool same = a->n == b->n && !strcmp(a->current, b->current);
    for (int i = 0; same && i < a->n; i++) same = !strcmp(a->id[i], b->id[i]) && !strcmp(a->wall[i], b->wall[i]);
    return same;
}

/* Removing happens at once, with Undo at the bottom until the next change. No
   file is deleted: only the entry goes, and the settings that pointed at it. */
static void remove_wall(const char *asked)
{
    char id[PATH_LEN], *said;
    int at = -1;
    g_strlcpy(id, asked, sizeof id);
    Config *c = edit();
    for (int i = 0; i < c->lib_count; i++) if (!strcmp(c->lib[i], id)) at = i;
    if (at < 0) { config_unlock(S.lock); refresh(); return; }
    g_strlcpy(S.undo.path, id, sizeof S.undo.path);
    S.undo.index = at;
    S.undo.rot = rot_index(c, id);
    S.undo.lock = !strcmp(c->lock, id);
    display_get(c, &S.undo.before);
    if (!strcmp(c->current, id)) g_strlcpy(c->current, g_builtins[0].id, sizeof c->current);
    for (int i = c->screen_count; i-- > 0; ) /* a screen of its own showing it shows what the others show */
        if (!strcmp(c->screen_wall[i], id) || !strcmp(c->screen_wall[i], c->current)) screen_put(c, c->screen_id[i], NULL, S.ids, S.nscreens);
    if (S.undo.lock) c->lock[0] = 0;
    if (S.undo.rot >= 0) rot_toggle(c, id);
    memmove(c->lib[at], c->lib[at + 1], (size_t)(c->lib_count - at - 1) * PATH_LEN);
    c->lib_count--;
    display_get(c, &S.undo.after);
    saved(true);
    S.undo.on = true;
    refresh();
    said = g_strdup_printf("%s removed. Press Ctrl+Z to undo.", wall_name(id));
    announce(said);
    g_free(said);
}

static void undo(void)
{
    static Shown now;
    if (!S.undo.on) return;
    const char *id = S.undo.path;
    Config *c = edit();
    int n = c->lib_count;
    if (lib_add(c, id) && c->lib_count > n) { /* added last: back to its place */
        int at = MIN(S.undo.index, n);
        memmove(c->lib[at + 1], c->lib[at], (size_t)(n - at) * PATH_LEN);
        g_strlcpy(c->lib[at], id, PATH_LEN);
    }
    display_get(c, &now);
    if (display_same(&now, &S.undo.after)) { /* unless the desktop has been changed since */
        memcpy(c->current, S.undo.before.current, sizeof c->current);
        c->screen_count = S.undo.before.n;
        memcpy(c->screen_id, S.undo.before.id, sizeof c->screen_id);
        memcpy(c->screen_wall, S.undo.before.wall, sizeof c->screen_wall);
    }
    if (S.undo.rot >= 0 && rot_index(c, id) < 0 && c->rot_count < ROT_MAX) {
        int at = MIN(S.undo.rot, c->rot_count);
        memmove(c->rot[at + 1], c->rot[at], (size_t)(c->rot_count - at) * PATH_LEN);
        g_strlcpy(c->rot[at], id, PATH_LEN);
        c->rot_count++;
    }
    if (S.undo.lock && !c->lock[0]) g_strlcpy(c->lock, id, sizeof c->lock);
    saved(true);
    char *said = g_strdup_printf("%s is back", wall_name(id));
    announce(said);
    g_free(said);
}

/* Adding. Looking into packages can mean unpacking an archive, so a worker
   does it; the questions and the changes come after, here. */
typedef struct { GPtrArray *paths, *files; int skipped; char what[256], why[256]; } AddJob;

/* Said now, not after it was chosen. */
static bool model_ok(const char *path, char *why, size_t cap)
{
    char *argv[] = {(char *)sibling("livewall"), "-check", (char *)path, NULL}, *out = NULL;
    int status = 0;
    if (!g_spawn_sync(NULL, argv, NULL, G_SPAWN_SEARCH_PATH | G_SPAWN_STDERR_TO_DEV_NULL, NULL, NULL, &out, NULL, &status, NULL)) return true; /* the wallpaper itself will say */
    bool ok = WIFEXITED(status) && !WEXITSTATUS(status);
    if (!ok) g_strlcpy(why, out && *out ? g_strchomp(out) : "it couldn't be read", cap);
    g_free(out);
    return ok;
}

static void add_look(AddJob *j, const char *path, bool deeper)
{
    char file[PATH_LEN], why[256];
    ImportResult r = import_resolve(path, file, sizeof file, why, sizeof why);
    if (r == IMPORT_NONE && g_file_test(path, G_FILE_TEST_IS_DIR)) {
        /* not a wallpaper's folder itself: perhaps a folder of them, such as Steam's */
        GDir *d = deeper ? g_dir_open(path, 0, NULL) : NULL;
        for (const char *n; d && (n = g_dir_read_name(d)); ) {
            char *sub = g_build_filename(path, n, NULL);
            if (n[0] != '.' && g_file_test(sub, G_FILE_TEST_IS_DIR)) add_look(j, sub, false);
            g_free(sub);
        }
        if (d) g_dir_close(d);
        return;
    }
    if (r == IMPORT_OK) g_ptr_array_add(j->files, g_strdup(file));
    else if (r == IMPORT_NONE && kind_of(path) != KIND_UNKNOWN && strlen(path) < PATH_LEN && !strpbrk(path, "\r\n")
             && (kind_of(path) != KIND_MODEL || model_ok(path, why, sizeof why))) g_ptr_array_add(j->files, g_strdup(path));
    else if (!j->skipped++) {
        g_strlcpy(j->what, file_name(path), sizeof j->what);
        g_strlcpy(j->why, r == IMPORT_NONE && kind_of(path) != KIND_MODEL ? "it isn't a kind of file livewall can show" : why, sizeof j->why);
    }
}

static void add_work(GTask *t, gpointer src, gpointer data, GCancellable *c)
{
    (void)src; (void)c;
    AddJob *j = data;
    int empty = 0;
    for (guint i = 0; i < j->paths->len; i++) {
        guint had = j->files->len;
        int skipped = j->skipped;
        add_look(j, j->paths->pdata[i], true);
        if (had == j->files->len && skipped == j->skipped && !empty++) { /* a folder with nothing in it */
            j->skipped++;
            if (j->skipped == 1) {
                g_strlcpy(j->what, file_name(j->paths->pdata[i]), sizeof j->what);
                g_strlcpy(j->why, "no wallpaper was found in this folder", sizeof j->why);
            }
        }
    }
    g_task_return_boolean(t, TRUE);
}

/* Web pages cost more than livewall's own kinds: said first, once per batch. */
static bool page_allowed(const char *file)
{
    char *title = g_strdup_printf("%s is a web page wallpaper, made for another app", wall_name(file));
    bool ok = ask(GTK_MESSAGE_QUESTION, title,
                  "livewall shows it with WebKitGTK, the web browser part many Linux apps share. It uses much more memory than "
                  "livewall's own wallpapers while the page is on screen.\n\n"
                  "A web page also runs its own code, inside the browser's safety limits. It stays offline unless you turn on "
                  "\"Let it use the internet\". Only use pages you trust.\n\n"
                  "You can see what the wallpaper uses at the bottom of this window.",
                  "_Add it");
    g_free(title);
    return ok;
}

static gboolean scroll_end(gpointer d)
{
    (void)d;
    GtkAdjustment *a = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(S.lib_scroll));
    gtk_adjustment_set_value(a, gtk_adjustment_get_upper(a));
    return G_SOURCE_REMOVE;
}

static void library_full(void)
{
    char *t = g_strdup_printf("Your library holds %d wallpapers. Remove one you don't use, then try again.", LIB_MAX);
    tell("Your library is full", t);
    g_free(t);
}

static void add_done(GObject *o, GAsyncResult *r, gpointer data)
{
    (void)o; (void)r;
    AddJob *j = data;
    int may = -1, added = 0, full = 0; /* web pages: not asked yet */
    char first[PATH_LEN] = "";
    S.adding = false;
    for (guint i = 0; i < j->files->len; i++) { /* ask before the lock is held */
        const char *f = j->files->pdata[i];
        if (kind_of(f) != KIND_WEB || may >= 0) continue;
        may = page_ok(f) && page_allowed(f);
    }
    Config *c = edit();
    for (guint i = 0; i < j->files->len; i++) {
        const char *f = j->files->pdata[i];
        if (kind_of(f) == KIND_WEB && !may) continue;
        if (!lib_add(c, f)) { full++; continue; }
        if (!added++) g_strlcpy(first, f, sizeof first);
    }
    if (added && !lock_tab()) set_wall(c, first); /* the first one shows right away */
    else if (added) g_strlcpy(c->lock, first, sizeof c->lock);
    if (added) {
        saved(true);
        if (S.show != F_MODELS || kind_of(first) != KIND_MODEL) gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(S.filter[F_ALL]), TRUE);
        g_timeout_add(100, scroll_end, NULL); /* where the new ones are, once they have a place */
        if (!lock_tab()) engine_start();
    } else { config_unlock(S.lock); refresh(); }
    if (full) library_full();
    if (j->skipped) {
        char *t = j->skipped == 1 ? g_strdup_printf("livewall can't show %s", j->what)
                                  : g_strdup_printf("%d of these can't be shown. The first is %s", j->skipped, j->what);
        char *b = g_strdup_printf("%c%s.%s%s", g_ascii_toupper(j->why[0]), j->why + 1, added ? "\n\nThe others were added." : "",
                                  kind_of(j->what) == KIND_MODEL ? "" /* else a package from another app */
                                  : "\n\nlivewall shows video, GIF, picture, web page and scene wallpapers from Wallpaper Engine and Lively.");
        tell(t, b);
        g_free(t);
        g_free(b);
    }
    g_ptr_array_free(j->paths, TRUE);
    g_ptr_array_free(j->files, TRUE);
    g_free(j);
}

/* paths: strings this takes over. */
static void add_paths(GPtrArray *paths)
{
    if (S.adding || !paths->len) { g_ptr_array_free(paths, TRUE); return; }
    AddJob *j = g_new0(AddJob, 1);
    j->paths = paths;
    j->files = g_ptr_array_new_with_free_func(g_free);
    S.adding = true;
    refresh();
    GTask *t = g_task_new(NULL, NULL, add_done, j);
    g_task_set_task_data(t, j, NULL);
    g_task_run_in_thread(t, add_work);
    g_object_unref(t);
}

static void add_filter(GtkFileChooser *d, const char *name, const char *const *ends)
{
    GtkFileFilter *f = gtk_file_filter_new();
    gtk_file_filter_set_name(f, name);
    for (; *ends; ends++) { /* "*.mp4" in any mix of capitals */
        GString *p = g_string_new(**ends == '.' ? "*" : "");
        for (const char *s = *ends; *s; s++) {
            if (g_ascii_isalpha(*s)) g_string_append_printf(p, "[%c%c]", g_ascii_tolower(*s), g_ascii_toupper(*s));
            else g_string_append_c(p, *s);
        }
        gtk_file_filter_add_pattern(f, p->str);
        g_string_free(p, TRUE);
    }
    gtk_file_chooser_add_filter(d, f);
}

static void choose(bool folder)
{
    bool model = !folder && S.show == F_MODELS;
    GtkFileChooserNative *n = gtk_file_chooser_native_new(folder ? "Add a wallpaper's folder" : model ? "Import 3D models" : "Add wallpapers", GTK_WINDOW(S.win),
                                                          folder ? GTK_FILE_CHOOSER_ACTION_SELECT_FOLDER : GTK_FILE_CHOOSER_ACTION_OPEN, "_Add", "_Cancel");
    GtkFileChooser *d = GTK_FILE_CHOOSER(n);
    char ws[PATH_LEN];
    gtk_file_chooser_set_select_multiple(d, TRUE);
    if (!model && import_workshop_dir(ws, sizeof ws)) gtk_file_chooser_add_shortcut_folder(d, ws, NULL);
    if (model) add_filter(d, "3D models (GLB)", (const char *const[]){".glb", NULL}); /* the first one is the one in use */
    if (!folder) {
        add_filter(d, "Wallpapers", (const char *const[]){".mp4", ".m4v", ".mov", ".mkv", ".webm", ".wmv", ".avi", ".gif", ".png", ".jpg", ".jpeg", ".bmp",
                                                          ".webp", ".avif", ".jxl", ".hlsl", ".fx", ".glsl", ".frag", ".html", ".htm", ".glb", "project.json",
                                                          "LivelyInfo.json", ".zip", ".rar", ".7z", NULL});
        add_filter(d, "Videos", (const char *const[]){".mp4", ".m4v", ".mov", ".mkv", ".webm", ".wmv", ".avi", NULL});
        add_filter(d, "Pictures and GIFs", (const char *const[]){".gif", ".png", ".jpg", ".jpeg", ".bmp", ".webp", ".avif", ".jxl", NULL});
        add_filter(d, "Shaders (GLSL, HLSL)", (const char *const[]){".glsl", ".frag", ".hlsl", ".fx", NULL});
        add_filter(d, "Wallpaper Engine and Lively", (const char *const[]){"project.json", "LivelyInfo.json", ".zip", ".rar", ".7z", NULL});
        add_filter(d, "Web pages", (const char *const[]){".html", ".htm", NULL});
        if (!model) add_filter(d, "3D models (GLB)", (const char *const[]){".glb", NULL});
    }
    if (gtk_native_dialog_run(GTK_NATIVE_DIALOG(n)) == GTK_RESPONSE_ACCEPT) {
        GPtrArray *a = g_ptr_array_new_with_free_func(g_free);
        GSList *all = gtk_file_chooser_get_filenames(d);
        for (GSList *l = all; l; l = l->next) g_ptr_array_add(a, l->data);
        g_slist_free(all);
        add_paths(a);
    }
    g_object_unref(n);
}

static void dropped(GtkWidget *w, GdkDragContext *ctx, int x, int y, GtkSelectionData *data, guint info, guint time, gpointer d)
{
    (void)w; (void)ctx; (void)x; (void)y; (void)info; (void)time; (void)d;
    char **uris = gtk_selection_data_get_uris(data);
    GPtrArray *a = g_ptr_array_new_with_free_func(g_free);
    for (int i = 0; uris && uris[i]; i++) {
        char *p = g_filename_from_uri(uris[i], NULL, NULL);
        if (p) g_ptr_array_add(a, p);
    }
    g_strfreev(uris);
    add_paths(a);
}

/* ---- the library --------------------------------------------------------- */

static void on_remove(GtkButton *b, gpointer child) { (void)b; remove_wall(card_of(child)->id); }
static void on_menu_remove(GtkMenuItem *m, gpointer id) { (void)m; remove_wall(id); }
static void on_choose_folder(GtkButton *b, gpointer d) { (void)b; (void)d; choose(true); }

static void on_card(GtkFlowBox *f, GtkFlowBoxChild *child, gpointer d)
{
    (void)f; (void)d;
    Card *c = card_of(GTK_WIDGET(child));
    if (c->id[0]) pick(c->id);
    else choose(false);
}

/* The menu of a card the user added: right click, the Menu key or Shift+F10. */
static bool card_menu(GtkWidget *child, GdkEvent *e)
{
    Card *c = card_of(child);
    if (!c || !c->id[0] || builtin(c->id) || c->g >= 0) return false;
    GtkWidget *m = gtk_menu_new(), *i = gtk_menu_item_new_with_label("Remove from the library");
    g_signal_connect_data(i, "activate", G_CALLBACK(on_menu_remove), g_strdup(c->id), (GClosureNotify)(void (*)(void))g_free, 0);
    gtk_menu_shell_append(GTK_MENU_SHELL(m), i);
    gtk_menu_attach_to_widget(GTK_MENU(m), child, NULL);
    g_signal_connect(m, "selection-done", G_CALLBACK(gtk_widget_destroy), NULL);
    gtk_widget_show_all(m);
    if (e) gtk_menu_popup_at_pointer(GTK_MENU(m), e);
    else gtk_menu_popup_at_widget(GTK_MENU(m), child, GDK_GRAVITY_CENTER, GDK_GRAVITY_NORTH_WEST, NULL);
    return true;
}

static gboolean grid_press(GtkWidget *g, GdkEventButton *e, gpointer d)
{
    (void)d;
    if (e->type != GDK_BUTTON_PRESS || e->button != GDK_BUTTON_SECONDARY) return FALSE;
    return card_menu(GTK_WIDGET(gtk_flow_box_get_child_at_pos(GTK_FLOW_BOX(g), (int)e->x, (int)e->y)), (GdkEvent *)e);
}

static gboolean grid_popup(GtkWidget *g, gpointer d)
{
    (void)d;
    return card_menu(gtk_container_get_focus_child(GTK_CONTAINER(g)), NULL);
}

static gboolean passes_filter(GtkFlowBoxChild *child, gpointer d)
{
    (void)d;
    Card *c = card_of(GTK_WIDGET(child));
    if (c && !c->id[0]) return c->model == (S.show == F_MODELS); /* the two add tiles */
    if (!c) return TRUE;
    Kind k = kind_of(c->id);
    switch (S.show) {
    case F_ANIMATED: return k == KIND_SHADER || k == KIND_CUSTOM_SHADER;
    case F_VIDEOS: return media_kind(c->id) == MEDIA_VIDEO;
    case F_PICTURES: return k == KIND_MEDIA && media_kind(c->id) != MEDIA_VIDEO;
    case F_SCENES: return k == KIND_SCENE;
    case F_MODELS: return k == KIND_MODEL;
    default: return TRUE;
    }
}

static void library_card(const char *id)
{
    Card *c = card_new(type_icon(id), wall_name(id), type_label(id), false);
    g_strlcpy(c->id, id, sizeof c->id);
    gtk_widget_set_tooltip_text(c->name, wall_name(id));
    if (!builtin(id)) {
        GtkWidget *b = c->remove = gtk_button_new_from_icon_name("window-close-symbolic", GTK_ICON_SIZE_MENU);
        char *say = g_strdup_printf("Remove %s", wall_name(id));
        css(b, "remove");
        gtk_widget_set_halign(b, GTK_ALIGN_START);
        gtk_widget_set_valign(b, GTK_ALIGN_START);
        gtk_widget_set_can_focus(b, FALSE); /* the keyboard has Delete, on the card */
        gtk_widget_set_tooltip_text(b, "Remove (Delete)");
        set_name(b, say);
        g_free(say);
        g_signal_connect(b, "clicked", G_CALLBACK(on_remove), c->box);
        gtk_overlay_add_overlay(GTK_OVERLAY(g_object_get_data(G_OBJECT(c->box), "over")), b);
    }
    cairo_surface_t *s = g_hash_table_lookup(S.thumbs, id);
    if (s) put_picture(c, s);
    else if (!g_hash_table_contains(S.thumbs, id)) g_queue_push_tail(S.want, g_strdup(id));
    gtk_container_add(GTK_CONTAINER(S.library), c->box);
}

/* The last one of the library; or the first among the 3D models, where it is about those. */
static void add_tile(bool model)
{
    Card *c = g_new0(Card, 1);
    c->g = -1;
    c->model = model;
    c->box = gtk_flow_box_child_new();
    g_object_set_data_full(G_OBJECT(c->box), "card", c, card_free);
    css(c->box, "card");
    css(c->box, "tile");
    GtkWidget *v = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2), *l;
    const char *say = model ? "Import 3D model" : "Add wallpaper";
    gtk_widget_set_valign(v, GTK_ALIGN_CENTER);
    add(v, gtk_image_new_from_icon_name("list-add-symbolic", GTK_ICON_SIZE_LARGE_TOOLBAR));
    add(v, gtk_label_new(say));
    l = gtk_label_new(model ? "or drop .glb files here" : "or drop files or folders here");
    gtk_label_set_line_wrap(GTK_LABEL(l), TRUE);
    gtk_label_set_max_width_chars(GTK_LABEL(l), 18);
    gtk_label_set_justify(GTK_LABEL(l), GTK_JUSTIFY_CENTER);
    css(l, "faint");
    add(v, l);
    if (!model) { /* a model is one file */
        GtkWidget *b = gtk_button_new_with_label("Choose a folder\xE2\x80\xA6");
        gtk_button_set_relief(GTK_BUTTON(b), GTK_RELIEF_NONE);
        gtk_widget_set_halign(b, GTK_ALIGN_CENTER);
        css(b, "link");
        set_name(b, "Add a wallpaper's folder");
        g_signal_connect(b, "clicked", G_CALLBACK(on_choose_folder), NULL);
        add(v, b);
    }
    gtk_container_add(GTK_CONTAINER(c->box), v);
    if (model) gtk_widget_set_size_request(c->box, -1, THUMB_H / 2 + 38); /* as a card with a picture, also when it is alone */
    set_name(c->box, say);
    gtk_container_add(GTK_CONTAINER(S.library), c->box);
}

static void rebuild_library(void)
{
    GString *sig = g_string_new("");
    for (int i = 0; i < S.c.lib_count; i++) g_string_append_printf(sig, "%s\n", S.c.lib[i]);
    if (S.lib_sig && !strcmp(sig->str, S.lib_sig)) { g_string_free(sig, TRUE); return; }
    g_free(S.lib_sig);
    S.lib_sig = g_string_free(sig, FALSE);
    GtkWidget *had = gtk_container_get_focus_child(GTK_CONTAINER(S.library));
    int focus = had ? gtk_flow_box_child_get_index(GTK_FLOW_BOX_CHILD(had)) : -1;
    gtk_container_foreach(GTK_CONTAINER(S.library), (GtkCallback)(void (*)(void))gtk_widget_destroy, NULL);
    add_tile(true);
    for (int i = 0; i < g_builtin_count; i++) library_card(g_builtins[i].id);
    for (int i = 0; i < S.c.lib_count; i++) if (S.c.lib[i][0]) library_card(S.c.lib[i]);
    add_tile(false);
    gtk_widget_show_all(S.library);
    for (GtkFlowBoxChild *n; focus >= 0; focus--) /* the same place, or the nearest before it */
        if ((n = gtk_flow_box_get_child_at_index(GTK_FLOW_BOX(S.library), focus)) && gtk_widget_get_child_visible(GTK_WIDGET(n))) {
            gtk_widget_grab_focus(GTK_WIDGET(n));
            break;
        }
    thumb_next();
}

/* Marks the wallpaper in use, and those in the list while that panel is open. */
static void mark_cards(GtkWidget *grid)
{
    const char *now = shown_wall();
    GList *all = gtk_container_get_children(GTK_CONTAINER(grid));
    for (GList *l = all; l; l = l->next) {
        Card *c = card_of(l->data);
        if (!c->id[0]) continue;
        bool used = !strcmp(c->id, now), rot = S.view == V_ROT, in = rot && rot_index(&S.c, c->id) >= 0;
        css_set(c->box, "current", used);
        set_shown(c->dot, used);
        set_shown(c->check, in);
        if (c->remove) set_shown(c->remove, !rot);
        char *kind = g_ascii_strdown(gtk_label_get_text(GTK_LABEL(c->kind)), -1);
        char *say = g_strdup_printf("%s, %s%s%s", gtk_label_get_text(GTK_LABEL(c->name)), kind, used ? ", in use" : "",
                                    !rot ? "" : in ? ", in the list" : ", not in the list");
        set_name(c->box, say);
        g_free(say);
        g_free(kind);
    }
    g_list_free(all);
}

/* ---- the Steam page ------------------------------------------------------- */

typedef struct { char *file, *title; gint64 when; } SteamItem;
typedef struct { GArray *items; int cant, dirs; char dir[8][PATH_LEN]; } SteamJob;

static int steam_newer(const void *a, const void *b)
{
    gint64 x = ((const SteamItem *)a)->when, y = ((const SteamItem *)b)->when;
    return x < y ? 1 : x > y ? -1 : strcmp(((const SteamItem *)a)->file, ((const SteamItem *)b)->file);
}

/* Worker: what is in Steam's folders, newest first. */
static void steam_work(GTask *t, gpointer src, gpointer data, GCancellable *cancel)
{
    (void)src; (void)cancel;
    SteamJob *j = data;
    char file[PATH_LEN], title[256], why[256];
    j->dirs = import_workshop_dirs(j->dir, 8);
    for (int d = 0; d < j->dirs; d++) {
        GDir *g = g_dir_open(j->dir[d], 0, NULL);
        for (const char *n; g && (n = g_dir_read_name(g)); ) {
            struct stat st;
            char *sub = g_build_filename(j->dir[d], n, NULL);
            if (!n[strspn(n, "0123456789")] && !stat(sub, &st) && S_ISDIR(st.st_mode)) { /* Steam names them by number */
                if (import_resolve(sub, file, sizeof file, why, sizeof why) == IMPORT_OK) {
                    SteamItem it = {g_strdup(file), NULL, st.st_mtime};
                    if (import_title(file, title, sizeof title)) it.title = g_utf8_make_valid(title, -1);
                    g_array_append_val(j->items, it);
                } else j->cant++;
            }
            g_free(sub);
        }
        if (g) g_dir_close(g);
    }
    g_array_sort(j->items, steam_newer);
    g_task_return_boolean(t, TRUE);
}

/* Pictures for the cards in view, before any others that are waiting; those
   far away give theirs back, since hundreds would take a lot of memory. */
static gboolean steam_view(gpointer d)
{
    (void)d;
    S.steam_look = 0;
    if (!S.win || S.show != F_STEAM) return G_SOURCE_REMOVE;
    GtkAdjustment *a = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(S.steam_scroll));
    double top = gtk_adjustment_get_value(a), page = gtk_adjustment_get_page_size(a);
    GList *all = gtk_container_get_children(GTK_CONTAINER(S.steam));
    for (GList *l = g_list_last(all); l; l = l->prev) { /* from the end, as each goes to the front of the queue */
        Card *c = card_of(l->data);
        GtkAllocation r;
        gtk_widget_get_allocation(c->box, &r);
        if (r.height <= 1) continue; /* no place yet */
        bool has = g_object_get_data(G_OBJECT(c->pic), "picture") != NULL;
        GList *waits = has ? NULL : g_queue_find_custom(S.want, c->id, (GCompareFunc)strcmp);
        if (waits) { /* asked for when it was in view */
            g_free(waits->data);
            g_queue_delete_link(S.want, waits);
        }
        if (r.y + r.height > top - page / 2 && r.y < top + page * 1.5) {
            cairo_surface_t *s = g_hash_table_lookup(S.thumbs, c->id);
            if (!has && s) put_picture(c, s);
            else if (!has && !g_hash_table_contains(S.thumbs, c->id)) g_queue_push_head(S.want, g_strdup(c->id));
        } else if (has && (r.y + r.height < top - page * 2 || r.y > top + page * 3)) {
            bool lib = false;
            for (int i = 0; i < S.c.lib_count; i++) lib = lib || !strcmp(S.c.lib[i], c->id);
            if (lib) continue;
            cairo_surface_t *s = g_hash_table_lookup(S.thumbs, c->id);
            g_object_set_data(G_OBJECT(c->pic), "picture", NULL);
            css_set(c->pic, "blank", true);
            g_hash_table_remove(S.thumbs, c->id);
            if (s) cairo_surface_destroy(s);
        }
    }
    g_list_free(all);
    thumb_next();
    return G_SOURCE_REMOVE;
}
static void steam_moved(GtkAdjustment *a, gpointer d) { (void)a; (void)d; if (!S.steam_look) S.steam_look = g_timeout_add(50, steam_view, NULL); }

static void steam_load(void);
static gboolean steam_now(gpointer d) { (void)d; S.steam_soon = 0; if (S.win) steam_load(); return G_SOURCE_REMOVE; }
/* Steam writes a wallpaper in many steps: read once it has been quiet a moment. */
static void steam_changed(GFileMonitor *m, GFile *a, GFile *b, GFileMonitorEvent e, gpointer d)
{
    (void)m; (void)a; (void)b; (void)e; (void)d;
    if (S.steam_soon) g_source_remove(S.steam_soon);
    S.steam_soon = g_timeout_add(2000, steam_now, NULL);
}

static void steam_done(GObject *o, GAsyncResult *r, gpointer data)
{
    (void)o; (void)r;
    SteamJob *j = data;
    S.steam_busy = false;
    if (S.win) {
        GString *sig = g_string_new("");
        for (guint i = 0; i < j->items->len; i++) g_string_append_printf(sig, "%s\n", g_array_index(j->items, SteamItem, i).file);
        if (!S.steam_sig || strcmp(S.steam_sig, sig->str)) {
            GtkWidget *had = gtk_container_get_focus_child(GTK_CONTAINER(S.steam));
            char *focus = had ? g_strdup(card_of(had)->id) : NULL;
            gtk_container_foreach(GTK_CONTAINER(S.steam), (GtkCallback)(void (*)(void))gtk_widget_destroy, NULL);
            for (guint i = 0; i < j->items->len; i++) {
                SteamItem *it = &g_array_index(j->items, SteamItem, i);
                if (it->title && !g_hash_table_contains(S.names, it->file)) g_hash_table_insert(S.names, g_strdup(it->file), g_strdup(it->title));
                Card *c = card_new(type_icon(it->file), wall_name(it->file), type_label(it->file), false);
                g_strlcpy(c->id, it->file, sizeof c->id);
                gtk_widget_set_tooltip_text(c->name, wall_name(it->file));
                gtk_container_add(GTK_CONTAINER(S.steam), c->box);
                gtk_widget_show_all(c->box);
                if (focus && !strcmp(focus, c->id)) gtk_widget_grab_focus(c->box);
            }
            g_free(focus);
            mark_cards(S.steam);
            g_free(S.steam_sig);
            S.steam_sig = g_string_free(sig, FALSE);
        } else g_string_free(sig, TRUE);
        bool any = j->items->len > 0;
        char *hint = j->cant ? g_strdup_printf("From Wallpaper Engine's Workshop on Steam. New ones you subscribe to show up here by themselves. %d%s can't be shown here.",
                                               j->cant, j->cant == 1 ? "" : " more")
                             : g_strdup("From Wallpaper Engine's Workshop on Steam. New ones you subscribe to show up here by themselves.");
        set_label(S.steam_hint, hint);
        g_free(hint);
        set_label(S.steam_text, j->cant ? "None of your Steam wallpapers is of a kind livewall can show. It shows videos, pictures, web pages and scenes, not programs."
                                        : "Nothing here yet. Subscribe to a wallpaper in Wallpaper Engine's Workshop on Steam, and it shows up here once Steam has downloaded it.");
        set_shown(S.steam, any);
        set_shown(S.steam_hint, any);
        set_shown(S.steam_text, !any);
        set_shown(S.filter[F_STEAM], j->dirs > 0);
        if (!j->dirs && S.show == F_STEAM) gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(S.filter[F_ALL]), TRUE);
        for (int i = 0; i < 8; i++) {
            g_clear_object(&S.steam_watch[i]);
            if (i >= j->dirs) continue;
            GFile *f = g_file_new_for_path(j->dir[i]);
            if ((S.steam_watch[i] = g_file_monitor_directory(f, G_FILE_MONITOR_WATCH_MOVES, NULL, NULL)))
                g_signal_connect(S.steam_watch[i], "changed", G_CALLBACK(steam_changed), NULL);
            g_object_unref(f);
        }
        steam_moved(NULL, NULL);
        if (S.steam_more) { S.steam_more = false; steam_load(); }
    }
    for (guint i = 0; i < j->items->len; i++) {
        g_free(g_array_index(j->items, SteamItem, i).file);
        g_free(g_array_index(j->items, SteamItem, i).title);
    }
    g_array_free(j->items, TRUE);
    g_free(j);
}

static void steam_load(void)
{
    if (S.steam_busy) { S.steam_more = true; return; }
    SteamJob *j = g_new0(SteamJob, 1);
    j->items = g_array_new(FALSE, FALSE, sizeof(SteamItem));
    S.steam_busy = true;
    GTask *t = g_task_new(NULL, NULL, steam_done, j);
    g_task_set_task_data(t, j, NULL);
    g_task_run_in_thread(t, steam_work);
    g_object_unref(t);
}

/* Back at this window, perhaps from Steam: a folder may be there that wasn't. */
static void view_sync(void);
static void on_active(GObject *w, GParamSpec *p, gpointer d)
{
    (void)p; (void)d;
    if (gtk_window_is_active(GTK_WINDOW(w))) { steam_load(); P.failed = false; }
    view_sync();
}

/* A click: into the library, as wallpapers in use are, and used. Steam's file stays where it is. */
static void on_steam(GtkFlowBox *f, GtkFlowBoxChild *child, gpointer d)
{
    (void)f; (void)d;
    char id[PATH_LEN];
    bool have = false;
    g_strlcpy(id, card_of(GTK_WIDGET(child))->id, sizeof id); /* the card may go while a question is open */
    for (int i = 0; i < S.c.lib_count; i++) have = have || !strcmp(S.c.lib[i], id);
    if (!have) {
        if (!page_ok(id) || (kind_of(id) == KIND_WEB && !page_allowed(id))) return;
        bool room = lib_add(edit(), id);
        if (room) saved(false);
        else config_unlock(S.lock);
        if (!room) { library_full(); return; }
    }
    pick(id);
}

/* ---- the community gallery ----------------------------------------------- */

static void community_state(void)
{
    bool here = S.gstate == 2;
    set_label(S.com_text, S.gstate == GALLERY_UNREACHED ? "Couldn't reach the gallery. Check your internet connection and try again."
                        : S.gstate == GALLERY_BAD_SIGNATURE ? "The gallery's list doesn't carry the right signature, so nothing from it is shown. Please try again later."
                        : S.gstate == GALLERY_NO_CHECKER ? "The gallery needs GnuTLS (libgnutls30 or gnutls), which checks its signature. Install it and try again."
                        : "Loading the gallery\xE2\x80\xA6");
    set_shown(S.com_text, !here);
    set_shown(S.com_retry, S.gstate < 0);
    set_shown(S.community, here);
    set_shown(S.com_hint, here);
}

static Card *community_card(int i)
{
    GtkFlowBoxChild *b = gtk_flow_box_get_child_at_index(GTK_FLOW_BOX(S.community), i);
    return b ? card_of(GTK_WIDGET(b)) : NULL;
}

static void community_sub(int i, bool failed)
{
    const GalleryItem *it = &S.items[i];
    Card *c = community_card(i);
    char *t = S.installing == i ? g_strdup("Downloading\xE2\x80\xA6") : failed ? g_strdup("Download failed: click to try again")
              : it->likes ? g_strdup_printf("by %s \xC2\xB7 \xE2\x99\xA5 %u", it->author, it->likes) : g_strdup_printf("by %s", it->author);
    if (c) { set_label(c->sub, t); css_set(c->sub, "bad", failed); gtk_widget_set_tooltip_text(c->sub, t); }
    g_free(t);
}

typedef struct { int n; GalleryItem items[GALLERY_MAX]; } FetchJob;
typedef struct { int i; char *file; } PreviewMsg;

static gboolean preview_here(gpointer data)
{
    PreviewMsg *m = data;
    Card *c = m->i < S.gcount ? community_card(m->i) : NULL;
    cairo_surface_t *s = c ? load_picture(m->file) : NULL;
    if (s) { put_picture(c, s); cairo_surface_destroy(s); }
    g_free(m->file);
    g_free(m);
    return G_SOURCE_REMOVE;
}

static gboolean list_here(gpointer data)
{
    FetchJob *j = data;
    S.gstate = j->n < 0 ? j->n : 2;
    S.gcount = MAX(j->n, 0);
    memcpy(S.items, j->items, sizeof S.items);
    lw_log("gallery: %s", j->n < 0 ? (j->n == GALLERY_UNREACHED ? "couldn't be reached" : j->n == GALLERY_BAD_SIGNATURE ? "wrong signature" : "GnuTLS is missing") : "loaded");
    gtk_container_foreach(GTK_CONTAINER(S.community), (GtkCallback)(void (*)(void))gtk_widget_destroy, NULL);
    for (int i = 0; i < S.gcount; i++) {
        const GalleryItem *it = &S.items[i];
        Card *c = card_new("applications-graphics-symbolic", it->name,
                           !strcmp(it->ext, ".hlsl") ? "Animated" : !strcmp(it->ext, ".mp4") ? "Video" : !strcmp(it->ext, ".gif") ? "GIF" : "Picture", true);
        c->g = i;
        gallery_local_path(it, c->id, sizeof c->id);
        gtk_container_add(GTK_CONTAINER(S.community), c->box);
    }
    if (S.gstate == 2) {
        Card *c = card_new("emblem-shared-symbolic", "Share your own", "", true);
        set_label(c->sub, "how to add yours");
        css(c->box, "tile");
        set_name(c->box, "Share your own, how to add yours");
        gtk_container_add(GTK_CONTAINER(S.community), c->box);
    }
    gtk_container_foreach(GTK_CONTAINER(S.community), (GtkCallback)(void (*)(void))gtk_widget_show_all, NULL); /* the grid itself stays out of show_all */
    for (int i = 0; i < S.gcount; i++) community_sub(i, false);
    community_state();
    mark_cards(S.community);
    return G_SOURCE_REMOVE;
}

/* Worker: the list first, then the pictures one by one. */
static gpointer fetch_work(gpointer data)
{
    FetchJob *j = data;
    char file[PATH_LEN];
    j->n = gallery_fetch(j->items, GALLERY_MAX);
    FetchJob *copy = g_memdup2(j, sizeof *j);
    g_idle_add_full(G_PRIORITY_DEFAULT, list_here, copy, g_free);
    for (int i = 0; i < j->n; i++)
        if (gallery_preview(&j->items[i], file, sizeof file)) {
            PreviewMsg *m = g_new(PreviewMsg, 1);
            *m = (PreviewMsg){i, g_strdup(file)};
            g_idle_add(preview_here, m);
        }
    g_free(j);
    return NULL;
}

static void community_load(void)
{
    if (S.gstate == 1) return;
    S.gstate = 1;
    community_state();
    g_thread_unref(g_thread_new("gallery", fetch_work, g_new0(FetchJob, 1)));
}
static void on_retry(GtkButton *b, gpointer d) { (void)b; (void)d; community_load(); }

typedef struct { int i; bool ok; GalleryItem it; } InstallJob;

static gboolean install_here(gpointer data)
{
    InstallJob *j = data;
    char path[PATH_LEN];
    S.installing = -1;
    gallery_local_path(&j->it, path, sizeof path);
    lw_log("gallery: %s %s", j->it.id, j->ok ? "installed" : "could not be downloaded or did not match");
    if (j->i < S.gcount) community_sub(j->i, !j->ok);
    if (j->ok) {
        Config *c = edit();
        bool room = lib_add(c, path);
        if (room) saved(false);
        else config_unlock(S.lock);
        if (room) pick(path);
        else library_full();
    }
    g_free(j);
    return G_SOURCE_REMOVE;
}

static gpointer install_work(gpointer data)
{
    InstallJob *j = data;
    j->ok = gallery_install(&j->it);
    g_idle_add(install_here, j);
    return NULL;
}

static void on_community(GtkFlowBox *f, GtkFlowBoxChild *child, gpointer d)
{
    (void)f; (void)d;
    Card *c = card_of(GTK_WIDGET(child));
    if (c->g < 0) { open_uri(GALLERY_SHARE_URL); return; }
    if (S.installing >= 0) return;
    InstallJob *j = g_new0(InstallJob, 1);
    j->i = S.installing = c->g;
    j->it = S.items[c->g];
    community_sub(c->g, false);
    g_thread_unref(g_thread_new("install", install_work, j));
}

/* ---- the side panels: parts ---------------------------------------------- */

static GtkWidget *para(const char *t, const char *style)
{
    GtkWidget *l = text_label(t, style);
    gtk_label_set_line_wrap(GTK_LABEL(l), TRUE);
    gtk_label_set_line_wrap_mode(GTK_LABEL(l), PANGO_WRAP_WORD_CHAR);
    gtk_label_set_max_width_chars(GTK_LABEL(l), 30);
    return l;
}

static void line(GtkWidget *box) { add(box, gtk_separator_new(GTK_ORIENTATION_HORIZONTAL)); }

static GtkWidget *button(const char *icon, const char *label, GCallback fn)
{
    GtkWidget *b = gtk_button_new_with_mnemonic(label);
    gtk_button_set_image(GTK_BUTTON(b), gtk_image_new_from_icon_name(icon, GTK_ICON_SIZE_BUTTON));
    gtk_button_set_always_show_image(GTK_BUTTON(b), TRUE);
    g_signal_connect(b, "clicked", fn, NULL);
    return b;
}

/* One of a few: buttons side by side (radio buttons underneath, for the
   arrow keys and screen readers). fn gets which one as its data. */
static GtkWidget *segmented(const char *const *labels, int n, GtkWidget **out, const char *name, GCallback fn)
{
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0), *first = NULL;
    css(box, "linked");
    for (int i = 0; i < n; i++) {
        GtkWidget *b = gtk_radio_button_new_with_label_from_widget(GTK_RADIO_BUTTON(first), labels[i]);
        gtk_toggle_button_set_mode(GTK_TOGGLE_BUTTON(b), FALSE);
        if (!first) first = b;
        if (out) out[i] = b;
        if (name) { char *say = g_strdup_printf("%s: %s", name, labels[i]); set_name(b, say); g_free(say); }
        g_signal_connect(b, "toggled", fn, GINT_TO_POINTER(i));
        gtk_box_pack_start(GTK_BOX(box), b, TRUE, TRUE, 0);
    }
    return box;
}

static void segment_set(GtkWidget *box, int i)
{
    GList *all = gtk_container_get_children(GTK_CONTAINER(box));
    GtkWidget *b = g_list_nth_data(all, (guint)i);
    if (b) gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(b), TRUE);
    g_list_free(all);
}

/* Label on the left, control on the right. */
static GtkWidget *row(const char *label, GtkWidget *control)
{
    GtkWidget *h = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8), *l = para(label, NULL);
    gtk_label_set_max_width_chars(GTK_LABEL(l), 22);
    gtk_label_set_mnemonic_widget(GTK_LABEL(l), control); /* says what the control is for, to screen readers */
    gtk_widget_set_valign(control, GTK_ALIGN_CENTER);
    gtk_box_pack_start(GTK_BOX(h), l, TRUE, TRUE, 0);
    gtk_box_pack_end(GTK_BOX(h), control, FALSE, FALSE, 0);
    return h;
}

static GtkWidget *toggle(GtkWidget *box, const char *label, GCallback fn, gpointer data)
{
    GtkWidget *s = gtk_switch_new();
    set_name(s, label);
    g_signal_connect(s, "notify::active", fn, data);
    add(box, row(label, s));
    return s;
}

/* A row that opens a panel: its label, and its value. */
static GtkWidget *link_row(const char *label, GtkWidget **value, GCallback fn, gpointer data)
{
    GtkWidget *b = gtk_button_new(), *h = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8), *l = para(label, NULL);
    gtk_label_set_max_width_chars(GTK_LABEL(l), 18);
    *value = text_label("", "go");
    gtk_label_set_xalign(GTK_LABEL(*value), 1);
    gtk_box_pack_start(GTK_BOX(h), l, TRUE, TRUE, 0);
    gtk_box_pack_end(GTK_BOX(h), *value, FALSE, FALSE, 0);
    gtk_container_add(GTK_CONTAINER(b), h);
    gtk_button_set_relief(GTK_BUTTON(b), GTK_RELIEF_NONE);
    css(b, "row");
    g_object_set_data(G_OBJECT(*value), "row", b);
    g_object_set_data(G_OBJECT(*value), "label", (gpointer)label);
    g_signal_connect(b, "clicked", fn, data);
    return b;
}

static void link_value(GtkWidget *value, const char *t, bool arrow)
{
    char *v = g_strdup_printf("%s%s", t, arrow ? " \xE2\x80\xBA" : "");
    char *say = g_strdup_printf("%s: %s", (const char *)g_object_get_data(G_OBJECT(value), "label"), t);
    set_label(value, v);
    set_name(g_object_get_data(G_OBJECT(value), "row"), say);
    g_free(v);
    g_free(say);
}

/* The wheel over a slider or a list scrolls the panel, as everywhere else in it, and changes nothing. */
static gboolean no_wheel(GtkWidget *w, GdkEvent *e, gpointer d)
{
    (void)e; (void)d;
    g_signal_stop_emission_by_name(w, "scroll-event");
    return FALSE;
}

static GtkWidget *slider(GtkWidget *box, const char *label, double min, double max, double step, GtkWidget **value, GCallback fn, gpointer data)
{
    GtkWidget *v = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0), *h = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8), *l = para(label, NULL);
    GtkWidget *s = gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL, min, max, step);
    gtk_label_set_max_width_chars(GTK_LABEL(l), 22);
    css(l, "faint");
    gtk_scale_set_draw_value(GTK_SCALE(s), FALSE);
    gtk_range_set_increments(GTK_RANGE(s), step, step * 10);
    gtk_label_set_mnemonic_widget(GTK_LABEL(l), s);
    set_name(s, label);
    *value = text_label("", NULL);
    gtk_box_pack_start(GTK_BOX(h), l, TRUE, TRUE, 0);
    gtk_box_pack_end(GTK_BOX(h), *value, FALSE, FALSE, 0);
    add(v, h);
    add(v, s);
    add(box, v);
    g_signal_connect(s, "scroll-event", G_CALLBACK(no_wheel), NULL);
    g_signal_connect(s, "value-changed", fn, data);
    return s;
}

/* to: a View, or where it was opened from: -1 App settings, -2 a 3D model's panels. */
static void on_back(GtkButton *b, gpointer to)
{
    int v = GPOINTER_TO_INT(to);
    (void)b;
    show_view(v == -1 ? S.before_appset : v == -2 ? S.before_model : (View)v);
}
static void on_go(GtkButton *b, gpointer to) { (void)b; show_view((View)GPOINTER_TO_INT(to)); }

static GtkWidget *scrolled(GtkWidget *w)
{
    GtkWidget *s = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(s), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_container_add(GTK_CONTAINER(s), w);
    return s;
}

static GtkWidget *panel_top(const char *title, int back)
{
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8), *head = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_container_set_border_width(GTK_CONTAINER(box), 16);
    if (title) {
        GtkWidget *b = gtk_button_new_with_label("Back");
        gtk_button_set_image(GTK_BUTTON(b), gtk_image_new_from_icon_name("go-previous-symbolic", GTK_ICON_SIZE_BUTTON));
        gtk_button_set_always_show_image(GTK_BUTTON(b), TRUE);
        gtk_widget_set_halign(b, GTK_ALIGN_START);
        g_signal_connect(b, "clicked", G_CALLBACK(on_back), GINT_TO_POINTER(back));
        add(box, b);
        gtk_box_pack_start(GTK_BOX(head), text_label(title, "heading"), TRUE, TRUE, 0);
        add(box, head);
        g_object_set_data(G_OBJECT(box), "head", head); /* for a button beside the title */
    } else gtk_widget_destroy(head);
    return box;
}

static void panel_put(View v, GtkWidget *w)
{
    char name[8];
    snprintf(name, sizeof name, "%d", (int)v);
    gtk_stack_add_named(GTK_STACK(S.side), w, name);
}

/* A new side panel; with a title, one that was opened from another. */
static GtkWidget *panel(View v, const char *title, int back)
{
    GtkWidget *box = panel_top(title, back);
    panel_put(v, scrolled(box));
    return box;
}

/* ---- Desktop: speed, brightness and the wallpaper's own settings --------- */

/* One of the settings that the lock screen can have of its own, as that tab has it. */
static int show_get(const Config *c, bool lock, ShowKey k)
{
    return lock && c->lock_show[k] != SHOW_SAME ? c->lock_show[k] : *config_show((Config *)c, k);
}

/* The lock screen gets one of its own only where it was changed there. */
static void show_set(Config *c, bool lock, ShowKey k, int v)
{
    if (show_get(c, lock, k) != v) *(lock ? &c->lock_show[k] : config_show(c, k)) = v;
}

static void show_speed(const ShowRows *r)
{
    char t[32];
    int speed = (int)gtk_range_get_value(GTK_RANGE(r->speed)), bright = (int)gtk_range_get_value(GTK_RANGE(r->bright));
    snprintf(t, sizeof t, "%d.%02d\xC3\x97", speed / 100, speed % 100);
    set_label(r->speed_v, t);
    snprintf(t, sizeof t, "%d%%", bright);
    set_label(r->bright_v, t);
}

static void prop_keep(int i, const char *lit);
static void pose_keep(bool lock);

/* Saves what the sliders say, once they rest. */
static gboolean slid(gpointer d)
{
    (void)d;
    S.slide = 0;
    if (S.pose_moved) {
        S.pose_moved = false;
        pose_keep(S.pose_lock);
        return G_SOURCE_REMOVE;
    }
    if (S.prop_moved >= 0) {
        int i = S.prop_moved;
        char v[64], lit[PROP_LIT], why[64];
        S.prop_moved = -1;
        g_ascii_dtostr(v, sizeof v, gtk_range_get_value(GTK_RANGE(S.prop_val[i])));
        if (props_parse(&S.props, &S.props.p[i], v, lit, sizeof lit, why, sizeof why)) prop_keep(i, lit);
        return G_SOURCE_REMOVE;
    }
    if (S.size_moved) {
        int size = (int)gtk_range_get_value(GTK_RANGE(S.clock_size));
        S.size_moved = false;
        edit()->clock_size = size;
        saved(true);
        return G_SOURCE_REMOVE;
    }
    bool lock = S.show_moved;
    const ShowRows *r = &S.rows[lock];
    int speed = (int)gtk_range_get_value(GTK_RANGE(r->speed)), bright = (int)gtk_range_get_value(GTK_RANGE(r->bright));
    Config *c = edit();
    show_set(c, lock, SHOW_SPEED, speed);
    show_set(c, lock, SHOW_BRIGHTNESS, bright);
    saved(!lock); /* the lock screen's are read by the next lock */
    return G_SOURCE_REMOVE;
}

static void slide_flush(void)
{
    if (!S.slide) return;
    g_source_remove(S.slide);
    slid(NULL);
}

static void on_slide(GtkRange *r, gpointer d)
{
    bool lock = GPOINTER_TO_INT(d);
    if (S.quiet) return;
    double step = r == GTK_RANGE(S.rows[lock].speed) ? 5 : 1, v = gtk_range_get_value(r), to = round(v / step) * step;
    if (fabs(v - to) > 1e-6) { gtk_range_set_value(r, to); return; }
    show_speed(&S.rows[lock]);
    if (S.pose_moved || S.prop_moved >= 0 || S.size_moved || S.show_moved != lock) slide_flush();
    S.show_moved = lock;
    if (S.slide) g_source_remove(S.slide);
    S.slide = g_timeout_add(120, slid, NULL);
}

static bool same_value(const char *a, const char *b)
{
    char *x, *y;
    if (!strcmp(a, b)) return true;
    double m = g_ascii_strtod(a, &x), n = g_ascii_strtod(b, &y);
    return x != a && y != b && !*x && !*y && m == n;
}

/* Settings that depend on another one come and go; Reset shows when something is changed. */
static void props_update(void)
{
    bool changed = false;
    char lit[PROP_LIT];
    for (int i = 0; i < S.props.count; i++) {
        const Prop *p = &S.props.p[i];
        set_shown(S.prop_row[i], props_shown(&S.c, S.props_page, &S.props, i));
        props_value(&S.c, S.props_page, p, lit, sizeof lit);
        changed |= p->type != PROP_LABEL && !same_value(lit, p->def);
    }
    set_shown(S.author_reset, changed);
}

static void prop_keep(int i, const char *lit)
{
    Config *c = edit();
    const Prop *p = &S.props.p[i];
    bool ok = page_put(c, S.props_page, p->key, same_value(lit, p->def) ? NULL : lit);
    if (!ok) config_load(c);
    S.props_sig = g_str_hash(c->pages); /* these widgets already show it */
    saved(true);
    if (!ok) tell("This can't be kept", "There is no room to keep more settings of web pages and scenes. Reset one you don't use.");
}

/* The value a person gave, checked. */
static bool prop_give(int i, const char *value)
{
    char lit[PROP_LIT], why[512];
    if (props_parse(&S.props, &S.props.p[i], value, lit, sizeof lit, why, sizeof why)) { prop_keep(i, lit); return true; }
    why[0] = g_ascii_toupper(why[0]);
    tell(S.props.p[i].label, why);
    return false;
}

static void prop_number(int i)
{
    char lit[PROP_LIT], v[64], why[64];
    g_ascii_dtostr(v, sizeof v, gtk_range_get_value(GTK_RANGE(S.prop_val[i])));
    if (props_parse(&S.props, &S.props.p[i], v, lit, sizeof lit, why, sizeof why))
        set_label(g_object_get_data(G_OBJECT(S.prop_val[i]), "value"), lit);
}

static void on_prop_slide(GtkRange *r, gpointer d)
{
    int i = GPOINTER_TO_INT(d);
    if (S.quiet) return;
    const Prop *p = &S.props.p[i];
    double v = gtk_range_get_value(r), to = p->step > 0 ? MIN(p->max, p->min + round((v - p->min) / p->step) * p->step) : v;
    if (fabs(v - to) > p->step * 1e-6) { gtk_range_set_value(r, to); return; }
    prop_number(i);
    if (S.slide && S.prop_moved != i) slide_flush();
    if (S.slide) g_source_remove(S.slide);
    S.prop_moved = i;
    S.slide = g_timeout_add(120, slid, NULL);
}

static void on_prop_bool(GtkSwitch *s, GParamSpec *ps, gpointer d) { (void)ps; if (!S.quiet) prop_give(GPOINTER_TO_INT(d), gtk_switch_get_active(s) ? "on" : "off"); }

static gboolean swatch_draw(GtkWidget *w, cairo_t *g, gpointer color)
{
    int x = gtk_widget_get_allocated_width(w), y = gtk_widget_get_allocated_height(w);
    gdk_cairo_set_source_rgba(g, color);
    cairo_rectangle(g, 1, 1, x - 2, y - 2);
    cairo_fill(g);
    gtk_render_frame(gtk_widget_get_style_context(w), g, 0, 0, x, y);
    return TRUE;
}

/* Shows a color on its button: the color, and its number. */
static void color_show(GtkWidget *b, const GdkRGBA *c)
{
    char t[16];
    *(GdkRGBA *)g_object_get_data(G_OBJECT(b), "color") = *c;
    snprintf(t, sizeof t, "#%02X%02X%02X", (int)(c->red * 255 + 0.5), (int)(c->green * 255 + 0.5), (int)(c->blue * 255 + 0.5));
    set_label(g_object_get_data(G_OBJECT(b), "number"), t);
    gtk_widget_queue_draw(b);
}

static void on_prop_color(GtkWidget *b, gpointer d)
{
    int i = GPOINTER_TO_INT(d);
    GtkWidget *ask = gtk_color_chooser_dialog_new(S.props.p[i].label, GTK_WINDOW(S.win));
    gtk_color_chooser_set_use_alpha(GTK_COLOR_CHOOSER(ask), FALSE);
    gtk_color_chooser_set_rgba(GTK_COLOR_CHOOSER(ask), g_object_get_data(G_OBJECT(b), "color"));
    g_object_ref(b); /* the panel may be rebuilt while the dialog is open */
    char *page = g_strdup(S.props_page);
    if (gtk_dialog_run(GTK_DIALOG(ask)) == GTK_RESPONSE_OK && !strcmp(page, S.props_page) && gtk_widget_get_parent(b)) {
        GdkRGBA c;
        gtk_color_chooser_get_rgba(GTK_COLOR_CHOOSER(ask), &c);
        GtkLabel *number = g_object_get_data(G_OBJECT(b), "number");
        char *was = g_strdup(gtk_label_get_text(number));
        color_show(b, &c);
        if (strcmp(was, gtk_label_get_text(number))) prop_give(i, gtk_label_get_text(number)); /* the same color again changes nothing */
        g_free(was);
    }
    g_free(page);
    g_object_unref(b);
    gtk_widget_destroy(ask);
}

static GtkWidget *color_button(const GdkRGBA *c)
{
    GtkWidget *b = gtk_button_new(), *h = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8), *a = gtk_drawing_area_new(), *n = text_label("", NULL);
    GdkRGBA *own = g_new0(GdkRGBA, 1);
    g_object_set_data_full(G_OBJECT(b), "color", own, g_free);
    g_object_set_data(G_OBJECT(b), "number", n);
    gtk_widget_set_size_request(a, 16, 16);
    gtk_widget_set_valign(a, GTK_ALIGN_CENTER);
    css(a, "swatch");
    g_signal_connect(a, "draw", G_CALLBACK(swatch_draw), own);
    add(h, a);
    add(h, n);
    gtk_container_add(GTK_CONTAINER(b), h);
    color_show(b, c);
    return b;
}

static void on_prop_choice(GtkComboBox *b, gpointer d)
{
    int i = GPOINTER_TO_INT(d), n = gtk_combo_box_get_active(b);
    char label[128], lit[PROP_LIT];
    if (S.quiet || n < 0) return;
    if (S.props.p[i].type == PROP_FOLDER) {
        char *t = gtk_combo_box_text_get_active_text(GTK_COMBO_BOX_TEXT(b));
        prop_give(i, t);
        g_free(t);
    } else if (props_choice(&S.props, &S.props.p[i], n, label, sizeof label, lit, sizeof lit)) prop_keep(i, lit); /* by place: two may share a name */
}

static void prop_text_done(GtkEntry *e, int i)
{
    char lit[PROP_LIT], now[PROP_LIT];
    if (S.quiet || i >= S.props.count) return;
    props_value(&S.c, S.props_page, &S.props.p[i], lit, sizeof lit);
    props_text(&S.props, &S.props.p[i], lit, now, sizeof now);
    if (strcmp(now, gtk_entry_get_text(e))) prop_give(i, gtk_entry_get_text(e));
}
static void on_prop_enter(GtkEntry *e, gpointer d) { prop_text_done(e, GPOINTER_TO_INT(d)); }
static gboolean on_prop_leave(GtkWidget *e, GdkEvent *ev, gpointer d) { (void)ev; prop_text_done(GTK_ENTRY(e), GPOINTER_TO_INT(d)); return FALSE; }

static void on_prop_file(GtkButton *b, gpointer d)
{
    int i = GPOINTER_TO_INT(d);
    const Prop *p = &S.props.p[i];
    GtkFileChooserNative *n = gtk_file_chooser_native_new(p->label, GTK_WINDOW(S.win), GTK_FILE_CHOOSER_ACTION_OPEN, "_Choose", "_Cancel");
    if (!strcasecmp(p->filter, "image"))
        add_filter(GTK_FILE_CHOOSER(n), "Pictures", (const char *const[]){".jpg", ".jpeg", ".png", ".gif", ".webp", ".bmp", NULL});
    else if (!strcasecmp(p->filter, "video")) add_filter(GTK_FILE_CHOOSER(n), "Videos", (const char *const[]){".mp4", ".webm", ".mov", NULL});
    if (gtk_native_dialog_run(GTK_NATIVE_DIALOG(n)) == GTK_RESPONSE_ACCEPT) {
        char *f = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(n));
        if (f && prop_give(i, f)) gtk_button_set_label(b, file_name(f));
        g_free(f);
    }
    g_object_unref(n);
}

/* The files a Lively setting offers: those of its folder beside the page. */
static void folder_files(GtkComboBoxText *b, const Prop *p, const char *now)
{
    char *beside = g_path_get_dirname(S.props_page), *dir = g_build_filename(beside, p->folder, NULL);
    char **want = g_strsplit_set(p->filter[0] ? p->filter : "*", "|;", 0);
    GDir *d = g_dir_open(dir, 0, NULL);
    GPtrArray *names = g_ptr_array_new_with_free_func(g_free);
    for (const char *n; d && (n = g_dir_read_name(d)); ) {
        bool ok = false;
        for (int i = 0; want[i] && !ok; i++) ok = !strcmp(want[i], "*.*") || g_pattern_match_simple(want[i], n);
        if (ok && n[0] != '.') g_ptr_array_add(names, g_strdup(n));
    }
    if (d) g_dir_close(d);
    g_ptr_array_sort_with_data(names, (GCompareDataFunc)(void (*)(void))g_strcmp0, NULL);
    for (guint i = 0; i < names->len; i++) {
        gtk_combo_box_text_append_text(b, names->pdata[i]);
        if (!strcmp(names->pdata[i], now)) gtk_combo_box_set_active(GTK_COMBO_BOX(b), (int)i);
    }
    g_ptr_array_free(names, TRUE);
    g_strfreev(want);
    g_free(dir);
    g_free(beside);
}

static GtkWidget *combo_new(void)
{
    GtkWidget *b = gtk_combo_box_text_new();
    GList *cells = gtk_cell_layout_get_cells(GTK_CELL_LAYOUT(b));
    if (cells) g_object_set(cells->data, "ellipsize", PANGO_ELLIPSIZE_END, "width-chars", 11, NULL); /* a long choice doesn't widen the panel */
    g_list_free(cells);
    g_signal_connect(b, "scroll-event", G_CALLBACK(no_wheel), NULL);
    return b;
}

static GtkWidget *prop_widget(int i)
{
    const Prop *p = &S.props.p[i];
    char lit[PROP_LIT], v[PROP_LIT], label[128], one[PROP_LIT];
    gpointer d = GINT_TO_POINTER(i);
    GtkWidget *w = NULL, *value, *box;
    props_value(&S.c, S.props_page, p, lit, sizeof lit);
    props_text(&S.props, p, lit, v, sizeof v);
    switch (p->type) {
    case PROP_LABEL: return para(p->label, "faint");
    case PROP_SLIDER:
        box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
        w = slider(box, p->label, p->min, p->max, p->step > 0 ? p->step : (p->max - p->min) / 100, &value, G_CALLBACK(on_prop_slide), d);
        g_object_set_data(G_OBJECT(w), "value", value);
        gtk_scale_set_digits(GTK_SCALE(w), 6); /* rounded to its own steps, in on_prop_slide */
        gtk_range_set_round_digits(GTK_RANGE(w), -1);
        S.prop_val[i] = w;
        gtk_range_set_value(GTK_RANGE(w), g_ascii_strtod(v, NULL));
        prop_number(i);
        return box;
    case PROP_BOOL:
        w = gtk_switch_new();
        gtk_switch_set_active(GTK_SWITCH(w), !strcmp(v, "on"));
        g_signal_connect(w, "notify::active", G_CALLBACK(on_prop_bool), d);
        break;
    case PROP_COLOR: {
        GdkRGBA c = {0, 0, 0, 1};
        gdk_rgba_parse(&c, v);
        w = color_button(&c);
        g_signal_connect(w, "clicked", G_CALLBACK(on_prop_color), d);
        break;
    }
    case PROP_CHOICE:
    case PROP_FOLDER:
        w = combo_new();
        if (p->type == PROP_FOLDER) folder_files(GTK_COMBO_BOX_TEXT(w), p, v);
        else
            for (int k = 0; props_choice(&S.props, p, k, label, sizeof label, one, sizeof one); k++) {
                gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(w), label[0] ? label : one);
                if (same_value(one, lit)) gtk_combo_box_set_active(GTK_COMBO_BOX(w), k);
            }
        g_signal_connect(w, "changed", G_CALLBACK(on_prop_choice), d);
        break;
    case PROP_FILE:
        w = gtk_button_new_with_label(v[0] ? file_name(v) : "Choose\xE2\x80\xA6");
        gtk_label_set_ellipsize(GTK_LABEL(gtk_bin_get_child(GTK_BIN(w))), PANGO_ELLIPSIZE_MIDDLE);
        gtk_label_set_max_width_chars(GTK_LABEL(gtk_bin_get_child(GTK_BIN(w))), 12);
        g_signal_connect(w, "clicked", G_CALLBACK(on_prop_file), d);
        break;
    default:
        w = gtk_entry_new();
        gtk_entry_set_width_chars(GTK_ENTRY(w), 12);
        gtk_entry_set_text(GTK_ENTRY(w), v);
        g_signal_connect(w, "activate", G_CALLBACK(on_prop_enter), d);
        g_signal_connect(w, "focus-out-event", G_CALLBACK(on_prop_leave), d);
    }
    S.prop_val[i] = w;
    set_name(w, p->label);
    return row(p->label, w);
}

static void props_refresh(void)
{
    const char *page = desk_wall();
    guint sig = g_str_hash(S.c.pages);
    if (!strcmp(page, S.props_page) && sig == S.props_sig) {
        if (S.props.count) props_update();
        return;
    }
    if (S.slide && S.prop_moved >= 0) { /* it was for the page that is going */
        g_source_remove(S.slide);
        S.slide = 0;
    }
    S.prop_moved = -1;
    gtk_container_foreach(GTK_CONTAINER(S.author_rows), (GtkCallback)(void (*)(void))gtk_widget_destroy, NULL);
    props_free(&S.props);
    g_free(S.prop_row);
    g_free(S.prop_val);
    memset(&S.props, 0, sizeof S.props);
    S.prop_row = S.prop_val = NULL;
    g_strlcpy(S.props_page, page, sizeof S.props_page);
    S.props_sig = sig;
    bool any = KIND_IN_PAGE(kind_of(page)) && props_load(S.props_page, &S.props);
    if (any) {
        S.prop_row = g_new0(GtkWidget *, S.props.count);
        S.prop_val = g_new0(GtkWidget *, S.props.count);
        for (int i = 0; i < S.props.count; i++) add(S.author_rows, S.prop_row[i] = prop_widget(i));
        gtk_widget_show_all(S.author_rows);
        props_update();
    } else memset(&S.props, 0, sizeof S.props);
    set_shown(S.author, any);
}

static void on_reset(GtkButton *b, gpointer d)
{
    (void)b; (void)d;
    slide_flush();
    Config *c = edit();
    page_put(c, S.props_page, NULL, NULL);
    saved(true);
}

static gboolean soon(gpointer d) { (void)d; S.ticks = 0; refresh(); return G_SOURCE_REMOVE; }

static void on_pause(GtkButton *b, gpointer d)
{
    (void)b; (void)d;
    engine_signal(S.state == ENGINE_PAUSED ? SIGUSR2 : SIGUSR1);
    g_timeout_add(100, soon, NULL);
}

static void on_stop(GtkButton *b, gpointer d)
{
    (void)b; (void)d;
    if (engine_pid(NULL)) engine_signal(SIGTERM);
    else engine_start();
    g_timeout_add(300, soon, NULL);
}

/* ---- the switches and choices that are one value in config.ini ----------- */

/* data: where in Config the switch's value is. */
static void on_switch(GtkSwitch *s, GParamSpec *p, gpointer at)
{
    (void)p;
    if (S.quiet) return;
    bool on = gtk_switch_get_active(s);
    Config *c = edit();
    *(bool *)((char *)c + GPOINTER_TO_SIZE(at)) = on;
    if (GPOINTER_TO_SIZE(at) == offsetof(Config, rot_on) && on && !c->rot_count) rot_toggle(c, c->current); /* a start: the one showing now */
    if (GPOINTER_TO_SIZE(at) == offsetof(Config, autostart)) set_autostart(on);
    saved(true);
}
#define AT(field) GSIZE_TO_POINTER(offsetof(Config, field))

static bool chosen(GtkWidget *b) { return !S.quiet && gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(b)); }
static void on_breath(GtkWidget *b, gpointer i)
{
    if (!chosen(b)) return;
    bool lock = lock_tab();
    show_set(edit(), lock, SHOW_BREATH, GPOINTER_TO_INT(i));
    saved(!lock);
}

/* ---- a 3D model: how it is set up ------------------------------------------ */

static const struct { int k; const char *label; int step, big; } kPose[] = { /* the sliders of "Position & Rotation" */
    {SET_TURN, "Turn", 1, 15}, {SET_TILT, "Tilt", 1, 15}, {SET_LEAN, "Lean", 1, 15}, {SET_X, "Left or right", 1, 10}, {SET_Y, "Up or down", 1, 10}};
static const char *const kMove[] = {"Static", "Spin", "Mouse"}; /* as ../src/pose.h has these three */
static const char *const kLight3D[] = {"Studio", "Soft", "Dramatic", "Night"};
static const char *const kRoom[] = {"Studio room", "Window light", "Dark corner", "Shelf", "Clay", "Blinds", "Leaves",
                                    "Podium", "Arch", "Water", "Sand", "Gallery", "Sunset lamp"};
static const char *const kLook[LOOKS] = {"Studio", "Dots", "Letters", "Pencil", "Pixels"}; /* lw.h, Look */

static ModelPose *pose(void) { return &S.pose[lock_tab()]; }
static bool is_model(const char *id) { return kind_of(id) == KIND_MODEL; }

static bool pose_placed(const ModelPose *p) /* turned or moved by the user */
{
    for (int k = SET_TURN; k <= SET_Y; k++) if (p->v[k]) return true;
    return false;
}

static void pose_text(int k, int v, char *out, size_t cap)
{
    int a = abs(v);
    const char *sign = v < 0 ? "\xE2\x88\x92" : v > 0 && k != SET_SCALE ? "+" : "";
    if (k == SET_SPIN) snprintf(out, cap, "%s%d.%d\xC3\x97", sign, a / 100, a / 10 % 10);
    else snprintf(out, cap, "%s%d%s", sign, a, k == SET_TURN || k == SET_TILT || k == SET_LEAN ? "\xC2\xB0" : "%");
}

static void view_sync(void);

/* Everything that says how the model of this tab is set up. */
static void pose_show(bool lock)
{
    const ModelPose *p = &S.pose[lock];
    const ShowRows *r = &S.rows[lock];
    char t[32], say[160];
    bool was = S.quiet, studio = show_get(&S.c, lock, SHOW_LOOK) == SET_STUDIO;
    int room = studio ? p->v[SET_ROOM] : 0; /* the other looks have their own background */
    S.quiet = true;
    segment_set(r->move, p->v[SET_MOVE]);
    segment_set(r->look, show_get(&S.c, lock, SHOW_LOOK));
    set_shown(gtk_widget_get_parent(r->spin), p->v[SET_MOVE] == SET_SPINS);
    gtk_range_set_value(GTK_RANGE(r->spin), p->v[SET_SPIN]);
    gtk_range_set_value(GTK_RANGE(r->scale), p->v[SET_SCALE]);
    pose_text(SET_SPIN, p->v[SET_SPIN], t, sizeof t);
    set_label(r->spin_v, t);
    pose_text(SET_SCALE, p->v[SET_SCALE], t, sizeof t);
    set_label(r->scale_v, t);
    link_value(r->place_v, pose_placed(p) ? "Custom" : "Default", true);
    link_value(r->room_v, kRoom[room], true);
    link_value(r->light_v, kLight3D[p->v[SET_LIGHT]], true);
    set_shown(g_object_get_data(G_OBJECT(r->room_v), "row"), studio);
    set_shown(g_object_get_data(G_OBJECT(r->light_v), "row"), !room); /* a scene has its own light */
    if (lock == lock_tab()) {
        for (int i = 0; i < COUNT(kPose); i++) {
            gtk_range_set_value(GTK_RANGE(S.place[i]), p->v[kPose[i].k]);
            pose_text(kPose[i].k, p->v[kPose[i].k], t, sizeof t);
            set_label(S.place_v[i], t);
        }
        set_shown(S.place_reset, pose_placed(p));
        set_shown(P.reset, pose_placed(p));
        GList *all = gtk_container_get_children(GTK_CONTAINER(S.rooms));
        int i = 0;
        for (GList *l = all; l; l = l->next, i++) {
            css_set(l->data, "current", i == room);
            snprintf(say, sizeof say, "%s%s", kRoom[i], i == room ? ", in use" : "");
            set_name(l->data, say);
        }
        g_list_free(all);
        char tilt[32];
        pose_text(SET_TURN, p->v[SET_TURN], t, sizeof t);
        pose_text(SET_TILT, p->v[SET_TILT], tilt, sizeof tilt);
        snprintf(say, sizeof say, "The model, turned %s, tilted %s. The arrow keys turn it, with Shift they move it", t, tilt);
        set_name(P.area, say);
    }
    S.quiet = was;
}

static void pose_set(int k, int v)
{
    int lo, hi;
    model_set_range(k, &lo, &hi);
    pose()->v[k] = CLAMP(v, lo, hi);
}

/* Shows it at once; the file has it once it rests (pose_keep). */
static void pose_moved(void) { pose_show(lock_tab()); view_sync(); }

/* What was changed is saved, and the desktop shows it. */
static void pose_keep(bool lock)
{
    ModelPose p = S.pose[lock];
    int first[SET_KEYS];
    char key[32], v[32];
    bool room = true;
    if (!p.id[0] || !memcmp(p.v, p.kept, sizeof p.v)) return;
    model_set_read("", first);
    Config *c = edit();
    for (int k = 0; k < SET_KEYS; k++) {
        if (p.v[k] == p.kept[k]) continue;
        snprintf(key, sizeof key, "%s%s", lock ? "lock." : "", model_set_key(k));
        model_set_value(k, p.v[k], v, sizeof v);
        room &= page_put(c, p.id, key, !lock && p.v[k] == first[k] ? NULL : v);
    }
    saved(!lock); /* the lock screen's are read by the next lock */
    if (!room) tell("This couldn't be saved", "livewall's settings file is full. Remove a wallpaper you don't use, then try again.");
}

/* config.ini says how the model is set up; not under a hand that is just changing it. */
static void pose_refresh(bool lock)
{
    ModelPose *p = &S.pose[lock];
    const char *id = lock && S.c.lock[0] ? S.c.lock : desk_wall();
    char words[MODEL_WORDS];
    if (!strcmp(p->id, id) && lock == lock_tab() && (S.pose_moved || S.pose_keys || P.held)) return;
    g_strlcpy(p->id, id, sizeof p->id);
    words[0] = 0;
    if (is_model(id)) model_words(&S.c, id, lock, words, sizeof words);
    model_set_read(words, p->v);
    memcpy(p->kept, p->v, sizeof p->v);
    p->own = is_model(id) && model_lock_own(&S.c, id);
    pose_show(lock);
}

static void on_pose(GtkRange *r, gpointer key)
{
    int k = GPOINTER_TO_INT(key), step = k == SET_SPIN ? 10 : k == SET_SCALE ? 5 : 1;
    if (S.quiet) return;
    double v = gtk_range_get_value(r), to = round(v / step) * step;
    if (fabs(v - to) > 1e-6) { gtk_range_set_value(r, to); return; }
    if (S.slide && !S.pose_moved) slide_flush();
    pose_set(k, (int)to);
    S.pose_moved = true;
    S.pose_lock = lock_tab();
    if (S.slide) g_source_remove(S.slide);
    S.slide = g_timeout_add(400, slid, NULL); /* a still one is drawn anew for the desktop each time; the preview shows it meanwhile */
    pose_moved();
}

static void view_round(bool on);

static void pose_pick(int k, int v)
{
    slide_flush();
    pose_set(k, v);
    pose_moved();
    pose_keep(lock_tab());
}

static void on_move(GtkWidget *b, gpointer i) { if (chosen(b)) { view_round(false); pose_pick(SET_MOVE, GPOINTER_TO_INT(i)); } }
static void on_look(GtkWidget *b, gpointer i)
{
    if (!chosen(b)) return;
    bool lock = lock_tab();
    show_set(edit(), lock, SHOW_LOOK, GPOINTER_TO_INT(i));
    saved(!lock);
}
static void on_pose_reset(GtkButton *b, gpointer d)
{
    (void)b; (void)d;
    slide_flush();
    for (int k = SET_TURN; k <= SET_Y; k++) pose_set(k, 0);
    pose_moved();
    pose_keep(lock_tab());
    gtk_widget_grab_focus(P.area); /* the button is gone now */
}
static void on_room(GtkFlowBox *f, GtkFlowBoxChild *child, gpointer d) { (void)f; (void)d; pose_pick(SET_ROOM, gtk_flow_box_child_get_index(child)); }
static void on_light_pick(GtkMenuItem *m, gpointer i) { if (gtk_check_menu_item_get_active(GTK_CHECK_MENU_ITEM(m))) pose_pick(SET_LIGHT, GPOINTER_TO_INT(i)); }
static void on_light(GtkButton *b, gpointer d)
{
    (void)d;
    GtkWidget *m = gtk_menu_new(), *now = NULL;
    GSList *group = NULL;
    for (int i = 0; i < COUNT(kLight3D); i++) {
        GtkWidget *item = gtk_radio_menu_item_new_with_label(group, kLight3D[i]);
        group = gtk_radio_menu_item_get_group(GTK_RADIO_MENU_ITEM(item));
        if (i == pose()->v[SET_LIGHT]) gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(now = item), TRUE);
        gtk_menu_shell_append(GTK_MENU_SHELL(m), item);
        g_object_set_data(G_OBJECT(item), "i", GINT_TO_POINTER(i));
    }
    GList *all = gtk_container_get_children(GTK_CONTAINER(m));
    for (GList *l = all; l; l = l->next) g_signal_connect(l->data, "toggled", G_CALLBACK(on_light_pick), g_object_get_data(l->data, "i"));
    g_list_free(all);
    gtk_menu_attach_to_widget(GTK_MENU(m), GTK_WIDGET(b), NULL);
    g_signal_connect(m, "selection-done", G_CALLBACK(gtk_widget_destroy), NULL);
    gtk_widget_show_all(m);
    gtk_menu_popup_at_widget(GTK_MENU(m), GTK_WIDGET(b), GDK_GRAVITY_SOUTH_EAST, GDK_GRAVITY_NORTH_EAST, NULL);
    if (now) gtk_menu_shell_select_item(GTK_MENU_SHELL(m), now);
}

/* ---- its preview: livewall-model draws it, as for the desktop ---------------- */

#define VIEW_MS 33       /* between two pictures of one that moves */
#define VIEW_ROUND_S 12  /* once around */
#define VIEW_SMALL 640   /* up to this wide it is opened with small textures (../src/src_model.c, SMALL_VIEW) */

static void view_stop(void)
{
    if (P.tick) g_source_remove(P.tick);
    if (P.watch) g_source_remove(P.watch);
    P.tick = P.watch = 0;
    frames_close(&P.f);
    P.on = P.waiting = false;
}

static void view_forget(void)
{
    if (P.pic) cairo_surface_destroy(P.pic);
    P.pic = NULL;
    set_shown(P.icon, true);
    gtk_widget_queue_draw(P.area);
}

static bool view_message(void *with, const DecMsg *m, const int *fds, int nfds)
{
    (void)with; (void)fds; (void)nfds;
    if (m->type == SCN_READY) { P.moves = m->count != 0; g_strlcpy(P.moves_of, P.id, sizeof P.moves_of); P.told = true; }
    else if (m->type == MDL_SAME) P.waiting = false;
    return true;
}

static void view_take(void)
{
    const uint8_t *from = frames_pixels(&P.f);
    if (!from) return;
    if (P.pic && (cairo_image_surface_get_width(P.pic) != P.f.w || cairo_image_surface_get_height(P.pic) != P.f.h)) { cairo_surface_destroy(P.pic); P.pic = NULL; }
    if (!P.pic) P.pic = cairo_image_surface_create(CAIRO_FORMAT_RGB24, P.f.w, P.f.h);
    if (cairo_surface_status(P.pic) != CAIRO_STATUS_SUCCESS) return;
    cairo_surface_flush(P.pic);
    unsigned char *to = cairo_image_surface_get_data(P.pic);
    int row = cairo_image_surface_get_stride(P.pic);
    for (int y = 0; y < P.f.h; y++) {
        uint32_t *o = (uint32_t *)(void *)(to + (size_t)y * row);
        for (int x = 0; x < P.f.w; x++, from += 4) o[x] = (uint32_t)from[0] << 16 | (uint32_t)from[1] << 8 | from[2];
    }
    cairo_surface_mark_dirty(P.pic);
    set_shown(P.icon, false);
    gtk_widget_queue_draw(P.area);
}

static gboolean view_heard(gint fd, GIOCondition c, gpointer d)
{
    (void)fd; (void)c; (void)d;
    bool on = frames_service(&P.f, view_message, NULL);
    if (P.f.fresh) { P.f.fresh = P.waiting = false; view_take(); }
    if (!on) {
        P.watch = 0;
        P.failed = true;
        view_stop();
        if (P.pic) view_forget();
        return G_SOURCE_REMOVE;
    }
    if (P.told) { P.told = false; refresh(); } /* Speed is there for one with an animation */
    else view_sync();
    return P.watch ? G_SOURCE_CONTINUE : G_SOURCE_REMOVE;
}

/* How it is set up now, as livewall-model takes it. */
static void view_words(char *out, size_t cap)
{
    const ModelPose *p = pose();
    size_t n = 0;
    char v[32];
    for (int k = 0; k < SET_KEYS; k++) {
        model_set_value(k, k == SET_MOVE && P.round ? SET_SPINS : k == SET_SPIN && P.round ? 6000 / VIEW_ROUND_S : p->v[k], v, sizeof v); /* 100: a minute */
        n += (size_t)snprintf(out + n, n < cap ? cap - n : 0, "%s%s=%s", k ? "," : "", model_set_key(k), v);
        if (n >= cap) return;
    }
}

static int view_speed(void) { return (int)gtk_range_get_value(GTK_RANGE(S.rows[lock_tab()].speed)); }

static bool view_start(void)
{
    char prog[PATH_LEN + 32];
    DecMsg start = {.type = MDL_OPEN, .value = P.look, .count = P.speed, .planes = 1, .index = MDL_LIVE, .w = P.w, .h = P.h}, plain = {.type = DEC_NO_IMPORT},
           size = {.type = DEC_SIZE, .w = P.w, .h = P.h};
    int file = g_open(P.id, O_RDONLY | O_CLOEXEC | O_NONBLOCK, 0);
    GStatBuf st;
    if (file >= 0 && (fstat(file, &st) || !S_ISREG(st.st_mode))) { close(file); file = -1; }
    g_strlcpy(start.text, P.words, sizeof start.text);
    g_strlcpy(prog, sibling("livewall-model"), sizeof prog);
    char *argv[] = {prog, LW_VERSION, NULL};
    P.f = (Frames)FRAMES_NONE;
    P.on = file >= 0 && frames_start(&P.f, "model helper", argv, file) && frames_send(&P.f, &start, NULL, 0, NULL, 0) &&
           frames_send(&P.f, &plain, NULL, 0, NULL, 0) && frames_send(&P.f, &size, NULL, 0, NULL, 0);
    if (file >= 0) close(file);
    P.failed = !P.on;
    if (P.on) P.watch = g_unix_fd_add(P.f.sock, G_IO_IN | G_IO_HUP | G_IO_ERR, view_heard, NULL);
    else view_stop();
    return P.on;
}

static void view_ask(void)
{
    DecMsg m = {.type = SCN_ASK, .t = P.time, .value = P.asked + 1, .x = P.mouse[0], .y = P.mouse[1]};
    if (!P.on || P.waiting || !frames_send(&P.f, &m, NULL, 0, NULL, 0)) return;
    P.asked++;
    P.waiting = true;
    P.dirty = false;
}

static bool view_live(void) /* it goes on moving */
{
    const int *v = pose()->v;
    return P.round || (P.moves && !strcmp(P.moves_of, P.id)) || (v[SET_MOVE] == SET_SPINS && v[SET_SPIN]) || v[SET_MOVE] == SET_MOUSE;
}

static gboolean view_tick(gpointer d)
{
    (void)d;
    gint64 now = g_get_monotonic_time();
    double dt = MIN((double)(now - P.last) / G_USEC_PER_SEC, 0.25);
    P.last = now;
    P.time += dt * P.speed / 100;
    if (P.round && (P.spun += dt) >= VIEW_ROUND_S) view_round(false);
    if (pose()->v[SET_MOVE] == SET_MOUSE && !P.held) { /* it doesn't follow the hand that turns it */
        GdkWindow *w = gtk_widget_get_window(P.area);
        GdkSeat *seat = gdk_display_get_default_seat(gtk_widget_get_display(P.area));
        int x, y, wide = gtk_widget_get_allocated_width(P.area), tall = gtk_widget_get_allocated_height(P.area);
        if (w && seat && gdk_seat_get_pointer(seat)) {
            gdk_window_get_device_position(w, gdk_seat_get_pointer(seat), &x, &y, NULL);
            P.mouse[0] = (float)x / (float)MAX(wide, 1);
            P.mouse[1] = (float)y / (float)MAX(tall, 1);
        }
    }
    view_ask();
    return P.tick ? G_SOURCE_CONTINUE : G_SOURCE_REMOVE; /* view_round may have ended it */
}

/* Brings the preview to what is wanted now: the right model, set up as the
   panel says. Its program runs while the window is in use, and is gone with
   its memory when it isn't; the last picture stays. */
static void view_sync(void)
{
    if (!S.win || !P.area) return;
    GdkWindow *top = gtk_widget_get_window(S.win);
    bool lock = lock_tab(), seen = P.at && gtk_widget_get_mapped(P.area) && !(top && gdk_window_get_state(top) & GDK_WINDOW_STATE_ICONIFIED);
    bool active = gtk_window_is_active(GTK_WINDOW(S.win));
    int px = gtk_widget_get_scale_factor(P.area), w = gtk_widget_get_allocated_width(P.area) * px, h = gtk_widget_get_allocated_height(P.area) * px;
    int look = show_get(&S.c, lock, SHOW_LOOK), speed = view_speed();
    const char *id = shown_wall();
    char words[MODEL_WORDS];
    if (!seen || w < 32 || h < 32 || w > HELPER_SIDE || h > HELPER_SIDE) { view_stop(); return; }
    if (strcmp(P.id, id)) {
        view_stop();
        view_forget();
        g_strlcpy(P.id, id, sizeof P.id);
        P.failed = P.round = false;
        P.dirty = true;
        P.time = P.spun = 0;
    }
    view_words(words, sizeof words);
    if (look != P.look) { view_stop(); P.look = look; P.dirty = true; }
    if (w != P.w || h != P.h) {
        if (P.on && w > VIEW_SMALL && P.w <= VIEW_SMALL) view_stop(); /* larger textures */
        P.w = w;
        P.h = h;
        P.dirty = true;
        if (P.on) frames_send(&P.f, &(DecMsg){.type = DEC_SIZE, .w = w, .h = h}, NULL, 0, NULL, 0);
    }
    if (strcmp(words, P.words) || speed != P.speed) {
        g_strlcpy(P.words, words, sizeof P.words);
        P.speed = speed;
        P.dirty = true;
        if (P.on) {
            DecMsg m = {.type = MDL_SET, .count = speed};
            g_strlcpy(m.text, words, sizeof m.text);
            frames_send(&P.f, &m, NULL, 0, NULL, 0);
        }
    }
    bool live = active && view_live();
    if (P.failed) return;
    if (!P.on && !(P.dirty || live)) return;
    if (!P.on && !view_start()) return;
    if (P.dirty) view_ask();
    if (live && !P.tick) {
        P.last = g_get_monotonic_time();
        P.tick = g_timeout_add(VIEW_MS, view_tick, NULL);
    } else if (!live && P.tick) {
        g_source_remove(P.tick);
        P.tick = 0;
    }
    if (!active && !P.dirty && !P.waiting) view_stop();
}

static void view_round(bool on)
{
    P.spun = 0;
    if (P.round == on) return;
    P.round = on;
    bool was = S.quiet;
    S.quiet = true;
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(P.spin), on);
    S.quiet = was;
    view_sync();
}

static void left_show(void);
static void view_place(void);
static void on_round(GtkToggleButton *b, gpointer d) { (void)d; if (!S.quiet) view_round(gtk_toggle_button_get_active(b)); }
static void on_big(GtkButton *b, gpointer d)
{
    (void)d;
    P.large = !P.large;
    view_place();
    gtk_widget_grab_focus(GTK_WIDGET(b));
}

static gboolean view_draw(GtkWidget *w, cairo_t *g, gpointer d)
{
    (void)d;
    GtkStyleContext *st = gtk_widget_get_style_context(w);
    int x = gtk_widget_get_allocated_width(w), y = gtk_widget_get_allocated_height(w);
    GdkRGBA blank = {0.1, 0.1, 0.1, 1}, edge = {0.5, 0.5, 0.5, 1};
    gtk_style_context_lookup_color(st, "lw_blank", &blank);
    gtk_style_context_lookup_color(st, "lw_line", &edge);
    if (P.pic) {
        cairo_save(g);
        cairo_scale(g, (double)x / cairo_image_surface_get_width(P.pic), (double)y / cairo_image_surface_get_height(P.pic));
        cairo_set_source_surface(g, P.pic, 0, 0);
        cairo_pattern_set_extend(cairo_get_source(g), CAIRO_EXTEND_PAD);
        cairo_paint(g);
        cairo_restore(g);
    } else {
        gdk_cairo_set_source_rgba(g, &blank);
        cairo_paint(g);
    }
    gdk_cairo_set_source_rgba(g, &edge);
    cairo_set_line_width(g, 1);
    cairo_rectangle(g, 0.5, 0.5, x - 1, y - 1);
    cairo_stroke(g);
    if (gtk_widget_has_visible_focus(w)) gtk_render_focus(st, g, 0, 0, x, y);
    return FALSE;
}

/* The left button turns it, half around from side to side; the right one (or Shift) moves it with the pointer. */
static gboolean view_press(GtkWidget *w, GdkEventButton *e, gpointer d)
{
    (void)d;
    if (e->type != GDK_BUTTON_PRESS || P.held || (e->button != GDK_BUTTON_PRIMARY && e->button != GDK_BUTTON_SECONDARY)) return FALSE;
    gtk_widget_grab_focus(w);
    slide_flush();
    view_round(false);
    P.held = (int)e->button;
    P.dirty = true; /* so that it is ready when the hand moves */
    view_sync();
    P.moving = e->button == GDK_BUTTON_SECONDARY || (e->state & GDK_SHIFT_MASK);
    P.from = *pose();
    P.x = e->x;
    P.y = e->y;
    return TRUE;
}

static int around(int d) { return d > 180 ? d - 360 : d < -180 ? d + 360 : d; }

static gboolean view_motion(GtkWidget *w, GdkEventMotion *e, gpointer d)
{
    (void)d;
    if (!P.held) return FALSE;
    double dx = (e->x - P.x) / gtk_widget_get_allocated_width(w), dy = (e->y - P.y) / gtk_widget_get_allocated_height(w);
    const int *v = P.from.v;
    if (P.moving) {
        pose_set(SET_X, v[SET_X] + (int)lround(dx * 200));
        pose_set(SET_Y, v[SET_Y] - (int)lround(dy * 200));
    } else {
        pose_set(SET_TURN, around(v[SET_TURN] + (int)lround(dx * 180) % 360));
        pose_set(SET_TILT, v[SET_TILT] + (int)lround(dy * 120));
    }
    pose_moved();
    return TRUE;
}

static gboolean view_release(GtkWidget *w, GdkEventButton *e, gpointer d)
{
    (void)w; (void)d;
    if (!P.held || (int)e->button != P.held) return FALSE;
    P.held = 0;
    pose_keep(lock_tab());
    return TRUE;
}

/* The arrow keys: 5 degrees, or with Shift 2 % of the way to the edge. Saved when the key is let go. */
static gboolean view_key(GtkWidget *w, GdkEventKey *e, gpointer d)
{
    (void)w; (void)d;
    int dx = 0, dy = 0;
    guint mods = e->state & gtk_accelerator_get_default_mod_mask();
    if (mods & ~(guint)GDK_SHIFT_MASK) return FALSE;
    switch (e->keyval) {
    case GDK_KEY_Left: case GDK_KEY_KP_Left: dx = -1; break;
    case GDK_KEY_Right: case GDK_KEY_KP_Right: dx = 1; break;
    case GDK_KEY_Up: case GDK_KEY_KP_Up: dy = -1; break;
    case GDK_KEY_Down: case GDK_KEY_KP_Down: dy = 1; break;
    default: return FALSE;
    }
    if (!S.pose_keys) slide_flush();
    view_round(false);
    const int *v = pose()->v;
    if (mods) {
        pose_set(SET_X, v[SET_X] + dx * 2);
        pose_set(SET_Y, v[SET_Y] - dy * 2);
    } else {
        pose_set(SET_TURN, around(v[SET_TURN] + dx * 5));
        pose_set(SET_TILT, v[SET_TILT] + dy * 5);
    }
    S.pose_keys = true;
    pose_moved();
    return TRUE;
}
static gboolean view_keep(GtkWidget *w, GdkEvent *e, gpointer d)
{
    (void)w; (void)e; (void)d;
    if (S.pose_keys) { S.pose_keys = false; pose_keep(lock_tab()); }
    return FALSE;
}

static void view_moved(GtkWidget *w, GdkRectangle *r, gpointer d) { (void)w; (void)r; (void)d; view_sync(); }
static void view_mapped(GtkWidget *w, gpointer d) { (void)w; (void)d; view_sync(); }
static gboolean view_later(gpointer d) { (void)d; view_sync(); return G_SOURCE_REMOVE; }
static gboolean view_state(GtkWidget *w, GdkEvent *e, gpointer d) { (void)w; (void)e; (void)d; g_idle_add(view_later, NULL); return FALSE; }

static GtkWidget *view_button(const char *icon, const char *say, bool toggles, GCallback fn)
{
    GtkWidget *b = toggles ? gtk_toggle_button_new() : gtk_button_new();
    gtk_button_set_image(GTK_BUTTON(b), gtk_image_new_from_icon_name(icon, GTK_ICON_SIZE_MENU));
    gtk_widget_set_tooltip_text(b, say);
    set_name(b, say);
    css(b, "onpic");
    g_signal_connect(b, toggles ? "toggled" : "clicked", fn, NULL);
    return b;
}

/* As the screen is shaped, so that it shows the same there. */
static double screen_shape(void)
{
    GdkDisplay *d = gdk_display_get_default();
    GdkMonitor *m = gdk_display_get_primary_monitor(d);
    GdkRectangle r = {0, 0, 16, 9};
    if (!m) m = gdk_display_get_monitor(d, 0);
    if (m) gdk_monitor_get_geometry(m, &r);
    return r.width > 0 && r.height > 0 ? (double)r.width / r.height : 16.0 / 9;
}

/* The one preview there is: it moves between the panels and the library's place (view_place). */
static void build_view(void)
{
    static const char hint[] = "Drag to rotate \xC2\xB7 Right-drag to move";
    P.box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 3);
    P.frame = gtk_aspect_frame_new(NULL, 0.5, 0.5, (float)screen_shape(), FALSE);
    gtk_frame_set_shadow_type(GTK_FRAME(P.frame), GTK_SHADOW_NONE);
    GtkWidget *over = gtk_overlay_new(), *corner = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    P.area = gtk_drawing_area_new();
    gtk_widget_set_can_focus(P.area, TRUE);
    gtk_widget_add_events(P.area, GDK_BUTTON_PRESS_MASK | GDK_BUTTON_RELEASE_MASK | GDK_BUTTON1_MOTION_MASK | GDK_BUTTON3_MOTION_MASK | GDK_KEY_PRESS_MASK | GDK_KEY_RELEASE_MASK);
    g_signal_connect(P.area, "draw", G_CALLBACK(view_draw), NULL);
    g_signal_connect(P.area, "button-press-event", G_CALLBACK(view_press), NULL);
    g_signal_connect(P.area, "motion-notify-event", G_CALLBACK(view_motion), NULL);
    g_signal_connect(P.area, "button-release-event", G_CALLBACK(view_release), NULL);
    g_signal_connect(P.area, "key-press-event", G_CALLBACK(view_key), NULL);
    g_signal_connect(P.area, "key-release-event", G_CALLBACK(view_keep), NULL);
    g_signal_connect(P.area, "focus-out-event", G_CALLBACK(view_keep), NULL);
    g_signal_connect_after(P.area, "size-allocate", G_CALLBACK(view_moved), NULL);
    g_signal_connect_after(P.area, "map", G_CALLBACK(view_mapped), NULL);
    g_signal_connect_after(P.area, "unmap", G_CALLBACK(view_mapped), NULL);
    gtk_container_add(GTK_CONTAINER(over), P.area);
    P.icon = gtk_image_new_from_icon_name("applications-graphics-symbolic", GTK_ICON_SIZE_DND);
    css(P.icon, "faint");
    gtk_overlay_add_overlay(GTK_OVERLAY(over), P.icon);
    gtk_overlay_set_overlay_pass_through(GTK_OVERLAY(over), P.icon, TRUE);
    P.reset = view_button("edit-undo-symbolic", "Put the model back as it was at first", false, G_CALLBACK(on_pose_reset));
    P.spin = view_button("object-rotate-right-symbolic", "Turn it around once, to look at it", true, G_CALLBACK(on_round));
    P.big = view_button("view-fullscreen-symbolic", "Make the preview larger", false, G_CALLBACK(on_big));
    add(corner, P.spin);
    add(corner, P.big);
    GtkWidget *on[] = {P.reset, corner};
    for (int i = 0; i < 2; i++) {
        gtk_widget_set_halign(on[i], GTK_ALIGN_END);
        gtk_widget_set_valign(on[i], i ? GTK_ALIGN_END : GTK_ALIGN_START);
        g_object_set(on[i], "margin", 4, NULL);
        gtk_overlay_add_overlay(GTK_OVERLAY(over), on[i]);
    }
    gtk_container_add(GTK_CONTAINER(P.frame), over);
    gtk_box_pack_start(GTK_BOX(P.box), P.frame, TRUE, TRUE, 0);
    P.hint = gtk_label_new(hint);
    gtk_label_set_line_wrap(GTK_LABEL(P.hint), TRUE);
    gtk_label_set_max_width_chars(GTK_LABEL(P.hint), 36);
    css(P.hint, "faint");
    css(P.hint, "small");
    gtk_box_pack_end(GTK_BOX(P.box), P.hint, FALSE, FALSE, 0);
    gtk_widget_show_all(P.box);
    gtk_widget_set_no_show_all(P.reset, TRUE);
    gtk_widget_set_no_show_all(P.icon, TRUE);
    g_object_ref_sink(P.box);
    P.look = -1;
    P.mouse[0] = P.mouse[1] = 0.5f;
}

/* A place in a panel for it: there while it is in it. */
static GtkWidget *view_holder(void)
{
    GtkWidget *b = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_set_no_show_all(b, TRUE);
    return b;
}

static void view_place(void)
{
    bool lock = lock_tab(), panel = S.view == V_DESKTOP || S.view == V_LOCK || S.view == V_PLACE || S.view == V_ROOMS;
    GtkWidget *to = !panel || !is_model(shown_wall()) ? NULL : P.large ? P.wide : S.view == V_PLACE ? S.place_at : S.view == V_ROOMS ? S.rooms_at : S.rows[lock].view_at;
    if (to != P.at) {
        GtkWidget *focus = S.win ? gtk_window_get_focus(GTK_WINDOW(S.win)) : NULL;
        bool had = focus && gtk_widget_is_ancestor(focus, P.box);
        if (P.at) { gtk_container_remove(GTK_CONTAINER(P.at), P.box); set_shown(P.at, false); }
        if (to) { gtk_box_pack_start(GTK_BOX(to), P.box, TRUE, TRUE, 0); set_shown(to, true); }
        P.at = to;
        if (had && to) gtk_widget_grab_focus(focus);
    }
    if (!to) P.large = false;
    double shape = screen_shape();
    gtk_aspect_frame_set(GTK_ASPECT_FRAME(P.frame), 0.5, 0.5, (float)(P.large ? shape : MIN(shape, 240.0 / 110)), FALSE);
    gtk_widget_set_size_request(P.area, -1, P.large ? 110 : (int)CLAMP(240 / shape, 110, 150));
    gtk_button_set_image(GTK_BUTTON(P.big), gtk_image_new_from_icon_name(P.large ? "view-restore-symbolic" : "view-fullscreen-symbolic", GTK_ICON_SIZE_MENU));
    gtk_widget_set_tooltip_text(P.big, P.large ? "Make the preview smaller" : "Make the preview larger");
    set_name(P.big, P.large ? "Make the preview smaller" : "Make the preview larger");
    left_show();
    view_sync();
}

static void build_place(void)
{
    GtkWidget *p = panel(V_PLACE, "Position & Rotation", -2);
    S.place_reset = gtk_button_new_with_label("Reset");
    gtk_button_set_relief(GTK_BUTTON(S.place_reset), GTK_RELIEF_NONE);
    css(S.place_reset, "link");
    set_name(S.place_reset, "Put the model back as it was at first");
    g_signal_connect(S.place_reset, "clicked", G_CALLBACK(on_pose_reset), NULL);
    GtkWidget *head = g_object_get_data(G_OBJECT(p), "head");
    gtk_box_pack_end(GTK_BOX(head), S.place_reset, FALSE, FALSE, 0);
    gtk_widget_show_all(head);
    int tall;
    gtk_widget_get_preferred_height(S.place_reset, NULL, &tall);
    gtk_widget_set_size_request(head, -1, tall); /* as tall without Reset: nothing under it moves */
    gtk_widget_set_no_show_all(S.place_reset, TRUE);
    add(p, S.place_at = view_holder());
    for (int i = 0; i < COUNT(kPose); i++) {
        int lo, hi;
        model_set_range(kPose[i].k, &lo, &hi);
        S.place[i] = slider(p, kPose[i].label, lo, hi, kPose[i].step, &S.place_v[i], G_CALLBACK(on_pose), GINT_TO_POINTER(kPose[i].k));
        gtk_range_set_increments(GTK_RANGE(S.place[i]), kPose[i].step, kPose[i].big);
    }
}

/* The rooms a model can stand in, as pictures: rooms_start has them one below the other, in the order of kRoom. */
static void build_rooms(void)
{
    enum { ACROSS = 100 }; /* two beside each other */
    GtkWidget *p = panel_top("Scene", -2), *whole = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0), *pics;
    add(p, S.rooms_at = view_holder());
    S.rooms = grid_new(G_CALLBACK(on_room));
    set_name(S.rooms, "Scenes for the model");
    gtk_container_set_border_width(GTK_CONTAINER(S.rooms), 1);
    gtk_flow_box_set_min_children_per_line(GTK_FLOW_BOX(S.rooms), 2);
    gtk_flow_box_set_max_children_per_line(GTK_FLOW_BOX(S.rooms), 2);
    gtk_flow_box_set_column_spacing(GTK_FLOW_BOX(S.rooms), 8);
    gtk_flow_box_set_row_spacing(GTK_FLOW_BOX(S.rooms), 8);
    GdkPixbuf *all = NULL;
    GdkPixbufLoader *l = gdk_pixbuf_loader_new_with_type("jpeg", NULL);
    if (l && gdk_pixbuf_loader_write(l, (const guchar *)rooms_start, (gsize)(rooms_end - rooms_start), NULL) && gdk_pixbuf_loader_close(l, NULL)) all = gdk_pixbuf_loader_get_pixbuf(l);
    for (int i = 0; i < COUNT(kRoom); i++) {
        GtkWidget *c = gtk_flow_box_child_new(), *v = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2), *t = gtk_label_new(kRoom[i]);
        if (all) {
            int w = gdk_pixbuf_get_width(all), h = gdk_pixbuf_get_height(all) / COUNT(kRoom);
            GdkPixbuf *one = gdk_pixbuf_new_subpixbuf(all, 0, i * h, w, h);
            cairo_surface_t *s = gdk_cairo_surface_create_from_pixbuf(one, 1, NULL);
            cairo_surface_set_device_scale(s, (double)w / ACROSS, (double)w / ACROSS); /* for sharp screens too */
            add(v, gtk_image_new_from_surface(s));
            cairo_surface_destroy(s);
            g_object_unref(one);
        }
        gtk_label_set_ellipsize(GTK_LABEL(t), PANGO_ELLIPSIZE_END);
        add(v, t);
        gtk_container_add(GTK_CONTAINER(c), v);
        css(c, "card");
        css(c, "room");
        gtk_container_add(GTK_CONTAINER(S.rooms), c);
    }
    if (l) g_object_unref(l);
    pics = scrolled(S.rooms);
    gtk_widget_set_margin_start(pics, 15);
    gtk_widget_set_margin_end(pics, 15);
    gtk_box_pack_start(GTK_BOX(whole), p, FALSE, FALSE, 0); /* it stays while the pictures scroll */
    gtk_box_pack_start(GTK_BOX(whole), pics, TRUE, TRUE, 0);
    panel_put(V_ROOMS, whole);
}

static void on_model_go(GtkButton *b, gpointer to) { (void)b; S.before_model = lock_tab() ? V_LOCK : V_DESKTOP; show_view((View)GPOINTER_TO_INT(to)); }

/* The rows that both tabs have. */
static void build_show(GtkWidget *p, bool lock)
{
    ShowRows *r = &S.rows[lock];
    int lo, hi;
    r->model = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    add(r->model, r->move = segmented(kMove, COUNT(kMove), NULL, "Movement", G_CALLBACK(on_move)));
    model_set_range(SET_SPIN, &lo, &hi);
    r->spin = slider(r->model, "Spin speed", lo, hi, 10, &r->spin_v, G_CALLBACK(on_pose), GINT_TO_POINTER(SET_SPIN));
    gtk_range_set_increments(GTK_RANGE(r->spin), 10, 50);
    model_set_range(SET_SCALE, &lo, &hi);
    r->scale = slider(r->model, "Scale", lo, hi, 5, &r->scale_v, G_CALLBACK(on_pose), GINT_TO_POINTER(SET_SCALE));
    gtk_range_set_increments(GTK_RANGE(r->scale), 5, 25);
    gtk_widget_show_all(r->model);
    gtk_widget_set_no_show_all(r->model, TRUE);
    add(p, r->model);
    r->speed = slider(p, "Speed", 25, 200, 5, &r->speed_v, G_CALLBACK(on_slide), GINT_TO_POINTER(lock));
    r->breath_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8); /* instead of the speed, for a wallpaper that breathes */
    GtkWidget *h = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_box_pack_start(GTK_BOX(h), text_label("Breathing", "faint"), TRUE, TRUE, 0);
    gtk_box_pack_end(GTK_BOX(h), r->breath_v = text_label("", NULL), FALSE, FALSE, 0);
    add(r->breath_box, h);
    add(r->breath_box, r->breath = segmented(kBreath, COUNT(kBreath), NULL, "Breathing", G_CALLBACK(on_breath)));
    gtk_widget_show_all(r->breath_box);
    gtk_widget_set_no_show_all(r->breath_box, TRUE);
    gtk_widget_show_all(gtk_widget_get_parent(r->speed));
    gtk_widget_set_no_show_all(gtk_widget_get_parent(r->speed), TRUE);
    add(p, r->breath_box);
    r->bright = slider(p, "Brightness", 20, 100, 1, &r->bright_v, G_CALLBACK(on_slide), GINT_TO_POINTER(lock));
    r->model2 = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    line(r->model2);
    add(r->model2, text_label("Look", "faint"));
    r->look = segmented(kLook, LOOKS, NULL, "Look", G_CALLBACK(on_look));
    css(r->look, "tight");
    add(r->model2, r->look);
    add(r->model2, link_row("Position & Rotation", &r->place_v, G_CALLBACK(on_model_go), GINT_TO_POINTER(V_PLACE)));
    add(r->model2, link_row("Scene", &r->room_v, G_CALLBACK(on_model_go), GINT_TO_POINTER(V_ROOMS)));
    add(r->model2, link_row("Lighting", &r->light_v, G_CALLBACK(on_light), NULL));
    gtk_widget_show_all(r->model2);
    gtk_widget_set_no_show_all(r->model2, TRUE);
    add(p, r->model2);
}

static void show_refresh(const Config *c, bool lock, bool sliders)
{
    const ShowRows *r = &S.rows[lock];
    int speed = show_get(c, lock, SHOW_SPEED), bright = show_get(c, lock, SHOW_BRIGHTNESS), rhythm = show_get(c, lock, SHOW_BREATH);
    if (sliders) {
        gtk_range_set_range(GTK_RANGE(r->speed), MIN(25, speed), MAX(200, speed)); /* a command may have gone further */
        gtk_range_set_range(GTK_RANGE(r->bright), MIN(20, bright), 100);
        gtk_range_set_value(GTK_RANGE(r->speed), speed);
        gtk_range_set_value(GTK_RANGE(r->bright), bright);
        show_speed(r);
    }
    const char *id = lock && c->lock[0] ? c->lock : desk_wall();
    bool breath = breathes(id), model = is_model(id);
    set_shown(r->breath_box, breath);
    set_shown(gtk_widget_get_parent(r->speed), !breath && (!model || (P.moves && !strcmp(P.moves_of, id)))); /* one without an animation has no speed */
    set_shown(r->model, model);
    set_shown(r->model2, model);
    pose_refresh(lock);
    segment_set(r->breath, rhythm);
    set_label(r->breath_v, kBreathSay[rhythm]);
}

static void build_desktop(void)
{
    GtkWidget *p = panel(V_DESKTOP, NULL, 0), *h = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8), *b = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    S.badge_dot = gtk_label_new("\xE2\x97\x8F");
    set_name(S.badge_dot, " ");
    S.badge = text_label("", NULL);
    css(b, "badge");
    add(b, S.badge_dot);
    add(b, S.badge);
    S.type = text_label("", "faint");
    gtk_box_pack_start(GTK_BOX(h), b, FALSE, FALSE, 0);
    gtk_box_pack_end(GTK_BOX(h), S.type, FALSE, FALSE, 0);
    add(p, h);
    add(p, S.title = para("", "heading"));
    add(p, S.rows[0].view_at = view_holder());
    h = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_box_set_homogeneous(GTK_BOX(h), TRUE);
    gtk_box_pack_start(GTK_BOX(h), S.pause = button("media-playback-pause-symbolic", "Pause", G_CALLBACK(on_pause)), TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(h), S.stop = button("media-playback-stop-symbolic", "Stop", G_CALLBACK(on_stop)), TRUE, TRUE, 0);
    add(p, h);
    line(p);
    build_show(p, false);
    S.own = toggle(p, "Play its sound", G_CALLBACK(on_switch), AT(own_sound));
    gtk_widget_show_all(gtk_widget_get_parent(S.own));
    gtk_widget_set_no_show_all(gtk_widget_get_parent(S.own), TRUE);
    line(p);

    /* Before the author's settings, which can be many: showing the song and reacting to sound start here. */
    S.scenes_row = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    S.song = toggle(S.scenes_row, "Show what's playing", G_CALLBACK(on_switch), AT(scene_media));
    add(S.scenes_row, link_row("Scene options", &S.scenes_v, G_CALLBACK(on_go), GINT_TO_POINTER(V_SCENES)));
    line(S.scenes_row);
    gtk_widget_show_all(S.scenes_row);
    gtk_widget_set_no_show_all(S.scenes_row, TRUE);
    add(p, S.scenes_row);

    S.author = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_widget_set_no_show_all(S.author, TRUE);
    h = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_box_pack_start(GTK_BOX(h), text_label("From the author", "faint"), TRUE, TRUE, 0);
    S.author_reset = gtk_button_new_with_label("Reset");
    gtk_button_set_relief(GTK_BUTTON(S.author_reset), GTK_RELIEF_NONE);
    css(S.author_reset, "link");
    set_name(S.author_reset, "Reset the settings from its author");
    g_signal_connect(S.author_reset, "clicked", G_CALLBACK(on_reset), NULL);
    gtk_box_pack_end(GTK_BOX(h), S.author_reset, FALSE, FALSE, 0);
    gtk_widget_show_all(h);
    add(S.author, h);
    S.author_rows = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_widget_show(S.author_rows);
    add(S.author, S.author_rows);
    GtkWidget *sep = gtk_separator_new(GTK_ORIENTATION_HORIZONTAL);
    gtk_widget_show(sep);
    add(S.author, sep);
    add(p, S.author);

    add(p, link_row("Clock", &S.clock_v, G_CALLBACK(on_go), GINT_TO_POINTER(V_CLOCK)));
    add(p, link_row("Playback rules", &S.rules_v, G_CALLBACK(on_go), GINT_TO_POINTER(V_RULES)));
}

/* ---- Clock (clock.c) ------------------------------------------------------- */

#define MAP_W 240 /* the picture of the screens, at most */
#define MAP_H 150

static void clock_where(int *x, int *y)
{
    ClockLook l = {.style = S.c.clock, .x = S.c.clock_x, .y = S.c.clock_y};
    clock_place(&l, x, y);
}

/* Where each screen goes on the picture. */
static void map_layout(int w)
{
    GdkDisplay *d = gdk_display_get_default();
    GdkScreen *gs = gdk_screen_get_default();
    GdkRectangle r[SCREEN_MAX], all = {0};
    int n = MIN(gdk_display_get_n_monitors(d), SCREEN_MAX), main = 0; /* the main one, or the leftmost, as the engine picks */
    bool known_main = false;
    S.map.n = n;
    S.map.on = -1;
    for (int i = 0; i < n; i++) {
        GdkMonitor *m = gdk_display_get_monitor(d, i);
        gdk_monitor_get_geometry(m, &r[i]);
        if (i) gdk_rectangle_union(&all, &r[i], &all);
        else all = r[i];
        if (gdk_monitor_is_primary(m)) { main = i; known_main = true; }
        else if (!known_main && (r[i].x < r[main].x || (r[i].x == r[main].x && r[i].y < r[main].y))) main = i;
        char *name = gdk_screen_get_monitor_plug_name(gs, i);
        g_strlcpy(S.map.id[i], name ? name : "", SCREEN_ID);
        g_free(name);
        bool known = false; /* a name the engine doesn't know is no use: then by their order */
        for (int k = 0; k < S.nscreens; k++) known |= !strcmp(S.ids[k], S.map.id[i]);
        if (!known) g_strlcpy(S.map.id[i], i < S.nscreens ? S.ids[i] : "", SCREEN_ID);
        if (S.c.clock_screen[0] && !strcmp(S.c.clock_screen, S.map.id[i])) S.map.on = i;
    }
    if (S.map.on < 0) S.map.on = main;
    if (!n || all.width < 1 || all.height < 1) { S.map.n = 0; return; }
    double k = MIN((double)MIN(w, MAP_W) / all.width, (double)MAP_H / all.height);
    int x0 = (int)((w - all.width * k) / 2), gap = n > 1 ? 2 : 0;
    for (int i = 0; i < n; i++) {
        int l = (int)((r[i].x - all.x) * k + 0.5), t = (int)((r[i].y - all.y) * k + 0.5);
        int rt = (int)((r[i].x + r[i].width - all.x) * k + 0.5), b = (int)((r[i].y + r[i].height - all.y) * k + 0.5);
        S.map.at[i] = (GdkRectangle){x0 + l, t, MAX(1, rt - l - gap), MAX(1, b - t - gap)};
    }
}

/* The clock as it is on the desktop, drawn at the picture's own size, so it is
   as sharp there. Kept until something it shows changes. */
static void map_clock(cairo_t *g, const GdkRectangle *m)
{
    static cairo_surface_t *kept;
    static ClockPic pic;
    static struct { int style, size, x, y, w, h; gint64 time; } was, now;
    int px = gtk_widget_get_scale_factor(S.clock_map);
    memset(&now, 0, sizeof now); /* also between its fields: it is compared whole */
    now.style = S.c.clock;
    now.size = S.c.clock_size;
    now.x = S.c.clock_x;
    now.y = S.c.clock_y;
    now.w = m->width * px;
    now.h = m->height * px;
    now.time = g_get_real_time() / G_USEC_PER_SEC / (S.c.clock == CLOCK_HANDS ? 1 : 60);
    if (!kept || memcmp(&was, &now, sizeof now)) {
        was = now;
        if (kept) { cairo_surface_destroy(kept); clock_free(pic.px); }
        kept = NULL;
        if (!clock_picture(&S.c, now.w, now.h, &pic)) return;
        kept = cairo_image_surface_create_for_data((unsigned char *)pic.px, CAIRO_FORMAT_ARGB32, pic.w, pic.h, pic.w * 4);
        cairo_surface_set_device_scale(kept, px, px);
    }
    cairo_save(g);
    gdk_cairo_rectangle(g, m);
    cairo_clip(g);
    cairo_set_source_surface(g, kept, m->x + (double)pic.x / px, m->y + (double)pic.y / px);
    cairo_paint(g);
    cairo_restore(g);
    S.clock_r = (GdkRectangle){m->x + (pic.x + pic.cx) / px, m->y + (pic.y + pic.cy) / px, pic.cw / px, pic.ch / px};
}

static gboolean map_draw(GtkWidget *w, cairo_t *g, gpointer d)
{
    (void)d;
    GtkStyleContext *st = gtk_widget_get_style_context(w);
    GdkRGBA accent = {1, 0.4, 0.4, 1}, edge = {0.5, 0.5, 0.5, 1};
    gtk_style_context_lookup_color(st, "lw_accent", &accent);
    gtk_style_context_lookup_color(st, "lw_line", &edge);
    map_layout(gtk_widget_get_allocated_width(w));
    for (int i = 0; i < S.map.n; i++) {
        const GdkRectangle *m = &S.map.at[i];
        const char *own = screen_wall_of(&S.c, S.map.id[i]);
        cairo_surface_t *pic = g_hash_table_lookup(S.thumbs, own ? own : S.c.current);
        cairo_save(g);
        gdk_cairo_rectangle(g, m);
        cairo_clip(g);
        if (pic) { /* fills it, the middle kept */
            double k = MAX(m->width / (THUMB_W / 2.0), m->height / (THUMB_H / 2.0));
            cairo_translate(g, m->x + (m->width - k * THUMB_W / 2) / 2, m->y + (m->height - k * THUMB_H / 2) / 2);
            cairo_scale(g, k, k);
            cairo_set_source_surface(g, pic, 0, 0);
            cairo_pattern_set_extend(cairo_get_source(g), CAIRO_EXTEND_PAD);
        } else cairo_set_source_rgb(g, 0.12, 0.12, 0.14);
        cairo_paint(g);
        cairo_restore(g);
    }
    if (!S.map.n) return FALSE;
    const GdkRectangle *m = &S.map.at[S.map.on];
    S.clock_r = *m;
    if (S.c.clock != CLOCK_OFF) map_clock(g, m);
    cairo_set_line_width(g, 1);
    gdk_cairo_set_source_rgba(g, &accent);
    if (S.clock_held && S.c.clock_x == 500) { /* it is held in the middle */
        cairo_move_to(g, m->x + m->width / 2 + 0.5, m->y);
        cairo_line_to(g, m->x + m->width / 2 + 0.5, m->y + m->height);
        cairo_stroke(g);
    }
    if (S.map.n < 2) gdk_cairo_set_source_rgba(g, &edge);
    cairo_rectangle(g, m->x + 0.5, m->y + 0.5, m->width - 1, m->height - 1);
    cairo_stroke(g);
    if (gtk_widget_has_visible_focus(w)) gtk_render_focus(st, g, m->x, m->y, m->width, m->height);
    return FALSE;
}

static void map_say(void)
{
    int x, y;
    clock_where(&x, &y);
    char *t = g_strdup_printf("Where the clock is: %d%% across, %d%% down. The arrow keys move it", (x + 5) / 10, (y + 5) / 10);
    set_name(S.clock_map, t);
    g_free(t);
}

/* Keeps where it was moved to. */
static void map_keep(void)
{
    int x = S.c.clock_x, y = S.c.clock_y;
    char id[SCREEN_ID];
    g_strlcpy(id, S.c.clock_screen, sizeof id);
    Config *c = edit();
    c->clock_x = x;
    c->clock_y = y;
    g_strlcpy(c->clock_screen, id, SCREEN_ID);
    saved(true);
}

/* The clock's middle follows the pointer, onto another screen too. */
static void map_drag(double x, double y)
{
    int on = S.map.on;
    for (int i = 0; i < S.map.n; i++) {
        const GdkRectangle *m = &S.map.at[i];
        if (x >= m->x && x < m->x + m->width && y >= m->y && y < m->y + m->height) on = i;
    }
    if (on < 0 || on >= S.map.n) return;
    const GdkRectangle *m = &S.map.at[on];
    double fx = (x + S.clock_dx - m->x) / m->width, fy = (y + S.clock_dy - m->y) / m->height;
    int px = (int)(CLAMP(fx, 0, 1) * 1000 + 0.5);
    S.c.clock_x = px > 485 && px < 515 ? 500 : px; /* the middle is easy to find */
    S.c.clock_y = (int)(CLAMP(fy, 0, 1) * 1000 + 0.5);
    if (on != S.map.on) g_strlcpy(S.c.clock_screen, S.map.id[on], SCREEN_ID);
    gtk_widget_queue_draw(S.clock_map);
}

static gboolean map_press(GtkWidget *w, GdkEventButton *e, gpointer d)
{
    (void)d;
    if (e->type != GDK_BUTTON_PRESS || e->button != 1 || !S.map.n) return FALSE;
    gtk_widget_grab_focus(w);
    S.clock_held = true;
    S.clock_dx = S.clock_dy = 0;
    const GdkRectangle *r = &S.clock_r;
    if (e->x >= r->x - 4 && e->x < r->x + r->width + 4 && e->y >= r->y - 4 && e->y < r->y + r->height + 4) {
        S.clock_dx = r->x + r->width / 2.0 - e->x; /* it moves when the pointer does */
        S.clock_dy = r->y + r->height / 2.0 - e->y;
    } else map_drag(e->x, e->y);
    return TRUE;
}
static gboolean map_motion(GtkWidget *w, GdkEventMotion *e, gpointer d) { (void)w; (void)d; if (S.clock_held) map_drag(e->x, e->y); return S.clock_held; }
static gboolean map_release(GtkWidget *w, GdkEventButton *e, gpointer d)
{
    (void)w; (void)d;
    if (!S.clock_held || e->button != 1) return FALSE;
    S.clock_held = false;
    map_keep();
    return TRUE;
}

/* Arrows: 1 % of the screen; Page Up and Down: 10 %; Home and End: the sides. Saved when the key is let go. */
static gboolean map_key(GtkWidget *w, GdkEventKey *e, gpointer d)
{
    (void)d;
    int x, y, dx = 0, dy = 0;
    switch (e->keyval) {
    case GDK_KEY_Left: case GDK_KEY_KP_Left: dx = -10; break;
    case GDK_KEY_Right: case GDK_KEY_KP_Right: dx = 10; break;
    case GDK_KEY_Up: case GDK_KEY_KP_Up: dy = -10; break;
    case GDK_KEY_Down: case GDK_KEY_KP_Down: dy = 10; break;
    case GDK_KEY_Page_Up: dy = -100; break;
    case GDK_KEY_Page_Down: dy = 100; break;
    case GDK_KEY_Home: dx = -1000; break;
    case GDK_KEY_End: dx = 1000; break;
    default: return FALSE;
    }
    clock_where(&x, &y);
    if (S.map.n) { /* from where it is seen: the screen's edge can hold it back */
        const GdkRectangle *m = &S.map.at[S.map.on], *r = &S.clock_r;
        int sx = (int)((r->x + r->width / 2.0 - m->x) / m->width * 1000), sy = (int)((r->y + r->height / 2.0 - m->y) / m->height * 1000);
        if (ABS(sx - x) > 14) x = sx;
        if (ABS(sy - y) > 14) y = sy;
    }
    S.c.clock_x = CLAMP(x + dx, 0, 1000);
    S.c.clock_y = CLAMP(y + dy, 0, 1000);
    S.clock_keys = true;
    gtk_widget_queue_draw(w);
    return TRUE;
}
static gboolean map_keep_keys(GtkWidget *w, GdkEvent *e, gpointer d)
{
    (void)w; (void)e; (void)d;
    if (S.clock_keys) { S.clock_keys = false; map_keep(); map_say(); }
    return FALSE;
}

static void on_clock(GtkWidget *b, gpointer i) { if (chosen(b)) { edit()->clock = GPOINTER_TO_INT(i); saved(true); } }
static void on_clock_reset(GtkButton *b, gpointer d)
{
    (void)b; (void)d;
    Config *c = edit();
    c->clock_x = c->clock_y = CLOCK_AUTO;
    c->clock_screen[0] = 0;
    saved(true);
}

static void show_clock_size(void)
{
    char t[16];
    snprintf(t, sizeof t, "%d%%", (int)gtk_range_get_value(GTK_RANGE(S.clock_size)));
    set_label(S.clock_size_v, t);
}

static void on_clock_size(GtkRange *r, gpointer d)
{
    (void)d;
    if (S.quiet) return;
    double v = gtk_range_get_value(r), to = round(v / 5) * 5;
    if (fabs(v - to) > 1e-6) { gtk_range_set_value(r, to); return; }
    if (S.slide && !S.size_moved) slide_flush();
    if (S.slide) g_source_remove(S.slide);
    S.c.clock_size = (int)to;
    S.size_moved = true;
    show_clock_size();
    gtk_widget_queue_draw(S.clock_map);
    S.slide = g_timeout_add(120, slid, NULL);
}

static void build_clock(void)
{
    GtkWidget *p = panel(V_CLOCK, "Clock", V_DESKTOP), *h = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8), *say = text_label("Drag the clock to move it", "faint");
    add(p, para("Shows the time on top of any wallpaper.", "faint"));
    add(p, S.clock_style = segmented(kClock, COUNT(kClock), NULL, "Clock", G_CALLBACK(on_clock)));
    S.clock_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    S.clock_map = gtk_drawing_area_new();
    gtk_widget_set_can_focus(S.clock_map, TRUE);
    gtk_widget_set_margin_top(S.clock_map, 6);
    gtk_widget_add_events(S.clock_map, GDK_BUTTON_PRESS_MASK | GDK_BUTTON_RELEASE_MASK | GDK_BUTTON1_MOTION_MASK | GDK_KEY_PRESS_MASK | GDK_KEY_RELEASE_MASK);
    g_signal_connect(S.clock_map, "draw", G_CALLBACK(map_draw), NULL);
    g_signal_connect(S.clock_map, "button-press-event", G_CALLBACK(map_press), NULL);
    g_signal_connect(S.clock_map, "motion-notify-event", G_CALLBACK(map_motion), NULL);
    g_signal_connect(S.clock_map, "button-release-event", G_CALLBACK(map_release), NULL);
    g_signal_connect(S.clock_map, "key-press-event", G_CALLBACK(map_key), NULL);
    g_signal_connect(S.clock_map, "key-release-event", G_CALLBACK(map_keep_keys), NULL);
    g_signal_connect(S.clock_map, "focus-out-event", G_CALLBACK(map_keep_keys), NULL);
    add(S.clock_box, S.clock_map);
    S.clock_reset = gtk_button_new_with_label("Reset");
    gtk_button_set_relief(GTK_BUTTON(S.clock_reset), GTK_RELIEF_NONE);
    css(S.clock_reset, "link");
    set_name(S.clock_reset, "Put the clock back where it was at first");
    g_signal_connect(S.clock_reset, "clicked", G_CALLBACK(on_clock_reset), NULL);
    gtk_box_pack_start(GTK_BOX(h), say, TRUE, TRUE, 0);
    gtk_box_pack_end(GTK_BOX(h), S.clock_reset, FALSE, FALSE, 0);
    GtkSizeGroup *same = gtk_size_group_new(GTK_SIZE_GROUP_VERTICAL); /* as tall without Reset: nothing under it moves */
    gtk_size_group_add_widget(same, say);
    gtk_size_group_add_widget(same, S.clock_reset);
    g_object_unref(same);
    add(S.clock_box, h);
    S.clock_size = slider(S.clock_box, "Size", CLOCK_SIZE_MIN, CLOCK_SIZE_MAX, 5, &S.clock_size_v, G_CALLBACK(on_clock_size), NULL);
    gtk_widget_show_all(S.clock_box);
    gtk_widget_set_no_show_all(S.clock_box, TRUE);
    gtk_widget_set_no_show_all(S.clock_reset, TRUE);
    add(p, S.clock_box);
}

static void clock_refresh(void)
{
    const Config *c = &S.c;
    link_value(S.clock_v, kClock[c->clock], true);
    segment_set(S.clock_style, c->clock);
    set_shown(S.clock_box, c->clock != CLOCK_OFF);
    set_shown(S.clock_reset, c->clock_x != CLOCK_AUTO || c->clock_y != CLOCK_AUTO || c->clock_screen[0]);
    if (!S.size_moved) gtk_range_set_value(GTK_RANGE(S.clock_size), c->clock_size);
    show_clock_size();
    int tall = 0;
    map_layout(MAP_W);
    for (int i = 0; i < S.map.n; i++) tall = MAX(tall, S.map.at[i].y + S.map.at[i].height);
    gtk_widget_set_size_request(S.clock_map, -1, tall);
    gtk_widget_queue_draw(S.clock_map);
    map_say();
}

static void on_fps(GtkWidget *b, gpointer i) { if (chosen(b)) { edit()->fps = kFps[GPOINTER_TO_INT(i)]; saved(true); } }
static void on_quality(GtkWidget *b, gpointer i) { if (chosen(b)) { edit()->resolution = GPOINTER_TO_INT(i) + 1; saved(true); } }
static void on_fit(GtkWidget *b, gpointer i) { if (chosen(b)) { edit()->fit = (Fit)GPOINTER_TO_INT(i); saved(true); } }
static void on_order(GtkWidget *b, gpointer i) { if (chosen(b)) { edit()->rot_shuffle = GPOINTER_TO_INT(i) == 1; saved(true); } }

static void build_rules(void)
{
    GtkWidget *p = panel(V_RULES, "Playback rules", V_DESKTOP);
    S.covered = toggle(p, "Pause when covered", G_CALLBACK(on_switch), AT(pause_covered));
    S.battery = toggle(p, "Pause on battery", G_CALLBACK(on_switch), AT(pause_battery));
    add(p, link_row("Pause for apps", &S.apps_v, G_CALLBACK(on_go), GINT_TO_POINTER(V_APPS)));
    add(p, link_row("Change wallpaper", &S.rot_v, G_CALLBACK(on_go), GINT_TO_POINTER(V_ROT)));
    line(p);
    add(p, para("Frames per second, at most", "faint"));
    add(p, S.fps = segmented(kFpsLabel, COUNT(kFpsLabel), NULL, "Frames per second, at most", G_CALLBACK(on_fps)));
    S.fit_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    add(S.fit_box, text_label("Fit to screen", "faint"));
    add(S.fit_box, S.fit = segmented(kFit, COUNT(kFit), NULL, "Fit to screen", G_CALLBACK(on_fit)));
    S.quality_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    add(S.quality_box, text_label("Resolution", "faint"));
    add(S.quality_box, S.quality = segmented(kQuality, COUNT(kQuality), NULL, "Resolution", G_CALLBACK(on_quality)));
    S.web_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    S.web_net = toggle(S.web_box, "Let it use the internet", G_CALLBACK(on_switch), AT(web_internet));
    S.web_sound = toggle(S.web_box, "React to sound on this PC", G_CALLBACK(on_switch), AT(scene_sound));
    S.web_song = toggle(S.web_box, "Show what's playing", G_CALLBACK(on_switch), AT(scene_media));
    add(S.web_box, para("For pages that move with music or show the song. A page that you let use the internet never gets the song.", "faint"));
    GtkWidget *some[] = {S.fit_box, S.quality_box, S.web_box}; /* one of them, by the kind of wallpaper */
    for (int i = 0; i < COUNT(some); i++) {
        gtk_widget_show_all(some[i]);
        gtk_widget_set_no_show_all(some[i], TRUE);
        add(p, some[i]);
    }
}

/* ---- Change wallpaper ---------------------------------------------------- */

static void on_every(GtkComboBox *b, gpointer d)
{
    (void)d;
    int i = gtk_combo_box_get_active(b);
    if (S.quiet || i < 0 || i >= COUNT(kEvery)) return; /* past the list: a time set with a command, as it is */
    edit()->rot_every = kEvery[i].minutes;
    saved(true);
}
static void on_clear(GtkButton *b, gpointer d) { (void)b; (void)d; edit()->rot_count = 0; saved(true); }

static void build_rot(void)
{
    GtkWidget *p = panel(V_ROT, "Change wallpaper", V_RULES), *h;
    add(p, para("Moves on to the next wallpaper in your list. It waits while the wallpaper is paused, so you see the change.", "faint"));
    S.rot_on = toggle(p, "Change automatically", G_CALLBACK(on_switch), AT(rot_on));
    S.rot_every = combo_new();
    for (int i = 0; i < COUNT(kEvery); i++) gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(S.rot_every), kEvery[i].label);
    set_name(S.rot_every, "Every");
    g_signal_connect(S.rot_every, "changed", G_CALLBACK(on_every), NULL);
    add(p, row("Every", S.rot_every));
    add(p, S.rot_order = segmented(kOrder, COUNT(kOrder), NULL, NULL, G_CALLBACK(on_order)));
    line(p);
    h = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    S.rot_count = para("", NULL);
    gtk_label_set_max_width_chars(GTK_LABEL(S.rot_count), 22);
    S.rot_clear = gtk_button_new_with_label("Clear");
    gtk_button_set_relief(GTK_BUTTON(S.rot_clear), GTK_RELIEF_NONE);
    css(S.rot_clear, "link");
    set_name(S.rot_clear, "Clear the list");
    g_signal_connect(S.rot_clear, "clicked", G_CALLBACK(on_clear), NULL);
    gtk_box_pack_start(GTK_BOX(h), S.rot_count, TRUE, TRUE, 0);
    gtk_box_pack_end(GTK_BOX(h), S.rot_clear, FALSE, FALSE, 0);
    add(p, h);
    add(p, S.rot_hint = para("", "faint"));
}

/* ---- Pause for apps ------------------------------------------------------ */

/* Can this window ask the desktop which programs are open? */
static bool open_known(void)
{
    const char *wl = getenv("WAYLAND_DISPLAY");
    return !(wl && *wl) || getenv("SWAYSOCK") || getenv("HYPRLAND_INSTANCE_SIGNATURE");
}

/* Can the engine ask it which window is in front? (apps.c, kwin.c) */
static bool front_known(void)
{
    const char *desk = getenv("XDG_CURRENT_DESKTOP");
    return open_known() || (desk && strstr(desk, "KDE"));
}

static void add_pid(GHashTable *exes, long pid)
{
    char path[64], *exe;
    if (pid <= 0 || pid == getpid()) return;
    snprintf(path, sizeof path, "/proc/%ld/exe", pid);
    if ((exe = g_file_read_link(path, NULL))) {
        char *gone = strstr(exe, " (deleted)");
        if (gone) *gone = 0;
        g_hash_table_add(exes, g_path_get_basename(exe));
    }
    g_free(exe);
}

#ifdef GDK_WINDOWING_X11
static long *x_longs(Display *x, Window w, const char *prop, Atom type, long max, unsigned long *n)
{
    Atom real;
    int format;
    unsigned long more;
    unsigned char *data = NULL;
    gdk_x11_display_error_trap_push(gdk_display_get_default()); /* a window may close meanwhile */
    int r = XGetWindowProperty(x, w, XInternAtom(x, prop, False), 0, max, False, type, &real, &format, n, &more, &data);
    if (gdk_x11_display_error_trap_pop(gdk_display_get_default()) || r != Success || format != 32) *n = 0;
    return (long *)data;
}
#endif

/* The programs that have a window open, by file name: what apps.c compares. */
static GHashTable *open_programs(void)
{
    GHashTable *exes = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    static char out[4 << 20];
    char *sway[] = {"swaymsg", "-r", "-t", "get_tree", NULL}, *hypr[] = {"hyprctl", "-j", "clients", NULL};
    const char *wl = getenv("WAYLAND_DISPLAY");
    if (wl && *wl) {
        if (run_capture(getenv("SWAYSOCK") ? sway : hypr, out, sizeof out, NULL))
            for (char *p = out; (p = strstr(p, "\"pid\"")); ) { p += 5; add_pid(exes, strtol(p + strspn(p, ": \t"), NULL, 10)); }
        return exes;
    }
#ifdef GDK_WINDOWING_X11
    if (GDK_IS_X11_DISPLAY(gdk_display_get_default())) {
        Display *x = gdk_x11_get_default_xdisplay();
        unsigned long n = 0;
        long *wins = x_longs(x, gdk_x11_get_default_root_xwindow(), "_NET_CLIENT_LIST", XA_WINDOW, 1024, &n);
        for (unsigned long i = 0; i < n; i++) {
            unsigned long k = 0;
            long *pid = x_longs(x, (Window)wins[i], "_NET_WM_PID", XA_CARDINAL, 1, &k);
            if (k) add_pid(exes, pid[0]);
            if (pid) XFree(pid);
        }
        if (wins) XFree(wins);
    }
#endif
    return exes;
}

/* The name people know a program by, from its entry in the applications menu. */
static char *program_label(const char *exe)
{
    char *name = NULL;
    GList *all = g_app_info_get_all();
    for (GList *l = all; l && !name; l = l->next) {
        const char *run = g_app_info_get_executable(l->data);
        if (run && !strcasecmp(file_name(run), exe) && g_app_info_should_show(l->data)) name = g_strdup(g_app_info_get_display_name(l->data));
    }
    g_list_free_full(all, g_object_unref);
    return name ? name : g_strdup(exe);
}

static void app_add(const char *exe)
{
    char *label = program_label(exe);
    Config *c = edit();
    bool have = false;
    for (int i = 0; i < c->app_count; i++) have |= !strcasecmp(c->app[i], exe);
    if (!have && c->app_count < APP_MAX) {
        g_strlcpy(c->app[c->app_count], exe, APP_NAME);
        g_strlcpy(c->app_label[c->app_count++], label, APP_NAME);
    }
    saved(true);
    g_free(label);
}

static void on_app_remove(GtkButton *b, gpointer d)
{
    const char *exe = g_object_get_data(G_OBJECT(b), "exe");
    (void)d;
    Config *c = edit();
    for (int i = 0; i < c->app_count; i++)
        if (!strcmp(c->app[i], exe)) {
            memmove(c->app[i], c->app[i + 1], (size_t)(c->app_count - i - 1) * APP_NAME);
            memmove(c->app_label[i], c->app_label[i + 1], (size_t)(c->app_count - i - 1) * APP_NAME);
            c->app_count--;
            break;
        }
    saved(true);
}

static void on_app_pick(GtkMenuItem *m, gpointer exe) { (void)m; app_add(exe); }

static void on_app_browse(GtkMenuItem *m, gpointer d)
{
    (void)m; (void)d;
    GtkFileChooserNative *n = gtk_file_chooser_native_new("Pause the wallpaper for this app", GTK_WINDOW(S.win), GTK_FILE_CHOOSER_ACTION_OPEN, "_Choose", "_Cancel");
    gtk_file_chooser_set_current_folder(GTK_FILE_CHOOSER(n), "/usr/bin");
    if (gtk_native_dialog_run(GTK_NATIVE_DIALOG(n)) == GTK_RESPONSE_ACCEPT) {
        char *f = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(n)), *real = f ? realpath(f, NULL) : NULL; /* the running program goes by its real name */
        if (f) app_add(file_name(real ? real : f));
        free(real);
        g_free(f);
    }
    g_object_unref(n);
}

static void on_apps_add(GtkButton *b, gpointer d)
{
    (void)d;
    GHashTable *exes = open_programs();
    GList *names = g_list_sort(g_hash_table_get_keys(exes), (GCompareFunc)(void (*)(void))g_ascii_strcasecmp);
    GtkWidget *m = gtk_menu_new(), *i;
    for (GList *l = names; l; l = l->next) {
        char *label = program_label(l->data);
        bool have = false;
        for (int k = 0; k < S.c.app_count; k++) have |= !strcasecmp(S.c.app[k], l->data);
        i = gtk_menu_item_new_with_label(label);
        gtk_widget_set_sensitive(i, !have);
        g_signal_connect_data(i, "activate", G_CALLBACK(on_app_pick), g_strdup(l->data), (GClosureNotify)(void (*)(void))g_free, 0);
        gtk_menu_shell_append(GTK_MENU_SHELL(m), i);
        g_free(label);
    }
    if (!names && open_known()) {
        i = gtk_menu_item_new_with_label("No other apps are open");
        gtk_widget_set_sensitive(i, FALSE);
        gtk_menu_shell_append(GTK_MENU_SHELL(m), i);
    }
    if (names || open_known()) gtk_menu_shell_append(GTK_MENU_SHELL(m), gtk_separator_menu_item_new());
    i = gtk_menu_item_new_with_label("Browse for a program\xE2\x80\xA6");
    g_signal_connect(i, "activate", G_CALLBACK(on_app_browse), NULL);
    gtk_menu_shell_append(GTK_MENU_SHELL(m), i);
    gtk_menu_attach_to_widget(GTK_MENU(m), GTK_WIDGET(b), NULL);
    g_signal_connect(m, "selection-done", G_CALLBACK(gtk_widget_destroy), NULL);
    gtk_widget_show_all(m);
    gtk_menu_popup_at_widget(GTK_MENU(m), GTK_WIDGET(b), GDK_GRAVITY_SOUTH_WEST, GDK_GRAVITY_NORTH_WEST, NULL);
    g_list_free(names);
    g_hash_table_destroy(exes);
}

static void build_apps(void)
{
    GtkWidget *p = panel(V_APPS, "Pause for apps", V_RULES);
    add(p, para("The wallpaper pauses while you use one of these apps, even when its window doesn't fill the screen.", "faint"));
    if (!front_known()) add(p, para("This desktop doesn't tell livewall which app you are using, so the list does nothing here. It works on X11 desktops, Sway, Hyprland and KDE Plasma.", "warn"));
    line(p);
    add(p, S.apps_list = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4));
    add(p, S.apps_add = button("list-add-symbolic", "Add app", G_CALLBACK(on_apps_add)));
}

static void apps_refresh(void)
{
    static guint shown;
    guint sig = (guint)S.c.app_count + 1;
    for (int i = 0; i < S.c.app_count; i++) sig = sig * 31 + g_str_hash(S.c.app[i]);
    if (sig == shown) return;
    shown = sig;
    gtk_container_foreach(GTK_CONTAINER(S.apps_list), (GtkCallback)(void (*)(void))gtk_widget_destroy, NULL);
    if (!S.c.app_count) add(S.apps_list, text_label("No apps yet", "faint"));
    for (int i = 0; i < S.c.app_count; i++) {
        GtkWidget *b = gtk_button_new_from_icon_name("window-close-symbolic", GTK_ICON_SIZE_BUTTON);
        char *say = g_strdup_printf("Remove %s", S.c.app_label[i]);
        gtk_button_set_relief(GTK_BUTTON(b), GTK_RELIEF_NONE);
        g_object_set_data_full(G_OBJECT(b), "exe", g_strdup(S.c.app[i]), g_free);
        gtk_widget_set_tooltip_text(b, "Remove");
        g_signal_connect(b, "clicked", G_CALLBACK(on_app_remove), NULL);
        add(S.apps_list, row(S.c.app_label[i], b));
        set_name(b, say);
        g_free(say);
    }
    gtk_widget_show_all(S.apps_list);
    bool room = S.c.app_count < APP_MAX;
    gtk_button_set_label(GTK_BUTTON(S.apps_add), room ? "Add app" : "The list is full");
    gtk_widget_set_sensitive(S.apps_add, room);
}

/* ---- Scenes ---------------------------------------------------------------- */

/* What the log says about this scene since it was last opened ("scene: opening
   <file>", scene.c), with its place on this PC cut out. To g_free(); NULL if
   it hasn't been shown yet. */
static char *scene_report_text(const char *wall)
{
    char path[PATH_LEN + 16], *log = NULL;
    snprintf(path, sizeof path, "%s/livewall.log", config_dir());
    if (!g_file_get_contents(path, &log, NULL, NULL)) return NULL;
    static const char mark[] = "scene: ", opens[] = "scene: opening ";
    char **lines = g_strsplit(log, "\n", -1);
    GString *all = g_string_new(NULL);
    bool ours = false;
    for (int i = 0; lines[i]; i++) {
        char *m = strstr(lines[i], mark);
        if (!m) continue;
        if (g_str_has_prefix(m, opens)) { ours = !strcmp(m + sizeof opens - 1, wall); if (ours) g_string_truncate(all, 0); }
        else if (ours) {
            char **parts = g_strsplit(m + sizeof mark - 1, wall, -1), *line = g_strjoinv("\xE2\x80\xA6", parts);
            if (all->len < 3000) g_string_append_printf(all, "%s\n", line);
            g_strfreev(parts);
            g_free(line);
        }
    }
    g_strfreev(lines);
    g_free(log);
    if (!all->len) g_string_append(all, ours ? "nothing left out\n" : "");
    return g_string_free(all, !all->len);
}

/* The graphics card, from the engine's last start. */
static char *graphics_name(void)
{
    char path[PATH_LEN + 16], *log = NULL, *name = NULL;
    snprintf(path, sizeof path, "%s/livewall.log", config_dir());
    if (g_file_get_contents(path, &log, NULL, NULL)) {
        char *at = g_strrstr(log, "GPU: ");
        if (at) name = g_strndup(at + 5, strcspn(at + 5, "\n"));
    }
    g_free(log);
    return name ? name : g_strdup("not known");
}

/* Opens a GitHub page filled in with what helps to find the difference.
   Nothing is sent until the user has read it and presses Submit there. */
static void on_report(GtkButton *b, gpointer d)
{
    (void)b; (void)d;
    const char *wall = desk_wall(), *desk = getenv("XDG_CURRENT_DESKTOP");
    char id[32];
    bool ws = import_workshop_id(wall, id, sizeof id);
    struct utsname u = {0};
    GdkRectangle r = {0};
    GdkMonitor *m = gdk_display_get_monitor_at_window(gdk_display_get_default(), gtk_widget_get_window(S.win));
    int k = m ? gdk_monitor_get_scale_factor(m) : 1;
    if (m) gdk_monitor_get_geometry(m, &r);
    uname(&u);
    char *found = scene_report_text(wall), *gpu = graphics_name();
    char *title = g_strdup_printf("Scene looks different: %s%s%s%s", wall_name(wall), ws ? " (" : "", ws ? id : "", ws ? ")" : "");
    char *shop = ws ? g_strdup_printf("**Workshop:** https://steamcommunity.com/sharedfiles/filedetails/?id=%s\n", id) : g_strdup("");
    char *body = g_strdup_printf("**What looks different from Wallpaper Engine?**\n\n(A screenshot from each helps the most: paste them here.)\n\n---\n"
                                 "**Wallpaper:** %s\n%s**livewall:** %s \xC2\xB7 **Linux:** %s, %s \xC2\xB7 **Screen:** %d\xC3\x97%d \xC2\xB7 **Ultra:** %s\n"
                                 "**Graphics:** %s\n\n**What livewall's scene player found:**\n```\n%s\n```\n",
                                 wall_name(wall), shop, LW_VERSION, u.release, desk && *desk ? desk : "unknown desktop", r.width * k, r.height * k,
                                 S.c.scene_ultra ? "on" : "off", gpu, found ? found : "(no report yet: show the scene for a few seconds first)");
    char *t = g_uri_escape_string(title, NULL, FALSE), *e = g_uri_escape_string(body, NULL, FALSE);
    char *url = g_strdup_printf("https://github.com/manndevani/LiveWallpaper/issues/new?title=%s&body=%s", t, e);
    open_uri(url);
    char *all[] = {found, gpu, title, shop, body, t, e, url};
    for (int i = 0; i < COUNT(all); i++) g_free(all[i]);
}

static void build_scenes(void)
{
    GtkWidget *p = panel(V_SCENES, "Scenes", V_DESKTOP), *v;
    add(p, para("For every Wallpaper Engine scene.", "faint"));
    S.ultra = toggle(p, "Ultra glow for scenes made for it", G_CALLBACK(on_switch), AT(scene_ultra));
    add(p, para("Uses noticeably more graphics power and battery. Only changes scenes their authors made for Ultra.", "faint"));
    S.sound = toggle(p, "React to sound on this PC", G_CALLBACK(on_switch), AT(scene_sound));
    add(p, para("For scenes that move with music. livewall listens only while such a scene is on screen, and the sound never leaves this PC.", "faint"));
    S.media = toggle(p, "Show what's playing", G_CALLBACK(on_switch), AT(scene_media));
    add(p, para("For scenes that show the song another app plays. livewall asks your players only while such a scene is on screen, and nothing leaves this PC.", "faint"));
    add(p, link_row("Looks different?", &v, G_CALLBACK(on_report), NULL));
    link_value(v, "Report it", true);
}

/* ---- App settings --------------------------------------------------------- */

static bool newer(void) { return version_parse(S.c.update_latest) > version_parse(LW_VERSION); }

static void checked(GObject *p, GAsyncResult *r, gpointer d)
{
    (void)d;
    S.checking = g_subprocess_wait_check_finish(G_SUBPROCESS(p), r, NULL) ? 2 : 3;
    config_load(&S.c); /* what it found is kept there */
    refresh();
}

static void on_check(GtkButton *b, gpointer d)
{
    (void)b; (void)d;
    if (S.checking == 1) return;
    if (newer()) { open_uri(RELEASES_PAGE); return; }
    GSubprocess *p = g_subprocess_new(G_SUBPROCESS_FLAGS_STDOUT_SILENCE | G_SUBPROCESS_FLAGS_STDERR_SILENCE, NULL, sibling("livewall"), "-updates", "check", NULL);
    S.checking = p ? 1 : 3;
    if (p) { g_subprocess_wait_check_async(p, NULL, checked, NULL); g_object_unref(p); }
    refresh();
}

static void build_appset(void)
{
    GtkWidget *p = panel(V_APPSET, "App settings", -1);
    S.autostart = toggle(p, "Start with the desktop", G_CALLBACK(on_switch), AT(autostart));
    S.updates = toggle(p, "Tell me about new versions", G_CALLBACK(on_switch), AT(update_check));
    add(p, link_row("Updates", &S.update_v, G_CALLBACK(on_check), NULL));
}

/* ---- Lock screen ----------------------------------------------------------- */

static void on_lock_same(GtkSwitch *s, GParamSpec *p, gpointer d)
{
    (void)p; (void)d;
    if (S.quiet) return;
    bool same = gtk_switch_get_active(s);
    Config *c = edit();
    if (same) c->lock[0] = 0;
    else g_strlcpy(c->lock, c->current, sizeof c->lock);
    saved(false);
}

static void lock_ended(GPid pid, gint status, gpointer began)
{
    g_spawn_close_pid(pid);
    if (!WIFEXITED(status) || WEXITSTATUS(status)) tell("The screen couldn't be locked", "Neither swaylock-plugin nor this desktop's own lock screen (loginctl lock-session) answered.");
    g_free(began);
}

static void on_lock_now(GtkButton *b, gpointer d)
{
    (void)b; (void)d;
    char *argv[] = {(char *)sibling("livewall"), "-lock", NULL};
    run_detached(argv, lock_ended);
}

static void picture_made(GObject *p, GAsyncResult *r, gpointer button)
{
    char *out = NULL;
    gtk_widget_set_sensitive(button, TRUE);
    if (g_subprocess_communicate_utf8_finish(G_SUBPROCESS(p), r, &out, NULL, NULL) && g_subprocess_get_successful(G_SUBPROCESS(p)) && out) {
        g_strchomp(out);
        char *t = g_strdup_printf("%s\n\nUse it as the picture of your lock screen: in your desktop's settings, with \"swaylock -i\", or as the background in hyprlock's settings.", out);
        if (ask(GTK_MESSAGE_INFO, "The picture is ready", t, "Open its _folder")) {
            char *dir = g_path_get_dirname(out);
            open_folder(dir);
            g_free(dir);
        }
        g_free(t);
    } else tell("The picture couldn't be made", "The reason is in livewall.log (Open folder).");
    g_free(out);
}

static void on_lock_picture(GtkButton *b, gpointer d)
{
    (void)d;
    char size[32];
    GdkRectangle r = {0, 0, 1920, 1080};
    GdkMonitor *m = gdk_display_get_monitor_at_window(gdk_display_get_default(), gtk_widget_get_window(S.win));
    int k = m ? gdk_monitor_get_scale_factor(m) : 1;
    char dir[PATH_LEN - 16], out[PATH_LEN];
    if (m) gdk_monitor_get_geometry(m, &r);
    snprintf(size, sizeof size, "%dx%d", r.width * k, r.height * k);
    if (!user_dir("XDG_CACHE_HOME", ".cache", "livewall", dir, sizeof dir)) return;
    snprintf(out, sizeof out, "%s/lock.png", dir);
    GSubprocess *p = g_subprocess_new(G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_SILENCE, NULL, sibling("livewall"), "-lock-picture", out, size, NULL);
    if (!p) return;
    gtk_widget_set_sensitive(GTK_WIDGET(b), FALSE);
    g_subprocess_communicate_utf8_async(p, NULL, NULL, picture_made, b);
    g_object_unref(p);
}

static void on_lock_follow(GtkButton *b, gpointer d)
{
    (void)b; (void)d;
    slide_flush();
    Config *c = edit();
    for (int k = 0; k < SHOW_KEYS; k++) c->lock_show[k] = SHOW_SAME;
    if (is_model(shown_wall())) model_forget(c, shown_wall(), true);
    saved(false);
    gtk_widget_grab_focus(S.lock_same); /* the button is gone now */
}

static void build_lock(void)
{
    const char *wl = getenv("WAYLAND_DISPLAY");
    GtkWidget *p = panel(V_LOCK, NULL, 0);
    add(p, S.lock_title = para("", "heading"));
    add(p, S.lock_hint = para("Click a wallpaper to choose it", "faint"));
    add(p, S.rows[1].view_at = view_holder());
    S.lock_same = toggle(p, "Same as desktop", G_CALLBACK(on_lock_same), NULL);
    line(p);
    build_show(p, true);
    S.lock_follow = gtk_button_new_with_label("Use the desktop's settings");
    gtk_button_set_relief(GTK_BUTTON(S.lock_follow), GTK_RELIEF_NONE);
    gtk_widget_set_halign(S.lock_follow, GTK_ALIGN_START);
    css(S.lock_follow, "link");
    gtk_widget_set_no_show_all(S.lock_follow, TRUE);
    g_signal_connect(S.lock_follow, "clicked", G_CALLBACK(on_lock_follow), NULL);
    add(p, S.lock_follow);
    line(p);
    add(p, button("system-lock-screen-symbolic", "Lock now", G_CALLBACK(on_lock_now)));
    add(p, button("image-x-generic-symbolic", "Make a still picture", G_CALLBACK(on_lock_picture)));
    line(p);
    add(p, para(wl && *wl && on_path("swaylock-plugin")
                    ? "Locking uses swaylock-plugin, with this wallpaper moving behind the password box. It checks your password, not livewall."
                    : "Locking uses your desktop's own lock screen, which checks your password and shows its own background. To see this wallpaper there, make a still "
                      "picture and choose it in your desktop's settings. A moving one needs swaylock-plugin (Sway, Hyprland and similar).", "faint"));
}

/* ---- the bottom line ------------------------------------------------------- */

/* The newest report of livewall stopping unexpectedly that wasn't dismissed. */
static void crash_look(void)
{
    char *dir = g_build_filename(config_dir(), "crashes", NULL), *seen_file = g_build_filename(dir, ".seen", NULL), *seen = NULL;
    GDir *d = g_dir_open(dir, 0, NULL);
    S.crash[0] = 0;
    for (const char *n; d && (n = g_dir_read_name(d)); )
        if (g_str_has_prefix(n, "crash-") && g_str_has_suffix(n, ".txt") && strlen(n) >= 21 && strcmp(n, S.crash) > 0) g_strlcpy(S.crash, n, sizeof S.crash);
    if (d) g_dir_close(d);
    if (S.crash[0] && g_file_get_contents(seen_file, &seen, NULL, NULL) && strcmp(seen, S.crash) >= 0) S.crash[0] = 0;
    g_free(seen);
    g_free(seen_file);
    g_free(dir);
}

static void on_crash(GtkButton *b, gpointer report)
{
    (void)b;
    char *seen = g_build_filename(config_dir(), "crashes", ".seen", NULL);
    if (report) {
        char *argv[] = {(char *)sibling("livewall"), "-report", "open", NULL};
        g_spawn_async(NULL, argv, NULL, G_SPAWN_SEARCH_PATH, NULL, NULL, NULL, NULL);
    }
    g_file_set_contents(seen, S.crash, -1, NULL);
    g_free(seen);
    S.crash[0] = 0;
    refresh();
}

static void on_undo(GtkButton *b, gpointer d) { (void)b; (void)d; undo(); }
static void on_new(GtkButton *b, gpointer d) { (void)b; (void)d; open_uri(RELEASES_PAGE); }
static void on_version(GtkButton *b, gpointer d) { (void)b; (void)d; open_uri("https://github.com/manndevani/LiveWallpaper/releases/tag/v" LW_VERSION); }
static void on_folder(GtkButton *b, gpointer d) { (void)b; (void)d; open_folder(config_dir()); }

static void refresh(void);
static void status_refresh(void);

/* ---- why a shader or a 3D model can't be shown -------------------------------------------- */

/* livewall -check says it, once per version of the file. Known even while the
   wallpaper is paused, when the engine wouldn't notice a file that broke. */
static struct {
    char path[PATH_LEN], text[300]; /* text: "" if it can be shown */
    gint64 stamp;
    bool asking;
} Why;

static void why_done(GObject *p, GAsyncResult *r, gpointer d)
{
    char *out = NULL;
    (void)d;
    bool ok = g_subprocess_communicate_utf8_finish(G_SUBPROCESS(p), r, &out, NULL, NULL);
    Why.asking = false;
    g_strlcpy(Why.text, ok && out && !g_subprocess_get_successful(G_SUBPROCESS(p)) ? g_strstrip(out) : "", sizeof Why.text);
    g_free(out);
    if (ok && !Why.text[0] && S.state == ENGINE_ERROR) engine_signal(SIGHUP); /* the file was repaired: show it */
    if (S.win) status_refresh();
}

static const char *why_not(void)
{
    const char *id = S.c.current;
    GStatBuf st;
    if (kind_of(id) != KIND_CUSTOM_SHADER && (kind_of(id) != KIND_MODEL || S.state != ENGINE_ERROR)) return NULL; /* reading a model takes a moment: only when livewall couldn't show it */
    gint64 stamp = g_stat(id, &st) ? -1 : (gint64)st.st_mtime * 31 + st.st_size;
    if (!Why.asking && (strcmp(id, Why.path) || stamp != Why.stamp)) {
        g_strlcpy(Why.path, id, sizeof Why.path);
        Why.stamp = stamp;
        Why.text[0] = 0;
        GSubprocess *p = g_subprocess_new(G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_SILENCE, NULL, sibling("livewall"), "-check", id, NULL);
        if (p) {
            Why.asking = true;
            g_subprocess_communicate_utf8_async(p, NULL, NULL, why_done, NULL);
            g_object_unref(p);
        }
    }
    return Why.text[0] && !strcmp(id, Why.path) ? Why.text : NULL;
}

static const char *state_text(void)
{
    return engine_state_text(S.state);
}

static void status_refresh(void)
{
    const char *style = "", *why = why_not();
    char *t;
    if (S.adding) t = g_strdup("Looking at what you added\xE2\x80\xA6");
    else if (S.undo.on) t = g_strdup_printf("%s removed from your library \xC2\xB7 Ctrl+Z", wall_name(S.undo.path));
    else if (S.crash[0]) {
        const char *n = S.crash + 6; /* crash-YYYYMMDD-HHMMSS-… */
        t = g_strdup_printf("livewall stopped unexpectedly on %.4s-%.2s-%.2s at %.2s:%.2s", n, n + 4, n + 6, n + 9, n + 11);
        style = "warn";
    } else if (why || S.state == ENGINE_ERROR) {
        t = g_strdup_printf("%s can't be shown: %s", wall_name(S.c.current), why ? why : "see livewall.log (Open folder)");
        style = "bad";
    } else if (S.state == ENGINE_OFF) t = g_strdup("The wallpaper is not running");
    else if (!S.mem_kb) t = g_strdup(state_text());
    else {
        char *what = S.state == ENGINE_RUNNING && S.drawn_fps ? g_strdup_printf("%d frames a second at %d\xC3\x97%d", S.drawn_fps, S.draw_w, S.draw_h) : g_strdup(state_text());
        t = g_strdup_printf(S.mem_kb < 10240 ? "%s \xC2\xB7 Memory %.1f MB" : "%s \xC2\xB7 Memory %.0f MB", what, S.mem_kb / 1024.0);
        g_free(what);
    }
    set_label(S.status, t);
    gtk_widget_set_tooltip_text(S.status, t);
    css_set(S.status, "warn", !strcmp(style, "warn"));
    css_set(S.status, "bad", !strcmp(style, "bad"));
    g_free(t);
    set_shown(S.undo_b, S.undo.on);
    set_shown(S.crash_b, S.crash[0] && !S.undo.on);
    set_shown(S.crash_no, S.crash[0] && !S.undo.on);
    set_shown(S.new_b, S.c.update_check && newer());
}

static gboolean tick(gpointer d)
{
    (void)d;
    if (!S.win) return G_SOURCE_REMOVE; /* closed, with a file picker of it still open */
    EngineState was = S.state;
    pid_t pid = engine_pid(&S.state);
    engine_rate(&S.drawn_fps, &S.draw_w, &S.draw_h);
    if (S.ticks++ % 2 == 0) S.mem_kb = pid ? memory_of(pid, 0) : 0;
    if (S.view == V_CLOCK && S.c.clock) gtk_widget_queue_draw(S.clock_map); /* its picture tells the time too */
    if (S.state != was) refresh();
    else status_refresh();
    return G_SOURCE_CONTINUE;
}

static GtkWidget *foot_button(GtkWidget *box, const char *label, GCallback fn, gpointer data, bool sometimes)
{
    GtkWidget *b = gtk_button_new_with_label(label);
    gtk_button_set_relief(GTK_BUTTON(b), sometimes ? GTK_RELIEF_NORMAL : GTK_RELIEF_NONE);
    gtk_widget_set_no_show_all(b, sometimes);
    if (sometimes) gtk_widget_show(gtk_bin_get_child(GTK_BIN(b)));
    g_signal_connect(b, "clicked", fn, data);
    add(box, b);
    return b;
}

static GtkWidget *build_foot(void)
{
    GtkWidget *h = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    css(h, "foot");
    S.status = text_label("", NULL);
    gtk_label_set_ellipsize(GTK_LABEL(S.status), PANGO_ELLIPSIZE_END);
    gtk_box_pack_start(GTK_BOX(h), S.status, TRUE, TRUE, 0);
    S.undo_b = foot_button(h, "Undo", G_CALLBACK(on_undo), NULL, true);
    S.crash_b = foot_button(h, "Report it", G_CALLBACK(on_crash), GINT_TO_POINTER(1), true);
    S.crash_no = foot_button(h, "Dismiss", G_CALLBACK(on_crash), NULL, true);
    S.new_b = foot_button(h, "Get the new version", G_CALLBACK(on_new), NULL, true);
    set_name(foot_button(h, "v" LW_VERSION, G_CALLBACK(on_version), NULL, false), "livewall version " LW_VERSION ", what's new");
    GtkWidget *b = foot_button(h, "Open folder", G_CALLBACK(on_folder), NULL, false);
    gtk_button_set_image(GTK_BUTTON(b), gtk_image_new_from_icon_name("folder-open-symbolic", GTK_ICON_SIZE_MENU));
    gtk_button_set_always_show_image(GTK_BUTTON(b), TRUE);
    return h;
}

/* ---- everything follows config.ini ----------------------------------------- */

/* Whether this scene can show the song that is playing (SCENE_HAS_SONG), or has sounds of its own. */
static bool scene_has(const char *scene, int what)
{
    static char of[PATH_LEN];
    static int has;
    if (strcmp(of, scene)) {
        has = import_scene_has(scene);
        snprintf(of, sizeof of, "%s", scene);
    }
    return (has & what) != 0;
}

static void set_switch(GtkWidget *s, bool on) { gtk_switch_set_active(GTK_SWITCH(s), on); }

static void refresh(void)
{
    if (!S.win) return;
    const Config *c = &S.c;
    char t[128];
    bool was = S.quiet;
    if ((S.view == V_PLACE || S.view == V_ROOMS) && (!is_model(shown_wall()) || (S.view == V_ROOMS && show_get(c, lock_tab(), SHOW_LOOK) != SET_STUDIO))) {
        show_view(S.before_model); /* what the panel was about is gone */
        return;
    }
    S.quiet = true;
    rebuild_library();
    mark_cards(S.library);
    mark_cards(S.community);
    mark_cards(S.steam);

    /* Desktop */
    Kind k = kind_of(desk_wall());
    bool up = S.state != ENGINE_OFF, paused = S.state == ENGINE_PAUSED;
    set_label(S.badge, state_text());
    css_set(S.badge_dot, "ok", S.state == ENGINE_RUNNING);
    css_set(S.badge_dot, "bad", S.state == ENGINE_ERROR);
    css_set(S.badge_dot, "warn", up && S.state != ENGINE_RUNNING && S.state != ENGINE_ERROR);
    set_label(S.type, type_label(desk_wall()));
    set_label(S.title, wall_name(desk_wall()));
    gtk_button_set_label(GTK_BUTTON(S.pause), paused ? "Resume" : "Pause");
    gtk_image_set_from_icon_name(GTK_IMAGE(gtk_button_get_image(GTK_BUTTON(S.pause))), paused ? "media-playback-start-symbolic" : "media-playback-pause-symbolic", GTK_ICON_SIZE_BUTTON);
    gtk_widget_set_sensitive(S.pause, up);
    gtk_button_set_label(GTK_BUTTON(S.stop), up ? "Stop" : "Start");
    gtk_image_set_from_icon_name(GTK_IMAGE(gtk_button_get_image(GTK_BUTTON(S.stop))), up ? "media-playback-stop-symbolic" : "media-playback-start-symbolic", GTK_ICON_SIZE_BUTTON);
    css_set(S.stop, "suggested-action", !up);
    /* Not under a finger that is still moving one. */
    for (int i = 0; i < 2; i++) show_refresh(c, i, !S.slide || S.prop_moved >= 0 || S.size_moved || S.show_moved != i);
    view_place();
    props_refresh();
    clock_refresh();
    if (c->fps == FPS_SCREEN) strcpy(t, "Screen's rate");
    else snprintf(t, sizeof t, "%d fps", c->fps);
    link_value(S.rules_v, t, true);

    /* Playback rules */
    set_switch(S.covered, c->pause_covered);
    set_switch(S.battery, c->pause_battery);
    if (c->app_count) snprintf(t, sizeof t, "%d app%s", c->app_count, c->app_count == 1 ? "" : "s");
    else strcpy(t, "None");
    link_value(S.apps_v, t, true);
    segment_set(S.fps, c->fps == FPS_SCREEN ? 3 : c->fps <= 15 ? 0 : c->fps <= 30 ? 1 : 2);
    segment_set(S.fit, (int)c->fit);
    segment_set(S.quality, c->resolution >= 2);
    set_shown(S.fit_box, k == KIND_MEDIA);
    set_shown(S.quality_box, k == KIND_SHADER || k == KIND_CUSTOM_SHADER || /* a model that stands still is always as sharp as the screen */
              (k == KIND_MODEL && ((P.moves && !strcmp(P.moves_of, desk_wall())) || S.pose[0].v[SET_MOVE] != SET_STILL)));
    set_shown(S.scenes_row, k == KIND_SCENE);
    if (k == KIND_SCENE) set_shown(gtk_widget_get_parent(S.song), scene_has(desk_wall(), SCENE_HAS_SONG)); /* its whole row */
    set_shown(S.web_box, k == KIND_WEB);
    set_switch(S.web_net, c->web_internet);
    set_switch(S.web_sound, c->scene_sound);
    set_switch(S.ultra, c->scene_ultra);
    set_switch(S.sound, c->scene_sound);
    set_switch(S.media, c->scene_media);
    set_switch(S.song, c->scene_media);
    set_switch(S.own, c->own_sound);
    set_shown(gtk_widget_get_parent(S.own), /* only where there may be a sound to hear */
              k == KIND_WEB || (k == KIND_MEDIA && media_kind(desk_wall()) == MEDIA_VIDEO) || (k == KIND_SCENE && scene_has(desk_wall(), SCENE_HAS_SOUND)));
    set_switch(S.web_song, c->scene_media);
    snprintf(t, sizeof t, "%s%s%s", c->scene_ultra ? ", Ultra" : "", c->scene_sound ? ", sound" : "", c->scene_media ? ", playing" : "");
    if (t[0]) t[2] = g_ascii_toupper(t[2]); /* as on Windows: "Ultra, sound, playing" */
    link_value(S.scenes_v, t[0] ? t + 2 : "Off", true);
    apps_refresh();

    /* Change wallpaper */
    int every = -1;
    for (int i = 0; i < COUNT(kEvery); i++) if (kEvery[i].minutes == c->rot_every) every = i;
    set_switch(S.rot_on, c->rot_on);
    gtk_combo_box_text_remove(GTK_COMBO_BOX_TEXT(S.rot_every), COUNT(kEvery));
    snprintf(t, sizeof t, "%d minutes", c->rot_every);
    if (every < 0) gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(S.rot_every), t);
    gtk_combo_box_set_active(GTK_COMBO_BOX(S.rot_every), every < 0 ? COUNT(kEvery) : every);
    segment_set(S.rot_order, c->rot_shuffle);
    snprintf(t, sizeof t, "Every %d min", c->rot_every);
    link_value(S.rot_v, !c->rot_on ? "Off" : every >= 0 ? kEvery[every].brief : t, true);
    if (c->rot_count) snprintf(t, sizeof t, "%d wallpaper%s in the list", c->rot_count, c->rot_count == 1 ? "" : "s");
    else strcpy(t, "No wallpapers in the list");
    set_label(S.rot_count, t);
    set_shown(S.rot_clear, c->rot_count > 0);
    set_label(S.rot_hint, c->rot_count < 2 ? "Click wallpapers on the left to add them. It needs at least two."
                                           : "Click wallpapers on the left to add or remove them. The ones in the list have a check mark.");
    css_set(S.rot_hint, "warn", c->rot_count < 2 && c->rot_on);

    /* App settings, Lock screen */
    set_switch(S.autostart, c->autostart);
    set_switch(S.updates, c->update_check);
    if (newer()) snprintf(t, sizeof t, "Get %s", c->update_latest);
    link_value(S.update_v, S.checking == 1 ? "Checking\xE2\x80\xA6" : newer() ? t : S.checking == 2 ? "Up to date" : S.checking == 3 ? "Couldn't check" : "Check now",
               S.checking != 1 && (newer() || S.checking != 2));
    set_label(S.lock_title, wall_name(c->lock[0] ? c->lock : c->current));
    set_switch(S.lock_same, !c->lock[0]);
    bool own = false;
    for (int i = 0; i < SHOW_KEYS; i++) own |= c->lock_show[i] != SHOW_SAME;
    set_shown(S.lock_follow, own || S.pose[1].own);
    set_shown(S.lock_hint, !P.large); /* the library is there to click on */
    if (newer()) {
        snprintf(t, sizeof t, "Get version %s", c->update_latest);
        gtk_button_set_label(GTK_BUTTON(S.new_b), t);
        gtk_widget_show(gtk_bin_get_child(GTK_BIN(S.new_b)));
    }

    /* the screens */
    static char shown[1024];
    char now[1024] = "";
    for (int i = 0; i < S.nscreens; i++) {
        g_strlcat(now, S.ids[i], sizeof now);
        g_strlcat(now, screen_wall_of(c, S.ids[i]) ? " \xC2\xB7 its own wallpaper\n" : "\n", sizeof now);
    }
    if (strcmp(now, shown)) {
        strcpy(shown, now);
        gtk_combo_box_text_remove_all(GTK_COMBO_BOX_TEXT(S.screens));
        gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(S.screens), "All screens");
        char **each = g_strsplit(now, "\n", -1);
        for (int i = 0; each[i] && *each[i]; i++) gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(S.screens), each[i]);
        g_strfreev(each);
    }
    gtk_combo_box_set_active(GTK_COMBO_BOX(S.screens), S.screen);
    set_shown(S.screens, S.nscreens > 1 && !lock_tab());
    status_refresh();
    S.quiet = was;
}

static void left_show(void)
{
    gtk_stack_set_visible_child_name(GTK_STACK(S.left), P.large ? "view" : S.show == F_COMMUNITY ? "community" : S.show == F_STEAM ? "steam" : "library");
}

static void show_view(View v)
{
    char name[8];
    if (v == V_APPSET && S.view != V_APPSET) S.before_appset = S.view;
    slide_flush();
    S.view = v;
    snprintf(name, sizeof name, "%d", (int)v);
    gtk_stack_set_visible_child_name(GTK_STACK(S.side), name);
    S.quiet = true;
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(S.tab[lock_tab()]), TRUE);
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(S.gear), v == V_APPSET);
    S.quiet = false;
    refresh();
    if (v != V_DESKTOP && v != V_LOCK) gtk_widget_child_focus(gtk_stack_get_visible_child(GTK_STACK(S.side)), GTK_DIR_TAB_FORWARD);
}

/* ---- the window ------------------------------------------------------------ */

static void on_tab(GtkWidget *b, gpointer i) { if (chosen(b)) show_view(GPOINTER_TO_INT(i) ? V_LOCK : V_DESKTOP); }
/* A click on the tab that is already on, from one of its panels: back to it. */
static void on_tab_click(GtkWidget *b, gpointer i) { if (!S.quiet && gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(b)) && S.view != (GPOINTER_TO_INT(i) ? V_LOCK : V_DESKTOP)) show_view(GPOINTER_TO_INT(i) ? V_LOCK : V_DESKTOP); }
static void on_gear(GtkWidget *b, gpointer d) { (void)d; if (!S.quiet) show_view(gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(b)) ? V_APPSET : S.before_appset); }

static void on_filter(GtkWidget *b, gpointer i)
{
    if (!gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(b))) return;
    S.show = (Filter)GPOINTER_TO_INT(i);
    left_show();
    if (S.show == F_COMMUNITY) { if (!S.gstate) community_load(); }
    else if (S.show == F_STEAM) steam_moved(NULL, NULL);
    else {
        gtk_flow_box_invalidate_filter(GTK_FLOW_BOX(S.library));
        GdkWindow *all = gtk_viewport_get_bin_window(GTK_VIEWPORT(gtk_bin_get_child(GTK_BIN(S.lib_scroll))));
        if (all) gdk_window_invalidate_rect(all, NULL, TRUE); /* the glow around the one in use reaches past its card */
        gtk_adjustment_set_value(gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(S.lib_scroll)), 0);
    }
}

/* A click on any of them, also the one that is on: the large preview makes way for the wallpapers. */
static void on_filter_click(GtkWidget *b, gpointer d) { (void)b; (void)d; if (P.large) { P.large = false; refresh(); } }

static void on_screen(GtkComboBox *b, gpointer d)
{
    (void)d;
    if (S.quiet || gtk_combo_box_get_active(b) < 0) return;
    S.screen = gtk_combo_box_get_active(b);
    refresh();
}

/* The screens by the names the engine knows them by: livewall is asked. */
static void screens_here(GObject *p, GAsyncResult *r, gpointer d)
{
    (void)d;
    char *out = NULL;
    if (g_subprocess_communicate_utf8_finish(G_SUBPROCESS(p), r, &out, NULL, NULL) && g_subprocess_get_successful(G_SUBPROCESS(p)) && out) {
        char **lines = g_strsplit(out, "\n", -1), kept[SCREEN_ID] = "";
        if (screen_id()) g_strlcpy(kept, screen_id(), sizeof kept);
        S.nscreens = S.screen = 0;
        for (int i = 0; lines[i] && S.nscreens < SCREEN_MAX; i++) {
            size_t n = strcspn(lines[i], " ");
            if (!n || n >= SCREEN_ID || !lines[i][n] || !(strstr(lines[i], " builtin:") || strstr(lines[i], " /"))) continue;
            g_strlcpy(S.ids[S.nscreens++], lines[i], n + 1);
            if (!strcmp(S.ids[S.nscreens - 1], kept)) S.screen = S.nscreens;
        }
        g_strfreev(lines);
        refresh();
    }
    g_free(out);
}

static void ask_screens(void)
{
    GSubprocess *p = g_subprocess_new(G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_SILENCE, NULL, sibling("livewall"), "-screens", NULL);
    if (p) { g_subprocess_communicate_utf8_async(p, NULL, NULL, screens_here, NULL); g_object_unref(p); }
}
static void on_monitors(GdkScreen *s, gpointer d) { (void)s; (void)d; ask_screens(); }

static gboolean on_key(GtkWidget *w, GdkEventKey *e, gpointer d)
{
    (void)w; (void)d;
    GtkWidget *f = gtk_window_get_focus(GTK_WINDOW(S.win));
    bool ctrl = (e->state & gtk_accelerator_get_default_mod_mask()) == GDK_CONTROL_MASK, plain = !(e->state & gtk_accelerator_get_default_mod_mask());
    guint key = gdk_keyval_to_lower(e->keyval);
    if (key == GDK_KEY_Escape && plain) {
        static const View back[VIEWS] = {[V_RULES] = V_DESKTOP, [V_ROT] = V_RULES, [V_APPS] = V_RULES, [V_SCENES] = V_DESKTOP, [V_CLOCK] = V_DESKTOP};
        if (P.held) return TRUE;
        if (P.large && (S.view == V_DESKTOP || S.view == V_LOCK || S.view == V_PLACE || S.view == V_ROOMS)) { P.large = false; refresh(); return TRUE; }
        if (S.view == V_DESKTOP || S.view == V_LOCK) gtk_window_close(GTK_WINDOW(S.win));
        else show_view(S.view == V_APPSET ? S.before_appset : S.view == V_PLACE || S.view == V_ROOMS ? S.before_model : back[S.view]);
        return TRUE;
    }
    if (ctrl && key == GDK_KEY_z && S.undo.on) { undo(); return TRUE; }
    if (ctrl && (key == GDK_KEY_w || key == GDK_KEY_q)) { gtk_window_close(GTK_WINDOW(S.win)); return TRUE; }
    if ((key == GDK_KEY_Delete || key == GDK_KEY_KP_Delete) && plain && GTK_IS_FLOW_BOX_CHILD(f) && S.view != V_ROT) {
        Card *c = card_of(f);
        if (c && c->id[0] && c->g < 0 && !builtin(c->id)) { remove_wall(c->id); return TRUE; }
    }
    return FALSE;
}

/* config.ini was changed: by a command, by the engine (Change wallpaper), or by us. */
static gboolean reload(gpointer d)
{
    (void)d;
    S.lock = config_lock();
    config_load(&S.c);
    config_unlock(S.lock);
    refresh();
    *(guint *)g_object_get_data(G_OBJECT(S.win), "reload") = 0;
    return G_SOURCE_REMOVE;
}

static void on_config(GFileMonitor *m, GFile *f, GFile *o, GFileMonitorEvent e, gpointer d)
{
    (void)m; (void)e; (void)d;
    guint *timer = g_object_get_data(G_OBJECT(S.win), "reload");
    char *a = g_file_get_basename(f), *b = o ? g_file_get_basename(o) : NULL;
    if ((!g_strcmp0(a, "config.ini") || !g_strcmp0(b, "config.ini")) && !*timer) *timer = g_timeout_add(50, reload, NULL);
    g_free(a);
    g_free(b);
}

/* ---- the look: livewall's own, as on Windows (settings.cpp load_theme) ------- */

static struct {
    GtkCssProvider *css;
    char *now;                  /* the style sheet in use */
    bool contrast, has_accent;  /* what the desktop's portal says */
    GdkRGBA accent;
} L;

static double light_of(double v) { return v <= 0.04045 ? v / 12.92 : pow((v + 0.055) / 1.055, 2.4); }
static double luminance(const GdkRGBA *c) { return 0.2126 * light_of(c->red) + 0.7152 * light_of(c->green) + 0.0722 * light_of(c->blue); }
static double contrast(const GdkRGBA *a, const GdkRGBA *b)
{
    double x = luminance(a), y = luminance(b);
    return (MAX(x, y) + 0.05) / (MIN(x, y) + 0.05);
}

/* As Windows' accent palette: a lighter shade on dark, a darker one on light,
   just far enough to read as text on every surface (4.5:1, WCAG AA). */
static void accent_shade(GdkRGBA *c, bool dark)
{
    GdkRGBA under;
    double to = dark ? 1 : 0;
    gdk_rgba_parse(&under, dark ? "#323232" : "#efefef"); /* the surface nearest to it */
    for (int i = 0; i < 40 && contrast(c, &under) < 4.5; i++) {
        c->red += (to - c->red) * 0.05;
        c->green += (to - c->green) * 0.05;
        c->blue += (to - c->blue) * 0.05;
    }
}

#define COLORS(bg, panel, card, hover, line, text, sub, blank, knob, scrim) \
    "@define-color lw_bg " bg "; @define-color lw_panel " panel "; @define-color lw_card " card "; @define-color lw_hover " hover ";" \
    "@define-color lw_line " line "; @define-color lw_text " text "; @define-color lw_sub " sub "; @define-color lw_blank " blank ";" \
    "@define-color lw_knob " knob "; @define-color lw_scrim " scrim ";"
#define STATES(ok, warn, bad, danger, on_danger, on_scrim) \
    "@define-color lw_ok " ok "; @define-color lw_warn " warn "; @define-color lw_bad " bad ";" \
    "@define-color lw_danger " danger "; @define-color lw_on_danger " on_danger "; @define-color lw_on_scrim " on_scrim ";"

static const char kDark[] = COLORS("#1c1c1c", "#232323", "#2a2a2a", "#323232", "#383838", "#f2f2f2", "#a6a6a6", "#161616", "#f2f2f2", "alpha(black,0.55)")
                            STATES("#3fb950", "#d29922", "#e5534b", "#c42b1c", "white", "white") "@define-color lw_dot #3fb950;";
/* The status colors are words here too, so on light they are darker than Windows' dots. */
static const char kLight[] = COLORS("#f7f7f7", "#efefef", "#ffffff", "#f3f3f3", "#dddddd", "#1a1a1a", "#5f5f5f", "#e9e9e9", "#ffffff", "alpha(black,0.55)")
                             STATES("#1a7f37", "#855600", "#b3261e", "#c42b1c", "white", "white") "@define-color lw_dot #3fb950;";
/* High contrast: the desktop's own colors and nothing else, and its own controls (kControls is left out). */
static const char kContrast[] = COLORS("@theme_bg_color", "@theme_bg_color", "@theme_base_color", "@theme_base_color", "@borders", "@theme_fg_color", "@theme_fg_color",
                                       "@theme_bg_color", "@theme_fg_color", "@theme_bg_color")
                                STATES("@theme_fg_color", "@theme_fg_color", "@theme_fg_color", "@theme_selected_bg_color", "@theme_selected_fg_color", "@theme_fg_color")
                                "@define-color lw_accent @theme_selected_bg_color; @define-color lw_on_accent @theme_selected_fg_color; @define-color lw_link @theme_fg_color;"
                                "@define-color lw_dot @theme_selected_bg_color; .inuse { box-shadow: 0 0 0 1px @theme_selected_fg_color; }"; /* its edge shows on any picture */

/* livewall's own parts. */
static const char kCss[] =
    ".card { border: 1px solid @lw_line; border-radius: 7px; padding: 5px; background-color: alpha(@lw_card, 0.6); color: @lw_sub; }"
    ".card:hover { border-color: @lw_sub; background-color: @lw_card; color: @lw_text; }"
    ".card.current { border-color: @lw_accent; box-shadow: inset 0 0 0 1px @lw_accent, 0 0 0 2px alpha(@lw_accent, 0.35); background-color: @lw_card; color: @lw_text; }"
    ".card:focus { outline: 2px solid @lw_text; outline-offset: -2px; -gtk-outline-radius: 7px; }"
    ".card.room { padding: 2px; }"
    ".small { font-size: 0.86em; }"
    ".card.tile { border-style: dashed; }"
    ".card.tile label { color: @lw_text; }"
    ".card.tile .faint { color: @lw_sub; }"
    ".card.tile .link label { color: @lw_link; }"
    ".card .blank { background-color: @lw_blank; border-radius: 4px; color: @lw_sub; }"
    ".mark { background-color: @lw_accent; color: @lw_on_accent; border-radius: 10px; padding: 2px; margin: 5px; }"
    ".inuse { background-color: @lw_dot; border-radius: 4px; min-width: 8px; min-height: 8px; margin: 5px; }"
    ".badge { border: 1px solid @lw_line; border-radius: 4px; padding: 2px 8px; background-color: @lw_card; }"
    ".heading { font-weight: 600; font-size: 1.15em; }"
    ".faint { color: @lw_sub; }"
    ".go { color: @lw_link; }"
    ".ok { color: @lw_ok; } .warn { color: @lw_warn; } .bad { color: @lw_bad; }"
    ".side { background-color: @lw_panel; border-left: 1px solid @lw_line; }"
    ".foot { background-color: @lw_panel; border-top: 1px solid @lw_line; padding: 3px 10px 3px 14px; color: @lw_sub; font-size: 0.92em; }"
    ".swatch { border: 1px solid @lw_line; border-radius: 3px; }"
    ".bar { padding: 12px 14px 10px 14px; }"
    ".side .bar { padding: 14px 16px 0 16px; }"
    ".under { border-bottom: 1px solid @lw_line; }"
    ".side button image + label, .foot button image + label { margin-left: 4px; }"
    ".link, .foot button, .row { padding: 2px 6px; min-height: 0; }"
    ".row { padding: 4px 6px; margin: 0 -6px; font-weight: normal; }"
    ".remove { min-width: 20px; min-height: 20px; padding: 0; margin: 5px; border-radius: 12px; opacity: 0; }"
    ".card:hover .remove, .card:focus .remove { opacity: 1; }";

/* The toolkit's controls inside the window, in livewall's look. Menus, file
   dialogs and questions stay the desktop's own. */
#define PLAIN "background-image: none; box-shadow: none; text-shadow: none; -gtk-icon-shadow: none; "
static const char kControls[] =
    ".lw { " PLAIN "background-color: @lw_bg; color: @lw_text; }"
    ".lw scrolledwindow, .lw viewport, .lw stack, .lw flowbox { " PLAIN "background-color: transparent; border: none; }"
    ".lw undershoot, .lw overshoot { background: none; box-shadow: none; }"
    ".lw separator { background: @lw_line; min-width: 1px; min-height: 1px; }"
    ".lw button { " PLAIN "background-color: @lw_card; color: @lw_text; border: 1px solid @lw_line; border-radius: 5px; padding: 4px 10px; min-height: 20px; min-width: 16px; font-weight: normal; transition: none; }"
    ".lw button label, .lw button image { text-shadow: none; -gtk-icon-shadow: none; }"
    ".lw button:hover, .lw button:active { background-color: @lw_hover; }"
    ".lw button:disabled { background-color: @lw_card; color: @lw_sub; opacity: 0.7; }"
    ".lw button:checked, .lw button.suggested-action { background-color: @lw_accent; border-color: @lw_accent; color: @lw_on_accent; }"
    ".lw button.suggested-action:hover { background-color: mix(@lw_accent, @lw_text, 0.12); }"
    ".lw button.flat { background-color: transparent; border-color: transparent; }"
    ".lw button.flat:hover { background-color: @lw_hover; }"
    ".lw button:focus, .lw switch:focus, .lw scale:focus, .lw entry:focus { outline: 2px solid @lw_text; outline-offset: 0; -gtk-outline-radius: 6px; }"
    ".lw button.link { color: @lw_link; padding: 2px 6px; min-height: 0; }"
    ".lw button.row { padding: 3px 6px; min-height: 20px; }"
    ".lw .foot button { padding: 1px 6px; min-height: 18px; }"
    ".lw .foot button.flat { color: @lw_sub; }"
    ".lw .foot button.flat:hover { color: @lw_text; }"
    ".lw .linked { background-color: @lw_card; border: 1px solid @lw_line; border-radius: 5px; padding: 1px; }"
    ".lw .linked > button { background-color: transparent; border: none; border-radius: 4px; color: @lw_sub; padding: 2px 4px; min-height: 20px; }"
    ".lw .linked > button:hover { background-color: @lw_hover; }"
    ".lw .linked > button:checked { background-color: @lw_accent; color: @lw_on_accent; }"
    ".lw .linked.tight > button { padding: 2px 1px; font-size: 0.92em; }"
    ".lw button.onpic { min-width: 20px; min-height: 20px; padding: 1px; border: 1px solid transparent; border-radius: 4px; background-color: @lw_scrim; color: @lw_on_scrim; }"
    ".lw button.onpic:hover { border-color: @lw_on_scrim; }"
    ".lw button.onpic:checked { background-color: @lw_accent; color: @lw_on_accent; }"
    ".lw .linked.pills { background-color: transparent; border: none; padding: 0; }"
    ".lw .linked.pills > button { border: 1px solid transparent; border-radius: 5px; padding: 1px 9px; margin-right: 4px; }"
    ".lw .linked.pills > button:checked { background-color: @lw_card; border-color: @lw_line; color: @lw_text; }"
    ".lw button.remove { min-width: 20px; min-height: 20px; padding: 0; border: none; border-radius: 10px; background-color: @lw_scrim; color: @lw_on_scrim; }"
    ".lw button.remove:hover { background-color: @lw_danger; color: @lw_on_danger; }"
    ".lw switch { " PLAIN "background-color: @lw_card; border: 1px solid @lw_sub; border-radius: 9px; padding: 0; min-width: 0; min-height: 0; font-size: 1px; transition: none; }"
    ".lw switch image { -gtk-icon-source: none; color: transparent; min-width: 0; min-height: 0; margin: 0; padding: 0; }"
    ".lw switch slider { " PLAIN "background-color: @lw_sub; border: none; border-radius: 50%; min-width: 10px; min-height: 10px; margin: 3px; padding: 0; transition: none; }"
    ".lw switch:hover slider { min-width: 12px; min-height: 12px; margin: 2px; }"
    ".lw switch:checked { background-color: @lw_accent; border-color: @lw_accent; }"
    ".lw switch:checked slider { background-color: @lw_on_accent; }"
    ".lw scale { padding: 7px 7px; min-height: 0; min-width: 0; }"
    ".lw scale trough { " PLAIN "background-color: @lw_line; border: none; border-radius: 2px; min-height: 4px; }"
    ".lw scale highlight { " PLAIN "background-color: @lw_accent; border: none; border-radius: 2px; min-height: 4px; }"
    ".lw scale slider { " PLAIN "background-color: @lw_knob; border: 1px solid mix(@lw_line, @lw_sub, 0.6); border-radius: 50%; min-width: 10px; min-height: 10px; margin: -4px; padding: 0; transition: none; }"
    ".lw scale:hover slider, .lw scale slider:active { min-width: 12px; min-height: 12px; margin: -5px; }"
    ".lw entry { " PLAIN "background-color: @lw_card; color: @lw_text; caret-color: @lw_text; border: 1px solid @lw_line; border-radius: 5px; padding: 3px 8px; min-height: 20px; }"
    ".lw entry selection { background-color: @lw_accent; color: @lw_on_accent; }"
    ".lw combobox button { padding: 2px 8px; }"
    ".lw combobox arrow { color: @lw_sub; min-width: 12px; min-height: 12px; }"
    ".lw scrollbar { " PLAIN "background-color: transparent; border: none; }"
    ".lw scrollbar trough { " PLAIN "background-color: transparent; border: none; }"
    ".lw scrollbar slider { " PLAIN "background-color: mix(@lw_line, @lw_sub, 0.4); border: 2px solid transparent; border-radius: 6px; min-width: 4px; min-height: 24px; }"
    ".lw scrollbar slider:hover { background-color: @lw_sub; }";

/* Makes the style sheet for the desktop's light, dark or high contrast look. */
static void look_load(void)
{
    static bool busy; /* a new sheet makes GTK say "style-updated" again */
    if (busy || !S.win) return;
    GtkStyleContext *x = gtk_widget_get_style_context(S.win);
    GdkRGBA bg, a;
    char *theme = g_strdup(getenv("GTK_THEME")), *sheet; /* it goes before the setting */
    if (!theme || !*theme) { g_free(theme); g_object_get(gtk_settings_get_default(), "gtk-theme-name", &theme, NULL); }
    char *low = g_ascii_strdown(theme ? theme : "", -1);
    if (L.contrast || strstr(low, "contrast")) sheet = g_strconcat(kContrast, kCss, NULL);
    else {
        bool dark = gtk_style_context_lookup_color(x, "theme_bg_color", &bg) && luminance(&bg) < 0.18;
        if (L.has_accent) a = L.accent;
        else if (!gtk_style_context_lookup_color(x, "theme_selected_bg_color", &a)) gdk_rgba_parse(&a, "#3584e4");
        accent_shade(&a, dark);
        char t[200];
        snprintf(t, sizeof t, "@define-color lw_accent #%02x%02x%02x; @define-color lw_link @lw_accent; @define-color lw_on_accent %s;",
                 (int)(a.red * 255 + 0.5), (int)(a.green * 255 + 0.5), (int)(a.blue * 255 + 0.5), dark ? "black" : "white");
        sheet = g_strconcat(dark ? kDark : kLight, t, kCss, kControls, NULL);
    }
    g_free(theme);
    g_free(low);
    if (!g_strcmp0(sheet, L.now)) { g_free(sheet); return; }
    GError *e = NULL;
    busy = true;
    gtk_css_provider_load_from_data(L.css, sheet, -1, &e);
    busy = false;
    if (e) { lw_log("settings: the style sheet: %s", e->message); g_error_free(e); }
    g_free(L.now);
    L.now = sheet;
}
static void on_style(GtkWidget *w, gpointer d) { (void)w; (void)d; look_load(); }

/* What the desktop says only through its portal (GTK 3 itself follows the
   theme, and doesn't ask): light or dark, its accent color, high contrast. */
static const char *const kPortal[] = {"color-scheme", "accent-color", "contrast"};

static void portal_set(const char *key, GVariant *v)
{
    while (v && g_variant_is_of_type(v, G_VARIANT_TYPE_VARIANT)) { GVariant *in = g_variant_get_variant(v); g_variant_unref(v); v = in; }
    guint n = v && g_variant_is_of_type(v, G_VARIANT_TYPE_UINT32) ? g_variant_get_uint32(v) : 0;
    if (!strcmp(key, kPortal[0])) { /* 1: dark is preferred */
        if (n == 1) g_object_set(gtk_settings_get_default(), "gtk-application-prefer-dark-theme", TRUE, NULL);
        else gtk_settings_reset_property(gtk_settings_get_default(), "gtk-application-prefer-dark-theme");
    } else if (!strcmp(key, kPortal[1])) {
        GdkRGBA *a = &L.accent;
        L.has_accent = false;
        if (v && g_variant_is_of_type(v, G_VARIANT_TYPE("(ddd)"))) {
            g_variant_get(v, "(ddd)", &a->red, &a->green, &a->blue);
            a->alpha = 1;
            L.has_accent = a->red >= 0 && a->red <= 1 && a->green >= 0 && a->green <= 1 && a->blue >= 0 && a->blue <= 1; /* outside: none chosen */
        }
    } else if (!strcmp(key, kPortal[2])) L.contrast = n == 1;
    if (v) g_variant_unref(v);
    look_load();
}

static void portal_read(GObject *bus, GAsyncResult *r, gpointer key)
{
    GVariant *a = g_dbus_connection_call_finish(G_DBUS_CONNECTION(bus), r, NULL);
    if (a) { portal_set(key, g_variant_get_child_value(a, 0)); g_variant_unref(a); }
}

static void portal_changed(GDBusConnection *b, const char *s, const char *p, const char *i, const char *n, GVariant *a, gpointer d)
{
    (void)b; (void)s; (void)p; (void)i; (void)n; (void)d;
    const char *space, *key;
    g_variant_get_child(a, 0, "&s", &space);
    g_variant_get_child(a, 1, "&s", &key);
    if (!strcmp(space, "org.freedesktop.appearance")) portal_set(key, g_variant_get_child_value(a, 2));
}

static void follow_portal(void)
{
    static const char name[] = "org.freedesktop.portal.Desktop", path[] = "/org/freedesktop/portal/desktop", face[] = "org.freedesktop.portal.Settings";
    GDBusConnection *bus = g_application_get_dbus_connection(G_APPLICATION(S.app));
    if (!bus) return;
    g_dbus_connection_signal_subscribe(bus, name, face, "SettingChanged", path, NULL, G_DBUS_SIGNAL_FLAGS_NONE, portal_changed, NULL, NULL);
    for (int i = 0; i < COUNT(kPortal); i++)
        g_dbus_connection_call(bus, name, path, face, "Read", g_variant_new("(ss)", "org.freedesktop.appearance", kPortal[i]), G_VARIANT_TYPE("(v)"),
                               G_DBUS_CALL_FLAGS_NONE, 2000, NULL, portal_read, (gpointer)kPortal[i]);
}

static GtkWidget *build_left(void)
{
    GtkWidget *v = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0), *bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8), *seg, *com;
    seg = segmented(kFilters, COUNT(kFilters), S.filter, "Show", G_CALLBACK(on_filter));
    for (int i = 0; i < COUNT(kFilters); i++) g_signal_connect(S.filter[i], "clicked", G_CALLBACK(on_filter_click), NULL);
    gtk_box_pack_start(GTK_BOX(bar), seg, FALSE, FALSE, 0);
    S.screens = combo_new();
    set_name(S.screens, "Screen");
    gtk_widget_set_tooltip_text(S.screens, "Which screen a wallpaper is for");
    gtk_widget_set_no_show_all(S.screens, TRUE);
    g_signal_connect(S.screens, "changed", G_CALLBACK(on_screen), NULL);
    gtk_box_pack_end(GTK_BOX(bar), S.screens, FALSE, FALSE, 0);
    css(seg, "pills");
    css(bar, "bar");
    css(bar, "under");
    add(v, bar);

    S.left = gtk_stack_new();
    S.library = grid_new(G_CALLBACK(on_card));
    set_name(S.library, "Wallpapers");
    gtk_flow_box_set_filter_func(GTK_FLOW_BOX(S.library), passes_filter, NULL, NULL);
    g_signal_connect(S.library, "button-press-event", G_CALLBACK(grid_press), NULL);
    g_signal_connect(S.library, "popup-menu", G_CALLBACK(grid_popup), NULL);
    gtk_stack_add_named(GTK_STACK(S.left), S.lib_scroll = scrolled(S.library), "library");

    com = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    S.community = grid_new(G_CALLBACK(on_community));
    set_name(S.community, "Community wallpapers");
    S.com_text = gtk_label_new("");
    gtk_label_set_line_wrap(GTK_LABEL(S.com_text), TRUE);
    gtk_label_set_max_width_chars(GTK_LABEL(S.com_text), 44);
    gtk_label_set_justify(GTK_LABEL(S.com_text), GTK_JUSTIFY_CENTER);
    gtk_widget_set_margin_top(S.com_text, 120);
    S.com_retry = button("view-refresh-symbolic", "Try again", G_CALLBACK(on_retry));
    gtk_widget_set_halign(S.com_retry, GTK_ALIGN_CENTER);
    S.com_hint = para("Want a wallpaper from a game or film you love? Drop its video, GIF or picture onto this window to use it on your own PC.", "faint");
    gtk_label_set_max_width_chars(GTK_LABEL(S.com_hint), 60);
    gtk_widget_set_margin_start(S.com_hint, 14);
    gtk_widget_set_margin_bottom(S.com_hint, 14);
    GtkWidget *parts[] = {S.com_text, S.com_retry, S.community, S.com_hint};
    for (int i = 0; i < COUNT(parts); i++) {
        gtk_widget_show_all(parts[i]);
        gtk_widget_set_no_show_all(parts[i], TRUE);
        add(com, parts[i]);
    }
    community_state();
    gtk_stack_add_named(GTK_STACK(S.left), S.com_scroll = scrolled(com), "community");

    GtkWidget *st = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    S.steam = grid_new(G_CALLBACK(on_steam));
    set_name(S.steam, "Wallpapers from Steam");
    S.steam_text = gtk_label_new("");
    gtk_label_set_line_wrap(GTK_LABEL(S.steam_text), TRUE);
    gtk_label_set_max_width_chars(GTK_LABEL(S.steam_text), 44);
    gtk_label_set_justify(GTK_LABEL(S.steam_text), GTK_JUSTIFY_CENTER);
    gtk_widget_set_margin_top(S.steam_text, 120);
    S.steam_hint = para("", "faint");
    gtk_label_set_max_width_chars(GTK_LABEL(S.steam_hint), 60);
    gtk_widget_set_margin_start(S.steam_hint, 14);
    gtk_widget_set_margin_bottom(S.steam_hint, 14);
    GtkWidget *sp[] = {S.steam_text, S.steam, S.steam_hint, S.filter[F_STEAM]}; /* shown once Steam's folders are read */
    for (int i = 0; i < COUNT(sp); i++) {
        gtk_widget_show_all(sp[i]);
        gtk_widget_hide(sp[i]);
        gtk_widget_set_no_show_all(sp[i], TRUE);
        if (i < 3) add(st, sp[i]);
    }
    gtk_stack_add_named(GTK_STACK(S.left), S.steam_scroll = scrolled(st), "steam");
    GtkAdjustment *sa = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(S.steam_scroll));
    g_signal_connect(sa, "value-changed", G_CALLBACK(steam_moved), NULL);
    g_signal_connect(sa, "changed", G_CALLBACK(steam_moved), NULL);
    P.wide = view_holder(); /* for the large preview */
    gtk_container_set_border_width(GTK_CONTAINER(P.wide), 14);
    gtk_stack_add_named(GTK_STACK(S.left), P.wide, "view");
    gtk_box_pack_start(GTK_BOX(v), S.left, TRUE, TRUE, 0);
    return v;
}

static GtkWidget *build_right(void)
{
    GtkWidget *v = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0), *bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_box_pack_start(GTK_BOX(bar), segmented(kTabs, COUNT(kTabs), S.tab, NULL, G_CALLBACK(on_tab)), TRUE, TRUE, 0);
    for (int i = 0; i < 2; i++) g_signal_connect(S.tab[i], "clicked", G_CALLBACK(on_tab_click), GINT_TO_POINTER(i));
    S.gear = gtk_toggle_button_new();
    gtk_button_set_image(GTK_BUTTON(S.gear), gtk_image_new_from_icon_name("emblem-system-symbolic", GTK_ICON_SIZE_BUTTON));
    gtk_widget_set_tooltip_text(S.gear, "App settings");
    set_name(S.gear, "App settings");
    g_signal_connect(S.gear, "toggled", G_CALLBACK(on_gear), NULL);
    gtk_box_pack_end(GTK_BOX(bar), S.gear, FALSE, FALSE, 0);
    css(bar, "bar");
    css(v, "side");
    gtk_widget_set_size_request(v, 272, -1);
    add(v, bar);
    S.side = gtk_stack_new();
    gtk_stack_set_vhomogeneous(GTK_STACK(S.side), FALSE);
    build_view();
    build_desktop();
    build_rules();
    build_apps();
    build_rot();
    build_scenes();
    build_clock();
    build_place();
    build_rooms();
    build_appset();
    build_lock();
    gtk_box_pack_start(GTK_BOX(v), S.side, TRUE, TRUE, 0);
    return v;
}

/* Puts livewall into the applications menu, for people who unpacked the
   download instead of installing it. Kept right when the folder moves; once
   it is deleted, TryExec makes the menu hide the entry. */
static void menu_entry(void)
{
    static const char name[] = "applications/livewall-settings.desktop";
    char *self = g_file_read_link("/proc/self/exe", NULL), *bin = self ? g_path_get_dirname(self) : NULL, *had = NULL;
    bool installed = !bin || strpbrk(bin, "\"`$\\%\n"); /* characters an entry can't hold as they are */
    for (const char *const *d = g_get_system_data_dirs(); *d && !installed; d++) {
        char *f = g_build_filename(*d, name, NULL);
        installed = g_file_test(f, G_FILE_TEST_EXISTS);
        g_free(f);
    }
    if (!installed) {
        char *raw = g_strndup(entry_start, (gsize)(entry_end - entry_start)), **parts = g_strsplit(raw, "@BIN@", -1), *text = g_strjoinv(bin, parts);
        char *file = g_build_filename(g_get_user_data_dir(), name, NULL), *icon = g_build_filename(g_get_user_data_dir(), "icons/hicolor/512x512/apps/livewall.png", NULL);
        if (!g_file_get_contents(file, &had, NULL, NULL) || strcmp(had, text)) {
            char *a = g_path_get_dirname(file), *b = g_path_get_dirname(icon);
            if (!g_mkdir_with_parents(a, 0755)) g_file_set_contents(file, text, -1, NULL);
            if (!g_mkdir_with_parents(b, 0755)) g_file_set_contents(icon, icon_start, icon_end - icon_start, NULL);
            g_free(a);
            g_free(b);
        }
        g_free(raw);
        g_strfreev(parts);
        g_free(text);
        g_free(file);
        g_free(icon);
    }
    g_free(had);
    g_free(bin);
    g_free(self);
}

static void on_destroy(GtkWidget *w, gpointer d) { (void)w; (void)d; slide_flush(); view_stop(); S.win = NULL; }

static void activate(GtkApplication *app, gpointer d)
{
    (void)d;
    if (S.win) { gtk_window_present(GTK_WINDOW(S.win)); return; }
    S.app = app;
    S.want = g_queue_new();
    S.thumbs = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    S.names = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
    bool first = !config_load(&S.c); /* never used before: show a wallpaper right away */
    engine_pid(&S.state);

    S.win = gtk_application_window_new(app);
    css(S.win, "lw");
    L.css = gtk_css_provider_new();
    gtk_style_context_add_provider_for_screen(gdk_screen_get_default(), GTK_STYLE_PROVIDER(L.css), GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    look_load();
    g_signal_connect(S.win, "style-updated", G_CALLBACK(on_style), NULL);
    gtk_window_set_title(GTK_WINDOW(S.win), "livewall");
    GdkPixbufLoader *l = gdk_pixbuf_loader_new_with_type("png", NULL);
    if (l && gdk_pixbuf_loader_write(l, (const guchar *)icon_start, (gsize)(icon_end - icon_start), NULL) && gdk_pixbuf_loader_close(l, NULL))
        gtk_window_set_default_icon(gdk_pixbuf_loader_get_pixbuf(l)); /* there even when livewall isn't installed */
    gtk_window_set_default_size(GTK_WINDOW(S.win), 860, 620);
    g_object_set_data_full(G_OBJECT(S.win), "reload", g_new0(guint, 1), g_free);
    GtkWidget *v = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0), *h = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    S.quiet = true;
    gtk_box_pack_start(GTK_BOX(h), build_left(), TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(h), build_right(), FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(v), h, TRUE, TRUE, 0);
    gtk_box_pack_end(GTK_BOX(v), build_foot(), FALSE, FALSE, 0);
    gtk_container_add(GTK_CONTAINER(S.win), v);
    S.quiet = false;
    g_signal_connect(S.win, "key-press-event", G_CALLBACK(on_key), NULL);
    g_signal_connect(S.win, "destroy", G_CALLBACK(on_destroy), NULL);
    g_signal_connect(gdk_screen_get_default(), "monitors-changed", G_CALLBACK(on_monitors), NULL);
    gtk_drag_dest_set(S.win, GTK_DEST_DEFAULT_ALL, NULL, 0, GDK_ACTION_COPY);
    gtk_drag_dest_add_uri_targets(S.win);
    g_signal_connect(S.win, "drag-data-received", G_CALLBACK(dropped), NULL);

    menu_entry();
    crash_look();
    gtk_widget_show_all(v);
    show_view(V_DESKTOP);
    gtk_widget_show(S.win);
    GFile *dir = g_file_new_for_path(config_dir());
    GFileMonitor *m = g_file_monitor_directory(dir, G_FILE_MONITOR_WATCH_MOVES, NULL, NULL);
    if (m) g_signal_connect(m, "changed", G_CALLBACK(on_config), NULL);
    g_object_unref(dir);
    follow_portal();
    ask_screens();
    steam_load();
    g_signal_connect(S.win, "notify::is-active", G_CALLBACK(on_active), NULL);
    g_signal_connect(S.win, "window-state-event", G_CALLBACK(view_state), NULL);
    g_timeout_add_seconds(1, tick, NULL);
    if (first) engine_start();
}

/* -add, from the tray: the window with the file chooser open. */
static gboolean add_now(gpointer d)
{
    static bool open;
    (void)d;
    if (S.win && !open) { open = true; choose(false); open = false; }
    return G_SOURCE_REMOVE;
}
static void on_add_action(GSimpleAction *a, GVariant *v, gpointer d) { (void)a; (void)v; (void)d; g_idle_add(add_now, NULL); }

int main(int argc, char **argv)
{
    g_set_prgname("livewall-settings"); /* the name desktops match with livewall-settings.desktop */
    g_set_application_name("livewall");
    GtkApplication *app = gtk_application_new("io.github.manndevani.livewall", G_APPLICATION_DEFAULT_FLAGS);
    g_signal_connect(app, "activate", G_CALLBACK(activate), NULL);
    GSimpleAction *add = g_simple_action_new("add", NULL);
    g_signal_connect(add, "activate", G_CALLBACK(on_add_action), NULL);
    g_action_map_add_action(G_ACTION_MAP(app), G_ACTION(add));
    if (argc > 1 && !strcmp(argv[1], "-add")) { /* in the window that is open, if one is */
        argc = 1;
        if (g_application_register(G_APPLICATION(app), NULL, NULL)) {
            g_application_activate(G_APPLICATION(app));
            g_action_group_activate_action(G_ACTION_GROUP(app), "add", NULL);
        }
    }
    int r = g_application_run(G_APPLICATION(app), argc, argv);
    g_object_unref(app);
    return r;
}
