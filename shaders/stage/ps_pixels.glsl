#version 300 es
precision mediump float;
precision highp int;

layout(std140) uniform b2
{
highp vec4 view;
highp vec4 at_;
highp vec4 grid;
highp vec4 spare[2];
} _26;

uniform highp sampler2D t3s15;

layout(location = 0) out highp vec4 _entryPointOutput;

void main()
{
_entryPointOutput = vec4(texelFetch(t3s15, ivec3(ivec2((gl_FragCoord.xy - _26.at_.xy) / vec2(_26.view.z)), 0).xy, 0).xyz, 1.0);
}

