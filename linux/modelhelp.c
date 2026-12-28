/* modelhelp.c - livewall-model, which draws 3D models: src/src_model.c with what it needs of Windows' livewall around it
 * (gfx.h, model.h, room.h), here on OpenGL ES (d3d.h).
 *
 * So far it only makes pictures, to compare with Windows (docs/STAGE.md, "On Linux"):
 *     livewall-model -snapshot <model.glb> <out.png> [width] [height] [seconds] [move=still,turn=30,...] [look, 0..4] [frames]
 * With more than one frame it draws those before it too, 30 a second, and says how long they took. After that, "pieces"
 * draws a scene a little at a time, as on the desktop, and "early" shows it while it is still grainy, as on the lock screen.
 * livewall doesn't start it yet. */
#include "../src/config.h"
#include "../src/model.h"
#include "../src/room.h"
#include "../src/scenepack.h"
#include "../src/source.h"
#include "helper.h"
#include <GLES3/gl3.h>
#include <fcntl.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <wctype.h>
#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_OUTLINE_H
#include "ps_blit.h"
#include "vs_full.h"

bool png_write(const char *path, const uint8_t *rgba, int w, int h);

Gfx gfx;
float source_dim, source_speed = 1;
UINT source_look, source_breath;

/* ---- what common.h has on Windows ------------------------------------------------ */

void *nat_alloc(size_t n) { return calloc(1, n ? n : 1); }
void nat_free(void *p) { free(p); }

void str_copy(WCHAR *d, const WCHAR *s, int cap)
{
    int i = 0;
    for (; i + 1 < cap && s[i]; i++)
        d[i] = s[i];
    if (cap > 0)
        d[i] = 0;
}
void str_cat(WCHAR *d, const WCHAR *s, int cap)
{
    int n = (int)wcslen(d);
    if (n < cap)
        str_copy(d + n, s, cap - n);
}
BOOL str_ieq(const WCHAR *a, const WCHAR *b) { return !wcscasecmp(a, b); }
const WCHAR *path_file(const WCHAR *p)
{
    const WCHAR *slash = wcsrchr(p, '/');
    return slash ? slash + 1 : p;
}
BOOL QueryPerformanceCounter(LARGE_INTEGER *o)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    o->QuadPart = (LONGLONG)t.tv_sec * 1000000 + t.tv_nsec / 1000;
    return TRUE;
}
BOOL QueryPerformanceFrequency(LARGE_INTEGER *o) { return o->QuadPart = 1000000, TRUE; }
DWORD GetTickCount(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (DWORD)(t.tv_sec * 1000 + t.tv_nsec / 1000000);
}

void lw_log(const char *fmt, ...)
{
    va_list a;
    va_start(a, fmt);
    vfprintf(stderr, fmt, a);
    va_end(a);
    fputc('\n', stderr);
}
void log_line(const WCHAR *fmt, ...)
{
    WCHAR f[256], line[1024];
    char out[sizeof line];
    size_t n = 0;
    va_list a;
    for (; *fmt && n + 3 < sizeof f / sizeof *f; fmt++) { /* %s is a wide string on Windows */
        f[n++] = *fmt;
        if (*fmt == '%' && fmt[1] == 's')
            f[n++] = 'l';
    }
    f[n] = 0;
    va_start(a, fmt);
    if (vswprintf(line, sizeof line / sizeof *line, f, a) < 0)
        line[0] = 0;
    va_end(a);
    snprintf(out, sizeof out, "%ls", line);
    lw_log("%s", out);
}

/* ---- the file --------------------------------------------------------------------- */

static struct { void *file, *block; size_t size; } rd;

LONG model_read(const WCHAR *path, UINT side, ModelShare *got, const BYTE **block)
{
    struct stat st;
    (void)path; /* only its name: the file is open already */
    memset(got, 0, sizeof *got);
    if (fstat(HELPER_FILE, &st) || !S_ISREG(st.st_mode))
        return MODEL_WHY_MISSING + 1;
    if (st.st_size < 1)
        return MODEL_WHY_NOT_GLB + 1;
    if ((UINT64)st.st_size > MODEL_MAX_FILE)
        return MODEL_WHY_BIG_FILE + 1;
    rd.size = (size_t)st.st_size;
    rd.file = mmap(NULL, rd.size, PROT_READ, MAP_PRIVATE, HELPER_FILE, 0);
    if (rd.file == MAP_FAILED) {
        rd.file = NULL;
        return MODEL_WHY_MEMORY + 1;
    }
    got->side = side;
    if (!model_measure(got, rd.file, rd.size))
        return got->why + 1;
    rd.block = nat_alloc((size_t)got->size);
    if (!rd.block)
        return MODEL_WHY_MEMORY + 1;
    if (!model_fill(rd.block))
        return MODEL_WHY_DAMAGED + 1;
    *block = rd.block;
    return 0;
}
void model_read_end(void)
{
    if (rd.file)
        munmap(rd.file, rd.size);
    nat_free(rd.block);
    memset(&rd, 0, sizeof rd);
}

/* ---- the rooms' light and shaders --------------------------------------------------- */

extern const struct { const BYTE *from, *to; } room_light[], room_text[]; /* build/rooms.S */

BOOL room_unpack(int nr, BYTE *px)
{
    const BYTE *p = room_light[nr].from;
    UINT64 n = (UINT64)(room_light[nr].to - p);
    UINT w, h;
    if (!picture_size(p, n, &w, &h) || w != ROOM_LIGHT_W || h != ROOM_LIGHT_H || !picture_pixels(p, n, w, h, px))
        return FALSE;
    for (UINT i = 0; i < ROOM_LIGHT_BYTES; i += 4) { /* it gives blue first */
        BYTE b = px[i];
        px[i] = px[i + 2];
        px[i + 2] = b;
    }
    return TRUE;
}

BYTE *pack_file(const WCHAR *resource, const WCHAR *name, DWORD *size)
{
    int nr;
    if (wcscmp(resource, L"ROOMPS") || swscanf(name, L"room%d", &nr) != 1)
        return NULL;
    *size = (DWORD)(room_text[nr].to - room_text[nr].from);
    BYTE *p = nat_alloc(*size);
    if (p)
        memcpy(p, room_text[nr].from, *size);
    return p;
}

/* ---- the Letters look's letters ---------------------------------------------------- */

extern const BYTE letters_font[], letters_font_end[]; /* build/rooms.S */

BOOL write_letters(int w, int h, BYTE *px)
{
    FT_Library lib;
    FT_Face f;
    BOOL ok = FALSE;
    if (FT_Init_FreeType(&lib))
        return FALSE;
    if (!FT_New_Memory_Face(lib, letters_font, letters_font_end - letters_font, 0, &f)) {
        /* As wide as its place, so that they stand as close as on Windows; the tallest and the deepest one in the middle of it. */
        FT_Size_RequestRec size = {.type = FT_SIZE_REQUEST_TYPE_NOMINAL, .width = (FT_Long)w * 64 * f->units_per_EM / f->max_advance_width};
        size.height = size.width * 9 / 8;
        ok = !FT_Request_Size(f, &size);
        FT_Pos line = (h * 64 + f->size->metrics.ascender + f->size->metrics.descender) / 2;
        for (int i = 0; i < MANY && ok; i++) {
            if (FT_Load_Char(f, (FT_ULong)(FROM + i), FT_LOAD_NO_HINTING | FT_LOAD_NO_BITMAP)) {
                ok = FALSE;
                break;
            }
            FT_Outline *o = &f->glyph->outline;
            FT_Pos bold = size.width / 17; /* about as heavy as Consolas Bold, which Windows takes */
            FT_Bitmap to = {.rows = (unsigned)h, .width = (unsigned)w, .pitch = w * MANY, .buffer = px + w * i, .num_grays = 256, .pixel_mode = FT_PIXEL_MODE_GRAY};
            FT_Outline_Embolden(o, bold);
            FT_Outline_Translate(o, (w * 64 - f->glyph->metrics.horiAdvance - bold) / 2, h * 64 - line);
            ok = !FT_Outline_Get_Bitmap(lib, o, &to);
        }
        FT_Done_Face(f);
    }
    FT_Done_FreeType(lib);
    return ok;
}

/* ---- what gfx.h has on Windows -------------------------------------------------------- */

void gfx_unbind(void) { d3d_set_targets(0, NULL, NULL); }
void gfx_give_back(void) { glFinish(); }
void gfx_clear(void)
{
    static const float kBlack[4] = {0, 0, 0, 1};
    d3d_clear(gfx.rtv, kBlack);
}
void gfx_consts(FrameConsts *c, const FrameInfo *f)
{
    memset(c, 0, sizeof *c);
    c->res[0] = (float)gfx.bw;
    c->res[1] = (float)gfx.bh;
    c->time = (float)(f->time - (double)(LONGLONG)(f->time / 86400.0) * 86400.0);
    c->dim = source_dim;
    c->fit[0] = c->fit[1] = 1;
}
void gfx_draw(ID3D11PixelShader *ps, ID3D11ShaderResourceView *srv, const FrameConsts *c)
{
    D3D11_VIEWPORT v = {0, 0, (float)gfx.bw, (float)gfx.bh, 0, 1};
    d3d_update(gfx.cb, c);
    d3d_set_consts(FALSE, 0, 1, &gfx.cb);
    d3d_set_targets(1, &gfx.rtv, NULL);
    d3d_set_view(&v);
    d3d_set_shader(FALSE, ps);
    d3d_set_textures(FALSE, 0, 1, &srv);
    d3d_draw(3);
}
ID3D11PixelShader *picture_shader(void)
{
    ID3D11PixelShader *p = NULL;
    d3d_shader(FALSE, g_ps_blit, sizeof g_ps_blit, &p);
    return p;
}

static BOOL start(void)
{
    static const D3D11_SAMPLER_DESC kSmooth = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP};
    static const D3D11_BUFFER_DESC kConsts = {.ByteWidth = sizeof(FrameConsts), .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    if (!egl_offscreen())
        return FALSE;
    if (!d3d_start()) {
        lw_log("this graphics driver can't draw 3D models");
        return FALSE;
    }
    if (FAILED(d3d_shader(TRUE, g_vs_full, sizeof g_vs_full, &gfx.vs)) || FAILED(d3d_buffer(&kConsts, NULL, &gfx.cb)) ||
        FAILED(d3d_sampler(&kSmooth, &gfx.samp)))
        return FALSE;
    d3d_set_shader(TRUE, gfx.vs);
    d3d_set_samplers(0, 1, &gfx.samp);
    return TRUE;
}

/* The picture that everything is drawn into. */
static BOOL make_picture(UINT w, UINT h)
{
    D3D11_TEXTURE2D_DESC d = {.Width = w, .Height = h, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R8G8B8A8_UNORM};
    gfx.bw = gfx.ww = w;
    gfx.bh = gfx.wh = h;
    return SUCCEEDED(d3d_texture(&d, NULL, &gfx.backbuf)) && SUCCEEDED(d3d_view(gfx.backbuf, DXGI_FORMAT_UNKNOWN, &gfx.rtv));
}

/* As src/preview.c moves the mouse for a picture, so that one that follows it is the same picture. */
static float wave(double x)
{
    double p = x - floor(x);
    return (float)(p < 0.5 ? 16 * p * (0.5 - p) : -16 * (p - 0.5) * (1 - p));
}

static int snapshot(int n, char **a)
{
    WCHAR path[MAX_PATH], words[256] = L"";
    UINT w = n > 2 ? (UINT)atoi(a[2]) : 960, h = n > 3 ? (UINT)atoi(a[3]) : 540;
    SourceInfo info = {0};
    FrameInfo f = {.time = n > 4 ? atof(a[4]) : 0};
    const char *wrong;
    f.mouse[0] = (float)w * 0.5f + (float)w * 0.25f * wave((f.time - 8.4) / 6);
    f.mouse[1] = (float)h * 0.5f + (float)h * 0.15f * wave((f.time - 8.4) / 3);
    f.mouse_on = 1;
    int file = open(a[0], O_RDONLY | O_CLOEXEC), code = 1;
    if (file < 0 || !w || !h || w > HELPER_SIDE || h > HELPER_SIDE) {
        lw_log("can't open %s", a[0]);
        return 1;
    }
    if (!start())
        return 1;
    if (file != HELPER_FILE) /* where model_read looks: the driver may have put a file of its own there */
        dup2(file, HELPER_FILE);
    swprintf(path, MAX_PATH, L"%s", a[0]);
    pose_first(&source_pose);
    if (n > 5) {
        swprintf(words, sizeof words / sizeof *words, L"%s", a[5]);
        pose_words(words, &source_pose);
    }
    source_look = n > 6 ? (UINT)atoi(a[6]) : LOOK_STUDIO;
    int frames = n > 7 ? atoi(a[7]) : 1, tries = 0, shown = 0;
    source_early = n > 8 && !strcmp(a[8], "early");
    source_patient = source_early || (n > 8 && !strcmp(a[8], "pieces"));
    BYTE *px = nat_alloc((size_t)w * h * 4);
    if (px && make_picture(w, h) && src_model.open(path, &info)) {
        if (frames > 1) {
            LARGE_INTEGER from, to;
            clock_t busy = 0;
            FrameInfo g = f;
            QueryPerformanceCounter(&from);
            for (int i = 1; i < frames; i++) {
                g.time = f.time - (frames - i) / 30.0;
                src_model.draw(&g, i == 1);
                glFinish();
                if (i == 1) /* that one makes everything first */
                    QueryPerformanceCounter(&from), busy = clock();
            }
            QueryPerformanceCounter(&to);
            lw_log("%.2f ms a frame, %.2f of them the processor's", (double)(to.QuadPart - from.QuadPart) / 1000 / max(frames - 2, 1),
                   (double)(clock() - busy) * 1000 / CLOCKS_PER_SEC / max(frames - 2, 1));
        }
        DWORD t = GetTickCount();
        BOOL drawn = src_model.draw(&f, TRUE);
        for (; src_model.waiting && src_model.waiting() && tries < 10000; tries++) {
            struct timespec nap = {0, 5000000};
            shown += drawn;
            if (drawn)
                glFinish(); /* as when a picture is handed over. WSL's driver locks itself out when hundreds of drawings pile up */
            nanosleep(&nap, NULL);
            drawn = src_model.draw(&f, FALSE);
        }
        if (tries)
            lw_log("after %d tries, shown %d times before", tries, shown);
        glFinish();
        lw_log("%s in %u ms", drawn ? "drawn" : "NOT drawn", GetTickCount() - t);
        glBindFramebuffer(GL_FRAMEBUFFER, d3d_target(gfx.backbuf));
        glReadPixels(0, 0, (GLsizei)w, (GLsizei)h, GL_RGBA, GL_UNSIGNED_BYTE, px); /* its first row is the top one */
        for (size_t i = 3; i < (size_t)w * h * 4; i += 4)
            px[i] = 255;
        if ((wrong = d3d_trouble()))
            lw_log("something went wrong: %s", wrong);
        code = drawn && !wrong && png_write(a[1], px, (int)w, (int)h) ? 0 : 1;
        src_model.close();
    }
    nat_free(px);
    return code;
}

int main(int n, char **a)
{
    if (n >= 4 && !strcmp(a[1], "-snapshot"))
        return snapshot(n - 2, a + 2);
    fprintf(stderr, "livewall-model %s: part of livewall, not started by hand\n", LW_VERSION);
    return 2;
}
