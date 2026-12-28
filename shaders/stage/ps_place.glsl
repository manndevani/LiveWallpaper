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
} _70;

uniform highp sampler2D t20s15;
uniform highp sampler2D t18s15;
uniform highp sampler2D t19s15;
uniform highp sampler2D t7s3;
uniform highp sampler2D t6s3;
uniform highp sampler2D t5s3;
uniform highp sampler2DShadow t5s2;
uniform highp sampler2D t25s3;
uniform highp sampler2D t14s3;
uniform highp sampler2D t24s3;

layout(location = 0) out highp vec4 _entryPointOutput_c;

void main()
{
highp vec4 param = gl_FragCoord;
ivec3 _1116 = ivec3(ivec2(gl_FragCoord.xy), 0);
ivec3 _1086 = _1116;
highp vec3 _1147 = _70.eye.xyz + (normalize((_70.ray.xyz + (_70.ray_x.xyz * param.x)) + (_70.ray_y.xyz * param.y)) * texelFetch(t20s15, _1116.xy, _1086.z).x);
highp vec3 _1088 = _1147;
highp vec3 _1154 = texelFetch(t18s15, _1116.xy, _1086.z).xyz;
highp vec3 _1161 = texelFetch(t19s15, _1116.xy, _1086.z).xyz;
highp vec3 _1165 = _1154 * (_1154 * 4.0);
highp vec3 _1169 = _1161 * (_1161 * 4.0);
highp float _1175 = clamp((-abs(_1088.y)) * 6.0 + 1.0, 0.0, 1.0);
highp vec3 _2005;
if (_1175 > 0.0)
{
highp float _1975;
do
{
highp vec2 _1416 = (_70.under * vec4(_1147, 1.0)).xy * vec2(0.5, -0.5) + vec2(0.5);
highp float _1421 = fract(sin(dot(gl_FragCoord.xy + vec2(7.0), vec2(12.98980045318603515625, 78.233001708984375))) * 43758.546875) * 6.283185482025146484375;
if (any(greaterThan(abs(_1416 - vec2(0.5)), vec2(0.5 + _70.soft.y))))
{
_1975 = 0.0;
break;
}
highp float _1974;
_1974 = 0.0;
highp float _1477;
for (int _1973 = 0; _1973 < 64; _1974 = _1477, _1973++)
{
highp float _1443 = float(_1973) * 2.3999631404876708984375 + _1421;
highp float _1448 = sqrt((float(_1973) + 0.5) * 0.015625);
_1477 = exp(textureLod(t6s3, _1416 + ((vec2(cos(_1443), sin(_1443)) * _1448) * _70.soft.y), 0.0).x * (-9.0)) * ((-(_1448 * _1448)) * 0.60000002384185791015625 + 1.0) + _1974;
}
_1975 = _1974 * 0.0223214291036128997802734375;
break;
} while(false);
_2005 = _1165 * ((_1175 * (-0.85000002384185791015625)) * clamp((_70.soft.w > 0.0) ? (1.0 - textureLod(t7s3, (((_70.under * vec4(_1147, 1.0)).xy * vec2(0.5, -0.5)) / vec2(2.0 * _70.soft.y + 1.0)) + vec2(0.5), 0.0).x) : _1975, 0.0, 1.0) + 1.0);
}
else
{
_2005 = _1165;
}
highp vec3 _2002;
if (any(greaterThan(_1169, vec3(0.0))))
{
highp float _1987;
do
{
highp vec4 _1522 = _70.light * vec4(_1147, 1.0);
highp vec4 _1495 = _1522;
highp vec2 _1527 = _1522.xy * vec2(0.5, -0.5) + vec2(0.5);
highp float _1536 = 1.0 / length(vec3(_70.light[0].z, _70.light[1].z, _70.light[2].z));
highp float _1541 = fract(sin(dot(gl_FragCoord.xy + vec2(3.0), vec2(12.98980045318603515625, 78.233001708984375))) * 43758.546875) * 6.283185482025146484375;
if ((any(lessThan(_1527, vec2(0.0))) || any(greaterThan(_1527, vec2(1.0)))) || (_1495.z < 0.0))
{
_1987 = 1.0;
break;
}
highp float _1563 = _70.around_.x * max(_1495.z * _1536, 0.100000001490116119384765625) + 0.001000000047497451305389404296875;
highp float _1982;
highp float _1983;
_1983 = 0.0;
_1982 = 0.0;
highp float _2016;
highp float _2017;
for (int _1981 = 0; _1981 < 16; _1983 = _2017, _1982 = _2016, _1981++)
{
highp float _1573 = float(_1981) * 2.3999631404876708984375 + _1541;
highp vec4 _1593 = textureLod(t5s3, _1527 + (vec2(cos(_1573), sin(_1573)) * (sqrt((float(_1981) + 0.5) * 0.0625) * _1563)), 0.0);
highp float _1594 = _1593.x;
if (_1594 < (min(_1495.z, 0.99989998340606689453125) - 0.00200000009499490261077880859375))
{
_2017 = _1983 + _1594;
_2016 = _1982 + 1.0;
}
else
{
_2017 = _1983;
_2016 = _1982;
}
}
if ((_1982 == 0.0) || (_1982 == 16.0))
{
_1987 = float(_1982 == 0.0);
break;
}
highp float _1633 = _70.around_.x * max((_1495.z - (_1983 / _1982)) * _1536, 0.02999999932944774627685546875);
highp float _1985;
_1985 = 0.0;
highp float _1673;
for (int _1984 = 0; _1984 < 40; _1985 = _1673, _1984++)
{
highp float _1643 = float(_1984) * 2.3999631404876708984375 + _1541;
highp vec2 _1662 = _1527 + (vec2(cos(_1643), sin(_1643)) * (sqrt((float(_1984) + 0.5) * 0.02500000037252902984619140625) * _1633));
highp float _1666 = min(_1495.z, 0.99989998340606689453125) - 0.00200000009499490261077880859375;
_1673 = _1985 + textureLod(t5s2, vec3(vec3(_1662, _1666).xy, _1666), 0.0);
}
_1987 = _1985 * 0.02500000037252902984619140625;
break;
} while(false);
highp vec3 _1206 = _1169 * _1987;
highp vec3 _2001;
if (_70.around_.w > 0.0)
{
highp float _1997;
do
{
highp vec4 _1718 = _70.light * vec4(_1147, 1.0);
highp vec4 _1691 = _1718;
highp vec2 _1723 = _1718.xy * vec2(0.5, -0.5) + vec2(0.5);
highp float _1732 = 1.0 / length(vec3(_70.light[0].z, _70.light[1].z, _70.light[2].z));
highp float _1737 = fract(sin(dot(gl_FragCoord.xy + vec2(5.0), vec2(12.98980045318603515625, 78.233001708984375))) * 43758.546875) * 6.283185482025146484375;
if ((any(lessThan(_1723, vec2(0.0))) || any(greaterThan(_1723, vec2(1.0)))) || (_1691.z < 0.0))
{
_1997 = 1.0;
break;
}
highp float _1759 = _70.around_.x * max(_1691.z * _1732, 0.100000001490116119384765625) + 0.001000000047497451305389404296875;
highp float _1993;
_1993 = 0.0;
highp float _1787;
for (int _1992 = 0; _1992 < 16; _1993 = _1787, _1992++)
{
highp float _1767 = float(_1992) * 2.3999631404876708984375;
_1787 = max(_1993, textureLod(t25s3, clamp(_1723 + (vec2(cos(_1767), sin(_1767)) * (sqrt((float(_1992) + 0.5) * 0.0625) * _1759)), vec2(0.00200000009499490261077880859375), vec2(0.99800002574920654296875)), 0.0).w);
}
if (_1993 <= 0.0)
{
_1997 = 1.0;
break;
}
highp float _1806 = _70.around_.x * max(((_1691.z - 1.0) + _1993) * _1732, 0.02999999932944774627685546875);
highp float _1995;
_1995 = 0.0;
highp float _1836;
for (int _1994 = 0; _1994 < 24; _1995 = _1836, _1994++)
{
highp float _1816 = float(_1994) * 2.3999631404876708984375 + _1737;
_1836 = _1995 + textureLod(t25s3, clamp(_1723 + (vec2(cos(_1816), sin(_1816)) * (sqrt((float(_1994) + 0.5) * 0.0416666679084300994873046875) * _1806)), vec2(0.00200000009499490261077880859375), vec2(0.99800002574920654296875)), 0.0).x;
}
_1997 = (-_1995) * 0.0416666679084300994873046875 + 1.0;
break;
} while(false);
_2001 = _1206 * _1997;
}
else
{
_2001 = _1206;
}
highp vec3 _2003;
if ((_70.pane.w > 0.0) && (dot(_1147 - vec3(0.0, 0.5, 0.0), _70.sun.xyz) < 0.5))
{
highp vec2 _1885 = (_70.light * vec4(_1147, 1.0)).xy * vec2(0.3333333432674407958984375, -0.3333333432674407958984375) + vec2(0.5);
highp vec3 _1897 = textureLod(t14s3, _1885, 0.0).xyz;
bvec3 _1898 = bvec3(any(greaterThan(abs(_1885 - vec2(0.5)), vec2(0.4979999959468841552734375))));
_2003 = _2001 * vec3(_1898.x ? vec3(1.0).x : _1897.x, _1898.y ? vec3(1.0).y : _1897.y, _1898.z ? vec3(1.0).z : _1897.z);
}
else
{
_2003 = _2001;
}
_2002 = _2003;
}
else
{
_2002 = _1169;
}
highp vec3 _1238 = _2005 + _2002;
highp vec3 _2015;
if (abs(_1088.y - _70.around_.z) < 0.0040000001899898052215576171875)
{
highp float _1249 = length(_1147.xz);
highp vec4 _1315 = textureLod(t24s3, clamp(((((vec2(-_1088.x, _1088.z) / vec2(max(_1249, 0.00999999977648258209228515625))) * (((sin(_1249 * 16.0) * 0.01200000010430812835693359375) * exp(_1249 * (-0.449999988079071044921875))) * smoothstep(0.75, 1.10000002384185791015625, _1249))) * 0.3400000035762786865234375) * _70.pane.z) * vec2(_70.lens.y / _70.lens.x, 1.0) + vec2(1.0 - (param.x / _70.lens.x), param.y / _70.lens.y), vec2(0.5) / _70.lens.xy, vec2(1.0) - (vec2(0.5) / _70.lens.xy)), 0.0);
highp vec4 _1103 = _1315;
highp vec3 _1908 = pow(clamp(_1315.xyz / vec3(max(_1103.w, 0.0040000001899898052215576171875)), vec3(0.0), vec3(1.0)), vec3(2.2000000476837158203125));
highp vec3 _1912 = vec3(2.5099999904632568359375) - (_1908 * 2.4300000667572021484375);
highp vec3 _1916 = vec3(0.02999999932944774627685546875) - (_1908 * 0.589999973773956298828125);
_2015 = mix(_1238, (((sqrt(_1916 * _1916 + ((_1912 * 0.560000002384185791015625) * _1908)) - _1916) / (_1912 * 2.0)) * vec3(1.515151500701904296875)) * 0.4000000059604644775390625, vec3(_1103.w * 0.85000002384185791015625));
}
else
{
_2015 = _1238;
}
highp vec4 _1105 = _70.view * vec4(_1147, 1.0);
highp vec3 _1936 = _2015 * 0.660000026226043701171875;
_entryPointOutput_c = vec4(pow(clamp((_1936 * ((_1936 * 2.5099999904632568359375) + vec3(0.02999999932944774627685546875))) / (_1936 * ((_1936 * 2.4300000667572021484375) + vec3(0.589999973773956298828125)) + vec3(0.14000000059604644775390625)), vec3(0.0), vec3(1.0)), vec3(0.4545454680919647216796875)) + vec3((fract(sin(dot(gl_FragCoord.xy, vec2(12.98980045318603515625, 78.233001708984375))) * 43758.546875) - 0.5) * 0.0039215688593685626983642578125), 1.0);
gl_FragDepth = min(_1105.z / _1105.w, 0.999989986419677734375);
}

