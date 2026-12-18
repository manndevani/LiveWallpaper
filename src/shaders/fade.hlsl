// The last frame of the wallpaper before a change, drawn over the new one and
// blended away (gfx_fade_draw). It covers the whole back buffer whatever size
// it was saved at, as the compositor stretched it on screen. Its brightness
// was applied when it was drawn, so dim here is its opacity instead.
#include "common.hlsli"

Texture2D tex : register(t0);
SamplerState samp : register(s0);

float4 ps_main(float4 pos : SV_Position) : SV_Target
{
    return float4(tex.Sample(samp, pos.xy / res).rgb, dim);
}
