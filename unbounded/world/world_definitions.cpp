#include "world_definitions.h"
#include "procedural_meshes.h"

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
	PropMaterial rock_material;
	rock_material.texture_name = "rock_strata";
	rock_material.collision_radius = 4.6f;
	for (int variant_index = 0; variant_index < 3; ++variant_index) {
		add_prop("mesa_pillar_" + std::to_string(variant_index), prop_meshes::build_mesa_pillar(1000U + variant_index * 17U), rock_material);
	}
	rock_material.collision_radius = 0.8f;
	add_prop("desert_rock", prop_meshes::build_desert_rock(), rock_material);

	PropMaterial dry_plant_material;
	dry_plant_material.wind_sway = 0.25f;
	add_prop("scrub_bush", prop_meshes::build_scrub_bush(), dry_plant_material);

	PropMaterial tumbleweed_material;
	add_prop("tumbleweed", prop_meshes::build_tumbleweed(), tumbleweed_material);

	PropMaterial road_material;
	road_material.casts_shadow = false;
	add_prop("road_segment", prop_meshes::build_road_segment(16.0f), road_material);

	PropMaterial bark_material;
	bark_material.texture_name = "bark";
	bark_material.wind_sway = 0.04f;
	bark_material.collision_radius = 0.35f;
	// Six shapes, two seeds each, so no two trees in view are alike
	for (int variant_index = 0; variant_index < 12; ++variant_index) {
		add_prop("bare_tree_" + std::to_string(variant_index), prop_meshes::build_bare_tree(2000U + variant_index * 31U, variant_index % 6), bark_material);
	}
	PropMaterial pine_material;
	pine_material.collision_radius = 0.4f;
	pine_material.wind_sway = 0.02f;
	for (int variant_index = 0; variant_index < 2; ++variant_index) {
		add_prop("snowy_pine_" + std::to_string(variant_index), prop_meshes::build_snowy_pine(2500U + variant_index * 13U), pine_material);
	}
	PropMaterial stump_material;
	stump_material.collision_radius = 0.35f;
	add_prop("tree_stump", prop_meshes::build_tree_stump(), stump_material);

	PropMaterial cactus_material;
	cactus_material.collision_radius = 0.35f;
	for (int variant_index = 0; variant_index < 4; ++variant_index) {
		add_prop("saguaro_cactus_" + std::to_string(variant_index), prop_meshes::build_saguaro_cactus(5000U + variant_index * 19U), cactus_material);
	}
	add_prop("barrel_cactus", prop_meshes::build_barrel_cactus(), cactus_material);
	cactus_material.collision_radius = 0.5f;
	for (int variant_index = 0; variant_index < 3; ++variant_index) {
		add_prop("prickly_pear_cactus_" + std::to_string(variant_index), prop_meshes::build_prickly_pear_cactus(5500U + variant_index * 23U), cactus_material);
	}

	PropMaterial stone_material;
	stone_material.texture_name = "stone";
	stone_material.collision_radius = 0.4f;
	add_prop("gravestone", prop_meshes::build_gravestone(), stone_material);

	PropMaterial iron_material;
	add_prop("iron_fence", prop_meshes::build_iron_fence_section(4.0f), iron_material);

	add_prop("frost_grass", prop_meshes::build_tall_stem_grass(), dry_plant_material);
}

namespace {
WorldDefinition make_desert_world()
{
	WorldDefinition desert_world;
	desert_world.world_name = "desert";
	desert_world.base_seed = 1101U;
	desert_world.sky_zenith_colour = glm::vec3(0.34f, 0.44f, 0.72f);
	desert_world.sky_horizon_colour = glm::vec3(0.82f, 0.58f, 0.5f);
	desert_world.fog_colour = glm::vec3(0.8f, 0.56f, 0.48f);
	desert_world.fog_density = 0.016f;
	// Sun sits low ahead, so player walks into it
	desert_world.key_light_direction = glm::normalize(glm::vec3(0.18f, 0.32f, -1.0f));
	desert_world.key_light_colour = glm::vec3(2.2f, 1.85f, 1.5f);
	desert_world.celestial_direction = glm::normalize(glm::vec3(0.12f, 0.09f, -1.0f));
	desert_world.celestial_colour = glm::vec3(12.0f, 10.0f, 8.0f);
	desert_world.celestial_angular_radius = 0.07f;
	desert_world.ambient_sky_colour = glm::vec3(0.42f, 0.36f, 0.4f);
	desert_world.ambient_ground_colour = glm::vec3(0.38f, 0.24f, 0.18f);
	desert_world.exposure = 0.9f;
	desert_world.ground_texture = "sand";
	desert_world.ground_uv_per_metre = 0.35f;
	desert_world.ground_height_amplitude = 1.6f;
	desert_world.ground_feature_size = 26.0f;

	ScatterRule pillar_rule;
	pillar_rule.prop_name = "mesa_pillar";
	pillar_rule.variant_count = 3;
	pillar_rule.count_per_chunk = 0.35f;
	pillar_rule.minimum_scale = 0.7f;
	pillar_rule.maximum_scale = 1.7f;
	pillar_rule.tint_low = glm::vec3(0.92f, 0.88f, 0.86f);
	desert_world.scatter_rules.push_back(pillar_rule);

	ScatterRule rock_rule;
	rock_rule.prop_name = "desert_rock";
	rock_rule.count_per_chunk = 3.0f;
	rock_rule.minimum_scale = 0.4f;
	rock_rule.maximum_scale = 1.6f;
	rock_rule.sink_depth = 0.2f;
	desert_world.scatter_rules.push_back(rock_rule);

	ScatterRule bush_rule;
	bush_rule.prop_name = "scrub_bush";
	bush_rule.count_per_chunk = 9.0f;
	bush_rule.minimum_scale = 0.7f;
	bush_rule.maximum_scale = 1.5f;
	bush_rule.tint_low = glm::vec3(0.8f, 0.85f, 0.75f);
	desert_world.scatter_rules.push_back(bush_rule);

	ScatterRule saguaro_rule;
	saguaro_rule.prop_name = "saguaro_cactus";
	saguaro_rule.variant_count = 4;
	saguaro_rule.count_per_chunk = 1.3f;
	saguaro_rule.minimum_scale = 0.8f;
	saguaro_rule.maximum_scale = 1.25f;
	saguaro_rule.tint_low = glm::vec3(0.9f, 0.95f, 0.9f);
	saguaro_rule.tint_high = glm::vec3(1.05f, 1.05f, 1.0f);
	desert_world.scatter_rules.push_back(saguaro_rule);

	ScatterRule barrel_rule;
	barrel_rule.prop_name = "barrel_cactus";
	barrel_rule.count_per_chunk = 1.8f;
	barrel_rule.minimum_scale = 0.7f;
	barrel_rule.maximum_scale = 1.3f;
	desert_world.scatter_rules.push_back(barrel_rule);

	ScatterRule prickly_rule;
	prickly_rule.prop_name = "prickly_pear_cactus";
	prickly_rule.variant_count = 3;
	prickly_rule.count_per_chunk = 1.4f;
	prickly_rule.minimum_scale = 0.8f;
	prickly_rule.maximum_scale = 1.2f;
	desert_world.scatter_rules.push_back(prickly_rule);

	desert_world.drifting_prop_name = "tumbleweed";
	desert_world.drifting_prop_count = 7;
	desert_world.wind_direction = glm::normalize(glm::vec3(1.0f, 0.0f, 0.35f));
	desert_world.particle_style = ParticleStyle::rain;
	desert_world.particle_colour = glm::vec3(1.0f, 0.92f, 0.9f);
	desert_world.particle_count = 500;
	desert_world.trail_style = TrailStyle::footprints;
	desert_world.trail_colour = glm::vec3(0.78f, 0.7f, 0.68f);
	desert_world.tracer_gather_radius = 40.0f;
	desert_world.door_spawn_distance = 55.0f;
	return desert_world;
}

WorldDefinition make_snow_forest_world()
{
	WorldDefinition snow_world;
	snow_world.world_name = "snow forest";
	snow_world.base_seed = 2207U;
	snow_world.sky_zenith_colour = glm::vec3(0.03f, 0.05f, 0.12f);
	snow_world.sky_horizon_colour = glm::vec3(0.13f, 0.18f, 0.32f);
	snow_world.fog_colour = glm::vec3(0.13f, 0.18f, 0.31f);
	snow_world.fog_density = 0.055f;
	snow_world.key_light_direction = glm::normalize(glm::vec3(-0.35f, 0.8f, 0.45f));
	snow_world.key_light_colour = glm::vec3(0.4f, 0.48f, 0.75f);
	snow_world.celestial_direction = glm::normalize(glm::vec3(-0.35f, 0.5f, -0.8f));
	snow_world.celestial_colour = glm::vec3(1.5f, 1.8f, 2.4f);
	snow_world.celestial_angular_radius = 0.03f;
	snow_world.ambient_sky_colour = glm::vec3(0.22f, 0.28f, 0.46f);
	snow_world.ambient_ground_colour = glm::vec3(0.24f, 0.28f, 0.4f);
	snow_world.exposure = 1.2f;
	snow_world.ground_texture = "snow";
	snow_world.ground_uv_per_metre = 0.5f;
	snow_world.ground_height_amplitude = 1.3f;
	snow_world.ground_feature_size = 22.0f;

	ScatterRule tree_rule;
	tree_rule.prop_name = "bare_tree";
	tree_rule.variant_count = 12;
	tree_rule.count_per_chunk = 5.0f;
	tree_rule.minimum_scale = 0.8f;
	tree_rule.maximum_scale = 1.2f;
	tree_rule.tint_low = glm::vec3(0.8f, 0.82f, 0.88f);
	tree_rule.tint_high = glm::vec3(1.1f, 1.05f, 1.05f);
	snow_world.scatter_rules.push_back(tree_rule);

	ScatterRule pine_rule;
	pine_rule.prop_name = "snowy_pine";
	pine_rule.variant_count = 2;
	pine_rule.count_per_chunk = 1.6f;
	pine_rule.minimum_scale = 0.8f;
	pine_rule.maximum_scale = 1.3f;
	snow_world.scatter_rules.push_back(pine_rule);

	ScatterRule stump_rule;
	stump_rule.prop_name = "tree_stump";
	stump_rule.count_per_chunk = 1.0f;
	stump_rule.minimum_scale = 0.8f;
	stump_rule.maximum_scale = 1.4f;
	snow_world.scatter_rules.push_back(stump_rule);

	ScatterRule grave_rule;
	grave_rule.prop_name = "gravestone";
	grave_rule.count_per_chunk = 2.5f;
	grave_rule.minimum_scale = 0.8f;
	grave_rule.maximum_scale = 1.2f;
	grave_rule.sink_depth = 0.1f;
	snow_world.scatter_rules.push_back(grave_rule);

	ScatterRule grass_rule;
	grass_rule.prop_name = "frost_grass";
	grass_rule.count_per_chunk = 10.0f;
	grass_rule.minimum_scale = 0.6f;
	grass_rule.maximum_scale = 1.2f;
	snow_world.scatter_rules.push_back(grass_rule);

	snow_world.particle_style = ParticleStyle::snow;
	snow_world.particle_colour = glm::vec3(0.85f, 0.9f, 1.0f);
	snow_world.particle_count = 2500;
	snow_world.trail_style = TrailStyle::deep_footprints;
	snow_world.trail_colour = glm::vec3(0.42f, 0.5f, 0.72f);
	snow_world.door_spawn_distance = 50.0f;
	return snow_world;
}
}

std::vector<WorldDefinition> build_world_sequence()
{
	return {
		make_desert_world(),
		make_snow_forest_world(),
	};
}
