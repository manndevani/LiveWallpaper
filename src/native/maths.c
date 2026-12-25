/* maths.c - the few functions of the maths library a scene needs, for programs without a C runtime.
 * Series long enough that what is cut off is smaller than a double can hold. */
#include "native.h"
#include <string.h>
#if defined(_M_X64) || defined(__SSE2__)
#include <emmintrin.h>
#endif

double nat_sqrt(double x)
{
#if defined(_M_X64) || defined(__SSE2__)
    __m128d v = _mm_set_sd(x);
    return _mm_cvtsd_f64(_mm_sqrt_sd(v, v));
#else
    return __builtin_sqrt(x);
#endif
}

double nat_floor(double x)
{
    double w;
    if (!(x > -4e18 && x < 4e18)) /* already whole, or not a number */
        return x;
    w = (double)(int64_t)x;
    return w > x ? w - 1 : w;
}

/* Sine and cosine together: the angle less whole quarter turns, then the two series. */
void nat_sincos(double x, double *s, double *c)
{
    double q, r, r2, a, b;
    int k, turn;
    if (!(x > -1e9 && x < 1e9)) {
        *s = 0;
        *c = 1;
        return;
    }
    q = nat_floor(x * 0.63661977236758134308 + 0.5);
    r = x - q * 1.57079632673412561417 - q * 6.07710050650619224932e-11; /* half pi in two pieces */
    r2 = r * r;
    a = b = 1;
    for (k = 17; k > 1; k -= 2)
        a = 1 - a * r2 / (k * (k - 1));
    for (k = 18; k > 0; k -= 2)
        b = 1 - b * r2 / (k * (k - 1));
    a *= r;
    turn = (int)((int64_t)q & 3);
    *s = turn == 0 ? a : turn == 1 ? b : turn == 2 ? -a : -b;
    *c = turn == 0 ? b : turn == 1 ? -a : turn == 2 ? -b : a;
}

double nat_tan(double x)
{
    double s, c;
    nat_sincos(x, &s, &c);
    return c ? s / c : 0;
}

static double two_to(int k)
{
    uint64_t bits = (uint64_t)(1023 + k) << 52;
    double d;
    memcpy(&d, &bits, 8);
    return d;
}

/* x to the power y, for x of 0 and more. */
double nat_pow(double x, double y)
{
    uint64_t bits;
    double m, f, f2, l, e, r;
    int k, i;
    if (y == 0 || x == 1)
        return 1;
    if (!(x > 2.3e-308 && x < 1.7e308))
        return 0;
    memcpy(&bits, &x, 8);
    k = (int)(bits >> 52) - 1023;
    bits = (bits & 0xFFFFFFFFFFFFFull) | 0x3FF0000000000000ull;
    memcpy(&m, &bits, 8);
    if (m > 1.41421356237309504880) {
        m *= 0.5;
        k++;
    }
    f = (m - 1) / (m + 1); /* ln m = 2 (f + f^3 / 3 + f^5 / 5 ...) */
    f2 = f * f;
    l = 0;
    for (i = 23; i > 0; i -= 2)
        l = l * f2 + 1.0 / i;
    l = (2 * f * l + k * 0.69314718055994530942) * y;
    if (l < -700)
        return 0;
    if (l > 700)
        l = 700;
    k = (int)nat_floor(l * 1.44269504088896340736 + 0.5);
    r = l - k * 0.693147180369123816490 - k * 1.90821492927058770002e-10;
    e = 1;
    for (i = 14; i > 0; i--)
        e = 1 + e * r / i;
    return e * two_to(k);
}
