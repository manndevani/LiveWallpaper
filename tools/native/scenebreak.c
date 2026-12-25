/* scenebreak.c - opens and plays scenes with the C scene player (src/native) without a graphics card: gfx.h is done
 * here by a stand-in that draws nothing but checks what it is asked. First the scene as it is, then damaged copies of
 * it, each made from its own number so a crash can be repeated. Built with the address checker by scenes.ps1; also
 * runs on Linux:
 *   gcc -g -fsanitize=address,undefined tools/native/scenebreak.c src/native/{pkg,json,tex,prep,shader,maths,values,anim,base,material,layers,scene}.c
 *   scenebreak <base.pkg> <base_random.bin> <seconds for each scene> <first number> <scene package> ... */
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
struct GfxProg { uint32_t size[2]; };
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
GfxProg *gfx_program(Gfx *g, const Shader *s, Str *why)
{
    GfxProg *p = calloc(1, sizeof *p);
    (void)g;
    (void)why;
    p->size[0] = s->vs.const_size;
    p->size[1] = s->fs.const_size;
    g_tex++;
    return p;
}
void gfx_program_free(GfxProg *p) { if (p) { g_tex--; free(p); } }
void gfx_kept(Gfx *g, Bytes f) { (void)g; (void)f; }
int gfx_keep(Gfx *g, Str *f) { (void)g; (void)f; return 0; }
void gfx_draw(Gfx *g, const GfxDraw *d)
{
    volatile uint8_t sum = 0;
    int i;
    (void)g;
    g_draws++;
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
static Bytes find(void *with, const char *name, size_t len)
{
    Bytes b;
    (void)with;
    if (len == 12 && !memcmp(name, "project.json", 12)) {
        b.p = (const uint8_t *)g_project;
        b.n = strlen(g_project);
        return b;
    }
    b = pkg_get(&g_scene, name, len);
    return b.p ? b : pkg_get(&g_base, name, len);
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
    printf(g_wrong ? "%ld WRONG\n" : "all right\n", g_wrong);
    return g_wrong != 0;
}
