/* natshader.c - prepares every shader the scenes ask for (tools/native/shaderjobs.js) with src/native and hands it to
 * Direct3D's compiler. Uses the processor only. Built and run by tools/native/shaders.ps1.
 *   natshader <list.txt> <jobs folder> <base.pkg> [write=<folder>] [only=<scene id>] [nocompile]
 *             [info=<file>]   what each shader declares, to compare with the browser player (shaderinfo.js)
 *             [break=<n>]     n damaged copies of each shader's text instead; build with the address checker
 * Built with NAT_GLES and glsl.c it writes OpenGL ES's language (nocompile: Direct3D can't read that). */
#define _CRT_SECURE_NO_WARNINGS
#define COBJMACROS
#include "../../src/native/native.h"
#include <windows.h>
#include <d3dcompiler.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static size_t g_now, g_most;
void *nat_alloc(size_t n)
{
    size_t *p = calloc(1, n + 16);
    if (!p)
        return NULL;
    *p = n;
    if ((g_now += n) > g_most)
        g_most = g_now;
    return p + 2;
}
void nat_free(void *p)
{
    if (p) {
        g_now -= ((size_t *)p)[-2];
        free((size_t *)p - 2);
    }
}

static Bytes whole_file(const char *path)
{
    Bytes b = { 0 };
    FILE *f = fopen(path, "rb");
    long n;
    if (!f)
        return b;
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    rewind(f);
    b.p = malloc((size_t)n + 1);
    b.n = fread((void *)b.p, 1, (size_t)n, f);
    fclose(f);
    ((char *)b.p)[b.n] = 0;
    return b;
}

static Pkg g_base, g_scene;
static Bytes find(void *with, const char *name, size_t len)
{
    Bytes b = pkg_get(&g_scene, name, len);
    (void)with;
    return b.p ? b : pkg_get(&g_base, name, len);
}

static double ms(void)
{
    static LARGE_INTEGER f;
    LARGE_INTEGER n;
    if (!f.QuadPart)
        QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&n);
    return n.QuadPart * 1000.0 / f.QuadPart;
}

static uint32_t hash(const Str *s)
{
    uint32_t h = 2166136261u;
    size_t i;
    for (i = 0; i < s->n; i++)
        h = (h ^ (uint8_t)s->p[i]) * 16777619u;
    return h;
}

static uint32_t seed = 12345;
static uint32_t rnd(uint32_t n)
{
    seed ^= seed << 13;
    seed ^= seed >> 17;
    seed ^= seed << 5;
    return seed % (n ? n : 1);
}

/* A few pieces cut out, doubled, or replaced by signs that matter, in a buffer of exactly its size. */
static void damage(Str *s)
{
    static const char *const kBits[] = { "(", ")", "{", "}", "[", "]", "#", "##", ",", ";", "\n#if ", "\n#else\n", "\n#endif\n", "/*", "\"", "\\\n",
        "\n#define A A A\n", "\n#define B(x) B(x B(x))\n", "vec3(", "varying ", "uniform float x[99999999];", "mod(mod(", "\n#define", "\n#elif" };
    uint32_t k, times = 1 + rnd(5);
    char *p;
    for (k = 0; k < times && s->n > 8; k++) {
        size_t a = rnd((uint32_t)s->n), n = rnd(40), b = rnd((uint32_t)s->n);
        const char *w = kBits[rnd(sizeof kBits / sizeof *kBits)];
        if (rnd(3) == 0)
            s->n = a + 1;
        else if (rnd(2))
            memcpy(s->p + a, w, strlen(w) < s->n - a ? strlen(w) : s->n - a);
        else
            memmove(s->p + a, s->p + b, n < s->n - (a > b ? a : b) ? n : s->n - (a > b ? a : b));
    }
    p = nat_alloc(s->n);
    memcpy(p, s->p, s->n);
    nat_free(s->p);
    s->p = p;
    s->cap = s->n;
}

static uint32_t seen[20000];
static int seen_count;

int main(int argc, char **argv)
{
    static char line[1024], path[1024], job[8192];
    const char *write = NULL, *only = NULL, *info = NULL;
    int i, compile = 1, breaking = 0, jobs = 0, unread = 0, lit = 0, failed = 0, compiled = 0, scenes = 0, bad_scenes = 0;
    double prepare = 0, compiling = 0, slowest = 0;
    size_t bytes = 0;
    Bytes base = whole_file(argv[3]);
    FILE *list = fopen(argv[1], "r"), *about = NULL;
    for (i = 4; i < argc; i++) {
        if (!strncmp(argv[i], "write=", 6))
            write = argv[i] + 6;
        if (!strncmp(argv[i], "only=", 5))
            only = argv[i] + 5;
        if (!strncmp(argv[i], "info=", 5) && (info = argv[i] + 5))
            about = fopen(info, "wb");
        if (!strncmp(argv[i], "break=", 6))
            breaking = atoi(argv[i] + 6);
        if (!strcmp(argv[i], "nocompile"))
            compile = 0;
    }
    if (!list || !pkg_open(&g_base, base))
        return 2;
    while (fgets(line, sizeof line, list)) {
        char *id, *end;
        Bytes file;
        FILE *f;
        int bad_here = 0, n = -1; /* n: the line in the scene's list */
        line[strcspn(line, "\r\n")] = 0;
        file = whole_file(line);
        if (!(end = strrchr(line, '\\')))
            continue;
        *end = 0;
        id = strrchr(line, '\\') + 1;
        sprintf(path, "%s\\%s.txt", argv[2], id);
        if ((only && strcmp(only, id)) || !pkg_open(&g_scene, file) || !(f = fopen(path, "r"))) {
            pkg_close(&g_scene);
            free((void *)file.p);
            continue;
        }
        scenes++;
        while (fgets(job, sizeof job, f)) {
            char *name = job, *o = strchr(job, '|'), *k;
            Str defines = { 0 }, missing = { 0 };
            ShaderFile sf;
            Shader s;
            double t;
            int half;
            n++;
            if (!o)
                continue;
            *o++ = 0;
            if (!strncmp(name, "livewall-", 9)) /* the player's own, written in GLSL outside the shader files */
                continue;
            o[strcspn(o, "|\r\n")] = 0;
            for (k = strtok(o, ","); k; k = strtok(NULL, ",")) {
                char *v = strchr(k, '=');
                *v++ = 0;
                str_z(&defines, "#define ");
                str_z(&defines, k);
                str_z(&defines, " ");
                str_z(&defines, v);
                str_z(&defines, "\n");
            }
            if (!defines.p)
                str_z(&defines, "\n");
            jobs++;
            t = ms();
            if (!shader_open(&sf, name, find, NULL, &missing)) {
                printf("%s %s: no text (%s)\n", id, name, missing.p ? missing.p : "");
                unread++;
                bad_here = 1;
            } else if (breaking) {
                for (i = 0; i < breaking; i++) {
                    shader_close(&sf);
                    if (!shader_open(&sf, name, find, NULL, NULL))
                        break;
                    damage(&sf.vs);
                    damage(&sf.fs);
                    compiled++;
                    if (!shader_make(&s, &sf, defines.p))
                        failed++;
                    shader_free(&s);
                }
                shader_close(&sf);
            } else if (!shader_make(&s, &sf, defines.p)) {
#ifdef NAT_GLES
                printf("%s %s: couldn't be prepared: %s\n", id, name, s.why.p ? s.why.p : "");
                shader_free(&s);
#else
                printf("%s %s: couldn't be prepared\n", id, name);
#endif
                shader_close(&sf);
                unread++;
                bad_here = 1;
            } else {
                prepare += ms() - t;
                if (about) {
                    uint32_t q;
                    fprintf(about, "%s %s", id, name);
                    for (q = 0; q < sf.option_count; q++)
                        fprintf(about, " %.*s=%d", (int)sf.options[q].name.n, sf.options[q].name.p, sf.options[q].value);
                    for (q = 0; q < sf.setting_count; q++) {
                        Str a = { 0 };
                        str_add(&a, (const char *)sf.settings[q].about.p, sf.settings[q].about.n);
                        fprintf(about, " %.*s:%u", (int)sf.settings[q].name.n, sf.settings[q].name.p, a.n ? hash(&a) : 0);
                        str_free(&a);
                    }
                    fprintf(about, "\n");
                }
                if (missing.p)
                    printf("%s %s: missing %s", id, name, missing.p);
                for (half = 0; half < 2; half++) {
                    ShaderHalf *h = half ? &s.fs : &s.vs;
                    uint32_t x = hash(&h->hlsl) + (uint32_t)half;
                    ID3DBlob *code = NULL, *errors = NULL;
                    if (write) {
                        FILE *w;
                        sprintf(path, "%s\\%s_%d.%s", write, id, n, half ? "ps" : "vs");
                        if ((w = fopen(path, "wb"))) {
                            fprintf(w, "// %s\n%s\n", name, defines.p);
                            fwrite(h->hlsl.p, 1, h->hlsl.n, w);
                            fclose(w);
                        }
                    }
                    if (s.needs_light) {
                        lit += half;
                        continue;
                    }
                    for (i = 0; i < seen_count && seen[i] != x; i++)
                        ;
                    if (!compile || i < seen_count)
                        continue;
                    seen[seen_count++] = x;
                    t = ms();
                    if (FAILED(D3DCompile(h->hlsl.p, h->hlsl.n, NULL, NULL, NULL, "wl_entry", half ? "ps_5_0" : "vs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors))) {
                        char *text = errors ? (char *)ID3D10Blob_GetBufferPointer(errors) : "?", *e = strstr(text, "error");
                        failed++;
                        bad_here = 1;
                        printf("%s line %d %s %s: %.*s\n", id, n, name, half ? "pixel" : "vertex", (int)strcspn(e ? e - (e - text > 30 ? 12 : 0) : text, "\n"), e ? e - (e - text > 30 ? 12 : 0) : text);
                    } else {
                        bytes += ID3D10Blob_GetBufferSize(code);
                    }
                    compiled++;
                    t = ms() - t;
                    compiling += t;
                    if (t > slowest)
                        slowest = t;
                    if (code)
                        ID3D10Blob_Release(code);
                    if (errors)
                        ID3D10Blob_Release(errors);
                }
                shader_free(&s);
                shader_close(&sf);
            }
            str_free(&defines);
            str_free(&missing);
        }
        fclose(f);
        bad_scenes += bad_here;
        pkg_close(&g_scene);
        free((void *)file.p);
    }
    if (breaking) {
        printf("%d damaged shaders read, %d refused, nothing went outside its buffer; left over %zu bytes\n", compiled, failed, g_now - g_base.count * sizeof(PkgFile));
        return 0;
    }
    if (about)
        fclose(about);
    printf("%d scenes, %d shader and option pairs: %d not readable, %d want lights; %d different halves compiled, %d failed, in %d scenes\n",
           scenes, jobs, unread, lit, compiled, failed, bad_scenes);
    printf("prepared in %.0f ms (%.2f each), compiled in %.0f ms (slowest %.0f), %zu KB; left over %zu bytes, at most %zu KB\n", prepare, prepare / (jobs ? jobs : 1),
           compiling, slowest, bytes / 1024, g_now - (g_base.count ? g_base.count * sizeof(PkgFile) : 0), g_most / 1024);
    return failed || unread;
}
