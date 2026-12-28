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
} _55;

uniform highp sampler2D t6s3;

layout(location = 0) out highp vec4 _entryPointOutput;

void main()
{
highp float _206;
_206 = 0.0;
highp float _197;
for (int _205 = 0; _205 < 32; _206 = _197, _205++)
{
highp float _173 = float(_205) * 2.3999631404876708984375;
_197 = _206 + textureLod(t6s3, gl_FragCoord.xy * vec2(0.00390625) + (vec2(cos(_173), sin(_173)) * (sqrt((float(_205) + 0.5) * 0.03125) * _55.soft.x)), 0.0).x;
}
_entryPointOutput = vec4(_206 * 0.03125);
}

