#version 300 es
precision mediump float;
precision highp int;

float _9110;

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
} _263;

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
} _902;

uniform highp sampler2D t1s1;
uniform highp sampler2D t3s1;
uniform highp sampler2D t4s1;
uniform highp sampler2D t8s1;
uniform highp sampler2D t2s1;
uniform highp sampler2D t12s15;
uniform highp sampler2D t13s15;
uniform highp sampler2D t10s15;
uniform highp sampler2D t16s15;
uniform highp sampler2D t9s3;
uniform highp sampler2DArray t22s1;
uniform highp sampler2D t21s1;
uniform highp sampler2D t17s3;
uniform highp sampler2D t7s3;
uniform highp sampler2DShadow t5s2;
uniform highp sampler2D t6s3;
uniform highp sampler2D t14s3;
uniform highp sampler2D t23s3;

in highp vec3 v_pos;
in highp vec3 v_n;
in highp vec2 v_uv;
in highp vec4 v_color;
layout(location = 0) out highp vec4 _entryPointOutput;

void main()
{
highp vec3 _3008 = normalize(_263.eye.xyz - v_pos);
highp vec3 _3011 = normalize(v_n);
highp vec4 _3016 = _902.color * v_color;
highp vec3 _2883 = vec3(1.0, _902.surf.x, _902.surf.y);
highp vec4 _8438;
if (_902.has.x > 0.0)
{
_8438 = _3016 * texture(t1s1, v_uv);
}
else
{
_8438 = _3016;
}
if (_902.has.z > 0.0)
{
_2883 *= texture(t3s1, v_uv).xyz;
}
highp vec3 _8708;
if (_902.has.w > 0.0)
{
_8708 = _902.glow.xyz * texture(t4s1, v_uv).xyz;
}
else
{
_8708 = _902.glow.xyz;
}
highp float _8327;
if (_902.glass.w > 0.0)
{
_8327 = _902.glass.x * texture(t8s1, v_uv).x;
}
else
{
_8327 = _902.glass.x;
}
highp vec3 _8322;
if (!gl_FrontFacing)
{
_8322 = -_3011;
}
else
{
_8322 = _3011;
}
highp vec3 _8324;
if (_902.has.y > 0.0)
{
highp vec3 _3964 = dFdx(v_pos);
highp vec3 _3967 = dFdy(v_pos);
highp vec2 _3950 = dFdx(v_uv);
highp vec2 _3951 = dFdy(v_uv);
highp vec3 _3976 = cross(_3967, _8322);
highp vec3 _3979 = cross(_8322, _3964);
highp vec3 _3988 = (_3976 * _3950.x) + (_3979 * _3951.x);
highp vec3 _3997 = (_3976 * _3950.y) + (_3979 * _3951.y);
highp float _4004 = max(dot(_3988, _3988), dot(_3997, _3997));
highp vec3 _8323;
if (_4004 > 0.0)
{
highp vec2 _4020 = ((texture(t2s1, v_uv).xy * 2.0) - vec2(1.00391995906829833984375)) * _902.glow.w;
highp vec2 _3957 = _4020;
highp float _4037 = inversesqrt(_4004) * float((dot(cross(_3964, _3967), _8322) < 0.0) ? (-1) : 1);
_8323 = normalize((((_3988 * _4037) * _3957.x) - ((_3997 * _4037) * _3957.y)) + (_8322 * sqrt(clamp(1.0 - dot(_4020, _4020), 0.0, 1.0))));
}
else
{
_8323 = _8322;
}
_8324 = _8323;
}
else
{
_8324 = _8322;
}
highp vec3 _3105 = normalize(_8324 + (_3008 * max(0.0199999995529651641845703125 - dot(_8324, _3008), 0.0)));
highp float _3108 = clamp(_2883.y, 0.04500000178813934326171875, 1.0);
highp float _3111 = clamp(_2883.z, 0.0, 1.0);
highp float _3113 = 1.0 - _3111;
highp float _3122 = ((_902.glass.y - 1.0) * 0.02500000037252902984619140625) * _902.glass.z;
highp vec3 _2892 = max(vec3(_902.glass.y) + vec3(-_3122, 0.0, _3122), vec3(1.0));
highp vec3 _3142 = refract(-_3008, _3105, 1.0 / _2892.y);
highp float _3157 = (_263.pane.x > 0.0) ? (fract(sin(dot(gl_FragCoord.xy + vec2(_263.pane.x * 17.0), vec2(12.98980045318603515625, 78.233001708984375))) * 43758.546875) * 0.980000019073486328125 + 0.0199999995529651641845703125) : 1.0;
highp float _8334;
highp vec3 _8357;
highp vec3 _8849;
if (_902.inside.x > 0.0)
{
highp float _3169 = _902.inside.z / float((_263.pane.x > 0.0) ? 24 : 12);
highp float _8333;
highp float _8859;
_8859 = 0.0;
_8333 = 0.0;
highp float _3185;
bool _8862;
highp float _8863;
int _8329 = 0;
bool _8330 = false;
for (; (_8329 < 24) && (!_8330); _8859 = _3185, _8333 = _8863, _8330 = _8862, _8329++)
{
_3185 = _3169 * ((_8329 == 0) ? _3157 : 1.0) + _8333;
highp vec4 _4075 = _263.view * vec4(v_pos + (_3142 * _3185), 1.0);
highp vec4 _4065 = _4075;
highp vec3 _4089 = vec3((_4075.xy / vec2(_4065.w)) * vec2(0.5, -0.5) + vec2(0.5), _4065.w);
highp vec3 _2903 = _4089;
highp vec4 _3216 = texelFetch(t12s15, ivec3(ivec2(_4089.xy * _263.lens.xy), 0).xy, 0);
highp float _3217 = _3216.x;
if ((_3217 >= 1.0) || (_2903.z > (_263.lens.z / ((-_3217) * _263.lens.w + 1.0))))
{
_8863 = _8333;
_8862 = true;
}
else
{
_8863 = _3185;
_8862 = _8330;
}
}
highp float _8332;
_8332 = _8333;
highp float _8864;
highp float _9006;
int _8331 = 0;
highp float _8858 = _8859;
for (; _8331 < 9; _8858 = _9006, _8332 = _8864, _8331++)
{
highp float _3242 = (_8332 + _8858) * 0.5;
highp vec4 _4110 = _263.view * vec4(v_pos + (_3142 * _3242), 1.0);
highp vec4 _4100 = _4110;
highp vec3 _4124 = vec3((_4110.xy / vec2(_4100.w)) * vec2(0.5, -0.5) + vec2(0.5), _4100.w);
highp vec3 _2909 = _4124;
highp vec4 _3273 = texelFetch(t12s15, ivec3(ivec2(_4124.xy * _263.lens.xy), 0).xy, 0);
highp float _3274 = _3273.x;
if ((_3274 >= 1.0) || (_2909.z > (_263.lens.z / ((-_3274) * _263.lens.w + 1.0))))
{
_9006 = _3242;
_8864 = _8332;
}
else
{
_9006 = _8858;
_8864 = _3242;
}
}
highp vec3 _3298 = v_pos + (_3142 * _8332);
highp vec4 _4145 = _263.view * vec4(_3298, 1.0);
highp vec4 _4135 = _4145;
highp vec3 _3325 = texelFetch(t13s15, ivec3(ivec2(vec3((_4145.xy / vec2(_4135.w)) * vec2(0.5, -0.5) + vec2(0.5), _9110).xy * _263.lens.xy), 0).xy, 0).xyz;
highp vec3 _3331 = normalize(_3325);
bvec3 _3333 = bvec3(dot(_3325, _3325) > 0.25);
highp vec3 _3334 = vec3(_3333.x ? _3331.x : _3142.x, _3333.y ? _3331.y : _3142.y, _3333.z ? _3331.z : _3142.z);
highp vec3 _8850;
if (dot(_3334, _3142) > 0.0)
{
_8850 = -_3334;
}
else
{
_8850 = _3334;
}
_8849 = _8850;
_8357 = _3298;
_8334 = _8332;
}
else
{
highp float _8336;
highp vec3 _8359;
highp vec3 _8851;
if (_902.inside.y > 0.0)
{
_8851 = _3105;
_8359 = v_pos + (_3142 * _902.inside.y);
_8336 = _902.inside.y;
}
else
{
_8851 = -_3105;
_8359 = v_pos;
_8336 = 0.0;
}
_8849 = _8851;
_8357 = _8359;
_8334 = _8336;
}
bool _3361 = _902.inside.w > 0.0;
highp float _3368 = (_3108 > 0.0599999986588954925537109375) ? ((_3108 * _3108) * 0.550000011920928955078125) : 0.0;
highp vec4 _2918 = vec4(0.0);
highp float _8348;
if (_3361 && (_902.inside.x > 0.0))
{
highp vec4 _4342 = _263.view * vec4(v_pos + (_3142 * _8334), 1.0);
highp vec4 _4332 = _4342;
highp vec4 _4367 = _263.view * vec4(v_pos, 1.0);
highp vec4 _4357 = _4367;
int _4227 = clamp(int(length((vec3((_4342.xy / vec2(_4332.w)) * vec2(0.5, -0.5) + vec2(0.5), _9110).xy - vec3((_4367.xy / vec2(_4357.w)) * vec2(0.5, -0.5) + vec2(0.5), _9110).xy) * _263.lens.xy)) + 1, 8, 128);
highp float _4231 = _8334 / float(_4227);
highp vec4 _4382 = _263.view * vec4(v_pos, 1.0);
highp vec4 _4192 = vec4(0.0);
highp float _4326;
int _8337 = 0;
highp float _8338 = _4382.w;
for (; (_8337 < _4227) && (_4192.z == 0.0); _8338 = _4326, _8337++)
{
highp vec4 _4417 = _263.view * vec4(v_pos + ((_3142 * _4231) * (float(_8337) + _3157)), 1.0);
highp vec4 _4407 = _4417;
highp vec3 _4431 = vec3((_4417.xy / vec2(_4407.w)) * vec2(0.5, -0.5) + vec2(0.5), _4407.w);
highp vec3 _4194 = _4431;
if ((any(lessThan(_4431.xy, vec2(0.0))) || any(greaterThanEqual(_4431.xy, vec2(1.0)))) || (_4194.z < _263.lens.z))
{
break;
}
highp vec3 _4196 = _4431;
ivec3 _4449 = ivec3(ivec2(_4431.xy * _263.lens.xy), 0);
ivec3 _4432 = _4449;
highp float _4494 = _263.lens.z / ((-texelFetch(t10s15, _4449.xy, _4432.z).x) * _263.lens.w + 1.0);
highp vec4 _4463 = texelFetch(t16s15, _4449.xy, _4432.z);
highp float _4464 = _4463.x;
if ((_4196.z > _4494) && ((_4196.z < (((_4464 < 1.0) ? (_263.lens.z / ((-_4464) * _263.lens.w + 1.0)) : _4494) + 0.02999999932944774627685546875)) || (_8338 < _4494)))
{
highp float _4281 = float(_8337) + _3157;
highp float _4286 = max(_4231 * _4281 + (-_4231), 0.0);
highp float _8340;
_8340 = _4231 * _4281;
highp float _8865;
highp float _8867;
int _8339 = 0;
highp float _8343 = _4286;
for (; _8339 < 7; _8343 = _8867, _8340 = _8865, _8339++)
{
highp float _4295 = (_8343 + _8340) * 0.5;
highp vec4 _4515 = _263.view * vec4(v_pos + (_3142 * _4295), 1.0);
highp vec4 _4505 = _4515;
highp vec3 _4529 = vec3((_4515.xy / vec2(_4505.w)) * vec2(0.5, -0.5) + vec2(0.5), _4505.w);
highp vec3 _4203 = _4529;
ivec3 _4547 = ivec3(ivec2(_4529.xy * _263.lens.xy), 0);
ivec3 _4530 = _4547;
highp float _4592 = _263.lens.z / ((-texelFetch(t10s15, _4547.xy, _4530.z).x) * _263.lens.w + 1.0);
highp vec4 _4561 = texelFetch(t16s15, _4547.xy, _4530.z);
highp float _4562 = _4561.x;
if ((_4203.z > _4592) && ((_4203.z < (((_4562 < 1.0) ? (_263.lens.z / ((-_4562) * _263.lens.w + 1.0)) : _4592) + 0.02999999932944774627685546875)) || (_8338 < _4592)))
{
_8867 = _8343;
_8865 = _4295;
}
else
{
_8867 = _4295;
_8865 = _8340;
}
}
highp vec4 _4613 = _263.view * vec4(v_pos + (_3142 * _8340), 1.0);
highp vec4 _4603 = _4613;
_4192 = vec4((_4613.xy / vec2(_4603.w)) * vec2(0.5, -0.5) + vec2(0.5), 1.0, _8340);
}
_4326 = _4194.z;
}
_2918 = _4192;
highp float _8349;
if (_2918.z > 0.0)
{
_8349 = _2918.w;
}
else
{
_8349 = _8334;
}
_8348 = _8349;
}
else
{
_8348 = _8334;
}
highp vec3 _2924 = vec3(0.0);
highp vec3 _2926[3];
for (int _8346 = 0; _8346 < 3; _8346++)
{
highp vec3 _3404 = refract(-_3008, _3105, 1.0 / _2892[_8346]);
highp vec3 _4634 = refract(_3404, _8849, _2892[_8346]);
highp vec3 _4642 = reflect(_3404, _8849);
bvec3 _4643 = bvec3(dot(_4634, _4634) > 0.0);
highp vec3 _4644 = vec3(_4643.x ? _4634.x : _4642.x, _4643.y ? _4634.y : _4642.y, _4643.z ? _4634.z : _4642.z);
highp vec3 _3411 = -_3008;
bvec3 _3412 = bvec3(_8348 > 0.0);
_2926[_8346] = vec3(_3412.x ? _4644.x : _3411.x, _3412.y ? _4644.y : _3411.y, _3412.z ? _4644.z : _3411.z);
}
bool _3427 = (_3368 > 0.0) && (dot(_2926[1], -_3008) > 0.89999997615814208984375);
highp vec4 _2931[3];
if (_2918.z > 0.0)
{
highp vec4 _3437 = vec4(_2918.xyz, 0.0);
_2931[2] = _3437;
_2931[1] = _3437;
_2931[0] = _3437;
}
else
{
if (_8348 <= 0.0)
{
highp vec4 _3454 = vec4(gl_FragCoord.xy / _263.lens.xy, 1.0, 0.0);
_2931[2] = _3454;
_2931[1] = _3454;
_2931[0] = _3454;
}
else
{
highp vec3 _4646 = _8357;
highp vec3 _4647 = _2926[1];
highp vec3 _8367;
do
{
if (_263.ray.w > 0.0)
{
_8367 = _4646 + (_2926[1] * clamp(min((_4647.y < (-0.001000000047497451305389404296875)) ? ((-_4646.y) / _4647.y) : 30.0, (_4647.z < (-0.001000000047497451305389404296875)) ? (((-_263.around_.y) - _4646.z) / _4647.z) : 30.0), 0.0, 30.0));
break;
}
for (int _8366 = 0; _8366 < 24; _8366++)
{
highp float _4845 = length(_4646.xz);
highp float _4866 = (_4646.y < 4.0) ? ((_4845 < 5.0) ? _4646.y : (4.0 - length(vec2(_4845 - 5.0, 4.0 - _4646.y)))) : (_263.soft.z - _4845);
if (_4866 < 0.00200000009499490261077880859375)
{
break;
}
_4646 += (_2926[1] * _4866);
}
_8367 = _4646;
break;
} while(false);
highp vec4 _4893 = _263.view * vec4(_8367, 1.0);
highp vec4 _4883 = _4893;
highp vec3 _4907 = vec3((_4893.xy / vec2(_4883.w)) * vec2(0.5, -0.5) + vec2(0.5), _4883.w);
highp vec3 _4648 = _4907;
highp vec4 _4650 = vec4(0.0);
if (_3361)
{
highp float _4670 = min(length(_8367 - _8357), 3.5);
highp vec4 _5065 = _263.view * vec4(_8357 + (_2926[1] * _4670), 1.0);
highp vec4 _5055 = _5065;
highp vec4 _5090 = _263.view * vec4(_8357, 1.0);
highp vec4 _5080 = _5090;
int _4950 = clamp(int(length((vec3((_5065.xy / vec2(_5055.w)) * vec2(0.5, -0.5) + vec2(0.5), _9110).xy - vec3((_5090.xy / vec2(_5080.w)) * vec2(0.5, -0.5) + vec2(0.5), _9110).xy) * _263.lens.xy)) + 1, 8, 128);
highp float _4954 = _4670 / float(_4950);
highp vec4 _5105 = _263.view * vec4(_8357, 1.0);
highp vec4 _4915 = vec4(0.0);
highp float _5049;
int _8368 = 0;
highp float _8369 = _5105.w;
for (; (_8368 < _4950) && (_4915.z == 0.0); _8369 = _5049, _8368++)
{
highp vec4 _5140 = _263.view * vec4(_8357 + ((_2926[1] * _4954) * (float(_8368) + _3157)), 1.0);
highp vec4 _5130 = _5140;
highp vec3 _5154 = vec3((_5140.xy / vec2(_5130.w)) * vec2(0.5, -0.5) + vec2(0.5), _5130.w);
highp vec3 _4917 = _5154;
if ((any(lessThan(_5154.xy, vec2(0.0))) || any(greaterThanEqual(_5154.xy, vec2(1.0)))) || (_4917.z < _263.lens.z))
{
break;
}
highp vec3 _4919 = _5154;
ivec3 _5172 = ivec3(ivec2(_5154.xy * _263.lens.xy), 0);
ivec3 _5155 = _5172;
highp float _5217 = _263.lens.z / ((-texelFetch(t10s15, _5172.xy, _5155.z).x) * _263.lens.w + 1.0);
highp vec4 _5186 = texelFetch(t16s15, _5172.xy, _5155.z);
highp float _5187 = _5186.x;
if ((_4919.z > _5217) && ((_4919.z < (((_5187 < 1.0) ? (_263.lens.z / ((-_5187) * _263.lens.w + 1.0)) : _5217) + 0.02999999932944774627685546875)) || (_8369 < _5217)))
{
highp float _5004 = float(_8368) + _3157;
highp float _5009 = max(_4954 * _5004 + (-_4954), 0.0);
highp float _8371;
_8371 = _4954 * _5004;
highp float _8869;
highp float _8871;
int _8370 = 0;
highp float _8374 = _5009;
for (; _8370 < 7; _8374 = _8871, _8371 = _8869, _8370++)
{
highp float _5018 = (_8374 + _8371) * 0.5;
highp vec4 _5238 = _263.view * vec4(_8357 + (_2926[1] * _5018), 1.0);
highp vec4 _5228 = _5238;
highp vec3 _5252 = vec3((_5238.xy / vec2(_5228.w)) * vec2(0.5, -0.5) + vec2(0.5), _5228.w);
highp vec3 _4926 = _5252;
ivec3 _5270 = ivec3(ivec2(_5252.xy * _263.lens.xy), 0);
ivec3 _5253 = _5270;
highp float _5315 = _263.lens.z / ((-texelFetch(t10s15, _5270.xy, _5253.z).x) * _263.lens.w + 1.0);
highp vec4 _5284 = texelFetch(t16s15, _5270.xy, _5253.z);
highp float _5285 = _5284.x;
if ((_4926.z > _5315) && ((_4926.z < (((_5285 < 1.0) ? (_263.lens.z / ((-_5285) * _263.lens.w + 1.0)) : _5315) + 0.02999999932944774627685546875)) || (_8369 < _5315)))
{
_8871 = _8374;
_8869 = _5018;
}
else
{
_8871 = _5018;
_8869 = _8371;
}
}
highp vec4 _5336 = _263.view * vec4(_8357 + (_2926[1] * _8371), 1.0);
highp vec4 _5326 = _5336;
_4915 = vec4((_5336.xy / vec2(_5326.w)) * vec2(0.5, -0.5) + vec2(0.5), 1.0, _8371);
}
_5049 = _4917.z;
}
_4650 = _4915;
}
bool _4690 = ((_4648.z > _263.lens.z) && all(greaterThan(_4907.xy, vec2(0.001000000047497451305389404296875)))) && all(lessThan(_4907.xy, vec2(0.999000012874603271484375)));
bool _8377;
if (((_4690 && _3361) && (!_3427)) && (_4650.z == 0.0))
{
ivec3 _4711 = ivec3(ivec2(_4907.xy * _263.lens.xy), 0);
ivec3 _4656 = _4711;
_8377 = min(texelFetch(t10s15, _4711.xy, _4656.z).x, min(min(texelFetch(t10s15, (_4711 + ivec3(2, 0, 0)).xy, (_4711 + ivec3(2, 0, 0)).z).x, texelFetch(t10s15, (_4711 - ivec3(2, 0, 0)).xy, (_4711 - ivec3(2, 0, 0)).z).x), min(texelFetch(t10s15, (_4711 + ivec3(0, 2, 0)).xy, (_4711 + ivec3(0, 2, 0)).z).x, texelFetch(t10s15, (_4711 - ivec3(0, 2, 0)).xy, (_4711 - ivec3(0, 2, 0)).z).x))) >= 1.0;
}
else
{
_8377 = _4690;
}
highp vec4 _4779 = vec4(_4650.xyz, 0.0);
highp vec2 _4782 = _4907.xy;
bvec2 _4783 = bvec2(_8377);
highp vec4 _4789 = vec4(vec2(_4783.x ? _4782.x : vec2(0.0).x, _4783.y ? _4782.y : vec2(0.0).y), float(_8377), 1.0);
bvec4 _4790 = bvec4(_4650.z > 0.0);
_2924.y = (_4650.z > 0.0) ? _4650.w : length(_8367 - _8357);
_2931[1] = vec4(_4790.x ? _4779.x : _4789.x, _4790.y ? _4779.y : _4789.y, _4790.z ? _4779.z : _4789.z, _4790.w ? _4779.w : _4789.w);
if (_263.pane.x > 0.0)
{
highp vec3 _5352 = _8357;
highp vec3 _5353 = _2926[0];
highp vec3 _8391;
do
{
if (_263.ray.w > 0.0)
{
_8391 = _5352 + (_2926[0] * clamp(min((_5353.y < (-0.001000000047497451305389404296875)) ? ((-_5352.y) / _5353.y) : 30.0, (_5353.z < (-0.001000000047497451305389404296875)) ? (((-_263.around_.y) - _5352.z) / _5353.z) : 30.0), 0.0, 30.0));
break;
}
for (int _8390 = 0; _8390 < 24; _8390++)
{
highp float _5551 = length(_5352.xz);
highp float _5572 = (_5352.y < 4.0) ? ((_5551 < 5.0) ? _5352.y : (4.0 - length(vec2(_5551 - 5.0, 4.0 - _5352.y)))) : (_263.soft.z - _5551);
if (_5572 < 0.00200000009499490261077880859375)
{
break;
}
_5352 += (_2926[0] * _5572);
}
_8391 = _5352;
break;
} while(false);
highp vec4 _5599 = _263.view * vec4(_8391, 1.0);
highp vec4 _5589 = _5599;
highp vec3 _5613 = vec3((_5599.xy / vec2(_5589.w)) * vec2(0.5, -0.5) + vec2(0.5), _5589.w);
highp vec3 _5354 = _5613;
highp vec4 _5356 = vec4(0.0);
if (_3361)
{
highp float _5376 = min(length(_8391 - _8357), 3.5);
highp vec4 _5771 = _263.view * vec4(_8357 + (_2926[0] * _5376), 1.0);
highp vec4 _5761 = _5771;
highp vec4 _5796 = _263.view * vec4(_8357, 1.0);
highp vec4 _5786 = _5796;
int _5656 = clamp(int(length((vec3((_5771.xy / vec2(_5761.w)) * vec2(0.5, -0.5) + vec2(0.5), _9110).xy - vec3((_5796.xy / vec2(_5786.w)) * vec2(0.5, -0.5) + vec2(0.5), _9110).xy) * _263.lens.xy)) + 1, 8, 128);
highp float _5660 = _5376 / float(_5656);
highp vec4 _5811 = _263.view * vec4(_8357, 1.0);
highp vec4 _5621 = vec4(0.0);
highp float _5755;
int _8392 = 0;
highp float _8393 = _5811.w;
for (; (_8392 < _5656) && (_5621.z == 0.0); _8393 = _5755, _8392++)
{
highp vec4 _5846 = _263.view * vec4(_8357 + ((_2926[0] * _5660) * (float(_8392) + _3157)), 1.0);
highp vec4 _5836 = _5846;
highp vec3 _5860 = vec3((_5846.xy / vec2(_5836.w)) * vec2(0.5, -0.5) + vec2(0.5), _5836.w);
highp vec3 _5623 = _5860;
if ((any(lessThan(_5860.xy, vec2(0.0))) || any(greaterThanEqual(_5860.xy, vec2(1.0)))) || (_5623.z < _263.lens.z))
{
break;
}
highp vec3 _5625 = _5860;
ivec3 _5878 = ivec3(ivec2(_5860.xy * _263.lens.xy), 0);
ivec3 _5861 = _5878;
highp float _5923 = _263.lens.z / ((-texelFetch(t10s15, _5878.xy, _5861.z).x) * _263.lens.w + 1.0);
highp vec4 _5892 = texelFetch(t16s15, _5878.xy, _5861.z);
highp float _5893 = _5892.x;
if ((_5625.z > _5923) && ((_5625.z < (((_5893 < 1.0) ? (_263.lens.z / ((-_5893) * _263.lens.w + 1.0)) : _5923) + 0.02999999932944774627685546875)) || (_8393 < _5923)))
{
highp float _5710 = float(_8392) + _3157;
highp float _5715 = max(_5660 * _5710 + (-_5660), 0.0);
highp float _8395;
_8395 = _5660 * _5710;
highp float _8873;
highp float _8875;
int _8394 = 0;
highp float _8398 = _5715;
for (; _8394 < 7; _8398 = _8875, _8395 = _8873, _8394++)
{
highp float _5724 = (_8398 + _8395) * 0.5;
highp vec4 _5944 = _263.view * vec4(_8357 + (_2926[0] * _5724), 1.0);
highp vec4 _5934 = _5944;
highp vec3 _5958 = vec3((_5944.xy / vec2(_5934.w)) * vec2(0.5, -0.5) + vec2(0.5), _5934.w);
highp vec3 _5632 = _5958;
ivec3 _5976 = ivec3(ivec2(_5958.xy * _263.lens.xy), 0);
ivec3 _5959 = _5976;
highp float _6021 = _263.lens.z / ((-texelFetch(t10s15, _5976.xy, _5959.z).x) * _263.lens.w + 1.0);
highp vec4 _5990 = texelFetch(t16s15, _5976.xy, _5959.z);
highp float _5991 = _5990.x;
if ((_5632.z > _6021) && ((_5632.z < (((_5991 < 1.0) ? (_263.lens.z / ((-_5991) * _263.lens.w + 1.0)) : _6021) + 0.02999999932944774627685546875)) || (_8393 < _6021)))
{
_8875 = _8398;
_8873 = _5724;
}
else
{
_8875 = _5724;
_8873 = _8395;
}
}
highp vec4 _6042 = _263.view * vec4(_8357 + (_2926[0] * _8395), 1.0);
highp vec4 _6032 = _6042;
_5621 = vec4((_6042.xy / vec2(_6032.w)) * vec2(0.5, -0.5) + vec2(0.5), 1.0, _8395);
}
_5755 = _5623.z;
}
_5356 = _5621;
}
bool _5396 = ((_5354.z > _263.lens.z) && all(greaterThan(_5613.xy, vec2(0.001000000047497451305389404296875)))) && all(lessThan(_5613.xy, vec2(0.999000012874603271484375)));
bool _8401;
if (((_5396 && _3361) && (!_3427)) && (_5356.z == 0.0))
{
ivec3 _5417 = ivec3(ivec2(_5613.xy * _263.lens.xy), 0);
ivec3 _5362 = _5417;
_8401 = min(texelFetch(t10s15, _5417.xy, _5362.z).x, min(min(texelFetch(t10s15, (_5417 + ivec3(2, 0, 0)).xy, (_5417 + ivec3(2, 0, 0)).z).x, texelFetch(t10s15, (_5417 - ivec3(2, 0, 0)).xy, (_5417 - ivec3(2, 0, 0)).z).x), min(texelFetch(t10s15, (_5417 + ivec3(0, 2, 0)).xy, (_5417 + ivec3(0, 2, 0)).z).x, texelFetch(t10s15, (_5417 - ivec3(0, 2, 0)).xy, (_5417 - ivec3(0, 2, 0)).z).x))) >= 1.0;
}
else
{
_8401 = _5396;
}
highp vec4 _5485 = vec4(_5356.xyz, 0.0);
highp vec2 _5488 = _5613.xy;
bvec2 _5489 = bvec2(_8401);
highp vec4 _5495 = vec4(vec2(_5489.x ? _5488.x : vec2(0.0).x, _5489.y ? _5488.y : vec2(0.0).y), float(_8401), 1.0);
bvec4 _5496 = bvec4(_5356.z > 0.0);
_2924.x = (_5356.z > 0.0) ? _5356.w : length(_8391 - _8357);
_2931[0] = vec4(_5496.x ? _5485.x : _5495.x, _5496.y ? _5485.y : _5495.y, _5496.z ? _5485.z : _5495.z, _5496.w ? _5485.w : _5495.w);
highp vec3 _6058 = _8357;
highp vec3 _6059 = _2926[2];
highp vec3 _8413;
do
{
if (_263.ray.w > 0.0)
{
_8413 = _6058 + (_2926[2] * clamp(min((_6059.y < (-0.001000000047497451305389404296875)) ? ((-_6058.y) / _6059.y) : 30.0, (_6059.z < (-0.001000000047497451305389404296875)) ? (((-_263.around_.y) - _6058.z) / _6059.z) : 30.0), 0.0, 30.0));
break;
}
for (int _8412 = 0; _8412 < 24; _8412++)
{
highp float _6257 = length(_6058.xz);
highp float _6278 = (_6058.y < 4.0) ? ((_6257 < 5.0) ? _6058.y : (4.0 - length(vec2(_6257 - 5.0, 4.0 - _6058.y)))) : (_263.soft.z - _6257);
if (_6278 < 0.00200000009499490261077880859375)
{
break;
}
_6058 += (_2926[2] * _6278);
}
_8413 = _6058;
break;
} while(false);
highp vec4 _6305 = _263.view * vec4(_8413, 1.0);
highp vec4 _6295 = _6305;
highp vec3 _6319 = vec3((_6305.xy / vec2(_6295.w)) * vec2(0.5, -0.5) + vec2(0.5), _6295.w);
highp vec3 _6060 = _6319;
highp vec4 _6062 = vec4(0.0);
if (_3361)
{
highp float _6082 = min(length(_8413 - _8357), 3.5);
highp vec4 _6477 = _263.view * vec4(_8357 + (_2926[2] * _6082), 1.0);
highp vec4 _6467 = _6477;
highp vec4 _6502 = _263.view * vec4(_8357, 1.0);
highp vec4 _6492 = _6502;
int _6362 = clamp(int(length((vec3((_6477.xy / vec2(_6467.w)) * vec2(0.5, -0.5) + vec2(0.5), _9110).xy - vec3((_6502.xy / vec2(_6492.w)) * vec2(0.5, -0.5) + vec2(0.5), _9110).xy) * _263.lens.xy)) + 1, 8, 128);
highp float _6366 = _6082 / float(_6362);
highp vec4 _6517 = _263.view * vec4(_8357, 1.0);
highp vec4 _6327 = vec4(0.0);
highp float _6461;
int _8414 = 0;
highp float _8415 = _6517.w;
for (; (_8414 < _6362) && (_6327.z == 0.0); _8415 = _6461, _8414++)
{
highp vec4 _6552 = _263.view * vec4(_8357 + ((_2926[2] * _6366) * (float(_8414) + _3157)), 1.0);
highp vec4 _6542 = _6552;
highp vec3 _6566 = vec3((_6552.xy / vec2(_6542.w)) * vec2(0.5, -0.5) + vec2(0.5), _6542.w);
highp vec3 _6329 = _6566;
if ((any(lessThan(_6566.xy, vec2(0.0))) || any(greaterThanEqual(_6566.xy, vec2(1.0)))) || (_6329.z < _263.lens.z))
{
break;
}
highp vec3 _6331 = _6566;
ivec3 _6584 = ivec3(ivec2(_6566.xy * _263.lens.xy), 0);
ivec3 _6567 = _6584;
highp float _6629 = _263.lens.z / ((-texelFetch(t10s15, _6584.xy, _6567.z).x) * _263.lens.w + 1.0);
highp vec4 _6598 = texelFetch(t16s15, _6584.xy, _6567.z);
highp float _6599 = _6598.x;
if ((_6331.z > _6629) && ((_6331.z < (((_6599 < 1.0) ? (_263.lens.z / ((-_6599) * _263.lens.w + 1.0)) : _6629) + 0.02999999932944774627685546875)) || (_8415 < _6629)))
{
highp float _6416 = float(_8414) + _3157;
highp float _6421 = max(_6366 * _6416 + (-_6366), 0.0);
highp float _8417;
_8417 = _6366 * _6416;
highp float _8877;
highp float _8879;
int _8416 = 0;
highp float _8420 = _6421;
for (; _8416 < 7; _8420 = _8879, _8417 = _8877, _8416++)
{
highp float _6430 = (_8420 + _8417) * 0.5;
highp vec4 _6650 = _263.view * vec4(_8357 + (_2926[2] * _6430), 1.0);
highp vec4 _6640 = _6650;
highp vec3 _6664 = vec3((_6650.xy / vec2(_6640.w)) * vec2(0.5, -0.5) + vec2(0.5), _6640.w);
highp vec3 _6338 = _6664;
ivec3 _6682 = ivec3(ivec2(_6664.xy * _263.lens.xy), 0);
ivec3 _6665 = _6682;
highp float _6727 = _263.lens.z / ((-texelFetch(t10s15, _6682.xy, _6665.z).x) * _263.lens.w + 1.0);
highp vec4 _6696 = texelFetch(t16s15, _6682.xy, _6665.z);
highp float _6697 = _6696.x;
if ((_6338.z > _6727) && ((_6338.z < (((_6697 < 1.0) ? (_263.lens.z / ((-_6697) * _263.lens.w + 1.0)) : _6727) + 0.02999999932944774627685546875)) || (_8415 < _6727)))
{
_8879 = _8420;
_8877 = _6430;
}
else
{
_8879 = _6430;
_8877 = _8417;
}
}
highp vec4 _6748 = _263.view * vec4(_8357 + (_2926[2] * _8417), 1.0);
highp vec4 _6738 = _6748;
_6327 = vec4((_6748.xy / vec2(_6738.w)) * vec2(0.5, -0.5) + vec2(0.5), 1.0, _8417);
}
_6461 = _6329.z;
}
_6062 = _6327;
}
bool _6102 = ((_6060.z > _263.lens.z) && all(greaterThan(_6319.xy, vec2(0.001000000047497451305389404296875)))) && all(lessThan(_6319.xy, vec2(0.999000012874603271484375)));
bool _8423;
if (((_6102 && _3361) && (!_3427)) && (_6062.z == 0.0))
{
ivec3 _6123 = ivec3(ivec2(_6319.xy * _263.lens.xy), 0);
ivec3 _6068 = _6123;
_8423 = min(texelFetch(t10s15, _6123.xy, _6068.z).x, min(min(texelFetch(t10s15, (_6123 + ivec3(2, 0, 0)).xy, (_6123 + ivec3(2, 0, 0)).z).x, texelFetch(t10s15, (_6123 - ivec3(2, 0, 0)).xy, (_6123 - ivec3(2, 0, 0)).z).x), min(texelFetch(t10s15, (_6123 + ivec3(0, 2, 0)).xy, (_6123 + ivec3(0, 2, 0)).z).x, texelFetch(t10s15, (_6123 - ivec3(0, 2, 0)).xy, (_6123 - ivec3(0, 2, 0)).z).x))) >= 1.0;
}
else
{
_8423 = _6102;
}
highp vec4 _6191 = vec4(_6062.xyz, 0.0);
highp vec2 _6194 = _6319.xy;
bvec2 _6195 = bvec2(_8423);
highp vec4 _6201 = vec4(vec2(_6195.x ? _6194.x : vec2(0.0).x, _6195.y ? _6194.y : vec2(0.0).y), float(_8423), 1.0);
bvec4 _6202 = bvec4(_6062.z > 0.0);
_2924.z = (_6062.z > 0.0) ? _6062.w : length(_8413 - _8357);
_2931[2] = vec4(_6202.x ? _6191.x : _6201.x, _6202.y ? _6191.y : _6201.y, _6202.z ? _6191.z : _6201.z, _6202.w ? _6191.w : _6201.w);
}
else
{
_2924 = vec3(_2924.y);
for (int _8378 = 0; _8378 < 3; _8378 += 2)
{
highp vec4 _6773 = _263.view * vec4(_8357 + (_2926[_8378] * _2924.y), 1.0);
highp vec4 _6763 = _6773;
highp vec3 _6787 = vec3((_6773.xy / vec2(_6763.w)) * vec2(0.5, -0.5) + vec2(0.5), _6763.w);
highp vec3 _2951 = _6787;
highp vec2 _3569 = _6787.xy;
bvec2 _3573 = bvec2(((((_2931[1].z > 0.0) && (_2951.z > _263.lens.z)) && all(greaterThan(_6787.xy, vec2(0.001000000047497451305389404296875)))) && all(lessThan(_6787.xy, vec2(0.999000012874603271484375)))) && ((((_2931[1].w == 0.0) || (!_3361)) || _3427) || (texelFetch(t10s15, ivec3(ivec2(_6787.xy * _263.lens.xy), 0).xy, 0).x >= 1.0)));
_2931[_8378] = vec4(vec2(_3573.x ? _3569.x : _2931[1].xy.x, _3573.y ? _3569.y : _2931[1].xy.y), _2931[1].zw);
}
}
}
}
highp vec2 _3598 = dFdx(_2931[1].xy) * _263.lens.xy;
highp vec2 _3606 = dFdy(_2931[1].xy) * _263.lens.xy;
highp float _3620 = clamp(0.5 * log2(max(min(dot(_3598, _3598), dot(_3606, _3606)), 9.9999999747524270787835121154785e-07)), 0.0, float(_3361 ? 1 : 3));
highp vec3 _8480;
_8480 = vec3(0.0);
highp vec3 _3747;
for (int _8424 = 0; _8424 < 3; _8480 = _3747, _8424++)
{
highp vec3 _8820;
if (_2931[_8424].z > 0.0)
{
highp vec3 _8800;
if (_3368 > 0.0)
{
highp float _3638 = (_3368 * 0.5) * _263.pane.z;
highp float _3643 = fract(sin(dot(gl_FragCoord.xy, vec2(12.98980045318603515625, 78.233001708984375))) * 43758.546875) * 6.283185482025146484375;
highp vec3 _8799;
_8799 = vec3(0.0);
highp vec3 _3688;
for (int _8798 = 0; _8798 < 16; _8799 = _3688, _8798++)
{
highp float _3653 = float(_8798) * 2.3999631404876708984375 + _3643;
highp float _3685 = max(log2((_3638 * _263.lens.y) * 0.3499999940395355224609375), 0.0);
highp vec2 _6806 = vec2(exp2(ceil(_3685)) * 0.5) / _263.lens.xy;
_3688 = _8799 + textureLod(t9s3, clamp(_2931[_8424].xy + (vec2((cos(_3653) * _263.lens.y) / _263.lens.x, sin(_3653)) * (sqrt((float(_8798) + 0.5) * 0.0625) * _3638)), _6806, vec2(1.0) - _6806), _3685).xyz;
}
_8800 = _8799 * vec3(0.0625);
}
else
{
highp vec2 _6830 = vec2(exp2(ceil(_3620)) * 0.5) / _263.lens.xy;
_8800 = textureLod(t9s3, clamp(_2931[_8424].xy, _6830, vec2(1.0) - _6830), _3620).xyz;
}
highp vec3 _6851 = pow(clamp(_8800, vec3(0.0), vec3(1.0)), vec3(2.2000000476837158203125));
highp vec3 _6855 = vec3(2.5099999904632568359375) - (_6851 * 2.4300000667572021484375);
highp vec3 _6859 = vec3(0.02999999932944774627685546875) - (_6851 * 0.589999973773956298828125);
_8820 = ((sqrt(_6859 * _6859 + ((_6855 * 0.560000002384185791015625) * _6851)) - _6859) / (_6855 * 2.0)) * vec3(1.515151500701904296875);
}
else
{
highp vec3 _3715 = _8357 + (_2926[_8424] * _2924[_8424]);
highp vec3 _2970 = _3715;
highp vec3 _8797;
do
{
if (_263.ray.w > 0.0)
{
highp vec3 _6878 = normalize(_3715 - vec3(0.0, 1.0, 0.0));
highp vec2 _6929 = vec2(atan(_6878.x, -_6878.z) * 0.15915493667125701904296875 + 0.5, acos(clamp(_6878.y, -1.0, 1.0)) * 0.3183098733425140380859375);
highp float _6971 = clamp(_6929.y, 0.015625, 0.984375);
highp float _6978 = ceil(0.0);
highp vec3 _8796;
if (true)
{
_8796 = textureLod(t21s1, vec2(_6929.x, clamp(_6929.y, 0.00390625, 0.99609375)), 0.0).xyz;
}
else
{
highp float _7006 = floor(0.0);
_8796 = textureLod(t22s1, vec3(_6929.x, _6971, _7006 - 1.0), 0.0).xyz;
}
highp float _7017 = fract(0.0);
highp vec3 _7019 = mix(_8796, textureLod(t22s1, vec3(_6929.x, _6971, max(_6978 - 1.0, 0.0)), 0.0).xyz, vec3(_7017));
_8797 = (_7019 * _7019) * 4.0;
break;
}
highp vec3 _6882 = normalize(_3715 - _263.eye.xyz);
highp vec3 _6907 = ((mix(_263.floor_.xyz, _263.wall.xyz, vec3(smoothstep(0.550000011920928955078125, 1.0, length(_3715.xz) / _263.soft.z))) * ((-_263.top.w) * smoothstep(0.0199999995529651641845703125, 0.4199999868869781494140625, _6882.y) + 1.0)) * (_263.right.w * exp(dot(_3715.xz, _3715.xz) * (-0.100000001490116119384765625)) + _263.left.w)) * _263.floor_.w;
highp vec3 _8795;
if ((_2970.y < 0.00999999977648258209228515625) && (length(_3715.xz) < (_263.soft.z * 0.75)))
{
highp float _8781;
highp float _8784;
if (_263.soft.w > 0.0)
{
_8784 = 1.0 - textureLod(t7s3, (((_263.under * vec4(_3715, 1.0)).xy * vec2(0.5, -0.5)) / vec2(2.0 * _263.soft.y + 1.0)) + vec2(0.5), 0.0).x;
_8781 = textureLod(t17s3, (_263.light * vec4(_3715, 1.0)).xy * vec2(0.5, -0.5) + vec2(0.5), 0.0).x;
}
else
{
highp float _8777;
do
{
highp vec4 _7191 = _263.light * vec4(_3715, 1.0);
highp vec4 _7170 = _7191;
highp vec2 _7196 = _7191.xy * vec2(0.5, -0.5) + vec2(0.5);
highp float _7199 = fract(sin(dot(gl_FragCoord.xy, vec2(12.98980045318603515625, 78.233001708984375))) * 43758.546875) * 6.283185482025146484375;
if (any(lessThan(_7196, vec2(0.0))) || any(greaterThan(_7196, vec2(1.0))))
{
_8777 = 1.0;
break;
}
highp float _8775;
if (_263.soft.w > 0.0)
{
highp float _8772;
_8772 = 0.0;
highp float _7251;
for (int _8771 = 7; _8771 < 48; _8772 = _7251, _8771 += 5)
{
highp float _7222 = float(_8771) * 2.3999631404876708984375 + _7199;
highp float _7244 = _7170.z - 0.00200000009499490261077880859375;
_7251 = _8772 + textureLod(t5s2, vec3(vec3(_7196 + (vec2(cos(_7222), sin(_7222)) * (sqrt((float(_8771) + 0.5) * 0.02083333395421504974365234375) * _263.soft.x)), _7244).xy, _7244), 0.0);
}
if ((_8772 < 0.001000000047497451305389404296875) || (_8772 > 8.99899959564208984375))
{
_8777 = _8772 * 0.111111111938953399658203125;
break;
}
_8775 = _8772;
}
else
{
_8775 = 0.0;
}
highp float _8774;
_8774 = _8775;
highp float _9004;
for (uint _8773 = 0u; _8773 < 48u; _8774 = _9004, _8773++)
{
if (((_263.soft.w > 0.0) && (_8773 >= 7u)) && ((_8773 % 5u) == 2u))
{
_9004 = _8774;
continue;
}
highp float _7287 = float(_8773) * 2.3999631404876708984375 + _7199;
highp float _7309 = _7170.z - 0.00200000009499490261077880859375;
_9004 = _8774 + textureLod(t5s2, vec3(vec3(_7196 + (vec2(cos(_7287), sin(_7287)) * (sqrt((float(_8773) + 0.5) * 0.02083333395421504974365234375) * _263.soft.x)), _7309).xy, _7309), 0.0);
}
_8777 = _8774 * 0.02083333395421504974365234375;
break;
} while(false);
highp float _8780;
do
{
highp vec2 _7358 = (_263.under * vec4(_3715, 1.0)).xy * vec2(0.5, -0.5) + vec2(0.5);
highp float _7363 = fract(sin(dot(gl_FragCoord.xy + vec2(7.0), vec2(12.98980045318603515625, 78.233001708984375))) * 43758.546875) * 6.283185482025146484375;
if (any(greaterThan(abs(_7358 - vec2(0.5)), vec2(0.5 + _263.soft.y))))
{
_8780 = 0.0;
break;
}
highp float _8779;
_8779 = 0.0;
highp float _7419;
for (int _8778 = 0; _8778 < 64; _8779 = _7419, _8778++)
{
highp float _7385 = float(_8778) * 2.3999631404876708984375 + _7363;
highp float _7390 = sqrt((float(_8778) + 0.5) * 0.015625);
_7419 = exp(textureLod(t6s3, _7358 + ((vec2(cos(_7385), sin(_7385)) * _7390) * _263.soft.y), 0.0).x * (-9.0)) * ((-(_7390 * _7390)) * 0.60000002384185791015625 + 1.0) + _8779;
}
_8780 = _8779 * 0.0223214291036128997802734375;
break;
} while(false);
_8784 = _8780;
_8781 = _8777;
}
highp vec3 _7110 = vec3(mix(_263.low.w, 1.0, _8781) * ((-_263.high.w) * clamp(_8784, 0.0, 1.0) + 1.0));
highp vec3 _8785;
if (_263.pane.w > 0.0)
{
highp vec2 _7451 = (_263.light * vec4(_3715, 1.0)).xy * vec2(0.3333333432674407958984375, -0.3333333432674407958984375) + vec2(0.5);
highp vec3 _7463 = textureLod(t14s3, _7451, 0.0).xyz;
bvec3 _7464 = bvec3(any(greaterThan(abs(_7451 - vec2(0.5)), vec2(0.4979999959468841552734375))));
_8785 = _7110 * vec3(_7464.x ? vec3(1.0).x : _7463.x, _7464.y ? vec3(1.0).y : _7463.y, _7464.z ? vec3(1.0).z : _7463.z);
}
else
{
_8785 = _7110;
}
_8795 = _6907 * _8785;
}
else
{
_8795 = _6907;
}
_8797 = _8795;
break;
} while(false);
_8820 = _8797;
}
highp vec3 _8823;
if (_2931[_8424].w > 0.0)
{
highp vec3 _2972 = _2926[_8424];
highp vec3 _8818;
do
{
if (_263.ray.w > 0.0)
{
_8818 = vec3(0.0);
break;
}
highp vec3 _7468 = _2926[_8424];
highp vec3 _8817;
do
{
if (_263.ray.w > 0.0)
{
highp vec3 _7504 = _2926[_8424];
highp vec2 _7596 = vec2(atan(_7504.x, -_7504.z) * 0.15915493667125701904296875 + 0.5, acos(clamp(_7504.y, -1.0, 1.0)) * 0.3183098733425140380859375);
highp float _7633 = (_3108 < 0.25) ? (_3108 * 4.0) : ((_3108 < 0.4000000059604644775390625) ? ((_3108 - 0.25) * 6.666666507720947265625 + 1.0) : min((_3108 - 0.4000000059604644775390625) * 5.0 + 2.0, 5.0));
highp float _7638 = clamp(_7596.y, 0.015625, 0.984375);
highp vec3 _8816;
if (_7633 < 1.0)
{
_8816 = textureLod(t21s1, vec2(_7596.x, clamp(_7596.y, 0.00390625, 0.99609375)), 0.0).xyz;
}
else
{
_8816 = textureLod(t22s1, vec3(_7596.x, _7638, floor(_7633) - 1.0), 0.0).xyz;
}
highp vec3 _7686 = mix(_8816, textureLod(t22s1, vec3(_7596.x, _7638, max(ceil(_7633) - 1.0, 0.0)), 0.0).xyz, vec3(fract(_7633)));
_8817 = (_7686 * _7686) * 4.0;
break;
}
highp float _7538 = _3108 * 0.85000002384185791015625 + 0.0500000007450580596923828125;
_8817 = ((mix(_263.low.xyz, _263.high.xyz, vec3(smoothstep((-_3108) * 0.60000002384185791015625 + (-0.3499999940395355224609375), _3108 * 0.60000002384185791015625 + 0.3499999940395355224609375, _7468.y))) + ((_263.left.xyz * smoothstep(0.86000001430511474609375 - _7538, _7538 * 0.3499999940395355224609375 + 0.920000016689300537109375, dot(_2926[_8424], vec3(-0.77469348907470703125, 0.48418343067169189453125, 0.40671408176422119140625)))) * ((-0.800000011920928955078125) * _3108 + 1.0))) + ((_263.right.xyz * smoothstep(0.930000007152557373046875 - _7538, _7538 * 0.3499999940395355224609375 + 0.9700000286102294921875, dot(_2926[_8424], vec3(0.914881527423858642578125, 0.3326841890811920166015625, 0.22872038185596466064453125)))) * ((-0.75) * _3108 + 1.0))) + ((_263.top.xyz * smoothstep(0.699999988079071044921875 - _7538, _7538 * 0.20000000298023223876953125 + 0.89999997615814208984375, _7468.y)) * ((-0.699999988079071044921875) * _3108 + 1.0));
break;
} while(false);
_8818 = max(_8817 - mix(_263.low.xyz, _263.high.xyz, vec3(smoothstep((-_3108) * 0.60000002384185791015625 + (-0.3499999940395355224609375), _3108 * 0.60000002384185791015625 + 0.3499999940395355224609375, _2972.y))), vec3(0.0));
break;
} while(false);
_8823 = _8820 + _8818;
}
else
{
_8823 = _8820;
}
_3747 = _8823 * vec3(float(_8424 == 0), float(_8424 == 1), float(_8424 == 2)) + _8480;
}
highp vec3 _3755 = _8480 * _8438.xyz;
highp vec3 _8675;
if (_902.stain.w > 0.0)
{
_8675 = _3755 * pow(max(_902.stain.xyz, vec3(9.9999997473787516355514526367188e-05)), vec3(_8348 * _902.stain.w));
}
else
{
_8675 = _3755;
}
highp vec3 _3779 = normalize(_3008 + _263.sun.xyz);
highp float _3783 = clamp(dot(_3105, _263.sun.xyz), 0.0, 1.0);
highp float _3787 = clamp(dot(_3105, _3008), 0.0, 1.0);
highp float _3792 = clamp(dot(_3105, _3779), 0.0, 1.0);
highp float _3803 = (_902.glass.y - 1.0) / (_902.glass.y + 1.0);
highp vec3 _3812 = mix(vec3(_3803 * _3803), _8438.xyz, vec3(_3111));
highp vec3 _3820 = (_8438.xyz * (1.0 - _3111)) * ((-_8327) * _3113 + 1.0);
highp float _3824 = max(_3108 * _3108, 0.00999999977648258209228515625);
highp float _3829 = _3824 * 0.5;
highp float _3836 = (_3792 * _3792) * (_3824 * _3824 + (-1.0)) + 1.0;
highp vec3 _8657;
if (_3783 > 0.0)
{
highp float _3878 = _263.soft.x * 0.3499999940395355224609375;
highp float _8656;
do
{
highp vec4 _7714 = _263.light * vec4(v_pos + (_3105 * 0.01200000010430812835693359375), 1.0);
highp vec4 _7693 = _7714;
highp vec2 _7719 = _7714.xy * vec2(0.5, -0.5) + vec2(0.5);
highp float _7722 = fract(sin(dot(gl_FragCoord.xy, vec2(12.98980045318603515625, 78.233001708984375))) * 43758.546875) * 6.283185482025146484375;
if (any(lessThan(_7719, vec2(0.0))) || any(greaterThan(_7719, vec2(1.0))))
{
_8656 = 1.0;
break;
}
highp float _8654;
if (_263.soft.w > 0.0)
{
highp float _8651;
_8651 = 0.0;
highp float _7774;
for (int _8650 = 7; _8650 < 48; _8651 = _7774, _8650 += 5)
{
highp float _7745 = float(_8650) * 2.3999631404876708984375 + _7722;
highp float _7767 = _7693.z - 0.00200000009499490261077880859375;
_7774 = _8651 + textureLod(t5s2, vec3(vec3(_7719 + (vec2(cos(_7745), sin(_7745)) * (sqrt((float(_8650) + 0.5) * 0.02083333395421504974365234375) * _3878)), _7767).xy, _7767), 0.0);
}
if ((_8651 < 0.001000000047497451305389404296875) || (_8651 > 8.99899959564208984375))
{
_8656 = _8651 * 0.111111111938953399658203125;
break;
}
_8654 = _8651;
}
else
{
_8654 = 0.0;
}
highp float _8653;
_8653 = _8654;
highp float _8963;
for (uint _8652 = 0u; _8652 < 48u; _8653 = _8963, _8652++)
{
if (((_263.soft.w > 0.0) && (_8652 >= 7u)) && ((_8652 % 5u) == 2u))
{
_8963 = _8653;
continue;
}
highp float _7810 = float(_8652) * 2.3999631404876708984375 + _7722;
highp float _7832 = _7693.z - 0.00200000009499490261077880859375;
_8963 = _8653 + textureLod(t5s2, vec3(vec3(_7719 + (vec2(cos(_7810), sin(_7810)) * (sqrt((float(_8652) + 0.5) * 0.02083333395421504974365234375) * _3878)), _7832).xy, _7832), 0.0);
}
_8656 = _8653 * 0.02083333395421504974365234375;
break;
} while(false);
highp vec3 _7881 = textureLod(t23s3, vec2(dot(v_pos, _263.sunny_x.xyz) + _263.sunny_x.w, dot(v_pos, _263.sunny_y.xyz) + _263.sunny_y.w), 0.0).xyz;
bvec3 _7882 = bvec3(_263.ray.w > 0.0);
_8657 = vec3(_7882.x ? _7881.x : vec3(1.0).x, _7882.y ? _7881.y : vec3(1.0).y, _7882.z ? _7881.z : vec3(1.0).z) * _8656;
}
else
{
_8657 = vec3(0.0);
}
highp vec3 _3900 = _3812 + ((max(vec3(1.0 - _3108), _3812) - _3812) * pow(0.999000012874603271484375 - _3787, 5.0));
highp vec3 _2995 = _3105;
highp vec3 _8665;
do
{
if (_263.ray.w > 0.0)
{
highp vec3 _7886 = _3105;
highp vec2 _7978 = vec2(atan(_7886.x, -_7886.z) * 0.15915493667125701904296875 + 0.5, acos(clamp(_7886.y, -1.0, 1.0)) * 0.3183098733425140380859375);
highp float _8020 = clamp(_7978.y, 0.015625, 0.984375);
highp float _8027 = ceil(5.0);
highp vec3 _8664;
if (false)
{
_8664 = textureLod(t21s1, vec2(_7978.x, clamp(_7978.y, 0.00390625, 0.99609375)), 0.0).xyz;
}
else
{
highp float _8055 = floor(5.0);
_8664 = textureLod(t22s1, vec3(_7978.x, _8020, _8055 - 1.0), 0.0).xyz;
}
highp float _8066 = fract(5.0);
highp vec3 _8068 = mix(_8664, textureLod(t22s1, vec3(_7978.x, _8020, max(_8027 - 1.0, 0.0)), 0.0).xyz, vec3(_8066));
_8665 = (_8068 * _8068) * 4.0;
break;
}
_8665 = ((mix(_263.low.xyz, _263.high.xyz, vec3(smoothstep(-0.9500000476837158203125, 0.9500000476837158203125, _2995.y))) + ((_263.left.xyz * smoothstep(-0.040000021457672119140625, 1.23500001430511474609375, dot(_3105, vec3(-0.77469348907470703125, 0.48418343067169189453125, 0.40671408176422119140625)))) * 0.199999988079071044921875)) + ((_263.right.xyz * smoothstep(0.0299999713897705078125, 1.2850000858306884765625, dot(_3105, vec3(0.914881527423858642578125, 0.3326841890811920166015625, 0.22872038185596466064453125)))) * 0.25)) + ((_263.top.xyz * smoothstep(-0.2000000476837158203125, 1.0799999237060546875, _2995.y)) * 0.300000011920928955078125);
break;
} while(false);
highp vec3 _3926 = reflect(-_3008, _3105);
highp vec3 _2997 = _3926;
highp vec3 _8669;
do
{
if (_263.ray.w > 0.0)
{
highp vec3 _8075 = _3926;
highp vec2 _8167 = vec2(atan(_8075.x, -_8075.z) * 0.15915493667125701904296875 + 0.5, acos(clamp(_8075.y, -1.0, 1.0)) * 0.3183098733425140380859375);
highp float _8204 = (_3108 < 0.25) ? (_3108 * 4.0) : ((_3108 < 0.4000000059604644775390625) ? ((_3108 - 0.25) * 6.666666507720947265625 + 1.0) : min((_3108 - 0.4000000059604644775390625) * 5.0 + 2.0, 5.0));
highp float _8209 = clamp(_8167.y, 0.015625, 0.984375);
highp vec3 _8668;
if (_8204 < 1.0)
{
_8668 = textureLod(t21s1, vec2(_8167.x, clamp(_8167.y, 0.00390625, 0.99609375)), 0.0).xyz;
}
else
{
_8668 = textureLod(t22s1, vec3(_8167.x, _8209, floor(_8204) - 1.0), 0.0).xyz;
}
highp vec3 _8257 = mix(_8668, textureLod(t22s1, vec3(_8167.x, _8209, max(ceil(_8204) - 1.0, 0.0)), 0.0).xyz, vec3(fract(_8204)));
_8669 = (_8257 * _8257) * 4.0;
break;
}
highp float _8109 = _3108 * 0.85000002384185791015625 + 0.0500000007450580596923828125;
_8669 = ((mix(_263.low.xyz, _263.high.xyz, vec3(smoothstep((-_3108) * 0.60000002384185791015625 + (-0.3499999940395355224609375), _3108 * 0.60000002384185791015625 + 0.3499999940395355224609375, _2997.y))) + ((_263.left.xyz * smoothstep(0.86000001430511474609375 - _8109, _8109 * 0.3499999940395355224609375 + 0.920000016689300537109375, dot(_3926, vec3(-0.77469348907470703125, 0.48418343067169189453125, 0.40671408176422119140625)))) * ((-0.800000011920928955078125) * _3108 + 1.0))) + ((_263.right.xyz * smoothstep(0.930000007152557373046875 - _8109, _8109 * 0.3499999940395355224609375 + 0.9700000286102294921875, dot(_3926, vec3(0.914881527423858642578125, 0.3326841890811920166015625, 0.22872038185596466064453125)))) * ((-0.75) * _3108 + 1.0))) + ((_263.top.xyz * smoothstep(0.699999988079071044921875 - _8109, _8109 * 0.20000000298023223876953125 + 0.89999997615814208984375, _2997.y)) * ((-0.699999988079071044921875) * _3108 + 1.0));
break;
} while(false);
highp vec3 _8265 = (((((_3820 * vec3(0.3183098733425140380859375) + ((_3812 + ((vec3(1.0) - _3812) * pow(1.0 - clamp(dot(_3008, _3779), 0.0, 1.0), 5.0))) * ((((_3824 * _3824) / ((3.1415927410125732421875 * _3836) * _3836)) * 0.25) / ((_3783 * ((-_3824) * 0.5 + 1.0) + _3829) * ((_3787 + 0.001000000047497451305389404296875) * ((-_3824) * 0.5 + 1.0) + _3829))))) * _3783) * _8657) * _263.beam.xyz + ((_3820 * _8665) * _2883.x)) + ((_3900 * _8669 + ((_8675 * (_8327 * _3113)) * (vec3(1.0) - _3900))) + _8708)) * 0.660000026226043701171875;
_entryPointOutput = vec4(pow(clamp((_8265 * ((_8265 * 2.5099999904632568359375) + vec3(0.02999999932944774627685546875))) / (_8265 * ((_8265 * 2.4300000667572021484375) + vec3(0.589999973773956298828125)) + vec3(0.14000000059604644775390625)), vec3(0.0), vec3(1.0)), vec3(0.4545454680919647216796875)), 1.0);
}

