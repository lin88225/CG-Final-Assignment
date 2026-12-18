#version 330 core

layout(location = 0) in vec3 vertex_position;
layout(location = 3) in vec2 vertex_texture_coordinate;
layout(location = 4) in vec4 instance_matrix_column_0;
layout(location = 5) in vec4 instance_matrix_column_1;
layout(location = 6) in vec4 instance_matrix_column_2;
layout(location = 7) in vec4 instance_matrix_column_3;
layout(location = 8) in vec4 instance_colour_and_age;

uniform mat4 view_projection;

out vec2 mark_uv;
out vec3 mark_colour;
out float mark_age;

void main()
{
	mat4 instance_matrix = mat4(instance_matrix_column_0, instance_matrix_column_1, instance_matrix_column_2, instance_matrix_column_3);
	mark_uv = vertex_position.xz * 2.0;
	mark_colour = instance_colour_and_age.rgb;
	mark_age = instance_colour_and_age.a;
	gl_Position = view_projection * instance_matrix * vec4(vertex_position, 1.0);
}
