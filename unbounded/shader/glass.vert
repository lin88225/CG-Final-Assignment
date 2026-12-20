#version 330 core

// Glass props, same instancing layout as scene_static.vert but no sway or snap so glass lines up with tracer
layout(location = 0) in vec3 vertex_position;
layout(location = 1) in vec3 vertex_normal;
layout(location = 2) in vec3 vertex_colour;
layout(location = 4) in vec4 instance_matrix_column_0;
layout(location = 5) in vec4 instance_matrix_column_1;
layout(location = 6) in vec4 instance_matrix_column_2;
layout(location = 7) in vec4 instance_matrix_column_3;
layout(location = 8) in vec4 instance_tint_and_sway;

uniform mat4 view_projection;

out vec3 world_position;
out vec3 world_normal;
out vec3 glass_tint;

void main()
{
	mat4 instance_matrix = mat4(instance_matrix_column_0, instance_matrix_column_1, instance_matrix_column_2, instance_matrix_column_3);
	vec4 placed_position = instance_matrix * vec4(vertex_position, 1.0);
	world_position = placed_position.xyz;
	world_normal = normalize(mat3(instance_matrix) * vertex_normal);
	glass_tint = vertex_colour * instance_tint_and_sway.rgb;
	gl_Position = view_projection * placed_position;
}
