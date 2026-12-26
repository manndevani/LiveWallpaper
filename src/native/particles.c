/* particles.c - snow, sparks, rain: particles are born, move, change and die here, and their corners are worked out
 * for the scene's own shaders. As src/scene/particles.js, whose comments say where each rule was read or measured; the
 * same scene gives the same particles in both. Lists grow while a scene warms up; after that nothing is allocated. */
#include "scene.h"
#include <stddef.h>
#include <string.h>

#define TAU 6.28318530717958647693
#define MOST_PARTICLES (1u << 18) /* limits for damaged files: more than any scene has */
#define MOST_INSTANCES 8192u
#define MOST_SEGMENTS 1024
#define MOST_CUTS 30
#define MOST_GAP 600.0          /* seconds worked out in full after a layer was not shown; after a longer gap */
#define CATCH_UP 60.0           /* only the last of them, as nearly everything older would be gone by now */
#define MOST_AHEAD 3600.0       /* seconds of a head start, */
#define MOST_WORK 30000000.0    /* and how many particles' steps it may take */

typedef struct { int32_t kin; double off[3]; } Place; /* a point, or one that moves with a particle */

typedef struct { /* what stays known of a particle that others follow or take values from, also after it died */
    double pos[3], moved[3], vel[3], rot[3], av[3], col[3], size, a; /* moved: in the last step */
    uint32_t refs;
    int32_t next;
    uint8_t alive;
} Kin;

typedef struct { /* the space of one scaled or turned child system: its matrix, at a place in another space */
    const float *m;
    Place home;
    int32_t up, next;
    uint32_t refs, drawn;
} Space;

typedef struct {
    double pos[3], vel[3], rot[3], av[3], prev[3], age, life, size0, size, a0, a, col0[3], col[3];
    float rnd, frame;
    int32_t kin, parent, space, slot, ride; /* ride: the particle whose movement it takes part in */
    uint16_t trail_at, trail_n;
} Particle;

typedef struct { /* one emitter, starting rule or movement as the file sets it; which numbers a kind uses: kSettings */
    uint8_t kind, blended, blend_in, blend_out, cp[4], how[6], sound, band[2];
    int32_t flags;
    uint32_t colors;
    double min[3], max[3], axis[3], side[3], origin[3], speed[2], phase[2], freq[2], scale[2], time[2], dist[2], more[6];
    double exponent, blend[4], loud[2], loud_exponent;
    double (*color)[3];
    double at, step; /* a map sequence's place */
    uint8_t begun;
} Rule;

typedef struct { /* an emitter at work */
    double acc, timer, delay, dur, pending, emitted;
    uint8_t begun;
} Emit;

struct Def;
typedef struct { struct Def *def; double origin[3], probability, most; float *m; uint8_t type; } Child;
enum { STATIC, FOLLOW, SPAWN, DEATH, OTHER };

typedef struct { Material *mat; uint8_t rope, trail; double length, longest, shortest; uint32_t segments, pieces; Facing facing; } View; /* pieces: what a rope's segment is cut into */

typedef struct Def { /* a particle system, and the particles of all its instances */
    struct Def *next;
    char *path;
    Rule *emitter, *birth, *rule;
    View *view;
    Child *child;
    uint32_t emitters, births, rules, views, children;
    double maxcount, starttime, sequence;
    double own_rgb[3], own[3]; /* the system's own colour, and as hue, strength and brightness */
    uint8_t loading, ok, listed, world, perspective, hascolor, random_frame, inherits, needs_prev, cp_there, cp_pointer;
    double cp_at[8][3];
    /* playing */
    Particle *p;
    uint32_t n, cap, frame, instances, in_spaces;
    /* Where its particles live: in the layer's space, or in the scene's when they are in "world space" (each is born through
       the layer's place then: `through`) or a particle there started the system (loose: the layer doesn't count at all). */
    uint8_t loose, through;
    double cps[2][8][3], (*cp)[3], cp_before[8][3], cp_moved[8][3]; /* cps: where they are born, and where they live */
    uint8_t cp_known, cp_set;
    uint32_t segments;       /* a trail's; 0: none */
    double every, trail_t;   /* all particles of a system note their place at the same moments: the time since the last */
    double (*trail)[3];
    uint32_t trail_cap, slots, spares, spare_cap, *spare;
} Def;

typedef struct {
    Def *def;
    Place at, home;
    const float *m;          /* a scaled or turned child in world space: applied where particles are born */
    int32_t follow, parent, space;
    uint8_t root, done;
} Instance;

typedef struct {             /* what the layer changes for its copy of the system */
    double count, rate, size, speed, lifetime, alpha, brightness, color[3], cp[8][3], angle[8][3];
} Changes;

typedef struct { int32_t node; double refresh; float m[16], before[16]; int have, had; int16_t (*xy)[2]; uint8_t (*rgb)[4]; uint32_t n, cap, cap2; double dt; } Image;

struct Parts {
    Scene *s;
    Def *defs, **list;
    uint32_t lists;
    Instance *inst;
    Emit *emits;
    uint32_t insts, inst_cap, emit_cap, stride;
    Kin *kin;
    Space *space;
    uint32_t kins, kin_cap, spaces, space_cap, draws;
    int32_t kin_free, space_free;
    uint32_t rnd;
    double seed, t, sim_t, layer_t;
    int played, placed, begun;
    float m[16], back[16];
    double pointer[3];
    Changes first;           /* as the scene file has them: for the head start */
    Changes tied, seen, ch;  /* as the scene has them now, as they were, and in use: the colour as 0 to 1 */
    uint8_t color_set, color_255, cp_set, angle_set;
    uint8_t paused;          /* by a script: the root's emitters stand still */
    Image *image;            /* one for each of the root's emitters */
    uint32_t images;
};

/* ---- numbers ---- */

static double chance(Parts *q) /* mulberry32: the same particles on every run */
{
    uint32_t t = q->rnd += 0x6D2B79F5u;
    t = (t ^ t >> 15) * (t | 1);
    t ^= t + (t ^ t >> 7) * (t | 61);
    return (t ^ t >> 14) / 4294967296.0;
}

/* The textbook simplex noise with Perlin's table of 256 numbers. */
static const uint8_t kPerm[256] = {
    151, 160, 137, 91, 90, 15, 131, 13, 201, 95, 96, 53, 194, 233, 7, 225, 140, 36, 103, 30, 69, 142, 8, 99, 37, 240, 21, 10, 23, 190, 6, 148,
    247, 120, 234, 75, 0, 26, 197, 62, 94, 252, 219, 203, 117, 35, 11, 32, 57, 177, 33, 88, 237, 149, 56, 87, 174, 20, 125, 136, 171, 168, 68, 175,
    74, 165, 71, 134, 139, 48, 27, 166, 77, 146, 158, 231, 83, 111, 229, 122, 60, 211, 133, 230, 220, 105, 92, 41, 55, 46, 245, 40, 244, 102, 143, 54,
    65, 25, 63, 161, 1, 216, 80, 73, 209, 76, 132, 187, 208, 89, 18, 169, 200, 196, 135, 130, 116, 188, 159, 86, 164, 100, 109, 198, 173, 186, 3, 64,
    52, 217, 226, 250, 124, 123, 5, 202, 38, 147, 118, 126, 255, 82, 85, 212, 207, 206, 59, 227, 47, 16, 58, 17, 182, 189, 28, 42, 223, 183, 170, 213,
    119, 248, 152, 2, 44, 154, 163, 70, 221, 153, 101, 155, 167, 43, 172, 9, 129, 22, 39, 253, 19, 98, 108, 110, 79, 113, 224, 232, 178, 185, 112, 104,
    218, 246, 97, 228, 251, 34, 242, 193, 238, 210, 144, 12, 191, 179, 162, 241, 81, 51, 145, 235, 249, 14, 239, 107, 49, 192, 214, 31, 181, 199, 106, 157,
    184, 84, 204, 176, 115, 121, 50, 45, 127, 4, 150, 254, 138, 236, 205, 93, 222, 114, 67, 29, 24, 72, 243, 141, 128, 195, 78, 66, 215, 61, 156, 180 };
#define PERM(i) kPerm[(i) & 255]

static double corner3(uint32_t h, double x, double y, double z)
{
    static const int8_t kWay[12][3] = { { 1, 1, 0 }, { -1, 1, 0 }, { 1, -1, 0 }, { -1, -1, 0 }, { 1, 0, 1 }, { -1, 0, 1 }, { 1, 0, -1 }, { -1, 0, -1 },
        { 0, 1, 1 }, { 0, -1, 1 }, { 0, 1, -1 }, { 0, -1, -1 } };
    double q = 0.6 - x * x - y * y - z * z;
    const int8_t *g = kWay[PERM(h) % 12];
    return q < 0 ? 0 : q * q * q * q * (g[0] * x + g[1] * y + g[2] * z);
}

static double simplex3(double x, double y, double z)
{
    double s = (x + y + z) / 3, fi = nat_floor(x + s), fj = nat_floor(y + s), fk = nat_floor(z + s), t = (fi + fj + fk) / 6;
    double x0 = x - (fi - t), y0 = y - (fj - t), z0 = z - (fk - t);
    uint32_t i = (uint32_t)(int64_t)(fi > -4e18 && fi < 4e18 ? fi : 0), j = (uint32_t)(int64_t)(fj > -4e18 && fj < 4e18 ? fj : 0), k = (uint32_t)(int64_t)(fk > -4e18 && fk < 4e18 ? fk : 0);
    int xy = x0 >= y0, yz = y0 >= z0, xz = x0 >= z0;
    uint32_t a[3], b[3]; /* which of the six pieces of the cell the point is in: the corners on the way */
    a[0] = xy && xz;
    a[1] = !xy && yz;
    a[2] = !a[0] && !a[1];
    b[0] = xy || xz;
    b[1] = !xy || yz;
    b[2] = !(b[0] && b[1]);
    return 32 * (corner3(i + PERM(j + PERM(k)), x0, y0, z0) +
        corner3(i + a[0] + PERM(j + a[1] + PERM(k + a[2])), x0 - a[0] + 1.0 / 6, y0 - a[1] + 1.0 / 6, z0 - a[2] + 1.0 / 6) +
        corner3(i + b[0] + PERM(j + b[1] + PERM(k + b[2])), x0 - b[0] + 2.0 / 6, y0 - b[1] + 2.0 / 6, z0 - b[2] + 2.0 / 6) +
        corner3(i + 1 + PERM(j + 1 + PERM(k + 1)), x0 - 0.5, y0 - 0.5, z0 - 0.5));
}

static double simplex1(double x)
{
    double f = nat_floor(x), sum = 0;
    int c;
    for (c = 0; c < 2; c++) {
        double d = x - f - c, q = 1 - d * d;
        uint32_t h = PERM((uint32_t)(int64_t)(f > -4e18 && f < 4e18 ? f : 0) + (uint32_t)c);
        sum += q * q * q * q * ((h & 7) + 1) * (h & 8 ? -1 : 1) * d;
    }
    return 0.395 * sum;
}

/* Wallpaper Engine's own flat noise for the remap shapes: a whole-number seed picks the slopes. */
static double corner2(uint32_t h, double x, double y)
{
    double t = 0.5 - x * x - y * y;
    int32_t i;
    if (t <= 0)
        return 0;
    i = (int32_t)(h * 0x27D4EB2Du);
    i ^= i >> 15;
    x = i & 1 ? -x : x;
    y = i & 2 ? -y : y;
    return (i & 4 ? y * 2.41421356237309504880 + x : x * 2.41421356237309504880 + y) * t * t * t * t;
}

static double simplex2(int32_t seed, double x, double y)
{
    const double skew = 0.36602540378443864676, back = 0.21132486540518711775, c = 1 - 2 * back;
    const uint32_t px = 501125321u, py = 1136930381u, sd = (uint32_t)seed;
    double s = (x + y) * skew, i = nat_floor(x + s), j = nat_floor(y + s), t = (i + j) * back, x0 = x - (i - t), y0 = y - (j - t);
    uint32_t xi = (uint32_t)(int64_t)(i > -4e18 && i < 4e18 ? i : 0) * px, yj = (uint32_t)(int64_t)(j > -4e18 && j < 4e18 ? j : 0) * py;
    int r = y0 < x0;
    return 38.283687591552734 * (corner2(xi ^ yj ^ sd, x0, y0) + corner2((xi + (r ? px : 0)) ^ (yj + (r ? 0 : py)) ^ sd, x0 - r + back, y0 - !r + back) +
        corner2((xi + px) ^ (yj + py) ^ sd, x0 - c, y0 - c));
}

static double fbm2(int32_t seed, double x, double octaves)
{
    double sum = 0, amp = 1, total = 0;
    int k, n = octaves > 1 ? octaves < 30 ? (int)octaves + (octaves > (int)octaves) : 30 : 1;
    for (k = 0; k < n && k < octaves; k++, amp *= 0.5)
        total += amp;
    amp = total > 0 ? 1 / total : 0;
    for (k = 0; k < n; k++, amp *= 0.5, x *= 2)
        sum += simplex2((int32_t)((uint32_t)seed + (uint32_t)k), x, 0) * amp;
    return sum;
}

static int32_t float_bits(double x) { float f = (float)x; int32_t i; memcpy(&i, &f, 4); return i; }
static double bits_float(int32_t i) { float f; memcpy(&f, &i, 4); return f; }

static double sine(double x) { double s, c; nat_sincos(x, &s, &c); return s; }
static double lerp(double a, double b, double t) { return a + (b - a) * t; }
static double part(double x) { return x > 0 ? x < 1 ? x : 1 : 0; }
static double least(double a, double b) { return a < b ? a : b; }
static double most(double a, double b) { return a > b ? a : b; }
static double away(double x) { return x < 0 ? -x : x; }
static double whole(double x) { return x < 0 ? -nat_floor(-x) : nat_floor(x); } /* towards 0 */
static double rounded(double x) { return nat_floor(x + 0.5); }
static double ranged(double lo, double hi, double r, double e) { return lerp(lo, hi, e != 0 && e != 1 ? nat_pow(r, e) : r); }
static double ramp(double x, double a, double b) { return b <= a ? x >= a : part((x - a) / (b - a)); }
static double dot(const double *a, const double *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
static double len(const double *a) { return nat_sqrt(dot(a, a)); }
static void sub(double *o, const double *a, const double *b) { o[0] = a[0] - b[0]; o[1] = a[1] - b[1]; o[2] = a[2] - b[2]; }
static void add(double *o, const double *a, double k) { o[0] += a[0] * k; o[1] += a[1] * k; o[2] += a[2] * k; }
static void copy3(double *o, const double *a) { memcpy(o, a, 3 * sizeof *o); }
static void cross(double *o, const double *a, const double *b)
{
    double x = a[1] * b[2] - a[2] * b[1], y = a[2] * b[0] - a[0] * b[2];
    o[2] = a[0] * b[1] - a[1] * b[0];
    o[0] = x;
    o[1] = y;
}
static void unit(double *o, const double *a, const double *otherwise)
{
    double l = len(a);
    int i;
    for (i = 0; i < 3; i++)
        o[i] = l > 0 ? a[i] / l : otherwise[i];
}
static const double kZero[3] = { 0, 0, 0 }, kX[3] = { 1, 0, 0 }, kY[3] = { 0, 1, 0 }, kZ[3] = { 0, 0, 1 };

static void turn(double *v, const double *axis, double angle) /* counter-clockwise */
{
    double k[3], x[3], s, c, d;
    int i;
    unit(k, axis, kZ);
    nat_sincos(angle, &s, &c);
    d = dot(k, v) * (1 - c);
    cross(x, k, v);
    for (i = 0; i < 3; i++)
        v[i] = v[i] * c + x[i] * s + k[i] * d;
}

static void turn_by(double *v, const double *angles) /* around x, then y, then z */
{
    if (!angles || !(angles[0] || angles[1] || angles[2]))
        return;
    turn(v, kX, angles[0]);
    turn(v, kY, angles[1]);
    turn(v, kZ, angles[2]);
}

static void point(double *o, const float *m, const double *v)
{
    double t[3];
    int i;
    for (i = 0; i < 3; i++)
        t[i] = (double)m[i] * v[0] + (double)m[4 + i] * v[1] + (double)m[8 + i] * v[2] + m[12 + i];
    copy3(o, t);
}

static void to_hsv(double *o, const double *c)
{
    double hi = most(c[0], most(c[1], c[2])), d = hi - least(c[0], least(c[1], c[2])), h;
    o[0] = o[1] = 0;
    o[2] = hi;
    if (d < 1e-5 || hi <= 0)
        return;
    h = c[0] >= hi ? (c[1] - c[2]) / d : c[1] >= hi ? (c[2] - c[0]) / d + 2 : (c[0] - c[1]) / d + 4;
    h /= 6;
    o[0] = h < 0 ? h + 1 : h;
    o[1] = d / hi;
}

static void from_hsv(double *o, double h, double s, double v)
{
    double hh = h * 6 - whole(h) * 6, c = v * s, x, m = v - c;
    int i;
    if (hh >= 6)
        hh -= 6;
    x = c * (1 - away(hh - whole(hh / 2) * 2 - 1));
    o[0] = o[1] = o[2] = 0;
    if (hh >= 0) { /* a hue below 0 gives grey, as in Wallpaper Engine */
        static const uint8_t kBig[6] = { 0, 1, 1, 2, 2, 0 }, kSmall[6] = { 1, 0, 2, 1, 0, 2 };
        i = (int)hh;
        o[kBig[i]] = c;
        o[kSmall[i]] = x;
    }
    for (i = 0; i < 3; i++)
        o[i] += m;
}

/* A colour moved by the difference between the set colour and the middle of its range; grey takes the set hue. */
static void retint(double *c, const double *by, double hue)
{
    double h[3];
    to_hsv(h, c);
    hue = h[1] < 0.01 ? hue : h[0] + by[0];
    from_hsv(c, hue - nat_floor(hue), part(h[1] + by[1]), part(h[2] + by[2]));
}

/* ---- loading: the settings of each rule, and what Wallpaper Engine fills in when a file leaves one out ---- */

enum { E_SPHERE = 1, E_BOX, E_LAYER,
    I_LIFE, I_SIZE, I_ALPHA, I_COLOR, I_HSV, I_LIST, I_VELOCITY, I_ROTATION, I_SPIN, I_GUST, I_OFFSET, I_AROUND, I_BETWEEN, I_REMAP, I_INHERIT,
    O_MOVE, O_SPIN, O_FADE, O_SIZE, O_ALPHA, O_COLOR, O_SWING_ALPHA, O_SWING_SIZE, O_SWING, O_TURBULENCE, O_VORTEX, O_VORTEX2, O_ATTRACT, O_CAP,
    O_SLOW, O_KEEP, O_KEEP_BETWEEN, O_BOIDS, O_PLANE, O_BALL, O_BOUNDS, O_QUAD, O_MODEL, O_REMAP, O_INHERIT };
static const struct { const char *name; uint8_t kind; } kRules[] = {
    { "sphererandom", E_SPHERE }, { "boxrandom", E_BOX }, { "layerimage", E_LAYER }, { "lifetimerandom", I_LIFE }, { "sizerandom", I_SIZE },
    { "alpharandom", I_ALPHA }, { "colorrandom", I_COLOR }, { "hsvcolorrandom", I_HSV }, { "colorlist", I_LIST }, { "velocityrandom", I_VELOCITY },
    { "rotationrandom", I_ROTATION }, { "angularvelocityrandom", I_SPIN }, { "turbulentvelocityrandom", I_GUST }, { "positionoffsetrandom", I_OFFSET },
    { "mapsequencearoundcontrolpoint", I_AROUND }, { "mapsequencebetweencontrolpoints", I_BETWEEN }, { "remapinitialvalue", I_REMAP },
    { "inheritinitialvaluefromevent", I_INHERIT }, { "movement", O_MOVE }, { "angularmovement", O_SPIN }, { "alphafade", O_FADE }, { "sizechange", O_SIZE },
    { "alphachange", O_ALPHA }, { "colorchange", O_COLOR }, { "oscillatealpha", O_SWING_ALPHA }, { "oscillatesize", O_SWING_SIZE },
    { "oscillateposition", O_SWING }, { "turbulence", O_TURBULENCE }, { "vortex", O_VORTEX }, { "vortex_v2", O_VORTEX2 }, { "controlpointattract", O_ATTRACT },
    { "capvelocity", O_CAP }, { "reducemovementnearcontrolpoint", O_SLOW }, { "maintaindistancetocontrolpoint", O_KEEP },
    { "maintaindistancebetweencontrolpoints", O_KEEP_BETWEEN }, { "boids", O_BOIDS }, { "collisionplane", O_PLANE }, { "collisionsphere", O_BALL },
    { "collisionbounds", O_BOUNDS }, { "collisionquad", O_QUAD }, { "collisionmodel", O_MODEL }, { "remapvalue", O_REMAP }, { "inheritvaluefromevent", O_INHERIT } };

/* An emitter's: more[0..5] are rate, instantaneous, delay, duration, most of a period; freq and time the periods on and off. */
#define R(f) (uint16_t)offsetof(Rule, f)
static const struct { uint8_t first, last, n; const char *name; uint16_t at; double def[3]; } kSettings[] = {
    { E_SPHERE, E_LAYER, 1, "rate", R(more[0]), { 10 } }, { E_SPHERE, E_LAYER, 1, "instantaneous", R(more[1]), { 0 } }, { E_SPHERE, E_LAYER, 1, "delay", R(more[2]), { 0 } },
    { E_SPHERE, E_LAYER, 1, "duration", R(more[3]), { 0 } }, { E_SPHERE, E_LAYER, 1, "maxtoemitperperiod", R(more[4]), { 0 } },
    { E_SPHERE, E_LAYER, 3, "origin", R(origin), { 0, 0, 0 } }, { E_SPHERE, E_LAYER, 3, "directions", R(axis), { 1, 1, 0 } }, { E_SPHERE, E_LAYER, 3, "sign", R(side), { 0, 0, 0 } },
    { E_SPHERE, E_LAYER, 1, "speedmin", R(speed[0]), { 0 } }, { E_SPHERE, E_LAYER, 1, "speedmax", R(speed[1]), { 0 } },
    { E_SPHERE, E_LAYER, 1, "minperiodicduration", R(freq[0]), { 2 } }, { E_SPHERE, E_LAYER, 1, "maxperiodicduration", R(freq[1]), { 3 } },
    { E_SPHERE, E_LAYER, 1, "minperiodicdelay", R(time[0]), { 1 } }, { E_SPHERE, E_LAYER, 1, "maxperiodicdelay", R(time[1]), { 2 } },
    { E_SPHERE, E_SPHERE, 1, "distancemin", R(dist[0]), { 0 } }, { E_SPHERE, E_SPHERE, 1, "distancemax", R(dist[1]), { 256 } },
    { E_BOX, E_BOX, 3, "distancemin", R(min), { 0, 0, 0 } }, { E_BOX, E_BOX, 3, "distancemax", R(max), { 256, 256, 0 } },
    { E_LAYER, E_LAYER, 3, "offsetmin", R(min), { 0, 0, 0 } }, { E_LAYER, E_LAYER, 3, "offsetmax", R(max), { 0, 0, 0 } },
    { I_LIFE, I_SPIN, 1, "exponent", R(exponent), { 1 } },
    { I_LIFE, I_LIFE, 1, "min", R(min), { 0 } }, { I_LIFE, I_LIFE, 1, "max", R(max), { 1 } }, { I_SIZE, I_SIZE, 1, "min", R(min), { 5 } }, { I_SIZE, I_SIZE, 1, "max", R(max), { 50 } },
    { I_ALPHA, I_ALPHA, 1, "min", R(min), { 0.05 } }, { I_ALPHA, I_ALPHA, 1, "max", R(max), { 1 } },
    { I_COLOR, I_COLOR, 3, "min", R(min), { 0, 0, 0 } }, { I_COLOR, I_COLOR, 3, "max", R(max), { 255, 255, 255 } },
    { I_HSV, I_HSV, 1, "huemin", R(min[0]), { 0 } }, { I_HSV, I_HSV, 1, "huemax", R(max[0]), { 1 } }, { I_HSV, I_HSV, 1, "saturationmin", R(min[1]), { 0.5 } },
    { I_HSV, I_HSV, 1, "saturationmax", R(max[1]), { 1 } }, { I_HSV, I_HSV, 1, "valuemin", R(min[2]), { 0.5 } }, { I_HSV, I_HSV, 1, "valuemax", R(max[2]), { 1 } },
    { I_HSV, I_HSV, 1, "huesteps", R(more[0]), { 6 } },
    { I_VELOCITY, I_VELOCITY, 3, "min", R(min), { -32, -32, 0 } }, { I_VELOCITY, I_VELOCITY, 3, "max", R(max), { 32, 32, 0 } },
    { I_ROTATION, I_ROTATION, 3, "min", R(min), { 0, 0, 0 } }, { I_ROTATION, I_ROTATION, 3, "max", R(max), { 0, 0, TAU } },
    { I_SPIN, I_SPIN, 3, "min", R(min), { 0, 0, -5 } }, { I_SPIN, I_SPIN, 3, "max", R(max), { 0, 0, 5 } },
    { I_GUST, I_GUST, 1, "speedmin", R(speed[0]), { 100 } }, { I_GUST, I_GUST, 1, "speedmax", R(speed[1]), { 250 } }, { I_GUST, I_GUST, 1, "phasemin", R(phase[0]), { 0 } },
    { I_GUST, I_GUST, 1, "phasemax", R(phase[1]), { 0.1 } }, { I_GUST, I_GUST, 1, "timescale", R(time[0]), { 1 } }, { I_GUST, I_GUST, 1, "scale", R(scale[0]), { 1 } },
    { I_GUST, I_GUST, 1, "offset", R(more[0]), { 0 } }, { I_GUST, I_GUST, 3, "forward", R(axis), { 0, 1, 0 } }, { I_GUST, I_GUST, 3, "right", R(side), { 0, 0, 1 } },
    { I_OFFSET, I_OFFSET, 1, "distance", R(dist[0]), { 100 } },
    { I_AROUND, I_BETWEEN, 1, "count", R(more[0]), { 32 } }, { I_AROUND, I_BETWEEN, 3, "bounds", R(origin), { 0, 1, 0 } },
    { I_AROUND, I_AROUND, 3, "speedmin", R(min), { 0, 0, 0 } }, { I_AROUND, I_AROUND, 3, "speedmax", R(max), { 0, 0, 0 } }, { I_AROUND, I_AROUND, 3, "axis", R(axis), { 0, 0, 1 } },
    { I_BETWEEN, I_BETWEEN, 1, "arcamount", R(more[1]), { 0.3 } }, { I_BETWEEN, I_BETWEEN, 1, "sizereductionamount", R(more[2]), { 0.9 } },
    { I_BETWEEN, I_BETWEEN, 3, "arcdirection", R(axis), { 0, 1, 0 } },
    { O_MOVE, O_MOVE, 3, "gravity", R(axis), { 0, 0, 0 } }, { O_SPIN, O_SPIN, 3, "force", R(axis), { 0, 0, 0 } }, { O_MOVE, O_SPIN, 1, "drag", R(more[0]), { 0 } },
    { O_FADE, O_FADE, 1, "fadeintime", R(time[0]), { 0.5 } }, { O_FADE, O_FADE, 1, "fadeouttime", R(time[1]), { 0.5 } },
    { O_SIZE, O_ALPHA, 1, "startvalue", R(min), { 1 } }, { O_SIZE, O_ALPHA, 1, "endvalue", R(max), { 0 } }, { O_COLOR, O_COLOR, 3, "startvalue", R(min), { 1, 1, 1 } },
    { O_COLOR, O_COLOR, 3, "endvalue", R(max), { 0, 0, 0 } }, { O_SIZE, O_COLOR, 1, "starttime", R(time[0]), { 0 } }, { O_SIZE, O_COLOR, 1, "endtime", R(time[1]), { 1 } },
    { O_SWING_ALPHA, O_SWING, 1, "frequencymin", R(freq[0]), { 1 } }, { O_SWING_ALPHA, O_SWING_SIZE, 1, "frequencymax", R(freq[1]), { 10 } }, { O_SWING, O_SWING, 1, "frequencymax", R(freq[1]), { 5 } },
    { O_SWING_ALPHA, O_SWING, 1, "phasemin", R(phase[0]), { 0 } }, { O_SWING_ALPHA, O_SWING, 1, "phasemax", R(phase[1]), { TAU } },
    { O_SWING_ALPHA, O_SWING_ALPHA, 1, "scalemin", R(scale[0]), { 0 } }, { O_SWING_ALPHA, O_SWING_ALPHA, 1, "scalemax", R(scale[1]), { 1 } },
    { O_SWING_SIZE, O_SWING_SIZE, 1, "scalemin", R(scale[0]), { 0.8 } }, { O_SWING_SIZE, O_SWING_SIZE, 1, "scalemax", R(scale[1]), { 1.2 } },
    { O_SWING, O_SWING, 1, "scalemin", R(scale[0]), { 0 } }, { O_SWING, O_SWING, 1, "scalemax", R(scale[1]), { 10 } }, { O_SWING, O_TURBULENCE, 3, "mask", R(axis), { 1, 1, 0 } },
    { O_TURBULENCE, O_TURBULENCE, 1, "timescale", R(time[0]), { 20 } }, { O_TURBULENCE, O_TURBULENCE, 1, "scale", R(scale[0]), { 0.01 } },
    { O_TURBULENCE, O_TURBULENCE, 1, "speedmin", R(speed[0]), { 500 } }, { O_TURBULENCE, O_TURBULENCE, 1, "speedmax", R(speed[1]), { 1000 } },
    { O_TURBULENCE, O_TURBULENCE, 1, "phasemin", R(phase[0]), { 0 } }, { O_TURBULENCE, O_TURBULENCE, 1, "phasemax", R(phase[1]), { 0 } },
    { O_VORTEX, O_VORTEX, 3, "offset", R(origin), { 0, 0, 0 } }, { O_VORTEX, O_VORTEX2, 3, "axis", R(axis), { 0, 0, 1 } },
    { O_VORTEX, O_VORTEX2, 1, "distanceinner", R(dist[0]), { 500 } }, { O_VORTEX, O_VORTEX2, 1, "distanceouter", R(dist[1]), { 650 } },
    { O_VORTEX, O_VORTEX2, 1, "speedinner", R(speed[0]), { 2500 } }, { O_VORTEX, O_VORTEX2, 1, "speedouter", R(speed[1]), { 0 } },
    { O_VORTEX2, O_VORTEX2, 1, "centerforce", R(more[0]), { 1 } }, { O_VORTEX2, O_VORTEX2, 1, "ringradius", R(more[1]), { 300 } }, { O_VORTEX2, O_VORTEX2, 1, "ringwidth", R(more[2]), { 50 } },
    { O_VORTEX2, O_VORTEX2, 1, "ringpulldistance", R(more[3]), { 50 } }, { O_VORTEX2, O_VORTEX2, 1, "ringpullforce", R(more[4]), { 10 } },
    { O_ATTRACT, O_ATTRACT, 1, "scale", R(scale[0]), { 512 } }, { O_ATTRACT, O_ATTRACT, 1, "threshold", R(dist[0]), { 512 } }, { O_ATTRACT, O_ATTRACT, 1, "deletethreshold", R(dist[1]), { 15 } },
    { O_CAP, O_CAP, 1, "maxspeed", R(speed[0]), { 100 } }, { O_BOIDS, O_BOIDS, 1, "maxspeed", R(speed[0]), { 500 } },
    { O_SLOW, O_SLOW, 1, "distanceinner", R(dist[0]), { 100 } }, { O_SLOW, O_SLOW, 1, "distanceouter", R(dist[1]), { 350 } }, { O_SLOW, O_SLOW, 1, "reductioninner", R(more[0]), { 100 } },
    { O_SLOW, O_SLOW, 1, "reductionouter", R(more[1]), { 0 } }, { O_KEEP, O_KEEP, 1, "distance", R(dist[0]), { 200 } }, { O_KEEP, O_KEEP, 1, "variablestrength", R(more[0]), { 0 } },
    { O_BOIDS, O_BOIDS, 1, "separationthreshold", R(dist[0]), { 20 } }, { O_BOIDS, O_BOIDS, 1, "neighborthreshold", R(dist[1]), { 50 } },
    { O_BOIDS, O_BOIDS, 1, "separationfactor", R(more[0]), { 15 } }, { O_BOIDS, O_BOIDS, 1, "alignmentfactor", R(more[1]), { 1 } }, { O_BOIDS, O_BOIDS, 1, "cohesionfactor", R(more[2]), { 2 } },
    { O_PLANE, O_MODEL, 1, "bouncefactor", R(more[0]), { 0.5 } }, { O_PLANE, O_QUAD, 3, "plane", R(axis), { 0, 1, 0 } }, { O_PLANE, O_PLANE, 1, "distance", R(dist[0]), { -150 } },
    { O_BALL, O_BALL, 3, "origin", R(origin), { 0, -200, 0 } }, { O_BALL, O_BALL, 1, "radius", R(dist[0]), { 50 } }, { O_QUAD, O_QUAD, 3, "origin", R(origin), { 0, -150, 0 } },
    { O_QUAD, O_QUAD, 3, "forward", R(side), { 0, 0, 1 } }, { O_QUAD, O_QUAD, 3, "size", R(min), { 200, 200, 0 } } };
#undef R

static const char *const kBehaviours[] = { "bounce", "slide", "stop", "delete", NULL }, *const kEnds[] = { "repeat", "mirror", NULL };
static const char *const kInherit[] = { "setcolor", "multiplycolor", "setopacity", "multiplyopacity", "setcoloropacity", "multiplycoloropacity", "setvelocity",
    "addvelocity", "setsize", "multiplysize", "setrotation", "addrotation", "setangularvelocity", "addangularvelocity", NULL };
static const char *const kValues[] = { "lifetimefraction", "maxlifetime", "size", "opacity", "speed", "rotation", "angularspeed", "distancetocontrolpoint",
    "positionbetweentwocontrolpoints", "runtime", "timeofday", "particlesystemtime", "layertime", "color", "position", "velocity", "controlpoint",
    "deltatocontrolpoint", "directiontocontrolpoint", "layerorigin", NULL };
enum { V_FRACTION, V_LIFE, V_SIZE, V_OPACITY, V_SPEED, V_ROTATION, V_SPIN, V_DISTANCE, V_ON_LINE, V_RUNTIME, V_DAY, V_SYSTEM_TIME, V_LAYER_TIME, V_COLOR,
    V_POSITION, V_VELOCITY, V_POINT, V_DELTA, V_DIRECTION, V_ORIGIN };
static const char *const kParts[] = { "all", "x", "y", "z", "sum", "average", "max", "min", NULL };
static const char *const kShapes[] = { "none", "sine", "square", "saw", "triangle", "simplexnoise", "fbmnoise", NULL };
static const char *const kWays[] = { "remap", "multiply", "add", "subtract", NULL };

static uint8_t pick(Scene *s, Ref r, const char *const *list, uint8_t def)
{
    char t[40];
    uint8_t i;
    uint32_t k;
    r = value(s, r);
    if (type_of(r) != JS_STRING || js_str(r.j, r.v, t, sizeof t) >= sizeof t)
        return def;
    for (k = 0; t[k]; k++)
        if (t[k] >= 'A' && t[k] <= 'Z')
            t[k] = (char)(t[k] + 32);
    for (i = 0; list[i]; i++)
        if (text_is(list[i], t))
            return i;
    return def;
}

static void three(Scene *s, Ref r, const double *def, double *out)
{
    double v[3];
    uint32_t n = numbers_exact(value(s, r), v, 3), i;
    for (i = 0; i < 3; i++)
        out[i] = i < n ? v[i] : def[i];
}

static void same_for_all(Scene *s, Ref r, double def, double *out) /* one number written as text counts for all three too */
{
    double v[3], d[3];
    d[0] = d[1] = d[2] = def;
    three(s, r, d, out);
    if (numbers_exact(value(s, r), v, 3) == 1)
        out[1] = out[2] = out[0];
}

static double one(Scene *s, Ref r, double def) { return number(value(s, r), def); }
static int whole_of(double d) { return d > -2e9 && d < 2e9 ? (int)d : 0; }
static uint8_t point_of(Scene *s, Ref o, const char *name, double def)
{
    double d = one(s, in(o, name), def);
    return (uint8_t)(d > 0 ? d < 7 ? (int)d : 7 : 0);
}

static void blending(Scene *s, Ref o, Rule *c)
{
    static const char *const kNames[4] = { "blendinstart", "blendinend", "blendoutstart", "blendoutend" };
    double *b = c->blend, start, end;
    int i, there[4];
    for (i = 0; i < 4; i++) {
        Ref r = in(o, kNames[i]);
        there[i] = r.v && type_of(r) != JS_NULL;
        b[i] = one(s, r, i > 1);
    }
    c->blend_in = (uint8_t)(there[0] || there[1]);
    c->blend_out = (uint8_t)(there[2] || there[3]);
    /* It counts as blended only when these times differ enough from none; some rules work differently then. */
    start = least(b[0], b[1] - 0.0001);
    end = most(b[3], b[2] + 0.0001);
    c->blended = (b[1] > 0.01 || b[2] < 0.99) && (b[2] - b[1] > 0.01 || b[1] - start > 0.01 || end - b[2] > 0.01);
}

static void remap_settings(Scene *s, Ref o, Rule *c)
{
    double hi[3];
    int i;
    c->how[0] = pick(s, in(o, "input"), kValues, V_FRACTION);
    c->how[1] = pick(s, in(o, "output"), kValues, V_SIZE);
    c->how[2] = pick(s, in(o, "inputcomponent"), kParts, 0);
    c->how[3] = pick(s, in(o, "outputcomponent"), kParts, 0);
    c->how[4] = pick(s, in(o, "transformfunction"), kShapes, 0);
    c->how[5] = pick(s, in(o, "operation"), kWays, 1);
    c->more[0] = one(s, in(o, "transforminputscale"), 2);
    c->more[1] = one(s, in(o, "transformoctaves"), 3);
    c->cp[0] = point_of(s, o, "inputcontrolpoint0", 0);
    c->cp[1] = point_of(s, o, "inputcontrolpoint1", 1);
    c->cp[2] = point_of(s, o, "outputcontrolpoint0", 0);
    c->cp[3] = point_of(s, o, "outputcontrolpoint1", 1);
    /* min and max: where the input starts, and 1 / its range; axis and side: the same for the output, plain */
    same_for_all(s, in(o, "inputrangemin"), 0, c->min);
    same_for_all(s, in(o, "inputrangemax"), 1, hi);
    for (i = 0; i < 3; i++)
        c->max[i] = 1 / (hi[i] - c->min[i]);
    same_for_all(s, in(o, "outputrangemin"), 0, c->axis);
    same_for_all(s, in(o, "outputrangemax"), 1, hi);
    sub(c->side, hi, c->axis);
}

static void rule(Scene *s, Ref o, Rule *c)
{
    uint32_t i;
    double v[3];
    Ref r;
    for (i = 0; i < sizeof kSettings / sizeof *kSettings; i++) {
        double *to = (double *)(void *)((uint8_t *)c + kSettings[i].at);
        if (c->kind < kSettings[i].first || c->kind > kSettings[i].last)
            continue;
        if (kSettings[i].n == 3)
            three(s, in(o, kSettings[i].name), kSettings[i].def, to);
        else
            *to = one(s, in(o, kSettings[i].name), kSettings[i].def[0]);
    }
    c->flags = whole_of(one(s, in(o, "flags"), c->kind == O_BOIDS));
    c->cp[0] = point_of(s, o, c->kind == I_BETWEEN || c->kind == O_KEEP_BETWEEN ? "controlpointstart" : "controlpoint", 0);
    c->cp[1] = point_of(s, o, "controlpointend", 1);
    blending(s, o, c);
    v[0] = one(s, in(o, "audioprocessingmode"), 0);
    c->sound = (uint8_t)(v[0] == 1 ? 1 : v[0] == 2 ? 2 : v[0] != 0 ? 3 : 0);
    s->hears |= c->sound != 0;
    v[0] = most(0, least(one(s, in(o, "audioprocessingfrequencystart"), 0), 15));
    v[1] = most(0, least(one(s, in(o, "audioprocessingfrequencyend"), 15), 15));
    c->band[0] = (uint8_t)least(v[0], v[1]);
    c->band[1] = (uint8_t)most(v[0], v[1]);
    v[0] = v[2] = 0;
    v[1] = 1;
    three(s, in(o, "audioprocessingbounds"), v, v);
    c->loud[0] = v[0];
    c->loud[1] = v[1];
    c->loud_exponent = one(s, in(o, "audioprocessingexponent"), 2);
    switch (c->kind) {
    case I_LIST:
        r = value(s, in(o, "colors"));
        c->colors = type_of(r) == JS_ARRAY ? length_of(r) : r.v && type_of(r) != JS_NULL;
        c->color = keep(s, (c->colors + 1) * sizeof *c->color);
        v[0] = v[1] = v[2] = 1;
        for (i = 0; c->color && i < c->colors; i++)
            three(s, type_of(r) == JS_ARRAY ? item(r, i) : r, v, c->color[i]);
        if (!c->color)
            c->colors = 0;
        break;
    case I_AROUND:
    case I_BETWEEN:
        c->how[0] = pick(s, in(o, "limitbehavior"), kEnds, 0);
        break;
    case I_INHERIT:
    case O_INHERIT:
        c->how[0] = pick(s, in(o, "input"), kInherit, c->kind == I_INHERIT ? 0 : 4);
        break;
    case I_REMAP:
    case O_REMAP:
        remap_settings(s, o, c);
        break;
    case O_VORTEX:
        unit(c->axis, c->axis, kZ);
        break;
    case O_VORTEX2:
        unit(c->axis, len(c->axis) < 0.001 ? kZ : c->axis, kZ);
        break;
    case O_QUAD: /* axis: its front; origin: its middle; min and max: along its two sides, freq: half their lengths */
        c->freq[0] = c->min[1] / 2;
        c->freq[1] = c->min[0] / 2;
        unit(c->axis, c->axis, kY);
        unit(c->side, c->side, kZ);
        cross(v, c->axis, c->side);
        unit(c->max, v, kX);
        cross(v, c->max, c->axis);
        unit(c->min, v, c->side);
        break;
    case O_PLANE:
        unit(c->axis, c->axis, kY);
        break;
    }
    if (c->kind >= O_PLANE && c->kind <= O_MODEL)
        c->how[0] = pick(s, in(o, "collisionbehavior"), kBehaviours, 0);
}

static Rule *rules(Scene *s, Ref list, int first, int last, uint32_t *n)
{
    uint32_t i, k, count = length_of(list);
    Rule *r = keep(s, ((size_t)count + 1) * sizeof *r);
    for (i = 0; r && type_of(list) == JS_ARRAY && i < count; i++) {
        Ref o = item(list, i);
        char *name = text_of(s, in(o, "name"));
        for (k = 0; name && k < sizeof kRules / sizeof *kRules; k++)
            if (kRules[k].kind >= first && kRules[k].kind <= last && text_is(kRules[k].name, name)) {
                r[*n].kind = kRules[k].kind;
                if (kRules[k].kind == O_MODEL)
                    cannot(s, "particles that bounce off a 3D model: they pass through it", NULL);
                rule(s, o, &r[(*n)++]);
                break;
            }
    }
    return r;
}

static int ends(const char *t, const char *with)
{
    size_t a = strlen(t), b = strlen(with);
    return a >= b && !memcmp(t + a - b, with, b);
}

static void view(Scene *s, const Node *node, Def *d, Ref o, Ref file, Ref pass, Recipe *r)
{
    View *v = &d->view[d->views];
    char *name = o.v ? text_of(s, in(o, "name")) : NULL, *shader = text_of(s, in(pass, "shader"));
    double n, axis[3];
    int i;
    Ref none = { 0 };
    name = name ? name : "sprite";
    if (!shader)
        return;
    v->rope = text_after(name, "rope") != NULL;
    v->trail = (uint8_t)ends(name, "trail");
    n = rounded(one(s, in(o, "segments"), 4));
    v->segments = n > 1 ? n < MOST_SEGMENTS ? (uint32_t)n : MOST_SEGMENTS : 1;
    n = rounded(one(s, in(o, "subdivision"), v->trail ? 1 : 4));
    v->pieces = v->rope && n > 0 ? (n < MOST_CUTS ? (uint32_t)n : MOST_CUTS) + 1 : 1;
    v->length = one(s, in(o, "length"), v->rope ? 1 : 0.05);
    v->longest = one(s, in(o, "maxlength"), 10);
    v->shortest = one(s, in(o, "minlength"), 0);
    v->facing.how = same_text(in(o, "orientation"), "upright") ? 1 : same_text(in(o, "orientation"), "fixed") ? 2 : 0;
    v->facing.world = (uint8_t)((int32_t)one(s, in(o, "flags"), 0) & 1);
    three(s, in(o, "axis"), kZero, axis);
    for (i = 0; i < 3; i++)
        v->facing.axis[i] = (float)axis[i];
    memset(r, 0, sizeof *r);
    r->shader = v->rope && text_is(shader, "genericparticle") ? "genericropeparticle" : shader; /* a rope keeps the sprites' name in its file */
    r->corners = v->rope ? GFX_ROPE : GFX_SPRITES;
    r->sheet = v->rope ? 0 : d->random_frame || truth(value(s, in(file, "noframeblending")), 0) ? 1 : 2;
    recipe_options(s, r, in(pass, "combos"));
    recipe_option(r, "GS_ENABLED", 0);
    recipe_option(r, "THICKFORMAT", 1);
    recipe_option(r, "TRAILRENDERER", v->trail);
    if (v->rope)
        recipe_option(r, "ORIENTATION", v->facing.how);
    if (v->rope && truth(value(s, in(o, "uvscrolling")), 0)) {
        recipe_option(r, "TRAILSCROLLALPHA", 1);
        recipe_option(r, "TRAILFADEALPHA", truth(value(s, in(o, "fadealpha")), 0));
        recipe_option(r, "TRAILFADESIZE", truth(value(s, in(o, "fadesize")), 0));
    }
    r->values[0] = in(pass, "constantshadervalues");
    r->given = 1;
    r->by_setting = in(pass, "usershadervalues");
    pictures(s, r, in(pass, "textures"), none, none);
    r->blend = blend_named(s, in(pass, "blending"), BLEND_TRANSLUCENT);
    v->mat = material(s, r);
    if (!v->mat)
        return;
    depth_of(v->mat, pass);
    sources(s, v->mat, node, NULL, -1);
    if (v->rope && v->trail && !d->segments) {
        d->segments = v->segments;
        d->every = v->length / v->segments;
    }
    d->views++;
}

/* A system's own colour: what its file says, or its first start colour (the middle of a range, the first of a
   list), or else what its first colour change starts with. */
static void own_colour(Scene *s, Def *d, Ref said)
{
    static const double kWhite[3] = { 1, 1, 1 };
    double *v = d->own_rgb;
    uint32_t i;
    int k, found = 0;
    copy3(v, kWhite);
    if (said.v && type_of(said) != JS_NULL) {
        three(s, said, kWhite, v);
        found = 1;
    }
    for (i = 0; i < d->births && !found; i++) {
        const Rule *c = &d->birth[i];
        found = 1;
        if (c->kind == I_COLOR) {
            for (k = 0; k < 3; k++)
                v[k] = (c->min[k] + c->max[k]) / 510;
        } else if (c->kind == I_HSV) {
            from_hsv(v, (c->min[0] + c->max[0]) / 2, (c->min[1] + c->max[1]) / 2, (c->min[2] + c->max[2]) / 2);
        } else if (c->kind == I_LIST && c->colors) {
            copy3(v, c->color[0]);
        } else {
            found = 0;
        }
    }
    for (i = 0; i < d->rules && !found; i++)
        if (d->rule[i].kind == O_COLOR) {
            copy3(v, d->rule[i].min);
            found = 1;
        }
    to_hsv(d->own, v);
}

/* A set colour counts only when it isn't the system's own. */
static int recoloured(const Parts *q, const Def *d)
{
    int i;
    for (i = 0; q->color_set && i < 3; i++)
        if (away(q->ch.color[i] - d->own_rgb[i]) >= 0.0035)
            return 1;
    return 0;
}

static Def *def_open(Parts *q, const Node *node, const char *path, int depth, Recipe *r)
{
    static const char *const kTypes[] = { "static", "eventfollow", "eventspawn", "eventdeath", NULL };
    Scene *s = q->s;
    Ref file, pass, list, o;
    Def *d;
    char *t;
    uint32_t i, n;
    for (d = q->defs; d; d = d->next)
        if (d->path && text_is(d->path, path))
            return d->ok ? d : NULL;
    file = scene_json(s, path);
    if (type_of(file) != JS_OBJECT || depth > 8 || !(d = keep(s, sizeof *d)))
        return NULL;
    d->path = keep_text(s, path, strlen(path));
    d->next = q->defs;
    q->defs = d;
    d->maxcount = one(s, in(file, "maxcount"), 100);
    d->starttime = one(s, in(file, "starttime"), 0);
    d->sequence = one(s, in(file, "sequencemultiplier"), 1);
    t = text_of(s, value(s, in(file, "animationmode")));
    d->random_frame = t && text_is(t, "randomframe");
    d->world = whole_of(one(s, in(file, "flags"), 0)) & 1;
    d->perspective = whole_of(one(s, in(file, "flags"), 0)) >> 2 & 1;
    d->hascolor = type_of(value(s, in(file, "hascolor"))) == JS_TRUE;
    d->emitter = rules(s, in(file, "emitter"), E_SPHERE, E_LAYER, &d->emitters);
    d->birth = rules(s, in(file, "initializer"), I_LIFE, I_INHERIT, &d->births);
    d->rule = rules(s, in(file, "operator"), O_MOVE, O_INHERIT, &d->rules);
    if (!d->emitter || !d->birth || !d->rule)
        return NULL;
    own_colour(s, d, in(file, "colorn"));
    for (i = 0; i < d->births; i++)
        d->inherits |= d->birth[i].kind == I_INHERIT;
    for (i = 0; i < d->rules; i++) {
        d->inherits |= d->rule[i].kind == O_INHERIT;
        d->needs_prev |= d->rule[i].kind == O_QUAD || (d->rule[i].kind == O_ATTRACT && d->rule[i].flags & 1);
    }
    list = in(file, "controlpoint");
    for (i = 0; i < length_of(list); i++) {
        double id;
        o = item(list, i);
        id = one(s, in(o, "id"), 0);
        if (!(id >= 0 && id < 8))
            continue;
        d->cp_there |= (uint8_t)(1 << (int)id);
        three(s, in(o, "offset"), kZero, d->cp_at[(int)id]);
        d->cp_pointer &= (uint8_t)~(1 << (int)id);
        if (truth(value(s, in(o, "locktopointer")), 0) || whole_of(one(s, in(o, "flags"), 0)) & 1)
            d->cp_pointer |= (uint8_t)(1 << (int)id);
    }
    t = text_of(s, value(s, in(file, "material")));
    pass = item(in(scene_json(s, t ? t : ""), "passes"), 0);
    if (type_of(pass) != JS_OBJECT)
        return NULL;
    list = in(file, "renderer");
    n = length_of(list);
    d->view = keep(s, ((size_t)n + 1) * sizeof *d->view);
    for (i = 0; d->view && i < (n ? n : 1); i++) { /* several renderers all draw the same particles */
        o = item(list, i);
        view(s, node, d, o, file, pass, r);
    }
    if (!d->view || !d->views)
        return NULL;
    list = in(file, "children");
    n = length_of(list);
    d->child = keep(s, ((size_t)n + 1) * sizeof *d->child);
    for (i = 0; d->child && i < n; i++) {
        static const double kOnes[3] = { 1, 1, 1 };
        Child *c = &d->child[d->children];
        double angles[3], scale[3];
        float a[3], b[3];
        int k, turned = 0;
        o = item(list, i);
        t = text_of(s, in(o, "name"));
        if (!t || !(c->def = def_open(q, node, t, depth + 1, r)))
            continue;
        three(s, in(o, "origin"), kZero, c->origin);
        three(s, in(o, "angles"), kZero, angles);
        three(s, in(o, "scale"), kOnes, scale);
        c->most = one(s, in(o, "maxcount"), 10);
        c->probability = one(s, in(o, "probability"), 1);
        c->type = !in(o, "type").v ? STATIC : pick(s, in(o, "type"), kTypes, OTHER);
        for (k = 0; k < 3; k++) {
            turned |= angles[k] != 0 || scale[k] != 1;
            a[k] = (float)angles[k];
            b[k] = (float)scale[k];
        }
        if (turned) { /* a system of its own, with a matrix */
            Def *own = keep(s, sizeof *own);
            c->m = keep(s, 16 * sizeof *c->m);
            if (!own || !c->m)
                return NULL;
            *own = *c->def;
            own->path = NULL;
            own->listed = 0;
            own->next = q->defs;
            q->defs = own;
            c->def = own;
            place_turn_size(c->m, c->origin, a, b);
        }
        d->children++;
    }
    d->ok = d->child != NULL;
    return d->ok ? d : NULL;
}

/* The systems in the order they are worked out and drawn: each, then its children. */
static void order(Parts *q, Def *d, int loose)
{
    uint32_t i;
    if (d->listed)
        return;
    d->listed = 1;
    d->loose = (uint8_t)loose;
    d->through = d->world && !loose;
    d->cp = d->cps[d->through];
    q->list[q->lists++] = d;
    if (d->emitters > q->stride)
        q->stride = d->emitters;
    for (i = 0; i < d->children; i++)
        order(q, d->child[i].def, loose || (d->world && d->child[i].type != STATIC));
}

static int set(Ref r) { return r.v && type_of(r) != JS_NULL; }

/* The layer's changes, tied to the settings that decide them. For the head start at loading, values tied to a setting
   still count as the scene stores them: Wallpaper Engine works it out before it applies the settings. */
static Ref stored(Scene *s, Ref r)
{
    if (type_of(r) == JS_OBJECT && in(r, "value").v && (type_of(in(r, "user")) == JS_STRING || set(in(r, "animation"))))
        return in(r, "value");
    return value(s, r);
}

static void changes_now(Parts *q)
{
    int i;
    if (!memcmp(&q->tied, &q->seen, sizeof q->tied))
        return;
    q->ch = q->seen = q->tied;
    for (i = 0; q->color_255 && i < 3; i++)
        q->ch.color[i] /= 255;
}

static void changes(Parts *q, Ref io, Changes *first)
{
    static const char *const kNames[7] = { "count", "rate", "size", "speed", "lifetime", "alpha", "brightness" };
    static const float kOne[3] = { 1, 1, 1 }, kWhite[3] = { 255, 255, 255 }, kNone[3] = { 0 };
    static const double kOnes[3] = { 1, 1, 1 }, kWhites[3] = { 255, 255, 255 };
    Scene *s = q->s;
    double *n = &first->count, *now = &q->tied.count;
    char name[20] = "controlpoint0", angle[24] = "controlpointangle0";
    int i, k;
    Ref c;
    for (i = 0; i < 7; i++) {
        c = in(io, kNames[i]);
        tie(s, c, V_EXACT, 1, &now[i], kOne, NULL);
        n[i] = number(stored(s, c), 1);
    }
    c = in(io, "colorn");
    if (!set(c)) {
        c = in(io, "color");
        q->color_255 = (uint8_t)set(c);
    }
    q->color_set = (uint8_t)set(c);
    tie(s, c, V_EXACT, 3, q->tied.color, q->color_255 ? kWhite : kOne, NULL);
    three(s, stored(s, c), q->color_255 ? kWhites : kOnes, first->color);
    for (i = 0; q->color_255 && i < 3; i++)
        first->color[i] /= 255;
    for (k = 0; k < 8; k++) {
        name[12] = angle[17] = (char)('0' + k);
        c = in(io, name);
        if (set(c)) {
            q->cp_set |= (uint8_t)(1 << k);
            tie(s, c, V_EXACT, 3, q->tied.cp[k], kNone, NULL);
            three(s, stored(s, c), kZero, first->cp[k]);
        }
        c = in(io, angle);
        if (set(c)) {
            q->angle_set |= (uint8_t)(1 << k);
            tie(s, c, V_EXACT, 3, q->tied.angle[k], kNone, NULL);
            three(s, stored(s, c), kZero, first->angle[k]);
        }
    }
}

/* ---- instances, and what particles leave behind ---- */

static int32_t kin_new(Parts *q)
{
    int32_t i = q->kin_free;
    if (i >= 0) {
        q->kin_free = q->kin[i].next;
    } else {
        if (!room((void **)&q->kin, &q->kin_cap, q->kins + 1, sizeof *q->kin))
            return -1;
        i = (int32_t)q->kins++;
    }
    q->kin[i].refs = 1;
    q->kin[i].alive = 1;
    return i;
}

static int32_t kin_hold(Parts *q, int32_t i)
{
    if (i >= 0)
        q->kin[i].refs++;
    return i;
}

static void kin_drop(Parts *q, int32_t i)
{
    if (i < 0 || --q->kin[i].refs)
        return;
    q->kin[i].next = q->kin_free;
    q->kin_free = i;
}

/* A direction or speed, turned and stretched by m. */
static void along(double *o, const float *m, const double *v)
{
    double t[3];
    int i;
    for (i = 0; i < 3; i++)
        t[i] = (double)m[i] * v[0] + (double)m[4 + i] * v[1] + (double)m[8 + i] * v[2];
    copy3(o, t);
}

static void kin_update(Parts *q, const Particle *p)
{
    Kin *k;
    if (p->kin < 0)
        return;
    k = &q->kin[p->kin];
    sub(k->moved, p->pos, k->pos);
    copy3(k->pos, p->pos);
    copy3(k->vel, p->vel);
    copy3(k->rot, p->rot);
    copy3(k->av, p->av);
    copy3(k->col, p->col);
    k->size = p->size;
    k->a = p->a;
}

static void kin_begin(Parts *q, const Particle *p)
{
    kin_update(q, p);
    copy3(q->kin[p->kin].moved, kZero);
}

static int32_t space_hold(Parts *q, int32_t i)
{
    if (i >= 0)
        q->space[i].refs++;
    return i;
}

static void space_drop(Parts *q, int32_t i)
{
    while (i >= 0 && !--q->space[i].refs) {
        int32_t up = q->space[i].up;
        kin_drop(q, q->space[i].home.kin);
        q->space[i].next = q->space_free;
        q->space_free = i;
        i = up;
    }
}

static int32_t space_new(Parts *q, const float *m, Place home, int32_t up)
{
    int32_t i = q->space_free;
    if (i >= 0) {
        q->space_free = q->space[i].next;
    } else {
        if (!room((void **)&q->space, &q->space_cap, q->spaces + 1, sizeof *q->space))
            return -1;
        i = (int32_t)q->spaces++;
    }
    q->space[i].m = m;
    q->space[i].home = home;
    kin_hold(q, home.kin);
    q->space[i].up = space_hold(q, up);
    q->space[i].refs = 1;
    q->space[i].drawn = 0;
    return i;
}

static void where(const Parts *q, const Place *p, double *o)
{
    copy3(o, p->off);
    if (p->kin >= 0)
        add(o, q->kin[p->kin].pos, 1);
}

/* From a space of its own to the layer's. */
static void space_matrix(const Parts *q, int32_t i, float *o)
{
    float t[16];
    double at[3];
    int k;
    memcpy(o, kIdentity, sizeof t);
    for (; i >= 0; i = q->space[i].up) {
        memcpy(t, kIdentity, sizeof t);
        where(q, &q->space[i].home, at);
        for (k = 0; k < 3; k++)
            t[12 + k] = (float)at[k];
        mul4(t, t, q->space[i].m);
        mul4(o, t, o);
    }
}

static const Place kNowhere = { -1, { 0, 0, 0 } };
static void add_child(Parts *q, const Child *c, Place base, int32_t follow, int32_t parent, int32_t space);

/* Holds on to everything it is given; a space made for it comes with its own hold. */
static int add_instance(Parts *q, Def *d, Place at, int32_t follow, int root, int32_t parent, int32_t space, const float *m, Place home)
{
    Instance *n;
    if (q->insts >= MOST_INSTANCES || !room((void **)&q->inst, &q->inst_cap, q->insts + 1, sizeof *q->inst) ||
        !room((void **)&q->emits, &q->emit_cap, (q->insts + 1) * q->stride, sizeof *q->emits))
        return 0;
    n = &q->inst[q->insts];
    memset(&q->emits[(size_t)q->insts * q->stride], 0, q->stride * sizeof *q->emits);
    q->insts++;
    n->def = d;
    n->at = at;
    n->home = home;
    n->m = m;
    n->root = (uint8_t)root;
    n->done = 0;
    kin_hold(q, at.kin);
    kin_hold(q, home.kin);
    n->follow = kin_hold(q, follow);
    n->parent = kin_hold(q, d->inherits ? parent : -1);
    n->space = space_hold(q, space);
    d->instances++;
    return 1;
}

static void add_statics(Parts *q, const Def *d, Place at, int32_t space)
{
    uint32_t i;
    for (i = 0; i < d->children; i++)
        if (d->child[i].type == STATIC)
            add_child(q, &d->child[i], at, -1, -1, space);
}

/* A plain child moves by its origin, and its particles along with the one it follows. A scaled or turned one keeps them
   in a space of its own, so that sizes and movement scale too; in world space its matrix only counts where they are born. */
static void add_child(Parts *q, const Child *c, Place base, int32_t follow, int32_t parent, int32_t space)
{
    Place at = base;
    if (!c->m) {
        add(at.off, c->origin, 1);
        if (add_instance(q, c->def, at, follow, 0, parent, space, NULL, kNowhere))
            add_statics(q, c->def, at, space);
    } else if (c->def->world) {
        if (add_instance(q, c->def, kNowhere, follow, 0, parent, space, c->m, base))
            add_statics(q, c->def, kNowhere, space);
    } else {
        space = space_new(q, c->m, base, space);
        if (space < 0)
            return;
        if (add_instance(q, c->def, kNowhere, follow, 0, parent, space, NULL, kNowhere))
            add_statics(q, c->def, kNowhere, space);
        space_drop(q, space); /* the instances hold it now */
    }
}

static void instance_end(Parts *q, Instance *n)
{
    kin_drop(q, n->at.kin);
    kin_drop(q, n->home.kin);
    kin_drop(q, n->follow);
    kin_drop(q, n->parent);
    space_drop(q, n->space);
    n->def->instances--;
}

static void particle_end(Parts *q, Def *d, Particle *p)
{
    if (p->kin >= 0) {
        q->kin[p->kin].alive = 0;
        copy3(q->kin[p->kin].moved, kZero);
    }
    kin_drop(q, p->kin);
    kin_drop(q, p->parent);
    kin_drop(q, p->ride);
    space_drop(q, p->space);
    d->in_spaces -= p->space >= 0;
    if (p->slot >= 0 && room((void **)&d->spare, &d->spare_cap, d->spares + 1, sizeof *d->spare))
        d->spare[d->spares++] = (uint32_t)p->slot;
}

/* ---- control points ---- */

static void control_point(const Parts *q, const Def *d, int i, double *o) /* in the layer's space */
{
    if (d->cp_set >> i & 1 && d->through)
        point(o, q->back, d->cp_moved[i]);
    else if (d->cp_set >> i & 1)
        copy3(o, d->cp_moved[i]);
    else if (d->cp_there & d->cp_pointer & 1 << i && d->loose)
        point(o, q->m, q->pointer);
    else if (d->cp_there & d->cp_pointer & 1 << i)
        copy3(o, q->pointer);
    else if (d == q->list[0] && q->cp_set >> i & 1)
        copy3(o, q->ch.cp[i]);
    else
        copy3(o, d->cp_there >> i & 1 ? d->cp_at[i] : kZero);
}

static const double *angles_of(const Parts *q, const Def *d, int i) { return d == q->list[0] && q->angle_set >> i & 1 ? q->ch.angle[i] : NULL; }

/* ---- how much of a rule counts ---- */

static double weight(const Rule *c, double f)
{
    double w = 1;
    if (c->blend_in)
        w *= ramp(f, c->blend[0], c->blend[1]);
    if (c->blend_out)
        w *= 1 - ramp(f, c->blend[2], c->blend[3]);
    return w;
}

/* The loudest of the rule's bands (1 left, 2 right, 3 both), between its bounds, smoothed. */
static double loudness(const Parts *q, const Rule *c)
{
    const float *b[2];
    double v = 0, t, d;
    int i;
    if (!c->sound)
        return 1;
    b[0] = sound_bands(q->s, 0, 16);
    b[1] = sound_bands(q->s, 1, 16);
    for (i = c->band[0]; i <= c->band[1]; i++)
        v = most(v, c->sound == 1 ? b[0][i] : c->sound == 2 ? b[1][i] : ((double)b[0][i] + b[1][i]) * 0.5);
    d = c->loud[1] - c->loud[0];
    v -= c->loud[0];
    t = d != 0 ? part(v / d) : v > 0;
    return part(nat_pow((3 - 2 * t) * t * t, c->loud_exponent));
}

/* ---- values passed between them ---- */

static void inherit(const Parts *q, const Def *d, const Rule *c, Particle *p, int birth)
{
    const Kin *k = p->parent >= 0 ? &q->kin[p->parent] : NULL;
    double *col = birth ? p->col0 : p->col, *a = birth ? &p->a0 : &p->a, *size = birth ? &p->size0 : &p->size;
    double vel[3];
    int i, how = c->how[0];
    if (!k)
        return;
    copy3(vel, k->vel);
    if (d->through && !birth)
        along(vel, q->m, vel);
    for (i = 0; i < 3; i++)
        switch (how) {
        case 0: case 4: col[i] = k->col[i]; break;
        case 1: case 5: col[i] *= k->col[i]; break;
        case 6: p->vel[i] = vel[i]; break;
        case 7: p->vel[i] += vel[i]; break;
        case 10: p->rot[i] = k->rot[i]; break;
        case 11: p->rot[i] += k->rot[i]; break;
        case 12: p->av[i] = k->av[i]; break;
        case 13: p->av[i] += k->av[i]; break;
        }
    switch (how) {
    case 2: case 4: *a = k->a; break;
    case 3: case 5: *a *= k->a; break;
    case 8: *size = k->size; break;
    case 9: *size *= k->size; break;
    }
}

static double on_line(const double *p, const double *a, const double *b) /* 0 at a, 1 at b */
{
    double d[3], e[3], l;
    sub(d, b, a);
    sub(e, p, a);
    l = len(d);
    return l > 0 ? dot(e, d) / (l * l) : 0;
}

/* One value of a particle, or of the system, into three lanes. */
static void remap_read(const Parts *q, const Def *d, const Particle *p, int what, const double *cp, const double *cp1, int birth, double *v)
{
    double e[3], x = 0;
    switch (what) {
    case V_COLOR: copy3(v, birth ? p->col0 : p->col); return;
    case V_POSITION: copy3(v, p->pos); return;
    case V_VELOCITY: copy3(v, p->vel); return;
    case V_POINT: copy3(v, cp); return;
    case V_DELTA: sub(v, cp, p->pos); return;
    case V_DIRECTION: sub(e, cp, p->pos); unit(v, e, kZero); return;
    case V_ORIGIN: v[0] = q->m[12]; v[1] = q->m[13]; v[2] = q->m[14]; return;
    case V_FRACTION: x = p->age / p->life; break;
    case V_LIFE: x = p->life; break;
    case V_SIZE: x = birth ? p->size0 : p->size; break;
    case V_OPACITY: x = birth ? p->a0 : p->a; break;
    case V_SPEED: x = len(p->vel); break;
    case V_ROTATION: x = p->rot[2]; break;
    case V_SPIN: x = p->av[2]; break;
    case V_DISTANCE: sub(e, p->pos, cp); x = len(e); break;
    case V_ON_LINE: x = on_line(p->pos, cp, cp1); break;
    case V_RUNTIME: case V_SYSTEM_TIME: x = q->t; break;
    case V_DAY: x = q->s->day; break;
    case V_LAYER_TIME: x = q->layer_t != 0 ? q->layer_t : q->t; break;
    }
    (void)d;
    v[0] = v[1] = v[2] = x;
}

static void remap_write(Def *d, Particle *p, int what, const Rule *c, int birth, const double *v)
{
    double *cp = d->cp[c->cp[2]], e[3], u[3], l;
    int i;
    switch (what) {
    case V_LIFE: p->life = v[0]; break;
    case V_SIZE: *(birth ? &p->size0 : &p->size) = v[0]; break;
    case V_OPACITY: *(birth ? &p->a0 : &p->a) = v[0]; break;
    case V_SPEED:
        l = len(p->vel);
        for (i = 0; l > 0 && i < 3; i++)
            p->vel[i] *= v[0] / l;
        break;
    case V_ROTATION: p->rot[2] = v[0]; break;
    case V_SPIN: p->av[2] = v[0]; break;
    case V_DISTANCE:
        sub(e, p->pos, cp);
        unit(u, e, kZero);
        copy3(p->pos, cp);
        add(p->pos, u, v[0]);
        break;
    case V_ON_LINE:
        sub(e, d->cp[c->cp[3]], cp);
        l = len(e);
        unit(u, e, kZero);
        sub(e, p->pos, cp);
        add(p->pos, u, v[0] * l - dot(e, u));
        break;
    case V_COLOR: copy3(birth ? p->col0 : p->col, v); break;
    case V_POSITION: copy3(p->pos, v); break;
    case V_VELOCITY: copy3(p->vel, v); break;
    case V_POINT:
        d->cp_set |= (uint8_t)(1 << c->cp[2]);
        copy3(d->cp_moved[c->cp[2]], v);
        copy3(cp, v);
        break;
    case V_DELTA: sub(p->pos, cp, v); break;
    case V_DIRECTION:
        sub(e, cp, p->pos);
        l = len(e);
        unit(u, v, kZero);
        copy3(p->pos, cp);
        add(p->pos, u, -l);
        break;
    }
}

static double remap_shape(const Rule *c, double t, int lane, const Particle *p)
{
    static const uint32_t kLane[3] = { 0, 0x0B3924ADu, 0x493A8E83u };
    double s = t * c->more[0], f = s - whole(s), r;
    int32_t seed;
    switch (c->how[4]) {
    case 1: return 0.5 * sine(TAU / 2 * s - TAU / 4) + 0.5;
    case 2:
        r = rounded(f);
        if (away(f) == 0.5) /* halfway goes to the even number */
            r = 0;
        return r + (s < 0);
    case 3: return f + (t < 0);
    case 4: return 1 - away(away(f) * 2 - 1);
    case 5:
    case 6:
        seed = float_bits(p->rnd) ^ (int32_t)kLane[lane];
        return (c->how[4] == 5 ? simplex2(seed, s, 0) : fbm2(seed, s, c->more[1])) * 0.5 + 0.5;
    }
    return t;
}

/* Reads a value, takes its range to 0..1, shapes it, takes it to another range and sets, multiplies, adds to or takes
   from a value with it. At birth the starting rule does it once, on the values a particle is born with. */
static void remap(Parts *q, Def *d, const Rule *c, Particle *p, double w, int birth)
{
    double v[3], cur[3], o;
    int i, to = c->how[1], vector = to >= V_COLOR, lanes = vector ? 3 : 1;
    if (!(w > 0) || to == V_FRACTION || (to >= V_RUNTIME && to <= V_LAYER_TIME) || to == V_ORIGIN) /* those can't be changed */
        return;
    remap_read(q, d, p, c->how[0], d->cp[c->cp[0]], d->cp[c->cp[1]], birth, v);
    switch (c->how[2]) {
    case 1: case 2: case 3: v[0] = v[c->how[2] - 1]; break;
    case 4: v[0] = v[0] + v[1] + v[2]; break;
    case 5: v[0] = (v[0] + v[1] + v[2]) / 3; break;
    case 6: v[0] = most(v[0], most(v[1], v[2])); break;
    case 7: v[0] = least(v[0], least(v[1], v[2])); break;
    }
    if (c->how[2])
        v[1] = v[2] = v[0];
    remap_read(q, d, p, to, d->cp[c->cp[2]], d->cp[c->cp[3]], birth, cur);
    for (i = 0; i < lanes; i++) {
        double t = (v[i] - c->min[i]) * c->max[i];
        if (c->flags & 1)
            t = part(t);
        o = c->axis[i] + remap_shape(c, t, i, p) * c->side[i];
        if (c->flags & 2)
            o = part(o);
        if (vector && c->how[3] && c->how[3] != i + 1)
            continue; /* only the named part */
        o = c->how[5] == 0 ? o : c->how[5] == 1 ? cur[i] * o : c->how[5] == 2 ? cur[i] + o : cur[i] - o;
        cur[i] += (o - cur[i]) * w;
    }
    remap_write(d, p, to, c, birth, cur);
    if (birth && d->through && to == V_POINT) /* kept where the system lives */
        point(d->cp_moved[c->cp[2]], q->m, d->cp_moved[c->cp[2]]);
}

/* ---- birth ---- */

/* The place in a map sequence: past 1 it starts over (around a point it keeps what is over), or turns back. */
static void sequence_on(Rule *c, int between)
{
    c->at += c->step;
    if (c->at > 1) {
        if (!c->how[0]) {
            c->at = between ? 0 : c->at - whole(c->at);
        } else {
            c->step = -c->step;
            c->at = 2 - c->at;
        }
    } else if (c->at < 0) {
        c->at = -c->at;
        c->step = -c->step;
    }
}

static void around(Parts *q, const Def *d, Rule *c, Particle *p)
{
    const double *cp = d->cp[c->cp[0]];
    double a[3], u[3] = { 1, 0, 0 }, w[3] = { 0, 1, 0 }, v[3], s, k, h, r, sx, sy, sz;
    int i;
    if (!c->begun) {
        c->at = 0;
        c->step = 1 / most(c->more[0] * (c->flags & 1 ? q->ch.count : 1), 1e-4);
        c->begun = 1;
    }
    unit(a, c->axis, kZ);
    if (a[0] || a[1]) { /* two directions across the axis */
        v[0] = a[1];
        v[1] = -a[0];
        v[2] = 0;
        unit(u, v, u);
        cross(v, a, u);
        unit(w, v, w);
    }
    sub(v, p->pos, cp);
    h = dot(v, a);
    add(v, a, -h);
    r = len(v);
    nat_sincos((c->origin[0] + (c->origin[1] - c->origin[0]) * c->at) * TAU, &s, &k);
    sz = chance(q);
    sx = chance(q);
    sy = chance(q);
    sx = lerp(c->min[0], c->max[0], sx);
    sy = lerp(c->min[1], c->max[1], sy);
    sz = lerp(c->min[2], c->max[2], sz);
    for (i = 0; i < 3; i++) {
        double out = s * u[i] + k * w[i];
        p->pos[i] = cp[i] + a[i] * h + out * r;
        p->vel[i] += (k * u[i] - s * w[i]) * sx + out * sy + a[i] * sz;
    }
    sequence_on(c, 0);
}

static void between(const Parts *q, const Def *d, Rule *c, Particle *p)
{
    const double *A = d->cp[c->cp[0]], *B = d->cp[c->cp[1]];
    double n[3], v[3], l, h, at, bulge, arc, k = c->more[2];
    int i;
    if (!c->begun) {
        c->at = 0;
        c->step = 1 / most(c->more[0] * (c->flags & 0x10 ? q->ch.count : 1) - 1, 1e-4);
        c->begun = 1;
    }
    sub(n, B, A);
    l = most(len(n), 1.1754943508222875e-38);
    for (i = 0; i < 3; i++)
        n[i] /= l;
    copy3(v, p->pos);
    if (d->world)
        sub(v, p->pos, A);
    h = dot(v, n);
    add(v, n, -h);
    at = c->origin[0] + (c->origin[1] - c->origin[0]) * c->at;
    bulge = 1 - (2 * c->at - 1) * (2 * c->at - 1); /* 0 at the ends, 1 midway */
    arc = c->flags & 8 ? bulge * l * c->more[1] : 0;
    for (i = 0; i < 3; i++) {
        p->pos[i] = (c->flags & 1 ? v[i] * bulge : v[i]) + A[i] + n[i] * l * at + c->axis[i] * arc;
        if (c->flags & 2)
            p->vel[i] *= bulge;
    }
    if (c->flags & 4)
        p->size0 *= 1 - k + k * bulge;
    sequence_on(c, 1);
}

static void born(Parts *q, Def *d, Rule *c, Particle *p, const double *tint)
{
    double r, v[3], lo[3], hi[3], by[3], step, x, y, s, k;
    int i;
    switch (c->kind) {
    case I_LIFE: p->life = most(0.01, ranged(c->min[0], c->max[0], chance(q), c->exponent)); break;
    case I_SIZE: p->size0 *= ranged(c->min[0], c->max[0], chance(q), c->exponent); break;
    case I_ALPHA: p->a0 *= ranged(c->min[0], c->max[0], chance(q), c->exponent); break;
    case I_COLOR:
        copy3(lo, c->min);
        copy3(hi, c->max);
        r = chance(q);
        if (tint) { /* a set colour moves the range by its distance from the system's own colour */
            for (i = 0; i < 3; i++) {
                lo[i] /= 255;
                hi[i] /= 255;
            }
            sub(by, tint, d->own);
            retint(lo, by, tint[0]);
            retint(hi, by, tint[0]);
            for (i = 0; i < 3; i++) {
                lo[i] *= 255;
                hi[i] *= 255;
            }
        }
        for (i = 0; i < 3; i++)
            p->col0[i] *= ranged(lo[i], hi[i], r, c->exponent) / 255;
        break;
    case I_HSV: /* the hue in whole steps */
        sub(hi, c->max, c->min);
        copy3(lo, c->min);
        k = most(0, whole(c->more[0]));
        if (tint) {
            lo[0] = tint[0] - hi[0] * 0.5;
            for (i = 1; i < 3; i++) {
                lo[i] = part(tint[i] - hi[i] * 0.5);
                if (lo[i] + hi[i] > 1)
                    hi[i] = 1 - lo[i];
            }
        }
        step = k > 0 && hi[0] ? hi[0] / (k - 1 + (away(hi[0] - whole(hi[0])) < 1.0 / 360)) : 0;
        x = lo[0] + least(k, nat_floor(chance(q) * (k + 1))) * step;
        y = lo[1] + chance(q) * hi[1];
        from_hsv(v, x, y, lo[2] + chance(q) * hi[2]);
        for (i = 0; i < 3; i++)
            p->col0[i] *= v[i];
        break;
    case I_LIST:
        if (!c->colors)
            break;
        i = (int)(chance(q) * c->colors);
        copy3(v, c->color[i]);
        if (tint) {
            sub(by, tint, d->own);
            retint(v, by, tint[0]);
        }
        for (i = 0; i < 3; i++)
            p->col0[i] *= v[i];
        break;
    case I_VELOCITY:
        for (i = 0; i < 3; i++)
            p->vel[i] += ranged(c->min[i], c->max[i], chance(q), c->exponent);
        break;
    case I_ROTATION:
        for (i = 0; i < 3; i++)
            p->rot[i] = lerp(c->min[i], c->max[i], chance(q));
        break;
    case I_SPIN:
        for (i = 0; i < 3; i++)
            p->av[i] = ranged(c->min[i], c->max[i], chance(q), c->exponent) * q->ch.speed;
        break;
    case I_GUST: /* forward, turned by an angle that drifts with the time */
        r = c->phase[0] + chance(q) * (c->phase[1] - c->phase[0]) * loudness(q, c);
        r = simplex1((r + q->t) * c->time[0]) * (TAU / 2) * c->scale[0] + c->more[0];
        x = c->speed[0] + chance(q) * (c->speed[1] - c->speed[0]);
        copy3(v, c->axis);
        turn(v, c->side, r);
        add(p->vel, v, x);
        break;
    case I_OFFSET:
        x = chance(q) * TAU;
        r = nat_sqrt(chance(q)) * c->dist[0];
        nat_sincos(x, &s, &k);
        p->pos[0] += k * r;
        p->pos[1] += s * r;
        break;
    case I_AROUND: around(q, d, c, p); break;
    case I_BETWEEN: between(q, d, c, p); break;
    case I_REMAP: remap(q, d, c, p, 1, 1); break;
    case I_INHERIT: inherit(q, d, c, p, 1); break;
    }
}

/* ---- particles that start on the opaque pixels of another layer's finished picture ---- */

static void image_step(Parts *q, uint32_t e, const Rule *c, double dt)
{
    Image *im = &q->image[e];
    const Node *n = im->node >= 0 ? &q->s->node[im->node] : NULL;
    const Layer *l = n ? n->layer : NULL;
    const Pic *p = l ? l->composite : NULL;
    uint32_t x, y, k = 0;
    uint8_t *px;
    double sx, sy;
    if (!l)
        return;
    memcpy(im->before, im->have ? im->m : n->m, sizeof im->before);
    memcpy(im->m, n->m, sizeof im->m);
    im->have = 1;
    im->dt = dt;
    if (c->flags & 0x20000 && (im->refresh += dt) > 1) { /* the picture is read again every second */
        im->refresh -= nat_floor(im->refresh);
        im->had = 0;
    }
    if (im->had || !p || !p->tex || !(px = nat_alloc((size_t)p->w * p->h * 4)))
        return;
    if (gfx_read(q->s->g, p->tex, px)) {
        for (im->n = 0, x = 3; x < p->w * p->h * 4; x += 4)
            im->n += px[x] >= 127;
        if (!room((void **)&im->xy, &im->cap, im->n, sizeof *im->xy) || !room((void **)&im->rgb, &im->cap2, im->n, sizeof *im->rgb))
            im->n = 0;
        sx = (double)l->w / p->w;
        sy = (double)l->h / p->h;
        for (y = 0; im->n && y < p->h; y++)
            for (x = 0; x < p->w; x++) {
                const uint8_t *o = px + ((size_t)y * p->w + x) * 4;
                if (o[3] < 127)
                    continue;
                im->xy[k][0] = (int16_t)whole_of(x * sx - l->w / 2.0 + sx / 2 + (double)l->ax * l->w);
                im->xy[k][1] = (int16_t)whole_of(y * sy - l->h / 2.0 + sy / 2 - (double)l->ay * l->h);
                memcpy(im->rgb[k++], o, 4);
            }
        im->had = 1;
    }
    nat_free(px);
}

/* 0: none to start on. tint: the pixel's colour, when the emitter wants it. */
static int image_spawn(Parts *q, const Instance *n, uint32_t e, const Rule *c, Particle *p, double *tint, int *tinted)
{
    const Image *im = n->root && e < q->images ? &q->image[e] : NULL;
    double l[3], was[3], speed;
    uint32_t k;
    int i;
    if (!im || !im->had || !im->n || !im->have)
        return 0;
    k = (uint32_t)(chance(q) * im->n);
    k = k < im->n ? k : im->n - 1;
    l[0] = im->xy[k][0];
    l[1] = -im->xy[k][1];
    l[2] = 0;
    if (c->flags & 0x80000)
        for (i = 0; i < 3; i++)
            l[i] += c->min[i] + chance(q) * (c->max[i] - c->min[i]);
    point(p->pos, im->m, l);
    point(p->pos, q->back, p->pos);
    if (c->flags & 0x40000 && im->dt > 0) { /* they take the moving layer's speed along */
        point(was, im->before, l);
        point(was, q->back, was);
        speed = lerp(c->speed[0], c->speed[1], chance(q));
        for (i = 0; i < 3; i++)
            p->vel[i] = (p->pos[i] - was[i]) / im->dt * speed;
    }
    *tinted = (c->flags & 0x10000) != 0;
    for (i = 0; i < 3; i++)
        tint[i] = im->rgb[k][i] / 255.0;
    return 1;
}

/* A random point around the emitter: in a box, or evenly in a ball stretched by "directions". */
static void start(Parts *q, const Def *d, const Instance *n, const Rule *c, Particle *p)
{
    double off[3], at[3], cp[3], v[3], l, s, k, u, r, speed;
    int i;
    if (c->kind == E_BOX) {
        for (i = 0; i < 3; i++) {
            off[i] = lerp(c->min[i], c->max[i], chance(q));
            off[i] *= (chance(q) < 0.5 ? -1 : 1) * c->axis[i];
        }
    } else {
        r = TAU * chance(q);
        u = chance(q) * 2 - 1;
        l = nat_pow(chance(q), 1.0 / 3);
        nat_sincos(r, &s, &k);
        r = nat_sqrt(most(0, 1 - u * u));
        off[0] = l * u * c->axis[0];
        off[1] = l * r * s * c->axis[1];
        off[2] = l * r * k * c->axis[2];
        l = len(off);
        r = c->dist[0] + (c->dist[1] - c->dist[0]) * l;
        for (i = 0; i < 3; i++)
            off[i] = l > 0 ? off[i] / l * r : 0;
        speed = lerp(c->speed[0], c->speed[1], chance(q));
        if (speed) { /* outwards; any way when born in the middle */
            copy3(v, off);
            for (i = 0; dot(off, off) < 1e-4 && i < 3; i++)
                v[i] = (chance(q) * 2 - 1) * c->axis[i];
            l = len(v);
            for (i = 0; i < 3; i++)
                p->vel[i] = v[i] / (l > 0 ? l : 1) * speed;
        }
    }
    where(q, &n->at, at);
    control_point(q, d, c->cp[0], cp);
    for (i = 0; i < 3; i++) {
        off[i] = c->side[i] > 0 ? away(off[i]) : c->side[i] < 0 ? -away(off[i]) : off[i];
        p->pos[i] = at[i] + c->origin[i] + cp[i] + off[i];
    }
}

static void placed(const float *m, Particle *p, double *out)
{
    point(p->pos, m, p->pos);
    along(p->vel, m, p->vel);
    along(out, m, out);
}

/* A particle in world space is born through its system's place and the layer's; after that they may move on without it.
   out: how the emitter threw it, which gets the turn but keeps its speed. */
static void settle(const Parts *q, const Def *d, const Instance *n, Particle *p, double *out)
{
    double home[3], l, speed = len(out);
    int i;
    if (n->m) {
        placed(n->m, p, out);
        where(q, &n->home, home);
        add(p->pos, home, 1);
    }
    if (p->space >= 0) {
        float m[16];
        space_matrix(q, p->space, m);
        placed(m, p, out);
        p->space = -1;
    }
    if (d->through)
        placed(q->m, p, out);
    l = len(out);
    for (i = 0; l > 0 && i < 3; i++)
        out[i] *= speed / l;
}

/* 0: the system is full. */
static int spawn(Parts *q, uint32_t which, uint32_t e)
{
    Instance n = q->inst[which]; /* a copy: the list may move */
    Def *d = n.def;
    const Rule *c = &d->emitter[e];
    const Changes *ch = &q->ch;
    Particle one_, *p = &one_;
    double tint[3], hsv[3], bright, out[3] = { 0, 0, 0 };
    int tinted = 0, i, set_ = recoloured(q, d);
    uint32_t k;
    if (d->n >= d->maxcount * ch->count || d->n >= MOST_PARTICLES || !room((void **)&d->p, &d->cap, d->n + 1, sizeof *d->p))
        return 0;
    memset(p, 0, sizeof *p);
    p->life = p->a0 = 1;
    p->size0 = 0.5;
    p->col0[0] = p->col0[1] = p->col0[2] = 1;
    p->kin = p->slot = -1;
    p->parent = n.parent;
    p->ride = d->world ? -1 : n.at.kin;
    p->space = n.space;
    p->rnd = (float)chance(q);
    if (c->kind == E_LAYER) {
        if (!image_spawn(q, &n, e, c, p, tint, &tinted))
            return 1;
    } else {
        start(q, d, &n, c, p);
    }
    if (c->kind != E_LAYER)
        copy3(out, p->vel);
    to_hsv(hsv, ch->color);
    d->cp = d->cps[0];
    for (k = 0; k < d->births; k++)
        born(q, d, &d->birth[k], p, set_ ? hsv : NULL);
    d->cp = d->cps[d->through];
    if (d->world) {
        sub(p->vel, p->vel, out);
        settle(q, d, &n, p, out);
        add(p->vel, out, 1);
    }
    p->life *= ch->lifetime;
    p->size0 *= ch->size;
    p->a0 *= ch->alpha;
    bright = q->s->host.ultra && q->s->general.hdr != 0 && q->s->general.bloom != 0 ? ch->brightness : 1; /* counts only in HDR scenes */
    for (i = 0; i < 3; i++) {
        p->vel[i] *= ch->speed;
        p->col0[i] *= (set_ && !d->hascolor ? ch->color[i] : 1) * bright;
        if (tinted)
            p->col0[i] *= tint[i];
    }
    p->size = p->size0;
    p->a = p->a0;
    copy3(p->col, p->col0);
    copy3(p->prev, p->pos);
    if (d->random_frame)
        p->frame = (float)chance(q);
    if (d->segments) {
        if (d->spares) {
            p->slot = (int32_t)d->spare[--d->spares];
        } else if (room((void **)&d->trail, &d->trail_cap, d->slots + 1, d->segments * sizeof *d->trail)) {
            p->slot = (int32_t)d->slots++;
        }
    }
    kin_hold(q, p->parent);
    kin_hold(q, p->ride);
    space_hold(q, p->space);
    d->in_spaces += p->space >= 0;
    for (k = 0; k < d->children; k++) {
        const Child *x = &d->child[k];
        Place at = kNowhere;
        if (x->type == STATIC || chance(q) > x->probability || x->def->instances >= x->most || (x->type != FOLLOW && x->type != SPAWN))
            continue;
        if (p->kin < 0 && (x->type == FOLLOW || x->def->inherits)) {
            if ((p->kin = kin_new(q)) < 0)
                continue;
            kin_begin(q, p);
        }
        if (x->type == FOLLOW)
            at.kin = p->kin;
        else
            copy3(at.off, p->pos);
        add_child(q, x, at, x->type == FOLLOW ? p->kin : -1, p->kin, p->space);
    }
    d->p[d->n++] = *p;
    return 1;
}

/* ---- emitters ---- */

static double period(Parts *q, const double *range)
{
    double a = least(range[0], range[1]);
    return a + chance(q) * (range[1] - a);
}

/* One emitter's particles for this step; whether it goes on. Flag 4 turns it on and off for random times, which also
   brings its burst back; flag 2 lets out one particle a step. The burst is taken from the running count, so a big one
   delays the steady stream. */
static int emit_step(Parts *q, uint32_t which, uint32_t k, double dt)
{
    Emit *e = &q->emits[(size_t)which * q->stride + k];
    const Rule *c = &q->inst[which].def->emitter[k];
    int periodic = c->flags & 4, on = 1, going;
    double burst, r, acc, n = 0;
    if (periodic) {
        if (e->timer > 0) {
            if ((e->timer -= dt) < 0)
                e->timer = -period(q, c->time);
        } else if ((e->timer += dt) >= 0) {
            e->timer = period(q, c->freq);
            e->pending = rounded(c->more[1] * q->ch.count);
            e->emitted = 0;
        } else {
            on = 0;
        }
    }
    if (c->kind == E_LAYER && q->inst[which].root && k < q->images)
        image_step(q, k, c, dt);
    burst = e->pending;
    r = on ? c->more[0] * q->ch.count * loudness(q, c) : 0;
    acc = r * dt + e->acc;
    e->pending = 0;
    if (acc >= 1 && e->dur >= 0) {
        n = nat_floor(acc);
        e->acc = acc - (n + burst);
        if (c->flags & 2)
            n = least(n, 1);
        if (periodic && c->more[4]) {
            n = most(0, least(c->more[4] - e->emitted, n));
            e->emitted += n;
        }
    } else {
        e->acc = acc - burst;
    }
    going = periodic || (r > 0 && e->dur >= 0);
    n = least(burst + n, MOST_PARTICLES);
    for (; n > 0 && spawn(q, which, k); n--)
        ;
    return going;
}

static void emit(Parts *q, uint32_t which, double dt)
{
    const Def *d = q->inst[which].def;
    uint32_t k;
    int live = 0;
    if (q->paused && q->inst[which].root)
        return;
    for (k = 0; k < d->emitters; k++) {
        Emit *e = &q->emits[(size_t)which * q->stride + k];
        if (!e->begun) {
            e->begun = 1;
            e->delay = d->emitter[k].more[2];
            e->dur = d->emitter[k].more[3];
            e->pending = rounded(d->emitter[k].more[1] * q->ch.count);
        }
        if (e->delay <= 0)
            live |= emit_step(q, which, k, dt);
        else
            live = 1;
        e = &q->emits[(size_t)which * q->stride + k]; /* new instances may have moved the list */
        if (e->delay > 0)
            e->delay -= dt;
        else if (e->dur > 0 && (e->dur -= dt) <= 0)
            e->dur = -1;
    }
    /* One made by an event ends with its emitters, or with the particle it follows. */
    if (!q->inst[which].root && (!live || (q->inst[which].follow >= 0 && !q->kin[q->inst[which].follow].alive)))
        q->inst[which].done = 1;
}

/* ---- movement and change: each rule runs over every particle before the next one starts ---- */

#define EACH(p) for (p = d->p; p < end; p++)

static double swing(const Rule *c, const Particle *p) /* the particle's random number picks speed, phase and size together */
{
    double r = p->rnd, s = 0.5 + 0.5 * sine((lerp(c->phase[0], c->phase[1], r) + p->age) * lerp(c->freq[0], c->freq[1], r));
    return c->scale[0] + (c->scale[1] - c->scale[0]) * r * s;
}

static void turbulence(const Parts *q, Def *d, const Rule *c, double dt2)
{
    const double *mask = c->axis, sc = c->scale[0], loud = d->n ? loudness(q, c) : 1, drift = q->t * c->time[0];
    Particle *p, *end = d->p + d->n;
    EACH(p) {
        double r = p->rnd, speed = (c->speed[0] + r * (c->speed[1] - c->speed[0])) * q->ch.speed * (loud * (c->blended ? weight(c, p->age / p->life) : 1)) * dt2;
        double ph = r * (c->phase[1] - c->phase[0]) + drift, x = (p->pos[0] + ph) * sc, y = (p->pos[1] + ph) * sc, z = (p->pos[2] + ph) * sc;
        if (mask[0])
            p->vel[0] += simplex3(x, y, z) * mask[0] * speed;
        if (mask[1])
            p->vel[1] += simplex3(z, x, y) * mask[1] * speed;
        if (mask[2])
            p->vel[2] += simplex3(y, z, x) * mask[2] * speed;
    }
}

static void vortex(const Parts *q, Def *d, const Rule *c, double dt2)
{
    const double *cp = d->cp[c->cp[0]], loud = loudness(q, c);
    double axis[3], v[3], t[3], l, speed;
    Particle *p, *end = d->p + d->n;
    copy3(axis, c->axis);
    turn_by(axis, angles_of(q, d, c->cp[0]));
    EACH(p) {
        sub(v, p->pos, cp);
        sub(v, v, c->origin);
        if (c->flags & 1) /* only the distance across the axis counts */
            add(v, axis, -dot(v, axis));
        l = len(v);
        if (!(l > 0))
            continue;
        speed = lerp(c->speed[0], c->speed[1], ramp(l, c->dist[0], c->dist[1])) * q->ch.speed * loud * (c->blended ? weight(c, p->age / p->life) : 1) * dt2 / l;
        cross(t, v, axis);
        add(p->vel, t, speed);
    }
}

/* A vortex that can also hold particles at their distance (flag 2) or pull them onto a ring (flag 4). */
static void vortex2(const Parts *q, Def *d, const Rule *c, double dt, double dt2)
{
    const double *cp = d->cp[c->cp[0]], loud = loudness(q, c), R = c->more[1];
    double a[3], v[3], u[3], w[3], spin[3], h, r, t, speed, l, pull, k;
    Particle *p, *end = d->p + d->n;
    int i;
    copy3(a, c->axis);
    turn_by(a, angles_of(q, d, c->cp[0]));
    EACH(p) {
        sub(v, p->pos, cp);
        h = c->flags & 1 ? dot(v, a) : 0;
        add(v, a, -h);
        r = len(v);
        unit(u, v, kZero);
        if (c->flags & 4)
            t = part((away(R - r) - c->more[2]) / c->more[3]);
        else
            t = c->dist[0] != c->dist[1] ? part((r - c->dist[0]) / (c->dist[1] - c->dist[0])) : 0;
        speed = lerp(c->speed[0], c->speed[1], t) * q->ch.speed * loud * dt2;
        for (i = 0; i < 3; i++)
            w[i] = p->pos[i] + p->vel[i] * dt - cp[i] - h * a[i];
        l = len(w);
        pull = l > 0 && dt > 0 ? (r / l - 1) * (c->flags & 2 ? c->more[0] : 0) / dt : 0;
        if (c->flags & 4)
            pull += (R > r ? 1 : R < r ? -1 : 0) * (t > 0 ? 1 - t : 0) * dt * c->more[4];
        cross(spin, u, a);
        k = weight(c, p->age / p->life);
        for (i = 0; i < 3; i++)
            p->vel[i] += (spin[i] * speed + w[i] * pull) * k;
    }
}

/* Pulls towards a point, harder the closer; flag 2: never past it; flag 1: what passes close to it dies. */
static void attract(const Parts *q, Def *d, const Rule *c, double dt2)
{
    const double *cp = d->cp[c->cp[0]], th = c->dist[0];
    Particle *p, *end = d->p + d->n;
    EACH(p) {
        double v[3], l, s;
        sub(v, p->pos, cp);
        if (v[0] < th && v[0] > -th && v[1] < th && v[1] > -th) { /* far outside on one side alone: no need for the distance */
            l = len(v);
            if (l > 1e-6 && l < th) {
                s = (1 - l / th) * c->scale[0] * q->ch.speed * dt2 * (c->blended ? weight(c, p->age / p->life) : 1);
                if (c->flags & 2 && l < s)
                    s = l;
                add(p->vel, v, -1 / l * s);
            }
        }
        if (c->flags & 1) {
            double way[3], u[3], e[3], sl;
            sub(way, p->pos, p->prev);
            sl = len(way);
            unit(u, way, kZero);
            sub(e, cp, p->prev);
            l = least(most(dot(e, u), 0), sl);
            sub(e, p->prev, cp);
            add(e, u, l);
            if (dot(e, e) < c->dist[1] * c->dist[1])
                p->age = p->life;
        }
    }
}

/* Flocking: keep apart, take the neighbours' speed, move to their middle. In a big flock each one looks at every n-th
   other only, different ones each step. */
static void boids(Def *d, const Rule *c, double dt2)
{
    uint32_t n = d->n, stride = n / 200 + 1, i, j;
    double step = stride * dt2, sf = c->more[0] * step, af = c->more[1] * step, cf = c->more[2] * step, most2 = c->speed[0] * c->speed[0];
    int a;
    for (i = 0; i < n; i++) {
        Particle *p = &d->p[i];
        double apart[3] = { 0 }, vel[3] = { 0 }, pos[3] = { 0 }, w, v0, v1;
        uint32_t close = 0, near = 0;
        for (j = (d->frame + i) % stride; j < n; j += stride) {
            const Particle *o = &d->p[j];
            double v[3], l;
            sub(v, p->pos, o->pos);
            l = len(v);
            if (l != 0 && l < c->dist[0]) {
                add(apart, v, c->dist[0] / l - 1);
                close++;
            }
            if (l < c->dist[1]) {
                add(vel, o->vel, 1);
                add(pos, o->pos, 1);
                near++;
            }
        }
        w = weight(c, p->age / p->life);
        v0 = len(p->vel);
        for (a = 0; a < 3; a++) {
            double dv = close ? apart[a] / close * sf : 0;
            if (near)
                dv += (vel[a] / near - p->vel[a]) * af + (pos[a] / near - p->pos[a]) * cf;
            p->vel[a] += dv * w;
        }
        v1 = len(p->vel);
        for (a = 0; c->flags & 1 && v1 * v1 > most(v0 * v0, most2) && a < 3; a++)
            p->vel[a] *= c->speed[0] / v1;
    }
}

/* Put back on the surface; then it bounces, slides, stops or dies. */
static void collide(const Rule *c, Particle *p, const double *n, double push)
{
    double nv = dot(n, p->vel);
    add(p->pos, n, push);
    switch (c->how[0]) {
    case 0: add(p->vel, n, nv * (-1 - c->more[0])); break;
    case 1: add(p->vel, n, -nv); break;
    case 2: copy3(p->vel, kZero); break;
    default: p->age = p->life;
    }
    if (c->flags & 2)
        copy3(p->av, kZero);
}

static void collisions(const Parts *q, Def *d, const Rule *c)
{
    const double *cp = d->cp[c->cp[0]];
    double o[3], v[3], w[3], l, away_, side[4][4];
    Particle *p, *end = d->p + d->n;
    int i, k;
    copy3(o, c->origin);
    if (c->flags & 1)
        add(o, cp, 1);
    if (c->kind == O_BOUNDS) /* the scene's rectangle, seen from the layer's own space */
        for (k = 0; k < 4; k++) {
            const float *m = d->world || d->loose ? kIdentity : q->m;
            int axis = k & 1, way = k < 2 ? 1 : -1;
            for (i = 0; i < 3; i++)
                v[i] = (double)way * m[i * 4 + axis];
            l = len(v);
            l = l > 0 ? l : 1;
            for (i = 0; i < 3; i++)
                side[k][i] = v[i] / l;
            side[k][3] = ((k < 2 ? 0 : -(double)q->s->flat[axis]) - (double)way * m[12 + axis]) / l;
        }
    away_ = c->flags & 1 ? dot(c->axis, cp) : c->dist[0];
    EACH(p) {
        switch (c->kind) {
        case O_PLANE:
            l = dot(c->axis, p->pos);
            if (l < away_)
                collide(c, p, c->axis, away_ - l);
            break;
        case O_BALL:
            sub(v, p->pos, o);
            l = len(v);
            if (l > 0 && l < c->dist[0]) {
                unit(w, v, kZero);
                collide(c, p, w, c->dist[0] - l);
            }
            break;
        case O_BOUNDS:
            for (k = 0; k < 4; k++) {
                l = dot(side[k], p->pos);
                if (l < side[k][3])
                    collide(c, p, side[k], side[k][3] - l);
            }
            break;
        case O_QUAD: /* only what crossed it since the last step, front to back */
            sub(v, p->pos, o);
            sub(w, p->prev, o);
            l = dot(v, c->axis);
            if (l <= 0 && dot(w, c->axis) > 0 && away(dot(v, c->min)) < c->freq[0] && away(dot(v, c->max)) < c->freq[1])
                collide(c, p, c->axis, -l * 1.05);
            break;
        }
    }
}

/* The layer's "speed" is in every force as well, not only in the way they start; a swing goes faster with it, not wider
   (what the program registers for it, 0x1401DB91C to 0x1401E3D98, and measured). */
static void change(Parts *q, Def *d, Rule *c, double dt, double dt2)
{
    Particle *p, *end = d->p + d->n;
    const double *cp = d->cp[c->cp[0]];
    double a, b, f, v[3], w[3], l;
    int i;
    switch (c->kind) {
    case O_MOVE: { /* gravity first, the move with the new speed, then drag */
        double keep_ = 1 - least(c->more[0] * dt2, 0.9999999), k = dt * q->ch.speed, gx = c->axis[0] * k, gy = c->axis[1] * k, gz = c->axis[2] * k;
        EACH(p) {
            double x = p->vel[0] + gx, y = p->vel[1] + gy, z = p->vel[2] + gz;
            p->pos[0] += x * dt;
            p->pos[1] += y * dt;
            p->pos[2] += z * dt;
            p->vel[0] = x * keep_;
            p->vel[1] = y * keep_;
            p->vel[2] = z * keep_;
        }
        break;
    }
    case O_SPIN:
        a = least(1, c->more[0] * dt);
        EACH(p)
            for (i = 0; i < 3; i++) {
                p->av[i] += c->axis[i] * q->ch.speed * dt;
                p->av[i] -= p->av[i] * a;
                p->rot[i] += p->av[i] * dt;
            }
        break;
    case O_FADE:
        EACH(p) {
            int in_, out;
            f = p->age / p->life;
            in_ = f < c->time[0];
            out = c->time[1] < f;
            a = f / c->time[0];
            b = (1 - f) / (1 - c->time[1]);
            if (in_ && out) /* where both count, Wallpaper Engine joins the bits of the two numbers */
                p->a *= bits_float(float_bits(a) | float_bits(b));
            else if (in_ || out)
                p->a *= in_ ? a : b;
        }
        break;
    case O_SIZE: /* the layer's size and colour count again in each step that changes them (measured; its see-through doesn't) */
        EACH(p)
            p->size *= q->ch.size * lerp(c->min[0], c->max[0], ramp(p->age / p->life, c->time[0], c->time[1]));
        break;
    case O_ALPHA:
        EACH(p)
            p->a *= lerp(c->min[0], c->max[0], ramp(p->age / p->life, c->time[0], c->time[1]));
        break;
    case O_COLOR: {
        double from[3], to[3], tint[3], by[3];
        copy3(from, c->min);
        copy3(to, c->max);
        if (recoloured(q, d)) { /* moved as the start colours are */
            to_hsv(tint, q->ch.color);
            sub(by, tint, d->own);
            retint(from, by, tint[0]);
            retint(to, by, tint[0]);
        }
        EACH(p) {
            f = ramp(p->age / p->life, c->time[0], c->time[1]);
            for (i = 0; i < 3; i++)
                p->col[i] *= lerp(from[i], to[i], f);
        }
        break;
    }
    case O_SWING_ALPHA:
        EACH(p) {
            a = swing(c, p);
            p->a *= c->blended ? lerp(1, a, weight(c, p->age / p->life)) : a;
        }
        break;
    case O_SWING_SIZE:
        EACH(p) {
            a = swing(c, p);
            p->size *= c->blended ? 1 + weight(c, p->age / p->life) * a : a; /* blended, the size grows by it */
        }
        break;
    case O_SWING: /* moves by how much a sine changed since the last step */
        EACH(p) {
            double r = p->rnd, fr = lerp(c->freq[0], c->freq[1], r) * q->ch.speed, ph = lerp(c->phase[0], c->phase[1], r) + p->age, py = ph + TAU * r;
            a = lerp(c->scale[0], c->scale[1], r) * (c->blended ? weight(c, p->age / p->life) : 1);
            if (c->axis[0] || c->axis[2]) {
                b = a * (sine(ph * fr) - sine((ph - dt) * fr));
                p->pos[0] += b * c->axis[0];
                p->pos[2] += b * c->axis[2];
            }
            if (c->axis[1])
                p->pos[1] += a * (sine(py * fr) - sine((py - dt) * fr)) * c->axis[1];
        }
        break;
    case O_TURBULENCE: turbulence(q, d, c, dt2); break;
    case O_VORTEX: vortex(q, d, c, dt2); break;
    case O_VORTEX2: vortex2(q, d, c, dt, dt2); break;
    case O_ATTRACT: attract(q, d, c, dt2); break;
    case O_CAP:
        EACH(p)
            if ((l = len(p->vel)) > c->speed[0]) {
                a = lerp(1, c->speed[0] / l, weight(c, p->age / p->life));
                for (i = 0; i < 3; i++)
                    p->vel[i] *= a;
            }
        break;
    case O_SLOW:
        EACH(p) {
            sub(v, p->pos, cp);
            a = c->dist[0] != c->dist[1] ? part((len(v) - c->dist[0]) / (c->dist[1] - c->dist[0])) : 0;
            a = part((c->more[0] + a * (c->more[0] != c->more[1] ? c->more[1] - c->more[0] : 1)) * dt); /* 1 when they are equal, as the program does */
            a = 1 - a * weight(c, p->age / p->life);
            for (i = 0; i < 3; i++)
                p->vel[i] *= a;
        }
        break;
    case O_KEEP: /* they move along with the point, then to their distance from it */
        a = c->more[0] == 0 ? 1 : part(c->more[0] * dt);
        sub(w, cp, d->cp_before[c->cp[0]]);
        EACH(p) {
            add(p->pos, w, 1);
            sub(v, p->pos, cp);
            l = len(v);
            if (l > 0)
                add(p->pos, v, (c->dist[0] / l - 1) * a * weight(c, p->age / p->life));
        }
        break;
    case O_KEEP_BETWEEN: { /* they keep their place along the line between two points as the points move */
        const double *A = cp, *B = d->cp[c->cp[1]], *A0 = d->cp_before[c->cp[0]], *B0 = d->cp_before[c->cp[1]];
        double was[3], now[3], up[3], lw, ln;
        sub(was, B0, A0);
        sub(now, B, A);
        lw = len(was);
        ln = len(now);
        if (lw * lw <= 1e-6 || ln * ln <= 1e-6)
            break;
        unit(up, was, kZero);
        EACH(p) {
            sub(v, p->pos, A0);
            a = dot(v, up);
            b = part(a / lw);
            for (i = 0; i < 3; i++)
                p->pos[i] += A[i] - A0[i] - a * up[i] + b * now[i];
        }
        break;
    }
    case O_BOIDS: boids(d, c, dt2); break;
    case O_PLANE: case O_BALL: case O_BOUNDS: case O_QUAD: collisions(q, d, c); break;
    case O_REMAP:
        EACH(p)
            remap(q, d, c, p, weight(c, p->age / p->life), 0);
        break;
    case O_INHERIT:
        EACH(p)
            inherit(q, d, c, p, 0);
        break;
    }
}

/* A trail keeps a particle's last places, one every length / segments seconds. */
static void record(Def *d, Particle *p, int now)
{
    uint32_t segs = d->segments;
    double (*t)[3];
    if (p->slot < 0)
        return;
    t = d->trail + (size_t)p->slot * segs;
    if (!p->trail_n) {
        copy3(t[0], p->pos);
        p->trail_n = 1;
        return;
    }
    if (!now)
        return;
    p->trail_at = (uint16_t)((p->trail_at + segs - 1) % segs);
    copy3(t[p->trail_at], p->pos);
    if (p->trail_n < segs)
        p->trail_n++;
}

static void dies(Parts *q, Def *d, Particle *p)
{
    uint32_t k;
    for (k = 0; k < d->children; k++) {
        const Child *x = &d->child[k];
        Place at = kNowhere;
        if (x->type != DEATH || chance(q) > x->probability || x->def->instances >= x->most)
            continue;
        if (p->kin < 0 && x->def->inherits) {
            if ((p->kin = kin_new(q)) < 0)
                continue;
            kin_begin(q, p);
        }
        copy3(at.off, p->pos);
        add_child(q, x, at, -1, p->kin, p->space);
    }
    particle_end(q, d, p);
}

/* A particle and its trail, moved along with the particle its system follows. */
static void carry(Def *d, Particle *p, const double *by)
{
    uint32_t i;
    add(p->pos, by, 1);
    for (i = 0; p->slot >= 0 && i < p->trail_n; i++)
        add(d->trail[(size_t)p->slot * d->segments + (p->trail_at + i) % d->segments], by, 1);
}

static void update(Parts *q, Def *d, double dt)
{
    uint32_t i, k, n = 0;
    int now; /* the moment when trails note where their particles are */
    double dt2 = dt > 0.025 ? nat_pow(0.025 / dt, 0.7) * dt : dt; /* slow frames don't slow particles down too much */
    for (i = 0; i < d->n; i++) {
        Particle *p = &d->p[i];
        p->age += dt;
        if (p->age >= p->life) {
            dies(q, d, p);
            continue;
        }
        p->size = p->size0;
        p->a = p->a0;
        copy3(p->col, p->col0);
        if (d->needs_prev)
            copy3(p->prev, p->pos);
        if (n != i)
            d->p[n] = *p;
        n++;
    }
    d->n = n;
    for (i = 0; i < n; i++)
        if (d->p[i].ride >= 0)
            carry(d, &d->p[i], q->kin[d->p[i].ride].moved);
    for (k = 0; k < d->rules; k++)
        change(q, d, &d->rule[k], dt, dt2);
    now = d->segments && (d->trail_t += dt) >= d->every;
    if (now)
        d->trail_t = 0; /* from the start again, so a step lasts whole frames, as in Wallpaper Engine */
    for (i = 0; i < n; i++) {
        if (d->segments)
            record(d, &d->p[i], now);
        kin_update(q, &d->p[i]);
    }
    d->frame++;
}

static void step(Parts *q, double dt)
{
    uint32_t i, k, n = 0;
    q->t += dt;
    for (i = 0; i < q->lists; i++) {
        Def *d = q->list[i];
        memcpy(d->cp_before, d->cp, sizeof d->cp_before);
        for (k = 0; k < 8; k++)
            control_point(q, d, (int)k, d->cps[0][k]);
        for (k = 0; d->through && k < 8; k++)
            point(d->cps[1][k], q->m, d->cps[0][k]);
        if (!d->cp_known)
            memcpy(d->cp_before, d->cp, sizeof d->cp_before);
        d->cp_known = 1;
    }
    for (i = 0; i < q->insts; i++) /* those made meanwhile take their turn too */
        emit(q, i, dt);
    for (i = 0; i < q->insts; i++) {
        if (q->inst[i].done) {
            instance_end(q, &q->inst[i]);
            continue;
        }
        if (n != i) {
            q->inst[n] = q->inst[i];
            memcpy(&q->emits[(size_t)n * q->stride], &q->emits[(size_t)i * q->stride], q->stride * sizeof *q->emits);
        }
        n++;
    }
    q->insts = n;
    for (i = 0; i < q->lists; i++)
        update(q, q->list[i], dt);
}

static void restart(Parts *q)
{
    uint32_t i, k;
    double left = q->seed * 7919 + 17, work = 0;
    for (i = 0; i < q->lists; i++) {
        Def *d = q->list[i];
        d->n = d->frame = d->instances = d->in_spaces = d->slots = d->spares = 0;
        d->cp_known = 0;
        d->trail_t = 0;
        for (k = 0; k < d->births; k++)
            d->birth[k].begun = 0;
    }
    q->insts = q->kins = q->spaces = 0;
    q->kin_free = q->space_free = -1;
    q->rnd = (uint32_t)(int64_t)left;
    q->t = 0;
    if (add_instance(q, q->list[0], kNowhere, -1, 1, -1, -1, NULL, kNowhere))
        add_statics(q, q->list[0], kNowhere, -1);
    for (left = least(q->list[0]->starttime, MOST_AHEAD); left > 1e-6 && work < MOST_WORK; left -= 1.0 / 30) {
        step(q, least(1.0 / 30, left));
        for (i = 0, work += 100; i < q->lists; i++)
            work += q->list[i]->n;
    }
    q->t = 0; /* the head start happened before time 0 */
}

/* ---- for the scene ---- */

Parts *parts_open(Scene *s, Node *n, Recipe *r)
{
    Parts *q = keep(s, sizeof *q);
    char *path = text_of(s, value(s, in(n->o, "particle")));
    Ref list = in(n->o, "dependencies");
    Def *d, *root;
    uint32_t i, k, count = 0;
    if (!q || !path)
        return NULL;
    q->s = s;
    n->parts = q; /* from here on parts_close frees what it has */
    root = def_open(q, n, path, 0, r);
    if (!root || s->failed)
        return NULL;
    n->perspective |= root->perspective; /* for all of the layer, its children too (Wallpaper Engine, 0x14025A2AE) */
    for (d = q->defs; d; d = d->next)
        count++;
    q->list = keep(s, count * sizeof *q->list);
    if (!q->list)
        return NULL;
    q->stride = 1;
    order(q, root, 0);
    q->seed = n->id ? n->id : 1;
    changes(q, in(n->o, "instanceoverride"), &q->first);
    for (i = 0; i < root->emitters; i++)
        if (root->emitter[i].kind == E_LAYER && !q->image) {
            q->image = keep(s, root->emitters * sizeof *q->image);
            q->images = q->image ? root->emitters : 0;
        }
    for (i = 0; i < q->images; i++)
        q->image[i].node = -1;
    for (k = 0; k < length_of(list); k++) {
        char type[16];
        Ref o = item(list, k);
        double at = number(in(o, "index"), 0);
        if (type_of(in(o, "type")) != JS_STRING || js_str(o.j, in(o, "type").v, type, sizeof type) >= sizeof type || !text_is(type, "emitterimage") ||
            !(at >= 0 && at < q->images) || q->image[(int)at].node >= 0)
            continue;
        q->image[(int)at].node = node_of(s, number(in(o, "id"), -1e9));
    }
    memset(&q->seen, 0xFF, sizeof q->seen);
    changes_now(q);
    return q;
}

void parts_close(Parts *q)
{
    Def *d;
    uint32_t i;
    if (!q)
        return;
    for (d = q->defs; d; d = d->next) {
        nat_free(d->p);
        nat_free(d->trail);
        nat_free(d->spare);
    }
    for (i = 0; i < q->images; i++) {
        nat_free(q->image[i].xy);
        nat_free(q->image[i].rgb);
    }
    nat_free(q->inst);
    nat_free(q->emits);
    nat_free(q->kin);
    nat_free(q->space);
}

/* Up to the scene's time, in steps of 1/30 second at most. m: where the layer is; pointer: the mouse in the scene. */
void parts_step(Parts *q, const float *m, const double *pointer)
{
    double now = q->s->time, speed, a = m[0], b = m[1], c = m[4], d = m[5], det = a * d - b * c;
    if (!q->placed || memcmp(q->m, m, sizeof q->m)) {
        memcpy(q->m, m, sizeof q->m);
        invert4(q->back, m);
    }
    q->placed = 1;
    if (!q->begun) { /* the head start, once it is known where the layer is */
        q->begun = 1;
        q->ch = q->first;
        restart(q);
        memset(&q->seen, 0xFF, sizeof q->seen);
    }
    changes_now(q);
    /* The mouse on the layer's own flat plane. */
    det = det != 0 ? det : 1;
    q->pointer[0] = (d * pointer[0] - c * pointer[1] - (d * m[12] - c * m[13])) / det;
    q->pointer[1] = (a * pointer[1] - b * pointer[0] - (a * m[13] - b * m[12])) / det;
    q->pointer[2] = 0;
    speed = q->ch.rate > 0.01 ? least(q->ch.rate, 100) : q->ch.rate == q->ch.rate ? 0.01 : 1; /* the layer's "rate" is how fast its time runs */
    q->sim_t = !q->played || now < q->layer_t ? now * speed : q->sim_t + (now - q->layer_t) * speed;
    q->layer_t = now;
    q->played = 1;
    if (q->sim_t < q->t - 1e-6)
        restart(q);
    if (q->sim_t - q->t > MOST_GAP)
        q->t = q->sim_t - CATCH_UP;
    while (q->sim_t - q->t > 1e-6)
        step(q, least(1.0 / 30, q->sim_t - q->t));
}

/* ---- for scripts ---- */

double *parts_change(Parts *q, uint32_t i, uint32_t *n)
{
    *n = i < 7 ? 1 : 3;
    return i < 7 ? &q->tied.count + i : i == 7 ? q->tied.color : i < 16 ? q->tied.cp[i - 8] : q->tied.angle[i - 16];
}

void parts_given(Parts *q, int what, int i)
{
    if (what == 1) {
        q->cp_set |= (uint8_t)(1 << i);
    } else if (what == 2) {
        q->angle_set |= (uint8_t)(1 << i);
    } else {
        q->color_set = 1;
        q->color_255 = 0;
    }
    memset(&q->seen, 0xFF, sizeof q->seen); /* looked at again, also when the numbers are the same */
}

void parts_color(const Parts *q, double out[3])
{
    int i;
    for (i = 0; i < 3; i++)
        out[i] = q->color_255 ? q->tied.color[i] / 255 : q->tied.color[i];
}

void parts_point(const Parts *q, int i, double out[3])
{
    if (q->cp_set >> i & 1 && !(q->list[0]->cp_set >> i & 1) && !(q->list[0]->cp_there & q->list[0]->cp_pointer & 1 << i))
        copy3(out, q->tied.cp[i]);
    else
        control_point(q, q->list[0], i, out);
}

void parts_pause(Parts *q, int on) { q->paused = (uint8_t)on; }

void parts_burst(Parts *q, uint32_t n)
{
    uint32_t i, k, m;
    changes_now(q);
    for (i = 0; i < q->insts && !q->inst[i].root; i++)
        ;
    for (k = 0; i < q->insts && k < q->list[0]->emitters; k++)
        for (m = n; m && spawn(q, i, k); m--)
            ;
}

void parts_again(Parts *q)
{
    changes_now(q);
    restart(q);
    q->t = q->sim_t;
}

void parts_clear(Parts *q)
{
    uint32_t i;
    for (i = 0; i < q->lists; i++) {
        Def *d = q->list[i];
        while (d->n)
            particle_end(q, d, &d->p[--d->n]);
    }
}

/* ---- drawing ---- */

static uint32_t quads_in(const Def *d, const View *v, int all, int32_t space, uint32_t *particles)
{
    uint32_t i, n = 0, quads = 0;
    if (all && !(v->rope && v->trail)) {
        n = quads = d->n;
    } else {
        for (i = 0; i < d->n; i++)
            if (all || d->p[i].space == space) {
                n++;
                quads += v->rope && v->trail ? d->p[i].trail_n : 1;
            }
    }
    *particles = n;
    return (v->rope && !v->trail ? (n > 1 ? n - 1 : 0) : quads) * v->pieces;
}

/* The next thing to draw: a system's particles in one space, by one of its renderers. Start with *f zeroed. */
int parts_next(Parts *q, Flock *f)
{
    if (!f->started) {
        f->started = 1;
        q->draws++;
    }
    for (; f->def < q->lists; f->def++, f->group = f->view = 0) {
        const Def *d = q->list[f->def];
        while (f->group < d->n) {
            const View *v = &d->view[f->view];
            int32_t space = d->p[f->group].space;
            int all = !d->in_spaces;
            uint32_t n, k = 0;
            if (!f->view && !all) { /* only when no earlier particle was in the same space */
                while (k < f->group && d->p[k].space != space)
                    k = space >= 0 ? f->group : k + 1;
                if (k < f->group || (space >= 0 && q->space[space].drawn == q->draws)) {
                    f->group++;
                    continue;
                }
                if (space >= 0)
                    q->space[space].drawn = q->draws;
            }
            f->quads = quads_in(d, v, all, space, &n);
            f->all = (uint8_t)all;
            f->space = space;
            f->now = f->view;
            f->at = f->seg = f->cut = 0;
            f->first = ~0u;
            if (++f->view == d->views) {
                f->view = 0;
                f->group = all ? d->n : f->group + 1;
            }
            if (f->quads) {
                const Pic *t = v->mat->file[0];
                int trail = v->trail;
                f->mat = v->mat;
                f->facing = &v->facing;
                f->system = d;
                f->corners = v->rope ? GFX_ROPE : GFX_SPRITES;
                memcpy(f->model, d->world || d->loose ? kIdentity : q->m, sizeof f->model);
                if (space >= 0) {
                    float t2[16];
                    space_matrix(q, space, t2);
                    mul4(f->model, f->model, t2);
                }
                memset(f->trail, 0, sizeof f->trail);
                memset(f->sheet, 0, sizeof f->sheet);
                if (v->rope) {
                    f->trail[0] = f->trail[3] = (float)(trail ? v->segments : n);
                    f->trail[2] = trail && d->every > 0 ? (float)least(d->trail_t / d->every, 1) : 1; /* how far the newest piece has grown */
                } else if (trail) {
                    f->trail[0] = (float)v->length;
                    f->trail[1] = (float)v->longest;
                    f->trail[2] = (float)v->shortest;
                }
                if (t && t->frame_count && !v->rope) {
                    f->sheet[0] = t->frame_w / t->res[0];
                    f->sheet[1] = t->frame_h / t->res[1];
                    f->sheet[2] = (float)t->frame_count;
                    f->sheet[3] = t->frame_h / t->frame_w;
                }
                return 1;
            }
        }
    }
    return 0;
}

static const Particle *next_in(const Def *d, const Flock *f, uint32_t *i) /* from *i on, in this space */
{
    while (*i < d->n && !f->all && d->p[*i].space != f->space)
        ++*i;
    return *i < d->n ? &d->p[*i] : NULL;
}

static float *sprites(const Def *d, Flock *f, float *out, uint32_t quads)
{
    const Particle *p;
    float v[17];
    int k;
    for (; quads && (p = next_in(d, f, &f->at)) != NULL; quads--, f->at++) {
        double life = least(0.9999, p->age / p->life) * d->sequence;
        for (k = 0; k < 3; k++) {
            v[k] = (float)p->pos[k];
            v[9 + k] = (float)p->col[k];
            v[13 + k] = (float)p->vel[k];
        }
        v[5] = (float)p->rot[2];
        v[6] = (float)p->size;
        v[7] = (float)p->rot[0];
        v[8] = (float)p->rot[1];
        v[12] = (float)part(p->a);
        v[16] = d->random_frame ? p->frame : (float)least(0.9999, life - whole(life));
        for (k = 0; k < 4; k++, out += 17) { /* straight to the graphics card's memory: written once, in order */
            v[3] = (float)(k & 1);
            v[4] = (float)(k >> 1);
            memcpy(out, v, sizeof v);
        }
    }
    return out;
}

typedef struct { const double *pos; const Particle *p; } Knot;

/* The next pieces of a rope's segment (its two ends with the points before and after them, sizes and colours), closer
   together at its ends. f->cut is back at 0 when that was the last one. */
static float *segment(Flock *f, const View *w, float *out, uint32_t *quads, const Knot *k, double length, double at)
{
    const Knot *a = &k[1], *b = &k[2];
    float v[26];
    int i;
    for (i = 0; i < 3; i++) {
        v[i] = (float)a->pos[i];
        v[4 + i] = (float)b->pos[i];
        v[8 + i] = (float)k[0].pos[i];
        v[12 + i] = (float)k[3].pos[i];
        v[16 + i] = (float)b->p->col[i];
        v[22 + i] = (float)a->p->col[i];
    }
    v[3] = (float)a->p->size;
    v[7] = (float)length;
    v[11] = (float)at;
    v[15] = (float)b->p->size;
    v[19] = (float)part(b->p->a);
    v[25] = (float)part(a->p->a);
    for (; *quads && f->cut < w->pieces; f->cut++, --*quads)
        for (i = 0; i < 4; i++, out += 26) {
            double t = (double)(f->cut + (i >> 1)) / w->pieces;
            v[20] = (float)(i & 1);
            v[21] = (float)(t * t * (3 - 2 * t));
            memcpy(out, v, sizeof v);
        }
    if (f->cut == w->pieces)
        f->cut = 0;
    return out;
}

static void rope(const Def *d, Flock *f, float *out, uint32_t quads) /* one line through the particles, oldest first */
{
    const View *w = &d->view[f->now];
    uint32_t i[4];
    Knot k[4];
    int c;
    while (quads) {
        i[1] = f->at;
        k[1].p = next_in(d, f, &i[1]);
        i[2] = i[1] + 1;
        k[2].p = k[1].p ? next_in(d, f, &i[2]) : NULL;
        if (!k[2].p)
            return;
        i[3] = i[2] + 1;
        k[3].p = next_in(d, f, &i[3]);
        k[3].p = k[3].p ? k[3].p : k[2].p;
        k[0].p = f->first == ~0u ? k[1].p : &d->p[f->first];
        for (c = 0; c < 4; c++)
            k[c].pos = k[c].p->pos;
        out = segment(f, w, out, &quads, k, f->quads / w->pieces + 1.0, f->seg);
        if (f->cut)
            return; /* the rest of it comes with the next call */
        f->seg++;
        f->first = i[1];
        f->at = i[2];
    }
}

static const double *knot(const Def *d, const Particle *p, uint32_t i) /* the particle itself, then the places it has been */
{
    return i ? d->trail[(size_t)p->slot * d->segments + (p->trail_at + i - 1) % d->segments] : p->pos;
}

static void trails(const Def *d, Flock *f, float *out, uint32_t quads)
{
    const View *w = &d->view[f->now];
    const Particle *p;
    Knot k[4];
    uint32_t i, c;
    while (quads && (p = next_in(d, f, &f->at)) != NULL) {
        for (i = f->seg; quads && i < p->trail_n; i += !f->cut) {
            for (c = 0; c < 4; c++)
                k[c].p = p;
            k[0].pos = knot(d, p, i ? i - 1 : 0);
            k[1].pos = knot(d, p, i);
            k[2].pos = knot(d, p, i + 1);
            k[3].pos = knot(d, p, i + 2 < p->trail_n ? i + 2 : p->trail_n);
            out = segment(f, w, out, &quads, k, p->trail_n, i);
        }
        f->seg = i;
        if (i >= p->trail_n) {
            f->seg = 0;
            f->at++;
        }
    }
}

/* The corners of the next pieces to draw: 4 for each of `quads`, as gfx.h lays them out. */
void parts_corners(Flock *f, float *out, uint32_t quads)
{
    const Def *d = f->system;
    if (f->corners == GFX_SPRITES)
        sprites(d, f, out, quads);
    else if (d->view[f->now].trail)
        trails(d, f, out, quads);
    else
        rope(d, f, out, quads);
}
