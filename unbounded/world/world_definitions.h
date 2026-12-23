#ifndef WORLD_DEFINITIONS_H
#define WORLD_DEFINITIONS_H

#include <render/mesh_buffer.h>

#include <audio/footstep_sounds.h>
#include <glm/glm.hpp>
#include <map>
#include <string>
#include <vector>

// How a prop looks to both rasteriser and ray tracer
struct PropMaterial {
	std::string texture_name = "plain";
	float emissive_strength = 0.0f;
	float mirror_reflectivity = 0.0f;
	float wind_sway = 0.0f;
	bool casts_shadow = true;
	// Solid core radius at base before instance scale, zero means player walks through
	float collision_radius = 0.0f;
	// Above zero makes prop clear glass with this refractive index, drawn in glass pass and refracted by tracer
	float glass_refractive_index = 0.0f;
};

struct CatalogueProp {
	std::string prop_name;
	MeshData mesh_data;
	GpuMesh gpu_mesh;
	PropMaterial material;
	float bounding_radius = 1.0f;
	// Cheaper stand in used for chunks away from player, minus one when there is none
	int distant_variant_index = -1;
};

// Every mesh any world can place, built once at start
class PropCatalogue {
public:
	void build_all_props();
	int index_of(const std::string &prop_name) const;
	CatalogueProp &at(int prop_index) { return props[prop_index]; }
	const CatalogueProp &at(int prop_index) const { return props[prop_index]; }
	size_t size() const { return props.size(); }
	void release_all();
	void set_distant_variant(const std::string &prop_name, const std::string &distant_prop_name);

private:
	void add_prop(const std::string &prop_name, MeshData mesh_data, PropMaterial material);
	std::vector<CatalogueProp> props;
	std::map<std::string, int> index_by_name;
};

enum class ScatterPlacement {
	random_scatter,
	road_line,
	corridor_segment,
	fence_run,
};

// Rule for filling each chunk with one kind of prop
struct ScatterRule {
	std::string prop_name;
	// Above one, picks between props named <prop_name>_0, <prop_name>_1 and so on
	int variant_count = 1;
	ScatterPlacement placement = ScatterPlacement::random_scatter;
	float count_per_chunk = 4.0f;
	float minimum_scale = 1.0f;
	float maximum_scale = 1.0f;
	glm::vec3 tint_low = glm::vec3(1.0f);
	glm::vec3 tint_high = glm::vec3(1.0f);
	// Keeps a clear strip along x = 0 so path ahead stays open
	float clear_strip_half_width = 0.0f;
	float sink_depth = 0.0f;
	// Lifts prop off ground by a random amount in this range, for things that float
	float minimum_height_offset = 0.0f;
	float maximum_height_offset = 0.0f;
};

struct FixedPlacement {
	std::string prop_name;
	glm::mat4 placement_transform;
	glm::vec3 tint = glm::vec3(1.0f);
};

enum class ParticleStyle { none, rain, snow, petals, dust };
enum class TrailStyle { footprints, deep_footprints, crushed_path, ripples };

struct WorldDefinition {
	std::string world_name;
	uint32_t base_seed = 1;
	bool is_infinite = true;
	bool is_corridor = false;
	float corridor_half_width = 3.0f;
	// Raised walkway on left side of corridor that player cannot step onto
	float corridor_left_ledge_width = 0.0f;
	// Cross wall at start of every chunk with an opening this wide each side of centre, zero means none
	float corridor_portal_half_width = 0.0f;
	// Chunks loaded each side of player, fog should hide edge of this ring
	int chunk_ring_radius = 3;

	// Sky and fog
	glm::vec3 sky_zenith_colour;
	glm::vec3 sky_horizon_colour;
	glm::vec3 fog_colour;
	float fog_density = 0.02f;
	glm::vec3 celestial_direction;
	glm::vec3 celestial_colour;
	float celestial_angular_radius = 0.05f;

	// Painted clouds, zero coverage means clear sky
	float cloud_coverage = 0.0f;
	glm::vec3 cloud_lit_colour = glm::vec3(1.0f);
	glm::vec3 cloud_shadow_colour = glm::vec3(0.7f);
	// Ground is open water: mirrors sky in raster too, and sky below horizon becomes water
	bool ground_is_open_water = false;
	// Clear water standing on floor, height of its surface above ground, 0.3 m is shin deep on 1.4 m character
	float standing_water_depth = 0.0f;
	// Props of every kind stay this far from arrival point, leaves room for a building there
	float arrival_clearing_radius = 0.0f;
	// What her steps sound like in this world
	FootstepSurface footstep_surface = FootstepSurface::sand;
	// Light lost per metre of water in red, green and blue, red goes first so deep water turns teal
	glm::vec3 standing_water_absorption = glm::vec3(1.8f, 0.5f, 0.6f);
	// Colour light picks up inside water, seen where path through it is long
	glm::vec3 standing_water_scatter_colour = glm::vec3(0.2f, 0.55f, 0.5f);
	// Props dither out between these distances, zero switches off, for worlds with no fog to hide ring edge
	float prop_fade_start = 0.0f;
	float prop_fade_end = 0.0f;

	// Light, direction points toward light
	glm::vec3 key_light_direction;
	glm::vec3 key_light_colour;
	glm::vec3 ambient_sky_colour;
	glm::vec3 ambient_ground_colour;
	float exposure = 1.0f;
	// One local light (a lamp), black colour switches it off
	glm::vec3 point_light_position = glm::vec3(0.0f);
	glm::vec3 point_light_colour = glm::vec3(0.0f);
	float point_light_range = 4.0f;

	// Ground
	std::string ground_texture = "plain";
	glm::vec3 ground_tint = glm::vec3(1.0f);
	float ground_uv_per_metre = 0.5f;
	float ground_height_amplitude = 0.0f;
	float ground_feature_size = 30.0f;
	float ground_mirror_reflectivity = 0.0f;
	float ground_level = 0.0f;
	// Above zero: a staircase corridor that falls this many metres per metre walked toward minus z, for ever
	// Height goes up and down with floating origin, so heights stay small however far player descends
	float descent_rise_per_metre = 0.0f;
	// Tread depth of descending stairs, player stands on treads so feet step down
	float descent_tread_depth = 0.4f;
	// Streamed ground is collision only, stairs or other props draw floor
	bool hide_streamed_ground = false;
	// Camera overrides, zero keeps usual distance and pitch
	float camera_orbit_distance = 0.0f;
	float camera_orbit_pitch = 0.0f;

	std::vector<ScatterRule> scatter_rules;
	std::vector<FixedPlacement> fixed_placements;
	// Furniture footprints in a closed room, each as min x, min z, max x, max z
	std::vector<glm::vec4> blocking_rectangles;

	// Moving objects that roll or drift with wind
	std::string drifting_prop_name;
	int drifting_prop_count = 0;
	glm::vec3 wind_direction = glm::vec3(1.0f, 0.0f, 0.0f);

	ParticleStyle particle_style = ParticleStyle::none;
	glm::vec3 particle_colour = glm::vec3(1.0f);
	int particle_count = 0;

	TrailStyle trail_style = TrailStyle::footprints;
	// Multiplier applied to ground under each mark, above one brightens
	glm::vec3 trail_colour = glm::vec3(0.8f);

	float door_spawn_distance = 60.0f;
	// Ray tracer only sees triangles this close to player, beyond it fog takes over
	float tracer_gather_radius = 32.0f;
	glm::vec3 fixed_door_position = glm::vec3(0.0f);
};

// Custom design area: worlds are data, add a new WorldDefinition here to add a world
// Bedroom at dusk for the start, or in the morning for when she comes back to it at the end
WorldDefinition make_house_world(bool morning);
std::vector<WorldDefinition> build_world_sequence();

#endif
