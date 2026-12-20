#include "static_mesh_loader.h"

#include <tiny_gltf.h>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtc/type_ptr.hpp>

#include <iostream>

namespace {

// Reads accessor element as floats, works for float data and for normalised bytes and shorts
template <typename VectorType>
std::vector<VectorType> read_accessor(const tinygltf::Model &gltf_model, int accessor_index)
{
	std::vector<VectorType> values;
	if (accessor_index < 0) return values;
	const tinygltf::Accessor &accessor = gltf_model.accessors[accessor_index];
	const tinygltf::BufferView &buffer_view = gltf_model.bufferViews[accessor.bufferView];
	const unsigned char *data_start = gltf_model.buffers[buffer_view.buffer].data.data() + buffer_view.byteOffset + accessor.byteOffset;
	int component_count = tinygltf::GetNumComponentsInType(accessor.type);
	int component_size = tinygltf::GetComponentSizeInBytes(accessor.componentType);
	size_t stride = accessor.ByteStride(buffer_view) > 0 ? static_cast<size_t>(accessor.ByteStride(buffer_view)) : static_cast<size_t>(component_count * component_size);
	const int wanted_components = static_cast<int>(sizeof(VectorType) / sizeof(float));
	for (size_t element_index = 0; element_index < accessor.count; ++element_index) {
		const unsigned char *element = data_start + element_index * stride;
		VectorType value(1.0f);
		for (int component_index = 0; component_index < std::min(component_count, wanted_components); ++component_index) {
			const unsigned char *component = element + component_index * component_size;
			float component_value = 0.0f;
			switch (accessor.componentType) {
			case TINYGLTF_COMPONENT_TYPE_FLOAT: component_value = *reinterpret_cast<const float *>(component); break;
			case TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE: component_value = *component / 255.0f; break;
			case TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT: component_value = *reinterpret_cast<const uint16_t *>(component) / 65535.0f; break;
			default: break;
			}
			value[component_index] = component_value;
		}
		values.push_back(value);
	}
	return values;
}

std::vector<uint32_t> read_indices(const tinygltf::Model &gltf_model, int accessor_index, size_t vertex_count)
{
	std::vector<uint32_t> indices;
	if (accessor_index < 0) {
		for (uint32_t vertex_index = 0; vertex_index < vertex_count; ++vertex_index) indices.push_back(vertex_index);
		return indices;
	}
	const tinygltf::Accessor &accessor = gltf_model.accessors[accessor_index];
	const tinygltf::BufferView &buffer_view = gltf_model.bufferViews[accessor.bufferView];
	const unsigned char *data_start = gltf_model.buffers[buffer_view.buffer].data.data() + buffer_view.byteOffset + accessor.byteOffset;
	for (size_t element_index = 0; element_index < accessor.count; ++element_index) {
		switch (accessor.componentType) {
		case TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE: indices.push_back(data_start[element_index]); break;
		case TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT: indices.push_back(reinterpret_cast<const uint16_t *>(data_start)[element_index]); break;
		default: indices.push_back(reinterpret_cast<const uint32_t *>(data_start)[element_index]); break;
		}
	}
	return indices;
}

glm::mat4 node_local_matrix(const tinygltf::Node &gltf_node)
{
	if (gltf_node.matrix.size() == 16) return glm::mat4(glm::make_mat4(gltf_node.matrix.data()));
	glm::mat4 local_matrix(1.0f);
	if (gltf_node.translation.size() == 3) local_matrix = glm::translate(local_matrix, glm::vec3(gltf_node.translation[0], gltf_node.translation[1], gltf_node.translation[2]));
	if (gltf_node.rotation.size() == 4) {
		glm::quat node_rotation(static_cast<float>(gltf_node.rotation[3]), static_cast<float>(gltf_node.rotation[0]), static_cast<float>(gltf_node.rotation[1]), static_cast<float>(gltf_node.rotation[2]));
		local_matrix = local_matrix * glm::mat4_cast(node_rotation);
	}
	if (gltf_node.scale.size() == 3) local_matrix = glm::scale(local_matrix, glm::vec3(gltf_node.scale[0], gltf_node.scale[1], gltf_node.scale[2]));
	return local_matrix;
}

void append_node_meshes(const tinygltf::Model &gltf_model, int node_index, const glm::mat4 &parent_matrix, MeshData &output_mesh)
{
	const tinygltf::Node &gltf_node = gltf_model.nodes[node_index];
	glm::mat4 node_matrix = parent_matrix * node_local_matrix(gltf_node);
	glm::mat3 normal_matrix = glm::transpose(glm::inverse(glm::mat3(node_matrix)));
	if (gltf_node.mesh >= 0) {
		for (const tinygltf::Primitive &primitive : gltf_model.meshes[gltf_node.mesh].primitives) {
			if (primitive.mode != TINYGLTF_MODE_TRIANGLES && primitive.mode != -1) continue;
			auto find_attribute = [&](const char *attribute_name) {
				auto found = primitive.attributes.find(attribute_name);
				return found == primitive.attributes.end() ? -1 : found->second;
			};
			std::vector<glm::vec3> positions = read_accessor<glm::vec3>(gltf_model, find_attribute("POSITION"));
			std::vector<glm::vec3> normals = read_accessor<glm::vec3>(gltf_model, find_attribute("NORMAL"));
			std::vector<glm::vec2> texture_coordinates = read_accessor<glm::vec2>(gltf_model, find_attribute("TEXCOORD_0"));
			std::vector<glm::vec3> colours = read_accessor<glm::vec3>(gltf_model, find_attribute("COLOR_0"));
			glm::vec3 material_colour(1.0f);
			if (primitive.material >= 0) {
				const std::vector<double> &base_colour = gltf_model.materials[primitive.material].pbrMetallicRoughness.baseColorFactor;
				if (base_colour.size() >= 3) material_colour = glm::vec3(base_colour[0], base_colour[1], base_colour[2]);
			}
			uint32_t first_vertex = static_cast<uint32_t>(output_mesh.vertices.size());
			for (size_t vertex_index = 0; vertex_index < positions.size(); ++vertex_index) {
				MeshVertex mesh_vertex;
				mesh_vertex.position = glm::vec3(node_matrix * glm::vec4(positions[vertex_index], 1.0f));
				mesh_vertex.normal = vertex_index < normals.size() ? glm::normalize(normal_matrix * normals[vertex_index]) : glm::vec3(0.0f, 1.0f, 0.0f);
				mesh_vertex.colour = vertex_index < colours.size() ? colours[vertex_index] : material_colour;
				mesh_vertex.texture_coordinate = vertex_index < texture_coordinates.size() ? texture_coordinates[vertex_index] : glm::vec2(0.0f);
				output_mesh.vertices.push_back(mesh_vertex);
			}
			for (uint32_t index_value : read_indices(gltf_model, primitive.indices, positions.size())) {
				output_mesh.indices.push_back(first_vertex + index_value);
			}
		}
	}
	for (int child_index : gltf_node.children) append_node_meshes(gltf_model, child_index, node_matrix, output_mesh);
}

bool convert_model(const tinygltf::Model &gltf_model, MeshData &output_mesh)
{
	output_mesh = MeshData();
	int scene_index = gltf_model.defaultScene >= 0 ? gltf_model.defaultScene : 0;
	if (gltf_model.scenes.empty()) return false;
	for (int root_node : gltf_model.scenes[scene_index].nodes) append_node_meshes(gltf_model, root_node, glm::mat4(1.0f), output_mesh);
	return !output_mesh.indices.empty();
}

}

bool load_static_mesh(const std::string &model_path, MeshData &output_mesh)
{
	tinygltf::TinyGLTF gltf_loader;
	tinygltf::Model gltf_model;
	std::string error_text, warning_text;
	bool is_binary = model_path.size() > 4 && model_path.substr(model_path.size() - 4) == ".glb";
	bool loaded = is_binary ? gltf_loader.LoadBinaryFromFile(&gltf_model, &error_text, &warning_text, model_path)
		: gltf_loader.LoadASCIIFromFile(&gltf_model, &error_text, &warning_text, model_path);
	if (!loaded) {
		std::cerr << "Could not load prop model " << model_path << ": " << error_text << std::endl;
		return false;
	}
	return convert_model(gltf_model, output_mesh);
}

bool load_static_mesh_from_text(const std::string &gltf_text, MeshData &output_mesh)
{
	tinygltf::TinyGLTF gltf_loader;
	tinygltf::Model gltf_model;
	std::string error_text, warning_text;
	if (!gltf_loader.LoadASCIIFromString(&gltf_model, &error_text, &warning_text, gltf_text.c_str(), static_cast<unsigned int>(gltf_text.size()), "")) return false;
	return convert_model(gltf_model, output_mesh);
}
