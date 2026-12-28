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
} _188;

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
} _643;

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
highp vec3 _2287 = v_pos;
highp vec4 _2290 = v_color;
highp vec4 _2362;
do
{
highp vec4 _1194 = _643.color * vec4(v_color.xyz, _2290.w);
highp vec3 _1254 = normalize(_188.eye.xyz - v_pos);
highp vec3 _1196 = normalize(v_n);
highp vec3 _1197 = vec3(1.0, _643.surf.x, _643.surf.y);
if (_643.has.x > 0.0)
{
_1194 *= texture(t1s1, v_uv);
}
if (_643.kind.x > 0.0)
{
if ((_1194.w - _643.surf.z) < 0.0)
{
discard;
}
}
if (_643.has.z > 0.0)
{
_1197 *= texture(t3s1, v_uv).xyz;
}
highp vec3 _2332;
if (_643.has.w > 0.0)
{
_2332 = _643.glow.xyz * texture(t4s1, v_uv).xyz;
}
else
{
_2332 = _643.glow.xyz;
}
highp float _1325 = (_643.kind.z > 0.0) ? _1194.w : 1.0;
if (_643.kind.y > 0.0)
{
_2362 = vec4(pow(clamp(_1194.xyz + _2332, vec3(0.0), vec3(1.0)), vec3(0.4545454680919647216796875)), _1325);
break;
}
if (!gl_FrontFacing)
{
_1196 = -_1196;
}
if (_643.has.y > 0.0)
{
highp vec3 _1591 = dFdx(v_pos);
highp vec3 _1594 = dFdy(v_pos);
highp vec2 _1577 = dFdx(v_uv);
highp vec2 _1578 = dFdy(v_uv);
highp vec3 _1603 = cross(_1594, _1196);
highp vec3 _1606 = cross(_1196, _1591);
highp vec3 _1615 = (_1603 * _1577.x) + (_1606 * _1578.x);
highp vec3 _1624 = (_1603 * _1577.y) + (_1606 * _1578.y);
highp float _1631 = max(dot(_1615, _1615), dot(_1624, _1624));
highp vec3 _2312;
if (_1631 > 0.0)
{
highp vec2 _1647 = ((texture(t2s1, v_uv).xy * 2.0) - vec2(1.00391995906829833984375)) * _643.glow.w;
highp vec2 _1584 = _1647;
highp float _1664 = inversesqrt(_1631) * float((dot(cross(_1591, _1594), _1196) < 0.0) ? (-1) : 1);
_2312 = normalize((((_1615 * _1664) * _1584.x) - ((_1624 * _1664) * _1584.y)) + (_1196 * sqrt(clamp(1.0 - dot(_1647, _1647), 0.0, 1.0))));
}
else
{
_2312 = _1196;
}
_1196 = _2312;
}
highp float _1360 = clamp(_1197.y, 0.04500000178813934326171875, 1.0);
highp float _1363 = clamp(_1197.z, 0.0, 1.0);
highp vec3 _1370 = normalize(_1254 + _188.sun.xyz);
highp float _1374 = clamp(dot(_1196, _188.sun.xyz), 0.0, 1.0);
highp float _1379 = clamp(dot(_1196, _1254), 0.0, 1.0) + 0.001000000047497451305389404296875;
highp float _1383 = clamp(dot(_1196, _1370), 0.0, 1.0);
highp vec3 _1392 = mix(vec3(0.039999999105930328369140625), _1194.xyz, vec3(_1363));
highp vec3 _1397 = _1194.xyz * (1.0 - _1363);
highp float _1401 = max(_1360 * _1360, 0.00999999977648258209228515625);
highp float _1406 = _1401 * 0.5;
highp float _1413 = (_1383 * _1383) * (_1401 * _1401 + (-1.0)) + 1.0;
highp vec3 _1444 = (_1392 + ((vec3(1.0) - _1392) * pow(1.0 - clamp(dot(_1254, _1370), 0.0, 1.0), 5.0))) * ((((_1401 * _1401) / ((3.1415927410125732421875 * _1413) * _1413)) * 0.25) / ((_1374 * ((-_1401) * 0.5 + 1.0) + _1406) * (_1379 * ((-_1401) * 0.5 + 1.0) + _1406)));
highp vec3 _2320;
if (_1374 > 0.0)
{
highp float _1455 = _188.soft.x * 0.3499999940395355224609375;
highp float _2319;
do
{
highp vec4 _1708 = _188.light * vec4(v_pos + (_1196 * 0.01200000010430812835693359375), 1.0);
highp vec4 _1687 = _1708;
highp vec2 _1713 = _1708.xy * vec2(0.5, -0.5) + vec2(0.5);
highp float _1716 = fract(sin(dot(gl_FragCoord.xy, vec2(12.98980045318603515625, 78.233001708984375))) * 43758.546875) * 6.283185482025146484375;
if (any(lessThan(_1713, vec2(0.0))) || any(greaterThan(_1713, vec2(1.0))))
{
_2319 = 1.0;
break;
}
highp float _2317;
if (_188.soft.w > 0.0)
{
highp float _2314;
_2314 = 0.0;
highp float _1768;
for (int _2313 = 7; _2313 < 48; _2314 = _1768, _2313 += 5)
{
highp float _1739 = float(_2313) * 2.3999631404876708984375 + _1716;
highp float _1761 = _1687.z - 0.00200000009499490261077880859375;
_1768 = _2314 + textureLod(t5s2, vec3(vec3(_1713 + (vec2(cos(_1739), sin(_1739)) * (sqrt((float(_2313) + 0.5) * 0.02083333395421504974365234375) * _1455)), _1761).xy, _1761), 0.0);
}
if ((_2314 < 0.001000000047497451305389404296875) || (_2314 > 8.99899959564208984375))
{
_2319 = _2314 * 0.111111111938953399658203125;
break;
}
_2317 = _2314;
}
else
{
_2317 = 0.0;
}
highp float _2316;
_2316 = _2317;
highp float _2363;
for (uint _2315 = 0u; _2315 < 48u; _2316 = _2363, _2315++)
{
if (((_188.soft.w > 0.0) && (_2315 >= 7u)) && ((_2315 % 5u) == 2u))
{
_2363 = _2316;
continue;
}
highp float _1804 = float(_2315) * 2.3999631404876708984375 + _1716;
highp float _1826 = _1687.z - 0.00200000009499490261077880859375;
_2363 = _2316 + textureLod(t5s2, vec3(vec3(_1713 + (vec2(cos(_1804), sin(_1804)) * (sqrt((float(_2315) + 0.5) * 0.02083333395421504974365234375) * _1455)), _1826).xy, _1826), 0.0);
}
_2319 = _2316 * 0.02083333395421504974365234375;
break;
} while(false);
highp vec3 _1875 = textureLod(t23s3, vec2(dot(v_pos, _188.sunny_x.xyz) + _188.sunny_x.w, dot(v_pos, _188.sunny_y.xyz) + _188.sunny_y.w), 0.0).xyz;
bvec3 _1876 = bvec3(_188.ray.w > 0.0);
_2320 = vec3(_1876.x ? _1875.x : vec3(1.0).x, _1876.y ? _1875.y : vec3(1.0).y, _1876.z ? _1875.z : vec3(1.0).z) * _2319;
}
else
{
_2320 = vec3(0.0);
}
highp vec4 _1480 = (vec4(-1.0, -0.0274999998509883880615234375, -0.572000026702880859375, 0.02199999988079071044921875) * _1360) + vec4(1.0, 0.0425000004470348358154296875, 1.03999996185302734375, -0.039999999105930328369140625);
highp vec4 _1223 = _1480;
highp vec2 _1225 = (vec2(-1.03999996185302734375, 1.03999996185302734375) * (min(_1223.x * _1223.x, exp2((-9.27999973297119140625) * _1379)) * _1223.x + _1223.y)) + _1480.zw;
highp float _1509 = mix(0.550000011920928955078125, 1.0, smoothstep(0.0, 0.5, _2287.y + clamp(_1196.y + 0.20000000298023223876953125, 0.0, 1.0)));
highp vec3 _1513 = reflect(-_1254, _1196);
highp vec3 _1228 = _1513;
highp vec3 _2322;
do
{
if (_188.ray.w > 0.0)
{
highp vec3 _1880 = _1513;
highp vec2 _1972 = vec2(atan(_1880.x, -_1880.z) * 0.15915493667125701904296875 + 0.5, acos(clamp(_1880.y, -1.0, 1.0)) * 0.3183098733425140380859375);
highp float _2009 = (_1360 < 0.25) ? (_1360 * 4.0) : ((_1360 < 0.4000000059604644775390625) ? ((_1360 - 0.25) * 6.666666507720947265625 + 1.0) : min((_1360 - 0.4000000059604644775390625) * 5.0 + 2.0, 5.0));
highp float _2014 = clamp(_1972.y, 0.015625, 0.984375);
highp vec3 _2321;
if (_2009 < 1.0)
{
_2321 = textureLod(t21s1, vec2(_1972.x, clamp(_1972.y, 0.00390625, 0.99609375)), 0.0).xyz;
}
else
{
_2321 = textureLod(t22s1, vec3(_1972.x, _2014, floor(_2009) - 1.0), 0.0).xyz;
}
highp vec3 _2062 = mix(_2321, textureLod(t22s1, vec3(_1972.x, _2014, max(ceil(_2009) - 1.0, 0.0)), 0.0).xyz, vec3(fract(_2009)));
_2322 = (_2062 * _2062) * 4.0;
break;
}
highp float _1914 = _1360 * 0.85000002384185791015625 + 0.0500000007450580596923828125;
_2322 = ((mix(_188.low.xyz, _188.high.xyz, vec3(smoothstep((-_1360) * 0.60000002384185791015625 + (-0.3499999940395355224609375), _1360 * 0.60000002384185791015625 + 0.3499999940395355224609375, _1228.y))) + ((_188.left.xyz * smoothstep(0.86000001430511474609375 - _1914, _1914 * 0.3499999940395355224609375 + 0.920000016689300537109375, dot(_1513, vec3(-0.77469348907470703125, 0.48418343067169189453125, 0.40671408176422119140625)))) * ((-0.800000011920928955078125) * _1360 + 1.0))) + ((_188.right.xyz * smoothstep(0.930000007152557373046875 - _1914, _1914 * 0.3499999940395355224609375 + 0.9700000286102294921875, dot(_1513, vec3(0.914881527423858642578125, 0.3326841890811920166015625, 0.22872038185596466064453125)))) * ((-0.75) * _1360 + 1.0))) + ((_188.top.xyz * smoothstep(0.699999988079071044921875 - _1914, _1914 * 0.20000000298023223876953125 + 0.89999997615814208984375, _1228.y)) * ((-0.699999988079071044921875) * _1360 + 1.0));
break;
} while(false);
highp vec3 _1529 = ((_2322 * ((_1392 * _1225.x) + vec3(_1225.y))) * _1197.x) * _1509;
highp vec3 _1230 = _1196;
highp vec3 _2324;
do
{
if (_188.ray.w > 0.0)
{
highp vec3 _2069 = _1196;
highp vec2 _2161 = vec2(atan(_2069.x, -_2069.z) * 0.15915493667125701904296875 + 0.5, acos(clamp(_2069.y, -1.0, 1.0)) * 0.3183098733425140380859375);
highp float _2203 = clamp(_2161.y, 0.015625, 0.984375);
highp float _2210 = ceil(5.0);
highp vec3 _2323;
if (false)
{
_2323 = textureLod(t21s1, vec2(_2161.x, clamp(_2161.y, 0.00390625, 0.99609375)), 0.0).xyz;
}
else
{
highp float _2238 = floor(5.0);
_2323 = textureLod(t22s1, vec3(_2161.x, _2203, _2238 - 1.0), 0.0).xyz;
}
highp float _2249 = fract(5.0);
highp vec3 _2251 = mix(_2323, textureLod(t22s1, vec3(_2161.x, _2203, max(_2210 - 1.0, 0.0)), 0.0).xyz, vec3(_2249));
_2324 = (_2251 * _2251) * 4.0;
break;
}
_2324 = ((mix(_188.low.xyz, _188.high.xyz, vec3(smoothstep(-0.9500000476837158203125, 0.9500000476837158203125, _1230.y))) + ((_188.left.xyz * smoothstep(-0.040000021457672119140625, 1.23500001430511474609375, dot(_1196, vec3(-0.77469348907470703125, 0.48418343067169189453125, 0.40671408176422119140625)))) * 0.199999988079071044921875)) + ((_188.right.xyz * smoothstep(0.0299999713897705078125, 1.2850000858306884765625, dot(_1196, vec3(0.914881527423858642578125, 0.3326841890811920166015625, 0.22872038185596466064453125)))) * 0.25)) + ((_188.top.xyz * smoothstep(-0.2000000476837158203125, 1.0799999237060546875, _1230.y)) * 0.300000011920928955078125);
break;
} while(false);
highp float _2361;
if (_643.kind.z > 0.0)
{
_2361 = clamp(_1325 + dot(((_1444 * _1374) * _2320) * _188.beam.xyz + _1529, vec3(0.333000004291534423828125)), 0.0, 1.0);
}
else
{
_2361 = _1325;
}
highp vec3 _2259 = ((((_1397 * vec3(0.3183098733425140380859375) + _1444) * _1374) * _2320) * _188.beam.xyz + (((((_1397 * _2324) * _1197.x) * _1509) + _1529) + _2332)) * 0.660000026226043701171875;
_2362 = vec4(pow(clamp((_2259 * ((_2259 * 2.5099999904632568359375) + vec3(0.02999999932944774627685546875))) / (_2259 * ((_2259 * 2.4300000667572021484375) + vec3(0.589999973773956298828125)) + vec3(0.14000000059604644775390625)), vec3(0.0), vec3(1.0)), vec3(0.4545454680919647216796875)), _2361);
break;
} while(false);
_entryPointOutput = _2362;
}

