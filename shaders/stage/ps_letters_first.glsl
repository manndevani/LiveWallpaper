#version 300 es
precision mediump float;
precision highp int;

layout(std140) uniform b2
{
highp vec4 view;
highp vec4 at_;
highp vec4 grid;
highp vec4 spare[2];
} _78;

uniform highp sampler2D t1s15;
uniform highp sampler2D t2s15;

layout(location = 0) out highp vec4 _entryPointOutput;

void main()
{
highp vec4 _637;
do
{
highp vec2 _378 = floor(gl_FragCoord.xy);
highp vec4 _443 = vec4(0.0);
highp float _636;
_636 = 0.0;
highp float _639;
for (uint _635 = 0u; _635 < 12u; _636 = _639, _635++)
{
highp vec2 _485 = _378 * _78.view.zw + (((vec2(float(_635 % 3u), float(_635 / 3u)) + vec2(0.5)) * _78.view.zw) * vec2(0.3333333432674407958984375, 0.25));
highp vec4 _557 = texelFetch(t1s15, ivec3(ivec2(clamp(_485, vec2(0.0), _78.view.xy - vec2(1.0))), 0).xy, 0);
highp vec4 _448 = _557;
if (texelFetch(t2s15, ivec3(ivec2(clamp(_485, vec2(0.0), _78.view.xy - vec2(1.0))), 0).xy, 0).w > 0.0)
{
_443 += vec4(_557.xyz, 1.0);
_639 = _636;
}
else
{
_639 = _636 + (1.0 - _448.w);
}
}
highp float _522 = (_443.w < 12.0) ? (_636 / (12.0 - _443.w)) : 0.0;
highp vec4 _537 = vec4(_443.xyz / vec3(max(_443.w, 1.0)), _443.w * 0.083333335816860198974609375);
highp vec4 _361 = _537;
if (_361.w < 0.4000000059604644775390625)
{
_637 = vec4(0.20000000298023223876953125, 0.23999999463558197021484375, 0.3300000131130218505859375, ((_522 > 0.0599999986588954925537109375) ? floor(_522 * 5.0 + 1.0) : 0.0) * 0.0322580635547637939453125);
break;
}
highp float _617 = dot(_537.xyz, vec3(0.2989999949932098388671875, 0.58700001239776611328125, 0.114000000059604644775390625));
highp vec3 _406 = _537.xyz;
highp vec3 _630 = clamp(mix(vec3(dot(_406, vec3(0.2989999949932098388671875, 0.58700001239776611328125, 0.114000000059604644775390625))), _406, vec3(1.35000002384185791015625)), vec3(0.0), vec3(1.0));
highp vec3 _370 = _630;
highp float _410 = _370.x;
highp float _412 = _370.y;
highp float _414 = _370.z;
highp vec3 _427 = clamp((_630 / vec3(max(max(_410, max(_412, _414)), 0.20000000298023223876953125))) * mix(0.550000011920928955078125, 1.0, clamp(_617 * 1.2999999523162841796875, 0.0, 1.0)), vec3(0.0), vec3(1.0));
_370 = _427;
_637 = vec4(_427, floor(pow(clamp(_617 * 1.10000002384185791015625, 0.0, 1.0), 1.25) * 26.0 + 5.0) * 0.0322580635547637939453125);
break;
} while(false);
_entryPointOutput = _637;
}

