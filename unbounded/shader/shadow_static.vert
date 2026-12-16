#version 330 core

layout(location = 0) in vec3 vertex_position;
layout(location = 4) in vec4 instance_matrix_column_0;
layout(location = 5) in vec4 instance_matrix_column_1;
layout(location = 6) in vec4 instance_matrix_column_2;
layout(location = 7) in vec4 instance_matrix_column_3;
layout(location = 8) in vec4 instance_tint_and_sway;

uniform mat4 light_view_projection;
uniform float time_seconds;
uniform vec3 wind_direction;

void main()
{
	mat4 instance_matrix = mat4(instance_matrix_column_0, instance_matrix_column_1, instance_matrix_column_2, instance_matrix_column_3);
	vec4 placed_position = instance_matrix * vec4(vertex_position, 1.0);
	// Same sway as scene pass so shadows move with plants
	float sway_amount = instance_tint_and_sway.w * max(vertex_position.y, 0.0);
	float sway_wave = sin(time_seconds * 1.6 + placed_position.x * 0.35 + placed_position.z * 0.22) + 0.4 * sin(time_seconds * 3.1 + placed_position.z);
	placed_position.xz += wind_direction.xz * sway_amount * sway_wave * 0.3;
	gl_Position = light_view_projection * placed_position;
}
