// Halo: one ring of light that opens and closes at the pace of slow breathing
// (breath: gfx.c, breath_at). Drawn once per screen, so the ring is never
// split between two: fit.zw is where this screen starts, res its size.
#include "common.hlsli"

float4 ps_main(float4 pos : SV_Position) : SV_Target
{
    float2 uv = (pos.xy - fit.zw - 0.5 * res) / res.y;
    float  r  = length(uv);
    float  d  = r - lerp(0.105, 0.235, breath); // from the ring, outwards

    // Lit from one side, which goes round once in a loop.
    float a = phase + 1.9;
    float side = 0.5 + 0.5 * dot(uv, float2(cos(a), -sin(a))) / max(r, 1e-4);
    float lit = lerp(0.22, 1.0, side * side);
    float3 tint = lerp(float3(0.36, 0.50, 0.95), float3(1.00, 0.80, 0.66), side);

    // The glow: far outside, short inside.
    float glow = d > 0.0 ? 0.70 * exp(-d * (20.0 - 6.0 * breath)) + 0.45 * exp(-d * (6.5 - 2.0 * breath))
                         : 0.50 * exp(d * 110.0);
    // The ring itself: a line with sharp edges, blended over one pixel, at least two wide.
    float w = max(0.0014, 1.0 / res.y);
    float ring = saturate((w - abs(d)) * res.y + 0.5);

    float3 col = float3(0.010, 0.013, 0.026) + float3(0.012, 0.017, 0.040) * exp(-2.0 * r);
    col += tint * lit * glow * (0.22 + 0.42 * breath);
    col += lerp(tint, 1.0, 0.55) * lit * ring * (0.8 + 0.6 * breath);
    col = 1.0 - exp(-1.25 * col); // bright parts level off softly
    col += dither(pos.xy);
    return float4(saturate(col) * (1 - dim), 1);
}
