#version 300 es
precision mediump float;
precision highp int;

layout(std140) uniform b0
{
highp vec2 res;
highp float phase;
highp float time;
highp vec2 mouse;
highp vec2 click;
highp float click_age;
highp float mouse_on;
highp float dim;
highp float breath;
highp vec4 fit;
} _22;

uniform highp sampler2D t0s0;

layout(location = 0) out highp vec4 _entryPointOutput;

void main()
{
highp vec4 _164;
do
{
highp vec2 _129 = (gl_FragCoord.xy / _22.res) * _22.fit.xy + _22.fit.zw;
highp vec2 _112 = _129;
if ((((_112.x < 0.0) || (_112.y < 0.0)) || (_112.x > 1.0)) || (_112.y > 1.0))
{
_164 = vec4(0.0, 0.0, 0.0, 1.0);
break;
}
_164 = vec4(texture(t0s0, _129).xyz * (1.0 - _22.dim), 1.0);
break;
} while(false);
_entryPointOutput = _164;
}

