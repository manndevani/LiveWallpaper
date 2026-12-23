// Wave: silky ribbons in sunset colours. After "Wave" in Shader Lab by
// Fede Sanchez (MIT, third_party/shader-lab/LICENSE.txt). (GLSL twin of src/shaders/wave.hlsl)
vec4 ps_main(vec2 pos)
{
    vec2 uv = (pos - 0.5 * res) / res.y;
    float a = phase;

    // The slow bends.
    float w = 0.50 * sin(1.9 * uv.x + 2.3 * uv.y + 2.0 * a)
            + 0.32 * sin(3.7 * uv.x - 1.6 * uv.y - 3.0 * a + 1.3)
            + 0.18 * sin(2.6 * uv.x + 5.3 * uv.y + 5.0 * a + 4.1);

    // Which ribbon: whole numbers are the bright edges. 24 pass in a loop; four make a round of the colours.
    float across = dot(uv, vec2(-0.574, 0.819)) + 0.15 * w;
    float n = 3.0 * across + 24.0 / 6.2831853 * a;
    float q = 4.0 * fract(0.25 * n);
    vec4 d = abs(q - vec4(0.0, 1.0, 2.0, 3.0));
    vec4 part = smoothstep(0.0, 1.0, 1.0 - min(d, 4.0 - d));

    vec3 col = part.x * vec3(0.66, 0.30, 0.06)  // amber
             + part.y * vec3(0.60, 0.13, 0.08)  // ember
             + part.z * vec3(0.46, 0.04, 0.24)  // magenta
             + part.w * vec3(0.20, 0.05, 0.28); // plum

    float edge = 0.5 + 0.5 * cos(6.2831853 * n);
    edge *= edge; edge *= edge; edge *= edge; edge *= edge; // to the 16th: a thin line of light
    col += edge * (0.55 * col + 0.07);

    col *= 1.0 - 0.30 * dot(uv, uv);
    col += dither(pos);
    return vec4(clamp(col, 0.0, 1.0), 1.0);
}
