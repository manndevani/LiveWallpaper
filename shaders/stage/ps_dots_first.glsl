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
highp vec4 _645;
do
{
highp vec2 _398 = ((mat2(vec2(0.92387998104095458984375, 0.382679998874664306640625), vec2(-0.382679998874664306640625, 0.92387998104095458984375)) * ((floor(gl_FragCoord.xy) + _78.grid.xy) + vec2(0.5))) * _78.view.z) - vec2(_78.view.z * 0.5);
highp vec2 _400 = vec2(_78.view.z);
highp vec4 _451 = vec4(0.0);
highp float _644;
_644 = 0.0;
highp float _647;
for (uint _643 = 0u; _643 < 9u; _644 = _647, _643++)
{
highp vec2 _493 = ((vec2(float(_643 % 3u), float(_643 / 3u)) + vec2(0.5)) * _400) * vec2(0.3333333432674407958984375) + _398;
highp vec4 _565 = texelFetch(t1s15, ivec3(ivec2(clamp(_493, vec2(0.0), _78.view.xy - vec2(1.0))), 0).xy, 0);
highp vec4 _456 = _565;
if (texelFetch(t2s15, ivec3(ivec2(clamp(_493, vec2(0.0), _78.view.xy - vec2(1.0))), 0).xy, 0).w > 0.0)
{
_451 += vec4(_565.xyz, 1.0);
_647 = _644;
}
else
{
_647 = _644 + (1.0 - _456.w);
}
}
highp vec4 _545 = vec4(_451.xyz / vec3(max(_451.w, 1.0)), _451.w * 0.111111111938953399658203125);
highp vec4 _365 = _545;
if (_365.w < 0.300000011920928955078125)
{
_645 = vec4(0.4199999868869781494140625, 0.4199999868869781494140625, 0.4600000083446502685546875, ((_451.w < 9.0) ? (_644 / (9.0 - _451.w)) : 0.0) * 0.75);
break;
}
highp float _414 = 1.0 - dot(_545.xyz, vec3(0.2989999949932098388671875, 0.58700001239776611328125, 0.114000000059604644775390625));
highp vec3 _433 = _545.xyz;
_645 = vec4(clamp(mix(vec3(dot(_433, vec3(0.2989999949932098388671875, 0.58700001239776611328125, 0.114000000059604644775390625))), _433, vec3(1.5)), vec3(0.0), vec3(1.0)) * mix(0.949999988079071044921875, 0.7200000286102294921875, _414), clamp(0.949999988079071044921875 * max(_414, (max(_365.x, max(_365.y, _365.z)) - min(_365.x, min(_365.y, _365.z))) * 0.75) + 0.1599999964237213134765625, 0.0, 1.0));
break;
} while(false);
_entryPointOutput = _645;
}

