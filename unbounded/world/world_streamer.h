#ifndef WORLD_STREAMER_H
#define WORLD_STREAMER_H

#include "world_definitions.h"

#include <raytrace/tracer_scene.h>
#include <render/mesh_buffer.h>

#include <glm/glm.hpp>
#include <cstdint>
#include <map>
#include <memory>
#include <vector>

// Prop placed inside a chunk, matrix is relative to chunk corner
struct ChunkPropPlacement {
	int prop_index;
	glm::mat4 chunk_relative_matrix;
	glm::vec3 tint;
	glm::vec3 chunk_relative_position;
};

struct WorldChunk {
	int64_t chunk_x = 0;
	int64_t chunk_z = 0;
	MeshData ground_mesh_data;
	GpuMesh ground_gpu_mesh;
	std::vector<ChunkPropPlacement> placements;
};

// Object that rolls with wind and respawns upwind when it gets too far away
struct DriftingObject {
	glm::vec3 local_position;
	float roll_angle;
	float speed;
	float bounce_phase;
};

// Streams a ring of chunks around player, all content comes from hash of seed and chunk coordinates
// Keeps a floating origin so local coordinates stay small however far player walks
class WorldStreamer {
public:
	static constexpr float chunk_size = 16.0f;

	void begin_world(const WorldDefinition *world_definition, uint32_t visit_seed, PropCatalogue *prop_catalogue);
	void end_world();

	// Returns offset that caller must add to its own local positions when origin moves
	glm::vec3 update(glm::vec3 player_local_position, float delta_seconds);

	float ground_height_at(float local_x, float local_z) const;
	glm::mat4 fixed_placement_local_matrix(const FixedPlacement &fixed_placement) const;
	glm::vec3 clamp_to_walkable_area(glm::vec3 local_position) const;
	// Pushes a circle of given radius out of solid props, sideways only so player slides round them
	glm::vec3 push_out_of_props(glm::vec3 local_position, float body_radius) const;

	// True when a placed prop of this name stands within radius of a point, sideways distance only
	bool is_near_prop(const std::string &prop_name, glm::vec3 local_position, float radius) const;

	// Sends changed instance lists to GPU, call once per frame before drawing
	void upload_instances();

	const std::vector<std::unique_ptr<WorldChunk>> &loaded_chunks() const { return chunk_list; }
	glm::vec3 chunk_local_offset(const WorldChunk &world_chunk) const;
	const std::vector<int> &props_in_use() const { return used_prop_indices; }

	// Appends triangles near a point for ray tracer
	void append_tracer_triangles(glm::vec3 centre, float radius, uint32_t ground_material_index, std::vector<TracerTriangle> &output_triangles, const std::vector<glm::vec3> &bend_marks = {}) const;

	// Rolling objects for ray tracer, positions from last upload_instances call
	void append_drifting_tracer_triangles(std::vector<TracerTriangle> &output_triangles) const;

	uint64_t geometry_version() const { return static_geometry_version; }
	glm::dvec2 absolute_origin() const;

private:
	void ensure_chunks_around(glm::vec3 player_local_position);
	std::unique_ptr<WorldChunk> generate_chunk(int64_t chunk_x, int64_t chunk_z);
	void place_rule(WorldChunk &world_chunk, const ScatterRule &scatter_rule, size_t rule_index);
	void rebuild_instance_lists();
	double absolute_ground_height(double absolute_x, double absolute_z) const;
	int resolve_prop_index(const ScatterRule &scatter_rule, uint32_t variant_choice) const;
	// Full prop near player, cheaper stand in from two chunks out
	int prop_for_chunk_distance(int prop_index, const WorldChunk &world_chunk) const;

	const WorldDefinition *active_world = nullptr;
	PropCatalogue *catalogue = nullptr;
	uint32_t active_seed = 0;
	bool has_road_strip = false;

	int64_t origin_chunk_x = 0;
	// Absolute chunk player stands in, distant variants are chosen relative to it
	int64_t player_chunk_x = 0;
	int64_t player_chunk_z = 0;
	int64_t origin_chunk_z = 0;
	int ring_radius_in_chunks = 3;

	std::vector<std::unique_ptr<WorldChunk>> chunk_list;
	std::map<int, std::vector<InstanceData>> instances_by_prop;
	std::vector<int> used_prop_indices;
	bool instance_lists_dirty = true;
	uint64_t static_geometry_version = 1;

	std::vector<DriftingObject> drifting_objects;
	std::vector<glm::mat4> drifting_matrices;
	int drifting_prop_index = -1;
};

#endif
