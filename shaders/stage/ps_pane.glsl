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
} _23;

uniform highp sampler2D t15s3;

layout(location = 0) out highp vec4 _entryPointOutput;

void main()
{
highp vec2 _239 = (((gl_FragCoord.xy / vec2(_23.pane.y)) - vec2(0.5)) * 1.5) + vec2(0.5);
highp float _320;
highp float _321;
highp vec3 _322;
_322 = vec3(0.0);
_321 = 0.0;
_320 = 0.0;
highp float _274;
highp vec3 _278;
highp float _290;
for (int _319 = 0; _319 < 48; _322 = _278, _321 = _274, _320 = _290, _319++)
{
highp float _247 = float(_319) * 2.3999631404876708984375;
highp vec2 _262 = vec2(cos(_247), sin(_247)) * (sqrt((float(_319) + 0.5) * 0.02083333395421504974365234375) * _23.soft.x);
highp vec4 _269 = textureLod(t15s3, _239 + _262, 0.0);
highp vec4 _226 = _269;
_274 = _321 + (1.0 - _226.w);
_278 = _322 + _269.xyz;
_290 = _320 + (1.0 - textureLod(t15s3, _239 + (_262 * 5.0), 3.0).w);
}
_entryPointOutput = vec4(vec3(1.0) - ((vec3(1.0) - ((_322 * vec3(0.02083333395421504974365234375)) * (1.10000002384185791015625 * smoothstep(0.550000011920928955078125, 1.0, _320 * 0.02083333395421504974365234375) + 0.449999988079071044921875))) * ((_321 * 0.02083333395421504974365234375) * _23.pane.w)), 1.0);
}

