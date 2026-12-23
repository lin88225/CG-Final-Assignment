#include "world_definitions.h"
#include "procedural_meshes.h"
#include "static_mesh_loader.h"

#include <core/resource_paths.h>

#include <glm/gtc/matrix_transform.hpp>

#include <iostream>

void PropCatalogue::add_prop(const std::string &prop_name, MeshData mesh_data, PropMaterial material)
{
	// A Blender model at model/props/<prop name>.glb replaces generated mesh, same material and collision
	std::string override_path = "model/props/" + prop_name + ".glb";
	if (resource_exists(override_path)) {
		MeshData loaded_mesh;
		if (load_static_mesh(resolve_resource_path(override_path), loaded_mesh)) {
			std::cout << "Prop " << prop_name << " loaded from " << override_path << std::endl;
			mesh_data = std::move(loaded_mesh);
		}
	}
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

	PropMaterial flower_material;
	flower_material.wind_sway = 0.35f;
	// Moon shadows of petals are too small to see, skipping them halves shadow pass cost
	flower_material.casts_shadow = false;
	for (int variant_index = 0; variant_index < 2; ++variant_index) {
		std::string clump_name = "flower_clump_" + std::to_string(variant_index);
		add_prop(clump_name, prop_meshes::build_flower_clump(3000U + variant_index * 7U, false), flower_material);
		// Same flower positions with flat single triangle petals, swapped in for chunks further out
		add_prop(clump_name + "_distant", prop_meshes::build_flower_clump(3000U + variant_index * 7U, true), flower_material);
		set_distant_variant(clump_name, clump_name + "_distant");
	}
	add_prop("frost_grass", prop_meshes::build_tall_stem_grass(), dry_plant_material);

	// Pool rooms: tiled walls cast shadows, ceiling lets light through so rooms stay bright
	PropMaterial tile_material;
	tile_material.texture_name = "cream_tiles";
	add_prop("tunnel_walls", prop_meshes::build_tunnel_walls(16.0f, 4.0f, 4.5f), tile_material);
	PropMaterial ceiling_tile_material;
	ceiling_tile_material.texture_name = "cream_tiles";
	ceiling_tile_material.casts_shadow = false;
	add_prop("tunnel_ceiling", prop_meshes::build_tunnel_ceiling(16.0f, 4.0f, 4.5f), ceiling_tile_material);
	PropMaterial strip_light_material;
	strip_light_material.emissive_strength = 2.5f;
	strip_light_material.casts_shadow = false;
	add_prop("tunnel_light_strip", prop_meshes::build_tunnel_light_strip(16.0f, 4.5f), strip_light_material);
	PropMaterial ladder_material;
	ladder_material.mirror_reflectivity = 0.25f;
	add_prop("pool_ladder", prop_meshes::build_pool_ladder(), ladder_material);
	PropMaterial window_glow_material;
	window_glow_material.emissive_strength = 3.0f;
	window_glow_material.casts_shadow = false;
	for (int variant_index = 0; variant_index < 3; ++variant_index) {
		add_prop("pool_dressing_" + std::to_string(variant_index), prop_meshes::build_pool_room_dressing(variant_index), tile_material);
		add_prop("pool_glow_" + std::to_string(variant_index), prop_meshes::build_pool_room_glow(variant_index), window_glow_material);
	}
	PropMaterial glass_material;
	glass_material.glass_refractive_index = 1.5f;
	glass_material.casts_shadow = false;
	glass_material.collision_radius = 0.45f;
	add_prop("glass_orb", prop_meshes::build_glass_orb(), glass_material);
	glass_material.collision_radius = 0.0f;
	add_prop("glass_vase", prop_meshes::build_glass_vase(), glass_material);
	// Endless stairwell: concrete flights, ceiling that lets light through, warm wall lamps
	const float stair_rise_per_metre = 0.5f;
	PropMaterial stair_material;
	stair_material.texture_name = "plaster";
	add_prop("stairwell_segment", prop_meshes::build_stairwell_segment(stair_rise_per_metre, 0.4f), stair_material);
	PropMaterial stair_ceiling_material;
	stair_ceiling_material.texture_name = "plaster";
	stair_ceiling_material.casts_shadow = false;
	add_prop("stairwell_ceiling", prop_meshes::build_stairwell_ceiling(stair_rise_per_metre), stair_ceiling_material);
	PropMaterial stair_lamp_material;
	stair_lamp_material.emissive_strength = 4.0f;
	stair_lamp_material.casts_shadow = false;
	add_prop("stairwell_lamps", prop_meshes::build_stairwell_lamps(stair_rise_per_metre), stair_lamp_material);
	PropMaterial plaster_material;
	plaster_material.texture_name = "plaster";
	add_prop("white_arrival_building", prop_meshes::build_white_arrival_building(), plaster_material);

	PropMaterial wood_floor_material;
	wood_floor_material.texture_name = "wood_floor";
	wood_floor_material.mirror_reflectivity = 0.12f;
	add_prop("house_floor", prop_meshes::build_house_floor(), wood_floor_material);
	PropMaterial wallpaper_material;
	wallpaper_material.texture_name = "wallpaper";
	add_prop("house_walls", prop_meshes::build_house_walls(), wallpaper_material);
	add_prop("house_ceiling", prop_meshes::build_house_ceiling(), PropMaterial());
	add_prop("house_furniture", prop_meshes::build_house_furniture(), PropMaterial());
	PropMaterial rug_material;
	rug_material.texture_name = "rug";
	rug_material.casts_shadow = false;
	add_prop("house_rug", prop_meshes::build_house_rug(), rug_material);
	PropMaterial lamp_material;
	lamp_material.emissive_strength = 1.8f;
	add_prop("house_lamp_shade", prop_meshes::build_house_lamp_shade(), lamp_material);
	PropMaterial screen_material;
	screen_material.texture_name = "crt_screen";
	screen_material.emissive_strength = 1.3f;
	screen_material.casts_shadow = false;
	add_prop("computer_screen", prop_meshes::build_computer_screen(), screen_material);
	// Raster shows it as pale glass, ray tracer shows true reflection
	PropMaterial mirror_material;
	mirror_material.mirror_reflectivity = 0.9f;
	mirror_material.casts_shadow = false;
	add_prop("house_mirror", prop_meshes::build_house_mirror(), mirror_material);

	PropMaterial frame_material;
	frame_material.collision_radius = 0.0f;
	add_prop("empty_door_frame", prop_meshes::build_empty_door_frame(), frame_material);
	add_prop("outside_ground", prop_meshes::build_outside_ground(), PropMaterial());

	PropMaterial door_frame_material;
	door_frame_material.emissive_strength = 0.08f;
	add_prop("door_frame", prop_meshes::build_door_frame(), door_frame_material);
	PropMaterial door_leaf_material;
	door_leaf_material.texture_name = "door_wood";
	add_prop("door_leaf", prop_meshes::build_door_leaf(), door_leaf_material);
	PropMaterial door_light_material;
	door_light_material.emissive_strength = 0.0f;
	door_light_material.casts_shadow = false;
	add_prop("door_light", prop_meshes::build_door_light_plane(), door_light_material);
}

namespace {

WorldDefinition make_house_world_for(bool morning)
{
	WorldDefinition house_world;
	house_world.world_name = "house";
	house_world.footstep_surface = FootstepSurface::wooden_floor;
	house_world.is_infinite = false;
	// Dusk outside: deep red sky behind a line of black bare trees
	house_world.sky_zenith_colour = glm::vec3(0.1f, 0.025f, 0.05f);
	house_world.sky_horizon_colour = glm::vec3(0.62f, 0.17f, 0.19f);
	house_world.fog_colour = glm::vec3(0.3f, 0.08f, 0.1f);
	house_world.fog_density = 0.0f;
	// Low red light through left window throws branch shadows across floor
	house_world.key_light_direction = glm::normalize(glm::vec3(-1.0f, 0.32f, 0.12f));
	house_world.key_light_colour = glm::vec3(0.62f, 0.2f, 0.2f);
	house_world.celestial_direction = house_world.key_light_direction;
	house_world.celestial_colour = glm::vec3(0.0f);
	house_world.celestial_angular_radius = 0.06f;
	house_world.ambient_sky_colour = glm::vec3(0.05f, 0.025f, 0.03f);
	house_world.ambient_ground_colour = glm::vec3(0.018f, 0.012f, 0.012f);
	house_world.exposure = 1.25f;
	// Morning outside, warm low sun through the window, blue sky and no lamp
	if (morning) {
		house_world.sky_zenith_colour = glm::vec3(0.22f, 0.42f, 0.82f);
		house_world.sky_horizon_colour = glm::vec3(0.78f, 0.82f, 0.88f);
		house_world.fog_colour = glm::vec3(0.78f, 0.82f, 0.88f);
		house_world.key_light_direction = glm::normalize(glm::vec3(-1.0f, 0.5f, 0.15f));
		house_world.key_light_colour = glm::vec3(2.1f, 1.75f, 1.25f);
		house_world.celestial_direction = house_world.key_light_direction;
		house_world.celestial_colour = glm::vec3(4.0f, 3.4f, 2.5f);
		house_world.ambient_sky_colour = glm::vec3(0.4f, 0.4f, 0.4f);
		house_world.ambient_ground_colour = glm::vec3(0.2f, 0.17f, 0.13f);
		house_world.exposure = 0.95f;
	}
	// Warm desk lamp is main light in room
	house_world.point_light_position = glm::vec3(-0.97f, 1.02f, -1.56f);
	house_world.point_light_colour = morning ? glm::vec3(0.0f) : glm::vec3(1.0f, 0.68f, 0.38f);
	house_world.point_light_range = 3.6f;
	// Tree silhouettes outside window, nearest ones cast shadows into room
	const glm::vec3 outside_tree_spots[] = {
		glm::vec3(-4.2f, 0.0f, 0.9f), glm::vec3(-5.5f, 0.0f, -1.6f), glm::vec3(-6.3f, 0.0f, 2.8f), glm::vec3(-8.0f, 0.0f, 0.2f),
		glm::vec3(-9.5f, 0.0f, -3.5f), glm::vec3(-10.5f, 0.0f, 4.5f), glm::vec3(-12.0f, 0.0f, -0.8f), glm::vec3(-14.0f, 0.0f, 2.0f),
		glm::vec3(-16.0f, 0.0f, -5.0f), glm::vec3(-18.0f, 0.0f, 6.0f), glm::vec3(-20.0f, 0.0f, 1.0f),
	};
	int tree_variant = 0;
	for (const glm::vec3 &tree_spot : outside_tree_spots) {
		glm::mat4 tree_transform = glm::rotate(glm::translate(glm::mat4(1.0f), tree_spot), tree_variant * 1.3f, glm::vec3(0.0f, 1.0f, 0.0f));
		tree_transform = glm::scale(tree_transform, glm::vec3(0.9f + 0.05f * (tree_variant % 4)));
		house_world.fixed_placements.push_back({ "bare_tree_" + std::to_string((tree_variant * 5) % 12), tree_transform, morning ? glm::vec3(2.0f, 1.7f, 1.4f) : glm::vec3(0.08f, 0.05f, 0.06f) });
		tree_variant++;
	}
	// Yard turns green in the daylight
	house_world.fixed_placements.push_back({ "outside_ground", glm::mat4(1.0f), morning ? glm::vec3(1.6f, 4.0f, 2.0f) : glm::vec3(1.0f) });
	// Glass vase on desk beside PC, lamp light bends through it in traced image
	house_world.fixed_placements.push_back({ "glass_vase", glm::translate(glm::mat4(1.0f), glm::vec3(-1.72f, 0.765f, -1.55f)), glm::vec3(1.0f) });
	for (const char *room_part : { "house_floor", "house_walls", "house_ceiling", "house_furniture", "house_rug", "house_lamp_shade", "house_mirror", "computer_screen" }) {
		house_world.fixed_placements.push_back({ room_part, glm::mat4(1.0f), glm::vec3(1.0f) });
	}
	house_world.trail_style = TrailStyle::footprints;
	house_world.trail_colour = glm::vec3(0.85f, 0.8f, 0.75f);
	house_world.tracer_gather_radius = 14.0f;
	house_world.fixed_door_position = glm::vec3(0.0f, 0.0f, -2.0f);
	house_world.door_spawn_distance = 0.0f;
	house_world.blocking_rectangles = {
		glm::vec4(-1.9f, -1.9f, -0.75f, -1.33f),
		glm::vec4(-1.54f, -1.26f, -1.1f, -0.84f),
		glm::vec4(0.93f, -1.9f, 1.92f, 0.07f),
		glm::vec4(1.48f, 0.43f, 1.92f, 1.37f),
		glm::vec4(1.45f, 1.45f, 1.9f, 1.9f),
		glm::vec4(-1.92f, 1.38f, -0.78f, 1.92f),
		glm::vec4(-0.52f, 1.66f, 0.52f, 1.92f),
		glm::vec4(0.64f, 1.44f, 1.06f, 1.86f),
		glm::vec4(-1.92f, 0.08f, -1.78f, 1.02f),
		// Floor cushion by window
		glm::vec4(-1.58f, 0.27f, -1.02f, 0.83f),
	};
	return house_world;
}

WorldDefinition make_desert_world()
{
	WorldDefinition desert_world;
	desert_world.world_name = "desert";
	desert_world.footstep_surface = FootstepSurface::sand;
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
	desert_world.particle_style = ParticleStyle::none;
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
	snow_world.footstep_surface = FootstepSurface::snow;
	snow_world.base_seed = 2207U;
	snow_world.sky_zenith_colour = glm::vec3(0.03f, 0.05f, 0.12f);
	snow_world.sky_horizon_colour = glm::vec3(0.13f, 0.18f, 0.32f);
	snow_world.fog_colour = glm::vec3(0.13f, 0.18f, 0.31f);
	snow_world.fog_density = 0.069f;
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

WorldDefinition make_flower_field_world()
{
	WorldDefinition flower_world;
	flower_world.world_name = "flower field";
	flower_world.footstep_surface = FootstepSurface::flowers;
	flower_world.base_seed = 3313U;
	flower_world.sky_zenith_colour = glm::vec3(0.0f, 0.0f, 0.0f);
	flower_world.sky_horizon_colour = glm::vec3(0.02f, 0.004f, 0.008f);
	flower_world.fog_colour = glm::vec3(0.015f, 0.002f, 0.005f);
	flower_world.fog_density = 0.055f;
	// One moon ahead and high, only light in this world
	flower_world.celestial_direction = glm::normalize(glm::vec3(0.1f, 0.13f, -1.0f));
	// Pale, soft moon that reads as a disc without flooding frame with bloom
	flower_world.celestial_colour = glm::vec3(0.95f, 0.88f, 1.15f);
	flower_world.celestial_angular_radius = 0.06f;
	flower_world.key_light_direction = glm::normalize(glm::vec3(0.1f, 0.4f, -1.0f));
	flower_world.key_light_colour = glm::vec3(0.75f, 0.62f, 0.95f);
	flower_world.ambient_sky_colour = glm::vec3(0.16f, 0.05f, 0.08f);
	flower_world.ambient_ground_colour = glm::vec3(0.12f, 0.02f, 0.03f);
	flower_world.exposure = 1.4f;
	flower_world.ground_texture = "flower_soil";
	flower_world.ground_uv_per_metre = 0.6f;
	flower_world.ground_height_amplitude = 0.6f;
	flower_world.ground_feature_size = 30.0f;

	ScatterRule flower_rule;
	flower_rule.prop_name = "flower_clump";
	flower_rule.variant_count = 2;
	flower_rule.count_per_chunk = 420.0f;
	flower_rule.minimum_scale = 0.8f;
	flower_rule.maximum_scale = 1.25f;
	flower_rule.tint_low = glm::vec3(0.85f, 0.06f, 0.05f);
	flower_rule.tint_high = glm::vec3(1.0f, 0.12f, 0.1f);
	flower_world.scatter_rules.push_back(flower_rule);

	flower_world.particle_style = ParticleStyle::petals;
	flower_world.particle_colour = glm::vec3(0.9f, 0.08f, 0.06f);
	flower_world.particle_count = 400;
	flower_world.trail_style = TrailStyle::crushed_path;
	flower_world.trail_colour = glm::vec3(0.15f, 0.05f, 0.06f);
	flower_world.tracer_gather_radius = 18.0f;
	// Dense flowers cost a lot of triangles, fog is thick so a smaller ring hides its edge
	flower_world.chunk_ring_radius = 2;
	flower_world.door_spawn_distance = 50.0f;
	return flower_world;
}

WorldDefinition make_flooded_tunnel_world()
{
	WorldDefinition tunnel_world;
	tunnel_world.world_name = "pool rooms";
	tunnel_world.footstep_surface = FootstepSurface::shin_deep_water;
	tunnel_world.base_seed = 4421U;
	tunnel_world.is_corridor = true;
	tunnel_world.chunk_ring_radius = 5;
	tunnel_world.corridor_half_width = 4.0f;
	tunnel_world.corridor_left_ledge_width = 1.4f;
	tunnel_world.corridor_portal_half_width = 1.6f;
	tunnel_world.sky_zenith_colour = glm::vec3(0.85f, 0.86f, 0.78f);
	tunnel_world.sky_horizon_colour = glm::vec3(0.85f, 0.86f, 0.78f);
	// Pale bright haze, far openings melt into light like an empty indoor pool
	tunnel_world.fog_colour = glm::vec3(0.82f, 0.84f, 0.76f);
	tunnel_world.fog_density = 0.032f;
	tunnel_world.key_light_direction = glm::normalize(glm::vec3(0.2f, 1.0f, -0.3f));
	tunnel_world.key_light_colour = glm::vec3(1.05f, 1.05f, 0.98f);
	tunnel_world.celestial_direction = glm::vec3(0.0f, 1.0f, 0.0f);
	tunnel_world.celestial_colour = glm::vec3(0.0f);
	tunnel_world.celestial_angular_radius = 0.0f;
	tunnel_world.ambient_sky_colour = glm::vec3(0.5f, 0.52f, 0.46f);
	tunnel_world.ambient_ground_colour = glm::vec3(0.36f, 0.44f, 0.4f);
	tunnel_world.exposure = 1.0f;
	tunnel_world.ground_texture = "pool_tiles";
	tunnel_world.ground_tint = glm::vec3(1.0f);
	tunnel_world.ground_uv_per_metre = 0.25f;
	// Floor is tiled pool bottom, clear water sheet above it reflects and tints, legs show through
	tunnel_world.ground_mirror_reflectivity = 0.0f;
	tunnel_world.standing_water_depth = 0.3f;
	tunnel_world.standing_water_absorption = glm::vec3(3.2f, 1.0f, 1.25f);
	tunnel_world.standing_water_scatter_colour = glm::vec3(0.05f, 0.3f, 0.27f);

	for (const char *segment_part : { "tunnel_walls", "tunnel_ceiling", "tunnel_light_strip", "pool_ladder" }) {
		ScatterRule segment_rule;
		segment_rule.prop_name = segment_part;
		segment_rule.placement = ScatterPlacement::corridor_segment;
		tunnel_world.scatter_rules.push_back(segment_rule);
	}
	// Each room picks one of three dressings from its coordinates, glowing windows follow same pick
	for (const char *dressing_part : { "pool_dressing", "pool_glow" }) {
		ScatterRule dressing_rule;
		dressing_rule.prop_name = dressing_part;
		dressing_rule.variant_count = 3;
		dressing_rule.placement = ScatterPlacement::corridor_segment;
		tunnel_world.scatter_rules.push_back(dressing_rule);
	}

	tunnel_world.particle_style = ParticleStyle::dust;
	tunnel_world.particle_colour = glm::vec3(1.0f, 1.0f, 0.95f);
	tunnel_world.particle_count = 250;
	tunnel_world.trail_style = TrailStyle::ripples;
	tunnel_world.trail_colour = glm::vec3(1.25f, 1.35f, 1.3f);
	tunnel_world.tracer_gather_radius = 36.0f;
	tunnel_world.door_spawn_distance = 70.0f;
	return tunnel_world;
}

}

WorldDefinition make_house_world(bool morning)
{
	return make_house_world_for(morning);
}

WorldDefinition make_stairwell_world()
{
	WorldDefinition stair_world;
	stair_world.world_name = "stairwell";
	stair_world.footstep_surface = FootstepSurface::stone;
	stair_world.base_seed = 6637U;
	stair_world.is_corridor = true;
	stair_world.chunk_ring_radius = 4;
	stair_world.corridor_half_width = 2.0f;
	// Stairs fall half a metre per metre, two treads of 0.2 m rise per metre
	stair_world.descent_rise_per_metre = 0.5f;
	stair_world.descent_tread_depth = 0.4f;
	stair_world.hide_streamed_ground = true;
	stair_world.camera_orbit_distance = 2.8f;
	stair_world.camera_orbit_pitch = 0.45f;
	stair_world.sky_zenith_colour = glm::vec3(0.02f, 0.025f, 0.04f);
	stair_world.sky_horizon_colour = glm::vec3(0.03f, 0.035f, 0.05f);
	// Stairs vanish into dark below, fog hides end of loaded flights
	stair_world.fog_colour = glm::vec3(0.03f, 0.035f, 0.05f);
	stair_world.fog_density = 0.075f;
	stair_world.key_light_direction = glm::normalize(glm::vec3(0.35f, 1.0f, 0.25f));
	stair_world.key_light_colour = glm::vec3(0.3f, 0.27f, 0.22f);
	stair_world.celestial_direction = glm::vec3(0.0f, 1.0f, 0.0f);
	stair_world.celestial_colour = glm::vec3(0.0f);
	stair_world.celestial_angular_radius = 0.0f;
	stair_world.ambient_sky_colour = glm::vec3(0.09f, 0.1f, 0.13f);
	stair_world.ambient_ground_colour = glm::vec3(0.05f, 0.05f, 0.07f);
	stair_world.exposure = 1.1f;
	stair_world.ground_texture = "plain";
	for (const char *segment_part : { "stairwell_segment", "stairwell_ceiling", "stairwell_lamps" }) {
		ScatterRule segment_rule;
		segment_rule.prop_name = segment_part;
		segment_rule.placement = ScatterPlacement::corridor_segment;
		stair_world.scatter_rules.push_back(segment_rule);
	}
	// Dust specks read as falling snow against dark stairs
	stair_world.particle_style = ParticleStyle::none;
	stair_world.trail_style = TrailStyle::footprints;
	stair_world.trail_colour = glm::vec3(0.72f, 0.72f, 0.7f);
	stair_world.tracer_gather_radius = 24.0f;
	stair_world.door_spawn_distance = 60.0f;
	return stair_world;
}

WorldDefinition make_sky_mirror_world()
{
	WorldDefinition sky_world;
	sky_world.world_name = "sky mirror";
	sky_world.footstep_surface = FootstepSurface::silent;
	sky_world.base_seed = 5531U;
	sky_world.sky_zenith_colour = glm::vec3(0.02f, 0.12f, 0.5f);
	sky_world.sky_horizon_colour = glm::vec3(0.22f, 0.44f, 0.82f);
	sky_world.fog_colour = glm::vec3(0.42f, 0.62f, 0.9f);
	// No fog, water runs to a clean horizon, props dither in instead
	sky_world.fog_density = 0.0f;
	sky_world.prop_fade_start = 30.0f;
	sky_world.prop_fade_end = 44.0f;
	sky_world.key_light_direction = glm::normalize(glm::vec3(0.35f, 0.75f, -0.55f));
	sky_world.key_light_colour = glm::vec3(2.2f, 2.1f, 1.95f);
	sky_world.celestial_direction = sky_world.key_light_direction;
	sky_world.celestial_colour = glm::vec3(5.0f, 5.0f, 4.6f);
	sky_world.celestial_angular_radius = 0.035f;
	sky_world.cloud_coverage = 0.56f;
	sky_world.cloud_lit_colour = glm::vec3(1.3f, 1.32f, 1.38f);
	sky_world.cloud_shadow_colour = glm::vec3(0.62f, 0.74f, 0.94f);
	sky_world.ambient_sky_colour = glm::vec3(0.5f, 0.6f, 0.8f);
	sky_world.ambient_ground_colour = glm::vec3(0.25f, 0.35f, 0.55f);
	sky_world.exposure = 0.85f;
	sky_world.ground_texture = "plain";
	sky_world.ground_tint = glm::vec3(0.04f, 0.12f, 0.32f);
	sky_world.ground_mirror_reflectivity = 0.85f;
	sky_world.ground_is_open_water = true;
	// Player steps out of a white building, entry door stands inside it behind her
	sky_world.fixed_placements.push_back({ "white_arrival_building", glm::mat4(1.0f), glm::vec3(1.0f) });
	// One big glass ball just outside opening, first thing seen on stepping out
	glm::mat4 orb_transform = glm::scale(glm::translate(glm::mat4(1.0f), glm::vec3(2.6f, -0.55f, -6.8f)), glm::vec3(1.8f));
	sky_world.fixed_placements.push_back({ "glass_orb", orb_transform, glm::vec3(1.0f) });
	sky_world.arrival_clearing_radius = 12.0f;
	// Walls as rectangles in absolute x and z, minimum then maximum corner
	sky_world.blocking_rectangles = {
		glm::vec4(-2.6f, -3.0f, -2.2f, 8.0f),
		glm::vec4(2.2f, -3.0f, 2.6f, 4.6f),
		glm::vec4(2.2f, 5.6f, 2.6f, 8.0f),
		glm::vec4(-2.6f, 7.6f, 2.6f, 8.0f),
		glm::vec4(-2.6f, -3.0f, -1.5f, -2.6f),
		glm::vec4(1.5f, -3.0f, 2.6f, -2.6f),
		// Glass ball outside opening
		glm::vec4(1.95f, -7.45f, 3.25f, -6.15f),
	};

	// Glass balls resting half in water, they bend sky and sea seen through them
	ScatterRule orb_rule;
	orb_rule.prop_name = "glass_orb";
	orb_rule.count_per_chunk = 0.35f;
	orb_rule.minimum_scale = 0.8f;
	orb_rule.maximum_scale = 2.2f;
	orb_rule.sink_depth = 0.35f;
	sky_world.scatter_rules.push_back(orb_rule);

	sky_world.particle_style = ParticleStyle::none;
	sky_world.trail_style = TrailStyle::ripples;
	sky_world.trail_colour = glm::vec3(1.4f, 1.5f, 1.6f);
	sky_world.tracer_gather_radius = 34.0f;
	sky_world.door_spawn_distance = 50.0f;
	return sky_world;
}

std::vector<WorldDefinition> build_world_sequence()
{
	return {
		make_house_world(false),
		make_desert_world(),
		make_snow_forest_world(),
		make_flower_field_world(),
		make_flooded_tunnel_world(),
		make_stairwell_world(),
		make_sky_mirror_world(),
	};
}
