#version 330 core

layout(location = 0) in vec3 vertex_position;
layout(location = 3) in vec4 vertex_joint_indices;
layout(location = 4) in vec4 vertex_joint_weights;

const int maximum_joint_count = 100;
uniform mat4 joint_matrices[maximum_joint_count];
uniform mat4 model_matrix;
uniform mat4 light_view_projection;

void main()
{
	mat4 skin_matrix =
		vertex_joint_weights.x * joint_matrices[int(vertex_joint_indices.x)] +
		vertex_joint_weights.y * joint_matrices[int(vertex_joint_indices.y)] +
		vertex_joint_weights.z * joint_matrices[int(vertex_joint_indices.z)] +
		vertex_joint_weights.w * joint_matrices[int(vertex_joint_indices.w)];
	gl_Position = light_view_projection * model_matrix * skin_matrix * vec4(vertex_position, 1.0);
}
