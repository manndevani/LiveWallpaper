#version 300 es

layout(std140) uniform b1
{
mat4 view;
mat4 light;
mat4 under;
vec4 place;
mat3x4 turn;
vec4 eye;
vec4 sun;
vec4 soft;
vec4 beam;
vec4 low;
vec4 high;
vec4 left;
vec4 right;
vec4 top;
vec4 floor_;
vec4 wall;
vec4 pane;
vec4 lens;
vec4 ray;
vec4 ray_x;
vec4 ray_y;
vec4 sunny_x;
vec4 sunny_y;
vec4 around_;
} _48;

layout(std140) uniform b3
{
uint shape_corner;
uint shape_step;
uint shape_at;
uint shape_first;
uint shape_count;
} _226;

uniform highp sampler2D vt2s15;
uniform highp usampler2D vt1s15;
uniform highp sampler2D vt0s15;

layout(location = 0) in vec3 i_pos;
layout(location = 1) in vec4 i_n;
layout(location = 2) in vec2 i_uv;
layout(location = 3) in vec4 i_color;
layout(location = 4) in uvec4 h_bone;
layout(location = 5) in vec4 h_weight;
out vec3 v_pos;
out vec3 v_n;
out vec2 v_uv;
out vec4 v_color;

void main()
{
vec4 _1077 = i_n;
vec3 _1091;
vec3 _1092;
_1092 = i_n.xyz;
_1091 = i_pos;
vec3 _864;
vec3 _888;
for (uint _1090 = 0u; _1090 < _226.shape_count; _1092 = _888, _1091 = _864, _1090++)
{
vec2 _744 = vec2(texelFetch(vt2s15, ivec3(int((_226.shape_first + _1090) % 1024u), int((_226.shape_first + _1090) / 1024u), 0).xy, 0).xy);
uvec4 _856 = texelFetch(vt1s15, ivec3(int(((_226.shape_at + ((uint(gl_VertexID) - _226.shape_corner) * _226.shape_step)) + uint(_744.x)) % 1024u), int(((_226.shape_at + ((uint(gl_VertexID) - _226.shape_corner) * _226.shape_step)) + uint(_744.x)) / 1024u), 0).xy, 0);
uvec4 _745 = _856;
_864 = _1091 + (uintBitsToFloat(_856.xyz) * _744.y);
_888 = _1092 + (((vec3(float(_745.w & 1023u), float((_745.w >> uint(10)) & 1023u), float((_745.w >> uint(20)) & 1023u)) - vec3(511.0)) * vec3(0.00391389429569244384765625)) * _744.y);
}
_1077.x = _1092.x;
_1077.y = _1092.y;
_1077.z = _1092.z;
uvec4 _1035 = h_bone;
vec4 _1036 = h_weight;
uint _906 = _1035.x * 3u;
mat3x4 _988 = mat3x4(texelFetch(vt0s15, ivec3(int(_906 % 1024u), int(_906 / 1024u), 0).xy, 0), texelFetch(vt0s15, ivec3(int((_906 + 1u) % 1024u), int((_906 + 1u) / 1024u), 0).xy, 0), texelFetch(vt0s15, ivec3(int((_906 + 2u) % 1024u), int((_906 + 2u) / 1024u), 0).xy, 0)) * _1036.x;
uint _1107 = _1035.y * 3u;
mat3x4 _1176 = mat3x4(texelFetch(vt0s15, ivec3(int(_1107 % 1024u), int(_1107 / 1024u), 0).xy, 0), texelFetch(vt0s15, ivec3(int((_1107 + 1u) % 1024u), int((_1107 + 1u) / 1024u), 0).xy, 0), texelFetch(vt0s15, ivec3(int((_1107 + 2u) % 1024u), int((_1107 + 2u) / 1024u), 0).xy, 0)) * _1036.y;
uint _1197 = _1035.z * 3u;
mat3x4 _1266 = mat3x4(texelFetch(vt0s15, ivec3(int(_1197 % 1024u), int(_1197 / 1024u), 0).xy, 0), texelFetch(vt0s15, ivec3(int((_1197 + 1u) % 1024u), int((_1197 + 1u) / 1024u), 0).xy, 0), texelFetch(vt0s15, ivec3(int((_1197 + 2u) % 1024u), int((_1197 + 2u) / 1024u), 0).xy, 0)) * _1036.z;
uint _1287 = _1035.w * 3u;
mat3x4 _1356 = mat3x4(texelFetch(vt0s15, ivec3(int(_1287 % 1024u), int(_1287 / 1024u), 0).xy, 0), texelFetch(vt0s15, ivec3(int((_1287 + 1u) % 1024u), int((_1287 + 1u) / 1024u), 0).xy, 0), texelFetch(vt0s15, ivec3(int((_1287 + 2u) % 1024u), int((_1287 + 2u) / 1024u), 0).xy, 0)) * _1036.w;
mat3x4 _1366 = mat3x4(((_988[0] + _1176[0]) + _1266[0]) + _1356[0], ((_988[1] + _1176[1]) + _1266[1]) + _1356[1], ((_988[2] + _1176[2]) + _1266[2]) + _1356[2]);
mat3x4 _620 = _1366;
vec3 _656 = vec3(_620[0].x, _620[1].x, _620[2].x);
vec3 _663 = vec3(_620[0].y, _620[1].y, _620[2].y);
vec3 _670 = vec3(_620[0].z, _620[1].z, _620[2].z);
vec3 _690 = ((cross(_663, _670) * _1077.x) + (cross(_670, _656) * _1077.y)) + (cross(_656, _663) * _1077.z);
float _693 = dot(_690, _690);
vec3 _1021 = vec4(((vec4(_1091, 1.0) * _1366) + _48.place.xyz) * _48.place.w, 1.0) * _48.turn;
vec3 _728 = (_690 * inversesqrt(_693)) * float((dot(_656, cross(_663, _670)) < 0.0) ? (-1) : 1);
bvec3 _732 = bvec3(_693 > 0.0);
gl_Position = _48.view * vec4(_1021, 1.0);
v_pos = _1021;
v_n = vec3(_732.x ? _728.x : _1077.xyz.x, _732.y ? _728.y : _1077.xyz.y, _732.z ? _728.z : _1077.xyz.z) * mat3(_48.turn[0].xyz, _48.turn[1].xyz, _48.turn[2].xyz);
v_uv = i_uv;
v_color = i_color;
gl_Position.z = 2.0 * gl_Position.z - gl_Position.w;
gl_Position.y = -gl_Position.y;
}

