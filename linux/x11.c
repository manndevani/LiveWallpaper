/* x11.c - a desktop-type window under everything else (X11 desktops).
 *
 * One window covers the whole screen (all monitors), like the Windows
 * version's single swap chain. It is marked _NET_WM_WINDOW_TYPE_DESKTOP and
 * "below", so window managers keep it at the bottom and out of the taskbar.
 *
 * "Covered" means the active window is fullscreen or maximized.
 *
 * A wallpaper per screen: the monitors come from XRandR (loaded when needed,
 * like libmpv, so livewall doesn't need it). The window covers the box around
 * the screens screen_wanted() names; a screen with its own wallpaper gets its
 * own livewall process and window, mapped after (so above) the engine's. */
#include "lw.h"
#include <X11/Xlib.h>
#include <X11/Xatom.h>
#include <X11/Xutil.h>
#include <X11/extensions/Xrandr.h>
#include <math.h>
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static Display *dpy;
static Window win, root;
static EGLSurface surf;
static int sw, sh, wx, wy; /* the window's size and place on the screen */
static bool mapped;

/* ---- monitors (XRandR 1.5) ----------------------------------------------- */

typedef struct { char id[SCREEN_ID]; int x, y, w, h; bool primary; } Mon;

static int monitors(Display *d, Mon *m, int max)
{
    static XRRMonitorInfo *(*get)(Display *, Window, Bool, int *);
    static void (*free_mons)(XRRMonitorInfo *);
    static bool tried;
    if (!tried) {
        tried = true;
        void *lib = dlopen("libXrandr.so.2", RTLD_NOW | RTLD_LOCAL);
        if (lib) {
            get = (XRRMonitorInfo *(*)(Display *, Window, Bool, int *))dlsym(lib, "XRRGetMonitors");
            free_mons = (void (*)(XRRMonitorInfo *))dlsym(lib, "XRRFreeMonitors");
        }
        if (!get || !free_mons) lw_log("X11: no XRandR 1.5 (libXrandr), so every screen shows the same wallpaper");
    }
    int n = 0, scr = DefaultScreen(d);
    XRRMonitorInfo *mi = get && free_mons ? get(d, RootWindow(d, scr), True, &n) : NULL;
    int k = 0;
    for (int i = 0; mi && i < n && k < max; i++) {
        char *name = XGetAtomName(d, mi[i].name);
        snprintf(m[k].id, SCREEN_ID, "%s", name ? name : "");
        if (name) XFree(name);
        m[k].x = mi[i].x; m[k].y = mi[i].y; m[k].w = mi[i].width; m[k].h = mi[i].height;
        m[k].primary = mi[i].primary;
        k++;
    }
    if (mi) free_mons(mi);
    if (!k) { /* one screen without a name: the engine's */
        m[0] = (Mon){"", 0, 0, DisplayWidth(d, scr), DisplayHeight(d, scr), true};
        k = 1;
    }
    return k;
}

/* The refresh rate of the fastest monitor (one window covers them all). */
static int x_hz(void)
{
    static XRRScreenResources *(*all)(Display *, Window);
    static void (*free_all)(XRRScreenResources *);
    static XRRCrtcInfo *(*one)(Display *, XRRScreenResources *, RRCrtc);
    static void (*free_one)(XRRCrtcInfo *);
    static bool tried;
    if (!tried) {
        tried = true;
        void *lib = dlopen("libXrandr.so.2", RTLD_NOW | RTLD_LOCAL);
        if (lib) {
            all = (XRRScreenResources *(*)(Display *, Window))dlsym(lib, "XRRGetScreenResourcesCurrent");
            free_all = (void (*)(XRRScreenResources *))dlsym(lib, "XRRFreeScreenResources");
            one = (XRRCrtcInfo *(*)(Display *, XRRScreenResources *, RRCrtc))dlsym(lib, "XRRGetCrtcInfo");
            free_one = (void (*)(XRRCrtcInfo *))dlsym(lib, "XRRFreeCrtcInfo");
        }
    }
    if (!all || !free_all || !one || !free_one) return 0;
    XRRScreenResources *r = all(dpy, RootWindow(dpy, DefaultScreen(dpy)));
    double most = 0;
    for (int i = 0; r && i < r->ncrtc; i++) {
        XRRCrtcInfo *c = one(dpy, r, r->crtcs[i]);
        for (int k = 0; c && k < r->nmode; k++) {
            const XRRModeInfo *m = &r->modes[k];
            if (m->id == c->mode && m->hTotal && m->vTotal) most = fmax(most, (double)m->dotClock / ((double)m->hTotal * m->vTotal));
        }
        if (c) free_one(c);
    }
    if (r) free_all(r);
    return (int)ceil(most - 0.01);
}

static bool ck_restack = true; /* the wallpaper's window was mapped: the clock's goes above it again */

/* Puts the window over the box around the wanted screens (or hides it). */
static void place(void)
{
    Mon m[SCREEN_MAX];
    int n = monitors(dpy, m, SCREEN_MAX), x0 = 1 << 30, y0 = 1 << 30, x1 = -(1 << 30), y1 = -(1 << 30);
    for (int i = 0; i < n; i++)
        if (screen_wanted(m[i].id)) {
            if (m[i].x < x0) x0 = m[i].x;
            if (m[i].y < y0) y0 = m[i].y;
            if (m[i].x + m[i].w > x1) x1 = m[i].x + m[i].w;
            if (m[i].y + m[i].h > y1) y1 = m[i].y + m[i].h;
        }
    if (x1 <= x0 || y1 <= y0) {
        if (mapped) XUnmapWindow(dpy, win);
        mapped = false;
    } else {
        if (x0 != wx || y0 != wy || x1 - x0 != sw || y1 - y0 != sh) XMoveResizeWindow(dpy, win, x0, y0, (unsigned)(x1 - x0), (unsigned)(y1 - y0));
        wx = x0; wy = y0; sw = x1 - x0; sh = y1 - y0;
        if (!mapped) { XMapWindow(dpy, win); XLowerWindow(dpy, win); ck_restack = true; }
        mapped = true;
    }
    clock_again();
    XFlush(dpy);
}

int x11_list_screens(char ids[][SCREEN_ID], int max)
{
    Display *d = XOpenDisplay(NULL);
    if (!d) return -1;
    Mon m[SCREEN_MAX];
    int n = monitors(d, m, SCREEN_MAX), k = 0;
    for (int i = 0; i < n && k < max; i++)
        if (m[i].id[0]) memcpy(ids[k++], m[i].id, SCREEN_ID);
    XCloseDisplay(d);
    return k;
}
static float click_x, click_y;
static double click_at = -1e9, now_s;
static bool held; /* the left button is down since then */
static Atom a_active, a_state, a_fs, a_max_v, a_max_h, a_hidden, a_pid;

static Atom atom(const char *n) { return XInternAtom(dpy, n, False); }

static void desktop_window(Window w, const char *name);

static bool x_init(void)
{
    dpy = XOpenDisplay(NULL);
    if (!dpy) return false;
    int scr = DefaultScreen(dpy);
    root = RootWindow(dpy, scr);
    sw = DisplayWidth(dpy, scr);
    sh = DisplayHeight(dpy, scr);
    if (!egl_setup(EGL_PLATFORM_X11_KHR, dpy)) return false;

    EGLint vid = 0;
    eglGetConfigAttrib(g_egl_dpy, g_egl_cfg, EGL_NATIVE_VISUAL_ID, &vid);
    XVisualInfo tmpl = {.visualid = (VisualID)vid}, *vi;
    int n = 0;
    vi = XGetVisualInfo(dpy, VisualIDMask, &tmpl, &n);
    XSetWindowAttributes wa = {0};
    wa.colormap = XCreateColormap(dpy, root, vi ? vi->visual : DefaultVisual(dpy, scr), AllocNone);
    wa.event_mask = ButtonPressMask | ButtonReleaseMask | StructureNotifyMask | ExposureMask;
    wa.background_pixel = 0;
    win = XCreateWindow(dpy, root, 0, 0, (unsigned)sw, (unsigned)sh, 0,
                        vi ? vi->depth : DefaultDepth(dpy, scr), InputOutput,
                        vi ? vi->visual : DefaultVisual(dpy, scr),
                        CWColormap | CWEventMask | CWBackPixel, &wa);
    if (vi) XFree(vi);

    desktop_window(win, "livewall");
    XSelectInput(dpy, root, StructureNotifyMask); /* the screen grows or shrinks: a monitor came or went */
    place();

    surf = eglCreateWindowSurface(g_egl_dpy, g_egl_cfg, (EGLNativeWindowType)win, NULL);
    if (surf == EGL_NO_SURFACE) { lw_log("X11: can't create the drawing surface"); return false; }
    a_active = atom("_NET_ACTIVE_WINDOW");
    a_state = atom("_NET_WM_STATE");
    a_fs = atom("_NET_WM_STATE_FULLSCREEN");
    a_max_v = atom("_NET_WM_STATE_MAXIMIZED_VERT");
    a_max_h = atom("_NET_WM_STATE_MAXIMIZED_HORZ");
    a_hidden = atom("_NET_WM_STATE_HIDDEN");
    a_pid = atom("_NET_WM_PID");
    lw_log("X11: %dx%d at %d,%d", sw, sh, wx, wy);
    return true;
}

static int x_fd(void) { return ConnectionNumber(dpy); }

/* Xlib exits the program by itself when the connection is lost. */
static bool x_dispatch(bool readable)
{
    (void)readable;
    while (XPending(dpy)) {
        XEvent e;
        XNextEvent(dpy, &e);
        if (e.type == ButtonRelease && e.xbutton.button == Button1) held = false;
        if (e.type == ButtonPress && e.xbutton.button == Button1) {
            held = true;
            click_x = (float)e.xbutton.x;
            click_y = (float)e.xbutton.y;
            click_at = now_s;
        } else if (e.type == ConfigureNotify && e.xconfigure.window == win) {
            sw = e.xconfigure.width;
            sh = e.xconfigure.height;
        } else if (e.type == ConfigureNotify && e.xconfigure.window == root) {
            place();
        }
    }
    XFlush(dpy);
    return true;
}

static int x_outputs(void) { return 1; }

static bool x_begin(int i, int *w, int *h)
{
    (void)i;
    if (!mapped || !eglMakeCurrent(g_egl_dpy, surf, surf, g_egl_ctx)) return false;
    *w = sw;
    *h = sh;
    return true;
}

static void x_end(int i)
{
    (void)i;
    eglSwapInterval(g_egl_dpy, 0);
    eglSwapBuffers(g_egl_dpy, surf);
}

static bool window_hides_desktop(Window w)
{
    Atom type;
    int fmt;
    unsigned long n = 0, after;
    unsigned char *data = NULL;
    bool fs = false, mv = false, mh = false, hidden = false;
    if (XGetWindowProperty(dpy, w, a_state, 0, 64, False, XA_ATOM, &type, &fmt, &n, &after, &data) == Success && data) {
        Atom *a = (Atom *)data;
        for (unsigned long i = 0; i < n; i++) {
            if (a[i] == a_fs) fs = true;
            else if (a[i] == a_max_v) mv = true;
            else if (a[i] == a_max_h) mh = true;
            else if (a[i] == a_hidden) hidden = true;
        }
        XFree(data);
    }
    return !hidden && (fs || (mv && mh));
}

static bool x_covered(void)
{
    Atom type;
    int fmt;
    unsigned long n = 0, after;
    unsigned char *data = NULL;
    bool covered = false;
    if (XGetWindowProperty(dpy, root, a_active, 0, 1, False, XA_WINDOW, &type, &fmt, &n, &after, &data) == Success && data) {
        Window active = n ? *(Window *)data : None;
        XFree(data);
        if (active && active != win) covered = window_hides_desktop(active);
    }
    return covered;
}

static bool x_waiting(void) { return false; }

/* Pause for apps: the active window's _NET_WM_PID (set by nearly every toolkit). */
static int x_focused_pid(void)
{
    Atom type;
    int fmt, pid = 0;
    unsigned long n = 0, after;
    unsigned char *data = NULL;
    Window active = None;
    if (XGetWindowProperty(dpy, root, a_active, 0, 1, False, XA_WINDOW, &type, &fmt, &n, &after, &data) == Success && data) {
        if (n) active = *(Window *)data;
        XFree(data);
    }
    if (!active || active == win) return 0;
    data = NULL;
    if (XGetWindowProperty(dpy, active, a_pid, 0, 1, False, XA_CARDINAL, &type, &fmt, &n, &after, &data) == Success && data) {
        if (n) pid = (int)*(unsigned long *)data;
        XFree(data);
    }
    return pid;
}

static void x_pointer(int i, Frame *f, double now)
{
    (void)i;
    Window r, child;
    int rx, ry, ix, iy; /* ix, iy: inside the root window, so the same again */
    unsigned mask;
    now_s = now;
    if (XQueryPointer(dpy, root, &r, &child, &rx, &ry, &ix, &iy, &mask)) {
        f->mouse[0] = (float)(rx - wx);
        f->mouse[1] = (float)(ry - wy);
        f->mouse_on = (child == None || child == win) ? 1.0f : 0.0f;
    }
    f->click[0] = click_x;
    f->click[1] = click_y;
    f->click_age = (float)(now - click_at);
    f->held = held;
}

static int x_screens(char ids[][SCREEN_ID], int max)
{
    Mon m[SCREEN_MAX];
    int n = monitors(dpy, m, SCREEN_MAX), k = 0;
    for (int i = 0; i < n && k < max; i++)
        if (m[i].id[0]) memcpy(ids[k++], m[i].id, SCREEN_ID);
    return k;
}

/* ---- the clock: a small see-through window over the wallpaper's (clock.c) --
   See-through windows need a compositor. Without one it is drawn into the
   wallpaper instead (clock_over). */

static Window ckw;
static Colormap ck_map;
static XVisualInfo ck_vis;
static int ck_sx, ck_sy; /* its screen */

static void ck_drop(void)
{
    if (ckw) XDestroyWindow(dpy, ckw);
    if (ck_map) XFreeColormap(dpy, ck_map);
    ckw = None;
    ck_map = None;
}

static bool composited(void)
{
    char n[32];
    snprintf(n, sizeof n, "_NET_WM_CM_S%d", DefaultScreen(dpy));
    return XGetSelectionOwner(dpy, atom(n)) != None && XMatchVisualInfo(dpy, DefaultScreen(dpy), 32, TrueColor, &ck_vis);
}

/* What every one of livewall's windows here is: the desktop's, on every
   workspace, below the others and not in the taskbar. */
static void desktop_window(Window w, const char *name)
{
    Atom type = atom("_NET_WM_WINDOW_TYPE_DESKTOP");
    XChangeProperty(dpy, w, atom("_NET_WM_WINDOW_TYPE"), XA_ATOM, 32, PropModeReplace, (unsigned char *)&type, 1);
    Atom st[] = {atom("_NET_WM_STATE_BELOW"), atom("_NET_WM_STATE_STICKY"),
                 atom("_NET_WM_STATE_SKIP_TASKBAR"), atom("_NET_WM_STATE_SKIP_PAGER")};
    XChangeProperty(dpy, w, atom("_NET_WM_STATE"), XA_ATOM, 32, PropModeReplace, (unsigned char *)st, 4);
    long all = 0xFFFFFFFF; /* every virtual desktop */
    XChangeProperty(dpy, w, atom("_NET_WM_DESKTOP"), XA_CARDINAL, 32, PropModeReplace, (unsigned char *)&all, 1);
    XStoreName(dpy, w, name);
    XClassHint ch = {"livewall", "livewall"};
    XSetClassHint(dpy, w, &ch);
}

/* One window covers all the monitors. */
static bool x_part(const char *id, int *x, int *y, int *w, int *h)
{
    Mon m[SCREEN_MAX];
    int n = monitors(dpy, m, SCREEN_MAX), at = -1;
    for (int i = 0; i < n; i++) if (id[0] && !strcmp(m[i].id, id)) at = i;
    for (int i = 0; i < n && at < 0; i++) if (m[i].primary) at = i;
    if (at < 0) at = 0;
    *x = m[at].x - wx;
    *y = m[at].y - wy;
    *w = m[at].w;
    *h = m[at].h;
    return n > 0;
}

static bool x_clock_size(const char *id, int *x, int *y, int *w, int *h)
{
    if (!x_part(id, x, y, w, h)) return false;
    ck_sx = *x + wx;
    ck_sy = *y + wy;
    return true;
}

/* Clicks go to what is under it (the Shape extension, loaded as libXrandr is). */
static void ck_click_through(void)
{
    static void (*rects)(Display *, Window, int, int, int, XRectangle *, int, int, int);
    static bool tried;
    if (!tried) {
        tried = true;
        void *lib = dlopen("libXext.so.6", RTLD_NOW | RTLD_LOCAL);
        if (lib) rects = (void (*)(Display *, Window, int, int, int, XRectangle *, int, int, int))dlsym(lib, "XShapeCombineRectangles");
    }
    if (rects) rects(dpy, ckw, 2 /* ShapeInput */, 0, 0, NULL, 0, 0 /* ShapeSet */, 0);
}

static bool x_clock_show(const ClockPic *p)
{
    if (!p) { ck_drop(); return true; }
    if (!composited()) { ck_drop(); return false; }
    int x = ck_sx + p->x, y = ck_sy + p->y, scr = DefaultScreen(dpy);
    bool made = !ckw;
    if (made) {
        ck_map = XCreateColormap(dpy, root, ck_vis.visual, AllocNone);
        XSetWindowAttributes wa = {.colormap = ck_map, .border_pixel = 0, .background_pixel = 0};
        ckw = XCreateWindow(dpy, root, x, y, (unsigned)p->w, (unsigned)p->h, 0, 32, InputOutput, ck_vis.visual,
                            CWColormap | CWBorderPixel | CWBackPixel, &wa);
        desktop_window(ckw, "livewall clock");
        XSizeHints sh_ = {.flags = USPosition | PPosition, .x = x, .y = y};
        XSetWMNormalHints(dpy, ckw, &sh_);
        ck_click_through();
    }
    /* The picture is the window's background, so X keeps showing it by itself. */
    Pixmap pm = XCreatePixmap(dpy, ckw, (unsigned)p->w, (unsigned)p->h, 32);
    GC gc = XCreateGC(dpy, pm, 0, NULL);
    XImage *im = XCreateImage(dpy, ck_vis.visual, 32, ZPixmap, 0, (char *)p->px, (unsigned)p->w, (unsigned)p->h, 32, p->w * 4);
    if (im) {
        XPutImage(dpy, pm, gc, im, 0, 0, 0, 0, (unsigned)p->w, (unsigned)p->h);
        im->data = NULL; /* p's own */
        XDestroyImage(im);
    }
    XSetWindowBackgroundPixmap(dpy, ckw, pm);
    XFreeGC(dpy, gc);
    XFreePixmap(dpy, pm);
    XMoveResizeWindow(dpy, ckw, x, y, (unsigned)p->w, (unsigned)p->h);
    XClearWindow(dpy, ckw);
    if (made) XMapWindow(dpy, ckw);
    if (made || ck_restack) {
        XWindowChanges c = {.sibling = win, .stack_mode = Above};
        XReconfigureWMWindow(dpy, ckw, scr, CWSibling | CWStackMode, &c);
        ck_restack = false;
    }
    XFlush(dpy);
    return true;
}

static void x_shutdown(void)
{
    if (!dpy) return;
    ck_drop();
    if (g_egl_dpy) {
        eglMakeCurrent(g_egl_dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        if (surf) eglDestroySurface(g_egl_dpy, surf);
        eglTerminate(g_egl_dpy);
    }
    XDestroyWindow(dpy, win);
    XCloseDisplay(dpy);
    dpy = NULL;
}

const Backend x11_backend = {
    x_init, x_fd, x_dispatch, x_outputs, x_begin, x_begin /* X11 has no frame pacing */, x_end, x_part, x_covered, x_waiting, NULL /* never skipped */, x_focused_pid, place, x_screens, x_clock_size, x_clock_show, x_pointer, x_shutdown, x_hz,
};
