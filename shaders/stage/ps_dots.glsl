#version 300 es
precision mediump float;
precision highp int;

layout(std140) uniform b2
{
highp vec4 view;
highp vec4 at_;
highp vec4 grid;
highp vec4 spare[2];
} _21;

uniform highp sampler2D t3s15;

layout(location = 0) out highp vec4 _entryPointOutput;

void main()
{
highp vec2 _189 = ((gl_FragCoord.xy - _21.at_.xy) * mat2(vec2(0.92387998104095458984375, 0.382679998874664306640625), vec2(-0.382679998874664306640625, 0.92387998104095458984375))) / vec2(_21.view.z);
highp vec2 _193 = floor(_189 - vec2(0.5));
highp vec4 _229 = texelFetch(t3s15, ivec3(ivec2(_193 - _21.grid.xy), 0).xy, 0);
highp vec4 _174 = _229;
highp float _231 = _174.w;
highp float _234 = _174.w;
highp vec3 _255 = mix(vec3(0.9570000171661376953125, 0.9409999847412109375, 0.90600001811981201171875), min(vec3(0.9570000171661376953125, 0.9409999847412109375, 0.90600001811981201171875), _229.xyz), vec3((_231 > 0.0199999995529651641845703125) ? clamp((sqrt(_234) * 0.660000026226043701171875 + (-distance(_189, _193 + vec2(0.5)))) * _21.view.z + 0.5, 0.0, 1.0) : 0.0));
highp vec4 _301 = texelFetch(t3s15, ivec3(ivec2((_193 + vec2(1.0, 0.0)) - _21.grid.xy), 0).xy, 0);
_174 = _301;
highp float _303 = _174.w;
highp float _306 = _174.w;
highp vec3 _320 = mix(_255, min(_255, _301.xyz), vec3((_303 > 0.0199999995529651641845703125) ? clamp((sqrt(_306) * 0.660000026226043701171875 + (-distance(_189, _193 + vec2(1.5, 0.5)))) * _21.view.z + 0.5, 0.0, 1.0) : 0.0));
highp vec4 _354 = texelFetch(t3s15, ivec3(ivec2((_193 + vec2(0.0, 1.0)) - _21.grid.xy), 0).xy, 0);
_174 = _354;
highp float _356 = _174.w;
highp float _359 = _174.w;
highp vec3 _373 = mix(_320, min(_320, _354.xyz), vec3((_356 > 0.0199999995529651641845703125) ? clamp((sqrt(_359) * 0.660000026226043701171875 + (-distance(_189, _193 + vec2(0.5, 1.5)))) * _21.view.z + 0.5, 0.0, 1.0) : 0.0));
highp vec4 _407 = texelFetch(t3s15, ivec3(ivec2((_193 + vec2(1.0)) - _21.grid.xy), 0).xy, 0);
_174 = _407;
_entryPointOutput = vec4(mix(_373, min(_373, _407.xyz), vec3((_174.w > 0.0199999995529651641845703125) ? clamp((sqrt(_174.w) * 0.660000026226043701171875 + (-distance(_189, _193 + vec2(1.5)))) * _21.view.z + 0.5, 0.0, 1.0) : 0.0)), 1.0);
}

