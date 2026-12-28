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
} _31;

layout(location = 0) in vec3 i_pos;
layout(location = 1) in vec4 i_n;
layout(location = 2) in vec2 i_uv;
layout(location = 3) in vec4 i_color;
out vec3 v_pos;
out vec3 v_n;
out vec2 v_uv;
out vec4 v_color;

void main()
{
vec3 _253 = vec4((i_pos + _31.place.xyz) * _31.place.w, 1.0) * _31.turn;
gl_Position = _31.view * vec4(_253, 1.0);
v_pos = _253;
v_n = i_n.xyz * mat3(_31.turn[0].xyz, _31.turn[1].xyz, _31.turn[2].xyz);
v_uv = i_uv;
v_color = i_color;
gl_Position.z = 2.0 * gl_Position.z - gl_Position.w;
gl_Position.y = -gl_Position.y;
}

