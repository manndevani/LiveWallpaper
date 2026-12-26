/* text.c - text layers. The letters are drawn with the layer's font (FreeType, as Wallpaper Engine draws them) into a
 * picture of one number a pixel, which the font shader colours; text with an outline, a blur or a shadow into a field
 * of distances to its edge. As textStyle(), textRows() and drawText() in src/scene/player.js, whose comments say where
 * each rule was measured. The picture is made again only when the text, its size or its width changed. */
#include "scene.h"
#include <string.h>
#ifdef _MSC_VER
#pragma warning(disable : 4324) /* FreeType: a struct made longer to line up */
#endif
#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_OUTLINE_H
#include FT_TRUETYPE_TABLES_H

#define EM 32.0      /* the distance field: pixels to an em, empty pixels around, how far it reaches, how much finer it is */
#define MARGIN 12.0
#define RANGE 24.0
#define FINE 4.0
#define MAX_SIDE 4096.0
/* INK: the letters a layer keeps, in bytes; WORK: the pixels of letters one drawing may make */
enum { MOST_LETTERS = 20000, MOST_GLYPHS = 600, MOST_PIXELS = 16384, MOST_INK = 64 << 20, MOST_WORK = 256 << 20 };

typedef struct Font {
    struct Font *next;
    const char *from;        /* the file it came from */
    uint8_t *file;           /* our copy; NULL: Windows' own, which stays where it is */
    FT_Face face;
    int32_t size;            /* the one the face has now */
    double asc, desc, gap;   /* in ems */
} Font;
enum { OTHERS = 7 };
typedef struct Name { struct Name *next; const char *name; Font *font; } Name; /* scenes have several names for one font */
struct Fonts {
    FT_Library lib;
    Font *first;
    Name *names;
    Font *other[OTHERS];     /* for letters a text's own font hasn't (font_with) */
    uint32_t others;         /* how many of them were looked for */
    uint8_t *px;             /* the picture being drawn, for all layers */
    size_t px_cap;
};

typedef struct {
    uint32_t code, part;           /* part: moved right by so many quarters of a pixel (distance fields) */
    int32_t left, top, w, h;
    double step, right;            /* how far the pen moves, where the ink ends */
    uint8_t *ink;
} Glyph;
typedef struct { uint32_t at, n, para_end; double width, gap; } Row; /* gap: more at each blank, for a line filled to the limit */

struct Text {
    Scene *s;
    Font *font;
    Pic *pic;
    Material *back;
    uint32_t *letter, letters, letter_cap, dot;  /* the text; dot: the row that ends in "..." (one past the last: none) */
    Row *row;
    uint32_t rows, row_cap;
    Glyph *glyph;
    uint32_t glyphs, glyph_cap;
    float points, most, back_color[3], back_brightness;
    double glyph_points, glyph_fine, drawn_points, drawn_most;
    size_t ink, work;
    double pad[2], space[2] /* more between letters and between rows */, outline, blur, shadow, off[2], opacity;
    float outline_color[3], shadow_color[3];
    double max_width;
    uint32_t max_rows, rows_said; /* rows_said: "maxrows", which counts while rows_on */
    int32_t prop;
    uint8_t field, limit, dots, fill, left, right, top, bottom, changed, rows_on, fixed; /* fixed: nothing changes it */
    float inner[2], vars[4][4];
};

static double least(double a, double b) { return a < b ? a : b; }
static double most(double a, double b) { return a > b ? a : b; }
static double up(double x) { return -nat_floor(-x); }
static double near_whole(double x) { return nat_floor(x + 0.5); }

/* ---- fonts ---- */

static Font *font_from(Scene *s, const char *from, Bytes b, int ours);
static Font *font_named(Scene *s, const char *name)
{
    static const char *const kSystem[][2] = { { "systemfont_arial", "arial.ttf" }, { "systemfont_calibri", "calibri.ttf" }, { "systemfont_cambria", "cambria.ttc" },
        { "systemfont_comicsans", "comic.ttf" }, { "systemfont_consolas", "consola.ttf" }, { "systemfont_sansserif", "micross.ttf" },
        { "systemfont_segoe", "segoeui.ttf" }, { "systemfont_verdana", "verdana.ttf" } };
    char low[40], stand[60];
    const char *sys = NULL;
    Bytes b = { 0 };
    Font *f;
    Name *k;
    uint32_t i;
    int ours, theirs = 0;
    if (!s->fonts) {
        s->fonts = nat_alloc(sizeof *s->fonts);
        if (!s->fonts || FT_Init_FreeType(&s->fonts->lib)) {
            nat_free(s->fonts);
            s->fonts = NULL;
            return NULL;
        }
    }
    for (k = s->fonts->names; k; k = k->next)
        if (text_is(k->name, name))
            return k->font;
    for (i = 0; name[i] && i < sizeof low - 1; i++)
        low[i] = name[i] >= 'A' && name[i] <= 'Z' ? (char)(name[i] + 32) : name[i];
    low[i] = 0;
    for (i = 0; i < sizeof kSystem / sizeof *kSystem; i++)
        if (text_is(low, kSystem[i][0]))
            sys = kSystem[i][1];
    if (!sys && *name)
        b = scene_file(s, name);
    if (!sys && !b.p && !strncmp(name, "fonts/", 6) && s->host.font) { /* not in the scene: Wallpaper Engine's own, if it is installed */
        b = s->host.font(s->host.with, name + 6, strlen(name + 6));
        theirs = b.p != NULL;
    }
    if (!sys && !b.p && *name) { /* neither: Windows' font that looks most like it */
        Ref r = in(scene_json(s, "livewall/fonts.json"), name);
        if (type_of(r) == JS_STRING && js_str(r.j, r.v, stand, sizeof stand) < sizeof stand)
            sys = stand;
    }
    ours = b.p && !theirs;
    if (!b.p && sys && s->host.font)
        b = s->host.font(s->host.with, sys, strlen(sys));
    if (!b.p && s->host.font) {
        sys = "arial.ttf";
        b = s->host.font(s->host.with, sys, 9);
    }
    f = b.p && b.n <= 0x7FFFFFFF ? font_from(s, ours || theirs ? name : sys, b, ours) : NULL;
    k = f ? keep(s, sizeof *k) : NULL;
    if (!k || !(k->name = keep_text(s, name, strlen(name))))
        return NULL;
    k->font = f;
    k->next = s->fonts->names;
    s->fonts->names = k;
    return f;
}

static Font *font_from(Scene *s, const char *from, Bytes b, int ours)
{
    const uint8_t *file = b.p;
    const TT_HoriHeader *line;
    Font *f;
    for (f = s->fonts->first; f; f = f->next)
        if (text_is(f->from, from))
            return f->face ? f : NULL;
    f = keep(s, sizeof *f);
    if (!f || !(f->from = keep_text(s, from, strlen(from))))
        return NULL;
    if (ours) { /* the scene's package is let go of once it is open */
        file = f->file = nat_alloc(b.n);
        if (!f->file)
            return NULL;
        memcpy(f->file, b.p, b.n);
    }
    f->next = s->fonts->first;
    s->fonts->first = f;
    if (FT_New_Memory_Face(s->fonts->lib, file, (FT_Long)b.n, 0, &f->face)) {
        f->face = NULL;
        return NULL;
    }
    FT_Select_Charmap(f->face, FT_ENCODING_UNICODE);
    line = FT_Get_Sfnt_Table(f->face, FT_SFNT_HHEA);
    if (f->face->units_per_EM) { /* as its "hhea" table has them; FreeType's own numbers may be another table's */
        const double em = f->face->units_per_EM;
        f->asc = (line ? line->Ascender : f->face->ascender) / em;
        f->desc = -(line ? line->Descender : f->face->descender) / em;
        f->gap = line ? line->Line_Gap / em : f->face->height / em - f->asc - f->desc;
    } else {
        f->asc = 0.8;
        f->desc = 0.25;
    }
    return f;
}

void fonts_close(Scene *s)
{
    Font *f;
    if (!s->fonts)
        return;
    for (f = s->fonts->first; f; f = f->next) {
        if (f->face)
            FT_Done_Face(f->face);
        nat_free(f->file);
    }
    FT_Done_FreeType(s->fonts->lib);
    nat_free(s->fonts->px);
    nat_free(s->fonts);
    s->fonts = NULL;
}

/* ---- letters ---- */

static void glyphs_forget(Text *t)
{
    while (t->glyphs)
        nat_free(t->glyph[--t->glyphs].ink);
    t->ink = 0;
}

void fonts_rest(Scene *s)
{
    Font *f;
    Name *k;
    uint32_t i;
    if (!s->fonts)
        return;
    nat_free(s->fonts->px);
    s->fonts->px = NULL;
    s->fonts->px_cap = 0;
    s->fonts->others = 0;
    for (i = 0; i < s->nodes; i++)
        if (s->node[i].layer && s->node[i].layer->text && s->node[i].layer->text->fixed)
            glyphs_forget(s->node[i].layer->text);
    for (f = s->fonts->first; f; f = f->next) {
        for (i = 0; i < s->nodes; i++)
            if (s->node[i].layer && s->node[i].layer->text && s->node[i].layer->text->font == f && !s->node[i].layer->text->fixed)
                break;
        if (i < s->nodes || !f->face)
            continue;
        FT_Done_Face(f->face);
        nat_free(f->file);
        f->face = NULL;
        f->file = NULL;
        f->from = ""; /* a text made later opens it anew */
        for (k = s->fonts->names; k; k = k->next)
            if (k->font == f)
                k->name = "\1";
    }
}

static int too_large(const FT_Outline *o) /* counted before it is drawn */
{
    FT_BBox b;
    FT_Outline_Get_CBox(o, &b);
    return (double)(b.xMax - b.xMin) * (double)(b.yMax - b.yMin) > MOST_INK * 4096.0; /* in 1/64 pixels each way */
}

static int blank(uint32_t c)
{
    return (c >= 9 && c <= 13) || c == 32 || c == 0xA0 || c == 0x1680 || (c >= 0x2000 && c <= 0x200A) || c == 0x2028 || c == 0x2029 || c == 0x202F || c == 0x205F ||
           c == 0x3000 || c == 0xFEFF;
}

/* The font a letter comes from: the text's own, or the first of these that has it (Wallpaper Engine's list, 0x1405D4FE0,
   less its own emoji font). Each is opened when the one before it hasn't the letter. */
static Font *font_with(Text *t, uint32_t code)
{
    static const char *const kOther[OTHERS] = { "arial.ttf", "seguiemj.ttf", "arialuni.ttf", "segoeui.ttf", "seguisym.ttf", "msyh.ttc", "malgun.ttf" };
    Scene *s = t->s;
    Fonts *f = s->fonts;
    uint32_t i;
    if (blank(code) || code < 32 || FT_Get_Char_Index(t->font->face, code))
        return t->font;
    for (i = 0; i < OTHERS; i++) {
        if (i == f->others) {
            Bytes b = { 0 };
            if (s->host.font)
                b = s->host.font(s->host.with, kOther[i], strlen(kOther[i]));
            f->other[f->others++] = b.p && b.n <= 0x7FFFFFFF ? font_from(s, kOther[i], b, 0) : NULL;
        }
        if (f->other[i] && f->other[i]->face && FT_Get_Char_Index(f->other[i]->face, code))
            return f->other[i];
    }
    return t->font;
}

/* One letter at the size of now. fine: how much larger than the layer it is drawn, for a distance field (else 1). The
   pen moves by whole pixels of the layer, as Wallpaper Engine moves it. */
static const Glyph *glyph_part(Text *t, uint32_t code, uint32_t part)
{
    Font *from;
    FT_Face face;
    FT_GlyphSlot g;
    FT_BBox box = { 0 };
    Glyph *o;
    uint32_t i, y, x;
    int32_t size = (int32_t)least((double)t->points * 64 * t->glyph_fine, 4e6);
    for (i = 0; i < t->glyphs; i++)
        if (t->glyph[i].code == code && t->glyph[i].part == part)
            return &t->glyph[i];
    if (t->glyphs >= MOST_GLYPHS || t->ink > MOST_INK)
        glyphs_forget(t);
    if (!room((void **)&t->glyph, &t->glyph_cap, t->glyphs + 1, sizeof *t->glyph))
        return NULL;
    o = &t->glyph[t->glyphs++];
    memset(o, 0, sizeof *o);
    o->code = code;
    o->part = part;
    from = font_with(t, code);
    face = from->face;
    if (from->size != size) {
        FT_Set_Char_Size(face, 0, size, 300, 300);
        from->size = size;
    }
    if (t->work > MOST_WORK) /* thousands of huge letters: the rest stays empty */
        return o;
    t->work += 4096;
    if (FT_Load_Glyph(face, FT_Get_Char_Index(face, code), t->field ? FT_LOAD_NO_HINTING | FT_LOAD_NO_BITMAP | FT_LOAD_LINEAR_DESIGN :
                      from == t->font ? FT_LOAD_COLOR : FT_LOAD_DEFAULT) /* an emoji's lines: only how solid a letter is gets drawn, not its colors */)
        return o;
    g = face->glyph;
    /* For a distance field from the font's own units, so it doesn't change with how fine the letters are drawn. */
    o->step = !t->field ? nat_floor(g->linearHoriAdvance / 65536.0) :
              face->units_per_EM ? nat_floor(g->linearHoriAdvance * (t->points * 300.0 / 72) / face->units_per_EM) : 0;
    if (g->format != (t->field ? FT_GLYPH_FORMAT_OUTLINE : g->format) || (g->format == FT_GLYPH_FORMAT_OUTLINE && too_large(&g->outline)))
        return o;
    if (t->field) {
        FT_Outline_Get_CBox(&g->outline, &box);
        FT_Outline_Translate(&g->outline, (FT_Pos)part * 16, 0);
    }
    if (FT_Render_Glyph(g, FT_RENDER_MODE_NORMAL))
        return o;
    t->work += (size_t)g->bitmap.width * g->bitmap.rows;
    o->left = g->bitmap_left;
    o->top = g->bitmap_top;
    /* Where the ink ends, in whole pixels of the layer, as the browser says it. */
    o->right = t->field ? up(box.xMax / 64.0 / t->glyph_fine) : g->bitmap_left + (double)g->bitmap.width;
    if (!g->bitmap.width || !g->bitmap.rows || g->bitmap.width > MOST_PIXELS || g->bitmap.rows > MOST_PIXELS || !g->bitmap.buffer ||
        (g->bitmap.pixel_mode != FT_PIXEL_MODE_MONO && g->bitmap.pixel_mode != FT_PIXEL_MODE_GRAY && g->bitmap.pixel_mode != FT_PIXEL_MODE_BGRA))
        return o;
    o->ink = nat_alloc((size_t)g->bitmap.width * g->bitmap.rows);
    if (!o->ink)
        return o;
    t->ink += (size_t)g->bitmap.width * g->bitmap.rows;
    o->w = (int32_t)g->bitmap.width;
    o->h = (int32_t)g->bitmap.rows;
    for (y = 0; y < g->bitmap.rows; y++) {
        const uint8_t *in_row = g->bitmap.buffer + (ptrdiff_t)y * g->bitmap.pitch;
        uint8_t *to = o->ink + (size_t)y * g->bitmap.width;
        for (x = 0; x < g->bitmap.width; x++)
            to[x] = g->bitmap.pixel_mode == FT_PIXEL_MODE_MONO ? (in_row[x >> 3] >> (7 - (x & 7)) & 1) * 255 : g->bitmap.pixel_mode == FT_PIXEL_MODE_BGRA ? in_row[x * 4 + 3] : in_row[x];
    }
    return o;
}

static const Glyph *glyph(Text *t, uint32_t code) { return glyph_part(t, code, 0); }

static int wide(uint32_t c) /* Chinese, Japanese, Korean: a line may break between any two of these */
{
    static const uint16_t k[][2] = { { 0x1100, 0x115F }, { 0x2E80, 0xA4CF }, { 0xAC00, 0xD7A3 }, { 0xF900, 0xFAFF }, { 0xFE30, 0xFE4F }, { 0xFF00, 0xFF60 }, { 0xFFE0, 0xFFE6 } };
    uint32_t i;
    for (i = 0; i < sizeof k / sizeof *k; i++)
        if (c >= k[i][0] && c <= k[i][1])
            return 1;
    return 0;
}

typedef struct { double x, right; int ink; } Pen;
static void pen(Text *t, Pen *p, uint32_t c)
{
    const Glyph *g = glyph(t, c);
    if (!g)
        return;
    if (!blank(c)) {
        p->right = p->x + g->right;
        p->ink = 1;
    }
    p->x += g->step + t->space[0];
}
static double pen_width(const Pen *p) { return p->ink ? most(0, p->right) : p->x; }

static double width_of(Text *t, uint32_t at, uint32_t n, int dots)
{
    Pen p = { 0 };
    while (n--)
        pen(t, &p, t->letter[at++]);
    for (n = dots ? 3 : 0; n--; )
        pen(t, &p, '.');
    return pen_width(&p);
}

/* ---- lines ---- */

static uint32_t cut_blanks(const Text *t, uint32_t at, uint32_t end)
{
    while (end > at && blank(t->letter[end - 1]))
        end--;
    return end;
}

static void row(Text *t, uint32_t at, uint32_t end, uint32_t para_end, int wrapped)
{
    if (!room((void **)&t->row, &t->row_cap, t->rows + 1, sizeof *t->row))
        return;
    t->row[t->rows].at = at;
    t->row[t->rows].n = end - at;
    t->row[t->rows].gap = wrapped;
    t->row[t->rows++].para_end = para_end;
}

/* A line wraps at the layer's width: at a space, between two wide letters, or inside a word too long for it. */
static void paragraph(Text *t, uint32_t from, uint32_t end, double width)
{
    uint32_t start = from, i, before = t->rows;
    int64_t may = -1;
    Pen p = { 0 };
    for (i = from; i < end; i++) {
        uint32_t c = t->letter[i];
        if (wide(c) && i > start)
            may = i;
        if (width > 0) {
            pen(t, &p, c);
            if (i > start && !blank(c) && pen_width(&p) > width) {
                uint32_t cut = may > (int64_t)start ? (uint32_t)may : i;
                row(t, start, cut_blanks(t, start, cut), end, 1);
                start = cut;
                while (start < end && blank(t->letter[start]))
                    start++;
                may = -1;
                i = start - 1; /* the letters carried over are looked at again */
                memset(&p, 0, sizeof p);
                continue;
            }
        }
        if (blank(c) || wide(c))
            may = (int64_t)i + 1;
    }
    if (start < end || t->rows == before)
        row(t, start, end, end, 0);
}

static void rows(Text *t)
{
    double width = t->limit ? t->most : 0;
    uint32_t i, start = 0;
    t->rows = 0;
    for (i = 0; i <= t->letters; i++)
        if (i == t->letters || t->letter[i] == '\n') {
            paragraph(t, start, i, width);
            start = i + 1;
        }
    t->dot = t->rows;
    if (t->max_rows && t->rows > t->max_rows) { /* the last row allowed takes as much as fits, with "..." */
        Row *r = &t->row[t->max_rows - 1];
        uint32_t k = 0, n = r->para_end - r->at;
        Pen p = { 0 };
        while (k < n) {
            Pen q;
            uint32_t d;
            pen(t, &p, t->letter[r->at + k]);
            q = p;
            for (d = 0; t->dots && d < 3; d++)
                pen(t, &q, '.');
            if (width > 0 && pen_width(&q) > width)
                break;
            k++;
        }
        r->n = t->dots ? cut_blanks(t, r->at, r->at + k) - r->at : k;
        r->gap = 0;
        t->rows = t->max_rows;
        t->dot = t->dots ? t->rows - 1 : t->rows;
    }
    for (i = 0; i < t->rows; i++) {
        Row *r = &t->row[i];
        uint32_t k, blanks = 0;
        r->width = width_of(t, r->at, r->n, i == t->dot);
        for (k = 0; k < r->n; k++)
            blanks += blank(t->letter[r->at + k]) != 0;
        if (t->fill && r->gap != 0 && blanks) { /* "blockalign": what is left of a wrapped line goes evenly to its blanks */
            r->gap = (width - r->width) / blanks;
            r->width = width;
        } else {
            r->gap = 0;
        }
    }
}

/* ---- the picture ---- */

static void put_glyph(uint8_t *px, int32_t w, int32_t h, const Glyph *g, double left, double top)
{
    int32_t x0, y0, x, y, from, to;
    if (!(left > -g->w && left < w && top > -g->h && top < h)) /* outside; numbers too large for a whole one too */
        return;
    x0 = (int32_t)left;
    y0 = (int32_t)top;
    from = x0 < 0 ? -x0 : 0;
    to = g->w < w - x0 ? g->w : w - x0;
    for (y = y0 < 0 ? -y0 : 0; y < g->h && y0 + y < h; y++) {
        const uint8_t *a = g->ink + (size_t)y * g->w;
        uint8_t *b = px + (size_t)(y0 + y) * w + x0;
        for (x = from; x < to; x++)
            if (a[x] > b[x])
                b[x] = a[x];
    }
}

/* Squared distances to the nearest zero along one line (Felzenszwalb and Huttenlocher's method). */
static void line(float *g, uint32_t step, uint32_t n, double *f, uint32_t *v, double *z)
{
    uint32_t q, j;
    int64_t k = 0;
    for (q = 0; q < n; q++)
        f[q] = g[(size_t)q * step];
    v[0] = 0;
    z[0] = -1e300;
    z[1] = 1e300;
    for (q = 1; q < n; q++) {
        double at;
        for (;;) {
            double r = v[k];
            at = (f[q] + (double)q * q - f[v[k]] - r * r) / (2 * (q - r));
            if (at > z[k] || --k < 0)
                break;
        }
        k++;
        v[k] = q;
        z[k] = at;
        z[k + 1] = 1e300;
    }
    for (q = 0, j = 0; q < n; q++) {
        double d;
        while (z[j + 1] < q)
            j++;
        d = (double)q - v[j];
        g[(size_t)q * step] = (float)(f[v[j]] + d * d);
    }
}

static void distances(float *g, uint32_t w, uint32_t h, void *work)
{
    uint32_t n = (w > h ? w : h) + 1, i;
    double *f = work, *z = f + n;
    uint32_t *v = (uint32_t *)(z + n + 1);
    for (i = 0; i < w; i++)
        line(g + i, w, h, f, v, z);
    for (i = 0; i < h; i++)
        line(g + (size_t)i * w, 1, w, f, v, z);
}

/* Coverage to a field: 0.5 at the edge, more inside, in the atlas's pixels over its range; in all three colours. */
static uint8_t *field(const uint8_t *px, uint32_t w, uint32_t h, double to_atlas)
{
    size_t n = (size_t)w * h, i;
    uint32_t longest = (w > h ? w : h) + 2;
    float *out = nat_alloc(n * sizeof *out), *inside = nat_alloc(n * sizeof *inside);
    void *work = nat_alloc((size_t)longest * 24);
    uint8_t *rgba = NULL;
    if (out && inside && work) {
        for (i = 0; i < n; i++) {
            float a = px[i] / 255.0f, o = a < 0.5f ? 0.5f - a : 0, k = a > 0.5f ? a - 0.5f : 0;
            out[i] = px[i] == 255 ? 0 : !px[i] ? 1e20f : o * o;
            inside[i] = !px[i] ? 0 : px[i] == 255 ? 1e20f : k * k;
        }
        distances(out, w, h, work);
        distances(inside, w, h, work);
        rgba = nat_alloc(n * 4);
        for (i = 0; rgba && i < n; i++) {
            double v = 0.5 + (nat_sqrt(inside[i]) - nat_sqrt(out[i])) * to_atlas / RANGE;
            rgba[i * 4] = rgba[i * 4 + 1] = rgba[i * 4 + 2] = (uint8_t)near_whole(most(0, least(1, v)) * 255);
            rgba[i * 4 + 3] = 255;
        }
    }
    nat_free(out);
    nat_free(inside);
    nat_free(work);
    return rgba;
}

/* What the font shader is told of the outline, the blur and the shadow, in the atlas's pixels. */
static void vars(Text *t, double px)
{
    double f = EM / px, blur = least(f * t->blur, 6), outline = least(5.1, f * t->outline);
    int i;
    if (outline + blur > 5.1)
        outline = most(5.1 - blur, 0);
    t->vars[0][0] = (float)RANGE;
    t->vars[0][1] = (float)outline;
    t->vars[0][2] = (float)blur;
    t->vars[0][3] = (float)least(f * t->shadow, 6);
    for (i = 0; i < 3; i++) {
        t->vars[1][i] = t->outline_color[i];
        t->vars[2][i] = t->shadow_color[i];
    }
    t->vars[1][3] = (float)least(f * t->off[0], 6);
    t->vars[2][3] = (float)least(f * t->off[1], 6);
    t->vars[3][0] = (float)t->opacity;
}

/* The padding sticks out round the text, which is what goes against the layer's origin: left-aligned text starts there,
   right-aligned text ends there, text at the top hangs below it, and centred text is centred on its ascender alone. */
void text_draw(Scene *s, Layer *l)
{
    Text *t = l->text;
    const Font *f = t->font;
    Fonts *at = s->fonts;
    double px, asc, desc, step, w, h, bw, bh, margin, tw, th, k = 1, widest = 0;
    const uint8_t *level;
    uint8_t *made = NULL;
    uint32_t i, j, cw, ch;
    size_t n;
    if (!(t->points > 0) || t->points > MOST_PIXELS * 72 / 300)
        t->points = t->points > 0 ? MOST_PIXELS * 72 / 300.0f : 1;
    if (t->most != t->most) /* not a number */
        t->most = 0;
    if (!t->changed && t->points == t->drawn_points && t->most == t->drawn_most)
        return;
    if (!f->face) { /* no script seemed to change it (sets_text), and one did */
        cannot(s, "a text whose font was let go of", NULL);
        return;
    }
    t->work = 0;
    t->changed = 0;
    t->drawn_points = t->points;
    t->drawn_most = t->most;
    px = t->points * 300.0 / 72;
    if (t->glyph_points != t->points) {
        glyphs_forget(t);
        t->glyph_points = t->points;
        t->glyph_fine = 1;
    }
    if (t->field && t->glyph_fine != FINE * EM / px) {
        glyphs_forget(t);
        t->glyph_fine = FINE * EM / px;
    }
    asc = f->asc * px;
    desc = f->desc * px;
    step = near_whole((f->asc + f->desc + f->gap) * px) + t->space[1];
    rows(t);
    for (i = 0; i < t->rows; i++)
        widest = most(widest, t->row[i].width);
    w = most(1, up(widest + 2 * t->pad[0]));
    h = most(1, up((t->rows - 1.0) * step + t->space[1] + asc + desc + 2 * t->pad[1])); /* the last row has its space too */
    margin = t->field ? MARGIN * px / EM : 0;
    tw = w + 2 * margin;
    th = h + 2 * margin;
    if (t->field) {
        k = least(FINE * EM / px, MAX_SIDE / most(tw, th));
        if (k != t->glyph_fine) {
            glyphs_forget(t);
            t->glyph_fine = k;
        }
    }
    cw = (uint32_t)least(MOST_PIXELS, most(1, up(tw * k)));
    ch = (uint32_t)least(MOST_PIXELS, most(1, up(th * k)));
    n = (size_t)cw * ch;
    if (n > 256u << 20)
        return;
    if (at->px_cap < n) {
        nat_free(at->px);
        at->px = nat_alloc(n);
        at->px_cap = at->px ? n : 0;
        if (!at->px)
            return;
    } else {
        memset(at->px, 0, n);
    }
    for (i = 0; i < t->rows; i++) {
        const Row *r = &t->row[i];
        double in_w = w - 2 * t->pad[0], x = t->pad[0] + (t->left ? 0 : t->right ? in_w - r->width : (in_w - r->width) / 2), y = t->pad[1] + i * step + asc;
        if (!t->field) {
            x = near_whole(x);
            y = near_whole(y);
        }
        if ((margin + y - asc - px) * k > ch) /* below the picture's end, and so are the rest */
            break;
        for (j = 0; j < r->n + (i == t->dot ? 3 : 0); j++) {
            /* In a distance field the pen can stand between two pixels, to a quarter, as in the browser. */
            double pen_at = near_whole((margin + x) * k * 4) / 4, whole = t->field ? nat_floor(pen_at) : near_whole(x);
            const Glyph *g = glyph_part(t, j < r->n ? t->letter[r->at + j] : '.', t->field ? (uint32_t)((pen_at - whole) * 4) & 3 : 0);
            if (!g)
                continue;
            if (g->ink)
                put_glyph(at->px, (int32_t)cw, (int32_t)ch, g, whole + g->left, near_whole((margin + y) * k) - g->top);
            x += g->step + t->space[0] + (j < r->n && blank(t->letter[r->at + j]) ? r->gap : 0);
        }
    }
    if (t->field) {
        made = field(at->px, cw, ch, EM / px / k);
        nat_free(at->px); /* large, and seldom needed again */
        at->px = NULL;
        at->px_cap = 0;
        if (!made)
            return;
        vars(t, px);
    }
    level = made ? made : at->px;
    pic_free(s, t->pic);
    t->pic->tex = gfx_texture(s->g, cw, ch, made ? TEX_RGBA8 : TEX_R8, &level, 1, 0);
    nat_free(made);
    t->pic->w = cw;
    t->pic->h = ch;
    t->pic->res[0] = t->pic->res[2] = (float)(t->field ? tw * EM / px : w);
    t->pic->res[1] = t->pic->res[3] = (float)(t->field ? th * EM / px : h);
    bw = w - 2 * t->pad[0];
    bh = h - 2 * t->pad[1];
    l->w = (float)tw;
    l->h = (float)th;
    t->inner[0] = (float)w;
    t->inner[1] = (float)h;
    l->ax = (float)((t->left ? 0.5 : t->right ? -0.5 : 0) * bw / tw);
    l->ay = (float)((t->top ? -0.5 * bh : t->bottom ? 0.5 * bh : -desc / 2) / th);
}

/* ---- what the layer and its scripts say ---- */

void text_set(Text *t, const char *p, size_t n)
{
    size_t i = 0;
    uint32_t k = 0, was = t->letters;
    int same = 1;
    while (i < n && k < MOST_LETTERS) {
        uint8_t c = (uint8_t)p[i++];
        uint32_t u = c, more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
        if (more)
            u = c & (0x3F >> more);
        for (; more && i < n && ((uint8_t)p[i] & 0xC0) == 0x80; more--)
            u = u << 6 | ((uint8_t)p[i++] & 0x3F);
        if (!room((void **)&t->letter, &t->letter_cap, k + 1, sizeof *t->letter))
            break;
        same &= k < was && t->letter[k] == u;
        t->letter[k++] = u;
    }
    t->letters = k;
    t->changed |= !same || k != was;
}

void text_size(Text *t, double points) { t->points = (float)points; }
void text_width(Text *t, double width) { t->most = (float)width; }

static void text_value(Scene *s, Text *t, Ref v) /* a number or a yes counts as its text */
{
    size_t n;
    char *p;
    (void)s;
    if (type_of(v) != JS_STRING) {
        const JsTok *k = v.v ? &v.j->t[v.v] : NULL;
        text_set(t, k && k->type != JS_OBJECT && k->type != JS_ARRAY ? v.j->text + k->at : "", k && k->type != JS_OBJECT && k->type != JS_ARRAY ? k->len : 0);
        return;
    }
    n = js_str(v.j, v.v, NULL, 0);
    p = nat_alloc(n + 1);
    if (p) {
        js_str(v.j, v.v, p, n + 1);
        text_set(t, p, n);
    }
    nat_free(p);
}

static void rows_most(Text *t) { t->max_rows = t->rows_on ? t->rows_said : 0; }

/* What a script may change of how a text looks; the names are in TEXT_LOOK (host.js), in this order. Sides: -1, 0 or 1. */
enum { LOOK_ACROSS, LOOK_DOWN, LOOK_PADDING, LOOK_LIMIT, LOOK_ROWS_ON, LOOK_ROWS, LOOK_DOTS, LOOK_BACK, LOOK_BACK_BRIGHT, LOOK_OUTLINE, LOOK_SHADOW, LOOK_SHADOW_ALPHA, LOOK_SPACE, LOOK_FILL };
void text_look(Text *t, uint32_t what, const double v[3])
{
    uint32_t i;
    float *color = what == LOOK_BACK ? t->back_color : what == LOOK_OUTLINE ? t->outline_color : what == LOOK_SHADOW ? t->shadow_color : NULL;
    for (i = 0; color && i < 3; i++)
        color[i] = (float)v[i];
    if (what == LOOK_ACROSS) {
        t->left = v[0] < 0;
        t->right = v[0] > 0;
    } else if (what == LOOK_DOWN) {
        t->top = v[0] < 0;
        t->bottom = v[0] > 0;
    } else if (what == LOOK_PADDING) {
        t->pad[0] = most(0, least(v[0], 512));
        t->pad[1] = most(0, least(v[1], 512));
    } else if (what == LOOK_LIMIT) {
        t->limit = v[0] != 0;
    } else if (what == LOOK_ROWS_ON) {
        t->rows_on = v[0] != 0;
    } else if (what == LOOK_ROWS) {
        t->rows_said = (uint32_t)most(1, least(near_whole(v[0]), 1e6));
    } else if (what == LOOK_DOTS) {
        t->dots = v[0] != 0;
    } else if (what == LOOK_BACK_BRIGHT) {
        t->back_brightness = (float)v[0];
    } else if (what == LOOK_SHADOW_ALPHA) {
        t->opacity = v[0];
    }
    if (what == LOOK_FILL)
        t->fill = v[0] != 0;
    if (what == LOOK_SPACE) {
        t->space[0] = v[0];
        t->space[1] = v[1];
    }
    rows_most(t);
    t->changed = 1;
}

void text_settings(Scene *s, Text *t, int32_t prop, Ref v)
{
    if (t->prop == prop)
        text_value(s, t, v);
}

static int on(Scene *s, Ref o, const char *key) { return truth(value(s, in(o, key)), 0); }
static double amount(Scene *s, Ref o, const char *key, double def) { return number(value(s, in(o, key)), def); }

Text *text_open(Scene *s, Node *n, Layer *l, Recipe *r)
{
    static const float kPoints = 32, kNone = 0;
    Ref o = n->o, text = in(o, "text"), user = in(text, "user");
    Text *t = keep(s, sizeof *t);
    char name[24], id[12], *a;
    float v[2] = { 32, 32 }, off[2] = { 4, 4 };
    uint32_t i, k;
    int outline = on(s, o, "outline"), blur = on(s, o, "blur"), shadow = on(s, o, "dropshadow");
    if (!t)
        return NULL;
    l->text = t; /* let go of with the layer */
    t->s = s;
    a = text_of(s, value(s, in(o, "font")));
    t->font = font_named(s, a ? a : "");
    if (!t->font || !t->font->face) {
        cannot(s, "a font that couldn't be read", a);
        return NULL;
    }
    t->field = (uint8_t)(on(s, o, "msdf") || outline || blur || shadow);
    t->outline = outline ? most(amount(s, o, "outlinethickness", 4), 1) : 0;
    t->blur = blur ? most(amount(s, o, "blursize", 6), 0.01) : 0;
    t->shadow = shadow ? most(amount(s, o, "dropshadowsize", 6), 0.01) : 0;
    if (shadow) {
        numbers(value(s, in(o, "dropshadowoffset")), off, 2);
        t->off[0] = off[0];
        t->off[1] = off[1];
    }
    numbers(value(s, in(o, "outlinecolor")), t->outline_color, 3);
    numbers(value(s, in(o, "dropshadowcolor")), t->shadow_color, 3);
    t->opacity = amount(s, o, "dropshadowopacity", 1);
    numbers(value(s, in(o, "backgroundcolor")), t->back_color, 3);
    t->back_brightness = (float)amount(s, o, "backgroundbrightness", 1);
    k = numbers(value(s, in(o, "padding")), v, 2);
    if (k == 1)
        v[1] = v[0];
    for (i = 0; i < 2; i++)
        t->pad[i] = most(0, least(v[i], 512));
    v[0] = v[1] = 0;
    numbers(value(s, in(o, "spacing")), v, 2);
    t->space[0] = v[0];
    t->space[1] = v[1];
    t->limit = (uint8_t)on(s, o, "limitwidth");
    t->dots = (uint8_t)on(s, o, "limituseellipsis");
    t->fill = (uint8_t)on(s, o, "blockalign");
    t->rows_on = (uint8_t)on(s, o, "limitrows");
    t->rows_said = (uint32_t)most(1, least(near_whole(amount(s, o, "maxrows", 1)), 1e6));
    rows_most(t);
    a = text_of(s, value(s, in(o, "horizontalalign")));
    t->left = a && text_is(a, "left");
    t->right = a && text_is(a, "right");
    a = text_of(s, value(s, in(o, "verticalalign")));
    t->top = a && text_is(a, "top");
    t->bottom = a && text_is(a, "bottom");
    tie(s, in(o, "pointsize"), V_NUM, 1, &t->points, &kPoints, NULL);
    tie(s, in(o, "maxwidth"), V_NUM, 1, &t->most, &kNone, NULL);
    t->prop = -1;
    if (type_of(user) == JS_STRING && !in(text, "script").v) {
        a = text_of(s, user);
        for (i = 0; a && i < s->props; i++)
            if (text_is(s->prop[i].name, a) && !s->prop[i].label)
                t->prop = (int32_t)i;
    }
    t->fixed = !s->new_texts && t->prop < 0 && !changeable(text) && !changeable(in(o, "pointsize")) && !changeable(in(o, "maxwidth"));
    text_value(s, t, value(s, text));
    t->changed = 1;
    t->pic = new_pic(s);
    if (!t->pic)
        return NULL;
    number_text(id, (int32_t)(n - s->node));
    text_join(name, sizeof name, "livewall_text_", id, "");
    t->pic->name = keep_text(s, name, strlen(name));
    t->pic->format = TEX_R8;
    t->pic->how = GFX_CLAMP;
    t->pic->u = t->pic->v = 1;
    t->pic->mips = 1;
    text_draw(s, l);
    if (!t->pic->tex) {
        cannot(s, "a text layer's picture", n->name);
        return NULL;
    }
    memset(r, 0, sizeof *r);
    r->shader = "font";
    r->tex[0] = t->pic->name;
    r->blend = BLEND_TRANSLUCENT;
    if (t->field) {
        recipe_option(r, "MSDF", 1);
        if (t->outline >= 1)
            recipe_option(r, "OUTLINE_ENABLED", 1);
        if (t->blur > 0)
            recipe_option(r, "BLUR_ENABLED", 1);
        if (t->shadow > 0 || t->off[0] * t->off[0] + t->off[1] * t->off[1] > 1.1920929e-7)
            recipe_option(r, "DROP_SHADOW_ENABLED", 1);
    }
    l->base = material(s, r);
    if (!l->base)
        return NULL; /* it is left out */
    if (on(s, o, "opaquebackground")) {
        memset(r, 0, sizeof *r);
        r->shader = "flat";
        r->blend = BLEND_TRANSLUCENT;
        t->back = material(s, r);
    }
    effects(s, n, l, r);
    return t;
}

const Material *text_back(const Text *t, float color[3], float *brightness, float inner[2])
{
    memcpy(color, t->back_color, sizeof t->back_color);
    *brightness = t->back_brightness;
    memcpy(inner, t->inner, sizeof t->inner);
    return t->back;
}

const float *text_vars(const Text *t) { return t->field ? t->vars[0] : NULL; }

void text_close(Text *t)
{
    if (!t)
        return;
    glyphs_forget(t);
    nat_free(t->glyph);
    nat_free(t->letter);
    nat_free(t->row);
}
