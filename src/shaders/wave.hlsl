// Wave: silky ribbons in sunset colours. After "Wave" in Shader Lab by
// Fede Sanchez (MIT, third_party/shader-lab/LICENSE.txt), with its drift made
// to loop, its noise replaced by sines, and deeper colours for the icons.
#include "common.hlsli"

float4 ps_main(float4 pos : SV_Position) : SV_Target
{
    float2 uv = (pos.xy - 0.5 * res) / res.y;
    float  a  = phase;

    // The slow bends.
    float w = 0.50 * sin(1.9 * uv.x + 2.3 * uv.y + 2.0 * a)
            + 0.32 * sin(3.7 * uv.x - 1.6 * uv.y - 3.0 * a + 1.3)
            + 0.18 * sin(2.6 * uv.x + 5.3 * uv.y + 5.0 * a + 4.1);

    // Which ribbon: whole numbers are the edges. 24 pass in a loop; four make a round of the colours.
    float across = dot(uv, float2(-0.574, 0.819)) + 0.15 * w;
    float n = 3.0 * across + 24.0 / 6.2831853 * a;
    float q = 4.0 * frac(0.25 * n);
    float4 d = abs(q - float4(0, 1, 2, 3));
    float4 part = smoothstep(0.0, 1.0, 1.0 - min(d, 4.0 - d));

    float3 col = part.x * float3(0.50, 0.21, 0.04)  // amber
               + part.y * float3(0.45, 0.09, 0.05)  // ember
               + part.z * float3(0.34, 0.03, 0.18)  // magenta
               + part.w * float3(0.15, 0.04, 0.22); // plum

    // Each ribbon lies over the next: bright at its edge, in shade where it goes under.
    float t = frac(n), px = 3.0 / res.y; // px: about one pixel, in ribbons
    float lit = smoothstep(0.0, 1.5 * px, t) * (1.0 - t) * (1.0 - t);
    float rim = 1.0 - smoothstep(0.003, 0.003 + 1.5 * px, min(t, 1.0 - t));
    col = col * (0.38 + 0.85 * lit) + rim * (0.45 * col + 0.03);

    col *= 1.0 - 0.30 * dot(uv, uv);
    col += dither(pos.xy);
    return float4(saturate(col) * (1 - dim), 1);
}
