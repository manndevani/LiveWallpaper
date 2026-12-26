/* spectrum.c - see spectrum.h.
 *
 * Wallpaper Engine's own capture, read from its program (docs/FINDINGS.md
 * "Wallpaper Engine's sound bands"): some 33 times a second, 29 ms of new sound
 * goes through an FFT with silence after it and no window; the bins up to
 * 14.7 kHz are gathered into 64 bands per channel by the fourth root of their
 * place (a band keeps its largest bin, and none is skipped, so the lowest 30 are
 * one bin each); and low sounds count far less than high ones. The level counts
 * too: the scene player's gain starts at 1 and moves slowly. There is no
 * smoothing here: the scene player does that each frame.
 * One difference: the FFT is 2048 long where Wallpaper Engine's is 2089 (1920 at
 * 44.1 kHz), so bins sit 2% (7%) apart from its own, and a sample at the very
 * edge of the range doesn't silence the whole step as it does there.
 * No C runtime on Windows, so the few maths functions it needs are here. */
#include "spectrum.h"

#ifdef _WIN32
#include <xmmintrin.h>
static float fsqrt(float x) { return _mm_cvtss_f32(_mm_sqrt_ss(_mm_set_ss(x))); }
#else
static float fsqrt(float x) { return __builtin_sqrtf(x); }
#endif

#define FFT_N 2048
#define BANDS (SPECTRUM_VALUES / 2)
/* Wallpaper Engine's numbers. */
#define WE_LENGTH 1920.0  /* its FFT at 44.1 kHz; longer in step with the rate above that */
#define WE_BINS 640.0     /* the bins it uses */
#define WE_FILLED (2.0 / 3.0) /* the share of the FFT that is new sound */
#define WE_LEVEL 0.501    /* the weight across the bins: LEVEL - (1 - LEVEL) cos(pi t) */
#define WE_PERIOD 0.030   /* seconds from one step to the next: three of the packets Windows hands out */

static struct {
    unsigned group;          /* samples averaged into one, for rates above 48 kHz */
    unsigned in_group, have, fill, period;
    float sum[2];
    float re[FFT_N], im[FFT_N]; /* the left and the right channel */
    float scale[FFT_N / 2];
    unsigned char band_of[FFT_N / 2];
    unsigned bins;           /* bins 1..bins-1 are used */
} t;

/* cos and sin for the FFT, worked out once per device. */
static double dcos(double x) /* x in 0..2pi, by its Taylor series after folding */
{
    double s = 1.0, term = 1.0, x2;
    int i, sign = 1;
    while (x > 3.14159265358979323846)
        x -= 6.28318530717958647692;
    while (x < -3.14159265358979323846)
        x += 6.28318530717958647692;
    if (x < 0)
        x = -x;
    if (x > 1.57079632679489661923) {
        x = 3.14159265358979323846 - x;
        sign = -1;
    }
    x2 = x * x;
    for (i = 1; i < 12; i++) {
        term *= -x2 / ((2 * i - 1) * (2 * i));
        s += term;
    }
    return sign * s;
}
static double dsin(double x) { return dcos(x - 1.57079632679489661923); }

static float tw_re[FFT_N / 2], tw_im[FFT_N / 2];

void spectrum_setup(unsigned rate)
{
    unsigned i, b = 0;
    double length;
    for (t.group = 1; rate / t.group > 50000; t.group++)
        ;
    rate /= t.group;
    length = rate > 44100 ? WE_LENGTH * rate / 44100.0 : WE_LENGTH;
    t.fill = (unsigned)(length * WE_FILLED);
    t.period = (unsigned)(rate * WE_PERIOD);
    if (t.period < t.fill)
        t.period = t.fill;
    for (i = 0; i < FFT_N / 2; i++) {
        tw_re[i] = (float)dcos(-6.28318530717958647692 * i / FFT_N);
        tw_im[i] = (float)dsin(-6.28318530717958647692 * i / FFT_N);
    }
    t.bins = (unsigned)(WE_BINS * FFT_N / length);
    for (i = 1; i < t.bins; i++) {
        double at = (double)(i - 1) / (t.bins - 1);
        unsigned want = (unsigned)(BANDS * fsqrt(fsqrt((float)at)));
        if (want > b + 1)
            want = b + 1; /* never skip a band */
        if (want >= BANDS)
            want = BANDS - 1;
        t.band_of[i] = (unsigned char)want;
        b = want;
        t.scale[i] = (float)(127.0 * 0.001 * WE_BINS / (length * 0.5))
                     * fsqrt((float)(WE_LEVEL - (1.0 - WE_LEVEL) * dcos(3.14159265358979323846 * at)));
    }
    t.have = t.in_group = 0;
    t.sum[0] = t.sum[1] = 0.0f;
}

/* In place, radix 2. */
static void fft(void)
{
    unsigned i, j = 0, len, k;
    for (i = 1; i < FFT_N; i++) {
        unsigned bit = FFT_N >> 1;
        for (; j & bit; bit >>= 1)
            j ^= bit;
        j ^= bit;
        if (i < j) {
            float a = t.re[i];
            t.re[i] = t.re[j];
            t.re[j] = a;
            a = t.im[i];
            t.im[i] = t.im[j];
            t.im[j] = a;
        }
    }
    for (len = 2; len <= FFT_N; len <<= 1) {
        unsigned step = FFT_N / len;
        for (i = 0; i < FFT_N; i += len)
            for (k = 0; k < len / 2; k++) {
                float wr = tw_re[k * step], wi = tw_im[k * step];
                float *ar = &t.re[i + k], *ai = &t.im[i + k], *br = &t.re[i + k + len / 2], *bi = &t.im[i + k + len / 2];
                float xr = *br * wr - *bi * wi, xi = *br * wi + *bi * wr;
                *br = *ar - xr;
                *bi = *ai - xi;
                *ar += xr;
                *ai += xi;
            }
    }
}

static void spectrum(float *vals)
{
    unsigned i, c;
    for (i = 0; i < SPECTRUM_VALUES; i++)
        vals[i] = 0.0f;
    for (i = t.fill; i < FFT_N; i++)
        t.re[i] = t.im[i] = 0.0f;
    fft();
    for (i = 1; i < t.bins; i++) {
        /* Two real channels went through one FFT; this bin and its mirror part them. */
        float a = t.re[i], b = t.im[i], ma = t.re[FFT_N - i], mb = t.im[FFT_N - i];
        float of[2];
        of[0] = (a + ma) * (a + ma) + (b - mb) * (b - mb);
        of[1] = (b + mb) * (b + mb) + (a - ma) * (a - ma);
        for (c = 0; c < 2; c++) {
            float *band = vals + c * BANDS + t.band_of[i], m = fsqrt(of[c]) * 0.5f * t.scale[i];
            if (m > *band)
                *band = m;
        }
    }
}

int spectrum_feed(float l, float r, float out[SPECTRUM_VALUES])
{
    t.sum[0] += l;
    t.sum[1] += r;
    if (++t.in_group < t.group)
        return 0;
    if (t.have < t.fill) {
        t.re[t.have] = t.sum[0] / t.group;
        t.im[t.have] = t.sum[1] / t.group;
    }
    t.sum[0] = t.sum[1] = 0.0f;
    t.in_group = 0;
    if (++t.have == t.fill) {
        spectrum(out);
        return 1;
    }
    if (t.have >= t.period)
        t.have = 0;
    return 0;
}
