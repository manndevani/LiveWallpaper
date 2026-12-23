/* spectrum.c - see spectrum.h.
 *
 * Like Wallpaper Engine's own capture (docs/FINDINGS.md "Audio input, capture
 * side"): each channel goes through an FFT, the bins are gathered into 64
 * bands per channel (low frequencies get more bands; a band keeps its largest
 * bin) and scaled by the input volume (Wallpaper Engine's default, 50, gives
 * 1). There is no smoothing here: the scene player does that each frame as
 * Wallpaper Engine does, and it also scales each group of bands by its own
 * peak, so only the shape of the spectrum matters. Its exact FFT length and
 * band spacing were not read from the program (SCENES.md, open points).
 * No C runtime on Windows, so the few maths functions it needs are here. */
#include "spectrum.h"

#ifdef _WIN32
#include <xmmintrin.h>
static float fsqrt(float x) { return _mm_cvtss_f32(_mm_sqrt_ss(_mm_set_ss(x))); }
#else
static float fsqrt(float x) { return __builtin_sqrtf(x); }
#endif

#define FFT_MAX 2048
#define BANDS (SPECTRUM_VALUES / 2)

static struct {
    unsigned n, have, since;
    float ring[2][FFT_MAX];  /* the last n samples of each channel */
    float re[FFT_MAX], im[FFT_MAX], window[FFT_MAX];
    unsigned char band_of[FFT_MAX / 2];
    unsigned bins;           /* bins 1..bins-1 are used */
} t;

/* cos and sin for the window and the FFT, worked out once per device. */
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

static float tw_re[FFT_MAX / 2], tw_im[FFT_MAX / 2];

void spectrum_setup(unsigned rate)
{
    unsigned i, b = 0;
    double scale = rate > 44100 ? (double)rate / 44100.0 : 1.0;
    for (t.n = 1024; t.n < FFT_MAX && t.n < 1024 * scale; t.n *= 2)
        ; /* about 23 ms of sound */
    for (i = 0; i < t.n; i++)
        t.window[i] = (float)(0.5 - 0.5 * dcos(6.28318530717958647692 * i / (t.n - 1)));
    for (i = 0; i < t.n / 2; i++) {
        tw_re[i] = (float)dcos(-6.28318530717958647692 * i / t.n);
        tw_im[i] = (float)dsin(-6.28318530717958647692 * i / t.n);
    }
    /* Up to about 11 kHz; the band grows with the square root of the bin, so
       the low end, where most music is, gets most bands. */
    t.bins = (unsigned)((double)t.n * 11000.0 / rate);
    if (t.bins > t.n / 2)
        t.bins = t.n / 2;
    for (i = 1; i < t.bins; i++) {
        unsigned want = (unsigned)(BANDS * fsqrt((float)(i - 1) / (float)(t.bins - 1)));
        if (want > b + 1)
            want = b + 1; /* never skip a band */
        if (want >= BANDS)
            want = BANDS - 1;
        t.band_of[i] = (unsigned char)want;
        b = want;
    }
    t.have = t.since = 0;
}

/* In place, radix 2. */
static void fft(void)
{
    unsigned i, j = 0, len, k;
    for (i = 1; i < t.n; i++) {
        unsigned bit = t.n >> 1;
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
    for (len = 2; len <= t.n; len <<= 1) {
        unsigned step = t.n / len;
        for (i = 0; i < t.n; i += len)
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
    unsigned c, i, start = t.have % t.n; /* the oldest sample in the ring */
    float scale = 4.0f / (float)t.n;   /* a full-scale sine comes out near 1 */
    for (c = 0; c < 2; c++) {
        float *band = vals + c * BANDS;
        for (i = 0; i < BANDS; i++)
            band[i] = 0.0f;
        for (i = 0; i < t.n; i++) {
            t.re[i] = t.ring[c][(start + i) % t.n] * t.window[i];
            t.im[i] = 0.0f;
        }
        fft();
        for (i = 1; i < t.bins; i++) {
            float m = fsqrt(t.re[i] * t.re[i] + t.im[i] * t.im[i]) * scale;
            if (m > band[t.band_of[i]])
                band[t.band_of[i]] = m;
        }
    }
}

int spectrum_feed(float l, float r, float out[SPECTRUM_VALUES])
{
    t.ring[0][t.have % t.n] = l;
    t.ring[1][t.have % t.n] = r;
    t.have++;
    if (++t.since < t.n / 2 || t.have < t.n)
        return 0;
    t.since = 0; /* half a window of new sound */
    spectrum(out);
    return 1;
}
