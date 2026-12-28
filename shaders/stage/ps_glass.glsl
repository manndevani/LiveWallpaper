#version 300 es
precision mediump float;
precision highp int;

float _8970;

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
} _258;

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
} _848;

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
highp vec3 _2942 = normalize(_258.eye.xyz - v_pos);
highp vec3 _2945 = normalize(v_n);
highp vec4 _2950 = _848.color * v_color;
highp vec3 _2817 = vec3(1.0, _848.surf.x, _848.surf.y);
highp vec4 _8311;
if (_848.has.x > 0.0)
{
_8311 = _2950 * texture(t1s1, v_uv);
}
else
{
_8311 = _2950;
}
if (_848.has.z > 0.0)
{
_2817 *= texture(t3s1, v_uv).xyz;
}
highp vec3 _8581;
if (_848.has.w > 0.0)
{
_8581 = _848.glow.xyz * texture(t4s1, v_uv).xyz;
}
else
{
_8581 = _848.glow.xyz;
}
highp float _8200;
if (_848.glass.w > 0.0)
{
_8200 = _848.glass.x * texture(t8s1, v_uv).x;
}
else
{
_8200 = _848.glass.x;
}
highp vec3 _8195;
if (!gl_FrontFacing)
{
_8195 = -_2945;
}
else
{
_8195 = _2945;
}
highp vec3 _8197;
if (_848.has.y > 0.0)
{
highp vec3 _3898 = dFdx(v_pos);
highp vec3 _3901 = dFdy(v_pos);
highp vec2 _3884 = dFdx(v_uv);
highp vec2 _3885 = dFdy(v_uv);
highp vec3 _3910 = cross(_3901, _8195);
highp vec3 _3913 = cross(_8195, _3898);
highp vec3 _3922 = (_3910 * _3884.x) + (_3913 * _3885.x);
highp vec3 _3931 = (_3910 * _3884.y) + (_3913 * _3885.y);
highp float _3938 = max(dot(_3922, _3922), dot(_3931, _3931));
highp vec3 _8196;
if (_3938 > 0.0)
{
highp vec2 _3954 = ((texture(t2s1, v_uv).xy * 2.0) - vec2(1.00391995906829833984375)) * _848.glow.w;
highp vec2 _3891 = _3954;
highp float _3971 = inversesqrt(_3938) * float((dot(cross(_3898, _3901), _8195) < 0.0) ? (-1) : 1);
_8196 = normalize((((_3922 * _3971) * _3891.x) - ((_3931 * _3971) * _3891.y)) + (_8195 * sqrt(clamp(1.0 - dot(_3954, _3954), 0.0, 1.0))));
}
else
{
_8196 = _8195;
}
_8197 = _8196;
}
else
{
_8197 = _8195;
}
highp vec3 _3039 = normalize(_8197 + (_2942 * max(0.0199999995529651641845703125 - dot(_8197, _2942), 0.0)));
highp float _3042 = clamp(_2817.y, 0.04500000178813934326171875, 1.0);
highp float _3045 = clamp(_2817.z, 0.0, 1.0);
highp float _3047 = 1.0 - _3045;
highp float _3056 = ((_848.glass.y - 1.0) * 0.02500000037252902984619140625) * _848.glass.z;
highp vec3 _2826 = max(vec3(_848.glass.y) + vec3(-_3056, 0.0, _3056), vec3(1.0));
highp vec3 _3076 = refract(-_2942, _3039, 1.0 / _2826.y);
highp float _3091 = (_258.pane.x > 0.0) ? (fract(sin(dot(gl_FragCoord.xy + vec2(_258.pane.x * 17.0), vec2(12.98980045318603515625, 78.233001708984375))) * 43758.546875) * 0.980000019073486328125 + 0.0199999995529651641845703125) : 1.0;
highp float _8207;
highp vec3 _8230;
highp vec3 _8715;
if (_848.inside.x > 0.0)
{
highp float _3103 = _848.inside.z / float((_258.pane.x > 0.0) ? 24 : 12);
highp float _8206;
highp float _8725;
_8725 = 0.0;
_8206 = 0.0;
highp float _3119;
bool _8728;
highp float _8729;
int _8202 = 0;
bool _8203 = false;
for (; (_8202 < 24) && (!_8203); _8725 = _3119, _8206 = _8729, _8203 = _8728, _8202++)
{
_3119 = _3103 * ((_8202 == 0) ? _3091 : 1.0) + _8206;
highp vec4 _4009 = _258.view * vec4(v_pos + (_3076 * _3119), 1.0);
highp vec4 _3999 = _4009;
highp vec3 _4023 = vec3((_4009.xy / vec2(_3999.w)) * vec2(0.5, -0.5) + vec2(0.5), _3999.w);
highp vec3 _2837 = _4023;
highp vec4 _3150 = texelFetch(t12s15, ivec3(ivec2(_4023.xy * _258.lens.xy), 0).xy, 0);
highp float _3151 = _3150.x;
if ((_3151 >= 1.0) || (_2837.z > (_258.lens.z / ((-_3151) * _258.lens.w + 1.0))))
{
_8729 = _8206;
_8728 = true;
}
else
{
_8729 = _3119;
_8728 = _8203;
}
}
highp float _8205;
_8205 = _8206;
highp float _8730;
highp float _8866;
int _8204 = 0;
highp float _8724 = _8725;
for (; _8204 < 9; _8724 = _8866, _8205 = _8730, _8204++)
{
highp float _3176 = (_8205 + _8724) * 0.5;
highp vec4 _4044 = _258.view * vec4(v_pos + (_3076 * _3176), 1.0);
highp vec4 _4034 = _4044;
highp vec3 _4058 = vec3((_4044.xy / vec2(_4034.w)) * vec2(0.5, -0.5) + vec2(0.5), _4034.w);
highp vec3 _2843 = _4058;
highp vec4 _3207 = texelFetch(t12s15, ivec3(ivec2(_4058.xy * _258.lens.xy), 0).xy, 0);
highp float _3208 = _3207.x;
if ((_3208 >= 1.0) || (_2843.z > (_258.lens.z / ((-_3208) * _258.lens.w + 1.0))))
{
_8866 = _3176;
_8730 = _8205;
}
else
{
_8866 = _8724;
_8730 = _3176;
}
}
highp vec3 _3232 = v_pos + (_3076 * _8205);
highp vec4 _4079 = _258.view * vec4(_3232, 1.0);
highp vec4 _4069 = _4079;
highp vec3 _3259 = texelFetch(t13s15, ivec3(ivec2(vec3((_4079.xy / vec2(_4069.w)) * vec2(0.5, -0.5) + vec2(0.5), _8970).xy * _258.lens.xy), 0).xy, 0).xyz;
highp vec3 _3265 = normalize(_3259);
bvec3 _3267 = bvec3(dot(_3259, _3259) > 0.25);
highp vec3 _3268 = vec3(_3267.x ? _3265.x : _3076.x, _3267.y ? _3265.y : _3076.y, _3267.z ? _3265.z : _3076.z);
highp vec3 _8716;
if (dot(_3268, _3076) > 0.0)
{
_8716 = -_3268;
}
else
{
_8716 = _3268;
}
_8715 = _8716;
_8230 = _3232;
_8207 = _8205;
}
else
{
highp float _8209;
highp vec3 _8232;
highp vec3 _8717;
if (_848.inside.y > 0.0)
{
_8717 = _3039;
_8232 = v_pos + (_3076 * _848.inside.y);
_8209 = _848.inside.y;
}
else
{
_8717 = -_3039;
_8232 = v_pos;
_8209 = 0.0;
}
_8715 = _8717;
_8230 = _8232;
_8207 = _8209;
}
bool _3295 = _848.inside.w > 0.0;
highp float _3302 = (_3042 > 0.0599999986588954925537109375) ? ((_3042 * _3042) * 0.550000011920928955078125) : 0.0;
highp vec4 _2852 = vec4(0.0);
highp float _8221;
if (_3295 && (_848.inside.x > 0.0))
{
highp vec4 _4276 = _258.view * vec4(v_pos + (_3076 * _8207), 1.0);
highp vec4 _4266 = _4276;
highp vec4 _4301 = _258.view * vec4(v_pos, 1.0);
highp vec4 _4291 = _4301;
int _4161 = clamp(int(length((vec3((_4276.xy / vec2(_4266.w)) * vec2(0.5, -0.5) + vec2(0.5), _8970).xy - vec3((_4301.xy / vec2(_4291.w)) * vec2(0.5, -0.5) + vec2(0.5), _8970).xy) * _258.lens.xy)) + 1, 8, 128);
highp float _4165 = _8207 / float(_4161);
highp vec4 _4316 = _258.view * vec4(v_pos, 1.0);
highp vec4 _4126 = vec4(0.0);
highp float _4260;
int _8210 = 0;
highp float _8211 = _4316.w;
for (; (_8210 < _4161) && (_4126.z == 0.0); _8211 = _4260, _8210++)
{
highp vec4 _4351 = _258.view * vec4(v_pos + ((_3076 * _4165) * (float(_8210) + _3091)), 1.0);
highp vec4 _4341 = _4351;
highp vec3 _4365 = vec3((_4351.xy / vec2(_4341.w)) * vec2(0.5, -0.5) + vec2(0.5), _4341.w);
highp vec3 _4128 = _4365;
if ((any(lessThan(_4365.xy, vec2(0.0))) || any(greaterThanEqual(_4365.xy, vec2(1.0)))) || (_4128.z < _258.lens.z))
{
break;
}
highp vec3 _4130 = _4365;
ivec3 _4383 = ivec3(ivec2(_4365.xy * _258.lens.xy), 0);
ivec3 _4366 = _4383;
highp float _4428 = _258.lens.z / ((-texelFetch(t10s15, _4383.xy, _4366.z).x) * _258.lens.w + 1.0);
highp vec4 _4397 = texelFetch(t16s15, _4383.xy, _4366.z);
highp float _4398 = _4397.x;
if ((_4130.z > _4428) && ((_4130.z < (((_4398 < 1.0) ? (_258.lens.z / ((-_4398) * _258.lens.w + 1.0)) : _4428) + 0.02999999932944774627685546875)) || (_8211 < _4428)))
{
highp float _4215 = float(_8210) + _3091;
highp float _4220 = max(_4165 * _4215 + (-_4165), 0.0);
highp float _8213;
_8213 = _4165 * _4215;
highp float _8731;
highp float _8733;
int _8212 = 0;
highp float _8216 = _4220;
for (; _8212 < 7; _8216 = _8733, _8213 = _8731, _8212++)
{
highp float _4229 = (_8216 + _8213) * 0.5;
highp vec4 _4449 = _258.view * vec4(v_pos + (_3076 * _4229), 1.0);
highp vec4 _4439 = _4449;
highp vec3 _4463 = vec3((_4449.xy / vec2(_4439.w)) * vec2(0.5, -0.5) + vec2(0.5), _4439.w);
highp vec3 _4137 = _4463;
ivec3 _4481 = ivec3(ivec2(_4463.xy * _258.lens.xy), 0);
ivec3 _4464 = _4481;
highp float _4526 = _258.lens.z / ((-texelFetch(t10s15, _4481.xy, _4464.z).x) * _258.lens.w + 1.0);
highp vec4 _4495 = texelFetch(t16s15, _4481.xy, _4464.z);
highp float _4496 = _4495.x;
if ((_4137.z > _4526) && ((_4137.z < (((_4496 < 1.0) ? (_258.lens.z / ((-_4496) * _258.lens.w + 1.0)) : _4526) + 0.02999999932944774627685546875)) || (_8211 < _4526)))
{
_8733 = _8216;
_8731 = _4229;
}
else
{
_8733 = _4229;
_8731 = _8213;
}
}
highp vec4 _4547 = _258.view * vec4(v_pos + (_3076 * _8213), 1.0);
highp vec4 _4537 = _4547;
_4126 = vec4((_4547.xy / vec2(_4537.w)) * vec2(0.5, -0.5) + vec2(0.5), 1.0, _8213);
}
_4260 = _4128.z;
}
_2852 = _4126;
highp float _8222;
if (_2852.z > 0.0)
{
_8222 = _2852.w;
}
else
{
_8222 = _8207;
}
_8221 = _8222;
}
else
{
_8221 = _8207;
}
highp vec3 _2858 = vec3(0.0);
highp vec3 _2860[3];
for (int _8219 = 0; _8219 < 3; _8219++)
{
highp vec3 _3338 = refract(-_2942, _3039, 1.0 / _2826[_8219]);
highp vec3 _4568 = refract(_3338, _8715, _2826[_8219]);
highp vec3 _4576 = reflect(_3338, _8715);
bvec3 _4577 = bvec3(dot(_4568, _4568) > 0.0);
highp vec3 _4578 = vec3(_4577.x ? _4568.x : _4576.x, _4577.y ? _4568.y : _4576.y, _4577.z ? _4568.z : _4576.z);
highp vec3 _3345 = -_2942;
bvec3 _3346 = bvec3(_8221 > 0.0);
_2860[_8219] = vec3(_3346.x ? _4578.x : _3345.x, _3346.y ? _4578.y : _3345.y, _3346.z ? _4578.z : _3345.z);
}
bool _3361 = (_3302 > 0.0) && (dot(_2860[1], -_2942) > 0.89999997615814208984375);
highp vec4 _2865[3];
if (_2852.z > 0.0)
{
highp vec4 _3371 = vec4(_2852.xyz, 0.0);
_2865[2] = _3371;
_2865[1] = _3371;
_2865[0] = _3371;
}
else
{
if (_8221 <= 0.0)
{
highp vec4 _3388 = vec4(gl_FragCoord.xy / _258.lens.xy, 1.0, 0.0);
_2865[2] = _3388;
_2865[1] = _3388;
_2865[0] = _3388;
}
else
{
highp vec3 _4580 = _8230;
highp vec3 _4581 = _2860[1];
highp vec3 _8240;
do
{
if (_258.ray.w > 0.0)
{
_8240 = _4580 + (_2860[1] * clamp(min((_4581.y < (-0.001000000047497451305389404296875)) ? ((-_4580.y) / _4581.y) : 30.0, (_4581.z < (-0.001000000047497451305389404296875)) ? (((-_258.around_.y) - _4580.z) / _4581.z) : 30.0), 0.0, 30.0));
break;
}
for (int _8239 = 0; _8239 < 24; _8239++)
{
highp float _4779 = length(_4580.xz);
highp float _4800 = (_4580.y < 4.0) ? ((_4779 < 5.0) ? _4580.y : (4.0 - length(vec2(_4779 - 5.0, 4.0 - _4580.y)))) : (_258.soft.z - _4779);
if (_4800 < 0.00200000009499490261077880859375)
{
break;
}
_4580 += (_2860[1] * _4800);
}
_8240 = _4580;
break;
} while(false);
highp vec4 _4827 = _258.view * vec4(_8240, 1.0);
highp vec4 _4817 = _4827;
highp vec3 _4841 = vec3((_4827.xy / vec2(_4817.w)) * vec2(0.5, -0.5) + vec2(0.5), _4817.w);
highp vec3 _4582 = _4841;
highp vec4 _4584 = vec4(0.0);
if (_3295)
{
highp float _4604 = min(length(_8240 - _8230), 3.5);
highp vec4 _4999 = _258.view * vec4(_8230 + (_2860[1] * _4604), 1.0);
highp vec4 _4989 = _4999;
highp vec4 _5024 = _258.view * vec4(_8230, 1.0);
highp vec4 _5014 = _5024;
int _4884 = clamp(int(length((vec3((_4999.xy / vec2(_4989.w)) * vec2(0.5, -0.5) + vec2(0.5), _8970).xy - vec3((_5024.xy / vec2(_5014.w)) * vec2(0.5, -0.5) + vec2(0.5), _8970).xy) * _258.lens.xy)) + 1, 8, 128);
highp float _4888 = _4604 / float(_4884);
highp vec4 _5039 = _258.view * vec4(_8230, 1.0);
highp vec4 _4849 = vec4(0.0);
highp float _4983;
int _8241 = 0;
highp float _8242 = _5039.w;
for (; (_8241 < _4884) && (_4849.z == 0.0); _8242 = _4983, _8241++)
{
highp vec4 _5074 = _258.view * vec4(_8230 + ((_2860[1] * _4888) * (float(_8241) + _3091)), 1.0);
highp vec4 _5064 = _5074;
highp vec3 _5088 = vec3((_5074.xy / vec2(_5064.w)) * vec2(0.5, -0.5) + vec2(0.5), _5064.w);
highp vec3 _4851 = _5088;
if ((any(lessThan(_5088.xy, vec2(0.0))) || any(greaterThanEqual(_5088.xy, vec2(1.0)))) || (_4851.z < _258.lens.z))
{
break;
}
highp vec3 _4853 = _5088;
ivec3 _5106 = ivec3(ivec2(_5088.xy * _258.lens.xy), 0);
ivec3 _5089 = _5106;
highp float _5151 = _258.lens.z / ((-texelFetch(t10s15, _5106.xy, _5089.z).x) * _258.lens.w + 1.0);
highp vec4 _5120 = texelFetch(t16s15, _5106.xy, _5089.z);
highp float _5121 = _5120.x;
if ((_4853.z > _5151) && ((_4853.z < (((_5121 < 1.0) ? (_258.lens.z / ((-_5121) * _258.lens.w + 1.0)) : _5151) + 0.02999999932944774627685546875)) || (_8242 < _5151)))
{
highp float _4938 = float(_8241) + _3091;
highp float _4943 = max(_4888 * _4938 + (-_4888), 0.0);
highp float _8244;
_8244 = _4888 * _4938;
highp float _8735;
highp float _8737;
int _8243 = 0;
highp float _8247 = _4943;
for (; _8243 < 7; _8247 = _8737, _8244 = _8735, _8243++)
{
highp float _4952 = (_8247 + _8244) * 0.5;
highp vec4 _5172 = _258.view * vec4(_8230 + (_2860[1] * _4952), 1.0);
highp vec4 _5162 = _5172;
highp vec3 _5186 = vec3((_5172.xy / vec2(_5162.w)) * vec2(0.5, -0.5) + vec2(0.5), _5162.w);
highp vec3 _4860 = _5186;
ivec3 _5204 = ivec3(ivec2(_5186.xy * _258.lens.xy), 0);
ivec3 _5187 = _5204;
highp float _5249 = _258.lens.z / ((-texelFetch(t10s15, _5204.xy, _5187.z).x) * _258.lens.w + 1.0);
highp vec4 _5218 = texelFetch(t16s15, _5204.xy, _5187.z);
highp float _5219 = _5218.x;
if ((_4860.z > _5249) && ((_4860.z < (((_5219 < 1.0) ? (_258.lens.z / ((-_5219) * _258.lens.w + 1.0)) : _5249) + 0.02999999932944774627685546875)) || (_8242 < _5249)))
{
_8737 = _8247;
_8735 = _4952;
}
else
{
_8737 = _4952;
_8735 = _8244;
}
}
highp vec4 _5270 = _258.view * vec4(_8230 + (_2860[1] * _8244), 1.0);
highp vec4 _5260 = _5270;
_4849 = vec4((_5270.xy / vec2(_5260.w)) * vec2(0.5, -0.5) + vec2(0.5), 1.0, _8244);
}
_4983 = _4851.z;
}
_4584 = _4849;
}
bool _4624 = ((_4582.z > _258.lens.z) && all(greaterThan(_4841.xy, vec2(0.001000000047497451305389404296875)))) && all(lessThan(_4841.xy, vec2(0.999000012874603271484375)));
bool _8250;
if (((_4624 && _3295) && (!_3361)) && (_4584.z == 0.0))
{
ivec3 _4645 = ivec3(ivec2(_4841.xy * _258.lens.xy), 0);
ivec3 _4590 = _4645;
_8250 = min(texelFetch(t10s15, _4645.xy, _4590.z).x, min(min(texelFetch(t10s15, (_4645 + ivec3(2, 0, 0)).xy, (_4645 + ivec3(2, 0, 0)).z).x, texelFetch(t10s15, (_4645 - ivec3(2, 0, 0)).xy, (_4645 - ivec3(2, 0, 0)).z).x), min(texelFetch(t10s15, (_4645 + ivec3(0, 2, 0)).xy, (_4645 + ivec3(0, 2, 0)).z).x, texelFetch(t10s15, (_4645 - ivec3(0, 2, 0)).xy, (_4645 - ivec3(0, 2, 0)).z).x))) >= 1.0;
}
else
{
_8250 = _4624;
}
highp vec4 _4713 = vec4(_4584.xyz, 0.0);
highp vec2 _4716 = _4841.xy;
bvec2 _4717 = bvec2(_8250);
highp vec4 _4723 = vec4(vec2(_4717.x ? _4716.x : vec2(0.0).x, _4717.y ? _4716.y : vec2(0.0).y), float(_8250), 1.0);
bvec4 _4724 = bvec4(_4584.z > 0.0);
_2858.y = (_4584.z > 0.0) ? _4584.w : length(_8240 - _8230);
_2865[1] = vec4(_4724.x ? _4713.x : _4723.x, _4724.y ? _4713.y : _4723.y, _4724.z ? _4713.z : _4723.z, _4724.w ? _4713.w : _4723.w);
if (_258.pane.x > 0.0)
{
highp vec3 _5286 = _8230;
highp vec3 _5287 = _2860[0];
highp vec3 _8264;
do
{
if (_258.ray.w > 0.0)
{
_8264 = _5286 + (_2860[0] * clamp(min((_5287.y < (-0.001000000047497451305389404296875)) ? ((-_5286.y) / _5287.y) : 30.0, (_5287.z < (-0.001000000047497451305389404296875)) ? (((-_258.around_.y) - _5286.z) / _5287.z) : 30.0), 0.0, 30.0));
break;
}
for (int _8263 = 0; _8263 < 24; _8263++)
{
highp float _5485 = length(_5286.xz);
highp float _5506 = (_5286.y < 4.0) ? ((_5485 < 5.0) ? _5286.y : (4.0 - length(vec2(_5485 - 5.0, 4.0 - _5286.y)))) : (_258.soft.z - _5485);
if (_5506 < 0.00200000009499490261077880859375)
{
break;
}
_5286 += (_2860[0] * _5506);
}
_8264 = _5286;
break;
} while(false);
highp vec4 _5533 = _258.view * vec4(_8264, 1.0);
highp vec4 _5523 = _5533;
highp vec3 _5547 = vec3((_5533.xy / vec2(_5523.w)) * vec2(0.5, -0.5) + vec2(0.5), _5523.w);
highp vec3 _5288 = _5547;
highp vec4 _5290 = vec4(0.0);
if (_3295)
{
highp float _5310 = min(length(_8264 - _8230), 3.5);
highp vec4 _5705 = _258.view * vec4(_8230 + (_2860[0] * _5310), 1.0);
highp vec4 _5695 = _5705;
highp vec4 _5730 = _258.view * vec4(_8230, 1.0);
highp vec4 _5720 = _5730;
int _5590 = clamp(int(length((vec3((_5705.xy / vec2(_5695.w)) * vec2(0.5, -0.5) + vec2(0.5), _8970).xy - vec3((_5730.xy / vec2(_5720.w)) * vec2(0.5, -0.5) + vec2(0.5), _8970).xy) * _258.lens.xy)) + 1, 8, 128);
highp float _5594 = _5310 / float(_5590);
highp vec4 _5745 = _258.view * vec4(_8230, 1.0);
highp vec4 _5555 = vec4(0.0);
highp float _5689;
int _8265 = 0;
highp float _8266 = _5745.w;
for (; (_8265 < _5590) && (_5555.z == 0.0); _8266 = _5689, _8265++)
{
highp vec4 _5780 = _258.view * vec4(_8230 + ((_2860[0] * _5594) * (float(_8265) + _3091)), 1.0);
highp vec4 _5770 = _5780;
highp vec3 _5794 = vec3((_5780.xy / vec2(_5770.w)) * vec2(0.5, -0.5) + vec2(0.5), _5770.w);
highp vec3 _5557 = _5794;
if ((any(lessThan(_5794.xy, vec2(0.0))) || any(greaterThanEqual(_5794.xy, vec2(1.0)))) || (_5557.z < _258.lens.z))
{
break;
}
highp vec3 _5559 = _5794;
ivec3 _5812 = ivec3(ivec2(_5794.xy * _258.lens.xy), 0);
ivec3 _5795 = _5812;
highp float _5857 = _258.lens.z / ((-texelFetch(t10s15, _5812.xy, _5795.z).x) * _258.lens.w + 1.0);
highp vec4 _5826 = texelFetch(t16s15, _5812.xy, _5795.z);
highp float _5827 = _5826.x;
if ((_5559.z > _5857) && ((_5559.z < (((_5827 < 1.0) ? (_258.lens.z / ((-_5827) * _258.lens.w + 1.0)) : _5857) + 0.02999999932944774627685546875)) || (_8266 < _5857)))
{
highp float _5644 = float(_8265) + _3091;
highp float _5649 = max(_5594 * _5644 + (-_5594), 0.0);
highp float _8268;
_8268 = _5594 * _5644;
highp float _8739;
highp float _8741;
int _8267 = 0;
highp float _8271 = _5649;
for (; _8267 < 7; _8271 = _8741, _8268 = _8739, _8267++)
{
highp float _5658 = (_8271 + _8268) * 0.5;
highp vec4 _5878 = _258.view * vec4(_8230 + (_2860[0] * _5658), 1.0);
highp vec4 _5868 = _5878;
highp vec3 _5892 = vec3((_5878.xy / vec2(_5868.w)) * vec2(0.5, -0.5) + vec2(0.5), _5868.w);
highp vec3 _5566 = _5892;
ivec3 _5910 = ivec3(ivec2(_5892.xy * _258.lens.xy), 0);
ivec3 _5893 = _5910;
highp float _5955 = _258.lens.z / ((-texelFetch(t10s15, _5910.xy, _5893.z).x) * _258.lens.w + 1.0);
highp vec4 _5924 = texelFetch(t16s15, _5910.xy, _5893.z);
highp float _5925 = _5924.x;
if ((_5566.z > _5955) && ((_5566.z < (((_5925 < 1.0) ? (_258.lens.z / ((-_5925) * _258.lens.w + 1.0)) : _5955) + 0.02999999932944774627685546875)) || (_8266 < _5955)))
{
_8741 = _8271;
_8739 = _5658;
}
else
{
_8741 = _5658;
_8739 = _8268;
}
}
highp vec4 _5976 = _258.view * vec4(_8230 + (_2860[0] * _8268), 1.0);
highp vec4 _5966 = _5976;
_5555 = vec4((_5976.xy / vec2(_5966.w)) * vec2(0.5, -0.5) + vec2(0.5), 1.0, _8268);
}
_5689 = _5557.z;
}
_5290 = _5555;
}
bool _5330 = ((_5288.z > _258.lens.z) && all(greaterThan(_5547.xy, vec2(0.001000000047497451305389404296875)))) && all(lessThan(_5547.xy, vec2(0.999000012874603271484375)));
bool _8274;
if (((_5330 && _3295) && (!_3361)) && (_5290.z == 0.0))
{
ivec3 _5351 = ivec3(ivec2(_5547.xy * _258.lens.xy), 0);
ivec3 _5296 = _5351;
_8274 = min(texelFetch(t10s15, _5351.xy, _5296.z).x, min(min(texelFetch(t10s15, (_5351 + ivec3(2, 0, 0)).xy, (_5351 + ivec3(2, 0, 0)).z).x, texelFetch(t10s15, (_5351 - ivec3(2, 0, 0)).xy, (_5351 - ivec3(2, 0, 0)).z).x), min(texelFetch(t10s15, (_5351 + ivec3(0, 2, 0)).xy, (_5351 + ivec3(0, 2, 0)).z).x, texelFetch(t10s15, (_5351 - ivec3(0, 2, 0)).xy, (_5351 - ivec3(0, 2, 0)).z).x))) >= 1.0;
}
else
{
_8274 = _5330;
}
highp vec4 _5419 = vec4(_5290.xyz, 0.0);
highp vec2 _5422 = _5547.xy;
bvec2 _5423 = bvec2(_8274);
highp vec4 _5429 = vec4(vec2(_5423.x ? _5422.x : vec2(0.0).x, _5423.y ? _5422.y : vec2(0.0).y), float(_8274), 1.0);
bvec4 _5430 = bvec4(_5290.z > 0.0);
_2858.x = (_5290.z > 0.0) ? _5290.w : length(_8264 - _8230);
_2865[0] = vec4(_5430.x ? _5419.x : _5429.x, _5430.y ? _5419.y : _5429.y, _5430.z ? _5419.z : _5429.z, _5430.w ? _5419.w : _5429.w);
highp vec3 _5992 = _8230;
highp vec3 _5993 = _2860[2];
highp vec3 _8286;
do
{
if (_258.ray.w > 0.0)
{
_8286 = _5992 + (_2860[2] * clamp(min((_5993.y < (-0.001000000047497451305389404296875)) ? ((-_5992.y) / _5993.y) : 30.0, (_5993.z < (-0.001000000047497451305389404296875)) ? (((-_258.around_.y) - _5992.z) / _5993.z) : 30.0), 0.0, 30.0));
break;
}
for (int _8285 = 0; _8285 < 24; _8285++)
{
highp float _6191 = length(_5992.xz);
highp float _6212 = (_5992.y < 4.0) ? ((_6191 < 5.0) ? _5992.y : (4.0 - length(vec2(_6191 - 5.0, 4.0 - _5992.y)))) : (_258.soft.z - _6191);
if (_6212 < 0.00200000009499490261077880859375)
{
break;
}
_5992 += (_2860[2] * _6212);
}
_8286 = _5992;
break;
} while(false);
highp vec4 _6239 = _258.view * vec4(_8286, 1.0);
highp vec4 _6229 = _6239;
highp vec3 _6253 = vec3((_6239.xy / vec2(_6229.w)) * vec2(0.5, -0.5) + vec2(0.5), _6229.w);
highp vec3 _5994 = _6253;
highp vec4 _5996 = vec4(0.0);
if (_3295)
{
highp float _6016 = min(length(_8286 - _8230), 3.5);
highp vec4 _6411 = _258.view * vec4(_8230 + (_2860[2] * _6016), 1.0);
highp vec4 _6401 = _6411;
highp vec4 _6436 = _258.view * vec4(_8230, 1.0);
highp vec4 _6426 = _6436;
int _6296 = clamp(int(length((vec3((_6411.xy / vec2(_6401.w)) * vec2(0.5, -0.5) + vec2(0.5), _8970).xy - vec3((_6436.xy / vec2(_6426.w)) * vec2(0.5, -0.5) + vec2(0.5), _8970).xy) * _258.lens.xy)) + 1, 8, 128);
highp float _6300 = _6016 / float(_6296);
highp vec4 _6451 = _258.view * vec4(_8230, 1.0);
highp vec4 _6261 = vec4(0.0);
highp float _6395;
int _8287 = 0;
highp float _8288 = _6451.w;
for (; (_8287 < _6296) && (_6261.z == 0.0); _8288 = _6395, _8287++)
{
highp vec4 _6486 = _258.view * vec4(_8230 + ((_2860[2] * _6300) * (float(_8287) + _3091)), 1.0);
highp vec4 _6476 = _6486;
highp vec3 _6500 = vec3((_6486.xy / vec2(_6476.w)) * vec2(0.5, -0.5) + vec2(0.5), _6476.w);
highp vec3 _6263 = _6500;
if ((any(lessThan(_6500.xy, vec2(0.0))) || any(greaterThanEqual(_6500.xy, vec2(1.0)))) || (_6263.z < _258.lens.z))
{
break;
}
highp vec3 _6265 = _6500;
ivec3 _6518 = ivec3(ivec2(_6500.xy * _258.lens.xy), 0);
ivec3 _6501 = _6518;
highp float _6563 = _258.lens.z / ((-texelFetch(t10s15, _6518.xy, _6501.z).x) * _258.lens.w + 1.0);
highp vec4 _6532 = texelFetch(t16s15, _6518.xy, _6501.z);
highp float _6533 = _6532.x;
if ((_6265.z > _6563) && ((_6265.z < (((_6533 < 1.0) ? (_258.lens.z / ((-_6533) * _258.lens.w + 1.0)) : _6563) + 0.02999999932944774627685546875)) || (_8288 < _6563)))
{
highp float _6350 = float(_8287) + _3091;
highp float _6355 = max(_6300 * _6350 + (-_6300), 0.0);
highp float _8290;
_8290 = _6300 * _6350;
highp float _8743;
highp float _8745;
int _8289 = 0;
highp float _8293 = _6355;
for (; _8289 < 7; _8293 = _8745, _8290 = _8743, _8289++)
{
highp float _6364 = (_8293 + _8290) * 0.5;
highp vec4 _6584 = _258.view * vec4(_8230 + (_2860[2] * _6364), 1.0);
highp vec4 _6574 = _6584;
highp vec3 _6598 = vec3((_6584.xy / vec2(_6574.w)) * vec2(0.5, -0.5) + vec2(0.5), _6574.w);
highp vec3 _6272 = _6598;
ivec3 _6616 = ivec3(ivec2(_6598.xy * _258.lens.xy), 0);
ivec3 _6599 = _6616;
highp float _6661 = _258.lens.z / ((-texelFetch(t10s15, _6616.xy, _6599.z).x) * _258.lens.w + 1.0);
highp vec4 _6630 = texelFetch(t16s15, _6616.xy, _6599.z);
highp float _6631 = _6630.x;
if ((_6272.z > _6661) && ((_6272.z < (((_6631 < 1.0) ? (_258.lens.z / ((-_6631) * _258.lens.w + 1.0)) : _6661) + 0.02999999932944774627685546875)) || (_8288 < _6661)))
{
_8745 = _8293;
_8743 = _6364;
}
else
{
_8745 = _6364;
_8743 = _8290;
}
}
highp vec4 _6682 = _258.view * vec4(_8230 + (_2860[2] * _8290), 1.0);
highp vec4 _6672 = _6682;
_6261 = vec4((_6682.xy / vec2(_6672.w)) * vec2(0.5, -0.5) + vec2(0.5), 1.0, _8290);
}
_6395 = _6263.z;
}
_5996 = _6261;
}
bool _6036 = ((_5994.z > _258.lens.z) && all(greaterThan(_6253.xy, vec2(0.001000000047497451305389404296875)))) && all(lessThan(_6253.xy, vec2(0.999000012874603271484375)));
bool _8296;
if (((_6036 && _3295) && (!_3361)) && (_5996.z == 0.0))
{
ivec3 _6057 = ivec3(ivec2(_6253.xy * _258.lens.xy), 0);
ivec3 _6002 = _6057;
_8296 = min(texelFetch(t10s15, _6057.xy, _6002.z).x, min(min(texelFetch(t10s15, (_6057 + ivec3(2, 0, 0)).xy, (_6057 + ivec3(2, 0, 0)).z).x, texelFetch(t10s15, (_6057 - ivec3(2, 0, 0)).xy, (_6057 - ivec3(2, 0, 0)).z).x), min(texelFetch(t10s15, (_6057 + ivec3(0, 2, 0)).xy, (_6057 + ivec3(0, 2, 0)).z).x, texelFetch(t10s15, (_6057 - ivec3(0, 2, 0)).xy, (_6057 - ivec3(0, 2, 0)).z).x))) >= 1.0;
}
else
{
_8296 = _6036;
}
highp vec4 _6125 = vec4(_5996.xyz, 0.0);
highp vec2 _6128 = _6253.xy;
bvec2 _6129 = bvec2(_8296);
highp vec4 _6135 = vec4(vec2(_6129.x ? _6128.x : vec2(0.0).x, _6129.y ? _6128.y : vec2(0.0).y), float(_8296), 1.0);
bvec4 _6136 = bvec4(_5996.z > 0.0);
_2858.z = (_5996.z > 0.0) ? _5996.w : length(_8286 - _8230);
_2865[2] = vec4(_6136.x ? _6125.x : _6135.x, _6136.y ? _6125.y : _6135.y, _6136.z ? _6125.z : _6135.z, _6136.w ? _6125.w : _6135.w);
}
else
{
_2858 = vec3(_2858.y);
for (int _8251 = 0; _8251 < 3; _8251 += 2)
{
highp vec4 _6707 = _258.view * vec4(_8230 + (_2860[_8251] * _2858.y), 1.0);
highp vec4 _6697 = _6707;
highp vec3 _6721 = vec3((_6707.xy / vec2(_6697.w)) * vec2(0.5, -0.5) + vec2(0.5), _6697.w);
highp vec3 _2885 = _6721;
highp vec2 _3503 = _6721.xy;
bvec2 _3507 = bvec2(((((_2865[1].z > 0.0) && (_2885.z > _258.lens.z)) && all(greaterThan(_6721.xy, vec2(0.001000000047497451305389404296875)))) && all(lessThan(_6721.xy, vec2(0.999000012874603271484375)))) && ((((_2865[1].w == 0.0) || (!_3295)) || _3361) || (texelFetch(t10s15, ivec3(ivec2(_6721.xy * _258.lens.xy), 0).xy, 0).x >= 1.0)));
_2865[_8251] = vec4(vec2(_3507.x ? _3503.x : _2865[1].xy.x, _3507.y ? _3503.y : _2865[1].xy.y), _2865[1].zw);
}
}
}
}
highp vec2 _3532 = dFdx(_2865[1].xy) * _258.lens.xy;
highp vec2 _3540 = dFdy(_2865[1].xy) * _258.lens.xy;
highp float _3554 = clamp(0.5 * log2(max(min(dot(_3532, _3532), dot(_3540, _3540)), 9.9999999747524270787835121154785e-07)), 0.0, float(_3295 ? 1 : 3));
highp vec3 _8353;
_8353 = vec3(0.0);
highp vec3 _3681;
for (int _8297 = 0; _8297 < 3; _8353 = _3681, _8297++)
{
highp vec3 _8687;
if (_2865[_8297].z > 0.0)
{
highp vec3 _8668;
if (_3302 > 0.0)
{
highp float _3572 = (_3302 * 0.5) * _258.pane.z;
highp float _3577 = fract(sin(dot(gl_FragCoord.xy, vec2(12.98980045318603515625, 78.233001708984375))) * 43758.546875) * 6.283185482025146484375;
highp vec3 _8667;
_8667 = vec3(0.0);
highp vec3 _3622;
for (int _8666 = 0; _8666 < 16; _8667 = _3622, _8666++)
{
highp float _3587 = float(_8666) * 2.3999631404876708984375 + _3577;
highp float _3619 = max(log2((_3572 * _258.lens.y) * 0.3499999940395355224609375), 0.0);
highp vec2 _6740 = vec2(exp2(ceil(_3619)) * 0.5) / _258.lens.xy;
_3622 = _8667 + textureLod(t9s3, clamp(_2865[_8297].xy + (vec2((cos(_3587) * _258.lens.y) / _258.lens.x, sin(_3587)) * (sqrt((float(_8666) + 0.5) * 0.0625) * _3572)), _6740, vec2(1.0) - _6740), _3619).xyz;
}
_8668 = _8667 * vec3(0.0625);
}
else
{
highp vec2 _6764 = vec2(exp2(ceil(_3554)) * 0.5) / _258.lens.xy;
_8668 = textureLod(t9s3, clamp(_2865[_8297].xy, _6764, vec2(1.0) - _6764), _3554).xyz;
}
highp vec3 _6785 = pow(clamp(_8668, vec3(0.0), vec3(1.0)), vec3(2.2000000476837158203125));
highp vec3 _6789 = vec3(2.5099999904632568359375) - (_6785 * 2.4300000667572021484375);
highp vec3 _6793 = vec3(0.02999999932944774627685546875) - (_6785 * 0.589999973773956298828125);
_8687 = ((sqrt(_6793 * _6793 + ((_6789 * 0.560000002384185791015625) * _6785)) - _6793) / (_6789 * 2.0)) * vec3(1.515151500701904296875);
}
else
{
highp vec3 _3649 = _8230 + (_2860[_8297] * _2858[_8297]);
highp vec3 _2904 = _3649;
highp vec3 _8665;
do
{
if (_258.ray.w > 0.0)
{
highp vec3 _6812 = normalize(_3649 - vec3(0.0, 1.0, 0.0));
highp vec2 _6876 = vec2(atan(_6812.x, -_6812.z) * 0.15915493667125701904296875 + 0.5, acos(clamp(_6812.y, -1.0, 1.0)) * 0.3183098733425140380859375);
highp float _6918 = clamp(_6876.y, 0.015625, 0.984375);
highp float _6925 = ceil(0.0);
highp vec3 _8664;
if (true)
{
_8664 = textureLod(t21s1, vec2(_6876.x, clamp(_6876.y, 0.00390625, 0.99609375)), 0.0).xyz;
}
else
{
highp float _6953 = floor(0.0);
_8664 = textureLod(t22s1, vec3(_6876.x, _6918, _6953 - 1.0), 0.0).xyz;
}
highp float _6964 = fract(0.0);
highp vec3 _6966 = mix(_8664, textureLod(t22s1, vec3(_6876.x, _6918, max(_6925 - 1.0, 0.0)), 0.0).xyz, vec3(_6964));
_8665 = (_6966 * _6966) * 4.0;
break;
}
highp vec3 _6816 = normalize(_3649 - _258.eye.xyz);
highp vec3 _6847 = ((mix(_258.floor_.xyz, _258.wall.xyz, vec3(smoothstep(0.550000011920928955078125, 1.0, length(_3649.xz) / _258.soft.z))) * ((-_258.top.w) * smoothstep(0.0199999995529651641845703125, 0.4199999868869781494140625, _6816.y) + 1.0)) * (_258.right.w * exp(dot(_3649.xz, _3649.xz) * (-0.100000001490116119384765625)) + _258.left.w)) * _258.floor_.w;
highp vec3 _8663;
if ((_2904.y < 0.00999999977648258209228515625) && (length(_3649.xz) < (_258.soft.z * 0.75)))
{
highp float _8650;
do
{
highp vec4 _7038 = _258.light * vec4(_3649, 1.0);
highp vec4 _7017 = _7038;
highp vec2 _7043 = _7038.xy * vec2(0.5, -0.5) + vec2(0.5);
highp float _7046 = fract(sin(dot(gl_FragCoord.xy, vec2(12.98980045318603515625, 78.233001708984375))) * 43758.546875) * 6.283185482025146484375;
if (any(lessThan(_7043, vec2(0.0))) || any(greaterThan(_7043, vec2(1.0))))
{
_8650 = 1.0;
break;
}
highp float _8648;
if (_258.soft.w > 0.0)
{
highp float _8645;
_8645 = 0.0;
highp float _7098;
for (int _8644 = 7; _8644 < 48; _8645 = _7098, _8644 += 5)
{
highp float _7069 = float(_8644) * 2.3999631404876708984375 + _7046;
highp float _7091 = _7017.z - 0.00200000009499490261077880859375;
_7098 = _8645 + textureLod(t5s2, vec3(vec3(_7043 + (vec2(cos(_7069), sin(_7069)) * (sqrt((float(_8644) + 0.5) * 0.02083333395421504974365234375) * _258.soft.x)), _7091).xy, _7091), 0.0);
}
if ((_8645 < 0.001000000047497451305389404296875) || (_8645 > 8.99899959564208984375))
{
_8650 = _8645 * 0.111111111938953399658203125;
break;
}
_8648 = _8645;
}
else
{
_8648 = 0.0;
}
highp float _8647;
_8647 = _8648;
highp float _8864;
for (uint _8646 = 0u; _8646 < 48u; _8647 = _8864, _8646++)
{
if (((_258.soft.w > 0.0) && (_8646 >= 7u)) && ((_8646 % 5u) == 2u))
{
_8864 = _8647;
continue;
}
highp float _7134 = float(_8646) * 2.3999631404876708984375 + _7046;
highp float _7156 = _7017.z - 0.00200000009499490261077880859375;
_8864 = _8647 + textureLod(t5s2, vec3(vec3(_7043 + (vec2(cos(_7134), sin(_7134)) * (sqrt((float(_8646) + 0.5) * 0.02083333395421504974365234375) * _258.soft.x)), _7156).xy, _7156), 0.0);
}
_8650 = _8647 * 0.02083333395421504974365234375;
break;
} while(false);
highp float _8653;
do
{
highp vec2 _7205 = (_258.under * vec4(_3649, 1.0)).xy * vec2(0.5, -0.5) + vec2(0.5);
highp float _7210 = fract(sin(dot(gl_FragCoord.xy + vec2(7.0), vec2(12.98980045318603515625, 78.233001708984375))) * 43758.546875) * 6.283185482025146484375;
if (any(greaterThan(abs(_7205 - vec2(0.5)), vec2(0.5 + _258.soft.y))))
{
_8653 = 0.0;
break;
}
highp float _8652;
_8652 = 0.0;
highp float _7266;
for (int _8651 = 0; _8651 < 64; _8652 = _7266, _8651++)
{
highp float _7232 = float(_8651) * 2.3999631404876708984375 + _7210;
highp float _7237 = sqrt((float(_8651) + 0.5) * 0.015625);
_7266 = exp(textureLod(t6s3, _7205 + ((vec2(cos(_7232), sin(_7232)) * _7237) * _258.soft.y), 0.0).x * (-9.0)) * ((-(_7237 * _7237)) * 0.60000002384185791015625 + 1.0) + _8652;
}
_8653 = _8652 * 0.0223214291036128997802734375;
break;
} while(false);
highp vec3 _7297 = vec3(mix(_258.low.w, 1.0, _8650) * ((-_258.high.w) * clamp(_8653, 0.0, 1.0) + 1.0));
highp vec3 _8654;
if (_258.pane.w > 0.0)
{
highp vec2 _7324 = (_258.light * vec4(_3649, 1.0)).xy * vec2(0.3333333432674407958984375, -0.3333333432674407958984375) + vec2(0.5);
highp vec3 _7336 = textureLod(t14s3, _7324, 0.0).xyz;
bvec3 _7337 = bvec3(any(greaterThan(abs(_7324 - vec2(0.5)), vec2(0.4979999959468841552734375))));
_8654 = _7297 * vec3(_7337.x ? vec3(1.0).x : _7336.x, _7337.y ? vec3(1.0).y : _7336.y, _7337.z ? vec3(1.0).z : _7336.z);
}
else
{
_8654 = _7297;
}
_8663 = _6847 * _8654;
}
else
{
_8663 = _6847;
}
_8665 = _8663;
break;
} while(false);
_8687 = _8665;
}
highp vec3 _8690;
if (_2865[_8297].w > 0.0)
{
highp vec3 _2906 = _2860[_8297];
highp vec3 _8685;
do
{
if (_258.ray.w > 0.0)
{
_8685 = vec3(0.0);
break;
}
highp vec3 _7341 = _2860[_8297];
highp vec3 _8684;
do
{
if (_258.ray.w > 0.0)
{
highp vec3 _7377 = _2860[_8297];
highp vec2 _7469 = vec2(atan(_7377.x, -_7377.z) * 0.15915493667125701904296875 + 0.5, acos(clamp(_7377.y, -1.0, 1.0)) * 0.3183098733425140380859375);
highp float _7506 = (_3042 < 0.25) ? (_3042 * 4.0) : ((_3042 < 0.4000000059604644775390625) ? ((_3042 - 0.25) * 6.666666507720947265625 + 1.0) : min((_3042 - 0.4000000059604644775390625) * 5.0 + 2.0, 5.0));
highp float _7511 = clamp(_7469.y, 0.015625, 0.984375);
highp vec3 _8683;
if (_7506 < 1.0)
{
_8683 = textureLod(t21s1, vec2(_7469.x, clamp(_7469.y, 0.00390625, 0.99609375)), 0.0).xyz;
}
else
{
_8683 = textureLod(t22s1, vec3(_7469.x, _7511, floor(_7506) - 1.0), 0.0).xyz;
}
highp vec3 _7559 = mix(_8683, textureLod(t22s1, vec3(_7469.x, _7511, max(ceil(_7506) - 1.0, 0.0)), 0.0).xyz, vec3(fract(_7506)));
_8684 = (_7559 * _7559) * 4.0;
break;
}
highp float _7411 = _3042 * 0.85000002384185791015625 + 0.0500000007450580596923828125;
_8684 = ((mix(_258.low.xyz, _258.high.xyz, vec3(smoothstep((-_3042) * 0.60000002384185791015625 + (-0.3499999940395355224609375), _3042 * 0.60000002384185791015625 + 0.3499999940395355224609375, _7341.y))) + ((_258.left.xyz * smoothstep(0.86000001430511474609375 - _7411, _7411 * 0.3499999940395355224609375 + 0.920000016689300537109375, dot(_2860[_8297], vec3(-0.77469348907470703125, 0.48418343067169189453125, 0.40671408176422119140625)))) * ((-0.800000011920928955078125) * _3042 + 1.0))) + ((_258.right.xyz * smoothstep(0.930000007152557373046875 - _7411, _7411 * 0.3499999940395355224609375 + 0.9700000286102294921875, dot(_2860[_8297], vec3(0.914881527423858642578125, 0.3326841890811920166015625, 0.22872038185596466064453125)))) * ((-0.75) * _3042 + 1.0))) + ((_258.top.xyz * smoothstep(0.699999988079071044921875 - _7411, _7411 * 0.20000000298023223876953125 + 0.89999997615814208984375, _7341.y)) * ((-0.699999988079071044921875) * _3042 + 1.0));
break;
} while(false);
_8685 = max(_8684 - mix(_258.low.xyz, _258.high.xyz, vec3(smoothstep((-_3042) * 0.60000002384185791015625 + (-0.3499999940395355224609375), _3042 * 0.60000002384185791015625 + 0.3499999940395355224609375, _2906.y))), vec3(0.0));
break;
} while(false);
_8690 = _8687 + _8685;
}
else
{
_8690 = _8687;
}
_3681 = _8690 * vec3(float(_8297 == 0), float(_8297 == 1), float(_8297 == 2)) + _8353;
}
highp vec3 _3689 = _8353 * _8311.xyz;
highp vec3 _8548;
if (_848.stain.w > 0.0)
{
_8548 = _3689 * pow(max(_848.stain.xyz, vec3(9.9999997473787516355514526367188e-05)), vec3(_8221 * _848.stain.w));
}
else
{
_8548 = _3689;
}
highp vec3 _3713 = normalize(_2942 + _258.sun.xyz);
highp float _3717 = clamp(dot(_3039, _258.sun.xyz), 0.0, 1.0);
highp float _3721 = clamp(dot(_3039, _2942), 0.0, 1.0);
highp float _3726 = clamp(dot(_3039, _3713), 0.0, 1.0);
highp float _3737 = (_848.glass.y - 1.0) / (_848.glass.y + 1.0);
highp vec3 _3746 = mix(vec3(_3737 * _3737), _8311.xyz, vec3(_3045));
highp vec3 _3754 = (_8311.xyz * (1.0 - _3045)) * ((-_8200) * _3047 + 1.0);
highp float _3758 = max(_3042 * _3042, 0.00999999977648258209228515625);
highp float _3763 = _3758 * 0.5;
highp float _3770 = (_3726 * _3726) * (_3758 * _3758 + (-1.0)) + 1.0;
highp vec3 _8530;
if (_3717 > 0.0)
{
highp float _3812 = _258.soft.x * 0.3499999940395355224609375;
highp float _8529;
do
{
highp vec4 _7587 = _258.light * vec4(v_pos + (_3039 * 0.01200000010430812835693359375), 1.0);
highp vec4 _7566 = _7587;
highp vec2 _7592 = _7587.xy * vec2(0.5, -0.5) + vec2(0.5);
highp float _7595 = fract(sin(dot(gl_FragCoord.xy, vec2(12.98980045318603515625, 78.233001708984375))) * 43758.546875) * 6.283185482025146484375;
if (any(lessThan(_7592, vec2(0.0))) || any(greaterThan(_7592, vec2(1.0))))
{
_8529 = 1.0;
break;
}
highp float _8527;
if (_258.soft.w > 0.0)
{
highp float _8524;
_8524 = 0.0;
highp float _7647;
for (int _8523 = 7; _8523 < 48; _8524 = _7647, _8523 += 5)
{
highp float _7618 = float(_8523) * 2.3999631404876708984375 + _7595;
highp float _7640 = _7566.z - 0.00200000009499490261077880859375;
_7647 = _8524 + textureLod(t5s2, vec3(vec3(_7592 + (vec2(cos(_7618), sin(_7618)) * (sqrt((float(_8523) + 0.5) * 0.02083333395421504974365234375) * _3812)), _7640).xy, _7640), 0.0);
}
if ((_8524 < 0.001000000047497451305389404296875) || (_8524 > 8.99899959564208984375))
{
_8529 = _8524 * 0.111111111938953399658203125;
break;
}
_8527 = _8524;
}
else
{
_8527 = 0.0;
}
highp float _8526;
_8526 = _8527;
highp float _8825;
for (uint _8525 = 0u; _8525 < 48u; _8526 = _8825, _8525++)
{
if (((_258.soft.w > 0.0) && (_8525 >= 7u)) && ((_8525 % 5u) == 2u))
{
_8825 = _8526;
continue;
}
highp float _7683 = float(_8525) * 2.3999631404876708984375 + _7595;
highp float _7705 = _7566.z - 0.00200000009499490261077880859375;
_8825 = _8526 + textureLod(t5s2, vec3(vec3(_7592 + (vec2(cos(_7683), sin(_7683)) * (sqrt((float(_8525) + 0.5) * 0.02083333395421504974365234375) * _3812)), _7705).xy, _7705), 0.0);
}
_8529 = _8526 * 0.02083333395421504974365234375;
break;
} while(false);
highp vec3 _7754 = textureLod(t23s3, vec2(dot(v_pos, _258.sunny_x.xyz) + _258.sunny_x.w, dot(v_pos, _258.sunny_y.xyz) + _258.sunny_y.w), 0.0).xyz;
bvec3 _7755 = bvec3(_258.ray.w > 0.0);
_8530 = vec3(_7755.x ? _7754.x : vec3(1.0).x, _7755.y ? _7754.y : vec3(1.0).y, _7755.z ? _7754.z : vec3(1.0).z) * _8529;
}
else
{
_8530 = vec3(0.0);
}
highp vec3 _3834 = _3746 + ((max(vec3(1.0 - _3042), _3746) - _3746) * pow(0.999000012874603271484375 - _3721, 5.0));
highp vec3 _2929 = _3039;
highp vec3 _8538;
do
{
if (_258.ray.w > 0.0)
{
highp vec3 _7759 = _3039;
highp vec2 _7851 = vec2(atan(_7759.x, -_7759.z) * 0.15915493667125701904296875 + 0.5, acos(clamp(_7759.y, -1.0, 1.0)) * 0.3183098733425140380859375);
highp float _7893 = clamp(_7851.y, 0.015625, 0.984375);
highp float _7900 = ceil(5.0);
highp vec3 _8537;
if (false)
{
_8537 = textureLod(t21s1, vec2(_7851.x, clamp(_7851.y, 0.00390625, 0.99609375)), 0.0).xyz;
}
else
{
highp float _7928 = floor(5.0);
_8537 = textureLod(t22s1, vec3(_7851.x, _7893, _7928 - 1.0), 0.0).xyz;
}
highp float _7939 = fract(5.0);
highp vec3 _7941 = mix(_8537, textureLod(t22s1, vec3(_7851.x, _7893, max(_7900 - 1.0, 0.0)), 0.0).xyz, vec3(_7939));
_8538 = (_7941 * _7941) * 4.0;
break;
}
_8538 = ((mix(_258.low.xyz, _258.high.xyz, vec3(smoothstep(-0.9500000476837158203125, 0.9500000476837158203125, _2929.y))) + ((_258.left.xyz * smoothstep(-0.040000021457672119140625, 1.23500001430511474609375, dot(_3039, vec3(-0.77469348907470703125, 0.48418343067169189453125, 0.40671408176422119140625)))) * 0.199999988079071044921875)) + ((_258.right.xyz * smoothstep(0.0299999713897705078125, 1.2850000858306884765625, dot(_3039, vec3(0.914881527423858642578125, 0.3326841890811920166015625, 0.22872038185596466064453125)))) * 0.25)) + ((_258.top.xyz * smoothstep(-0.2000000476837158203125, 1.0799999237060546875, _2929.y)) * 0.300000011920928955078125);
break;
} while(false);
highp vec3 _3860 = reflect(-_2942, _3039);
highp vec3 _2931 = _3860;
highp vec3 _8542;
do
{
if (_258.ray.w > 0.0)
{
highp vec3 _7948 = _3860;
highp vec2 _8040 = vec2(atan(_7948.x, -_7948.z) * 0.15915493667125701904296875 + 0.5, acos(clamp(_7948.y, -1.0, 1.0)) * 0.3183098733425140380859375);
highp float _8077 = (_3042 < 0.25) ? (_3042 * 4.0) : ((_3042 < 0.4000000059604644775390625) ? ((_3042 - 0.25) * 6.666666507720947265625 + 1.0) : min((_3042 - 0.4000000059604644775390625) * 5.0 + 2.0, 5.0));
highp float _8082 = clamp(_8040.y, 0.015625, 0.984375);
highp vec3 _8541;
if (_8077 < 1.0)
{
_8541 = textureLod(t21s1, vec2(_8040.x, clamp(_8040.y, 0.00390625, 0.99609375)), 0.0).xyz;
}
else
{
_8541 = textureLod(t22s1, vec3(_8040.x, _8082, floor(_8077) - 1.0), 0.0).xyz;
}
highp vec3 _8130 = mix(_8541, textureLod(t22s1, vec3(_8040.x, _8082, max(ceil(_8077) - 1.0, 0.0)), 0.0).xyz, vec3(fract(_8077)));
_8542 = (_8130 * _8130) * 4.0;
break;
}
highp float _7982 = _3042 * 0.85000002384185791015625 + 0.0500000007450580596923828125;
_8542 = ((mix(_258.low.xyz, _258.high.xyz, vec3(smoothstep((-_3042) * 0.60000002384185791015625 + (-0.3499999940395355224609375), _3042 * 0.60000002384185791015625 + 0.3499999940395355224609375, _2931.y))) + ((_258.left.xyz * smoothstep(0.86000001430511474609375 - _7982, _7982 * 0.3499999940395355224609375 + 0.920000016689300537109375, dot(_3860, vec3(-0.77469348907470703125, 0.48418343067169189453125, 0.40671408176422119140625)))) * ((-0.800000011920928955078125) * _3042 + 1.0))) + ((_258.right.xyz * smoothstep(0.930000007152557373046875 - _7982, _7982 * 0.3499999940395355224609375 + 0.9700000286102294921875, dot(_3860, vec3(0.914881527423858642578125, 0.3326841890811920166015625, 0.22872038185596466064453125)))) * ((-0.75) * _3042 + 1.0))) + ((_258.top.xyz * smoothstep(0.699999988079071044921875 - _7982, _7982 * 0.20000000298023223876953125 + 0.89999997615814208984375, _2931.y)) * ((-0.699999988079071044921875) * _3042 + 1.0));
break;
} while(false);
highp vec3 _8138 = (((((_3754 * vec3(0.3183098733425140380859375) + ((_3746 + ((vec3(1.0) - _3746) * pow(1.0 - clamp(dot(_2942, _3713), 0.0, 1.0), 5.0))) * ((((_3758 * _3758) / ((3.1415927410125732421875 * _3770) * _3770)) * 0.25) / ((_3717 * ((-_3758) * 0.5 + 1.0) + _3763) * ((_3721 + 0.001000000047497451305389404296875) * ((-_3758) * 0.5 + 1.0) + _3763))))) * _3717) * _8530) * _258.beam.xyz + ((_3754 * _8538) * _2817.x)) + ((_3834 * _8542 + ((_8548 * (_8200 * _3047)) * (vec3(1.0) - _3834))) + _8581)) * 0.660000026226043701171875;
_entryPointOutput = vec4(pow(clamp((_8138 * ((_8138 * 2.5099999904632568359375) + vec3(0.02999999932944774627685546875))) / (_8138 * ((_8138 * 2.4300000667572021484375) + vec3(0.589999973773956298828125)) + vec3(0.14000000059604644775390625)), vec3(0.0), vec3(1.0)), vec3(0.4545454680919647216796875)), 1.0);
}

