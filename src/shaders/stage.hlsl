// The 3D stage (src_model.c): a model in a quiet, softly lit studio room.
// Everything is in the room's own units: the floor is y = 0, the model stands
// in the middle. Mirrors StageConsts and PartConsts in src_model.c.
cbuffer Stage : register(b1)
{
    row_major float4x4 view;   // room -> screen
    row_major float4x4 light;  // room -> shadow picture
    row_major float4x4 under;  // room -> contact picture (seen from below the floor)
    float4 place;              // the model's own units -> room: xyz moved, then w scaled
    row_major float3x4 turn;   // then turned around its middle, and put where that is in the room
    float4 eye;                // xyz; w: 1 if a look is drawn from this (looks.hlsl)
    float4 sun;                // xyz towards the lamp
    float4 soft;               // x: shadow blur, y: contact blur (in picture units), z: room radius, w: 1 if this is drawn many times a second
    // The light: src_model.c, kMood. rgb: colours; w: something of its own each.
    float4 beam;               // the lamp
    float4 low, high;          // what surfaces see of the room below and above; low.w: how dark a shadow is (1: none), high.w: the same close under the model
    float4 left, right, top;   // the windows and the ceiling; left.w, right.w: the pool of light: around it, in it; top.w: how much darker the room's top is
    float4 floor_, wall;       // floor_.w: how bright the room is
};
cbuffer Part : register(b2)
{
    float4 color;
    float4 glow;               // rgb; w: bumps' strength
    float4 surf;               // rough, metal, cutoff
    float4 has;                // textures: base, normal, orm, glow
    float4 kind;               // x: cut out, y: plain colour (unlit), z: see-through
};
Texture2D tBase : register(t1);
Texture2D tNormal : register(t2);
Texture2D tOrm : register(t3);
Texture2D tGlow : register(t4);
Texture2D<float> tShadow : register(t5);
Texture2D<float> tUnder : register(t6);
Texture2D<float> tContact : register(t7); // moving models: contact() worked out beforehand (ps_contact)
SamplerState sWrap : register(s1);
SamplerComparisonState sShadow : register(s2);
SamplerState sClamp : register(s3);

struct VsIn  { float3 pos : POSITION; float4 n : NORMAL; float2 uv : TEXCOORD; float4 color : COLOR; };
struct VsOut { float4 sv : SV_Position; float3 pos : POSITION; float3 n : NORMAL; float2 uv : TEXCOORD; float4 color : COLOR; };

float3 turned(float3 n) { return mul((float3x3)turn, n); }
float3 in_room(float3 p) { return mul(turn, float4((p + place.xyz) * place.w, 1)); }

VsOut vs_model(VsIn i)
{
    VsOut o;
    o.pos = in_room(i.pos);
    o.sv = mul(float4(o.pos, 1), view);
    o.n = turned(i.n.xyz);
    o.uv = i.uv;
    o.color = i.color;
    return o;
}

float4 vs_shadow(VsIn i) : SV_Position
{
    return mul(float4(in_room(i.pos), 1), light);
}

// A model that moves: each vertex hangs on up to four bones (model.h), three rows each.
Buffer<float4> tBones : register(t0);
struct Hang { uint4 bone : BLENDINDICES; float4 weight : BLENDWEIGHT; };

float3x4 bone_of(Hang h)
{
    float3x4 m = 0;
    [unroll] for (int k = 0; k < 4; k++) {
        uint at = h.bone[k] * 3;
        m += h.weight[k] * float3x4(tBones.Load(at), tBones.Load(at + 1), tBones.Load(at + 2));
    }
    return m;
}

VsOut vs_moving(VsIn i, Hang h)
{
    float3x4 m = bone_of(h);
    float3 x = float3(m[0].x, m[1].x, m[2].x), y = float3(m[0].y, m[1].y, m[2].y), z = float3(m[0].z, m[1].z, m[2].z);
    float3 n = cross(y, z) * i.n.x + cross(z, x) * i.n.y + cross(x, y) * i.n.z; // right for stretched bones too
    float size = dot(n, n);
    VsOut o;
    o.pos = in_room(mul(m, float4(i.pos, 1)));
    o.sv = mul(float4(o.pos, 1), view);
    o.n = turned(size > 0 ? n * rsqrt(size) * (dot(x, cross(y, z)) < 0 ? -1 : 1) : i.n.xyz);
    o.uv = i.uv;
    o.color = i.color;
    return o;
}

float4 vs_moving_shadow(VsIn i, Hang h) : SV_Position
{
    return mul(float4(in_room(mul(bone_of(h), float4(i.pos, 1))), 1), light);
}

static const float PI = 3.14159265;

// What a direction shows of the studio: a big soft window to the left, a slim
// cool one to the right, a wide soft ceiling, a warm floor. r: how rough the
// surface asking is (it sees everything blurred).
float3 studio(float3 d, float r)
{
    float3 c = lerp(low.rgb, high.rgb, smoothstep(-0.35 - r * 0.6, 0.35 + r * 0.6, d.y));
    float s = 0.05 + r * 0.85;
    c += left.rgb * smoothstep(0.86 - s, 0.92 + s * 0.35, dot(d, normalize(float3(-0.80, 0.50, 0.42)))) * (1 - 0.80 * r);
    c += right.rgb * smoothstep(0.93 - s, 0.97 + s * 0.35, dot(d, normalize(float3(0.88, 0.32, 0.22)))) * (1 - 0.75 * r);
    c += top.rgb * smoothstep(0.70 - s, 0.90 + s * 0.2, d.y) * (1 - 0.70 * r);
    return c;
}

float hash(float2 p) { return frac(sin(dot(p, float2(12.9898, 78.233))) * 43758.5453); }

// 48 looks at the shadow picture on a turned spiral: a soft edge.
float lamp(float3 p, float2 px, float blur)
{
    float4 q = mul(float4(p, 1), light);
    float2 uv = q.xy * float2(0.5, -0.5) + 0.5;
    float turn_by = hash(px) * 6.2831853, sum = 0;
    if (any(uv < 0) || any(uv > 1))
        return 1;
    if (soft.w > 0) { // most points are all in the light or all in the dark: 9 looks tell
        [loop] for (int k = 7; k < 48; k += 5) {
            float a = k * 2.39996323 + turn_by, r = sqrt((k + 0.5) / 48) * blur;
            sum += tShadow.SampleCmpLevelZero(sShadow, uv + float2(cos(a), sin(a)) * r, q.z - 0.002);
        }
        if (sum < 0.001 || sum > 8.999)
            return sum / 9;
    }
    [loop] for (uint i = 0; i < 48; i++) {
        if (soft.w > 0 && i >= 7 && i % 5 == 2) // one of the 9
            continue;
        float a = i * 2.39996323 + turn_by, r = sqrt((i + 0.5) / 48) * blur;
        sum += tShadow.SampleCmpLevelZero(sShadow, uv + float2(cos(a), sin(a)) * r, q.z - 0.002);
    }
    return sum / 48;
}

// How much of the light from above the model keeps from the floor at p.
float contact(float3 p, float2 px)
{
    float4 q = mul(float4(p, 1), under);
    float2 uv = q.xy * float2(0.5, -0.5) + 0.5;
    float turn_by = hash(px + 7) * 6.2831853, sum = 0;
    if (any(abs(uv - 0.5) > 0.5 + soft.y)) // nothing stands near
        return 0;
    [loop] for (int i = 0; i < 64; i++) {
        float a = i * 2.39996323 + turn_by, t = sqrt((i + 0.5) / 64);
        float h = tUnder.SampleLevel(sClamp, uv + float2(cos(a), sin(a)) * t * soft.y, 0); // height of what is above
        sum += exp(-h * 9) * (1 - t * t * 0.6);
    }
    return sum / 44.8;
}

// The same for a model that moves, worked out once a frame in a small picture
// and not for every point of the screen: it is one wide blur, so nothing is
// lost. First how close to the floor what is above is, 0 none .. 1 on it, kept
// the other way around, as the blurred one is (nothing is 1, as sClamp gives outside a picture).
static const float ABOVE_SIDE = 128, CONTACT_SIDE = 256; // as in src_model.c
float4 ps_above(float4 at : SV_Position) : SV_Target
{
    float2 uv = at.xy / ABOVE_SIDE;
    float sum = 0;
    [unroll] for (int i = 0; i < 4; i++)
        sum += exp(-tUnder.SampleLevel(sClamp, uv + (float2(i & 1, i >> 1) - 0.5) * 0.5 / ABOVE_SIDE, 0) * 9);
    return 1 - sum / 4;
}
// Then the blur; tUnder is ps_above's picture here. It reaches over the edge as far as the blur does.
float4 ps_contact(float4 at : SV_Position) : SV_Target
{
    float2 uv = (at.xy / CONTACT_SIDE - 0.5) * (1 + 2 * soft.y) + 0.5;
    float sum = 0;
    [loop] for (int i = 0; i < 64; i++) {
        float a = i * 2.39996323, t = sqrt((i + 0.5) / 64);
        sum += (1 - tUnder.SampleLevel(sClamp, uv + float2(cos(a), sin(a)) * t * soft.y, 0)) * (1 - t * t * 0.6);
    }
    return 1 - sum / 44.8;
}
float contact_there(float3 p)
{
    float2 uv = mul(float4(p, 1), under).xy * float2(0.5, -0.5) / (1 + 2 * soft.y) + 0.5;
    return 1 - tContact.SampleLevel(sClamp, uv, 0);
}

float3 screen(float3 c) // light -> screen colour
{
    c *= 0.66;
    c = saturate((c * (2.51 * c + 0.03)) / (c * (2.43 * c + 0.59) + 0.14));
    return pow(c, 1 / 2.2);
}

float4 ps_model(VsOut i, bool front : SV_IsFrontFace) : SV_Target
{
    float4 base = color * float4(i.color.rgb, i.color.a);
    float3 v = normalize(eye.xyz - i.pos), n = normalize(i.n);
    float3 orm = float3(1, surf.x, surf.y), light_out = glow.rgb;
    if (has.x > 0)
        base *= tBase.Sample(sWrap, i.uv);
    if (kind.x > 0)
        clip(base.a - surf.z);
    if (has.z > 0)
        orm *= tOrm.Sample(sWrap, i.uv).rgb;
    if (has.w > 0)
        light_out *= tGlow.Sample(sWrap, i.uv).rgb;
    float a = kind.z > 0 ? base.a : 1;
    if (kind.y > 0)
        return float4(pow(saturate(base.rgb + light_out), 1 / 2.2), a);
    if (!front)
        n = -n;
    if (has.y > 0) { // the bumps' own axes, from how the picture lies on the surface here
        float3 dx = ddx(i.pos), dy = ddy(i.pos);
        float2 ux = ddx(i.uv), uy = ddy(i.uv);
        float3 px = cross(dy, n), py = cross(n, dx);
        float3 t = px * ux.x + py * uy.x, b = px * ux.y + py * uy.y;
        float m = max(dot(t, t), dot(b, b));
        if (m > 0) {
            float2 xy = (tNormal.Sample(sWrap, i.uv).xy * 2 - 1.00392) * glow.w;
            float z = sqrt(saturate(1 - dot(xy, xy)));
            float s = rsqrt(m) * (dot(cross(dx, dy), n) < 0 ? -1 : 1);
            n = normalize(t * s * xy.x - b * s * xy.y + n * z); // the picture's y points up, uv's down
        }
    }

    float rough = clamp(orm.y, 0.045, 1), metal = saturate(orm.z);
    float3 l = sun.xyz, h = normalize(v + l);
    float nl = saturate(dot(n, l)), nv = saturate(dot(n, v)) + 1e-3, nh = saturate(dot(n, h)), vh = saturate(dot(v, h));
    float3 f0 = lerp(0.04, base.rgb, metal), diffuse = base.rgb * (1 - metal);
    float r2 = max(rough * rough, 0.01), a2 = r2 * r2, k = r2 * 0.5;
    float d = nh * nh * (a2 - 1) + 1;
    float3 shine = (f0 + (1 - f0) * pow(1 - vh, 5)) * (a2 / (PI * d * d) * 0.25 / ((nl * (1 - k) + k) * (nv * (1 - k) + k)));
    float lit = nl > 0 ? lamp(i.pos + n * 0.012, i.sv.xy, soft.x * 0.35) : 0;
    float3 c = (diffuse / PI + shine) * nl * lit * beam.rgb;
    // The room's light: Karis' fit for how much of it a surface throws back.
    float4 q = rough * float4(-1, -0.0275, -0.572, 0.022) + float4(1, 0.0425, 1.04, -0.04);
    float a4 = min(q.x * q.x, exp2(-9.28 * nv)) * q.x + q.y;
    float2 ab = float2(-1.04, 1.04) * a4 + q.zw;
    float near = lerp(0.55, 1, smoothstep(0, 0.5, i.pos.y + saturate(n.y + 0.2))); // less light close above the floor
    float3 back = studio(reflect(-v, n), rough) * (f0 * ab.x + ab.y) * orm.x * near;
    c += diffuse * studio(n, 1) * orm.x * near + back + light_out;
    if (kind.z > 0) // what glass throws back is seen in full
        a = saturate(a + dot(back + shine * nl * lit * beam.rgb, 0.333));
    return float4(screen(c), a);
}

// For the looks: the way the surface faces, and how far it is.
float4 ps_seen(VsOut i, bool front : SV_IsFrontFace) : SV_Target
{
    if (kind.x > 0)
        clip(color.a * i.color.a * (has.x > 0 ? tBase.Sample(sWrap, i.uv).a : 1) - surf.z);
    return float4(normalize(i.n) * (front ? 1 : -1), length(eye.xyz - i.pos));
}

// The floor runs up into the wall without an edge.
float4 ps_room(VsOut i) : SV_Target
{
    float r = length(i.pos.xz) / soft.z;
    float3 far = normalize(i.pos - eye.xyz);
    float3 c = lerp(floor_.rgb, wall.rgb, smoothstep(0.55, 1.0, r));
    c *= 1 - top.w * smoothstep(0.02, 0.42, far.y);                // darker towards the top
    c *= left.w + right.w * exp(-dot(i.pos.xz, i.pos.xz) * 0.10);       // a pool of light in the middle
    float shade = 1;
    if (i.pos.y < 0.01 && r < 0.75) {
        shade = lerp(low.w, 1, lamp(i.pos, i.sv.xy, soft.x));
        shade *= 1 - high.w * saturate(soft.w > 0 ? contact_there(i.pos) : contact(i.pos, i.sv.xy));
        c *= shade;
    }
    c = screen(c * floor_.w);
    return float4(c + (hash(i.sv.xy) - 0.5) / 255, eye.w > 0 ? shade : 1); // no visible steps in the soft slopes
}
