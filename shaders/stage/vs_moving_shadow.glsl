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
} _44;

layout(std140) uniform b3
{
uint shape_corner;
uint shape_step;
uint shape_at;
uint shape_first;
uint shape_count;
} _208;

uniform highp sampler2D vt2s15;
uniform highp usampler2D vt1s15;
uniform highp sampler2D vt0s15;

layout(location = 0) in vec3 i_pos;
layout(location = 4) in uvec4 h_bone;
layout(location = 5) in vec4 h_weight;

void main()
{
vec3 _842;
_842 = i_pos;
vec3 _654;
for (uint _841 = 0u; _841 < _208.shape_count; _842 = _654, _841++)
{
vec2 _534 = vec2(texelFetch(vt2s15, ivec3(int((_208.shape_first + _841) % 1024u), int((_208.shape_first + _841) / 1024u), 0).xy, 0).xy);
_654 = _842 + (uintBitsToFloat(texelFetch(vt1s15, ivec3(int(((_208.shape_at + ((uint(gl_VertexID) - _208.shape_corner) * _208.shape_step)) + uint(_534.x)) % 1024u), int(((_208.shape_at + ((uint(gl_VertexID) - _208.shape_corner) * _208.shape_step)) + uint(_534.x)) / 1024u), 0).xy, 0).xyz) * _534.y);
}
uvec4 _812 = h_bone;
vec4 _813 = h_weight;
uint _696 = _812.x * 3u;
mat3x4 _778 = mat3x4(texelFetch(vt0s15, ivec3(int(_696 % 1024u), int(_696 / 1024u), 0).xy, 0), texelFetch(vt0s15, ivec3(int((_696 + 1u) % 1024u), int((_696 + 1u) / 1024u), 0).xy, 0), texelFetch(vt0s15, ivec3(int((_696 + 2u) % 1024u), int((_696 + 2u) / 1024u), 0).xy, 0)) * _813.x;
uint _854 = _812.y * 3u;
mat3x4 _923 = mat3x4(texelFetch(vt0s15, ivec3(int(_854 % 1024u), int(_854 / 1024u), 0).xy, 0), texelFetch(vt0s15, ivec3(int((_854 + 1u) % 1024u), int((_854 + 1u) / 1024u), 0).xy, 0), texelFetch(vt0s15, ivec3(int((_854 + 2u) % 1024u), int((_854 + 2u) / 1024u), 0).xy, 0)) * _813.y;
uint _944 = _812.z * 3u;
mat3x4 _1013 = mat3x4(texelFetch(vt0s15, ivec3(int(_944 % 1024u), int(_944 / 1024u), 0).xy, 0), texelFetch(vt0s15, ivec3(int((_944 + 1u) % 1024u), int((_944 + 1u) / 1024u), 0).xy, 0), texelFetch(vt0s15, ivec3(int((_944 + 2u) % 1024u), int((_944 + 2u) / 1024u), 0).xy, 0)) * _813.z;
uint _1034 = _812.w * 3u;
mat3x4 _1103 = mat3x4(texelFetch(vt0s15, ivec3(int(_1034 % 1024u), int(_1034 / 1024u), 0).xy, 0), texelFetch(vt0s15, ivec3(int((_1034 + 1u) % 1024u), int((_1034 + 1u) / 1024u), 0).xy, 0), texelFetch(vt0s15, ivec3(int((_1034 + 2u) % 1024u), int((_1034 + 2u) / 1024u), 0).xy, 0)) * _813.w;
gl_Position = _44.light * vec4(vec4(((vec4(_842, 1.0) * mat3x4(((_778[0] + _923[0]) + _1013[0]) + _1103[0], ((_778[1] + _923[1]) + _1013[1]) + _1103[1], ((_778[2] + _923[2]) + _1013[2]) + _1103[2])) + _44.place.xyz) * _44.place.w, 1.0) * _44.turn, 1.0);
gl_Position.z = 2.0 * gl_Position.z - gl_Position.w;
gl_Position.y = -gl_Position.y;
}

