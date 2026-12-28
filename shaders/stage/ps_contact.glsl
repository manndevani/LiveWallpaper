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
} _31;

uniform highp sampler2D t6s3;

layout(location = 0) out highp vec4 _entryPointOutput;

void main()
{
highp vec2 _195 = ((gl_FragCoord.xy * vec2(0.00390625) + vec2(-0.5)) * (2.0 * _31.soft.y + 1.0)) + vec2(0.5);
highp float _244;
_244 = 0.0;
highp float _234;
for (int _243 = 0; _243 < 64; _244 = _234, _243++)
{
highp float _203 = float(_243) * 2.3999631404876708984375;
highp float _208 = sqrt((float(_243) + 0.5) * 0.015625);
_234 = (1.0 - textureLod(t6s3, _195 + ((vec2(cos(_203), sin(_203)) * _208) * _31.soft.y), 0.0).x) * ((-(_208 * _208)) * 0.60000002384185791015625 + 1.0) + _244;
}
_entryPointOutput = vec4((-_244) * 0.0223214291036128997802734375 + 1.0);
}

