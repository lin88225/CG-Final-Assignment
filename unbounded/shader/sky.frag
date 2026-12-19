#version 330 core

in vec2 screen_uv;

layout(location = 0) out vec3 direct_light_output;
layout(location = 1) out vec3 ambient_light_output;
layout(location = 2) out vec4 view_normal_output;

uniform mat4 inverse_view_projection;
uniform vec3 camera_position;

#include "sky_common.glsl"

void main()
{
	vec4 far_point = inverse_view_projection * vec4(screen_uv * 2.0 - 1.0, 1.0, 1.0);
	vec3 view_direction = normalize(far_point.xyz / far_point.w - camera_position);
	direct_light_output = sky_radiance(view_direction);
	ambient_light_output = vec3(0.0);
	view_normal_output = vec4(0.0);
}
