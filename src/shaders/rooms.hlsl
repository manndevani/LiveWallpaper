// The rooms a 3D model can stand in (../rooms.h, docs/STAGE.md): their shapes, light and surfaces.
// One program for each room: fxc /D NR=0 .. 11. The light that goes from wall to wall takes too long to work out
// on someone's PC, so tools/stage/bake.js worked it out beforehand, from this same file.
#include "../rooms.h"
#define OF_(nr, what) ROOM##nr##_##what
#define OF(nr, what) OF_(nr, what)
#define MINE(what) OF(NR, what)
static const float3 EYE = float3(MINE(EYE)), AT = float3(MINE(AT)), SUN = normalize(float3(MINE(SUN)));
static const float3 BEAM = float3(MINE(BEAM)), BASE = float3(MINE(BASE));
static const float ZOOM = MINE(ZOOM), SOFT = MINE(SOFT);

// ---- noise: plaster, sand, stone ----

float hash3(float3 p) { p = frac(p * 0.3183099 + 0.1) * 17; return frac(p.x * p.y * p.z * (p.x + p.y + p.z)); }
float noise(float3 x)
{
    float3 i = floor(x), f = frac(x);
    float2 o = float2(0, 1);
    f = f * f * (3 - 2 * f);
    return lerp(lerp(lerp(hash3(i), hash3(i + o.yxx), f.x), lerp(hash3(i + o.xyx), hash3(i + o.yyx), f.x), f.y),
                lerp(lerp(hash3(i + o.xxy), hash3(i + o.yxy), f.x), lerp(hash3(i + o.xyy), hash3(i + 1), f.x), f.y), f.z);
}
float cloudy(float3 p) { return noise(p) * 0.5 + noise(p * 2.1) * 0.25 + noise(p * 4.3) * 0.125 + noise(p * 8.7) * 0.0625; }

// ---- shapes: how far a point is from each ----

float box(float3 p, float3 b, float r) // b: half its size, r: how round its edges are
{
    float3 q = abs(p) - b + r;
    return length(max(q, 0)) + min(max(q.x, max(q.y, q.z)), 0) - r;
}
float disc(float3 p, float r, float h, float e)
{
    float2 d = float2(length(p.xz) - r, abs(p.y) - h) + e;
    return min(max(d.x, d.y), 0) + length(max(d, 0)) - e;
}
void add(inout float2 m, float d, float what) { if (d < m.x) m = float2(d, what); }

#define WALL 4   // what a thing is made of (surface)
#define GROUND 5
#define POOL 6
#define BLOCK 7

#if NR == 5
// 0 where a palm leaf outside the window is in the way
float palm(float2 w)
{
    float open = 1;
    [loop] for (int k = 0; k < 5; k++) {
        float2 z = w - float2(-3.0 + k * 1.25, 2.7 + 0.5 * sin(k * 2.9));
        float a = -0.55 + 0.5 * sin(k * 1.9);
        z = float2(z.x * cos(a) - z.y * sin(a), z.y * cos(a) + z.x * sin(a));
        z.x -= 0.10 * z.y * z.y;
        float y = -z.y, x = abs(z.x);
        if (x < 0.022 && y > -1 && y < 3.6) // its stem
            open = 0;
        float wide = 1.25 * pow(sin(saturate((y + 0.15) / 3.7) * 3.1416), 0.6), finger = abs(frac((y + x * 0.75) / 0.36) - 0.5);
        if (x < wide && finger < 0.27 * sqrt(saturate(1 - x / (wide + 0.01))) && y > 0 && y < 3.9)
            open = 0;
    }
    return open;
}
#endif
#if NR == 9
float dune(float3 p)
{
    float w = smoothstep(0.9, 4.2, length(p.xz * float2(0.7, 1) + float2(0, -0.6))); // level where the model stands
    float h = w * (0.22 * sin(p.x * 0.55 + p.z * 0.35 + 1) + 0.3 * sin(p.z * 0.6 - p.x * 0.22) - 0.1);
    h += smoothstep(-2, -9, p.z) * (1.1 + 0.8 * sin(p.x * 0.45 + 0.8));
    return h + 0.012 * sin(p.x * 8 + p.z * 3 + 2.5 * noise(p * float3(1.1, 0, 1.1))) * (0.4 + 0.6 * noise(p * 0.8));
}
#endif

// How far the nearest thing is, and what it is made of.
float2 room(float3 p)
{
    float2 m = float2(1e3, 0);
#if NR == 0 || NR == 4 || NR == 5
    add(m, p.y, GROUND);
    add(m, p.z + 1.1, WALL);
#elif NR == 1
    add(m, p.y, WALL);
    add(m, p.z + 2.0, WALL);
    add(m, box(p - float3(3.2, 3, -1.2), float3(1.6, 4, 1.9), 0.01), WALL);
    add(m, box(p - float3(-5.2, 3, -1.6), float3(2.2, 4, 1.2), 0.01), WALL);
    add(m, box(p - float3(0, 0.4, 0), float3(0.62, 0.4, 0.62), 0.008), GROUND);
#elif NR == 2
    add(m, box(p - float3(2.35, -0.11, -0.25), float3(3.1, 0.11, 0.75), 0.012), GROUND);
    add(m, p.z + 1.0, WALL);
#elif NR == 3
    float ledge = box(p - float3(0, -1.5, -0.2), float3(9, 1.5, 0.75), 0.03), wall = p.z + 1.25;
    if (ledge < 0.02) // its roughness costs a lot, and is only seen close by
        ledge -= 0.004 * noise(p * 22);
    else
        ledge -= 0.004;
    wall -= wall < 0.06 ? 0.03 * cloudy(p * 1.3) : 0.029;
    add(m, ledge, GROUND);
    add(m, wall, WALL);
#elif NR == 6
    add(m, p.y, WALL);
    add(m, p.z + 3.0, WALL);
    add(m, disc(p - float3(0, 0.11, 0), 1.9, 0.11, 0.012), WALL);
    add(m, disc(p - float3(0, 0.33, 0), 1.35, 0.11, 0.012), WALL);
    add(m, disc(p - float3(0, 0.55, 0), 0.85, 0.11, 0.012), WALL);
    add(m, disc((p - float3(0, 1.9, -2.7)).xzy, 1.75, 0.12, 0.012), WALL);
#elif NR == 7
    float2 q = float2(p.x + 1.7, p.y);
    add(m, p.y, GROUND);
    add(m, max(abs(p.z + 1.5) - 0.35, 1.15 - (q.y < 2.2 ? abs(q.x) : length(q - float2(0, 2.2)))), WALL);
#elif NR == 8
    add(m, p.y, POOL);
    add(m, p.z + 3.2, WALL);
    add(m, disc(p - float3(0, 0.02, 0), 0.78, 0.1, 0.01), GROUND);
#elif NR == 9
    add(m, (p.y - dune(p)) * 0.75, WALL);
#elif NR == 10
    add(m, p.y, GROUND);
    add(m, p.z + 4.0, WALL);
    add(m, 4.6 - p.x, WALL);
    add(m, p.x + 7.5, WALL);
    add(m, box(p - float3(0, 0.475, 0), float3(0.45, 0.475, 0.45), 0.008), BLOCK);
    add(m, max(max(max(5.6 - p.y, p.y - 5.9), p.z - 6.5), -box(p - float3(-1.2, 5.6, -0.4), float3(1.2, 40, 2.6), 0)), WALL);
#elif NR == 11
    add(m, p.y, GROUND);
    add(m, p.z + 1.3, WALL);
#endif
    return m;
}

// ---- light ----

// How much of the light's colour comes through the window on its way from l to p. The window is a hole in a wall
// far to the left, w its place there.
#define WINDOW(at) if (((at) - p.x) / l.x < 0) return 0; float3 q = p + l * (((at) - p.x) / l.x)
bool within(float2 w, float x, float y) { return abs(w.x) < x && abs(w.y) < y; }
float3 through(float3 p, float3 l)
{
#if NR == 0
    WINDOW(-6);
    float2 w = q.zy - float2(4.1, 4.9);
    return within(w, 1.6, 1.65) && abs(w.x + 0.1) > 0.05;
#elif NR == 1
    WINDOW(-7);
    return abs(q.z - 0.42 * (q.y - 8.4) - 4.45) < 0.95;
#elif NR == 2
    WINDOW(-6);
    float2 w = q.zy - float2(5.6, 6.0);
    return within(w, 1.25, 1.75) && abs(w.y + 0.55) > 0.05;
#elif NR == 3
    if (p.x > 6)
        return 0;
    float3 q = p + l * ((6 - p.x) / l.x);
    return smoothstep(0, 1.6, q.z - 0.35 * q.y - 1);
#elif NR == 4
    WINDOW(-6);
    float2 w = q.zy - 4.4;
    return within(w, 2.2, 2.3) && abs(w.x - 0.5) > 0.05 && abs(q.y - 0.15 - floor(q.y / 0.3) * 0.3) * 2 < 0.17;
#elif NR == 5
    WINDOW(-4);
    float2 w = q.zy - float2(2.6, 4.0);
    return within(w, 3.0, 2.6) ? palm(w) : 0;
#elif NR == 8
    WINDOW(-8);
    float2 w = q.zy - float2(4.2, 6.2);
    return within(w, 2.3, 1.75) && abs(w.x - 0.4) > 0.06;
#elif NR == 11
    float3 q = p + l * ((4 - p.z) / l.z); // a lamp with a coloured glass, not a window
    float r = length(float2(q.x - 1.95, q.y - 3.3) / float2(1.12, 1)), t = saturate(1 - r / 1.75);
    float3 c = lerp(float3(1, 0.16, 0.10), float3(1, 0.42, 0.08), smoothstep(0, 0.6, t));
    return lerp(c, float3(0.9, 0.12, 0.42), smoothstep(0.14, 0, t)) * smoothstep(1.75, 1.7, r);
#else
    return 1;
#endif
}

// What is seen in a direction where nothing is: the sky, or the rest of the room, which has no shape here.
float3 glow(float3 d, float3 below, float3 above, float3 side, float3 colour, float how)
{
    return lerp(below, above, saturate(d.y * 0.5 + 0.5)) + colour * how * pow(saturate(dot(d, normalize(side))), 3);
}
float3 sky(float3 d)
{
#if NR == 0
    return glow(d, float3(0.323, 0.313, 0.306), float3(0.399, 0.399, 0.42), float3(-1, 0.5, 0.8), float3(1, 0.97, 0.93), 0.7);
#elif NR == 1
    return glow(d, float3(0.028, 0.0252, 0.0224), float3(0.05, 0.0465, 0.043), float3(-0.6, 0.8, 0.9), float3(1, 0.92, 0.82), 0.14);
#elif NR == 2
    return glow(d, 0.22, float3(0.33, 0.333, 0.34), float3(-1, 0.4, 0.5), 1, 0.75);
#elif NR == 3
    return glow(d, float3(0.10, 0.085, 0.072), float3(0.2, 0.18, 0.16), float3(1, 0.6, 0.8), float3(1, 0.88, 0.75), 0.55);
#elif NR == 4
    return glow(d, float3(0.1615, 0.153, 0.153), float3(0.234, 0.239, 0.26), float3(-1, 0.4, 0.8), float3(1, 0.9, 0.8), 0.4);
#elif NR == 5
    return glow(d, float3(0.228, 0.24, 0.223), float3(0.3135, 0.33, 0.33), float3(-1, 0.5, 0.8), float3(1, 1, 0.92), 0.5);
#elif NR == 6
    return glow(d, float3(0.15, 0.12, 0.114), float3(0.22, 0.198, 0.1936), float3(-1, 0.8, 0.8), float3(1, 0.93, 0.9), 0.32);
#elif NR == 7
    return d.z < 0 ? 0.75 * lerp(float3(1.5, 0.86, 0.5), float3(0.45, 0.62, 0.95), smoothstep(-0.02, 0.26, d.y))
                   : float3(0.34, 0.299, 0.272);
#elif NR == 8
    return glow(d, float3(0.17, 0.184, 0.2), float3(0.34, 0.372, 0.4), float3(-1, 0.6, 0.6), float3(1, 0.95, 0.95), 0.5);
#elif NR == 9
    return 0.62 * lerp(float3(1.25, 0.72, 0.5), float3(0.3, 0.42, 0.68), smoothstep(-0.03, 0.5, d.y));
#elif NR == 10
    return d.y > 0 ? float3(0.62, 0.66, 0.72) * (0.5 + d.y) : 0.1;
#else
    return glow(d, float3(0.06, 0.042, 0.048), float3(0.048, 0.048, 0.08), float3(-1, 0.4, 0.8), float3(0.6, 0.55, 1), 0.14);
#endif
}

// ---- surfaces ----

float3 rough(float3 n, float3 p, float how, float scale)
{
    p *= scale;
    return normalize(n + how * (float3(noise(p), noise(p + 7), noise(p + 17)) - 0.5));
}
float3 plaster(float3 p, inout float3 n, float3 c, float k)
{
    n = rough(n, p, 0.05, 70);
    return c * (1 - k + k * 1.8 * cloudy(p * float3(1.1, 0.8, 1.1) + 3) + 0.025 * noise(p * float3(26, 22, 26)));
}
// The colour of a place; its bumps go into n. mirror: how much of what it faces it shows, seen from above.
float3 surface(float3 p, float what, inout float3 n, out float mirror)
{
    mirror = 0;
#if NR == 0
    return plaster(p, n, what == WALL ? float3(0.74, 0.71, 0.68) : float3(0.76, 0.70, 0.62), 0.06);
#elif NR == 1
    return plaster(p, n, float3(0.62, 0.56, 0.49), 0.1);
#elif NR == 2
    return float3(0.80, 0.79, 0.78) * (0.985 + 0.03 * noise(p * 30));
#elif NR == 3
    return plaster(p, n, what == WALL ? float3(0.62, 0.44, 0.33) : float3(0.50, 0.37, 0.29), what == WALL ? 0.22 : 0.25);
#elif NR == 4
    return plaster(p, n, what == WALL ? float3(0.74, 0.64, 0.53) : float3(0.62, 0.50, 0.40), 0.07);
#elif NR == 5
    return plaster(p, n, what == WALL ? float3(0.72, 0.74, 0.66) : float3(0.76, 0.74, 0.68), 0.06);
#elif NR == 6
    return float3(0.84, 0.52, 0.45) * (0.985 + 0.03 * noise(p * 30));
#elif NR == 7
    return plaster(p, n, what == WALL ? float3(0.78, 0.60, 0.46) : float3(0.74, 0.58, 0.45), 0.1);
#elif NR == 8
    if (what == POOL) {
        float r = length(p.xz), w = sin(r * 16) * 0.012 * exp(-r * 0.45) * smoothstep(0.75, 1.1, r);
        mirror = 0.38;
        n = normalize(float3(p.x / r * w + 0.004 * (noise(p * 5) - 0.5), 1, p.z / r * w + 0.006 * (noise(p * 5 + 9) - 0.5)));
        return float3(0.05, 0.075, 0.085);
    }
    return plaster(p, n, float3(0.60, 0.66, 0.70), 0.06);
#elif NR == 9
    return float3(0.80, 0.56, 0.37) * (0.93 + 0.12 * noise(p * 160));
#elif NR == 10
    if (what == BLOCK)
        return 0.8;
    float2 q = abs(frac((what == WALL ? float2(p.x + p.z, p.y) : p.xz) / 1.9) - 0.5); // slabs, and the joints between them
    return 0.52 * float3(1, 0.985, 0.96) * (0.78 + 0.38 * cloudy(p * 1.6) + 0.05 * noise(p * 40)) * (max(q.x, q.y) > 0.496 ? 0.55 : 1);
#else
    return plaster(p, n, what == WALL ? float3(0.74, 0.70, 0.70) : float3(0.60, 0.55, 0.55), 0.05);
#endif
}

// ---- looking ----

float3 faces(float3 p)
{
    float2 e = float2(1, -1) * 0.0006;
    return normalize(e.xyy * room(p + e.xyy).x + e.yyx * room(p + e.yyx).x + e.yxy * room(p + e.yxy).x + e.xxx * room(p + e.xxx).x);
}
// The first thing on the way from o along d. FALSE: nothing, up to `far`.
bool meets(float3 o, float3 d, float far, out float t, out float what)
{
    t = 0.004;
    what = 0;
    [loop] for (int i = 0; i < 500 && t < far; i++) { // most need 20; along a dune's crest it takes hundreds
        float2 h = room(o + d * t);
        what = h.y;
        if (h.x < 0.0005 + t * 0.00015)
            return true;
        t += h.x * 0.92;
    }
    return false;
}

// ---- the pictures worked out beforehand (tools/stage/bake.hlsl) ----

// A place in the view (0 the middle, 1 its upper edge) <-> in the picture of the light, 0..1. The picture holds all
// that is in front of the eye, however wide the screen, and most of its points are where most screens look.
static const float2 SPREAD = float2(2, 1.4);
float2 spread(float2 q) { return q / (SPREAD + abs(q)) * float2(0.5, -0.5) + 0.5; }
float2 unspread(float2 uv)
{
    float2 s = (uv - 0.5) * float2(2, -2);
    return SPREAD * s / (1.0001 - abs(s));
}
// A direction <-> its place in the picture of all that is around the model.
float2 to_around(float3 d) { return float2(atan2(d.x, -d.z) / 6.2831853 + 0.5, acos(clamp(d.y, -1, 1)) / 3.14159265); }
float3 from_around(float2 uv)
{
    float a = (uv.x - 0.5) * 6.2831853, b = uv.y * 3.14159265;
    return float3(sin(a) * sin(b), cos(b), -cos(a) * sin(b));
}

// ---- drawing (../room.c) ----
#ifndef BAKING
cbuffer Room : register(b3)
{
    float4 ray, ray_x, ray_y;  // a pixel -> the way the eye looks through it: ray + x * ray_x + y * ray_y
    float4 lit_mid, lit_x, lit_y; // WHAT_SUN: the middle of its picture (the room's units), and its half sides; lit_mid.w: tLight's full
    float4 step_;              // x: WHAT_, y: which of the pictures that are added up, z: how many, w: the picture's height
};
#define WHAT_VIEW 0  // what the eye sees: o0: its light without the sun's, o1: the sun's
#define WHAT_FAR 1   // how far away it is
#define WHAT_SHAPE 2 // the same as spread() has it, and the way it faces
#define WHAT_SUN 3   // how much of the sun's light comes to the model
Texture2D tLight : register(t1); // the light worked out beforehand
Texture2D tShape : register(t2); // WHAT_SHAPE's picture

static const float2 LIGHT_SIZE = float2(768, 432); // as in bake.js and room.c
static const float3 AHEAD = normalize(AT - EYE), RIGHT = normalize(cross(AHEAD, float3(0, 1, 0))), UP = cross(RIGHT, AHEAD);

float3 towards(float2 q) { return normalize(AHEAD * ZOOM + RIGHT * q.x + UP * q.y); }
float hash2(float2 p) { return frac(sin(dot(p, float2(12.9898, 78.233))) * 43758.5453); }

// The light from everywhere but the sun at p: of the points around it in the picture, those on the same surface.
float3 bounced(float3 p, float3 n)
{
    float3 d = p - EYE, sum = 0;
    float z = dot(d, AHEAD), all = 0;
    if (z < 0.05)
        return 0;
    float2 at = spread(ZOOM * float2(dot(d, RIGHT), dot(d, UP)) / z) * LIGHT_SIZE - 0.5, first = floor(at) - 1;
    [loop] for (int i = 0; i < 16; i++) {
        float2 k = clamp(first + float2(i & 3, i >> 2), 0, LIGHT_SIZE - 1), off = k - at;
        float4 s = tShape.Load(int3(k, 0));
        float3 there = EYE + towards(unspread((k + 0.5) / LIGHT_SIZE)) * s.w - p;
        float w = exp(-dot(off, off) * 0.7) * (pow(saturate(dot(s.xyz, n)), 8) * exp(-abs(dot(there, n)) * 40) + 1e-5);
        w *= s.w < 999; // not the sky's: there is no light in the picture
        float3 c = tLight.Load(int3(k, 0)).rgb;
        sum += w * c * c * 4;
        all += w;
    }
    return sum / max(all, 1e-9) * lit_mid.w * lit_mid.w;
}

struct Out { float4 rest : SV_Target0, sun : SV_Target1; };
Out one(float4 at)
{
    Out o;
    o.rest = o.sun = 0;
    int what = int(step_.x);
    float turn = hash2(at.xy) * 6.2831853, k = step_.y, far, made, mirror = 0;
    // The sun is wide: each picture looks at another part of it, and each point at them turned differently.
    float a = k * 2.39996323 + turn, r = sqrt((k + 0.5) / step_.z) * SOFT;
    float3 side = normalize(cross(SUN, float3(0, 1, 0.01)));
    float3 l = normalize(SUN + (side * cos(a) + cross(SUN, side) * sin(a)) * r);
    float3 p, n = SUN, g = SUN, c = 1, d;
    float2 px = at.xy;
    if (what == WHAT_VIEW) // and at another place of the pixel: smooth edges
        px += frac(float2(0.75487767, 0.56984029) * k + turn / 6.2831853) - 0.5;
    d = what == WHAT_SHAPE ? towards(unspread(at.xy / LIGHT_SIZE)) : normalize(ray.xyz + px.x * ray_x.xyz + px.y * ray_y.xyz);
    if (what == WHAT_SUN) {
        float2 q = at.xy / step_.w * float2(2, -2) + float2(-1, 1);
        p = lit_mid.xyz + q.x * lit_x.xyz + q.y * lit_y.xyz;
    } else {
        if (!meets(EYE, d, 60, far, made)) {
            o.rest = what == WHAT_VIEW ? float4(sky(d), 1) : float4(0, 0, 0, 1000);
            if (what == WHAT_FAR)
                o.rest = 1000;
            return o;
        }
        if (what == WHAT_FAR) {
            o.rest = far;
            return o;
        }
        p = EYE + d * far;
        n = g = faces(p);
        if (what == WHAT_SHAPE) {
            o.rest = float4(n, far);
            return o;
        }
        c = surface(p, made, n, mirror);
        o.rest.rgb = c * bounced(p, g);
#if NR == 8
        if (mirror > 0) { // the pool: what it shows of the room
            float3 e = reflect(d, n), here = p + g * 0.003;
            float f = mirror + (1 - mirror) * pow(1 - saturate(-dot(d, n)), 5), t, w, none;
            o.rest.rgb *= 1 - f;
            if (meets(here, e, 40, t, w)) {
                float3 q = here + e * t, m = faces(q), b = m, s = surface(q, w, b, none), sees = bounced(q, m), dim = through(q, l);
                if (any(dim > 0))
                    sees += dim * BEAM * saturate(dot(b, l));
                o.rest.rgb += f * s * sees;
            } else
                o.rest.rgb += f * sky(e);
            c *= 1 - f;
        }
#endif
        p += g * 0.003;
    }
    float nl = what == WHAT_SUN ? 1 : dot(n, l);
    if (nl > 0 && dot(g, l) > 0) {
        float3 dim = through(p, l);
        if (any(dim > 0) && !meets(p, l, 14, far, made))
            o.sun.rgb = c * dim * (what == WHAT_SUN ? 1 : BEAM * nl);
    }
    if (what == WHAT_SUN)
        o.rest = o.sun;
    return o;
}

// Its share of the sum. Not as a blend factor, which the driver in WSL takes for 0.
Out ps_main(float4 at : SV_Position)
{
    Out o = one(at);
    o.rest *= 1 / step_.z;
    o.sun *= 1 / step_.z;
    return o;
}
#endif
