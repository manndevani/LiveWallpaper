# Writing your own shader wallpaper

livewall can run any HLSL pixel shader written Shadertoy-style. Save it as a `.hlsl` file and add it in **Settings → Add wallpaper**, or from the tray menu. A Shadertoy-style `.glsl` (or `.frag`) file works too, and both kinds work on Windows and Linux, so a shader you write runs on either.

```hlsl
void mainImage(out float4 fragColor, in float2 fragCoord)
{
    float2 uv = fragCoord / iResolution.xy;
    fragColor = float4(uv, 0.5 + 0.5 * sin(iTime), 1.0);
}
```

See [`examples/plasma.hlsl`](../examples/plasma.hlsl) for a complete example.

## Inputs

| Name | Type | Meaning |
|---|---|---|
| `iResolution` | `float3` | Render size in pixels. Half the screen size when Quality is *Half*. |
| `iTime` | `float` | Seconds since the wallpaper started, scaled by the Speed slider. |
| `iMouse` | `float4` | `xy` = cursor position, `zw` = last click position, in pixels with the origin at the bottom-left, as in Shadertoy. Updates only while the cursor is over the desktop. |
| `fragCoord` | `float2` | Pixel position, origin bottom-left. |

These GLSL names also work, so most Shadertoy code needs few edits: `vec2 vec3 vec4 mat2 mat3 mat4 ivec2 ivec3 ivec4 bvec2 bvec3 bvec4 fract mix mod inversesqrt`, and a vector made from one number (`vec3(0.2)`).
Still to change by hand: `texture()` and iChannels (not supported), `const` arrays, and matrix times vector (`m * v` in GLSL is `mul(v, m)` here, because GLSL fills a matrix column by column).

## Rules of thumb

- **Keep it cheap.** It runs behind your work all day. Avoid long loops and raymarching with many steps.
- **Keep it dim.** Icons and text need to stay readable on top. Multiplying the final color by 0.3–0.5 usually helps.
- The output is clamped to 0..1, and alpha is ignored.
- If the shader doesn't compile, livewall shows the default wallpaper instead, and the bottom line of the settings window says why, with the line number (for example `line 3: undeclared identifier 'wobble'`). Fix the file, then click back into the settings window to check it again. The full compiler output is in `%APPDATA%\livewall\livewall.log` (**Open folder**).
- Shaders are compiled with `ps_4_0`, so any GPU since about 2008 works.

## Sharing it

Share your shader with everyone in the [livewall gallery](https://github.com/manndevani/livewall-gallery). Every shared shader is checked first: it must compile without `#include`, draw more than one flat colour, and take at most 15 times the work of the gallery's reference shader. You can run the same check yourself: `livewall.exe -check myshader.hlsl out.png` writes a picture and an `out.png.txt` with the result.

## On Linux

Linux uses GLSL, the same language as Shadertoy, so most Shadertoy shaders work as they are. Save the shader as a `.glsl` (or `.frag`) file with a `mainImage(out vec4 fragColor, in vec2 fragCoord)` function and run `livewall -set file.glsl`. The inputs are the same: `iResolution`, `iTime`, `iMouse`. See [`examples/plasma.glsl`](../examples/plasma.glsl). If it can't be shown, Settings and `livewall -check file.glsl` say why, with the line; everything the compiler said is in `~/.config/livewall/livewall.log`.

A `.hlsl` file made for Windows works on Linux too: these HLSL names are turned into GLSL ones: `float2 float3 float4 float2x2 float3x3 float4x4 int2 int3 int4 bool2 bool3 bool4 frac lerp saturate fmod atan2 rsqrt mul static` (`mul` gives the same result as on Windows), and casts such as `(float)i` work. GLSL is stricter than HLSL, so a few habits still need a hand edit for Linux: write `1.0` instead of `1` where a decimal number is meant, no `f` after numbers (`0.5f`), and no `{…}` lists for arrays.
