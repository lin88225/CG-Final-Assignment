#version 330 core

// Character, linear blend skinning with four joints for each vertex
layout(location = 0) in vec3 vertex_position;
layout(location = 1) in vec3 vertex_normal;
layout(location = 2) in vec2 vertex_texture_coordinate;
layout(location = 3) in vec4 vertex_joint_indices;
layout(location = 4) in vec4 vertex_joint_weights;

const int maximum_joint_count = 100;
uniform mat4 joint_matrices[maximum_joint_count];
uniform mat4 model_matrix;
uniform mat4 view_projection;
uniform vec3 base_colour;
uniform vec2 snap_resolution;
uniform float vertex_snap_enabled;

out vec3 world_position;
out vec3 world_normal;
out vec3 surface_colour;
out vec2 texture_coordinate;

void main()
{
	mat4 skin_matrix =
		vertex_joint_weights.x * joint_matrices[int(vertex_joint_indices.x)] +
		vertex_joint_weights.y * joint_matrices[int(vertex_joint_indices.y)] +
		vertex_joint_weights.z * joint_matrices[int(vertex_joint_indices.z)] +
		vertex_joint_weights.w * joint_matrices[int(vertex_joint_indices.w)];
	mat4 full_matrix = model_matrix * skin_matrix;
	vec4 placed_position = full_matrix * vec4(vertex_position, 1.0);

	world_position = placed_position.xyz;
	world_normal = normalize(mat3(full_matrix) * vertex_normal);
	surface_colour = base_colour;
	texture_coordinate = vertex_texture_coordinate;

	vec4 clip_position = view_projection * placed_position;
	if (vertex_snap_enabled > 0.5 && clip_position.w > 0.0) {
		vec2 half_grid = snap_resolution * 0.5;
		clip_position.xy = floor(clip_position.xy / clip_position.w * half_grid + 0.5) / half_grid * clip_position.w;
	}
	gl_Position = clip_position;
}
