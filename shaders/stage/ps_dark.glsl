#version 300 es
precision mediump float;
precision highp int;

uniform highp sampler2DShadow t5s2;

layout(location = 0) out highp vec4 _entryPointOutput;

void main()
{
highp float _466 = ((((((((textureLod(t5s2, vec3(vec3((gl_FragCoord.xy + vec2(-0.375)) * vec2(0.00390625), 0.999989986419677734375).xy, 0.999989986419677734375), 0.0) + textureLod(t5s2, vec3(vec3((gl_FragCoord.xy + vec2(-0.125, -0.375)) * vec2(0.00390625), 0.999989986419677734375).xy, 0.999989986419677734375), 0.0)) + textureLod(t5s2, vec3(vec3((gl_FragCoord.xy + vec2(0.125, -0.375)) * vec2(0.00390625), 0.999989986419677734375).xy, 0.999989986419677734375), 0.0)) + textureLod(t5s2, vec3(vec3((gl_FragCoord.xy + vec2(0.375, -0.375)) * vec2(0.00390625), 0.999989986419677734375).xy, 0.999989986419677734375), 0.0)) + textureLod(t5s2, vec3(vec3((gl_FragCoord.xy + vec2(-0.375, -0.125)) * vec2(0.00390625), 0.999989986419677734375).xy, 0.999989986419677734375), 0.0)) + textureLod(t5s2, vec3(vec3((gl_FragCoord.xy + vec2(-0.125)) * vec2(0.00390625), 0.999989986419677734375).xy, 0.999989986419677734375), 0.0)) + textureLod(t5s2, vec3(vec3((gl_FragCoord.xy + vec2(0.125, -0.125)) * vec2(0.00390625), 0.999989986419677734375).xy, 0.999989986419677734375), 0.0)) + textureLod(t5s2, vec3(vec3((gl_FragCoord.xy + vec2(0.375, -0.125)) * vec2(0.00390625), 0.999989986419677734375).xy, 0.999989986419677734375), 0.0)) + textureLod(t5s2, vec3(vec3((gl_FragCoord.xy + vec2(-0.375, 0.125)) * vec2(0.00390625), 0.999989986419677734375).xy, 0.999989986419677734375), 0.0)) + textureLod(t5s2, vec3(vec3((gl_FragCoord.xy + vec2(-0.125, 0.125)) * vec2(0.00390625), 0.999989986419677734375).xy, 0.999989986419677734375), 0.0);
_entryPointOutput = vec4(((((((_466 + textureLod(t5s2, vec3(vec3((gl_FragCoord.xy + vec2(0.125)) * vec2(0.00390625), 0.999989986419677734375).xy, 0.999989986419677734375), 0.0)) + textureLod(t5s2, vec3(vec3((gl_FragCoord.xy + vec2(0.375, 0.125)) * vec2(0.00390625), 0.999989986419677734375).xy, 0.999989986419677734375), 0.0)) + textureLod(t5s2, vec3(vec3((gl_FragCoord.xy + vec2(-0.375, 0.375)) * vec2(0.00390625), 0.999989986419677734375).xy, 0.999989986419677734375), 0.0)) + textureLod(t5s2, vec3(vec3((gl_FragCoord.xy + vec2(-0.125, 0.375)) * vec2(0.00390625), 0.999989986419677734375).xy, 0.999989986419677734375), 0.0)) + textureLod(t5s2, vec3(vec3((gl_FragCoord.xy + vec2(0.125, 0.375)) * vec2(0.00390625), 0.999989986419677734375).xy, 0.999989986419677734375), 0.0)) + textureLod(t5s2, vec3(vec3((gl_FragCoord.xy + vec2(0.375)) * vec2(0.00390625), 0.999989986419677734375).xy, 0.999989986419677734375), 0.0)) * 0.0625);
}

