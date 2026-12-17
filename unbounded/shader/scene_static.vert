#version 330 core

// Static props and ground, drawn instanced
layout(location = 0) in vec3 vertex_position;
layout(location = 1) in vec3 vertex_normal;
layout(location = 2) in vec3 vertex_colour;
layout(location = 3) in vec2 vertex_texture_coordinate;
layout(location = 4) in vec4 instance_matrix_column_0;
layout(location = 5) in vec4 instance_matrix_column_1;
layout(location = 6) in vec4 instance_matrix_column_2;
layout(location = 7) in vec4 instance_matrix_column_3;
layout(location = 8) in vec4 instance_tint_and_sway;

uniform mat4 view_projection;
uniform float time_seconds;
uniform vec3 wind_direction;
uniform vec2 snap_resolution;
uniform float vertex_snap_enabled;

out vec3 world_position;
out vec3 world_normal;
out vec3 surface_colour;
out vec2 texture_coordinate;

void main()
{
	mat4 instance_matrix = mat4(instance_matrix_column_0, instance_matrix_column_1, instance_matrix_column_2, instance_matrix_column_3);
	vec4 placed_position = instance_matrix * vec4(vertex_position, 1.0);

	// Wind bends tall parts more than base, phase varies across field
	float sway_amount = instance_tint_and_sway.w * max(vertex_position.y, 0.0);
	float sway_wave = sin(time_seconds * 1.6 + placed_position.x * 0.35 + placed_position.z * 0.22) + 0.4 * sin(time_seconds * 3.1 + placed_position.z);
	placed_position.xz += wind_direction.xz * sway_amount * sway_wave * 0.3;

	world_position = placed_position.xyz;
	world_normal = normalize(mat3(instance_matrix) * vertex_normal);
	surface_colour = vertex_colour * instance_tint_and_sway.rgb;
	texture_coordinate = vertex_texture_coordinate;

	vec4 clip_position = view_projection * placed_position;
	// PS1 style vertex snap to low resolution pixel grid
	if (vertex_snap_enabled > 0.5 && clip_position.w > 0.0) {
		vec2 half_grid = snap_resolution * 0.5;
		clip_position.xy = floor(clip_position.xy / clip_position.w * half_grid + 0.5) / half_grid * clip_position.w;
	}
	gl_Position = clip_position;
}
