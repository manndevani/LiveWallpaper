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
} _192;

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
} _647;

uniform highp sampler2D t11s15;
uniform highp sampler2D t12s15;
uniform highp sampler2D t1s1;
uniform highp sampler2D t3s1;
uniform highp sampler2D t4s1;
uniform highp sampler2D t2s1;
uniform highp sampler2DShadow t5s2;
uniform highp sampler2D t23s3;
uniform highp sampler2DArray t22s1;
uniform highp sampler2D t21s1;

in highp vec3 v_pos;
in highp vec3 v_n;
in highp vec2 v_uv;
in highp vec4 v_color;
layout(location = 0) out highp vec4 _entryPointOutput;

void main()
{
highp vec4 _2480 = gl_FragCoord;
highp vec4 _1295 = texelFetch(t11s15, ivec3(ivec2(gl_FragCoord.xy), 0).xy, 0);
highp float _1296 = _1295.x;
highp vec4 _1314 = texelFetch(t12s15, ivec3(ivec2(gl_FragCoord.xy), 0).xy, 0);
highp float _1315 = _1314.x;
highp vec3 _2458 = v_pos;
highp vec4 _2461 = v_color;
highp vec4 _2537;
do
{
highp vec4 _1345 = _647.color * vec4(v_color.xyz, _2461.w);
highp vec3 _1405 = normalize(_192.eye.xyz - v_pos);
highp vec3 _1347 = normalize(v_n);
highp vec3 _1348 = vec3(1.0, _647.surf.x, _647.surf.y);
if (_647.has.x > 0.0)
{
_1345 *= texture(t1s1, v_uv);
}
if (_647.kind.x > 0.0)
{
if ((_1345.w - _647.surf.z) < 0.0)
{
discard;
}
}
if (_647.has.z > 0.0)
{
_1348 *= texture(t3s1, v_uv).xyz;
}
highp vec3 _2507;
if (_647.has.w > 0.0)
{
_2507 = _647.glow.xyz * texture(t4s1, v_uv).xyz;
}
else
{
_2507 = _647.glow.xyz;
}
highp float _1476 = (_647.kind.z > 0.0) ? _1345.w : 1.0;
if (_647.kind.y > 0.0)
{
_2537 = vec4(pow(clamp(_1345.xyz + _2507, vec3(0.0), vec3(1.0)), vec3(0.4545454680919647216796875)), _1476);
break;
}
if (!gl_FrontFacing)
{
_1347 = -_1347;
}
if (_647.has.y > 0.0)
{
highp vec3 _1742 = dFdx(v_pos);
highp vec3 _1745 = dFdy(v_pos);
highp vec2 _1728 = dFdx(v_uv);
highp vec2 _1729 = dFdy(v_uv);
highp vec3 _1754 = cross(_1745, _1347);
highp vec3 _1757 = cross(_1347, _1742);
highp vec3 _1766 = (_1754 * _1728.x) + (_1757 * _1729.x);
highp vec3 _1775 = (_1754 * _1728.y) + (_1757 * _1729.y);
highp float _1782 = max(dot(_1766, _1766), dot(_1775, _1775));
highp vec3 _2487;
if (_1782 > 0.0)
{
highp vec2 _1798 = ((texture(t2s1, v_uv).xy * 2.0) - vec2(1.00391995906829833984375)) * _647.glow.w;
highp vec2 _1735 = _1798;
highp float _1815 = inversesqrt(_1782) * float((dot(cross(_1742, _1745), _1347) < 0.0) ? (-1) : 1);
_2487 = normalize((((_1766 * _1815) * _1735.x) - ((_1775 * _1815) * _1735.y)) + (_1347 * sqrt(clamp(1.0 - dot(_1798, _1798), 0.0, 1.0))));
}
else
{
_2487 = _1347;
}
_1347 = _2487;
}
highp float _1511 = clamp(_1348.y, 0.04500000178813934326171875, 1.0);
highp float _1514 = clamp(_1348.z, 0.0, 1.0);
highp vec3 _1521 = normalize(_1405 + _192.sun.xyz);
highp float _1525 = clamp(dot(_1347, _192.sun.xyz), 0.0, 1.0);
highp float _1530 = clamp(dot(_1347, _1405), 0.0, 1.0) + 0.001000000047497451305389404296875;
highp float _1534 = clamp(dot(_1347, _1521), 0.0, 1.0);
highp vec3 _1543 = mix(vec3(0.039999999105930328369140625), _1345.xyz, vec3(_1514));
highp vec3 _1548 = _1345.xyz * (1.0 - _1514);
highp float _1552 = max(_1511 * _1511, 0.00999999977648258209228515625);
highp float _1557 = _1552 * 0.5;
highp float _1564 = (_1534 * _1534) * (_1552 * _1552 + (-1.0)) + 1.0;
highp vec3 _1595 = (_1543 + ((vec3(1.0) - _1543) * pow(1.0 - clamp(dot(_1405, _1521), 0.0, 1.0), 5.0))) * ((((_1552 * _1552) / ((3.1415927410125732421875 * _1564) * _1564)) * 0.25) / ((_1525 * ((-_1552) * 0.5 + 1.0) + _1557) * (_1530 * ((-_1552) * 0.5 + 1.0) + _1557)));
highp vec3 _2495;
if (_1525 > 0.0)
{
highp float _1606 = _192.soft.x * 0.3499999940395355224609375;
highp float _2494;
do
{
highp vec4 _1859 = _192.light * vec4(v_pos + (_1347 * 0.01200000010430812835693359375), 1.0);
highp vec4 _1838 = _1859;
highp vec2 _1864 = _1859.xy * vec2(0.5, -0.5) + vec2(0.5);
highp float _1867 = fract(sin(dot(gl_FragCoord.xy, vec2(12.98980045318603515625, 78.233001708984375))) * 43758.546875) * 6.283185482025146484375;
if (any(lessThan(_1864, vec2(0.0))) || any(greaterThan(_1864, vec2(1.0))))
{
_2494 = 1.0;
break;
}
highp float _2492;
if (_192.soft.w > 0.0)
{
highp float _2489;
_2489 = 0.0;
highp float _1919;
for (int _2488 = 7; _2488 < 48; _2489 = _1919, _2488 += 5)
{
highp float _1890 = float(_2488) * 2.3999631404876708984375 + _1867;
highp float _1912 = _1838.z - 0.00200000009499490261077880859375;
_1919 = _2489 + textureLod(t5s2, vec3(vec3(_1864 + (vec2(cos(_1890), sin(_1890)) * (sqrt((float(_2488) + 0.5) * 0.02083333395421504974365234375) * _1606)), _1912).xy, _1912), 0.0);
}
if ((_2489 < 0.001000000047497451305389404296875) || (_2489 > 8.99899959564208984375))
{
_2494 = _2489 * 0.111111111938953399658203125;
break;
}
_2492 = _2489;
}
else
{
_2492 = 0.0;
}
highp float _2491;
_2491 = _2492;
highp float _2538;
for (uint _2490 = 0u; _2490 < 48u; _2491 = _2538, _2490++)
{
if (((_192.soft.w > 0.0) && (_2490 >= 7u)) && ((_2490 % 5u) == 2u))
{
_2538 = _2491;
continue;
}
highp float _1955 = float(_2490) * 2.3999631404876708984375 + _1867;
highp float _1977 = _1838.z - 0.00200000009499490261077880859375;
_2538 = _2491 + textureLod(t5s2, vec3(vec3(_1864 + (vec2(cos(_1955), sin(_1955)) * (sqrt((float(_2490) + 0.5) * 0.02083333395421504974365234375) * _1606)), _1977).xy, _1977), 0.0);
}
_2494 = _2491 * 0.02083333395421504974365234375;
break;
} while(false);
highp vec3 _2026 = textureLod(t23s3, vec2(dot(v_pos, _192.sunny_x.xyz) + _192.sunny_x.w, dot(v_pos, _192.sunny_y.xyz) + _192.sunny_y.w), 0.0).xyz;
bvec3 _2027 = bvec3(_192.ray.w > 0.0);
_2495 = vec3(_2027.x ? _2026.x : vec3(1.0).x, _2027.y ? _2026.y : vec3(1.0).y, _2027.z ? _2026.z : vec3(1.0).z) * _2494;
}
else
{
_2495 = vec3(0.0);
}
highp vec4 _1631 = (vec4(-1.0, -0.0274999998509883880615234375, -0.572000026702880859375, 0.02199999988079071044921875) * _1511) + vec4(1.0, 0.0425000004470348358154296875, 1.03999996185302734375, -0.039999999105930328369140625);
highp vec4 _1374 = _1631;
highp vec2 _1376 = (vec2(-1.03999996185302734375, 1.03999996185302734375) * (min(_1374.x * _1374.x, exp2((-9.27999973297119140625) * _1530)) * _1374.x + _1374.y)) + _1631.zw;
highp float _1660 = mix(0.550000011920928955078125, 1.0, smoothstep(0.0, 0.5, _2458.y + clamp(_1347.y + 0.20000000298023223876953125, 0.0, 1.0)));
highp vec3 _1664 = reflect(-_1405, _1347);
highp vec3 _1379 = _1664;
highp vec3 _2497;
do
{
if (_192.ray.w > 0.0)
{
highp vec3 _2031 = _1664;
highp vec2 _2123 = vec2(atan(_2031.x, -_2031.z) * 0.15915493667125701904296875 + 0.5, acos(clamp(_2031.y, -1.0, 1.0)) * 0.3183098733425140380859375);
highp float _2160 = (_1511 < 0.25) ? (_1511 * 4.0) : ((_1511 < 0.4000000059604644775390625) ? ((_1511 - 0.25) * 6.666666507720947265625 + 1.0) : min((_1511 - 0.4000000059604644775390625) * 5.0 + 2.0, 5.0));
highp float _2165 = clamp(_2123.y, 0.015625, 0.984375);
highp vec3 _2496;
if (_2160 < 1.0)
{
_2496 = textureLod(t21s1, vec2(_2123.x, clamp(_2123.y, 0.00390625, 0.99609375)), 0.0).xyz;
}
else
{
_2496 = textureLod(t22s1, vec3(_2123.x, _2165, floor(_2160) - 1.0), 0.0).xyz;
}
highp vec3 _2213 = mix(_2496, textureLod(t22s1, vec3(_2123.x, _2165, max(ceil(_2160) - 1.0, 0.0)), 0.0).xyz, vec3(fract(_2160)));
_2497 = (_2213 * _2213) * 4.0;
break;
}
highp float _2065 = _1511 * 0.85000002384185791015625 + 0.0500000007450580596923828125;
_2497 = ((mix(_192.low.xyz, _192.high.xyz, vec3(smoothstep((-_1511) * 0.60000002384185791015625 + (-0.3499999940395355224609375), _1511 * 0.60000002384185791015625 + 0.3499999940395355224609375, _1379.y))) + ((_192.left.xyz * smoothstep(0.86000001430511474609375 - _2065, _2065 * 0.3499999940395355224609375 + 0.920000016689300537109375, dot(_1664, vec3(-0.77469348907470703125, 0.48418343067169189453125, 0.40671408176422119140625)))) * ((-0.800000011920928955078125) * _1511 + 1.0))) + ((_192.right.xyz * smoothstep(0.930000007152557373046875 - _2065, _2065 * 0.3499999940395355224609375 + 0.9700000286102294921875, dot(_1664, vec3(0.914881527423858642578125, 0.3326841890811920166015625, 0.22872038185596466064453125)))) * ((-0.75) * _1511 + 1.0))) + ((_192.top.xyz * smoothstep(0.699999988079071044921875 - _2065, _2065 * 0.20000000298023223876953125 + 0.89999997615814208984375, _1379.y)) * ((-0.699999988079071044921875) * _1511 + 1.0));
break;
} while(false);
highp vec3 _1680 = ((_2497 * ((_1543 * _1376.x) + vec3(_1376.y))) * _1348.x) * _1660;
highp vec3 _1381 = _1347;
highp vec3 _2499;
do
{
if (_192.ray.w > 0.0)
{
highp vec3 _2220 = _1347;
highp vec2 _2312 = vec2(atan(_2220.x, -_2220.z) * 0.15915493667125701904296875 + 0.5, acos(clamp(_2220.y, -1.0, 1.0)) * 0.3183098733425140380859375);
highp float _2354 = clamp(_2312.y, 0.015625, 0.984375);
highp float _2361 = ceil(5.0);
highp vec3 _2498;
if (false)
{
_2498 = textureLod(t21s1, vec2(_2312.x, clamp(_2312.y, 0.00390625, 0.99609375)), 0.0).xyz;
}
else
{
highp float _2389 = floor(5.0);
_2498 = textureLod(t22s1, vec3(_2312.x, _2354, _2389 - 1.0), 0.0).xyz;
}
highp float _2400 = fract(5.0);
highp vec3 _2402 = mix(_2498, textureLod(t22s1, vec3(_2312.x, _2354, max(_2361 - 1.0, 0.0)), 0.0).xyz, vec3(_2400));
_2499 = (_2402 * _2402) * 4.0;
break;
}
_2499 = ((mix(_192.low.xyz, _192.high.xyz, vec3(smoothstep(-0.9500000476837158203125, 0.9500000476837158203125, _1381.y))) + ((_192.left.xyz * smoothstep(-0.040000021457672119140625, 1.23500001430511474609375, dot(_1347, vec3(-0.77469348907470703125, 0.48418343067169189453125, 0.40671408176422119140625)))) * 0.199999988079071044921875)) + ((_192.right.xyz * smoothstep(0.0299999713897705078125, 1.2850000858306884765625, dot(_1347, vec3(0.914881527423858642578125, 0.3326841890811920166015625, 0.22872038185596466064453125)))) * 0.25)) + ((_192.top.xyz * smoothstep(-0.2000000476837158203125, 1.0799999237060546875, _1381.y)) * 0.300000011920928955078125);
break;
} while(false);
highp float _2536;
if (_647.kind.z > 0.0)
{
_2536 = clamp(_1476 + dot(((_1595 * _1525) * _2495) * _192.beam.xyz + _1680, vec3(0.333000004291534423828125)), 0.0, 1.0);
}
else
{
_2536 = _1476;
}
highp vec3 _2410 = ((((_1548 * vec3(0.3183098733425140380859375) + _1595) * _1525) * _2495) * _192.beam.xyz + (((((_1548 * _2499) * _1348.x) * _1660) + _1680) + _2507)) * 0.660000026226043701171875;
_2537 = vec4(pow(clamp((_2410 * ((_2410 * 2.5099999904632568359375) + vec3(0.02999999932944774627685546875))) / (_2410 * ((_2410 * 2.4300000667572021484375) + vec3(0.589999973773956298828125)) + vec3(0.14000000059604644775390625)), vec3(0.0), vec3(1.0)), vec3(0.4545454680919647216796875)), _2536);
break;
} while(false);
if ((_1296 >= 1.0) || ((_192.lens.z / ((-_2480.z) * _192.lens.w + 1.0)) < ((_192.lens.z / ((-(((_647.kind.w > 0.0) && (_1315 < 1.0)) ? max(_1296, _1315) : _1296)) * _192.lens.w + 1.0)) + 0.00999999977648258209228515625)))
{
discard;
}
_entryPointOutput = _2537;
}

