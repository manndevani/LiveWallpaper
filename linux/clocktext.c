/* clocktext.c - the clock's text for clockface.c, drawn with Pango and Cairo.
 * They are loaded only here (as libmpv and libXrandr are), so livewall doesn't
 * need them; the engine never loads them itself: a short-lived copy of
 * livewall draws the text once a minute (clock.c). Settings has them anyway. */
#include "lw.h"
#include <dlfcn.h>
#include <langinfo.h>
#include <locale.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define PSCALE 1024 /* Pango's units in a pixel */
typedef struct { int x, y, width, height; } PRect;

static struct {
    void *(*surface)(int, int, int);
    void *(*create)(void *);
    void (*move)(void *, double, double);
    void (*destroy)(void *), (*flush)(void *), (*surface_destroy)(void *);
    unsigned char *(*data)(void *);
    int (*stride)(void *);
    void *(*layout)(void *);
    void (*show)(void *, void *);
    void (*text)(void *, const char *, int), (*font)(void *, const void *), (*extents)(void *, PRect *, PRect *);
    int (*baseline)(void *);
    void *(*desc)(const char *);
    void (*desc_size)(void *, double), (*desc_free)(void *), (*unref)(void *);
} P;

static bool load(void)
{
    static int state; /* 1 ready, -1 can't */
    if (state) return state > 0;
    state = -1;
    void *c = dlopen("libcairo.so.2", RTLD_NOW | RTLD_LOCAL), *p = dlopen("libpango-1.0.so.0", RTLD_NOW | RTLD_LOCAL),
         *pc = dlopen("libpangocairo-1.0.so.0", RTLD_NOW | RTLD_LOCAL), *g = dlopen("libgobject-2.0.so.0", RTLD_NOW | RTLD_LOCAL);
    if (!c || !p || !pc || !g) { lw_log("the clock's text needs Pango and Cairo (libpangocairo-1.0), which aren't installed"); return false; }
    const struct { void *lib; const char *name; void *at; } fn[] = {
        {c, "cairo_image_surface_create", &P.surface}, {c, "cairo_create", &P.create}, {c, "cairo_move_to", &P.move},
        {c, "cairo_destroy", &P.destroy}, {c, "cairo_surface_flush", &P.flush}, {c, "cairo_surface_destroy", &P.surface_destroy},
        {c, "cairo_image_surface_get_data", &P.data}, {c, "cairo_image_surface_get_stride", &P.stride},
        {pc, "pango_cairo_create_layout", &P.layout}, {pc, "pango_cairo_show_layout", &P.show},
        {p, "pango_layout_set_text", &P.text}, {p, "pango_layout_set_font_description", &P.font},
        {p, "pango_layout_get_pixel_extents", &P.extents}, {p, "pango_layout_get_baseline", &P.baseline},
        {p, "pango_font_description_from_string", &P.desc}, {p, "pango_font_description_set_absolute_size", &P.desc_size},
        {p, "pango_font_description_free", &P.desc_free}, {g, "g_object_unref", &P.unref},
    };
    for (size_t i = 0; i < sizeof fn / sizeof *fn; i++) {
        void *f = dlsym(fn[i].lib, fn[i].name);
        if (!f) { lw_log("the clock's text can't be drawn: %s is missing", fn[i].name); return false; }
        memcpy(fn[i].at, &f, sizeof f);
    }
    state = 1;
    return true;
}

/* The time and the date the way this computer's language writes them (LC_TIME). */
static void what_text(ClockWhat what, const struct tm *t, char *out, size_t cap)
{
    const char *tf = nl_langinfo(T_FMT), *df = nl_langinfo(D_FMT), *h;
    bool twelve = strstr(tf, "%I") || strstr(tf, "%l") || strstr(tf, "%r") || strstr(tf, "%p");
    char fmt[64];
    if (what == CLOCK_DATE || what == CLOCK_DATE_SHORT) {
        const char *day = what == CLOCK_DATE ? "%A" : "%a", *gap = what == CLOCK_DATE ? ", " : " ";
        if (strstr(df, "\xE6\x9C\x88")) snprintf(fmt, sizeof fmt, "%%-m\xE6\x9C\x88%%-d\xE6\x97\xA5 %s", day); /* 12月24日 */
        else if (!strncmp(df, "%m", 2)) snprintf(fmt, sizeof fmt, "%s%s%%B %%-d", day, gap); /* the month first */
        else snprintf(fmt, sizeof fmt, "%s%s%%-d %%B", day, gap);
    } else {
        char sep = ':';
        if ((h = strstr(tf, "%H")) && h[2] == '.') sep = '.';
        const char *hour = twelve ? "%-I" : "%H";
        if (what == CLOCK_HOUR) snprintf(fmt, sizeof fmt, "%s", hour);
        else if (what == CLOCK_MINUTE) snprintf(fmt, sizeof fmt, "%%M");
        else snprintf(fmt, sizeof fmt, "%s%c%%M", hour, sep);
    }
    if (!strftime(out, cap, fmt, t)) out[0] = 0;
}

static int draw_text(void *ctx, ClockWhat what, ClockWeight weight, int px, ClockText *out)
{
    static const char *const style[] = {"Light", "", "Semi-Bold"};
    char s[200], name[120];
    void *surf = NULL, *cr = NULL, *l = NULL, *d = NULL;
    PRect ink, box;
    int ok = 0;

    if (!load()) return 0;
    what_text(what, ctx, s, sizeof s);
    snprintf(name, sizeof name, "Inter, system-ui, Cantarell, Noto Sans, sans-serif %s", style[weight]);
    if (!(d = P.desc(name))) return 0;
    P.desc_size(d, (double)px * PSCALE);
    surf = P.surface(2 /* A8 */, 1, 1);
    cr = P.create(surf);
    l = P.layout(cr);
    P.font(l, d);
    P.text(l, "0", -1);
    P.extents(l, &ink, &box);
    out->cap = (P.baseline(l) + PSCALE / 2) / PSCALE - ink.y;
    P.text(l, s, -1);
    P.extents(l, &ink, &box);
    int left = ink.x < 0 ? -ink.x : 0; /* a letter that leans out of its place */
    out->w = (box.width > ink.x + ink.width ? box.width : ink.x + ink.width) + left + 1;
    out->h = (box.height > ink.y + ink.height ? box.height : ink.y + ink.height) + 1;
    out->base = (P.baseline(l) + PSCALE / 2) / PSCALE;
    P.unref(l);
    P.destroy(cr);
    P.surface_destroy(surf);
    surf = P.surface(2, out->w, out->h);
    cr = P.create(surf);
    l = P.layout(cr);
    P.font(l, d);
    P.text(l, s, -1);
    P.move(cr, left, 0);
    P.show(cr, l);
    P.flush(surf);
    const unsigned char *from = P.data(surf);
    out->px = clock_alloc((unsigned long long)out->w * out->h);
    if (from && out->px) {
        for (int y = 0; y < out->h; y++) memcpy(out->px + (size_t)y * out->w, from + (size_t)y * P.stride(surf), (size_t)out->w);
        ok = 1;
    }
    P.unref(l);
    P.destroy(cr);
    P.surface_destroy(surf);
    P.desc_free(d);
    return ok;
}

/* The clock as it is now, with its text, for a screen of w x h pixels. */
bool clock_picture(const Config *c, int w, int h, ClockPic *out)
{
    time_t now = time(NULL);
    struct tm t;
    localtime_r(&now, &t);
    ClockLook l = {c->clock, c->clock_size, c->clock_x, c->clock_y, t.tm_hour, t.tm_min, t.tm_sec};
    return clock_face(&l, w, h, draw_text, &t, out);
}

/* livewall -clock-draw <style> <size> <x> <y> <w> <h>: the picture on stdout, for clock.c. */
int clock_draw_run(int argc, char **argv)
{
    static Config c;
    ClockPic p;
    if (argc < 8) return 2;
    setlocale(LC_TIME, "");
    c.clock = atoi(argv[2]);
    c.clock_size = atoi(argv[3]);
    c.clock_x = atoi(argv[4]);
    c.clock_y = atoi(argv[5]);
    if (!clock_picture(&c, atoi(argv[6]), atoi(argv[7]), &p)) return 1;
    size_t n = (size_t)p.w * (size_t)p.h;
    return fwrite(&p, sizeof p, 1, stdout) == 1 && fwrite(p.px, 4, n, stdout) == n && !fflush(stdout) ? 0 : 1;
}
