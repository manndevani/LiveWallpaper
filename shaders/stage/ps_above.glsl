#version 300 es
precision mediump float;
precision highp int;

uniform highp sampler2D t6s3;

layout(location = 0) out highp vec4 _entryPointOutput;

void main()
{
_entryPointOutput = vec4((-(((exp(textureLod(t6s3, gl_FragCoord.xy * vec2(0.0078125) + vec2(-0.001953125), 0.0).x * (-9.0)) + exp(textureLod(t6s3, gl_FragCoord.xy * vec2(0.0078125) + vec2(0.001953125, -0.001953125), 0.0).x * (-9.0))) + exp(textureLod(t6s3, gl_FragCoord.xy * vec2(0.0078125) + vec2(-0.001953125, 0.001953125), 0.0).x * (-9.0))) + exp(textureLod(t6s3, gl_FragCoord.xy * vec2(0.0078125) + vec2(0.001953125), 0.0).x * (-9.0)))) * 0.25 + 1.0);
}

