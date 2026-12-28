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
} _21;

layout(location = 0) out highp vec4 _entryPointOutput;

void main()
{
highp vec3 _157 = mix(vec3(1.0), _21.color.xyz, vec3(_21.glass.x));
highp vec3 _189;
if (_21.stain.w > 0.0)
{
_189 = _157 * pow(max(_21.stain.xyz, vec3(9.9999997473787516355514526367188e-05)), vec3(((_21.inside.y > 0.0) ? _21.inside.y : 0.4000000059604644775390625) * _21.stain.w));
}
else
{
_189 = _157;
}
_entryPointOutput = vec4(sqrt(clamp(_189, vec3(0.0), vec3(1.0))), 0.0);
}

