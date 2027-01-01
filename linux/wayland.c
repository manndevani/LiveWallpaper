/* wayland.c - one background-layer surface per monitor (wlr-layer-shell).
 *
 * Works on compositors that support the layer-shell protocol: Sway,
 * Hyprland, KDE Plasma, river, Wayfire, niri, labwc and others. GNOME does
 * not support it.
 *
 * Pausing comes for free: after each frame we ask the compositor for a
 * "frame done" callback and don't draw again until it arrives. A compositor
 * doesn't send it while the background is hidden (fullscreen window, screen
 * off, other workspace), so nothing is drawn and nothing is wasted.
 *
 * A wallpaper per screen: each screen is known by its connector name
 * (wl_output version 4, "DP-1"). A surface is made only on the screens
 * screen_wanted() names; refresh() adds and drops them after a settings change. */
#include "lw.h"
#include "wlr-layer-shell-unstable-v1-client-protocol.h"
#include "xdg-output-client-protocol.h"
#include <wayland-client.h>
#include <wayland-egl.h>
#include <sys/mman.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define MAX_OUT 8

typedef struct {
    struct wl_output *output;
    uint32_t name;
    int scale;
    struct wl_surface *surface;
    struct zwlr_layer_surface_v1 *layer;
    struct wl_egl_window *egl_win;
    EGLSurface egl_surf;
    struct wl_callback *frame_cb;
    int w, h;          /* surface size, logical pixels */
    bool configured;
    bool missed;       /* skipped while waiting for the compositor */
    bool done;         /* the output's first description has arrived */
    char id[SCREEN_ID];
    int mode[3];       /* the monitor's size in pixels and its turn: when they change, the clock starts over */
    unsigned changes;
    int x, y;          /* its place on the desktop */
    int mhz;           /* refresh rate, thousandths of a frame a second; 0: not told */
    struct zxdg_output_v1 *xdg; /* tells the place where wl_output doesn't (sway) */
} Out;

static struct wl_display *dpy;
static struct wl_registry *reg;
static struct wl_compositor *comp;
static struct zwlr_layer_shell_v1 *shell;
static struct wl_shm *shm;
static struct zxdg_output_manager_v1 *places;
static struct wl_seat *seat;
static struct wl_pointer *ptr;
static Out out[MAX_OUT];
static int n_out;

static int ptr_out = -1;        /* surface the pointer is on */
static float ptr_x, ptr_y;      /* surface-local, logical pixels */
static float click_x, click_y;
static int click_out = -1;
static double click_at = -1e9, drawn_at;
static bool held; /* the left button is down since then */
enum { LEFT_BUTTON = 0x110 }; /* BTN_LEFT, linux/input-event-codes.h */

/* ---- outputs ---------------------------------------------------------- */

static void out_geometry(void *d, struct wl_output *o, int32_t x, int32_t y, int32_t pw, int32_t ph,
                         int32_t sub, const char *make, const char *model, int32_t tr)
{ (void)d; (void)o; (void)x; (void)y; (void)pw; (void)ph; (void)sub; (void)make; (void)model; (void)tr; }
static void out_mode(void *d, struct wl_output *o, uint32_t f, int32_t w, int32_t h, int32_t r)
{ (void)d; (void)o; (void)f; (void)w; (void)h; (void)r; }
static void changed(Out *o, int at, int v) { if (o->mode[at] != v) { o->mode[at] = v; o->changes++; } }
static void out_turn(void *d, struct wl_output *o, int32_t x, int32_t y, int32_t pw, int32_t ph,
                     int32_t sub, const char *make, const char *model, int32_t tr)
{
    (void)o; (void)pw; (void)ph; (void)sub; (void)make; (void)model;
    if (!((Out *)d)->xdg) { ((Out *)d)->x = x; ((Out *)d)->y = y; }
    changed(d, 2, tr);
}
static void out_size(void *d, struct wl_output *o, uint32_t f, int32_t w, int32_t h, int32_t r)
{
    (void)o;
    if (f & WL_OUTPUT_MODE_CURRENT) { changed(d, 0, w); changed(d, 1, h); ((Out *)d)->mhz = r; }
}
static void make_surface(Out *o);
static void out_done(void *d, struct wl_output *o)
{
    Out *out = d;
    (void)o;
    out->done = true;
    if (screen_wanted(out->id)) make_surface(out); /* only once: make_surface checks */
}
static void out_scale(void *d, struct wl_output *o, int32_t s)
{
    Out *out = d;
    (void)o;
    if (out->scale != s) out->changes++;
    out->scale = s > 0 ? s : 1;
}
static void out_name(void *d, struct wl_output *o, const char *n) { (void)o; snprintf(((Out *)d)->id, SCREEN_ID, "%s", n); }
static void out_desc(void *d, struct wl_output *o, const char *n) { (void)d; (void)o; (void)n; }
static const struct wl_output_listener out_listener = {
    out_turn, out_size, out_done, out_scale, out_name, out_desc,
};

static void xdg_place(void *d, struct zxdg_output_v1 *x, int32_t px, int32_t py)
{
    Out *o = d;
    (void)x;
    if (o->x != px || o->y != py) clock_again(); /* another one may be the leftmost now */
    o->x = px;
    o->y = py;
}
static void xdg_size(void *d, struct zxdg_output_v1 *x, int32_t w, int32_t h) { (void)d; (void)x; (void)w; (void)h; }
static void xdg_done(void *d, struct zxdg_output_v1 *x) { (void)d; (void)x; }
static void xdg_text(void *d, struct zxdg_output_v1 *x, const char *t) { (void)d; (void)x; (void)t; }
static const struct zxdg_output_v1_listener xdg_listener = {xdg_place, xdg_size, xdg_done, xdg_text, xdg_text};
static void ask_place(Out *o)
{
    if (!places || o->xdg) return;
    o->xdg = zxdg_output_manager_v1_get_xdg_output(places, o->output);
    zxdg_output_v1_add_listener(o->xdg, &xdg_listener, o);
}

/* ---- layer surfaces ---------------------------------------------------- */

static void layer_configure(void *d, struct zwlr_layer_surface_v1 *l, uint32_t serial, uint32_t w, uint32_t h)
{
    Out *o = d;
    zwlr_layer_surface_v1_ack_configure(l, serial);
    o->w = (int)w;
    o->h = (int)h;
    int bw = o->w * o->scale, bh = o->h * o->scale;
    wl_surface_set_buffer_scale(o->surface, o->scale);
    if (!o->egl_win) {
        o->egl_win = wl_egl_window_create(o->surface, bw, bh);
        o->egl_surf = eglCreateWindowSurface(g_egl_dpy, g_egl_cfg, (EGLNativeWindowType)o->egl_win, NULL);
    } else {
        wl_egl_window_resize(o->egl_win, bw, bh, 0, 0);
    }
    o->configured = true;
}

static void layer_closed(void *d, struct zwlr_layer_surface_v1 *l)
{
    Out *o = d;
    (void)l;
    o->configured = false; /* the monitor went away */
}

static const struct zwlr_layer_surface_v1_listener layer_listener = {layer_configure, layer_closed};

static void make_surface(Out *o)
{
    if (o->surface || !comp || !shell) return;
    o->surface = wl_compositor_create_surface(comp);
    o->layer = zwlr_layer_shell_v1_get_layer_surface(shell, o->surface, o->output,
                                                     ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND, "livewall");
    zwlr_layer_surface_v1_set_size(o->layer, 0, 0);
    zwlr_layer_surface_v1_set_anchor(o->layer, ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP | ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM |
                                                   ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT | ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT);
    zwlr_layer_surface_v1_set_exclusive_zone(o->layer, -1);
    zwlr_layer_surface_v1_set_keyboard_interactivity(o->layer, 0);
    zwlr_layer_surface_v1_add_listener(o->layer, &layer_listener, o);
    wl_surface_commit(o->surface);
}

/* Stops drawing on this screen; the output itself stays known. */
static void drop_layer(Out *o)
{
    if (o->egl_surf) {
        eglMakeCurrent(g_egl_dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, g_egl_ctx);
        eglDestroySurface(g_egl_dpy, o->egl_surf);
    }
    if (o->frame_cb) wl_callback_destroy(o->frame_cb);
    if (o->egl_win) wl_egl_window_destroy(o->egl_win);
    if (o->layer) zwlr_layer_surface_v1_destroy(o->layer);
    if (o->surface) wl_surface_destroy(o->surface);
    o->egl_surf = EGL_NO_SURFACE;
    o->frame_cb = NULL;
    o->egl_win = NULL;
    o->layer = NULL;
    o->surface = NULL;
    o->configured = false;
}

static void drop_surface(Out *o)
{
    drop_layer(o);
    if (o->xdg) zxdg_output_v1_destroy(o->xdg);
    if (o->output) wl_output_destroy(o->output);
    memset(o, 0, sizeof *o);
}

/* ---- pointer ----------------------------------------------------------- */

static int out_of(struct wl_surface *s)
{
    for (int i = 0; i < n_out; i++) if (out[i].surface == s) return i;
    return -1;
}

static void p_enter(void *d, struct wl_pointer *p, uint32_t serial, struct wl_surface *s, wl_fixed_t x, wl_fixed_t y)
{
    (void)d; (void)p; (void)serial;
    ptr_out = out_of(s);
    ptr_x = (float)wl_fixed_to_double(x);
    ptr_y = (float)wl_fixed_to_double(y);
}
static void p_leave(void *d, struct wl_pointer *p, uint32_t serial, struct wl_surface *s)
{ (void)d; (void)p; (void)serial; (void)s; ptr_out = -1; held = false; } /* a release isn't sent any more */
static void p_motion(void *d, struct wl_pointer *p, uint32_t t, wl_fixed_t x, wl_fixed_t y)
{
    (void)d; (void)p; (void)t;
    ptr_x = (float)wl_fixed_to_double(x);
    ptr_y = (float)wl_fixed_to_double(y);
}
static void p_button(void *d, struct wl_pointer *p, uint32_t serial, uint32_t t, uint32_t button, uint32_t state)
{
    (void)d; (void)p; (void)serial; (void)t;
    if (button != LEFT_BUTTON) return;
    held = state == WL_POINTER_BUTTON_STATE_PRESSED && ptr_out >= 0;
    if (held) {
        click_out = ptr_out;
        click_x = ptr_x;
        click_y = ptr_y;
        click_at = drawn_at;
    }
}
static void p_axis(void *d, struct wl_pointer *p, uint32_t t, uint32_t a, wl_fixed_t v)
{ (void)d; (void)p; (void)t; (void)a; (void)v; }
static void p_frame(void *d, struct wl_pointer *p) { (void)d; (void)p; }
static void p_axis_source(void *d, struct wl_pointer *p, uint32_t s) { (void)d; (void)p; (void)s; }
static void p_axis_stop(void *d, struct wl_pointer *p, uint32_t t, uint32_t a) { (void)d; (void)p; (void)t; (void)a; }
static void p_axis_discrete(void *d, struct wl_pointer *p, uint32_t a, int32_t v) { (void)d; (void)p; (void)a; (void)v; }
static const struct wl_pointer_listener ptr_listener = {
    .enter = p_enter, .leave = p_leave, .motion = p_motion, .button = p_button, .axis = p_axis,
    .frame = p_frame, .axis_source = p_axis_source, .axis_stop = p_axis_stop, .axis_discrete = p_axis_discrete,
};

static void seat_caps(void *d, struct wl_seat *s, uint32_t caps)
{
    (void)d;
    if ((caps & WL_SEAT_CAPABILITY_POINTER) && !ptr) {
        ptr = wl_seat_get_pointer(s);
        wl_pointer_add_listener(ptr, &ptr_listener, NULL);
    } else if (!(caps & WL_SEAT_CAPABILITY_POINTER) && ptr) {
        wl_pointer_destroy(ptr);
        ptr = NULL;
        ptr_out = -1;
        held = false;
    }
}
static void seat_name(void *d, struct wl_seat *s, const char *n) { (void)d; (void)s; (void)n; }
static const struct wl_seat_listener seat_listener = {seat_caps, seat_name};

/* ---- registry ---------------------------------------------------------- */

static void reg_global(void *d, struct wl_registry *r, uint32_t name, const char *iface, uint32_t ver)
{
    (void)d;
    if (!strcmp(iface, wl_compositor_interface.name)) {
        comp = wl_registry_bind(r, name, &wl_compositor_interface, ver < 4 ? ver : 4);
    } else if (!strcmp(iface, zwlr_layer_shell_v1_interface.name)) {
        shell = wl_registry_bind(r, name, &zwlr_layer_shell_v1_interface, ver < 4 ? ver : 4);
    } else if (!strcmp(iface, wl_seat_interface.name) && !seat) {
        seat = wl_registry_bind(r, name, &wl_seat_interface, ver < 5 ? ver : 5);
        wl_seat_add_listener(seat, &seat_listener, NULL);
    } else if (!strcmp(iface, wl_shm_interface.name)) {
        shm = wl_registry_bind(r, name, &wl_shm_interface, 1);
    } else if (!strcmp(iface, zxdg_output_manager_v1_interface.name)) {
        places = wl_registry_bind(r, name, &zxdg_output_manager_v1_interface, ver < 3 ? ver : 3);
        for (int i = 0; i < n_out; i++) ask_place(&out[i]);
    } else if (!strcmp(iface, wl_output_interface.name) && n_out < MAX_OUT) {
        Out *o = &out[n_out++];
        memset(o, 0, sizeof *o);
        o->name = name;
        o->scale = 1;
        o->output = wl_registry_bind(r, name, &wl_output_interface, ver < 4 ? ver : 4);
        wl_output_add_listener(o->output, &out_listener, o); /* the surface comes with its "done" */
        ask_place(o);
    }
}

/* A screen moved to another place in the list: its events have to reach it there. */
static void told_at(Out *o)
{
    if (o->output) wl_output_set_user_data(o->output, o);
    if (o->xdg) zxdg_output_v1_set_user_data(o->xdg, o);
    if (o->layer) zwlr_layer_surface_v1_set_user_data(o->layer, o);
    if (o->frame_cb) wl_callback_set_user_data(o->frame_cb, o);
}

static void reg_remove(void *d, struct wl_registry *r, uint32_t name)
{
    (void)d; (void)r;
    for (int i = 0; i < n_out; i++)
        if (out[i].name == name) {
            clock_again();
            drop_surface(&out[i]);
            out[i] = out[--n_out];
            memset(&out[n_out], 0, sizeof out[n_out]);
            if (i < n_out) told_at(&out[i]);
            ptr_out = click_out = -1;
            held = false;
            return;
        }
}

static const struct wl_registry_listener reg_listener = {reg_global, reg_remove};

/* ---- backend ----------------------------------------------------------- */

static bool w_init(void)
{
    dpy = wl_display_connect(NULL);
    if (!dpy) return false;
    reg = wl_display_get_registry(dpy);
    wl_registry_add_listener(reg, &reg_listener, NULL);
    wl_display_roundtrip(dpy);
    if (!comp || !shell) {
        lw_log("this Wayland desktop doesn't support the layer-shell protocol (GNOME doesn't), so livewall can't draw behind the windows");
        wl_display_disconnect(dpy);
        dpy = NULL;
        return false;
    }
    if (!egl_setup(EGL_PLATFORM_WAYLAND_KHR, dpy)) return false;
    wl_display_roundtrip(dpy); /* output names and scales; surfaces are made on "done" */
    wl_display_roundtrip(dpy); /* first configure */
    lw_log("Wayland: %d monitor(s)", n_out);
    return true;
}

static int w_fd(void) { return wl_display_get_fd(dpy); }

static bool w_dispatch(bool readable)
{
    int r = readable ? wl_display_dispatch(dpy) : wl_display_dispatch_pending(dpy);
    if (r < 0 || wl_display_get_error(dpy)) {
        lw_log("Wayland: the connection to the desktop was closed");
        return false;
    }
    wl_display_flush(dpy);
    return true;
}

static int w_outputs(void) { return n_out; }

static void frame_done(void *d, struct wl_callback *cb, uint32_t t)
{
    Out *o = d;
    (void)t;
    wl_callback_destroy(cb);
    o->frame_cb = NULL;
}
static const struct wl_callback_listener frame_listener = {frame_done};

static bool w_target(int i, int *w, int *h)
{
    Out *o = &out[i];
    if (!o->configured || !o->egl_surf) return false;
    if (!eglMakeCurrent(g_egl_dpy, o->egl_surf, o->egl_surf, g_egl_ctx)) return false;
    *w = o->w * o->scale;
    *h = o->h * o->scale;
    return true;
}

static bool w_begin(int i, int *w, int *h)
{
    out[i].missed = out[i].frame_cb != NULL;
    return !out[i].frame_cb && w_target(i, w, h);
}

static void w_end(int i)
{
    Out *o = &out[i];
    o->frame_cb = wl_surface_frame(o->surface);
    wl_callback_add_listener(o->frame_cb, &frame_listener, o);
    eglSwapInterval(g_egl_dpy, 0);
    eglSwapBuffers(g_egl_dpy, o->egl_surf); /* commits the surface */
}

static bool w_covered(void) { return false; } /* handled by frame callbacks */

static bool w_missed(void)
{
    for (int i = 0; i < n_out; i++)
        if (out[i].missed && !out[i].frame_cb) return true;
    return false;
}

static bool w_waiting(void)
{
    for (int i = 0; i < n_out; i++)
        if (out[i].configured && !out[i].frame_cb) return false;
    return true;
}

static void w_pointer(int i, Frame *f, double now)
{
    Out *o = &out[i];
    drawn_at = now;
    float s = (float)o->scale;
    f->mouse_on = ptr_out == i ? 1.0f : 0.0f;
    f->mouse[0] = ptr_x * s;
    f->mouse[1] = ptr_y * s;
    if (click_out == i) {
        f->click[0] = click_x * s;
        f->click[1] = click_y * s;
        f->click_age = (float)(now - click_at);
        f->held = held;
    } else {
        f->click_age = 1e6f;
    }
}

static void w_refresh(void)
{
    for (int i = 0; i < n_out; i++) {
        Out *o = &out[i];
        if (!o->done) continue;
        bool want = screen_wanted(o->id);
        if (want && !o->surface) make_surface(o);
        else if (!want && o->surface) {
            if (ptr_out == i) ptr_out = -1;
            if (click_out == i) click_out = -1;
            drop_layer(o);
        }
    }
    wl_display_flush(dpy);
}

static int w_screens(char ids[][SCREEN_ID], int max)
{
    int n = 0;
    for (int i = 0; i < n_out && n < max; i++)
        if (out[i].id[0]) memcpy(ids[n++], out[i].id, SCREEN_ID);
    return n;
}

/* ---- the clock: a small surface over the background ones (clock.c) -------- */

static struct {
    struct wl_surface *s;
    struct zwlr_layer_surface_v1 *layer;
    struct wl_callback *cb;     /* the last picture hasn't been shown yet: it is hidden */
    uint32_t out;               /* the output's name */
    unsigned changes;
    int w, h, scale;            /* the whole output, logical pixels */
    bool sized, closed;
} ck;

static void ck_drop(void)
{
    if (ck.cb) wl_callback_destroy(ck.cb);
    if (ck.layer) zwlr_layer_surface_v1_destroy(ck.layer);
    if (ck.s) wl_surface_destroy(ck.s);
    memset(&ck, 0, sizeof ck);
}

/* The first size is the whole output's, asked for by filling it; after that
   the surface is only as large as the clock. */
static void ck_configure(void *d, struct zwlr_layer_surface_v1 *l, uint32_t serial, uint32_t w, uint32_t h)
{
    (void)d;
    zwlr_layer_surface_v1_ack_configure(l, serial);
    if (!ck.sized) { ck.w = (int)w; ck.h = (int)h; ck.sized = w && h; clock_again(); }
}
static void ck_closed(void *d, struct zwlr_layer_surface_v1 *l) { (void)d; (void)l; ck.closed = true; clock_again(); }
static const struct zwlr_layer_surface_v1_listener ck_listener = {ck_configure, ck_closed};

static void ck_done(void *d, struct wl_callback *cb, uint32_t t)
{
    (void)d; (void)t;
    wl_callback_destroy(cb);
    ck.cb = NULL;
}
static const struct wl_callback_listener ck_frame = {ck_done};
static void buf_release(void *d, struct wl_buffer *b) { (void)d; wl_buffer_destroy(b); }
static const struct wl_buffer_listener buf_listener = {buf_release};

static bool w_clock_size(const char *id, int *x, int *y, int *w, int *h)
{
    Out *o = NULL;
    for (int i = 0; i < n_out; i++) { /* Wayland has no main screen: the leftmost */
        Out *a = &out[i];
        if (!a->done) continue;
        if (id[0] && !strcmp(a->id, id)) { o = a; break; }
        if (!o || a->x < o->x || (a->x == o->x && a->y < o->y)) o = a;
    }
    if (!o || !shm) return false;
    if (ck.s && (ck.closed || ck.out != o->name || ck.changes != o->changes)) ck_drop();
    if (!ck.s) {
        ck.out = o->name;
        ck.changes = o->changes;
        ck.scale = o->scale;
        ck.s = wl_compositor_create_surface(comp);
        ck.layer = zwlr_layer_shell_v1_get_layer_surface(shell, ck.s, o->output, ZWLR_LAYER_SHELL_V1_LAYER_BOTTOM, "livewall-clock");
        zwlr_layer_surface_v1_set_anchor(ck.layer, ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP | ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM |
                                                       ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT | ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT);
        zwlr_layer_surface_v1_set_exclusive_zone(ck.layer, -1);
        zwlr_layer_surface_v1_set_keyboard_interactivity(ck.layer, 0);
        zwlr_layer_surface_v1_add_listener(ck.layer, &ck_listener, NULL);
        struct wl_region *none = wl_compositor_create_region(comp); /* clicks go through */
        wl_surface_set_input_region(ck.s, none);
        wl_region_destroy(none);
        wl_surface_commit(ck.s);
    }
    if (!ck.sized || ck.cb) return false;
    *x = *y = 0;
    *w = ck.w * ck.scale;
    *h = ck.h * ck.scale;
    return true;
}

static bool w_clock_show(const ClockPic *p)
{
    if (!p) { ck_drop(); return true; }
    if (!ck.sized || ck.cb) { clock_again(); return true; } /* it changed meanwhile: once more */
    /* The surface's place and size are whole logical pixels. */
    int s = ck.scale, x = p->x >= 0 ? p->x / s : -((s - 1 - p->x) / s), y = p->y >= 0 ? p->y / s : -((s - 1 - p->y) / s);
    int dx = p->x - x * s, dy = p->y - y * s, w = (p->w + dx + s - 1) / s, h = (p->h + dy + s - 1) / s;
    size_t row = (size_t)w * s * 4, n = row * (size_t)(h * s);
    int fd = memfd_create("livewall-clock", MFD_CLOEXEC);
    unsigned char *m = fd >= 0 && !ftruncate(fd, (off_t)n) ? mmap(NULL, n, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0) : MAP_FAILED;
    if (m == MAP_FAILED) { if (fd >= 0) close(fd); return true; }
    for (int j = 0; j < p->h; j++) memcpy(m + (size_t)(j + dy) * row + (size_t)dx * 4, p->px + (size_t)j * p->w, (size_t)p->w * 4);
    munmap(m, n);
    struct wl_shm_pool *pool = wl_shm_create_pool(shm, fd, (int)n);
    struct wl_buffer *b = wl_shm_pool_create_buffer(pool, 0, w * s, h * s, (int)row, WL_SHM_FORMAT_ARGB8888);
    wl_buffer_add_listener(b, &buf_listener, NULL);
    wl_shm_pool_destroy(pool);
    close(fd);
    zwlr_layer_surface_v1_set_anchor(ck.layer, ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP | ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT);
    zwlr_layer_surface_v1_set_size(ck.layer, (uint32_t)w, (uint32_t)h);
    zwlr_layer_surface_v1_set_margin(ck.layer, y, 0, 0, x);
    wl_surface_set_buffer_scale(ck.s, s);
    wl_surface_attach(ck.s, b, 0, 0);
    wl_surface_damage_buffer(ck.s, 0, 0, w * s, h * s);
    ck.cb = wl_surface_frame(ck.s);
    wl_callback_add_listener(ck.cb, &ck_frame, NULL);
    wl_surface_commit(ck.s);
    return true;
}

/* ---- the screens, for a command ------------------------------------------ */

typedef struct { struct wl_output *o; char id[SCREEN_ID]; } Probe;
typedef struct { Probe p[MAX_OUT]; int n; } ProbeList;

static void pr_name(void *d, struct wl_output *o, const char *n) { (void)o; snprintf(((Probe *)d)->id, SCREEN_ID, "%s", n); }
static void pr_done(void *d, struct wl_output *o) { (void)d; (void)o; }
static void pr_scale(void *d, struct wl_output *o, int32_t s) { (void)d; (void)o; (void)s; }
static const struct wl_output_listener pr_out_listener = {out_geometry, out_mode, pr_done, pr_scale, pr_name, out_desc};

static void pr_global(void *d, struct wl_registry *r, uint32_t name, const char *iface, uint32_t ver)
{
    ProbeList *l = d;
    if (strcmp(iface, wl_output_interface.name) || l->n >= MAX_OUT || ver < 4) return;
    Probe *p = &l->p[l->n++];
    p->o = wl_registry_bind(r, name, &wl_output_interface, 4);
    wl_output_add_listener(p->o, &pr_out_listener, p);
}
static void pr_remove(void *d, struct wl_registry *r, uint32_t name) { (void)d; (void)r; (void)name; }
static const struct wl_registry_listener pr_reg_listener = {pr_global, pr_remove};

int wayland_list_screens(char ids[][SCREEN_ID], int max)
{
    struct wl_display *d = wl_display_connect(NULL);
    if (!d) return -1;
    static ProbeList l;
    memset(&l, 0, sizeof l);
    struct wl_registry *r = wl_display_get_registry(d);
    wl_registry_add_listener(r, &pr_reg_listener, &l);
    wl_display_roundtrip(d); /* the outputs */
    wl_display_roundtrip(d); /* their names */
    int n = 0;
    for (int i = 0; i < l.n; i++) {
        if (l.p[i].id[0] && n < max) memcpy(ids[n++], l.p[i].id, SCREEN_ID);
        wl_output_destroy(l.p[i].o);
    }
    wl_registry_destroy(r);
    wl_display_disconnect(d);
    return n;
}

static void w_shutdown(void)
{
    if (!dpy) return;
    ck_drop();
    for (int i = 0; i < n_out; i++) drop_surface(&out[i]);
    n_out = 0;
    if (g_egl_dpy) { eglMakeCurrent(g_egl_dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT); eglTerminate(g_egl_dpy); }
    wl_display_disconnect(dpy);
    dpy = NULL;
}

static int w_hz(void)
{
    int most = 0;
    for (int i = 0; i < n_out; i++)
        if (out[i].surface && out[i].mhz > most) most = out[i].mhz;
    return (most + 999) / 1000; /* up: at 59 of 59.94 a frame would be missing every second */
}

const Backend wayland_backend = {
    w_init, w_fd, w_dispatch, w_outputs, w_begin, w_target, w_end, NULL, w_covered, w_waiting, w_missed, NULL /* focused_pid: apps.c asks the compositor */, w_refresh, w_screens, w_clock_size, w_clock_show, w_pointer, w_shutdown, w_hz,
};
