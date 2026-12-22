#include "flower_flattening.h"
#include "world_streamer.h"

#include <core/hash_noise.h>

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cstdlib>
#include <cmath>

namespace {

const int ground_cells_per_side = 16;

glm::mat4 make_placement_matrix(glm::vec3 position, float yaw_radians, float uniform_scale)
{
	glm::mat4 placement_matrix = glm::translate(glm::mat4(1.0f), position);
	placement_matrix = glm::rotate(placement_matrix, yaw_radians, glm::vec3(0.0f, 1.0f, 0.0f));
	return glm::scale(placement_matrix, glm::vec3(uniform_scale));
}

}

void WorldStreamer::begin_world(const WorldDefinition *world_definition, uint32_t visit_seed, PropCatalogue *prop_catalogue)
{
	end_world();
	active_world = world_definition;
	catalogue = prop_catalogue;
	active_seed = world_definition->base_seed ^ hash_unsigned_32(visit_seed);
	origin_chunk_x = 0;
	origin_chunk_z = 0;
	ring_radius_in_chunks = world_definition->chunk_ring_radius;
	has_road_strip = std::any_of(world_definition->scatter_rules.begin(), world_definition->scatter_rules.end(),
		[](const ScatterRule &scatter_rule) { return scatter_rule.placement == ScatterPlacement::road_line; });

	used_prop_indices.clear();
	for (const ScatterRule &scatter_rule : world_definition->scatter_rules) {
		for (int variant_index = 0; variant_index < scatter_rule.variant_count; ++variant_index) {
			int prop_index = resolve_prop_index(scatter_rule, static_cast<uint32_t>(variant_index));
			if (prop_index >= 0 && std::find(used_prop_indices.begin(), used_prop_indices.end(), prop_index) == used_prop_indices.end()) {
				used_prop_indices.push_back(prop_index);
				int distant_index = catalogue->at(prop_index).distant_variant_index;
				if (distant_index >= 0) used_prop_indices.push_back(distant_index);
			}
		}
	}
	for (const FixedPlacement &fixed_placement : world_definition->fixed_placements) {
		int prop_index = catalogue->index_of(fixed_placement.prop_name);
		if (prop_index >= 0 && std::find(used_prop_indices.begin(), used_prop_indices.end(), prop_index) == used_prop_indices.end()) {
			used_prop_indices.push_back(prop_index);
		}
	}

	drifting_objects.clear();
	drifting_prop_index = -1;
	if (world_definition->drifting_prop_count > 0) {
		drifting_prop_index = catalogue->index_of(world_definition->drifting_prop_name);
		if (drifting_prop_index >= 0) {
			used_prop_indices.push_back(drifting_prop_index);
		}
		SeededRandom drift_random(active_seed ^ 0xabcdU);
		for (int object_index = 0; object_index < world_definition->drifting_prop_count; ++object_index) {
			DriftingObject new_object;
			new_object.local_position = glm::vec3(drift_random.next_range(-30.0f, 30.0f), 0.0f, drift_random.next_range(-40.0f, 10.0f));
			new_object.roll_angle = drift_random.next_range(0.0f, 6.28f);
			new_object.speed = drift_random.next_range(1.5f, 3.5f);
			new_object.bounce_phase = drift_random.next_range(0.0f, 6.28f);
			drifting_objects.push_back(new_object);
		}
	}

	instance_lists_dirty = true;
	static_geometry_version++;
	ensure_chunks_around(glm::vec3(0.0f));
}

void WorldStreamer::end_world()
{
	for (auto &world_chunk : chunk_list) {
		world_chunk->ground_gpu_mesh.release();
	}
	chunk_list.clear();
	instances_by_prop.clear();
	drifting_objects.clear();
	active_world = nullptr;
}

glm::dvec2 WorldStreamer::absolute_origin() const
{
	return glm::dvec2(static_cast<double>(origin_chunk_x) * chunk_size, static_cast<double>(origin_chunk_z) * chunk_size);
}

double WorldStreamer::absolute_ground_height(double absolute_x, double absolute_z) const
{
	if (!active_world || !active_world->is_infinite || active_world->is_corridor) {
		return active_world ? active_world->ground_level : 0.0;
	}
	double feature_size = active_world->ground_feature_size;
	double noise_value = layered_value_noise(absolute_x / feature_size, absolute_z / feature_size, active_seed, 3);
	double height_value = (noise_value - 0.5) * 2.0 * active_world->ground_height_amplitude;
	// Road strip is flattened so road never floats or sinks
	if (has_road_strip) {
		double strip_blend = std::clamp((std::fabs(absolute_x) - 3.0) / 6.0, 0.0, 1.0);
		height_value *= strip_blend;
	}
	return height_value + active_world->ground_level;
}

float WorldStreamer::ground_height_at(float local_x, float local_z) const
{
	if (!active_world || !active_world->is_infinite) {
		return active_world ? active_world->ground_level : 0.0f;
	}
	if (active_world->descent_rise_per_metre > 0.0f) {
		// Height of tread underfoot, in local terms: origin shifts carry stair height with them
		float tread_depth = active_world->descent_tread_depth;
		float tread_centre_z = (std::floor(local_z / tread_depth) + 0.5f) * tread_depth;
		return active_world->ground_level + active_world->descent_rise_per_metre * tread_centre_z;
	}
	// Match triangulated ground exactly, so feet sit on visible surface
	glm::dvec2 origin_offset = absolute_origin();
	double absolute_x = local_x + origin_offset.x;
	double absolute_z = local_z + origin_offset.y;
	double cell_x = std::floor(absolute_x);
	double cell_z = std::floor(absolute_z);
	double fraction_x = absolute_x - cell_x;
	double fraction_z = absolute_z - cell_z;
	double height_00 = absolute_ground_height(cell_x, cell_z);
	double height_10 = absolute_ground_height(cell_x + 1.0, cell_z);
	double height_01 = absolute_ground_height(cell_x, cell_z + 1.0);
	double height_11 = absolute_ground_height(cell_x + 1.0, cell_z + 1.0);
	// Same diagonal split as ground mesh triangles
	double interpolated_height;
	if (fraction_x + fraction_z <= 1.0) {
		interpolated_height = height_00 + (height_10 - height_00) * fraction_x + (height_01 - height_00) * fraction_z;
	} else {
		interpolated_height = height_11 + (height_01 - height_11) * (1.0 - fraction_x) + (height_10 - height_11) * (1.0 - fraction_z);
	}
	return static_cast<float>(interpolated_height);
}

glm::mat4 WorldStreamer::fixed_placement_local_matrix(const FixedPlacement &fixed_placement) const
{
	// Placements are absolute, floating origin subtracts whole chunks from them
	glm::dvec2 origin_offset = absolute_origin();
	return glm::translate(glm::mat4(1.0f), glm::vec3(static_cast<float>(-origin_offset.x), 0.0f, static_cast<float>(-origin_offset.y))) * fixed_placement.placement_transform;
}

glm::vec3 WorldStreamer::clamp_to_walkable_area(glm::vec3 local_position) const
{
	if (!active_world) {
		return local_position;
	}
	if (!active_world->is_infinite) {
		// House walls hold player inside room, door gap is handled by door logic
		local_position.x = std::clamp(local_position.x, -1.65f, 1.65f);
		local_position.z = std::clamp(local_position.z, -1.75f, 1.65f);
		return local_position;
	}
	if (active_world->is_corridor) {
		float side_limit = active_world->corridor_half_width - 0.45f;
		float left_limit = -side_limit + active_world->corridor_left_ledge_width;
		float absolute_x = local_position.x + static_cast<float>(absolute_origin().x);
		absolute_x = std::clamp(absolute_x, left_limit, side_limit);
		local_position.x = absolute_x - static_cast<float>(absolute_origin().x);
	}
	return local_position;
}

glm::vec3 WorldStreamer::chunk_local_offset(const WorldChunk &world_chunk) const
{
	float local_corner_z = static_cast<float>(world_chunk.chunk_z - origin_chunk_z) * chunk_size;
	// Descending stairs: each chunk starts lower than one behind it
	float descent_height = active_world ? active_world->descent_rise_per_metre * local_corner_z : 0.0f;
	return glm::vec3(static_cast<float>(world_chunk.chunk_x - origin_chunk_x) * chunk_size, descent_height, local_corner_z);
}

int WorldStreamer::resolve_prop_index(const ScatterRule &scatter_rule, uint32_t variant_choice) const
{
	if (scatter_rule.variant_count <= 1) {
		return catalogue->index_of(scatter_rule.prop_name);
	}
	return catalogue->index_of(scatter_rule.prop_name + "_" + std::to_string(variant_choice % scatter_rule.variant_count));
}

std::unique_ptr<WorldChunk> WorldStreamer::generate_chunk(int64_t chunk_x, int64_t chunk_z)
{
	auto new_chunk = std::make_unique<WorldChunk>();
	new_chunk->chunk_x = chunk_x;
	new_chunk->chunk_z = chunk_z;

	double corner_x = static_cast<double>(chunk_x) * chunk_size;
	double corner_z = static_cast<double>(chunk_z) * chunk_size;

	// Ground grid, flat shaded triangles, corridor ground covers only tunnel width
	float ground_start_x = 0.0f;
	float ground_width = chunk_size;
	if (active_world->is_corridor) {
		ground_start_x = -active_world->corridor_half_width - 0.5f;
		ground_width = 2.0f * active_world->corridor_half_width + 1.0f;
	}
	int cells_across = active_world->is_corridor ? 4 : ground_cells_per_side;
	float cell_width = ground_width / cells_across;
	float cell_depth = chunk_size / ground_cells_per_side;
	MeshData &ground_data = new_chunk->ground_mesh_data;
	auto ground_corner = [&](int cell_column, int cell_row) {
		float relative_x = ground_start_x + cell_column * cell_width;
		float relative_z = cell_row * cell_depth;
		float corner_height = static_cast<float>(absolute_ground_height(corner_x + relative_x, corner_z + relative_z));
		return glm::vec3(relative_x, corner_height, relative_z);
	};
	auto add_ground_triangle = [&](glm::vec3 corner_a, glm::vec3 corner_b, glm::vec3 corner_c) {
		glm::vec3 face_normal = glm::normalize(glm::cross(corner_b - corner_a, corner_c - corner_a));
		uint32_t index_base = static_cast<uint32_t>(ground_data.vertices.size());
		float uv_scale = active_world->ground_uv_per_metre;
		// Absolute uv so texture lines up across chunk borders
		for (glm::vec3 corner_position : { corner_a, corner_b, corner_c }) {
			glm::vec2 absolute_uv(static_cast<float>(std::fmod(corner_x + corner_position.x, 1024.0)) * uv_scale,
				static_cast<float>(std::fmod(corner_z + corner_position.z, 1024.0)) * uv_scale);
			ground_data.vertices.push_back({ corner_position, face_normal, active_world->ground_tint, absolute_uv });
		}
		ground_data.indices.push_back(index_base);
		ground_data.indices.push_back(index_base + 1);
		ground_data.indices.push_back(index_base + 2);
	};
	for (int cell_row = 0; cell_row < ground_cells_per_side; ++cell_row) {
		for (int cell_column = 0; cell_column < cells_across; ++cell_column) {
			glm::vec3 corner_00 = ground_corner(cell_column, cell_row);
			glm::vec3 corner_10 = ground_corner(cell_column + 1, cell_row);
			glm::vec3 corner_01 = ground_corner(cell_column, cell_row + 1);
			glm::vec3 corner_11 = ground_corner(cell_column + 1, cell_row + 1);
			// Winding faces +y, diagonal matches ground_height_at
			add_ground_triangle(corner_00, corner_01, corner_10);
			add_ground_triangle(corner_11, corner_10, corner_01);
		}
	}
	new_chunk->ground_gpu_mesh.upload(ground_data);

	for (size_t rule_index = 0; rule_index < active_world->scatter_rules.size(); ++rule_index) {
		place_rule(*new_chunk, active_world->scatter_rules[rule_index], rule_index);
	}
	return new_chunk;
}

void WorldStreamer::place_rule(WorldChunk &world_chunk, const ScatterRule &scatter_rule, size_t rule_index)
{
	SeededRandom chunk_random(hash_combine_coordinates(world_chunk.chunk_x, world_chunk.chunk_z, active_seed, static_cast<uint32_t>(rule_index) + 1U));
	double corner_x = static_cast<double>(world_chunk.chunk_x) * chunk_size;
	double corner_z = static_cast<double>(world_chunk.chunk_z) * chunk_size;

	auto add_placement = [&](int prop_index, glm::vec3 relative_position, float yaw_radians, float uniform_scale, glm::vec3 tint) {
		if (prop_index < 0) return;
		ChunkPropPlacement new_placement;
		new_placement.prop_index = prop_index;
		new_placement.chunk_relative_matrix = make_placement_matrix(relative_position, yaw_radians, uniform_scale);
		new_placement.tint = tint;
		new_placement.chunk_relative_position = relative_position;
		world_chunk.placements.push_back(new_placement);
	};

	switch (scatter_rule.placement) {
	case ScatterPlacement::random_scatter: {
		int whole_count = static_cast<int>(scatter_rule.count_per_chunk);
		float fractional_part = scatter_rule.count_per_chunk - whole_count;
		int placement_count = whole_count + (chunk_random.next_unit_float() < fractional_part ? 1 : 0);
		for (int placement_index = 0; placement_index < placement_count; ++placement_index) {
			float relative_x = chunk_random.next_range(0.0f, chunk_size);
			float relative_z = chunk_random.next_range(0.0f, chunk_size);
			float yaw_radians = chunk_random.next_range(0.0f, 6.2831853f);
			float uniform_scale = chunk_random.next_range(scatter_rule.minimum_scale, scatter_rule.maximum_scale);
			float tint_mix = chunk_random.next_unit_float();
			uint32_t variant_choice = chunk_random.next_unsigned();
			double absolute_x = corner_x + relative_x;
			// Solid props keep clear of arrival point, flowers and grass may grow right up to it
			double absolute_z = corner_z + relative_z;
			int candidate_prop_index = resolve_prop_index(scatter_rule, variant_choice);
			bool is_solid = candidate_prop_index >= 0 && catalogue->at(candidate_prop_index).material.collision_radius > 0.0f;
			double clearing_radius = is_solid ? 4.0 + catalogue->at(candidate_prop_index).material.collision_radius * scatter_rule.maximum_scale : 0.0;
			// Worlds with a building at arrival keep every prop out of it
			clearing_radius = std::max(clearing_radius, static_cast<double>(active_world->arrival_clearing_radius));
			if (std::fabs(absolute_x) < scatter_rule.clear_strip_half_width || absolute_x * absolute_x + absolute_z * absolute_z < clearing_radius * clearing_radius) {
				continue;
			}
			float ground_height = static_cast<float>(absolute_ground_height(absolute_x, corner_z + relative_z));
			glm::vec3 tint = glm::mix(scatter_rule.tint_low, scatter_rule.tint_high, tint_mix);
			float height_offset = chunk_random.next_range(scatter_rule.minimum_height_offset, scatter_rule.maximum_height_offset);
			add_placement(resolve_prop_index(scatter_rule, variant_choice),
				glm::vec3(relative_x, ground_height - scatter_rule.sink_depth * uniform_scale + height_offset, relative_z), yaw_radians, uniform_scale, tint);
		}
		break;
	}
	case ScatterPlacement::road_line: {
		// Road runs along absolute x = 0, which is left edge of chunk column 0
		if (world_chunk.chunk_x == 0) {
			add_placement(resolve_prop_index(scatter_rule, 0U), glm::vec3(0.0f, 0.0f, chunk_size), 0.0f, 1.0f, scatter_rule.tint_low);
		}
		break;
	}
	case ScatterPlacement::corridor_segment: {
		// Variant comes from room coordinates alone, so every rule in a room picks same dressing
		uint32_t room_variant = hash_combine_coordinates(world_chunk.chunk_x, world_chunk.chunk_z, active_seed, 911U);
		add_placement(resolve_prop_index(scatter_rule, room_variant), glm::vec3(0.0f), 0.0f, 1.0f, scatter_rule.tint_low);
		break;
	}
	case ScatterPlacement::fence_run: {
		if (chunk_random.next_unit_float() >= scatter_rule.count_per_chunk) {
			break;
		}
		glm::vec2 run_start(chunk_random.next_range(0.0f, chunk_size), chunk_random.next_range(0.0f, chunk_size));
		float run_yaw = chunk_random.next_range(0.0f, 6.2831853f);
		glm::vec2 run_direction(std::cos(run_yaw), -std::sin(run_yaw));
		int section_count = 3 + static_cast<int>(chunk_random.next_unit_float() * 4.0f);
		for (int section_index = 0; section_index < section_count; ++section_index) {
			glm::vec2 section_start = run_start + run_direction * (4.0f * section_index);
			double absolute_x = corner_x + section_start.x;
			double end_absolute_x = absolute_x + run_direction.x * 4.0f;
			bool crosses_strip = std::fabs(absolute_x) < scatter_rule.clear_strip_half_width || std::fabs(end_absolute_x) < scatter_rule.clear_strip_half_width
				|| (absolute_x > 0.0) != (end_absolute_x > 0.0);
			if (crosses_strip) {
				continue;
			}
			float ground_height = static_cast<float>(absolute_ground_height(absolute_x, corner_z + section_start.y));
			add_placement(resolve_prop_index(scatter_rule, 0U), glm::vec3(section_start.x, ground_height - 0.05f, section_start.y), run_yaw, 1.0f, scatter_rule.tint_low);
		}
		break;
	}
	}
}

void WorldStreamer::ensure_chunks_around(glm::vec3 player_local_position)
{
	if (!active_world || !active_world->is_infinite) {
		if (instances_by_prop.empty() && active_world) {
			instance_lists_dirty = true;
		}
		return;
	}
	glm::dvec2 origin_offset = absolute_origin();
	player_chunk_x = static_cast<int64_t>(std::floor((player_local_position.x + origin_offset.x) / chunk_size));
	player_chunk_z = static_cast<int64_t>(std::floor((player_local_position.z + origin_offset.y) / chunk_size));

	int64_t minimum_chunk_x = player_chunk_x - ring_radius_in_chunks;
	int64_t maximum_chunk_x = player_chunk_x + ring_radius_in_chunks;
	if (active_world->is_corridor) {
		minimum_chunk_x = maximum_chunk_x = 0;
	}
	int64_t minimum_chunk_z = player_chunk_z - ring_radius_in_chunks;
	int64_t maximum_chunk_z = player_chunk_z + ring_radius_in_chunks;

	// Drop chunks that left ring
	size_t chunk_count_before = chunk_list.size();
	chunk_list.erase(std::remove_if(chunk_list.begin(), chunk_list.end(), [&](const std::unique_ptr<WorldChunk> &world_chunk) {
		bool is_outside = world_chunk->chunk_x < minimum_chunk_x || world_chunk->chunk_x > maximum_chunk_x
			|| world_chunk->chunk_z < minimum_chunk_z || world_chunk->chunk_z > maximum_chunk_z;
		if (is_outside) {
			world_chunk->ground_gpu_mesh.release();
		}
		return is_outside;
	}), chunk_list.end());
	bool ring_changed = chunk_list.size() != chunk_count_before;

	// Fill gaps, ring is small so a linear search is fine
	for (int64_t chunk_z = minimum_chunk_z; chunk_z <= maximum_chunk_z; ++chunk_z) {
		for (int64_t chunk_x = minimum_chunk_x; chunk_x <= maximum_chunk_x; ++chunk_x) {
			bool already_loaded = std::any_of(chunk_list.begin(), chunk_list.end(), [&](const std::unique_ptr<WorldChunk> &world_chunk) {
				return world_chunk->chunk_x == chunk_x && world_chunk->chunk_z == chunk_z;
			});
			if (!already_loaded) {
				chunk_list.push_back(generate_chunk(chunk_x, chunk_z));
				ring_changed = true;
			}
		}
	}
	if (ring_changed) {
		instance_lists_dirty = true;
		static_geometry_version++;
	}
}

glm::vec3 WorldStreamer::update(glm::vec3 player_local_position, float delta_seconds)
{
	glm::vec3 origin_shift(0.0f);
	if (active_world && active_world->is_infinite) {
		// Shift origin by whole chunks once player is a chunk away from it
		int64_t shift_chunks_x = static_cast<int64_t>(std::floor(player_local_position.x / chunk_size));
		int64_t shift_chunks_z = static_cast<int64_t>(std::floor(player_local_position.z / chunk_size));
		if (active_world->is_corridor) {
			shift_chunks_x = 0;
		}
		if (shift_chunks_x != 0 || shift_chunks_z != 0) {
			origin_chunk_x += shift_chunks_x;
			origin_chunk_z += shift_chunks_z;
			// On descending stairs everything rises with shift, so local heights stay near zero
			float shift_z = static_cast<float>(-shift_chunks_z) * chunk_size;
			origin_shift = glm::vec3(-shift_chunks_x * chunk_size, active_world->descent_rise_per_metre * shift_z, shift_z);
			player_local_position += origin_shift;
			for (DriftingObject &drifting_object : drifting_objects) {
				drifting_object.local_position += origin_shift;
			}
			instance_lists_dirty = true;
			static_geometry_version++;
		}
	}
	ensure_chunks_around(player_local_position);

	// Rolling objects move downwind and wrap round player
	if (active_world && drifting_prop_index >= 0) {
		glm::vec3 wind_direction = active_world->wind_direction;
		for (DriftingObject &drifting_object : drifting_objects) {
			drifting_object.local_position += wind_direction * drifting_object.speed * delta_seconds;
			drifting_object.roll_angle += drifting_object.speed * delta_seconds / 0.35f;
			drifting_object.bounce_phase += delta_seconds * drifting_object.speed * 1.7f;
			glm::vec3 offset_from_player = drifting_object.local_position - player_local_position;
			offset_from_player.y = 0.0f;
			if (glm::length(offset_from_player) > 45.0f) {
				// Respawn upwind at a random side offset
				glm::vec3 side_direction(-wind_direction.z, 0.0f, wind_direction.x);
				float side_amount = std::fmod(drifting_object.bounce_phase * 13.7f, 60.0f) - 30.0f;
				drifting_object.local_position = player_local_position - wind_direction * 40.0f + side_direction * side_amount;
			}
		}
	}
	return origin_shift;
}

void WorldStreamer::rebuild_instance_lists()
{
	instances_by_prop.clear();
	for (int prop_index : used_prop_indices) {
		instances_by_prop[prop_index];
	}
	if (!active_world) {
		return;
	}
	for (const FixedPlacement &fixed_placement : active_world->fixed_placements) {
		int prop_index = catalogue->index_of(fixed_placement.prop_name);
		if (prop_index >= 0) {
			instances_by_prop[prop_index].push_back({ fixed_placement_local_matrix(fixed_placement),
				glm::vec4(fixed_placement.tint, catalogue->at(prop_index).material.wind_sway) });
		}
	}
	for (const auto &world_chunk : chunk_list) {
		glm::mat4 chunk_translation = glm::translate(glm::mat4(1.0f), chunk_local_offset(*world_chunk));
		world_chunk->ground_gpu_mesh.set_instances({ { chunk_translation, glm::vec4(1.0f, 1.0f, 1.0f, 0.0f) } });
		for (const ChunkPropPlacement &placement : world_chunk->placements) {
			int drawn_prop_index = prop_for_chunk_distance(placement.prop_index, *world_chunk);
			instances_by_prop[drawn_prop_index].push_back({ chunk_translation * placement.chunk_relative_matrix,
				glm::vec4(placement.tint, catalogue->at(drawn_prop_index).material.wind_sway) });
		}
	}
}

void WorldStreamer::upload_instances()
{
	if (!active_world) {
		return;
	}
	if (instance_lists_dirty) {
		rebuild_instance_lists();
		for (auto &prop_and_instances : instances_by_prop) {
			if (prop_and_instances.first != drifting_prop_index) {
				catalogue->at(prop_and_instances.first).gpu_mesh.set_instances(prop_and_instances.second);
			}
		}
		instance_lists_dirty = false;
	}
	// Drifting objects move every frame, so their list is rebuilt every frame
	if (drifting_prop_index >= 0) {
		std::vector<InstanceData> drifting_instances;
		drifting_matrices.clear();
		glm::vec3 roll_axis = glm::normalize(glm::cross(glm::vec3(0.0f, 1.0f, 0.0f), active_world->wind_direction));
		for (const DriftingObject &drifting_object : drifting_objects) {
			float bounce_height = std::fabs(std::sin(drifting_object.bounce_phase)) * 0.35f;
			glm::vec3 object_position = drifting_object.local_position;
			object_position.y = ground_height_at(object_position.x, object_position.z) + 0.32f + bounce_height;
			glm::mat4 object_matrix = glm::translate(glm::mat4(1.0f), object_position);
			object_matrix = glm::rotate(object_matrix, drifting_object.roll_angle, roll_axis);
			drifting_instances.push_back({ object_matrix, glm::vec4(1.0f, 1.0f, 1.0f, 0.0f) });
			drifting_matrices.push_back(object_matrix);
		}
		catalogue->at(drifting_prop_index).gpu_mesh.set_instances(drifting_instances);
	}
}

// Props at least this big, in metres of bounding radius, show in reflections at any distance
const float far_trace_landmark_radius = 4.0f;

void WorldStreamer::append_tracer_triangles(glm::vec3 centre, float radius, uint32_t ground_material_index, std::vector<TracerTriangle> &output_triangles, const std::vector<glm::vec2> &bend_marks) const
{
	if (!active_world) {
		return;
	}
	auto append_mesh_triangles = [&](const MeshData &mesh_data, const glm::mat4 &model_matrix, glm::vec3 instance_tint, uint32_t material_index) {
		for (size_t index_offset = 0; index_offset + 2 < mesh_data.indices.size(); index_offset += 3) {
			const MeshVertex &vertex_a = mesh_data.vertices[mesh_data.indices[index_offset]];
			const MeshVertex &vertex_b = mesh_data.vertices[mesh_data.indices[index_offset + 1]];
			const MeshVertex &vertex_c = mesh_data.vertices[mesh_data.indices[index_offset + 2]];
			glm::vec3 albedo_tint = instance_tint * (vertex_a.colour + vertex_b.colour + vertex_c.colour) * (1.0f / 3.0f);
			glm::vec3 corners[3] = {
				glm::vec3(model_matrix * glm::vec4(vertex_a.position, 1.0f)),
				glm::vec3(model_matrix * glm::vec4(vertex_b.position, 1.0f)),
				glm::vec3(model_matrix * glm::vec4(vertex_c.position, 1.0f)) };
			if (!bend_marks.empty() && catalogue->at(material_index < catalogue->size() ? material_index : 0).material.wind_sway > 0.1f && material_index < catalogue->size()) {
				for (glm::vec3 &corner : corners) corner = flatten_plant_vertex(corner, model_matrix[3].y, bend_marks);
			}
			output_triangles.push_back(make_tracer_triangle(corners[0], corners[1], corners[2],
				vertex_a.texture_coordinate, vertex_b.texture_coordinate, vertex_c.texture_coordinate,
				albedo_tint, material_index));
		}
	};

	for (const FixedPlacement &fixed_placement : active_world->fixed_placements) {
		int prop_index = catalogue->index_of(fixed_placement.prop_name);
		if (prop_index >= 0) {
			append_mesh_triangles(catalogue->at(prop_index).mesh_data, fixed_placement_local_matrix(fixed_placement), fixed_placement.tint, static_cast<uint32_t>(prop_index));
		}
	}
	for (const auto &world_chunk : chunk_list) {
		glm::vec3 chunk_offset = chunk_local_offset(*world_chunk);
		glm::vec3 chunk_centre = chunk_offset + glm::vec3(chunk_size * 0.5f, 0.0f, chunk_size * 0.5f);
		glm::mat4 chunk_translation = glm::translate(glm::mat4(1.0f), chunk_offset);
		glm::vec2 horizontal_gap(chunk_centre.x - centre.x, chunk_centre.z - centre.z);
		// Ground of every loaded chunk goes in, so reflections and bounce light see whole terrain out to fog
		if (!active_world->hide_streamed_ground) append_mesh_triangles(world_chunk->ground_mesh_data, chunk_translation, glm::vec3(1.0f), ground_material_index);
		for (const ChunkPropPlacement &placement : world_chunk->placements) {
			const CatalogueProp &catalogue_prop = catalogue->at(placement.prop_index);
			glm::vec3 placement_position = chunk_offset + placement.chunk_relative_position;
			glm::vec2 placement_gap(placement_position.x - centre.x, placement_position.z - centre.z);
			float scale_bound = glm::length(glm::vec3(placement.chunk_relative_matrix[0]));
			// Landmarks (mesas, pillars, big trees) are traced anywhere in ring, small props only near player
			bool is_landmark = catalogue_prop.bounding_radius * scale_bound > far_trace_landmark_radius;
			if (is_landmark || glm::length(placement_gap) < radius + catalogue_prop.bounding_radius * scale_bound) {
				// Tracer uses cheap stand in beyond ten metres, fog hides difference
				int traced_prop_index = placement.prop_index;
				if (catalogue_prop.distant_variant_index >= 0 && glm::length(placement_gap) > 10.0f) traced_prop_index = catalogue_prop.distant_variant_index;
				append_mesh_triangles(catalogue->at(traced_prop_index).mesh_data, chunk_translation * placement.chunk_relative_matrix, placement.tint, static_cast<uint32_t>(traced_prop_index));
			}
		}
	}
}

void WorldStreamer::append_drifting_tracer_triangles(std::vector<TracerTriangle> &output_triangles) const
{
	if (drifting_prop_index < 0) {
		return;
	}
	const MeshData &mesh_data = catalogue->at(drifting_prop_index).mesh_data;
	for (const glm::mat4 &object_matrix : drifting_matrices) {
		for (size_t index_offset = 0; index_offset + 2 < mesh_data.indices.size(); index_offset += 3) {
			const MeshVertex &vertex_a = mesh_data.vertices[mesh_data.indices[index_offset]];
			const MeshVertex &vertex_b = mesh_data.vertices[mesh_data.indices[index_offset + 1]];
			const MeshVertex &vertex_c = mesh_data.vertices[mesh_data.indices[index_offset + 2]];
			output_triangles.push_back(make_tracer_triangle(
				glm::vec3(object_matrix * glm::vec4(vertex_a.position, 1.0f)),
				glm::vec3(object_matrix * glm::vec4(vertex_b.position, 1.0f)),
				glm::vec3(object_matrix * glm::vec4(vertex_c.position, 1.0f)),
				vertex_a.texture_coordinate, vertex_b.texture_coordinate, vertex_c.texture_coordinate,
				vertex_a.colour, static_cast<uint32_t>(drifting_prop_index)));
		}
	}
}

glm::vec3 WorldStreamer::push_out_of_props(glm::vec3 local_position, float body_radius) const
{
	if (!active_world || !catalogue) {
		return local_position;
	}
	// Corridor cross walls: outside opening, push back to nearer side of wall
	if (active_world->is_corridor && active_world->corridor_portal_half_width > 0.0f) {
		glm::dvec2 origin_offset = absolute_origin();
		double absolute_x = local_position.x + origin_offset.x;
		double absolute_z = local_position.z + origin_offset.y;
		double wall_z = std::round(absolute_z / chunk_size) * chunk_size;
		double wall_reach = 0.3 + body_radius;
		bool outside_opening = std::fabs(absolute_x) > active_world->corridor_portal_half_width - body_radius;
		if (outside_opening && std::fabs(absolute_z - wall_z) < wall_reach) {
			absolute_z = absolute_z < wall_z ? wall_z - wall_reach : wall_z + wall_reach;
			local_position.z = static_cast<float>(absolute_z - origin_offset.y);
		}
	}
	// Room furniture and buildings: push out of each grown rectangle along its shallowest side
	// Rectangles are in absolute ground coordinates, so they stay put when origin moves
	glm::dvec2 rectangle_origin = absolute_origin();
	for (glm::vec4 rectangle : active_world->blocking_rectangles) {
		rectangle -= glm::vec4(rectangle_origin.x, rectangle_origin.y, rectangle_origin.x, rectangle_origin.y);
		float minimum_x = rectangle.x - body_radius, minimum_z = rectangle.y - body_radius;
		float maximum_x = rectangle.z + body_radius, maximum_z = rectangle.w + body_radius;
		if (local_position.x <= minimum_x || local_position.x >= maximum_x || local_position.z <= minimum_z || local_position.z >= maximum_z) continue;
		float push_left = local_position.x - minimum_x, push_right = maximum_x - local_position.x;
		float push_back = local_position.z - minimum_z, push_front = maximum_z - local_position.z;
		float smallest_push = std::min(std::min(push_left, push_right), std::min(push_back, push_front));
		if (smallest_push == push_left) local_position.x = minimum_x;
		else if (smallest_push == push_right) local_position.x = maximum_x;
		else if (smallest_push == push_back) local_position.z = minimum_z;
		else local_position.z = maximum_z;
	}
	for (const auto &world_chunk : chunk_list) {
		glm::vec3 chunk_offset = chunk_local_offset(*world_chunk);
		// Skip chunks too far away to touch player
		glm::vec2 chunk_centre_gap(chunk_offset.x + chunk_size * 0.5f - local_position.x, chunk_offset.z + chunk_size * 0.5f - local_position.z);
		if (glm::length(chunk_centre_gap) > chunk_size) continue;
		for (const ChunkPropPlacement &placement : world_chunk->placements) {
			float base_radius = catalogue->at(placement.prop_index).material.collision_radius;
			if (base_radius <= 0.0f) continue;
			float scale_factor = glm::length(glm::vec3(placement.chunk_relative_matrix[0]));
			float blocking_distance = base_radius * scale_factor + body_radius;
			glm::vec3 prop_position = chunk_offset + placement.chunk_relative_position;
			glm::vec2 away_from_prop(local_position.x - prop_position.x, local_position.z - prop_position.z);
			float current_distance = glm::length(away_from_prop);
			if (current_distance < blocking_distance) {
				glm::vec2 push_direction = current_distance > 1e-4f ? away_from_prop / current_distance : glm::vec2(1.0f, 0.0f);
				local_position.x = prop_position.x + push_direction.x * blocking_distance;
				local_position.z = prop_position.z + push_direction.y * blocking_distance;
			}
		}
	}
	return local_position;
}

bool WorldStreamer::is_near_prop(const std::string &prop_name, glm::vec3 local_position, float radius) const
{
	if (!catalogue) return false;
	int wanted_index = catalogue->index_of(prop_name);
	if (wanted_index < 0) return false;
	for (const auto &world_chunk : chunk_list) {
		glm::vec3 chunk_offset = chunk_local_offset(*world_chunk);
		glm::vec2 chunk_centre_gap(chunk_offset.x + chunk_size * 0.5f - local_position.x, chunk_offset.z + chunk_size * 0.5f - local_position.z);
		if (glm::length(chunk_centre_gap) > chunk_size + radius) continue;
		for (const ChunkPropPlacement &placement : world_chunk->placements) {
			if (placement.prop_index != wanted_index) continue;
			glm::vec3 prop_position = chunk_offset + placement.chunk_relative_position;
			if (glm::length(glm::vec2(local_position.x - prop_position.x, local_position.z - prop_position.z)) < radius) return true;
		}
	}
	return false;
}

int WorldStreamer::prop_for_chunk_distance(int prop_index, const WorldChunk &world_chunk) const
{
	int distant_index = catalogue->at(prop_index).distant_variant_index;
	if (distant_index < 0) return prop_index;
	int64_t chunk_gap = std::max(std::llabs(world_chunk.chunk_x - player_chunk_x), std::llabs(world_chunk.chunk_z - player_chunk_z));
	return chunk_gap >= 2 ? distant_index : prop_index;
}
