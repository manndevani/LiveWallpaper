#version 300 es
precision mediump float;
precision highp int;

layout(std140) uniform b2
{
highp vec4 view;
highp vec4 at_;
highp vec4 grid;
highp vec4 spare[2];
} _24;

uniform highp sampler2D t3s15;
uniform highp sampler2D t4s15;

layout(location = 0) out highp vec4 _entryPointOutput;

void main()
{
highp vec2 _177 = gl_FragCoord.xy - _24.at_.xy;
highp vec2 _166 = _177;
highp vec2 _183 = floor(_177 / _24.view.zw);
highp vec2 _167 = _183;
highp vec4 _197 = texelFetch(t3s15, ivec3(ivec2(_183), 0).xy, 0);
highp vec4 _168 = _197;
_entryPointOutput = vec4(mix(vec3(0.0350000001490116119384765625, 0.0390000008046627044677734375, 0.05200000107288360595703125), _197.xyz, vec3(texelFetch(t4s15, ivec3(int((-_167.x) * _24.view.z + (floor(_168.w * 31.0 + 0.5) * _24.view.z + _166.x)), int((-_167.y) * _24.view.w + _166.y), 0).xy, 0).x)), 1.0);
}

