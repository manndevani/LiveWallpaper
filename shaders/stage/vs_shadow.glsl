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
} _27;

layout(location = 0) in vec3 i_pos;

void main()
{
gl_Position = _27.light * vec4(vec4((i_pos + _27.place.xyz) * _27.place.w, 1.0) * _27.turn, 1.0);
gl_Position.z = 2.0 * gl_Position.z - gl_Position.w;
gl_Position.y = -gl_Position.y;
}

