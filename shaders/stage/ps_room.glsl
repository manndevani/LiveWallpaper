#version 300 es
precision mediump float;
precision highp int;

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
} _76;

uniform highp sampler2D t17s3;
uniform highp sampler2D t7s3;
uniform highp sampler2DShadow t5s2;
uniform highp sampler2D t6s3;
uniform highp sampler2D t14s3;

in highp vec3 v_pos;
layout(location = 0) out highp vec4 _entryPointOutput;

void main()
{
highp vec3 _1336 = v_pos;
highp vec3 _776 = normalize(v_pos - _76.eye.xyz);
highp vec3 _893 = (mix(_76.floor_.xyz, _76.wall.xyz, vec3(smoothstep(0.550000011920928955078125, 1.0, length(v_pos.xz) / _76.soft.z))) * ((-_76.top.w) * smoothstep(0.0199999995529651641845703125, 0.4199999868869781494140625, _776.y) + 1.0)) * (_76.right.w * exp(dot(v_pos.xz, v_pos.xz) * (-0.100000001490116119384765625)) + _76.left.w);
highp vec3 _1367;
highp float _1368;
if ((_1336.y < 0.00999999977648258209228515625) && ((length(v_pos.xz) / _76.soft.z) < 0.75))
{
highp float _1353;
highp float _1356;
if (_76.soft.w > 0.0)
{
_1356 = 1.0 - textureLod(t7s3, (((_76.under * vec4(v_pos, 1.0)).xy * vec2(0.5, -0.5)) / vec2(2.0 * _76.soft.y + 1.0)) + vec2(0.5), 0.0).x;
_1353 = textureLod(t17s3, (_76.light * vec4(v_pos, 1.0)).xy * vec2(0.5, -0.5) + vec2(0.5), 0.0).x;
}
else
{
highp float _1349;
do
{
highp vec4 _1018 = _76.light * vec4(v_pos, 1.0);
highp vec4 _997 = _1018;
highp vec2 _1023 = _1018.xy * vec2(0.5, -0.5) + vec2(0.5);
highp float _1026 = fract(sin(dot(gl_FragCoord.xy, vec2(12.98980045318603515625, 78.233001708984375))) * 43758.546875) * 6.283185482025146484375;
if (any(lessThan(_1023, vec2(0.0))) || any(greaterThan(_1023, vec2(1.0))))
{
_1349 = 1.0;
break;
}
highp float _1347;
if (_76.soft.w > 0.0)
{
highp float _1344;
_1344 = 0.0;
highp float _1078;
for (int _1343 = 7; _1343 < 48; _1344 = _1078, _1343 += 5)
{
highp float _1049 = float(_1343) * 2.3999631404876708984375 + _1026;
highp float _1071 = _997.z - 0.00200000009499490261077880859375;
_1078 = _1344 + textureLod(t5s2, vec3(vec3(_1023 + (vec2(cos(_1049), sin(_1049)) * (sqrt((float(_1343) + 0.5) * 0.02083333395421504974365234375) * _76.soft.x)), _1071).xy, _1071), 0.0);
}
if ((_1344 < 0.001000000047497451305389404296875) || (_1344 > 8.99899959564208984375))
{
_1349 = _1344 * 0.111111111938953399658203125;
break;
}
_1347 = _1344;
}
else
{
_1347 = 0.0;
}
highp float _1346;
_1346 = _1347;
highp float _1369;
for (uint _1345 = 0u; _1345 < 48u; _1346 = _1369, _1345++)
{
if (((_76.soft.w > 0.0) && (_1345 >= 7u)) && ((_1345 % 5u) == 2u))
{
_1369 = _1346;
continue;
}
highp float _1114 = float(_1345) * 2.3999631404876708984375 + _1026;
highp float _1136 = _997.z - 0.00200000009499490261077880859375;
_1369 = _1346 + textureLod(t5s2, vec3(vec3(_1023 + (vec2(cos(_1114), sin(_1114)) * (sqrt((float(_1345) + 0.5) * 0.02083333395421504974365234375) * _76.soft.x)), _1136).xy, _1136), 0.0);
}
_1349 = _1346 * 0.02083333395421504974365234375;
break;
} while(false);
highp float _1352;
do
{
highp vec2 _1185 = (_76.under * vec4(v_pos, 1.0)).xy * vec2(0.5, -0.5) + vec2(0.5);
highp float _1190 = fract(sin(dot(gl_FragCoord.xy + vec2(7.0), vec2(12.98980045318603515625, 78.233001708984375))) * 43758.546875) * 6.283185482025146484375;
if (any(greaterThan(abs(_1185 - vec2(0.5)), vec2(0.5 + _76.soft.y))))
{
_1352 = 0.0;
break;
}
highp float _1351;
_1351 = 0.0;
highp float _1246;
for (int _1350 = 0; _1350 < 64; _1351 = _1246, _1350++)
{
highp float _1212 = float(_1350) * 2.3999631404876708984375 + _1190;
highp float _1217 = sqrt((float(_1350) + 0.5) * 0.015625);
_1246 = exp(textureLod(t6s3, _1185 + ((vec2(cos(_1212), sin(_1212)) * _1217) * _76.soft.y), 0.0).x * (-9.0)) * ((-(_1217 * _1217)) * 0.60000002384185791015625 + 1.0) + _1351;
}
_1352 = _1351 * 0.0223214291036128997802734375;
break;
} while(false);
_1356 = _1352;
_1353 = _1349;
}
highp vec3 _937 = vec3(mix(_76.low.w, 1.0, _1353) * ((-_76.high.w) * clamp(_1356, 0.0, 1.0) + 1.0));
highp vec3 _1357;
if (_76.pane.w > 0.0)
{
highp vec2 _1278 = (_76.light * vec4(v_pos, 1.0)).xy * vec2(0.3333333432674407958984375, -0.3333333432674407958984375) + vec2(0.5);
highp vec3 _1290 = textureLod(t14s3, _1278, 0.0).xyz;
bvec3 _1291 = bvec3(any(greaterThan(abs(_1278 - vec2(0.5)), vec2(0.4979999959468841552734375))));
_1357 = _937 * vec3(_1291.x ? vec3(1.0).x : _1290.x, _1291.y ? vec3(1.0).y : _1290.y, _1291.z ? vec3(1.0).z : _1290.z);
}
else
{
_1357 = _937;
}
highp vec3 _778 = _1357;
_1368 = (_76.pane.w > 0.0) ? dot(_1357, vec3(0.3333333432674407958984375)) : _778.x;
_1367 = _893 * _1357;
}
else
{
_1368 = 1.0;
_1367 = _893;
}
highp vec3 _1296 = (_1367 * _76.floor_.w) * 0.660000026226043701171875;
_entryPointOutput = vec4(pow(clamp((_1296 * ((_1296 * 2.5099999904632568359375) + vec3(0.02999999932944774627685546875))) / (_1296 * ((_1296 * 2.4300000667572021484375) + vec3(0.589999973773956298828125)) + vec3(0.14000000059604644775390625)), vec3(0.0), vec3(1.0)), vec3(0.4545454680919647216796875)) + vec3((fract(sin(dot(gl_FragCoord.xy, vec2(12.98980045318603515625, 78.233001708984375))) * 43758.546875) - 0.5) * 0.0039215688593685626983642578125), (_76.eye.w > 0.0) ? _1368 : 1.0);
}

