#ifndef TRACER_SCENE_H
#define TRACER_SCENE_H

#include <render/texture_library.h>

#include <glm/glm.hpp>
#include <memory>
#include <vector>
#include <cstdint>

// Triangle stored with precomputed edges for Moller Trumbore intersection
struct TracerTriangle {
	glm::vec3 vertex_a;
	glm::vec3 edge_ab;
	glm::vec3 edge_ac;
	glm::vec3 face_normal;
	glm::vec2 uv_a, uv_b, uv_c;
	glm::vec3 albedo_tint;
	uint32_t material_index;
};

struct TracerMaterial {
	std::shared_ptr<CpuImage> albedo_image;
	float emissive_strength = 0.0f;
	float mirror_reflectivity = 0.0f;
	// Open water: rippled normal and same mix with sky as raster water
	bool is_open_water = false;
	// False lets light through, matching props that skip shadow pass
	bool casts_shadow = true;
	// Above zero: clear glass that bends light by this index, colour tint comes from triangle albedo
	float glass_refractive_index = 0.0f;
};

// Lighting and camera copied from raster frame so both images agree
struct TracerFrameSettings {
	glm::vec3 camera_position;
	glm::mat4 inverse_view_projection;
	glm::vec3 key_light_direction;
	glm::vec3 key_light_colour;
	float key_light_angular_radius = 0.04f;
	glm::vec3 ambient_sky_colour;
	glm::vec3 ambient_ground_colour;
	glm::vec3 sky_zenith_colour;
	glm::vec3 sky_horizon_colour;
	glm::vec3 celestial_direction;
	glm::vec3 celestial_colour;
	float celestial_angular_radius = 0.05f;
	glm::vec3 fog_colour;
	float fog_density = 0.0f;
	float cloud_coverage = 0.0f;
	glm::vec3 cloud_lit_colour = glm::vec3(1.0f);
	glm::vec3 cloud_shadow_colour = glm::vec3(0.7f);
	float time_seconds = 0.0f;
	bool water_horizon_enabled = false;
	glm::vec3 water_albedo = glm::vec3(0.1f);
	float water_reflectivity = 0.0f;
	// Same wake list and offset raster water reads, see sky_common.glsl
	std::vector<glm::vec4> water_wake_sources;
	glm::vec2 water_world_offset = glm::vec2(0.0f);
	// Clear standing water, flat surface at this local height whatever floor does below, off when not enabled
	bool standing_water_enabled = false;
	float standing_water_level = 0.0f;
	glm::vec3 standing_water_absorption = glm::vec3(0.0f);
	glm::vec3 standing_water_scatter_colour = glm::vec3(0.0f);
	glm::vec3 fog_colour_for_water = glm::vec3(0.0f);
	// Trail marks as x, z, yaw, age in local coordinates, drawn on ground hits like trail.frag draws them on screen
	std::vector<glm::vec4> trail_marks;
	int trail_style = 0;
	glm::vec3 trail_colour = glm::vec3(1.0f);
	uint32_t ground_material_index = 0xffffffffU;
	// Weather quads: camera rays pass through them since raster draws weather on top anyway,
	// only reflections pick them up, so falling flakes never smear into streaks as samples pile up
	uint32_t particle_material_index = 0xffffffffU;
	glm::vec3 point_light_position = glm::vec3(0.0f);
	glm::vec3 point_light_colour = glm::vec3(0.0f);
	float point_light_range = 4.0f;
	bool enable_diffuse_interreflection = true;
	bool enable_soft_shadows = true;
	bool enable_mirror_reflection = true;
};

// Everything one traced frame needs, built on main thread and handed over whole
struct TracerSceneSnapshot {
	// Shared so a snapshot each frame costs no copy of world triangles
	std::shared_ptr<const std::vector<TracerTriangle>> static_triangles;
	// Character, doors and rolling objects, rebuilt every traced frame
	std::vector<TracerTriangle> dynamic_triangles;
	std::vector<TracerMaterial> materials;
	TracerFrameSettings frame_settings;
	// Changes whenever static geometry changes so BVH rebuilds only then
	uint64_t static_geometry_version = 0;
};

inline TracerTriangle make_tracer_triangle(glm::vec3 corner_a, glm::vec3 corner_b, glm::vec3 corner_c,
	glm::vec2 uv_a, glm::vec2 uv_b, glm::vec2 uv_c, glm::vec3 albedo_tint, uint32_t material_index)
{
	TracerTriangle new_triangle;
	new_triangle.vertex_a = corner_a;
	new_triangle.edge_ab = corner_b - corner_a;
	new_triangle.edge_ac = corner_c - corner_a;
	glm::vec3 cross_product = glm::cross(new_triangle.edge_ab, new_triangle.edge_ac);
	float cross_length = glm::length(cross_product);
	new_triangle.face_normal = cross_length > 1e-12f ? cross_product / cross_length : glm::vec3(0.0f, 1.0f, 0.0f);
	new_triangle.uv_a = uv_a;
	new_triangle.uv_b = uv_b;
	new_triangle.uv_c = uv_c;
	new_triangle.albedo_tint = albedo_tint;
	new_triangle.material_index = material_index;
	return new_triangle;
}

#endif
