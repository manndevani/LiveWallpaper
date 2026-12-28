#version 300 es
precision mediump float;
precision highp int;

layout(std140) uniform b2
{
highp vec4 color;
highp vec4 glow;
highp vec4 surf;
highp vec4 has;
highp vec4 kind;
highp vec4 glass;
highp vec4 stain;
highp vec4 inside;
} _23;

uniform highp sampler2D t1s1;

in highp vec2 v_uv;
in highp vec4 v_color;

void main()
{
highp vec4 _211 = v_color;
if (((-0.99199998378753662109375) * fract(52.98291778564453125 * fract(dot(floor(gl_FragCoord.xy), vec2(0.067110560834407806396484375, 0.005837149918079376220703125)))) + (clamp((_23.color.w * _211.w) * ((_23.has.x > 0.0) ? texture(t1s1, v_uv).w : 1.0), 0.0, 1.0) - 0.0040000001899898052215576171875)) < 0.0)
{
discard;
}
}

