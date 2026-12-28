#version 300 es
precision mediump float;
precision highp int;

layout(std140) uniform b3
{
highp vec4 sum_before[6];
highp vec4 sum_;
} _74;

uniform highp sampler2D t1s15;
uniform highp sampler2D t2s15;

layout(location = 0) out highp vec4 _entryPointOutput_rest;
layout(location = 1) out highp vec4 _entryPointOutput_sun;

void main()
{
ivec3 _211 = ivec3(ivec2(gl_FragCoord.xy), 0);
ivec3 _199 = _211;
highp float _216 = (fract(sin(dot(gl_FragCoord.xy, vec2(12.98980045318603515625, 78.233001708984375))) * 43758.546875) - 0.5) * 0.000977517105638980865478515625;
highp vec3 _248 = sqrt(texelFetch(t2s15, _211.xy, _199.z).xyz * _74.sum_.x);
highp vec3 _254 = _248 * vec3(0.5) + vec3(_216);
bvec3 _256 = greaterThan(_248 * vec3(0.5), vec3(0.0));
_entryPointOutput_rest = vec4(sqrt(texelFetch(t1s15, _211.xy, _199.z).xyz * _74.sum_.x) * vec3(0.5) + vec3(_216), 1.0);
_entryPointOutput_sun = vec4(vec3(_256.x ? _254.x : vec3(0.0).x, _256.y ? _254.y : vec3(0.0).y, _256.z ? _254.z : vec3(0.0).z), 1.0);
}

