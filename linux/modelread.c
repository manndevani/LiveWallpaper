/* modelread.c - what reading a 3D model (../src/glbdec.c) needs of Linux: its pictures, and threads (../src/model.h). */
#include "../src/model.h"
#include <dlfcn.h>
#include <pthread.h>
#include <stdlib.h>
#include <unistd.h>

#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_NO_GIF
#define STBI_NO_STDIO
#define STBI_NO_LINEAR
#define STBI_NO_HDR
#define STBI_NO_FAILURE_STRINGS
#define STBI_MAX_DIMENSIONS 32768
#define STBI_ASSERT(x) ((void)0)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#include "../src/native/stb_image.h"
#pragma GCC diagnostic pop

/* WebP, for the newer files that use it: the system's own library, if it is there. */
static struct {
    int (*size)(const uint8_t *p, size_t len, int *w, int *h);
    uint8_t *(*rgba)(const uint8_t *p, size_t len, int *w, int *h);
    void (*free)(void *p);
} webp;

static BOOL is_webp(const BYTE *p, UINT64 len)
{
    static BOOL tried;
    if (len < 16 || memcmp(p, "RIFF", 4) || memcmp(p + 8, "WEBP", 4))
        return FALSE;
    if (!tried) {
        void *lib = dlopen("libwebp.so.7", RTLD_NOW | RTLD_LOCAL);
        tried = TRUE;
        if (lib) {
            *(void **)&webp.size = dlsym(lib, "WebPGetInfo");
            *(void **)&webp.rgba = dlsym(lib, "WebPDecodeRGBA");
            *(void **)&webp.free = dlsym(lib, "WebPFree");
        }
    }
    return webp.size && webp.rgba && webp.free;
}

BOOL picture_size(const BYTE *p, UINT64 len, UINT *w, UINT *h)
{
    int iw = 0, ih = 0, n;
    if (len > INT32_MAX)
        return FALSE;
    if (is_webp(p, len) ? !webp.size(p, len, &iw, &ih) : !stbi_info_from_memory(p, (int)len, &iw, &ih, &n))
        return FALSE;
    *w = (UINT)iw;
    *h = (UINT)ih;
    return iw > 0 && ih > 0;
}

/* n numbers, `step` apart, made m, each the mean of those it covers (larger: what lies between two). */
static void resize(const float *in, UINT n, float *out, UINT m)
{
    UINT i, k, c;
    double by = (double)n / m;
    for (i = 0; i < m; i++) {
        double a = i * by, b = (i + 1) * by, sum[4] = {0, 0, 0, 0}, all = 0;
        if (m > n) {
            double at = max(min((i + 0.5) * by - 0.5, n - 1.0), 0.0);
            a = floor(at);
            k = (UINT)a;
            for (c = 0; c < 4; c++)
                out[i * 4 + c] = (float)(in[k * 4 + c] + (in[min(k + 1, n - 1) * 4 + c] - in[k * 4 + c]) * (at - a));
            continue;
        }
        for (k = (UINT)a; k < n && k < b; k++) {
            double part = min(b, k + 1.0) - max(a, (double)k);
            for (c = 0; c < 4; c++)
                sum[c] += in[k * 4 + c] * part;
            all += part;
        }
        for (c = 0; c < 4; c++)
            out[i * 4 + c] = (float)(sum[c] / all);
    }
}

/* iw x ih -> w x h, a row at a time; colours swapped to BGRA. */
static BOOL fit(const BYTE *px, UINT iw, UINT ih, UINT w, UINT h, BYTE *dst)
{
    static const BYTE kFrom[4] = {2, 1, 0, 3};
    UINT x, y, c, side = max(iw, max(w, h));
    float *in, *out, *mid;
    if (iw == w && ih == h) {
        SIZE_T i, n = (SIZE_T)w * h;
        for (i = 0; i < n; i++)
            for (c = 0; c < 4; c++)
                dst[i * 4 + c] = px[i * 4 + kFrom[c]];
        return TRUE;
    }
    side = max(side, ih);
    in = malloc((SIZE_T)side * 4 * sizeof(float));
    out = malloc((SIZE_T)side * 4 * sizeof(float));
    mid = malloc((SIZE_T)w * ih * 4 * sizeof(float));
    for (y = 0; in && out && mid && y < ih; y++) {
        for (x = 0; x < iw; x++)
            for (c = 0; c < 4; c++)
                in[x * 4 + c] = px[((SIZE_T)y * iw + x) * 4 + kFrom[c]];
        resize(in, iw, mid + (SIZE_T)y * w * 4, w);
    }
    for (x = 0; in && out && mid && x < w; x++) {
        for (y = 0; y < ih; y++)
            memcpy(in + y * 4, mid + ((SIZE_T)y * w + x) * 4, 4 * sizeof(float));
        resize(in, ih, out, h);
        for (y = 0; y < h; y++)
            for (c = 0; c < 4; c++)
                dst[((SIZE_T)y * w + x) * 4 + c] = (BYTE)(out[y * 4 + c] + 0.5f);
    }
    x = in && out && mid;
    free(in);
    free(out);
    free(mid);
    return (BOOL)x;
}

BOOL picture_pixels(const BYTE *p, UINT64 len, UINT w, UINT h, BYTE *dst)
{
    int iw = 0, ih = 0, n;
    BOOL web = is_webp(p, len), ok;
    BYTE *px;
    if (len > INT32_MAX)
        return FALSE;
    px = web ? webp.rgba(p, len, &iw, &ih) : stbi_load_from_memory(p, (int)len, &iw, &ih, &n, 4);
    ok = px && iw > 0 && ih > 0 && fit(px, (UINT)iw, (UINT)ih, w, h, dst);
    if (web && px)
        webp.free(px);
    else
        stbi_image_free(px);
    return ok;
}

typedef struct {
    void (*work)(void *);
    void *arg;
} Together;

static void *one_of_them(void *arg)
{
    ((Together *)arg)->work(((Together *)arg)->arg);
    return NULL;
}

void work_together(void (*work)(void *arg), void *arg, UINT most)
{
    Together j = {work, arg};
    pthread_t t[8];
    long cores = sysconf(_SC_NPROCESSORS_ONLN);
    UINT n = 0;
    while (n < sizeof t / sizeof *t && n + 1 < most && (long)n + 1 < cores && !pthread_create(&t[n], NULL, one_of_them, &j))
        n++;
    work(arg);
    while (n)
        pthread_join(t[--n], NULL);
}
