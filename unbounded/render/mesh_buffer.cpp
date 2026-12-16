#include "mesh_buffer.h"

#include <cstddef>

void MeshData::append_mesh(const MeshData &other_mesh, const glm::mat4 &placement_transform)
{
	uint32_t index_base = static_cast<uint32_t>(vertices.size());
	// Normals need inverse transpose so non uniform scale keeps them correct
	glm::mat3 normal_transform = glm::transpose(glm::inverse(glm::mat3(placement_transform)));
	for (const MeshVertex &source_vertex : other_mesh.vertices) {
		MeshVertex placed_vertex = source_vertex;
		placed_vertex.position = glm::vec3(placement_transform * glm::vec4(source_vertex.position, 1.0f));
		placed_vertex.normal = glm::normalize(normal_transform * source_vertex.normal);
		vertices.push_back(placed_vertex);
	}
	for (uint32_t source_index : other_mesh.indices) {
		indices.push_back(index_base + source_index);
	}
}

void GpuMesh::upload(const MeshData &mesh_data)
{
	release();
	glGenVertexArrays(1, &vertex_array_id);
	glBindVertexArray(vertex_array_id);

	glGenBuffers(1, &vertex_buffer_id);
	glBindBuffer(GL_ARRAY_BUFFER, vertex_buffer_id);
	glBufferData(GL_ARRAY_BUFFER, mesh_data.vertices.size() * sizeof(MeshVertex), mesh_data.vertices.data(), GL_STATIC_DRAW);

	// Locations 0 to 3 match scene_static.vert
	glEnableVertexAttribArray(0);
	glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(MeshVertex), reinterpret_cast<void *>(offsetof(MeshVertex, position)));
	glEnableVertexAttribArray(1);
	glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(MeshVertex), reinterpret_cast<void *>(offsetof(MeshVertex, normal)));
	glEnableVertexAttribArray(2);
	glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, sizeof(MeshVertex), reinterpret_cast<void *>(offsetof(MeshVertex, colour)));
	glEnableVertexAttribArray(3);
	glVertexAttribPointer(3, 2, GL_FLOAT, GL_FALSE, sizeof(MeshVertex), reinterpret_cast<void *>(offsetof(MeshVertex, texture_coordinate)));

	glGenBuffers(1, &index_buffer_id);
	glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, index_buffer_id);
	glBufferData(GL_ELEMENT_ARRAY_BUFFER, mesh_data.indices.size() * sizeof(uint32_t), mesh_data.indices.data(), GL_STATIC_DRAW);
	index_count = static_cast<GLsizei>(mesh_data.indices.size());

	// Instance matrix takes four vec4 slots at locations 4 to 7, tint at 8
	glGenBuffers(1, &instance_buffer_id);
	glBindBuffer(GL_ARRAY_BUFFER, instance_buffer_id);
	for (int column_index = 0; column_index < 4; ++column_index) {
		GLuint attribute_location = 4 + column_index;
		glEnableVertexAttribArray(attribute_location);
		glVertexAttribPointer(attribute_location, 4, GL_FLOAT, GL_FALSE, sizeof(InstanceData),
			reinterpret_cast<void *>(offsetof(InstanceData, model_matrix) + sizeof(glm::vec4) * column_index));
		glVertexAttribDivisor(attribute_location, 1);
	}
	glEnableVertexAttribArray(8);
	glVertexAttribPointer(8, 4, GL_FLOAT, GL_FALSE, sizeof(InstanceData), reinterpret_cast<void *>(offsetof(InstanceData, tint_and_sway)));
	glVertexAttribDivisor(8, 1);

	glBindVertexArray(0);
}

void GpuMesh::set_instances(const std::vector<InstanceData> &instance_list)
{
	instance_count = static_cast<GLsizei>(instance_list.size());
	if (instance_list.empty()) {
		return;
	}
	glBindBuffer(GL_ARRAY_BUFFER, instance_buffer_id);
	// Grow buffer only when needed, otherwise overwrite in place
	if (instance_list.size() > instance_capacity) {
		instance_capacity = instance_list.size() + instance_list.size() / 2;
		glBufferData(GL_ARRAY_BUFFER, instance_capacity * sizeof(InstanceData), nullptr, GL_DYNAMIC_DRAW);
	}
	glBufferSubData(GL_ARRAY_BUFFER, 0, instance_list.size() * sizeof(InstanceData), instance_list.data());
}

void GpuMesh::draw_instances() const
{
	draw_with_count(instance_count);
}

void GpuMesh::draw_with_count(GLsizei requested_instance_count) const
{
	if (requested_instance_count <= 0 || index_count == 0) {
		return;
	}
	glBindVertexArray(vertex_array_id);
	glDrawElementsInstanced(GL_TRIANGLES, index_count, GL_UNSIGNED_INT, nullptr, requested_instance_count);
	glBindVertexArray(0);
}

void GpuMesh::release()
{
	if (vertex_array_id) glDeleteVertexArrays(1, &vertex_array_id);
	if (vertex_buffer_id) glDeleteBuffers(1, &vertex_buffer_id);
	if (index_buffer_id) glDeleteBuffers(1, &index_buffer_id);
	if (instance_buffer_id) glDeleteBuffers(1, &instance_buffer_id);
	vertex_array_id = vertex_buffer_id = index_buffer_id = instance_buffer_id = 0;
	instance_capacity = 0;
	index_count = 0;
	instance_count = 0;
}
