/* natscene_gles.c - natscene.c for Linux: draws one scene with the C scene player (src/native) and OpenGL ES into a
 * picture (BMP), or measures it. Built by hand (all of src/native but gfx_d3d11.c):
 *   gcc -O2 -DNAT_GLES tools/native/natscene_gles.c src/native/{...}.c -lEGL -lGLESv2 -lm
 *   natscene_gles <scene folder> <base.pkg> <base_random.bin> <out.bmp or -> <width> <height> <seconds> [name=value ...]
 *     shaders=<file>  compiled shaders kept between runs     settings=<file>  the scene's settings, {"name": value}
 *     change=<file>   settings changed after loading          ptr=<x>,<y>      the mouse, as a part of the screen
 *     ultra=1         HDR scenes in floating point            live=<seconds>   then plays on at 30 a second and measures
 * As natscene: the scene is played from 0 to the time asked for in steps of 1/30 second. */
#define _GNU_SOURCE
#define GL_GLEXT_PROTOTYPES
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include "../../src/native/scene.h"

void *nat_alloc(size_t n) { return calloc(1, n ? n : 1); }
void nat_free(void *p) { free(p); }

static Bytes map_file(const char *path)
{
    Bytes b = { 0 };
    struct stat st;
    int f = open(path, O_RDONLY | O_CLOEXEC);
    if (f < 0)
        return b;
    if (!fstat(f, &st) && st.st_size > 0) {
        void *p = mmap(NULL, (size_t)st.st_size, PROT_READ, MAP_PRIVATE, f, 0);
        if (p != MAP_FAILED) {
            b.p = p;
            b.n = (size_t)st.st_size;
        }
    }
    close(f);
    return b;
}

static Pkg g_scene, g_base;
static Bytes g_project;
static Bytes g_before;
static const char *g_fonts = "/mnt/c/Windows/Fonts";
static Bytes find(void *with, const char *name, size_t len)
{
    Bytes b;
    (void)with;
    if (len == 12 && !memcmp(name, "project.json", 12))
        return g_project;
    if (len > 9 && !memcmp(name, "livewall/", 9)) { /* livewall's own; for tests with something in front (before=) */
        b = pkg_get(&g_base, name, len);
        if (len == 19 && !memcmp(name, "livewall/scripts.js", 19) && g_before.p && b.p) {
            char *z = calloc(1, g_before.n + b.n + 1);
            memcpy(z, g_before.p, g_before.n);
            memcpy(z + g_before.n, b.p, b.n);
            b.p = (const uint8_t *)z;
            b.n += g_before.n;
        }
        return b;
    }
    b = pkg_get(&g_scene, name, len);
    return b.p ? b : pkg_get(&g_base, name, len);
}

static Bytes font(void *with, const char *name, size_t len) /* Windows' own, from fonts=<folder> */
{
    char path[600];
    (void)with;
    snprintf(path, sizeof path, "%s/%.*s", g_fonts, (int)len, name);
    return map_file(path);
}

static double clock_ms(clockid_t id)
{
    struct timespec t;
    clock_gettime(id, &t);
    return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

static double own_mb(const char *what)
{
    char line[200];
    double kb = 0;
    FILE *f = fopen("/proc/self/smaps_rollup", "r");
    while (f && fgets(line, sizeof line, f))
        if (!strncmp(line, what, strlen(what)))
            kb += atof(line + strlen(what));
    if (f)
        fclose(f);
    return kb / 1024;
}

static void save(const uint8_t *px, const char *path, uint32_t w, uint32_t h) /* a BMP: 24 bits, from the bottom up */
{
    uint32_t row = (w * 3 + 3) & ~3u, x, y, head[13] = { 0, 0, 54, 40, w, h, 1 | 24 << 16, 0, row * h };
    uint8_t *line = calloc(1, row);
    FILE *f = fopen(path, "wb");
    if (!f || !line)
        exit(4);
    head[0] = 54 + row * h;
    fwrite("BM", 1, 2, f);
    fwrite(head, 4, 13, f);
    for (y = h; y--;) {
        for (x = 0; x < w; x++) {
            const uint8_t *p = px + ((size_t)y * w + x) * 4;
            line[x * 3] = p[2];
            line[x * 3 + 1] = p[1];
            line[x * 3 + 2] = p[0];
        }
        fwrite(line, 1, row, f);
    }
    fclose(f);
    free(line);
}

static const char *option(int argc, char **argv, const char *name)
{
    int i;
    size_t n = strlen(name);
    for (i = 8; i < argc; i++)
        if (!strncmp(argv[i], name, n) && argv[i][n] == '=')
            return argv[i] + n + 1;
    return NULL;
}

static int gl_open(void)
{
    static const EGLint kWant[] = { EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_NONE };
    static const EGLint kEs3[] = { EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE };
    EGLDisplay d = eglGetPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, NULL);
    EGLConfig c;
    EGLint n = 0;
    return eglInitialize(d, NULL, NULL) && eglBindAPI(EGL_OPENGL_ES_API) && eglChooseConfig(d, kWant, &c, 1, &n) && n &&
           eglMakeCurrent(d, EGL_NO_SURFACE, EGL_NO_SURFACE, eglCreateContext(d, c, EGL_NO_CONTEXT, kEs3));
}

int main(int argc, char **argv)
{
    SceneHost host = { 0 };
    Scene *s;
    char path[600], main_file[200] = "scene.json";
    const char *o, *said;
    Bytes pkg, base, kept = { 0 };
    Js project = { 0 };
    uint32_t w, h, frames = 0;
    double hold = 0.1, click = -1;
    double end, t = 0, start, loaded, played;
    GfxTex *out;
    GLenum bad;
    if (argc < 8)
        return 2;
    w = (uint32_t)atoi(argv[5]);
    h = (uint32_t)atoi(argv[6]);
    end = atof(argv[7]);
    if (!gl_open()) {
        printf("no OpenGL ES 3\n");
        return 3;
    }
    snprintf(path, sizeof path, "%s/project.json", argv[1]);
    g_project = map_file(path);
    if (js_open(&project, g_project))
        js_str(&project, js_get(&project, 1, "file"), main_file, sizeof main_file);
    js_close(&project);
    if (strrchr(main_file, '.'))
        *strrchr(main_file, '.') = 0;
    snprintf(path, sizeof path, "%s/%s.pkg", argv[1], main_file);
    pkg = map_file(path);
    base = map_file(argv[2]);
    if (!pkg_open(&g_scene, pkg) || !pkg_open(&g_base, base)) {
        printf("no package\n");
        return 2;
    }
    start = clock_ms(CLOCK_MONOTONIC);
    host.find = find;
    host.font = font;
    host.w = w;
    host.h = h;
    if (option(argc, argv, "day"))
        host.day = atof(option(argc, argv, "day"));
    if (option(argc, argv, "before"))
        g_before = map_file(option(argc, argv, "before"));
    if (option(argc, argv, "fonts"))
        g_fonts = option(argc, argv, "fonts");
    host.random = map_file(argv[3]);
    host.gfx = gfx_open_gles();
    o = option(argc, argv, "settings");
    if (o) {
        Bytes b = map_file(o);
        char *z = calloc(1, b.n + 1);
        if (b.p)
            memcpy(z, b.p, b.n);
        host.settings = z;
    }
    o = option(argc, argv, "ultra");
    host.ultra = o && *o == '1';
    o = option(argc, argv, "shaders");
    if (o)
        kept = map_file(o);
    if (host.gfx)
        gfx_kept(host.gfx, kept);
    s = host.gfx ? scene_open(&host) : NULL;
    if (!s) {
        printf("no scene\n");
        return 2;
    }
    {
        Str k = { 0 };
        int fresh = gfx_keep(host.gfx, &k);
        if (kept.p)
            munmap((void *)kept.p, kept.n);
        if (o && fresh) {
            FILE *f = fopen(o, "wb");
            if (f) {
                fwrite(k.p, 1, k.n, f);
                fclose(f);
            }
        }
        str_free(&k);
    }
    loaded = clock_ms(CLOCK_MONOTONIC) - start;
    if (option(argc, argv, "day"))
        scene_clock(s, host.day);
    for (said = scene_cannot(s); *said; said = strchr(said, '\n') + 1)
        printf("  can't: %.*s\n", (int)(strchr(said, '\n') - said), said);
    if (option(argc, argv, "ptr")) {
        float x = 0.5f, y = 0.5f;
        sscanf(option(argc, argv, "ptr"), "%f,%f", &x, &y);
        scene_pointer(s, x, y);
    }
    o = option(argc, argv, "click");
    if (o)
        click = atof(o);
    if (option(argc, argv, "hold"))
        hold = atof(option(argc, argv, "hold"));
    o = option(argc, argv, "change");
    if (o)
        printf("  settings changed: %d\n", scene_set(s, map_file(o)));
    if (scene_keeps_files(s) != KEEP_ALL) {
        pkg_close(&g_scene);
        pkg_close(&g_base);
        munmap((void *)base.p, base.n);
    }
    if (!scene_keeps_files(s))
        munmap((void *)pkg.p, pkg.n);
    out = gfx_texture(host.gfx, w, h, TEX_RGBA8, NULL, 0, GFX_TARGET);
    start = clock_ms(CLOCK_MONOTONIC);
    while (t + 1 / 30.0 <= end + 1e-6) {
        t += 1 / 30.0;
        if (click >= 0) /* down for a tenth of a second, or for hold= seconds */
            scene_button(s, t >= click && t < click + hold);
        scene_videos(s, t + 1 / 30.0 <= end + 1e-6 ? VIDEOS_WAIT : VIDEOS_EXACT);
        scene_frame(s, t, 1 / 30.0, out, w, h);
        if (++frames % 8 == 0)
            glFinish(), gfx_rest(host.gfx);
    }
    if (argv[4][0] != '-') {
        uint8_t *px = malloc((size_t)w * h * 4);
        if (px && gfx_read(host.gfx, out, px))
            save(px, argv[4], w, h);
        free(px);
    }
    glFinish();
    played = clock_ms(CLOCK_MONOTONIC) - start;
    said = scene_notes(s);
    if (*said)
        printf("  its scripts say: %s\n", said);
    if (s->scripts)
        printf("  scripts hold %.1f MB\n", scripts_memory(s) / 1048576.0);
    o = option(argc, argv, "live");
    if (o) {
        double until = atof(o) * 1000, from = clock_ms(CLOCK_MONOTONIC), c0 = clock_ms(CLOCK_PROCESS_CPUTIME_ID), left;
        uint32_t n = 0;
        while (clock_ms(CLOCK_MONOTONIC) - from < until) {
            t += 1 / 30.0;
            scene_frame(s, t, 1 / 30.0, out, w, h);
            glFinish(), gfx_rest(host.gfx);
            n++;
            left = n * 1000 / 30.0 - (clock_ms(CLOCK_MONOTONIC) - from);
            if (left > 0)
                usleep((useconds_t)(left * 1000));
        }
        printf("  %u frames: processor %.1f ms a second\n", n, (clock_ms(CLOCK_PROCESS_CPUTIME_ID) - c0) * 1000 / (clock_ms(CLOCK_MONOTONIC) - from));
    }
    while ((bad = glGetError()) != GL_NO_ERROR)
        printf("  OpenGL ES error %x\n", bad);
    printf("  %s: loaded in %.0f ms, %u frames in %.0f ms, own memory %.1f MB, %u drawings a frame noted, %u links\n", (const char *)glGetString(GL_RENDERER),
           loaded, frames, played, own_mb("Private_Dirty:"), s->notes, s->links);
    gfx_drop(out);
    scene_close(s);
    gfx_close(host.gfx);
    return 0;
}
