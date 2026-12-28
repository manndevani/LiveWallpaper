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
    // Glass (ps_glass)
    float4 pane;               // x: a number of its own for each of the pictures a still one is made of (0: one that moves), y: the side of tPane, z: how much higher a screen's whole view is than what is drawn of it, w: how dark its shadow is; 0: there is no glass
    float4 lens;               // xy: the view's size, zw: a depth picture's number -> how far away (away)
    // Another room than the studio (rooms.hlsl)
    float4 ray, ray_x, ray_y;  // a pixel -> the way the eye looks through it; ray.w: 1 if there is one
    float4 sunny_x, sunny_y;   // a place -> tSunny
    float4 around_;            // x: how soft shadows are, for each unit they fall; y: the wall behind; z: how high water is (-99: none), w: 1 if there is a tCover
};
cbuffer Part : register(b2)
{
    float4 color;
    float4 glow;               // rgb; w: bumps' strength
    float4 surf;               // rough, metal, cutoff
    float4 has;                // textures: base, normal, orm, glow
    float4 kind;               // x: cut out, y: plain colour (unlit), z: see-through, w: glass seen behind other glass
    float4 glass;              // x: how much goes through, y: how much it bends, z: how differently for red and blue, w: 1: has tClear
    float4 stain;              // rgb: what is left of white light on its way, w: 1 / how far that is
    float4 inside;             // x: 1 if it has an inside, y: how thick it is if not, z: how far light goes in it at most, w: 1 if the model has more than glass
};
Texture2D tBase : register(t1);
Texture2D tNormal : register(t2);
Texture2D tOrm : register(t3);
Texture2D tGlow : register(t4);
Texture2D<float> tShadow : register(t5);
Texture2D<float> tUnder : register(t6);
Texture2D<float> tContact : register(t7); // moving models: contact() worked out beforehand (ps_contact)
Texture2D tClear : register(t8);
Texture2D tBehind : register(t9);        // the view without the glass, and smaller and smaller copies of it
Texture2D<float> tSolid : register(t10); // depths in the view: of everything but glass (1: only the room),
Texture2D<float> tFront : register(t11); // of the glass's near side,
Texture2D<float> tBack : register(t12);  // and of where the light first comes out of it again,
Texture2D tBackN : register(t13);        // with the way the glass faces there
Texture2D tPane : register(t14);         // how the lamp's light on the floor is after the glass (ps_pane)
Texture2D tTint : register(t15);         // and the lamp's picture of the glass: the light's colour after it, a: 0 where there is glass
Texture2D<float> tFall : register(t17);  // moving models: how much of the lamp's light the floor has (ps_fall)
// The room: roots of light / 2, without the sun's and the sun's; and how far away it is.
Texture2D tRest : register(t18);
Texture2D tSunlit : register(t19);
Texture2D<float> tFar : register(t20);
Texture2D tAround : register(t21);        // what a model sees all around itself,
Texture2DArray tBlurred : register(t22);  // and more and more blurred
Texture2D tSunny : register(t23);         // how much of the sun's light comes to the model
Texture2D tMirror : register(t24);        // the model upside down, for water; its left is right
Texture2D<float> tSolidFar : register(t16); // the far side of what tSolid shows (1: none)
Texture2D tCover : register(t25);         // what is see-through, as the lamp sees it: rgb: how much light it stops, a: 1 - how far away it is; 0: nothing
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
// Lists of numbers. OpenGL ES 3.0 has no such thing: there they are pictures, LIST_WIDE numbers wide (tools/stage/glsl.js).
#ifdef LW_GLES
#define LIST(type) Texture2D<type>
#define LIST_WIDE 1024
#define ITEM(list, i) list.Load(int3((i) % LIST_WIDE, (i) / LIST_WIDE, 0))
#else
#define LIST(type) Buffer<type>
#define ITEM(list, i) list.Load(i)
#endif
LIST(float4) tBones : register(t0);
struct Hang { uint4 bone : BLENDINDICES; float4 weight : BLENDWEIGHT; };

float3x4 bone_of(Hang h)
{
    float3x4 m = 0;
    [unroll] for (int k = 0; k < 4; k++) {
        uint at = h.bone[k] * 3;
        m += h.weight[k] * float3x4(ITEM(tBones, at), ITEM(tBones, at + 1), ITEM(tBones, at + 2));
    }
    return m;
}

// A part that changes its shape: what each shape adds to a corner (model.h, ModelDelta), and those there are now.
cbuffer Shape : register(b3)
{
    uint shape_corner;         // the part's first corner
    uint shape_step;           // how many shapes it has
    uint shape_at;             // its first in tDeltas
    uint shape_first, shape_count; // in tUses; none: it keeps its own
};
LIST(uint4) tDeltas : register(t1);
LIST(float2) tUses : register(t2);

void take_shape(uint corner, inout float3 pos, inout float3 n)
{
    [loop] for (uint k = 0; k < shape_count; k++) {
        float2 use = ITEM(tUses, shape_first + k);
        uint4 d = ITEM(tDeltas, shape_at + (corner - shape_corner) * shape_step + (uint)use.x);
        pos += asfloat(d.xyz) * use.y;
        n += (float3(d.w & 1023, d.w >> 10 & 1023, d.w >> 20 & 1023) - 511) / 255.5 * use.y;
    }
}

VsOut vs_moving(VsIn i, Hang h, uint corner : SV_VertexID)
{
    take_shape(corner, i.pos, i.n.xyz);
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

float4 vs_moving_shadow(VsIn i, Hang h, uint corner : SV_VertexID) : SV_Position
{
    take_shape(corner, i.pos, i.n.xyz);
    return mul(float4(in_room(mul(bone_of(h), float4(i.pos, 1))), 1), light);
}

static const float PI = 3.14159265;

// The same of another room, from the pictures worked out beforehand (bake.js): 0, then this rough, the last all of a side.
float3 seen_around(float3 d, float r)
{
    float2 uv = float2(atan2(d.x, -d.z) / 6.2831853 + 0.5, acos(clamp(d.y, -1, 1)) / PI);
    float at = r < 0.25 ? r * 4 : r < 0.4 ? 1 + (r - 0.25) / 0.15 : min(2 + (r - 0.4) * 5, 5);
    float2 low_ = float2(uv.x, clamp(uv.y, 0.5 / 32, 1 - 0.5 / 32));
    float3 a, b = tBlurred.SampleLevel(sWrap, float3(low_, max(ceil(at) - 1, 0)), 0).rgb;
    [branch] if (at < 1)
        a = tAround.SampleLevel(sWrap, float2(uv.x, clamp(uv.y, 0.5 / 128, 1 - 0.5 / 128)), 0).rgb;
    else
        a = tBlurred.SampleLevel(sWrap, float3(low_, floor(at) - 1), 0).rgb;
    a = lerp(a, b, frac(at));
    return a * a * 4;
}
float3 sunny(float3 p) // what of the sun's light comes through the window to here
{
    return ray.w > 0 ? tSunny.SampleLevel(sClamp, float2(dot(p, sunny_x.xyz) + sunny_x.w, dot(p, sunny_y.xyz) + sunny_y.w), 0).rgb : 1;
}

// What a direction shows of the studio: a big soft window to the left, a slim
// cool one to the right, a wide soft ceiling, a warm floor. r: how rough the
// surface asking is (it sees everything blurred).
float3 studio(float3 d, float r)
{
    [branch] if (ray.w > 0)
        return seen_around(d, r);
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

// The lamp's soft shadow on the floor, for a model that moves, in the same way: the floor is behind all of the model,
// so what is dark in the lamp's picture is dark on it. First how much of it is lit, small; then that blurred, over
// as wide a circle as lamp() looks at.
static const float DARK_SIDE = 256, FALL_SIDE = 256; // as in src_model.c
float4 ps_dark(float4 at : SV_Position) : SV_Target
{
    float sum = 0;
    [unroll] for (int i = 0; i < 16; i++)
        sum += tShadow.SampleCmpLevelZero(sShadow, (at.xy + (float2(i & 3, i >> 2) - 1.5) / 4) / DARK_SIDE, 0.99999);
    return sum / 16;
}
// tUnder is ps_dark's picture here.
float4 ps_fall(float4 at : SV_Position) : SV_Target
{
    float2 uv = at.xy / FALL_SIDE;
    float sum = 0;
    [loop] for (int i = 0; i < 32; i++) {
        float a = i * 2.39996323, r = sqrt((i + 0.5) / 32) * soft.x;
        sum += tUnder.SampleLevel(sClamp, uv + float2(cos(a), sin(a)) * r, 0);
    }
    return sum / 32;
}
float lamp_there(float3 p)
{
    return tFall.SampleLevel(sClamp, mul(float4(p, 1), light).xy * float2(0.5, -0.5) + 0.5, 0);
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

float3 light_of(float3 c) // screen() the other way around
{
    c = pow(saturate(c), 2.2);
    float3 a = 2.51 - 2.43 * c, b = 0.03 - 0.59 * c;
    return (sqrt(b * b + 0.56 * a * c) - b) / (2 * a) / 0.66;
}

// The way the surface faces with its bumps: their own axes come from how the picture lies on it here.
float3 bumped(VsOut i, float3 n)
{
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
    return n;
}

float4 shaded(VsOut i, bool front)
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
    if (has.y > 0)
        n = bumped(i, n);

    float rough = clamp(orm.y, 0.045, 1), metal = saturate(orm.z);
    float3 l = sun.xyz, h = normalize(v + l);
    float nl = saturate(dot(n, l)), nv = saturate(dot(n, v)) + 1e-3, nh = saturate(dot(n, h)), vh = saturate(dot(v, h));
    float3 f0 = lerp(0.04, base.rgb, metal), diffuse = base.rgb * (1 - metal);
    float r2 = max(rough * rough, 0.01), a2 = r2 * r2, k = r2 * 0.5;
    float d = nh * nh * (a2 - 1) + 1;
    float3 shine = (f0 + (1 - f0) * pow(1 - vh, 5)) * (a2 / (PI * d * d) * 0.25 / ((nl * (1 - k) + k) * (nv * (1 - k) + k)));
    float3 lit = 0;
    [branch] if (nl > 0) // not a ? b : c, which works out both
        lit = lamp(i.pos + n * 0.012, i.sv.xy, soft.x * 0.35) * sunny(i.pos);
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
float4 ps_model(VsOut i, bool front : SV_IsFrontFace) : SV_Target { return shaded(i, front); }

// For the looks: the way the surface faces, and how far it is.
float4 ps_seen(VsOut i, bool front : SV_IsFrontFace) : SV_Target
{
    if (kind.x > 0)
        clip(color.a * i.color.a * (has.x > 0 ? tBase.Sample(sWrap, i.uv).a : 1) - surf.z);
    return float4(normalize(i.n) * (front ? 1 : -1), length(eye.xyz - i.pos));
}

// Something see-through as the light sees it: it stops as much of the light as it is solid, a point here and there.
// Every look at the shadow picture takes in many points, so none of them shows.
float solid_of(VsOut i) { return saturate(color.a * i.color.a * (has.x > 0 ? tBase.Sample(sWrap, i.uv).a : 1)); }
void ps_veil(VsOut i)
{
    clip(solid_of(i) - 0.004 - 0.992 * frac(52.9829189 * frac(dot(floor(i.sv.xy), float2(0.06711056, 0.00583715)))));
}
// For shadows so sharp that points would show: tCover.
float4 ps_cover(VsOut i) : SV_Target { return float4(solid_of(i).xxx, 1 - i.sv.z); }

// The room at p, without shadows. The floor runs up into the wall without an edge.
float3 room_at(float3 p, float3 far)
{
    float3 c = lerp(floor_.rgb, wall.rgb, smoothstep(0.55, 1.0, length(p.xz) / soft.z));
    c *= 1 - top.w * smoothstep(0.02, 0.42, far.y);                // darker towards the top
    c *= left.w + right.w * exp(-dot(p.xz, p.xz) * 0.10);               // a pool of light in the middle
    return c;
}

// How the glass colours the light that reaches the floor: a soft, light shadow, and in the middle of it the light
// that the glass has gathered. Worked out once a frame in a small picture, as the contact shadow is, from the
// lamp's picture of the glass (tTint). It reaches over that one's edge.
static const float PANE_ROOM = 1.5;
float4 ps_pane(float4 at : SV_Position) : SV_Target
{
    float2 uv = (at.xy / pane.y - 0.5) * PANE_ROOM + 0.5;
    float dark = 0, core = 0;
    float3 tint = 0;
    [loop] for (int i = 0; i < 48; i++) {
        float a = i * 2.39996323, r = sqrt((i + 0.5) / 48) * soft.x;
        float2 to = float2(cos(a), sin(a)) * r;
        float4 one = tTint.SampleLevel(sClamp, uv + to, 0);
        dark += 1 - one.a;
        tint += one.rgb;
        core += 1 - tTint.SampleLevel(sClamp, uv + to * 5, 3).a; // a smaller copy: so wide a blur would show its steps
    }
    core = smoothstep(0.55, 1.0, core / 48);
    return float4(1 - dark / 48 * pane.w * (1 - tint / 48 * (0.45 + 1.1 * core)), 1);
}
float3 through_glass(float3 p)
{
    float2 uv = (mul(float4(p, 1), light).xy * float2(0.5, -0.5)) / PANE_ROOM + 0.5;
    return any(abs(uv - 0.5) > 0.498) ? 1 : tPane.SampleLevel(sClamp, uv, 0).rgb;
}

// How much of the light reaches the floor at p.
float3 floor_shade(float3 p, float lit, float close)
{
    float3 shade = lerp(low.w, 1, lit) * (1 - high.w * saturate(close));
    [branch] if (pane.w > 0)
        shade *= through_glass(p);
    return shade;
}
float3 on_floor(float3 p, float2 px)
{
    float lit, close;
    [branch] if (soft.w > 0) { // not a ? b : c, which works out both
        lit = lamp_there(p);
        close = contact_there(p);
    } else {
        lit = lamp(p, px, soft.x);
        close = contact(p, px);
    }
    return floor_shade(p, lit, close);
}

float4 ps_room(VsOut i) : SV_Target
{
    float r = length(i.pos.xz) / soft.z;
    float3 far = normalize(i.pos - eye.xyz);
    float3 c = room_at(i.pos, far);
    float shade = 1;
    if (i.pos.y < 0.01 && r < 0.75) {
        float3 light_there = on_floor(i.pos, i.sv.xy);
        c *= light_there;
        shade = pane.w > 0 ? dot(light_there, 1 / 3.0) : light_there.x;
    }
    c = screen(c * floor_.w);
    return float4(c + (hash(i.sv.xy) - 0.5) / 255, eye.w > 0 ? shade : 1); // no visible steps in the soft slopes
}

// ---- another room ----

// How much of the sun's light the model lets through to p: a shadow is the softer the farther it falls.
float sun_there(float3 p, float2 px)
{
    float4 q = mul(float4(p, 1), light);
    float2 uv = q.xy * float2(0.5, -0.5) + 0.5;
    float deep = 1 / length(float3(light._13, light._23, light._33)), turn_by = hash(px + 3) * 6.2831853, sum = 0, n = 0;
    if (any(uv < 0) || any(uv > 1) || q.z < 0)
        return 1;
    float reach = around_.x * max(q.z * deep, 0.1) + 0.001; // as if it stood at the very front
    [loop] for (int i = 0; i < 16; i++) {
        float a = i * 2.39996323 + turn_by, r = sqrt((i + 0.5) / 16) * reach;
        float h = tShadow.SampleLevel(sClamp, uv + float2(cos(a), sin(a)) * r, 0);
        if (h < min(q.z, 0.9999) - 0.002) {
            sum += h;
            n++;
        }
    }
    if (n == 0 || n == 16) // all in the light or all in the dark, in a circle wider than the soft edge
        return n == 0;
    float edge = around_.x * max((q.z - sum / n) * deep, 0.03), lit = 0;
    [loop] for (int k = 0; k < 40; k++) {
        float a = k * 2.39996323 + turn_by, r = sqrt((k + 0.5) / 40) * edge;
        lit += tShadow.SampleCmpLevelZero(sShadow, uv + float2(cos(a), sin(a)) * r, min(q.z, 0.9999) - 0.002);
    }
    return lit / 40;
}

float4 cover_at(float2 uv) { return tCover.SampleLevel(sClamp, clamp(uv, 0.002, 0.998), 0); } // beyond its edges sClamp has white
// The same for what is see-through: how much of the light it lets by. All of the room is behind it.
float covered(float3 p, float2 px)
{
    float4 q = mul(float4(p, 1), light);
    float2 uv = q.xy * float2(0.5, -0.5) + 0.5;
    float deep = 1 / length(float3(light._13, light._23, light._33)), turn_by = hash(px + 5) * 6.2831853, near = 0, sum = 0;
    if (any(uv < 0) || any(uv > 1) || q.z < 0)
        return 1;
    float reach = around_.x * max(q.z * deep, 0.1) + 0.001;
    [loop] for (int i = 0; i < 16; i++) {
        float a = i * 2.39996323, r = sqrt((i + 0.5) / 16) * reach;
        near = max(near, cover_at(uv + float2(cos(a), sin(a)) * r).a);
    }
    if (near <= 0)
        return 1;
    float edge = around_.x * max((q.z - 1 + near) * deep, 0.03);
    [loop] for (int k = 0; k < 24; k++) {
        float a = k * 2.39996323 + turn_by, r = sqrt((k + 0.5) / 24) * edge;
        sum += cover_at(uv + float2(cos(a), sin(a)) * r).r;
    }
    return 1 - sum / 24;
}

// The room, from its three pictures (room.c), and what the model does to its light.
struct Place { float4 c : SV_Target; float z : SV_Depth; };
Place ps_place(float4 at : SV_Position)
{
    Place o;
    int3 px = int3(at.xy, 0);
    float3 d = normalize(ray.xyz + at.x * ray_x.xyz + at.y * ray_y.xyz), p = eye.xyz + d * tFar.Load(px);
    float3 c = tRest.Load(px).rgb, s = tSunlit.Load(px).rgb;
    c *= c * 4;
    s *= s * 4;
    float level = saturate(1 - abs(p.y) * 6);
    [branch] if (level > 0) // close under it
        c *= 1 - 0.85 * level * saturate(soft.w > 0 ? contact_there(p) : contact(p, at.xy));
    [branch] if (any(s > 0)) {
        s *= sun_there(p, at.xy);
        [branch] if (around_.w > 0)
            s *= covered(p, at.xy);
        if (pane.w > 0 && dot(p - float3(0, 0.5, 0), sun.xyz) < 0.5)
            s *= through_glass(p);
    }
    c += s;
    [branch] if (abs(p.y - around_.z) < 0.004) { // water: the ripples are those of rooms.hlsl
        float r = length(p.xz), w = sin(r * 16) * 0.012 * exp(-r * 0.45) * smoothstep(0.75, 1.1, r);
        float2 q = float2(1 - at.x / lens.x, at.y / lens.y) + float2(-p.x, p.z) / max(r, 0.01) * w * 0.34 * pane.z * float2(lens.y / lens.x, 1);
        float4 m = tMirror.SampleLevel(sClamp, clamp(q, 0.5 / lens.xy, 1 - 0.5 / lens.xy), 0); // beyond its edges sClamp has white
        c = lerp(c, light_of(m.rgb / max(m.a, 0.004)) * 0.4, m.a * 0.85);
    }
    float4 q = mul(float4(p, 1), view);
    o.c = float4(screen(c) + (hash(at.xy) - 0.5) / 255, 1);
    o.z = min(q.z / q.w, 0.99999);
    return o;
}

// The sum of a room's many pictures -> what is kept of it: roots, finer than the screen shows.
Texture2D tSum : register(t1);
Texture2D tSumSun : register(t2);
cbuffer Sum : register(b3) { float4 sum_before[6], sum_; } // rooms.hlsl's step_; x: 1 / how much of it is there
struct Settled { float4 rest : SV_Target0, sun : SV_Target1; };
Settled ps_settle(float4 at : SV_Position)
{
    Settled o;
    int3 px = int3(at.xy, 0);
    float fine = (hash(at.xy) - 0.5) / 1023;
    o.rest = float4(sqrt(tSum.Load(px).rgb * sum_.x) / 2 + fine, 1);
    float3 s = sqrt(tSumSun.Load(px).rgb * sum_.x) / 2;
    o.sun = float4(s > 0 ? s + fine : 0, 1);
    return o;
}

// ---- glass ----
// The view is drawn without the glass first (tBehind). Then, for each point of the glass's near side, a ray of
// light is followed: it bends going in, crosses the glass as far as it is thick there, bends again going out,
// and goes on until it meets something of the model or the room. What the view shows there is what is seen;
// what lies outside the view is worked out. Red, green and blue bend a little differently: coloured edges.

float3 on_screen(float3 p) // x, y: 0..1 in the view; z: how far away
{
    float4 q = mul(float4(p, 1), view);
    return float3(q.xy / q.w * float2(0.5, -0.5) + 0.5, q.w);
}
float away(float depth) { return lens.z / (1 - depth * lens.w); } // a depth picture's number -> as on_screen's z

// Where a ray from p meets the room: its floor, the curve, or the wall (make_room in src_model.c).
float3 room_met(float3 p, float3 d)
{
    static const float FLAT = 5, CURVE = 4;
    if (ray.w > 0) { // another room: about where its ground and its wall are
        float down = d.y < -0.001 ? -p.y / d.y : 30, back = d.z < -0.001 ? (-around_.y - p.z) / d.z : 30;
        return p + d * clamp(min(down, back), 0, 30);
    }
    [loop] for (int k = 0; k < 24; k++) {
        float r = length(p.xz), s = p.y < CURVE ? (r < FLAT ? p.y : CURVE - length(float2(r - FLAT, CURVE - p.y))) : soft.z - r;
        if (s < 0.002)
            break;
        p += d * s;
    }
    return p;
}

// Whether a point of the view, z away, is inside one of the model's other parts, or the ray came through it on the
// way there from `before` away. What has no far side is a sheet.
bool in_solid(float3 q, float before)
{
    int3 at = int3(q.xy * lens.xy, 0);
    float near = away(tSolid.Load(at)), depth = tSolidFar.Load(at), far = depth < 1 ? away(depth) : near;
    return q.z > near && (q.z < far + 0.03 || before < near);
}

// The first of the model's other parts on a ray's way: xy its place in the view, z 1 if there is one, w how far.
// It goes a pixel at a time, so that it steps over nothing that can be seen, but not forever.
float4 march(float3 p, float3 d, float far, float late)
{
    float2 way = (on_screen(p + d * far).xy - on_screen(p).xy) * lens.xy;
    int steps = clamp(int(length(way)) + 1, 8, 128);
    float stride = far / steps, before = on_screen(p).z;
    float4 met = 0;
    [loop] for (int k = 0; k < steps && met.z == 0; k++) {
        float3 q = on_screen(p + d * stride * (k + late));
        if (any(q.xy < 0) || any(q.xy >= 1) || q.z < lens.z)
            break;
        if (in_solid(q, before)) {
            float hi = stride * (k + late), lo = max(hi - stride, 0);
            [loop] for (int j = 0; j < 7; j++) { // where exactly
                float m = (lo + hi) * 0.5;
                if (in_solid(on_screen(p + d * m), before))
                    hi = m;
                else
                    lo = m;
            }
            met = float4(on_screen(p + d * hi).xy, 1, hi);
        }
        before = q.z;
    }
    return met;
}

// What a ray that left the glass at p sees: its place in the view, and 1 if the view shows it.
// blurred: what is beside that place is seen with it anyway. goes: how far.
float4 seen_from(float3 p, float3 d, bool solids, bool blurred, float late, out float goes)
{
    float3 at = room_met(p, d), s = on_screen(at);
    float4 met = 0;
    if (solids) // the model's other parts may be in the way
        met = march(p, d, min(length(at - p), 3.5), late);
    bool shown = s.z > lens.z && all(s.xy > 0.001) && all(s.xy < 0.999);
    if (shown && solids && !blurred && met.z == 0) { // not hidden by the model, nor right beside it
        int3 px = int3(s.xy * lens.xy, 0);
        shown = min(tSolid.Load(px), min(min(tSolid.Load(px + int3(2, 0, 0)), tSolid.Load(px - int3(2, 0, 0))),
                                         min(tSolid.Load(px + int3(0, 2, 0)), tSolid.Load(px - int3(0, 2, 0))))) >= 1;
    }
    goes = met.z > 0 ? met.w : length(at - p);
    return met.z > 0 ? float4(met.xyz, 0) : float4(shown ? s.xy : 0, shown, 1);
}

// The room in a direction the view doesn't show.
float3 room_unseen(float3 at, float2 px)
{
    [branch] if (ray.w > 0)
        return seen_around(normalize(at - float3(0, 1, 0)), 0);
    float3 c = room_at(at, normalize(at - eye.xyz)) * floor_.w;
    if (at.y < 0.01 && length(at.xz) < soft.z * 0.75)
#ifdef LW_GLES // OpenGL ES promises only 16 pictures: without the two that are there to save time (tFall, tContact)
        c *= floor_shade(at, lamp(at, px, soft.x), contact(at, px));
#else
        c *= on_floor(at, px);
#endif
    return c;
}
float3 behind(float2 uv, float lod) // tBehind, never beyond its edge
{
    float2 edge = exp2(ceil(lod)) * 0.5 / lens.xy;
    return tBehind.SampleLevel(sClamp, clamp(uv, edge, 1 - edge), lod).rgb;
}
float3 windows(float3 d, float rough) // of the room, which its walls don't show
{
    if (ray.w > 0) // seen_around has them
        return 0;
    return max(studio(d, rough) - lerp(low.rgb, high.rgb, smoothstep(-0.35 - rough * 0.6, 0.35 + rough * 0.6, d.y)), 0);
}

float3 bend(float3 d, float3 n, float by) // all of it thrown back, if it can't get out
{
    float3 o = refract(d, n, by);
    return dot(o, o) > 0 ? o : reflect(d, n);
}

float4 ps_glass(VsOut i, bool front : SV_IsFrontFace) : SV_Target
{
    float3 v = normalize(eye.xyz - i.pos), n = normalize(i.n);
    float4 base = color * i.color;
    float3 orm = float3(1, surf.x, surf.y), light_out = glow.rgb;
    float clear = glass.x;
    if (has.x > 0)
        base *= tBase.Sample(sWrap, i.uv);
    if (has.z > 0)
        orm *= tOrm.Sample(sWrap, i.uv).rgb;
    if (has.w > 0)
        light_out *= tGlow.Sample(sWrap, i.uv).rgb;
    if (glass.w > 0)
        clear *= tClear.Sample(sWrap, i.uv).r;
    if (!front)
        n = -n;
    if (has.y > 0)
        n = bumped(i, n);
    n = normalize(n + v * max(0.02 - dot(n, v), 0)); // at its very edge a smoothed surface seems to face away
    float rough = clamp(orm.y, 0.045, 1), metal = saturate(orm.z);
    clear *= 1 - metal;

    // The way through, for green; red and blue take the same way out of the glass, bent a little differently.
    float gone = 0, spread = (glass.y - 1) * 0.025 * glass.z;
    float3 by = max(glass.y + float3(-spread, 0, spread), 1), n2 = -n, out_at = i.pos, in_d = refract(-v, n, 1 / by.y);
    float late = pane.x > 0 ? hash(i.sv.xy + pane.x * 17) * 0.98 + 0.02 : 1; // between steps, elsewhere in each picture: no steps show
    if (inside.x > 0) {
        float near = 0, far = 0, stride = inside.z / (pane.x > 0 ? 24 : 12);
        bool ends = false;
        [loop] for (int k = 0; k < 24 && !ends; k++) {
            far = near + stride * (k == 0 ? late : 1);
            float3 q = on_screen(i.pos + in_d * far);
            float there = tBack.Load(int3(q.xy * lens.xy, 0));
            if (there >= 1 || q.z > away(there))
                ends = true;
            else
                near = far;
        }
        [loop] for (int j = 0; j < 9; j++) {
            float m = (near + far) * 0.5;
            float3 q = on_screen(i.pos + in_d * m);
            float there = tBack.Load(int3(q.xy * lens.xy, 0));
            if (there >= 1 || q.z > away(there))
                far = m;
            else
                near = m;
        }
        gone = near;
        out_at = i.pos + in_d * near;
        float3 nb = tBackN.Load(int3(on_screen(out_at).xy * lens.xy, 0)).xyz;
        n2 = dot(nb, nb) > 0.25 ? normalize(nb) : in_d; // into the glass
        if (dot(n2, in_d) > 0)
            n2 = -n2;
    } else if (inside.y > 0) { // no inside to see: as thick as the file says, its back as its front
        gone = inside.y;
        out_at = i.pos + in_d * gone;
        n2 = n;
    }
    bool solids = inside.w > 0;
    float frost = rough > 0.06 ? rough * rough * 0.55 : 0; // rough glass blurs what is behind it, more the farther it is
    float4 within = 0; // something in the glass itself
    if (solids && inside.x > 0) {
        within = march(i.pos, in_d, gone, late);
        if (within.z > 0)
            gone = within.w;
    }
    float3 c = 0;
    float4 s[3];
    float3 d[3];
    float3 goes = 0;
    [loop] for (int g = 0; g < 3; g++)
        d[g] = gone > 0 ? bend(refract(-v, n, 1 / by[g]), n2, by[g]) : -v;
    bool hazy = frost > 0 && dot(d[1], -v) > 0.9; // nearly straight through: what it sees beside a part blurs into it
    if (within.z > 0)
        s[0] = s[1] = s[2] = float4(within.xyz, 0);
    else if (gone <= 0) // so thin that nothing is bent
        s[0] = s[1] = s[2] = float4(i.sv.xy / lens.xy, 1, 0);
    else {
        s[1] = seen_from(out_at, d[1], solids, hazy, late, goes.y);
        if (pane.x > 0) {
            s[0] = seen_from(out_at, d[0], solids, hazy, late, goes.x);
            s[2] = seen_from(out_at, d[2], solids, hazy, late, goes.z);
        } else { // many times a second: red and blue meet the same thing, just beside
            goes = goes.y;
            [loop] for (int h = 0; h < 3; h += 2) {
                float3 beside = on_screen(out_at + d[h] * goes.y);
                bool there = s[1].z > 0 && beside.z > lens.z && all(beside.xy > 0.001) && all(beside.xy < 0.999) &&
                             (s[1].w == 0 || !solids || hazy || tSolid.Load(int3(beside.xy * lens.xy, 0)) >= 1);
                s[h] = float4(there ? beside.xy : s[1].xy, s[1].zw);
            }
        }
    }
    // Shrunk together, it is taken from a smaller copy, or it would glitter.
    float2 ux = ddx(s[1].xy) * lens.xy, uy = ddy(s[1].xy) * lens.xy;
    float lod = clamp(0.5 * log2(max(min(dot(ux, ux), dot(uy, uy)), 1e-6)), 0, solids ? 1 : 3);
    [loop] for (int e = 0; e < 3; e++) {
        float3 got;
        if (s[e].z > 0) {
            if (frost > 0) {
                float reach = frost * 0.5 * pane.z, turn_by = hash(i.sv.xy) * 6.2831853;
                got = 0;
                [loop] for (int m = 0; m < 16; m++) {
                    float a = m * 2.39996323 + turn_by, r = sqrt((m + 0.5) / 16) * reach;
                    got += behind(s[e].xy + float2(cos(a) * lens.y / lens.x, sin(a)) * r, max(log2(reach * lens.y * 0.35), 0));
                }
                got /= 16;
            } else
                got = behind(s[e].xy, lod);
            got = light_of(got);
        } else
            got = room_unseen(out_at + d[e] * goes[e], i.sv.xy);
        if (s[e].w > 0)
            got += windows(d[e], rough);
        c += got * float3(e == 0, e == 1, e == 2);
    }
    c *= base.rgb;
    if (stain.w > 0)
        c *= pow(max(stain.rgb, 1e-4), gone * stain.w);

    // What it throws back, as in shaded().
    float3 l = sun.xyz, h = normalize(v + l);
    float nl = saturate(dot(n, l)), nv = saturate(dot(n, v)) + 1e-3, nh = saturate(dot(n, h)), vh = saturate(dot(v, h));
    float f = (glass.y - 1) / (glass.y + 1);
    float3 f0 = lerp(f * f, base.rgb, metal), diffuse = base.rgb * (1 - metal) * (1 - clear);
    float r2 = max(rough * rough, 0.01), a2 = r2 * r2, k2 = r2 * 0.5, dd = nh * nh * (a2 - 1) + 1;
    float3 shine = (f0 + (1 - f0) * pow(1 - vh, 5)) * (a2 / (PI * dd * dd) * 0.25 / ((nl * (1 - k2) + k2) * (nv * (1 - k2) + k2)));
    float3 lit = 0;
    [branch] if (nl > 0) // not a ? b : c, which works out both
        lit = lamp(i.pos + n * 0.012, i.sv.xy, soft.x * 0.35) * sunny(i.pos);
    float3 thrown = f0 + (max(1 - rough, f0) - f0) * pow(1 - nv, 5); // Schlick
    float3 o = (diffuse / PI + shine) * nl * lit * beam.rgb + diffuse * studio(n, 1) * orm.x;
    o += thrown * studio(reflect(-v, n), rough) + c * clear * (1 - thrown) + light_out;
    return float4(screen(o), 1);
}

// The colour of the lamp's light after one side of the glass; a ray goes through two.
float4 ps_tint(float4 at : SV_Position) : SV_Target
{
    float3 c = lerp(1, color.rgb, glass.x);
    if (stain.w > 0)
        c *= pow(max(stain.rgb, 1e-4), (inside.y > 0 ? inside.y : 0.4) * stain.w);
    return float4(sqrt(saturate(c)), 0);
}

// What lies behind glass and is see-through itself: other glass (only what it throws back), and see-through parts.
float4 ps_behind(VsOut i, bool front : SV_IsFrontFace) : SV_Target
{
    float near = tFront.Load(int3(i.sv.xy, 0)), out_ = tBack.Load(int3(i.sv.xy, 0));
    float4 c = shaded(i, front);
    if (near >= 1 || away(i.sv.z) < away(kind.w > 0 && out_ < 1 ? max(near, out_) : near) + 0.01)
        discard; // nothing in front of it, or it is the glass itself
    return c;
}
