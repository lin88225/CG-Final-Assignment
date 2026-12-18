#include "world_definitions.h"

#include <core/resource_paths.h>

#include <glm/gtc/matrix_transform.hpp>

#include <iostream>

void PropCatalogue::add_prop(const std::string &prop_name, MeshData mesh_data, PropMaterial material)
{
	CatalogueProp new_prop;
	new_prop.prop_name = prop_name;
	new_prop.material = material;
	float furthest_distance = 0.0f;
	for (const MeshVertex &mesh_vertex : mesh_data.vertices) {
		furthest_distance = glm::max(furthest_distance, glm::length(mesh_vertex.position));
	}
	new_prop.bounding_radius = furthest_distance;
	new_prop.mesh_data = std::move(mesh_data);
	new_prop.gpu_mesh.upload(new_prop.mesh_data);
	index_by_name[prop_name] = static_cast<int>(props.size());
	props.push_back(std::move(new_prop));
}

int PropCatalogue::index_of(const std::string &prop_name) const
{
	auto found_entry = index_by_name.find(prop_name);
	if (found_entry == index_by_name.end()) {
		std::cerr << "Unknown prop " << prop_name << std::endl;
		return -1;
	}
	return found_entry->second;
}

void PropCatalogue::set_distant_variant(const std::string &prop_name, const std::string &distant_prop_name)
{
	int prop_index = index_of(prop_name);
	int distant_index = index_of(distant_prop_name);
	if (prop_index >= 0 && distant_index >= 0) {
		props[prop_index].distant_variant_index = distant_index;
	}
}

void PropCatalogue::release_all()
{
	for (CatalogueProp &catalogue_prop : props) {
		catalogue_prop.gpu_mesh.release();
	}
	props.clear();
	index_by_name.clear();
}

// Custom design area: swap any of these for meshes made in Blender
void PropCatalogue::build_all_props()
{
}

namespace {
}

std::vector<WorldDefinition> build_world_sequence()
{
	return {
	};
}
