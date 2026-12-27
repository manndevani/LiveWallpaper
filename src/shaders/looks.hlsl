// The looks of a 3D model (src_model.c, docs/STAGE.md): the finished view of the
// stage drawn again as dots, letters, pencil strokes or large pixels.
// Two programs each. The first works out one point for each dot, letter or
// large pixel, in a small picture; the second draws the screen from it. Pencil
// has no such grid: its first is the paper, which never changes.
cbuffer Look : register(b2) // PartConsts in src_model.c
{
    float4 view;  // the view's size; a dot's, letter's or pixel's size
    float4 at_;   // xy: the view's place in the target, z: size against a screen 1080 high
    float4 grid;  // xy: the first point's place in a slanted grid
    float4 spare[2];
};
Texture2D tView : register(t1);         // rgb: the stage; a: the lamp's light on the room (1: no shadow)
Texture2D tSeen : register(t2);         // xyz: the way the model's surface faces, w: how far it is (0: the room)
Texture2D tFirst : register(t3);        // what the first program made
Texture2D<float> tLetters : register(t4); // LETTERS side by side, the emptiest first
static const float LETTERS = 32;        // as in src_model.c

float lum(float3 c) { return dot(c, float3(0.299, 0.587, 0.114)); }
float3 vivid(float3 c, float k) { return saturate(lerp(lum(c), c, k)); }
float2 within(float2 p) { return clamp(p, 0, view.xy - 1); }
float4 stage(float2 p) { return tView.Load(int3(within(p), 0)); }
float4 seen(float2 p) { return tSeen.Load(int3(within(p), 0)); }
float hash(float2 p) { p = frac(p * float2(0.1031, 0.1030)); p += dot(p, p.yx + 33.33); return frac((p.x + p.y) * p.x); }
float noise(float2 p)
{
    float2 i = floor(p), f = frac(p);
    f = f * f * (3 - 2 * f);
    return lerp(lerp(hash(i), hash(i + float2(1, 0)), f.x), lerp(hash(i + float2(0, 1)), hash(i + 1), f.x), f.y);
}

// What lies in a box, looked at in nx x ny places. rgb: the model's colour,
// a: how much of the box is model; shadow: how dark the room is in the rest.
float4 box(float2 from, float2 size, uint nx, uint ny, out float shadow)
{
    float4 sum = 0;
    float dark = 0, n = nx * ny;
    [loop] for (uint k = 0; k < nx * ny; k++) {
        float2 p = from + (float2(k % nx, k / nx) + 0.5) * size / float2(nx, ny);
        float4 c = stage(p);
        if (seen(p).w > 0)
            sum += float4(c.rgb, 1);
        else
            dark += 1 - c.a;
    }
    shadow = sum.a < n ? dark / (n - sum.a) : 0;
    return float4(sum.rgb / max(sum.a, 1), sum.a / n);
}

// ---- Dots: a printed picture ----

static const float2x2 SLANT = float2x2(0.92388, 0.38268, -0.38268, 0.92388); // 22.5 degrees

float4 ps_dots_first(float4 at : SV_Position) : SV_Target // rgb: the dot's colour, a: how much ink
{
    float s, pitch = view.z;
    float2 mid = mul(floor(at.xy) + grid.xy + 0.5, SLANT) * pitch;
    float4 c = box(mid - pitch * 0.5, pitch, 3, 3, s);
    if (c.a < 0.3)
        return float4(0.42, 0.42, 0.46, s * 0.75);
    float dark = 1 - lum(c.rgb), strong = max(c.r, max(c.g, c.b)) - min(c.r, min(c.g, c.b));
    return float4(vivid(c.rgb, 1.5) * lerp(0.95, 0.72, dark), saturate(0.16 + 0.95 * max(dark, strong * 0.75)));
}

float4 ps_dots(float4 at : SV_Position) : SV_Target
{
    float pitch = view.z;
    float2 g = mul(SLANT, at.xy - at_.xy) / pitch, first = floor(g - 0.5);
    float3 o = float3(0.957, 0.941, 0.906);
    [unroll] for (uint k = 0; k < 4; k++) { // a dot is never wider than the four nearest places
        float2 q = first + float2(k & 1, k >> 1);
        float4 d = tFirst.Load(int3(q - grid.xy, 0));
        float cover = d.a > 0.02 ? saturate((sqrt(d.a) * 0.66 - distance(g, q + 0.5)) * pitch + 0.5) : 0;
        o = lerp(o, min(o, d.rgb), cover);
    }
    return float4(o, 1);
}

// ---- Letters ----

float4 ps_letters_first(float4 at : SV_Position) : SV_Target // rgb: the letter's colour, a: which one
{
    float s;
    float4 c = box(floor(at.xy) * view.zw, view.zw, 3, 4, s);
    if (c.a < 0.4)
        return float4(0.20, 0.24, 0.33, (s > 0.06 ? floor(1 + s * 5) : 0) / (LETTERS - 1));
    float l = lum(c.rgb);
    float3 tint = vivid(c.rgb, 1.35);
    tint = saturate(tint / max(max(tint.r, max(tint.g, tint.b)), 0.2) * lerp(0.55, 1, saturate(l * 1.3)));
    return float4(tint, floor(5 + pow(saturate(l * 1.1), 1.25) * (LETTERS - 6)) / (LETTERS - 1));
}

float4 ps_letters(float4 at : SV_Position) : SV_Target
{
    float2 p = at.xy - at_.xy, id = floor(p / view.zw);
    float4 c = tFirst.Load(int3(id, 0));
    float ink = tLetters.Load(int3(floor(c.a * (LETTERS - 1) + 0.5) * view.z + p.x - id.x * view.z, p.y - id.y * view.w, 0));
    return float4(lerp(float3(0.035, 0.039, 0.052), c.rgb, ink), 1);
}

// ---- Pixels ----

bool is_model(float2 id)
{
    float n = 0;
    [unroll] for (uint k = 0; k < 4; k++)
        n += seen((id + 0.25 + 0.5 * float2(k & 1, k >> 1)) * view.z).w > 0;
    return n >= 2;
}

float4 ps_pixels_first(float4 at : SV_Position) : SV_Target
{
    static const float ORDER[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};
    static const float2 BESIDE[4] = {float2(-1, 0), float2(1, 0), float2(0, -1), float2(0, 1)};
    float2 id = floor(at.xy);
    float size = view.z, dither = (ORDER[(uint(id.y) & 3) * 4 + (uint(id.x) & 3)] + 0.5) / 16 - 0.5, s;
    uint k;
    if (is_model(id)) {
        float3 c = box(id * size, size, 3, 3, s).rgb;
        float l = lum(c), far = seen((id + 0.5) * size).w, behind = 0;
        c = vivid(c * (max(floor(l * 7 + dither * 0.45 + 0.5) / 7, 0.07) / max(l, 0.02)), 1.3); // eight shades
        [unroll] for (k = 0; k < 4; k++) { // the edge of what stands in front of it
            float w = seen((id + BESIDE[k] + 0.5) * size).w;
            if (w > 0 && far - w > 0.10)
                behind = 1;
        }
        return float4(c * (behind > 0 ? 0.55 : 1), 1);
    }
    [loop] for (k = 0; k < 4; k++)
        if (is_model(id + BESIDE[k]))
            return float4(0.10, 0.09, 0.14, 1);
    s = floor((1 - stage((id + 0.5) * size).a) * 5 + dither * 0.9 + 0.5) / 5;
    return float4(float3(0.80, 0.78, 0.74) * (1 - s * 0.7), 1);
}

float4 ps_pixels(float4 at : SV_Position) : SV_Target
{
    return float4(tFirst.Load(int3((at.xy - at_.xy) / view.z, 0)).rgb, 1);
}

// ---- Pencil ----

float4 ps_pencil_first(float4 at : SV_Position) : SV_Target // r: grain, g: the paper's shade, ba: how the hand shakes
{
    float2 p = at.xy / at_.z;
    return float4(noise(p / 1.6) * 0.6 + noise(p / 3.7 + 40) * 0.4, noise(p / 2.2 + 9), noise(p / 38), noise(p / 38 + 70));
}

// Pencil strokes along one direction, 0 none .. 1 full. They bend with the surface (n).
float strokes(float2 p, float2 n, float2 d, float gap, float tone, float seed)
{
    float2 across = float2(-d.y, d.x);
    float u = dot(p, d), v = dot(p, across) + dot(n, across) * 26 + (noise(float2(u / 90, seed)) - 0.5) * 5;
    float row = floor(v / gap), off = abs(frac(v / gap) - 0.5) * gap;
    float press = noise(float2(u / 55 + hash(float2(row, seed)) * 40, row * 1.7 + seed)); // along each stroke
    float w = gap * 0.5 * saturate(tone) * lerp(0.75, 1.15, press);
    return saturate((w - off) * at_.z + 0.5) * smoothstep(0.02, 0.2, tone + (press - 0.5) * 0.5);
}

// 0 .. 1: an outline of the model, or a crease in it, is here.
float edge(float2 p, float w)
{
    float4 a = seen(p + w), b = seen(p - w), c = seen(p + float2(w, -w)), d = seen(p - float2(w, -w));
    if (max(max(a.w, b.w), max(c.w, d.w)) <= 0)
        return 0;
    if (min(min(a.w, b.w), min(c.w, d.w)) <= 0)
        return 1;
    return max(smoothstep(0.05, 0.12, abs(a.w - b.w) + abs(c.w - d.w)),
               smoothstep(0.35, 0.8, 2 - dot(a.xyz, b.xyz) - dot(c.xyz, d.xyz)));
}

float4 ps_pencil(float4 at : SV_Position) : SV_Target
{
    static const float GAP = 5.5;
    float2 px = at.xy - at_.xy, p = px / at_.z; // p: on a screen 1080 high
    float4 hand = tFirst.Load(int3(px, 0)), other = tFirst.Load(int3(view.xy - px, 0)); // the second line shakes its own way
    float4 on = seen(px), c = stage(px);
    float3 paper = float3(0.965, 0.953, 0.925) * (0.985 + 0.03 * (hand.g - 0.5)), o = paper;
    [branch] if (on.w > 0) {
        float d = 1 - lum(c.rgb), bare = 1 - strokes(p, on.xy, float2(0.6216, -0.7833), GAP, d * 1.25 + 0.12, 1);
        [branch] if (d > 0.42)
            bare *= 1 - 0.9 * strokes(p, on.xy, float2(0.9004, -0.4350), GAP, (d - 0.42) * 1.6, 2);
        [branch] if (d > 0.66)
            bare *= 1 - 0.9 * strokes(p, on.xy, float2(0.7317, 0.6816), GAP, (d - 0.66) * 2, 3);
        float rub = lerp(smoothstep(0.12, 0.42, hand.r), 1, saturate(d * 1.15) * 0.85);
        o = lerp(paper, vivid(c.rgb, 1.3) * lerp(0.85, 0.6, d), (0.22 + 0.78 * (1 - bare) * rub) * 0.95);
    } else if (c.a < 0.99) {
        float a = strokes(p, 0, float2(0.9928, -0.1197), GAP, (1 - c.a) * 1.7, 5);
        o = lerp(paper, float3(0.42, 0.42, 0.45), a * lerp(smoothstep(0.1, 0.45, hand.r), 1, 0.6) * 0.75);
    }
    float l = max(edge(px + (hand.ba - 0.5) * 3.5 * at_.z, 0.9 * at_.z), 0.55 * edge(px + (other.ab - 0.5) * 7 * at_.z, 0.6 * at_.z));
    l *= lerp(0.6, 1, other.b) * smoothstep(0, 0.3, hand.r);
    return float4(lerp(o, float3(0.16, 0.155, 0.17), l * 0.9), 1);
}
