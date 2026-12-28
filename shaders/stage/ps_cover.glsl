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
layout(location = 0) out highp vec4 _entryPointOutput;

void main()
{
highp vec4 _212 = gl_FragCoord;
highp vec4 _197 = v_color;
highp float _193 = clamp((_23.color.w * _197.w) * ((_23.has.x > 0.0) ? texture(t1s1, v_uv).w : 1.0), 0.0, 1.0);
_entryPointOutput = vec4(_193, _193, _193, 1.0 - _212.z);
}

