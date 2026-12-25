/* scenebreak.c - opens and plays scenes with the C scene player (src/native) without a graphics card: gfx.h is done
 * here by a stand-in that draws nothing but checks what it is asked. First the scene as it is, then damaged copies of
 * it, each made from its own number so a crash can be repeated. Built with the address checker by scenes.ps1; also
 * runs on Linux:
 *   gcc -g -fsanitize=address,undefined tools/native/scenebreak.c src/native/{pkg,json,tex,prep,shader,maths,values,anim,base,material,particles,layers,scene}.c
 *   scenebreak <base.pkg> <base_random.bin> <seconds for each scene> <first number> <scene package> ...
 *   scenebreak <base.pkg> <base_random.bin> parts <seconds> <scene package> <out> [skip]   every particle, for particles.js here */
#define _CRT_SECURE_NO_WARNINGS
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "../../src/native/scene.h"

static long g_blocks, g_tex, g_draws, g_wrong;
void *nat_alloc(size_t n) { g_blocks++; return calloc(1, n ? n : 1); }
void nat_free(void *p) { if (p) g_blocks--; free(p); }

struct Gfx { int none; };
struct GfxTex { uint32_t w, h; int format, how, alive; };
struct GfxProg { uint32_t size[2]; int corners; };
static struct Gfx g_gfx;

static void wrong(const char *what) { if (g_wrong++ < 20) printf("  WRONG: %s\n", what); }

GfxTex *gfx_texture(Gfx *g, uint32_t w, uint32_t h, int format, const uint8_t *const *mips, uint32_t count, int how)
{
    GfxTex *t;
    uint32_t i;
    volatile uint8_t sum = 0;
    (void)g;
    if (!w || !h || w > 16384 || h > 16384)
        return NULL;
    for (i = 0; mips && i < count; i++) { /* the whole level must be there to read */
        uint32_t x = w >> i ? w >> i : 1, y = h >> i ? h >> i : 1;
        size_t n = format == TEX_RGBA8 ? (size_t)x * y * 4 : format == TEX_RG8 ? (size_t)x * y * 2 : format == TEX_R8 ? (size_t)x * y
                                       : (size_t)((x + 3) / 4) * ((y + 3) / 4) * (format == TEX_DXT1 ? 8 : 16);
        if (mips[i])
            sum = (uint8_t)(sum + mips[i][0] + mips[i][n - 1]);
    }
    t = calloc(1, sizeof *t);
    t->w = w;
    t->h = h;
    t->format = format;
    t->how = how;
    t->alive = 1;
    g_tex++;
    return t;
}
void gfx_free(GfxTex *t) { if (t) { g_tex--; free(t); } }
void gfx_make_mips(Gfx *g, GfxTex *t) { (void)g; if (!(t->how & GFX_MAKE_MIPS)) wrong("smaller copies of a picture without them"); }
void gfx_clear(Gfx *g, GfxTex *t, const float *c) { (void)g; (void)c; if (!(t->how & GFX_TARGET)) wrong("clearing a picture from a file"); }
void gfx_copy(Gfx *g, GfxTex *to, GfxTex *from)
{
    (void)g;
    if (to == from || to->w != from->w || to->h != from->h || to->format != from->format)
        wrong("copying between unlike pictures");
}
uint8_t *gfx_decode(Gfx *g, Bytes f, uint32_t *w, uint32_t *h) { (void)g; (void)f; *w = 8; *h = 4; return nat_alloc(8 * 4 * 4); }
GfxProg *gfx_program(Gfx *g, const Shader *s, int corners, Str *why)
{
    GfxProg *p = calloc(1, sizeof *p);
    (void)g;
    (void)why;
    p->size[0] = s->vs.const_size;
    p->size[1] = s->fs.const_size;
    p->corners = corners;
    g_tex++;
    return p;
}
void gfx_program_free(GfxProg *p) { if (p) { g_tex--; free(p); } }
void gfx_kept(Gfx *g, Bytes f) { (void)g; (void)f; }
int gfx_keep(Gfx *g, Str *f) { (void)g; (void)f; return 0; }
static float *g_corners;
static uint32_t g_pieces;
static int g_kind;
float *gfx_corners(Gfx *g, int corners, uint32_t pieces) /* exactly as long as asked for, so writing past it is seen */
{
    (void)g;
    if (!pieces || pieces > GFX_PIECES)
        wrong("too many corners at once");
    free(g_corners);
    g_pieces = pieces;
    g_kind = corners;
    return g_corners = malloc((size_t)pieces * 4 * (corners == GFX_ROPE ? GFX_ROPE_FLOATS : GFX_SPRITE_FLOATS) * 4);
}
int gfx_read(Gfx *g, GfxTex *t, uint8_t *rgba) { (void)g; memset(rgba, 200, (size_t)t->w * t->h * 4); return 1; }

void gfx_draw(Gfx *g, const GfxDraw *d)
{
    volatile uint8_t sum = 0;
    int i;
    (void)g;
    g_draws++;
    if (d->prog->corners != GFX_QUAD && (d->pieces != g_pieces || d->prog->corners != g_kind))
        wrong("particles drawn without their corners");
    if (!(d->to->how & GFX_TARGET))
        wrong("drawing into a picture from a file");
    for (i = 0; i < GFX_UNITS; i++) {
        if (d->tex[i] && !d->tex[i]->alive)
            wrong("a freed picture");
        if (d->tex[i] == d->to)
            wrong("a drawing that reads what it draws into");
    }
    for (i = 0; i < 2; i++)
        if (d->prog->size[i])
            sum = (uint8_t)(sum + d->values[i][0] + d->values[i][d->prog->size[i] - 1]);
}

static Bytes read_file(const char *path)
{
    Bytes b = { 0 };
    FILE *f = fopen(path, "rb");
    uint8_t *p;
    long n;
    if (!f)
        return b;
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    p = malloc(n > 0 ? (size_t)n : 1);
    b.n = fread(p, 1, (size_t)n, f);
    b.p = p;
    fclose(f);
    return b;
}

static Pkg g_scene, g_base;
static const char *g_main;
static char g_project[300];
static Bytes g_whole; /* the scene's own project.json, when it isn't made up */
static Bytes find(void *with, const char *name, size_t len)
{
    Bytes b;
    (void)with;
    if (len == 12 && !memcmp(name, "project.json", 12)) {
        if (g_whole.p)
            return g_whole;
        b.p = (const uint8_t *)g_project;
        b.n = strlen(g_project);
        return b;
    }
    b = pkg_get(&g_scene, name, len);
    return b.p ? b : pkg_get(&g_base, name, len);
}

/* Plays a scene and writes, for each frame, where each particle layer and the mouse are; and for some frames every
   particle of it: "F" time; "L" id, 16 + 2 numbers; "P" system, count, 21 numbers each; "E" at the end. */
static void parts(Bytes random, Bytes pkg, double seconds, const char *out, double jump) /* jump: seconds skipped after frame 30 */
{
    SceneHost h = { 0 };
    FILE *f = fopen(out, "wb");
    GfxTex *to = gfx_texture(&g_gfx, 1280, 720, TEX_RGBA8, NULL, 0, GFX_TARGET);
    Scene *s;
    double t = 0, v[21];
    clock_t spent = 0, start;
    uint32_t i, k, frame = 0, n, most = 0;
    int left;
    if (!f || !pkg_open(&g_scene, pkg))
        return;
    h.find = find;
    h.random = random;
    h.gfx = &g_gfx;
    s = scene_open(&h);
    for (left = s != NULL; left; frame++) {
        start = clock();
        scene_pointer(s, 0.2f + (float)(frame % 60) / 100, 0.7f);
        scene_frame(s, t, frame ? 1 / 30.0 : 0, to, 1280, 720);
        spent += clock() - start;
        left = t + 1 / 30.0 <= seconds + 1e-6;
        fputc('F', f);
        fwrite(&t, 8, 1, f);
        for (i = 0, n = 0; i < s->nodes; i++) {
            const Node *p = &s->node[i];
            if (!p->parts || !p->shown)
                continue;
            fputc('L', f);
            v[0] = p->id;
            v[1] = s->mouse[0];
            v[2] = s->mouse[1];
            fwrite(v, 8, 3, f);
            fwrite(p->m, 4, 16, f);
            for (k = 0; parts_look(p->parts, k, 0, v) >= 0; k++) {
                uint32_t c = 0;
                while (parts_look(p->parts, k, c, v) > 0)
                    c++;
                n += c;
                if (frame && frame != 30 && left)
                    continue;
                fputc('P', f);
                fwrite(&k, 4, 1, f);
                fwrite(&c, 4, 1, f);
                for (c = 0; parts_look(p->parts, k, c, v) > 0; c++)
                    fwrite(v, 8, 21, f);
            }
        }
        most = n > most ? n : most;
        t += 1 / 30.0;
        if (frame == 30) {
            t += jump;
            seconds += jump;
        }
    }
    fputc('E', f);
    fclose(f);
    printf("%u particles at most, %.2f ms a frame\n", most, spent * 1000.0 / CLOCKS_PER_SEC / (frame ? frame : 1));
    if (s)
        printf("%s", scene_cannot(s));
    scene_close(s);
    gfx_free(to);
}

static uint32_t g_seed;
static uint32_t rnd(uint32_t n)
{
    g_seed = g_seed * 1664525u + 1013904223u;
    return n ? (g_seed >> 8) % n : 0;
}

static void damage(uint8_t *p, size_t n, size_t body)
{
    static const char kSwap[] = "0123456789-.eE\"[]{},: \\ntfaul";
    uint32_t k = 1 + rnd(12);
    size_t i, start, end;
    while (k--) {
        /* mostly in text (json), where the meaning is; else anywhere */
        for (i = 0, start = 0; i < 200; i++) {
            start = body + rnd((uint32_t)(n - body));
            if (rnd(8) == 0 || (p[start] >= ' ' && p[start] < 127 && start + 40 < n && p[start + 9] >= 9 && p[start + 9] < 127 && p[start + 25] >= 9 && p[start + 25] < 127 && p[start + 39] >= 9 && p[start + 39] < 127))
                break;
        }
        switch (rnd(4)) {
        case 0: p[start] = (uint8_t)rnd(256); break;
        case 1: p[start] = (uint8_t)kSwap[rnd(sizeof kSwap - 1)]; break;
        case 2: /* a number made longer or a word broken */
            for (end = start + 1 + rnd(12); start < end && start < n; start++)
                if (p[start] >= '0' && p[start] <= '9')
                    p[start] = (uint8_t)('0' + rnd(10));
            break;
        default: p[rnd((uint32_t)(n < 4096 ? n : 4096))] ^= (uint8_t)(1 << rnd(8)); /* the package's own table */
        }
    }
}

static void play(Bytes random, const char *path, Bytes pkg)
{
    static const char kSet[] = "{\"schemecolor\":\"1 0 0\",\"hdr\":false,\"bloom\":true,\"language\":\"2\",\"clocklocation\":3}";
    SceneHost h = { 0 };
    Scene *s;
    GfxTex *out[2];
    Bytes set;
    int i;
    char kSettings[] = "{\"hdr\":true,\"language\":1}";
    (void)path;
    if (!pkg_open(&g_scene, pkg))
        return;
    h.find = find;
    h.random = random;
    h.gfx = &g_gfx;
    h.settings = kSettings;
    h.ultra = rnd(2);
    s = scene_open(&h);
    if (s) {
        out[0] = gfx_texture(&g_gfx, 640, 360, TEX_RGBA8, NULL, 0, GFX_TARGET);
        out[1] = gfx_texture(&g_gfx, 300, 500, TEX_RGBA8, NULL, 0, GFX_TARGET);
        set.p = (const uint8_t *)kSet;
        set.n = sizeof kSet - 1;
        for (i = 0; i < 14; i++) {
            int o = i >= 11;
            scene_pointer(s, (float)i / 14, 0.3f);
            if (i == 8)
                scene_set(s, set);
            scene_frame(s, i / 30.0 + (i == 13 ? 1e6 : 0), 1 / 30.0, out[o], out[o]->w, out[o]->h);
        }
        (void)scene_cannot(s);
        gfx_free(out[0]);
        gfx_free(out[1]);
    }
    scene_close(s);
    pkg_close(&g_scene);
}

int main(int argc, char **argv)
{
    Bytes base, random;
    int a;
    if (argc < 6)
        return 2;
    base = read_file(argv[1]);
    random = read_file(argv[2]);
    if (!pkg_open(&g_base, base))
        return 2;
    if (!strcmp(argv[3], "parts")) {
        char path[600];
        char *slash;
        Bytes pkg = read_file(argv[5]);
        snprintf(path, sizeof path, "%s", argv[5]);
        slash = strrchr(path, '/');
        snprintf(slash ? slash + 1 : path, 20, "project.json");
        g_whole = read_file(path);
        parts(random, pkg, atof(argv[4]), argv[6], argc > 7 ? atof(argv[7]) : 0);
        pkg_close(&g_scene);
        pkg_close(&g_base);
        free((void *)pkg.p);
        free((void *)base.p);
        free((void *)random.p);
        free((void *)g_whole.p);
        free(g_corners);
        return g_wrong != 0;
    }
    for (a = 5; a < argc; a++) {
        Bytes pkg = read_file(argv[a]), copy;
        uint32_t k, n = (uint32_t)atoi(argv[4]);
        long blocks;
        size_t body = 0;
        clock_t start = clock();
        const char *slash = strrchr(argv[a], '/');
        char *dot;
        if (!pkg.p)
            continue;
        if (!slash || strrchr(argv[a], '\\') > slash)
            slash = strrchr(argv[a], '\\');
        g_main = slash ? slash + 1 : argv[a];
        snprintf(g_project, sizeof g_project, "{\"file\":\"%s", g_main);
        dot = strrchr(g_project, '.');
        if (dot)
            strcpy(dot, ".json\",\"general\":{\"properties\":{\"hdr\":{\"type\":\"bool\",\"value\":true}}}}");
        blocks = g_blocks;
        g_draws = 0;
        g_seed = 1;
        play(random, argv[a], pkg);
        if (g_blocks != blocks || g_tex)
            wrong("something was not freed");
        printf("%s: %ld drawings", argv[a], g_draws);
        fflush(stdout);
        for (k = n; (clock() - start) / (double)CLOCKS_PER_SEC < atof(argv[3]); k++) {
            uint8_t *p = malloc(pkg.n); /* its own block, so that reading past its end is seen */
            memcpy(p, pkg.p, pkg.n);
            g_seed = k * 7919 + 13;
            copy.p = p;
            copy.n = rnd(10) ? pkg.n : rnd((uint32_t)pkg.n);
            if (copy.n > 5000)
                damage(p, copy.n, body);
            if (getenv("SAY")) {
                printf(" %u", k);
                fflush(stdout);
            }
            blocks = g_blocks;
            play(random, argv[a], copy);
            if (g_blocks != blocks || g_tex) {
                printf(" number %u", k);
                wrong("something was not freed");
                g_tex = 0;
            }
            free(p);
        }
        printf(", damaged copies %u to %u survived\n", n, k - 1);
        free((void *)pkg.p);
    }
    pkg_close(&g_base);
    free((void *)base.p);
    free((void *)random.p);
    free(g_corners);
    printf(g_wrong ? "%ld WRONG\n" : "all right\n", g_wrong);
    return g_wrong != 0;
}
