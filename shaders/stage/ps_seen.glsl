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
} _22;

layout(std140) uniform b1
{
highp mat4 view;
highp mat4 light;
highp mat4 under;
highp vec4 place;
highp mat3x4 turn;
highp vec4 eye;
highp vec4 sun;
highp vec4 soft;
highp vec4 beam;
highp vec4 low;
highp vec4 high;
highp vec4 left;
highp vec4 right;
highp vec4 top;
highp vec4 floor_;
highp vec4 wall;
highp vec4 pane;
highp vec4 lens;
highp vec4 ray;
highp vec4 ray_x;
highp vec4 ray_y;
highp vec4 sunny_x;
highp vec4 sunny_y;
highp vec4 around_;
} _87;

uniform highp sampler2D t1s1;

in highp vec3 v_pos;
in highp vec3 v_n;
in highp vec2 v_uv;
in highp vec4 v_color;
layout(location = 0) out highp vec4 _entryPointOutput;

void main()
{
highp vec4 _248 = v_color;
if (_22.kind.x > 0.0)
{
if (((_22.color.w * _248.w) * ((_22.has.x > 0.0) ? texture(t1s1, v_uv).w : 1.0) + (-_22.surf.z)) < 0.0)
{
discard;
}
}
_entryPointOutput = vec4(normalize(v_n) * float(gl_FrontFacing ? 1 : (-1)), length(_87.eye.xyz - v_pos));
}

