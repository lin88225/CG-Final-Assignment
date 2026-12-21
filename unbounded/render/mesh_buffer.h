#ifndef MESH_BUFFER_H
#define MESH_BUFFER_H

#include <glad/gl.h>
#include <glm/glm.hpp>
#include <vector>
#include <cstdint>

// One vertex of a static low poly mesh, colour is baked per face for a flat low poly look
struct MeshVertex {
	glm::vec3 position;
	glm::vec3 normal;
	glm::vec3 colour;
	glm::vec2 texture_coordinate;
};

// CPU copy of a mesh, also kept for ray tracer
struct MeshData {
	std::vector<MeshVertex> vertices;
	std::vector<uint32_t> indices;

	void append_mesh(const MeshData &other_mesh, const glm::mat4 &placement_transform);
	size_t triangle_count() const { return indices.size() / 3; }
};

// Per instance data streamed to GPU, w of tint carries wind sway amount
struct InstanceData {
	glm::mat4 model_matrix;
	glm::vec4 tint_and_sway;
};

// Vertex array with one static vertex buffer and one dynamic instance buffer
class GpuMesh {
public:
	void upload(const MeshData &mesh_data);
	void set_instances(const std::vector<InstanceData> &instance_list);
	void draw_instances() const;
	void draw_with_count(GLsizei instance_count) const;
	void release();

	GLsizei index_count = 0;
	GLsizei instance_count = 0;

private:
	GLuint vertex_array_id = 0;
	GLuint vertex_buffer_id = 0;
	GLuint index_buffer_id = 0;
	GLuint instance_buffer_id = 0;
	size_t instance_capacity = 0;
};

#endif
