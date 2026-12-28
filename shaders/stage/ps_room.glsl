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
} _82;

uniform highp sampler2D t17s3;
uniform highp sampler2D t7s3;
uniform highp sampler2DShadow t5s2;
uniform highp sampler2D t6s3;
uniform highp sampler2D t14s3;

in highp vec3 v_pos;
layout(location = 0) out highp vec4 _entryPointOutput;

void main()
{
highp vec3 _1360 = v_pos;
highp vec3 _791 = normalize(v_pos - _82.eye.xyz);
highp vec3 _908 = (mix(_82.floor_.xyz, _82.wall.xyz, vec3(smoothstep(0.550000011920928955078125, 1.0, length(v_pos.xz) / _82.soft.z))) * ((-_82.top.w) * smoothstep(0.0199999995529651641845703125, 0.4199999868869781494140625, _791.y) + 1.0)) * (_82.right.w * exp(dot(v_pos.xz, v_pos.xz) * (-0.100000001490116119384765625)) + _82.left.w);
highp vec3 _1391;
highp float _1392;
if ((_1360.y < 0.00999999977648258209228515625) && ((length(v_pos.xz) / _82.soft.z) < 0.75))
{
highp float _1377;
highp float _1380;
if (_82.soft.w > 0.0)
{
_1380 = 1.0 - textureLod(t7s3, (((_82.under * vec4(v_pos, 1.0)).xy * vec2(0.5, -0.5)) / vec2(2.0 * _82.soft.y + 1.0)) + vec2(0.5), 0.0).x;
_1377 = textureLod(t17s3, (_82.light * vec4(v_pos, 1.0)).xy * vec2(0.5, -0.5) + vec2(0.5), 0.0).x;
}
else
{
highp float _1373;
do
{
highp vec4 _1016 = _82.light * vec4(v_pos, 1.0);
highp vec4 _995 = _1016;
highp vec2 _1021 = _1016.xy * vec2(0.5, -0.5) + vec2(0.5);
highp float _1024 = fract(sin(dot(gl_FragCoord.xy, vec2(12.98980045318603515625, 78.233001708984375))) * 43758.546875) * 6.283185482025146484375;
if (any(lessThan(_1021, vec2(0.0))) || any(greaterThan(_1021, vec2(1.0))))
{
_1373 = 1.0;
break;
}
highp float _1371;
if (_82.soft.w > 0.0)
{
highp float _1368;
_1368 = 0.0;
highp float _1076;
for (int _1367 = 7; _1367 < 48; _1368 = _1076, _1367 += 5)
{
highp float _1047 = float(_1367) * 2.3999631404876708984375 + _1024;
highp float _1069 = _995.z - 0.00200000009499490261077880859375;
_1076 = _1368 + textureLod(t5s2, vec3(vec3(_1021 + (vec2(cos(_1047), sin(_1047)) * (sqrt((float(_1367) + 0.5) * 0.02083333395421504974365234375) * _82.soft.x)), _1069).xy, _1069), 0.0);
}
if ((_1368 < 0.001000000047497451305389404296875) || (_1368 > 8.99899959564208984375))
{
_1373 = _1368 * 0.111111111938953399658203125;
break;
}
_1371 = _1368;
}
else
{
_1371 = 0.0;
}
highp float _1370;
_1370 = _1371;
highp float _1393;
for (uint _1369 = 0u; _1369 < 48u; _1370 = _1393, _1369++)
{
if (((_82.soft.w > 0.0) && (_1369 >= 7u)) && ((_1369 % 5u) == 2u))
{
_1393 = _1370;
continue;
}
highp float _1112 = float(_1369) * 2.3999631404876708984375 + _1024;
highp float _1134 = _995.z - 0.00200000009499490261077880859375;
_1393 = _1370 + textureLod(t5s2, vec3(vec3(_1021 + (vec2(cos(_1112), sin(_1112)) * (sqrt((float(_1369) + 0.5) * 0.02083333395421504974365234375) * _82.soft.x)), _1134).xy, _1134), 0.0);
}
_1373 = _1370 * 0.02083333395421504974365234375;
break;
} while(false);
highp float _1376;
do
{
highp vec2 _1183 = (_82.under * vec4(v_pos, 1.0)).xy * vec2(0.5, -0.5) + vec2(0.5);
highp float _1188 = fract(sin(dot(gl_FragCoord.xy + vec2(7.0), vec2(12.98980045318603515625, 78.233001708984375))) * 43758.546875) * 6.283185482025146484375;
if (any(greaterThan(abs(_1183 - vec2(0.5)), vec2(0.5 + _82.soft.y))))
{
_1376 = 0.0;
break;
}
highp float _1375;
_1375 = 0.0;
highp float _1244;
for (int _1374 = 0; _1374 < 64; _1375 = _1244, _1374++)
{
highp float _1210 = float(_1374) * 2.3999631404876708984375 + _1188;
highp float _1215 = sqrt((float(_1374) + 0.5) * 0.015625);
_1244 = exp(textureLod(t6s3, _1183 + ((vec2(cos(_1210), sin(_1210)) * _1215) * _82.soft.y), 0.0).x * (-9.0)) * ((-(_1215 * _1215)) * 0.60000002384185791015625 + 1.0) + _1375;
}
_1376 = _1375 * 0.0223214291036128997802734375;
break;
} while(false);
_1380 = _1376;
_1377 = _1373;
}
highp vec3 _1275 = vec3(mix(_82.low.w, 1.0, _1377) * ((-_82.high.w) * clamp(_1380, 0.0, 1.0) + 1.0));
highp vec3 _1381;
if (_82.pane.w > 0.0)
{
highp vec2 _1302 = (_82.light * vec4(v_pos, 1.0)).xy * vec2(0.3333333432674407958984375, -0.3333333432674407958984375) + vec2(0.5);
highp vec3 _1314 = textureLod(t14s3, _1302, 0.0).xyz;
bvec3 _1315 = bvec3(any(greaterThan(abs(_1302 - vec2(0.5)), vec2(0.4979999959468841552734375))));
_1381 = _1275 * vec3(_1315.x ? vec3(1.0).x : _1314.x, _1315.y ? vec3(1.0).y : _1314.y, _1315.z ? vec3(1.0).z : _1314.z);
}
else
{
_1381 = _1275;
}
highp vec3 _793 = _1381;
_1392 = (_82.pane.w > 0.0) ? dot(_1381, vec3(0.3333333432674407958984375)) : _793.x;
_1391 = _908 * _1381;
}
else
{
_1392 = 1.0;
_1391 = _908;
}
highp vec3 _1320 = (_1391 * _82.floor_.w) * 0.660000026226043701171875;
_entryPointOutput = vec4(pow(clamp((_1320 * ((_1320 * 2.5099999904632568359375) + vec3(0.02999999932944774627685546875))) / (_1320 * ((_1320 * 2.4300000667572021484375) + vec3(0.589999973773956298828125)) + vec3(0.14000000059604644775390625)), vec3(0.0), vec3(1.0)), vec3(0.4545454680919647216796875)) + vec3((fract(sin(dot(gl_FragCoord.xy, vec2(12.98980045318603515625, 78.233001708984375))) * 43758.546875) - 0.5) * 0.0039215688593685626983642578125), (_82.eye.w > 0.0) ? _1392 : 1.0);
}

