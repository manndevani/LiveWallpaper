#version 300 es
precision mediump float;
precision highp int;

const float _306[16] = float[](0.0, 8.0, 2.0, 10.0, 12.0, 4.0, 14.0, 6.0, 3.0, 11.0, 1.0, 9.0, 15.0, 7.0, 13.0, 5.0);
const vec2 _396[4] = vec2[](vec2(-1.0, 0.0), vec2(1.0, 0.0), vec2(0.0, -1.0), vec2(0.0, 1.0));
vec4 _1159;
float _1613;

layout(std140) uniform b2
{
highp vec4 view;
highp vec4 at_;
highp vec4 grid;
highp vec4 spare[2];
} _83;

uniform highp sampler2D t2s15;
uniform highp sampler2D t1s15;

layout(location = 0) out highp vec4 _entryPointOutput;

void main()
{
highp vec4 _1155;
do
{
highp vec2 _550 = floor(gl_FragCoord.xy);
highp vec2 _519 = _550;
highp float _567 = (_306[((uint(_519.y) & 3u) * 4u) + (uint(_519.x) & 3u)] + 0.5) * 0.0625 + (-0.5);
bool _722 = (((float(texelFetch(t2s15, ivec3(ivec2(clamp((_550 + vec2(0.25)) * _83.view.z, vec2(0.0), _83.view.xy - vec2(1.0))), 0).xy, 0).w > 0.0) + float(texelFetch(t2s15, ivec3(ivec2(clamp((_550 + vec2(0.75, 0.25)) * _83.view.z, vec2(0.0), _83.view.xy - vec2(1.0))), 0).xy, 0).w > 0.0)) + float(texelFetch(t2s15, ivec3(ivec2(clamp((_550 + vec2(0.25, 0.75)) * _83.view.z, vec2(0.0), _83.view.xy - vec2(1.0))), 0).xy, 0).w > 0.0)) + float(texelFetch(t2s15, ivec3(ivec2(clamp((_550 + vec2(0.75)) * _83.view.z, vec2(0.0), _83.view.xy - vec2(1.0))), 0).xy, 0).w > 0.0)) >= 2.0;
if (_722)
{
highp vec2 _573 = _550 * _83.view.z;
highp vec2 _575 = vec2(_83.view.z);
highp vec4 _761 = vec4(0.0);
for (uint _1152 = 0u; _1152 < 9u; _1152++)
{
highp vec2 _803 = ((vec2(float(_1152 % 3u), float(_1152 / 3u)) + vec2(0.5)) * _575) * vec2(0.3333333432674407958984375) + _573;
if (texelFetch(t2s15, ivec3(ivec2(clamp(_803, vec2(0.0), _83.view.xy - vec2(1.0))), 0).xy, 0).w > 0.0)
{
_761 += vec4(texelFetch(t1s15, ivec3(ivec2(clamp(_803, vec2(0.0), _83.view.xy - vec2(1.0))), 0).xy, 0).xyz, 1.0);
}
else
{
}
}
highp vec3 _578 = vec4(_761.xyz / vec3(max(_761.w, 1.0)), _1613).xyz;
highp float _935 = dot(_578, vec3(0.2989999949932098388671875, 0.58700001239776611328125, 0.114000000059604644775390625));
highp vec4 _955 = texelFetch(t2s15, ivec3(ivec2(clamp((_550 + vec2(0.5)) * _83.view.z, vec2(0.0), _83.view.xy - vec2(1.0))), 0).xy, 0);
highp float _587 = _955.w;
highp vec3 _601 = _578 * (max(floor((_935 * 7.0 + (_567 * 0.449999988079071044921875)) + 0.5) * 0.14285714924335479736328125, 0.070000000298023223876953125) / max(_935, 0.0199999995529651641845703125));
highp vec2 _540[4] = _396;
highp vec4 _1010 = texelFetch(t2s15, ivec3(ivec2(clamp(((_550 + _540[0u]) + vec2(0.5)) * _83.view.z, vec2(0.0), _83.view.xy - vec2(1.0))), 0).xy, 0);
highp float _618 = _1010.w;
highp float _1163;
if ((_618 > 0.0) && ((_587 - _618) > 0.100000001490116119384765625))
{
_1163 = 1.0;
}
else
{
_1163 = 0.0;
}
_540 = _396;
highp vec4 _1207 = texelFetch(t2s15, ivec3(ivec2(clamp(((_550 + _540[1u]) + vec2(0.5)) * _83.view.z, vec2(0.0), _83.view.xy - vec2(1.0))), 0).xy, 0);
highp float _1208 = _1207.w;
highp float _1215;
if ((_1208 > 0.0) && ((_587 - _1208) > 0.100000001490116119384765625))
{
_1215 = 1.0;
}
else
{
_1215 = _1163;
}
_540 = _396;
highp vec4 _1253 = texelFetch(t2s15, ivec3(ivec2(clamp(((_550 + _540[2u]) + vec2(0.5)) * _83.view.z, vec2(0.0), _83.view.xy - vec2(1.0))), 0).xy, 0);
highp float _1254 = _1253.w;
highp float _1261;
if ((_1254 > 0.0) && ((_587 - _1254) > 0.100000001490116119384765625))
{
_1261 = 1.0;
}
else
{
_1261 = _1215;
}
_540 = _396;
highp vec4 _1299 = texelFetch(t2s15, ivec3(ivec2(clamp(((_550 + _540[3u]) + vec2(0.5)) * _83.view.z, vec2(0.0), _83.view.xy - vec2(1.0))), 0).xy, 0);
highp float _1300 = _1299.w;
highp float _1307;
if ((_1300 > 0.0) && ((_587 - _1300) > 0.100000001490116119384765625))
{
_1307 = 1.0;
}
else
{
_1307 = _1261;
}
_1155 = vec4(clamp(mix(vec3(dot(_601, vec3(0.2989999949932098388671875, 0.58700001239776611328125, 0.114000000059604644775390625))), _601, vec3(1.2999999523162841796875)), vec3(0.0), vec3(1.0)) * ((_1307 > 0.0) ? 0.550000011920928955078125 : 1.0), 1.0);
break;
}
uint _1144;
_1144 = 0u;
bool _1148;
highp vec4 _1156;
for (;;)
{
if (_1144 < 4u)
{
highp vec2 _651 = _550 + _396[_1144];
bool _1065 = (((float(texelFetch(t2s15, ivec3(ivec2(clamp((_651 + vec2(0.25)) * _83.view.z, vec2(0.0), _83.view.xy - vec2(1.0))), 0).xy, 0).w > 0.0) + float(texelFetch(t2s15, ivec3(ivec2(clamp((_651 + vec2(0.75, 0.25)) * _83.view.z, vec2(0.0), _83.view.xy - vec2(1.0))), 0).xy, 0).w > 0.0)) + float(texelFetch(t2s15, ivec3(ivec2(clamp((_651 + vec2(0.25, 0.75)) * _83.view.z, vec2(0.0), _83.view.xy - vec2(1.0))), 0).xy, 0).w > 0.0)) + float(texelFetch(t2s15, ivec3(ivec2(clamp((_651 + vec2(0.75)) * _83.view.z, vec2(0.0), _83.view.xy - vec2(1.0))), 0).xy, 0).w > 0.0)) >= 2.0;
if (_1065)
{
_1156 = vec4(0.100000001490116119384765625, 0.0900000035762786865234375, 0.14000000059604644775390625, 1.0);
_1148 = true;
break;
}
_1144++;
continue;
}
else
{
_1156 = _1159;
_1148 = false;
break;
}
}
if (_1148)
{
_1155 = _1156;
break;
}
_1155 = vec4(vec3(0.800000011920928955078125, 0.7799999713897705078125, 0.7400000095367431640625) * ((-floor(((1.0 - texelFetch(t1s15, ivec3(ivec2(clamp((_550 + vec2(0.5)) * _83.view.z, vec2(0.0), _83.view.xy - vec2(1.0))), 0).xy, 0).w) * 5.0 + (_567 * 0.89999997615814208984375)) + 0.5)) * 0.14000000059604644775390625 + 1.0), 1.0);
break;
} while(false);
_entryPointOutput = _1155;
}

