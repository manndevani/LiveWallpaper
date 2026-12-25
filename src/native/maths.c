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
    static const double kSin[8] = { -1.0 / 6, 1.0 / 120, -1.0 / 5040, 1.0 / 362880, -1.0 / 39916800, 1.0 / 6227020800.0, -1.0 / 1307674368000.0, 1.0 / 355687428096000.0 };
    static const double kCos[9] = { -1.0 / 2, 1.0 / 24, -1.0 / 720, 1.0 / 40320, -1.0 / 3628800, 1.0 / 479001600, -1.0 / 87178291200.0, 1.0 / 20922789888000.0,
        -1.0 / 6402373705728000.0 };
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
    a = kSin[7];
    b = kCos[8];
    for (k = 6; k >= 0; k--)
        a = a * r2 + kSin[k];
    for (k = 7; k >= 0; k--)
        b = b * r2 + kCos[k];
    a = r + r * r2 * a;
    b = 1 + r2 * b;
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

double nat_atan2(double y, double x)
{
    double a = y < 0 ? -y : y, b = x < 0 ? -x : x, t, t2, r;
    int k;
    if (!(a + b > 0))
        return 0;
    t = a < b ? a / b : b / a;
    for (k = 0; k < 3; k++) /* half the angle, three times: a tangent of at most 0.1 */
        t = t / (1 + nat_sqrt(1 + t * t));
    t2 = t * t;
    r = 1.0 / 17;
    for (k = 15; k > 0; k -= 2) /* t - t^3 / 3 + t^5 / 5 ... */
        r = 1.0 / k - r * t2;
    r *= t * 8;
    r = a < b ? r : 1.57079632679489661923 - r;
    r = x < 0 ? 3.14159265358979323846 - r : r;
    return y < 0 ? -r : r;
}

static double two_to(int k)
{
    uint64_t bits = (uint64_t)(1023 + k) << 52;
    double d;
    memcpy(&d, &bits, 8);
    return d;
}

double nat_log(double x) /* of more than 0 */
{
    uint64_t bits;
    double m, f, f2, l;
    int k;
    if (!(x > 2.3e-308 && x < 1.7e308))
        return x > 1 ? 709 : -745;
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
    l = 1.0 / 23;
#define NEXT(i) l = l * f2 + 1.0 / i
    NEXT(21); NEXT(19); NEXT(17); NEXT(15); NEXT(13); NEXT(11); NEXT(9); NEXT(7); NEXT(5); NEXT(3); NEXT(1);
#undef NEXT
    return 2 * f * l + k * 0.69314718055994530942;
}

double nat_exp(double x)
{
    static const double kOne[13] = { 1.0, 1.0 / 2, 1.0 / 6, 1.0 / 24, 1.0 / 120, 1.0 / 720, 1.0 / 5040, 1.0 / 40320, 1.0 / 362880, 1.0 / 3628800, 1.0 / 39916800,
        1.0 / 479001600, 1.0 / 6227020800.0 };
    double r, e;
    int k, i;
    if (!(x > -700))
        return 0;
    if (x > 700)
        x = 700;
    k = (int)nat_floor(x * 1.44269504088896340736 + 0.5);
    r = x - k * 0.693147180369123816490 - k * 1.90821492927058770002e-10;
    e = kOne[12];
    for (i = 11; i >= 0; i--)
        e = e * r + kOne[i];
    return (1 + e * r) * two_to(k);
}

double nat_pow(double x, double y) /* x of 0 and more */
{
    if (y == 0 || x == 1)
        return 1;
    if (y == 1)
        return x;
    if (y == 2)
        return x * x;
    if (!(x > 2.3e-308 && x < 1.7e308))
        return 0;
    return nat_exp(nat_log(x) * y);
}
