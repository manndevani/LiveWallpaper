// The light that goes from wall to wall in a room (rooms.hlsl), worked out by following many rays. bake.js puts
// rooms.h and rooms.hlsl before this and has livewall draw it, as if it were someone's own shader, over and over.
// One picture of 1920 x 1080 holds: the room as the eye sees it, 1536 x 864 (spread), what a model sees all around
// itself, 512 x 256 below it.

static uint seed;
float rnd()
{
    seed = seed * 747796405u + 2891336453u;
    uint w = ((seed >> ((seed >> 28) + 4u)) ^ seed) * 277803737u;
    return (((w >> 22) ^ w) & 0xffffffu) / 16777216.0;
}
float3 towards_sun()
{
    float a = rnd() * 6.2831853, r = sqrt(rnd()) * SOFT;
    float3 u = normalize(cross(SUN, float3(0, 1, 0.01))), v = cross(SUN, u);
    return normalize(SUN + u * cos(a) * r + v * sin(a) * r);
}
float3 any_way(float3 n) // more often the more it faces the same way
{
    float a = rnd() * 6.2831853, z = rnd() * 2 - 1, r = sqrt(1 - z * z);
    return normalize(n + float3(cos(a) * r, sin(a) * r, z) * 0.999);
}

// The light that comes to p from direction d.
float3 arrives(float3 p, float3 d)
{
    float3 sum = 0, left = 1;
    [loop] for (int b = 0; b < 5; b++) {
        float t, what, mirror, t2, w2;
        if (!meets(p, d, 40, t, what)) {
            sum += left * sky(d);
            break;
        }
        p += d * t;
        float3 g = faces(p), n = g, c = surface(p, what, n, mirror);
        p += g * 0.003;
        if (mirror > 0 && rnd() < mirror + (1 - mirror) * pow(1 - saturate(-dot(d, n)), 5)) {
            d = reflect(d, n);
            continue;
        }
        float3 l = towards_sun();
        if (dot(n, l) > 0 && dot(g, l) > 0) {
            float3 k = through(p, l);
            if (any(k > 0) && !meets(p, l, 14, t2, w2))
                sum += left * c * k * BEAM * dot(n, l);
        }
        left *= c;
        d = any_way(n);
    }
    return min(sum, 8);
}

void mainImage(out float4 o, in float2 fc)
{
    float2 at = float2(fc.x, 1080 - fc.y);
    seed = uint(at.x) * 1973u + uint(at.y) * 9277u + uint(iTime * 16 + 0.5) * 26699u;
    seed = seed * 747796405u + 12345u;
    rnd(); rnd();
    float3 f = normalize(AT - EYE), r = normalize(cross(f, float3(0, 1, 0))), u = cross(r, f), sum = 0;
    o = float4(0, 0, 0, 1);
    if (at.y < 864 && at.x < 1536) {
        float2 q = unspread((floor(at / 2) + 0.5) / float2(768, 432)); // four of its points are one of the picture's
        float3 d = normalize(f * ZOOM + r * q.x + u * q.y);
        float t, what;
        if (!meets(EYE, d, 60, t, what))
            return;
        float3 p = EYE + d * t, n = faces(p);
#ifdef SHAPES
        o.rgb = SHAPES == 1 ? n * 0.5 + 0.5 : float3(floor(t / 60 * 255) / 255, frac(t / 60 * 255), 1);
        return;
#endif
        p += n * 0.003;
        [loop] for (int s = 0; s < RAYS; s++)
            sum += arrives(p, any_way(n));
    } else if (at.y >= 864 && at.x < 512) {
#ifdef SHAPES
        return;
#endif
        [loop] for (int s = 0; s < RAYS; s++)
            sum += arrives(BASE + float3(0, 1, 0), from_around((float2(at.x, at.y - 864) + float2(rnd(), rnd()) - 0.5) / float2(512, 216)));
    }
    o.rgb = sqrt(saturate(sum / RAYS / 4));
}
