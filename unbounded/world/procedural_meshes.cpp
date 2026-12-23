#include "procedural_meshes.h"

#include <core/hash_noise.h>

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <functional>
#include <vector>

namespace {

const float full_turn_radians = 6.28318530718f;

// Appends one flat triangle, uv from planar projection chosen by dominant normal axis
void add_flat_triangle(MeshData &target_mesh, glm::vec3 corner_a, glm::vec3 corner_b, glm::vec3 corner_c, glm::vec3 face_colour, float uv_per_metre)
{
	glm::vec3 face_normal = glm::cross(corner_b - corner_a, corner_c - corner_a);
	float normal_length = glm::length(face_normal);
	if (normal_length < 1e-8f) {
		return;
	}
	face_normal /= normal_length;
	glm::vec3 absolute_normal = glm::abs(face_normal);
	auto planar_uv = [&](glm::vec3 corner_position) {
		if (absolute_normal.y >= absolute_normal.x && absolute_normal.y >= absolute_normal.z) {
			return glm::vec2(corner_position.x, corner_position.z) * uv_per_metre;
		}
		if (absolute_normal.x >= absolute_normal.z) {
			return glm::vec2(corner_position.z, corner_position.y) * uv_per_metre;
		}
		return glm::vec2(corner_position.x, corner_position.y) * uv_per_metre;
	};
	uint32_t index_base = static_cast<uint32_t>(target_mesh.vertices.size());
	target_mesh.vertices.push_back({ corner_a, face_normal, face_colour, planar_uv(corner_a) });
	target_mesh.vertices.push_back({ corner_b, face_normal, face_colour, planar_uv(corner_b) });
	target_mesh.vertices.push_back({ corner_c, face_normal, face_colour, planar_uv(corner_c) });
	target_mesh.indices.push_back(index_base);
	target_mesh.indices.push_back(index_base + 1);
	target_mesh.indices.push_back(index_base + 2);
}

void add_flat_quad_corners(MeshData &target_mesh, glm::vec3 corner_a, glm::vec3 corner_b, glm::vec3 corner_c, glm::vec3 corner_d, glm::vec3 face_colour, float uv_per_metre)
{
	add_flat_triangle(target_mesh, corner_a, corner_b, corner_c, face_colour, uv_per_metre);
	add_flat_triangle(target_mesh, corner_a, corner_c, corner_d, face_colour, uv_per_metre);
}

// Thin two sided triangle for petals and leaves. Culling is off and shaders flip normal by facing, so one triangle serves both sides
void add_double_sided_triangle(MeshData &target_mesh, glm::vec3 corner_a, glm::vec3 corner_b, glm::vec3 corner_c, glm::vec3 face_colour)
{
	add_flat_triangle(target_mesh, corner_a, corner_b, corner_c, face_colour, 2.0f);
}


// Adds one triangle and turns it round if its winding faces against its vertex normals
void add_outward_triangle(MeshData &target_mesh, uint32_t index_a, uint32_t index_b, uint32_t index_c)
{
	const glm::vec3 position_a = target_mesh.vertices[index_a].position;
	glm::vec3 face_direction = glm::cross(target_mesh.vertices[index_b].position - position_a, target_mesh.vertices[index_c].position - position_a);
	glm::vec3 vertex_direction = target_mesh.vertices[index_a].normal + target_mesh.vertices[index_b].normal + target_mesh.vertices[index_c].normal;
	if (glm::dot(face_direction, vertex_direction) < 0.0f) std::swap(index_b, index_c);
	target_mesh.indices.push_back(index_a);
	target_mesh.indices.push_back(index_b);
	target_mesh.indices.push_back(index_c);
}

// Smooth shaded ellipsoid, a unit sphere stretched by transform so normals stay soft
void add_smooth_ellipsoid(MeshData &target_mesh, const glm::mat4 &ellipsoid_transform, glm::vec3 face_colour, int ring_count = 8, int segment_count = 14)
{
	glm::mat3 normal_matrix = glm::transpose(glm::inverse(glm::mat3(ellipsoid_transform)));
	uint32_t index_base = static_cast<uint32_t>(target_mesh.vertices.size());
	const int column_count = segment_count + 1;
	for (int ring_index = 0; ring_index <= ring_count; ++ring_index) {
		float polar_angle = full_turn_radians * 0.5f * ring_index / ring_count;
		for (int segment_index = 0; segment_index <= segment_count; ++segment_index) {
			float azimuth_angle = full_turn_radians * segment_index / segment_count;
			glm::vec3 unit_point(std::sin(polar_angle) * std::cos(azimuth_angle), std::cos(polar_angle), std::sin(polar_angle) * std::sin(azimuth_angle));
			glm::vec3 world_point = glm::vec3(ellipsoid_transform * glm::vec4(unit_point, 1.0f));
			glm::vec3 world_normal = glm::normalize(normal_matrix * unit_point);
			target_mesh.vertices.push_back({ world_point, world_normal, face_colour, glm::vec2(world_point.x + world_point.z, world_point.y) });
		}
	}
	for (int ring_index = 0; ring_index < ring_count; ++ring_index) {
		for (int segment_index = 0; segment_index < segment_count; ++segment_index) {
			uint32_t upper_left = index_base + ring_index * column_count + segment_index;
			uint32_t lower_left = upper_left + column_count;
			add_outward_triangle(target_mesh, upper_left, lower_left, upper_left + 1);
			add_outward_triangle(target_mesh, upper_left + 1, lower_left, lower_left + 1);
		}
	}
}

// Ellipsoid whose long axis runs from start to end, width_hint says which way the wide side faces
glm::mat4 along_line_transform(glm::vec3 start_point, glm::vec3 end_point, glm::vec3 width_hint, float half_width, float half_thickness)
{
	glm::vec3 long_axis = end_point - start_point;
	float half_length = glm::length(long_axis) * 0.5f;
	long_axis = glm::normalize(long_axis);
	glm::vec3 width_axis = glm::normalize(width_hint - long_axis * glm::dot(width_hint, long_axis));
	glm::vec3 thickness_axis = glm::cross(width_axis, long_axis);
	glm::mat4 line_transform(1.0f);
	line_transform[0] = glm::vec4(width_axis * half_width, 0.0f);
	line_transform[1] = glm::vec4(long_axis * half_length, 0.0f);
	line_transform[2] = glm::vec4(thickness_axis * half_thickness, 0.0f);
	line_transform[3] = glm::vec4((start_point + end_point) * 0.5f, 1.0f);
	return line_transform;
}

// Axis aligned ellipsoid at a centre, used for round parts that need no tilt
glm::mat4 ellipsoid_at(glm::vec3 centre, glm::vec3 radii)
{
	return glm::scale(glm::translate(glm::mat4(1.0f), centre), radii);
}

// Box with rounded edges and corners and smooth normals, for soft bedding and furniture
void add_rounded_box(MeshData &target_mesh, glm::vec3 centre, glm::vec3 half_extents, float corner_radius, glm::vec3 face_colour)
{
	corner_radius = std::min(corner_radius, std::min(half_extents.x, std::min(half_extents.y, half_extents.z)));
	glm::vec3 inner_extents = half_extents - glm::vec3(corner_radius);
	// Samples crowd toward each edge so the rounded strip gets four steps over a quarter turn
	auto axis_samples = [&](int axis_index) {
		float half_size = half_extents[axis_index];
		float inner_size = inner_extents[axis_index];
		return std::vector<float>{ -half_size, -half_size + 0.5f * corner_radius, -inner_size, inner_size, inner_size + 0.5f * corner_radius, half_size };
	};
	for (int face_axis = 0; face_axis < 3; ++face_axis) {
		for (float face_sign : { -1.0f, 1.0f }) {
			int first_axis = (face_axis + 1) % 3;
			int second_axis = (face_axis + 2) % 3;
			std::vector<float> first_samples = axis_samples(first_axis);
			std::vector<float> second_samples = axis_samples(second_axis);
			uint32_t index_base = static_cast<uint32_t>(target_mesh.vertices.size());
			const int sample_count = static_cast<int>(first_samples.size());
			for (float first_value : first_samples) {
				for (float second_value : second_samples) {
					glm::vec3 box_point(0.0f);
					box_point[face_axis] = face_sign * half_extents[face_axis];
					box_point[first_axis] = first_value;
					box_point[second_axis] = second_value;
					glm::vec3 inner_point = glm::clamp(box_point, -inner_extents, inner_extents);
					glm::vec3 offset = box_point - inner_point;
					glm::vec3 surface_normal = glm::length(offset) > 1e-6f ? glm::normalize(offset) : glm::vec3(0.0f);
					glm::vec3 surface_point = centre + inner_point + surface_normal * corner_radius;
					target_mesh.vertices.push_back({ surface_point, surface_normal, face_colour, glm::vec2(surface_point.x + surface_point.z, surface_point.y) });
				}
			}
			for (int first_index = 0; first_index + 1 < sample_count; ++first_index) {
				for (int second_index = 0; second_index + 1 < sample_count; ++second_index) {
					uint32_t corner_a = index_base + first_index * sample_count + second_index;
					uint32_t corner_b = corner_a + sample_count;
					add_outward_triangle(target_mesh, corner_a, corner_b, corner_a + 1);
					add_outward_triangle(target_mesh, corner_a + 1, corner_b, corner_b + 1);
				}
			}
		}
	}
}
}

namespace mesh_builder {

void add_transformed_box(MeshData &target_mesh, const glm::mat4 &box_transform, glm::vec3 face_colour, float uv_per_metre)
{
	glm::vec3 cube_corners[8];
	for (int corner_index = 0; corner_index < 8; ++corner_index) {
		glm::vec3 unit_corner((corner_index & 1) ? 1.0f : -1.0f, (corner_index & 2) ? 1.0f : -1.0f, (corner_index & 4) ? 1.0f : -1.0f);
		cube_corners[corner_index] = glm::vec3(box_transform * glm::vec4(unit_corner, 1.0f));
	}
	// Corner order per face gives outward counter clockwise winding
	const int face_corner_indices[6][4] = {
		{ 1, 3, 7, 5 }, { 0, 4, 6, 2 },
		{ 2, 6, 7, 3 }, { 0, 1, 5, 4 },
		{ 4, 5, 7, 6 }, { 0, 2, 3, 1 },
	};
	for (const auto &face_corners : face_corner_indices) {
		add_flat_quad_corners(target_mesh, cube_corners[face_corners[0]], cube_corners[face_corners[1]],
			cube_corners[face_corners[2]], cube_corners[face_corners[3]], face_colour, uv_per_metre);
	}
}

void add_box(MeshData &target_mesh, glm::vec3 centre, glm::vec3 half_extents, glm::vec3 face_colour, float uv_per_metre)
{
	glm::mat4 box_transform = glm::scale(glm::translate(glm::mat4(1.0f), centre), half_extents);
	add_transformed_box(target_mesh, box_transform, face_colour, uv_per_metre);
}

void add_prism(MeshData &target_mesh, glm::vec3 base_centre, int side_count, float bottom_radius, float top_radius,
	float prism_height, glm::vec3 face_colour, float uv_per_metre, float twist_radians)
{
	glm::vec3 top_centre = base_centre + glm::vec3(0.0f, prism_height, 0.0f);
	for (int side_index = 0; side_index < side_count; ++side_index) {
		float angle_start = full_turn_radians * side_index / side_count;
		float angle_end = full_turn_radians * (side_index + 1) / side_count;
		glm::vec3 bottom_start = base_centre + bottom_radius * glm::vec3(std::cos(angle_start), 0.0f, std::sin(angle_start));
		glm::vec3 bottom_end = base_centre + bottom_radius * glm::vec3(std::cos(angle_end), 0.0f, std::sin(angle_end));
		glm::vec3 top_start = top_centre + top_radius * glm::vec3(std::cos(angle_start + twist_radians), 0.0f, std::sin(angle_start + twist_radians));
		glm::vec3 top_end = top_centre + top_radius * glm::vec3(std::cos(angle_end + twist_radians), 0.0f, std::sin(angle_end + twist_radians));
		if (top_radius > 0.0f) {
			add_flat_quad_corners(target_mesh, bottom_start, top_start, top_end, bottom_end, face_colour, uv_per_metre);
			add_flat_triangle(target_mesh, top_centre, top_end, top_start, face_colour, uv_per_metre);
		} else {
			add_flat_triangle(target_mesh, bottom_start, top_centre, bottom_end, face_colour, uv_per_metre);
		}
		add_flat_triangle(target_mesh, base_centre, bottom_start, bottom_end, face_colour, uv_per_metre);
	}
}

void add_flat_quad(MeshData &target_mesh, glm::vec3 centre, glm::vec2 half_size, glm::vec3 face_colour, float uv_per_metre)
{
	glm::vec3 corner_a = centre + glm::vec3(-half_size.x, 0.0f, half_size.y);
	glm::vec3 corner_b = centre + glm::vec3(half_size.x, 0.0f, half_size.y);
	glm::vec3 corner_c = centre + glm::vec3(half_size.x, 0.0f, -half_size.y);
	glm::vec3 corner_d = centre + glm::vec3(-half_size.x, 0.0f, -half_size.y);
	add_flat_quad_corners(target_mesh, corner_a, corner_b, corner_c, corner_d, face_colour, uv_per_metre);
}

void add_rock(MeshData &target_mesh, glm::vec3 centre, glm::vec3 radii, glm::vec3 face_colour, uint32_t shape_seed)
{
	SeededRandom shape_random(shape_seed);
	const int ring_count = 8;
	glm::vec3 lower_ring[ring_count];
	glm::vec3 upper_ring[ring_count];
	// Two jittered rings give a chipped stone with a flat top face
	for (int ring_index = 0; ring_index < ring_count; ++ring_index) {
		float ring_angle = full_turn_radians * ring_index / ring_count + shape_random.next_range(-0.18f, 0.18f);
		float lower_jitter = shape_random.next_range(0.85f, 1.12f);
		float upper_jitter = shape_random.next_range(0.55f, 0.8f);
		lower_ring[ring_index] = centre + glm::vec3(std::cos(ring_angle) * radii.x * lower_jitter, radii.y * shape_random.next_range(0.15f, 0.35f), std::sin(ring_angle) * radii.z * lower_jitter);
		upper_ring[ring_index] = centre + glm::vec3(std::cos(ring_angle + 0.2f) * radii.x * upper_jitter, radii.y * shape_random.next_range(0.7f, 0.85f), std::sin(ring_angle + 0.2f) * radii.z * upper_jitter);
	}
	glm::vec3 top_point = centre + glm::vec3(shape_random.next_range(-0.15f, 0.15f) * radii.x, radii.y, shape_random.next_range(-0.15f, 0.15f) * radii.z);
	glm::vec3 bottom_point = centre + glm::vec3(0.0f, -radii.y * 0.3f, 0.0f);
	for (int ring_index = 0; ring_index < ring_count; ++ring_index) {
		int next_index = (ring_index + 1) % ring_count;
		add_flat_quad_corners(target_mesh, lower_ring[ring_index], upper_ring[ring_index], upper_ring[next_index], lower_ring[next_index], face_colour, 1.0f);
		add_flat_triangle(target_mesh, top_point, upper_ring[next_index], upper_ring[ring_index], face_colour * 1.04f, 1.0f);
		add_flat_triangle(target_mesh, bottom_point, lower_ring[ring_index], lower_ring[next_index], face_colour, 1.0f);
	}
}

void add_oriented_prism(MeshData &target_mesh, glm::vec3 start_point, glm::vec3 end_point, int side_count, float start_radius, float end_radius, glm::vec3 face_colour, float uv_per_metre)
{
	glm::vec3 axis = end_point - start_point;
	float axis_length = glm::length(axis);
	if (axis_length < 1e-5f) return;
	axis /= axis_length;
	glm::vec3 helper_axis = std::fabs(axis.y) < 0.95f ? glm::vec3(0.0f, 1.0f, 0.0f) : glm::vec3(1.0f, 0.0f, 0.0f);
	glm::vec3 side_axis = glm::normalize(glm::cross(helper_axis, axis));
	glm::vec3 other_axis = glm::cross(axis, side_axis);
	for (int side_index = 0; side_index < side_count; ++side_index) {
		float angle_start = full_turn_radians * side_index / side_count;
		float angle_end = full_turn_radians * (side_index + 1) / side_count;
		glm::vec3 offset_start = side_axis * std::cos(angle_start) + other_axis * std::sin(angle_start);
		glm::vec3 offset_end = side_axis * std::cos(angle_end) + other_axis * std::sin(angle_end);
		glm::vec3 start_a = start_point + offset_start * start_radius;
		glm::vec3 start_b = start_point + offset_end * start_radius;
		glm::vec3 end_a = end_point + offset_start * end_radius;
		glm::vec3 end_b = end_point + offset_end * end_radius;
		if (end_radius > 0.0f) {
			add_flat_quad_corners(target_mesh, start_a, start_b, end_b, end_a, face_colour, uv_per_metre);
			add_flat_triangle(target_mesh, end_point, end_a, end_b, face_colour, uv_per_metre);
		} else {
			add_flat_triangle(target_mesh, start_a, start_b, end_point, face_colour, uv_per_metre);
		}
		add_flat_triangle(target_mesh, start_point, start_b, start_a, face_colour, uv_per_metre);
	}
}

}

namespace prop_meshes {

using namespace mesh_builder;

MeshData build_mesa_pillar(uint32_t shape_seed)
{
	MeshData pillar_mesh;
	SeededRandom shape_random(shape_seed);
	glm::vec3 rock_colour(1.0f, 0.95f, 0.92f);
	// Stacked seven sided sections with a small ledge at each joint, like wind cut sandstone
	float current_height = 0.0f;
	float current_radius = shape_random.next_range(1.6f, 2.4f);
	int section_count = 3 + static_cast<int>(shape_random.next_unit_float() * 3.0f);
	for (int section_index = 0; section_index < section_count; ++section_index) {
		float section_height = shape_random.next_range(2.5f, 5.0f);
		float next_radius = current_radius * shape_random.next_range(0.78f, 1.0f);
		float twist = shape_random.next_range(-0.25f, 0.25f);
		glm::vec3 section_base(shape_random.next_range(-0.15f, 0.15f), current_height, shape_random.next_range(-0.15f, 0.15f));
		add_prism(pillar_mesh, section_base, 7, current_radius, next_radius, section_height, rock_colour, 0.25f, twist);
		// Ledge lip juts out a little where layers meet
		add_prism(pillar_mesh, section_base + glm::vec3(0.0f, section_height - 0.18f, 0.0f), 7, next_radius * 1.08f, next_radius * 1.08f, 0.18f, rock_colour * 0.9f, 0.25f, twist);
		current_height += section_height;
		current_radius = next_radius;
	}
	// Flat cap and rubble skirt
	add_prism(pillar_mesh, glm::vec3(0.0f, current_height, 0.0f), 7, current_radius * 0.95f, current_radius * 0.7f, 0.35f, rock_colour * 1.05f, 0.25f);
	add_prism(pillar_mesh, glm::vec3(0.0f, -0.2f, 0.0f), 9, current_radius * 2.2f + 1.0f, 1.3f, 1.4f, rock_colour * 0.92f, 0.25f);
	for (int rubble_index = 0; rubble_index < 5; ++rubble_index) {
		float rubble_angle = shape_random.next_range(0.0f, full_turn_radians);
		float rubble_distance = shape_random.next_range(2.0f, 3.5f);
		add_rock(pillar_mesh, glm::vec3(std::cos(rubble_angle) * rubble_distance, 0.0f, std::sin(rubble_angle) * rubble_distance),
			glm::vec3(shape_random.next_range(0.3f, 0.6f)), rock_colour * 0.95f, shape_seed + rubble_index * 13U);
	}
	return pillar_mesh;
}

MeshData build_desert_rock()
{
	MeshData rock_mesh;
	add_rock(rock_mesh, glm::vec3(0.0f, 0.2f, 0.0f), glm::vec3(0.9f, 0.7f, 0.7f), glm::vec3(1.0f, 0.92f, 0.88f), 4242U);
	add_rock(rock_mesh, glm::vec3(0.75f, 0.05f, 0.35f), glm::vec3(0.3f, 0.25f, 0.28f), glm::vec3(0.95f, 0.88f, 0.84f), 4243U);
	return rock_mesh;
}

MeshData build_scrub_bush()
{
	MeshData bush_mesh;
	glm::vec3 scrub_colour(0.6f, 0.58f, 0.38f);
	SeededRandom shape_random(777U);
	// Blades bend in two segments, so they curve like dry grass
	for (int blade_index = 0; blade_index < 14; ++blade_index) {
		float blade_angle = full_turn_radians * blade_index / 14.0f + shape_random.next_range(-0.2f, 0.2f);
		glm::vec3 lean_direction(std::cos(blade_angle), 0.0f, std::sin(blade_angle));
		glm::vec3 side_offset = glm::vec3(-lean_direction.z, 0.0f, lean_direction.x);
		float blade_height = shape_random.next_range(0.35f, 0.6f);
		float blade_reach = shape_random.next_range(0.2f, 0.45f);
		glm::vec3 base_point = lean_direction * 0.06f;
		glm::vec3 bend_point = base_point + lean_direction * blade_reach * 0.35f + glm::vec3(0.0f, blade_height * 0.6f, 0.0f);
		glm::vec3 tip_point = base_point + lean_direction * blade_reach + glm::vec3(0.0f, blade_height, 0.0f);
		glm::vec3 blade_colour = scrub_colour * shape_random.next_range(0.85f, 1.1f);
		add_double_sided_triangle(bush_mesh, base_point - side_offset * 0.045f, base_point + side_offset * 0.045f, bend_point + side_offset * 0.025f, blade_colour);
		add_double_sided_triangle(bush_mesh, base_point - side_offset * 0.045f, bend_point + side_offset * 0.025f, bend_point - side_offset * 0.025f, blade_colour);
		add_double_sided_triangle(bush_mesh, bend_point - side_offset * 0.025f, bend_point + side_offset * 0.025f, tip_point, blade_colour * 1.1f);
	}
	return bush_mesh;
}

MeshData build_tumbleweed()
{
	MeshData tumbleweed_mesh;
	SeededRandom shape_random(99U);
	glm::vec3 twig_colour(0.72f, 0.6f, 0.4f);
	// Ball of thin twigs, reads as a tangle even at low resolution
	for (int twig_index = 0; twig_index < 22; ++twig_index) {
		glm::vec3 twig_direction = glm::normalize(glm::vec3(shape_random.next_range(-1.0f, 1.0f), shape_random.next_range(-1.0f, 1.0f), shape_random.next_range(-1.0f, 1.0f)));
		glm::vec3 twig_bend = glm::normalize(glm::cross(twig_direction, glm::vec3(0.3f, 1.0f, 0.2f)));
		glm::vec3 twig_start = -twig_direction * 0.3f + twig_bend * 0.1f;
		glm::vec3 twig_end = twig_direction * 0.34f + twig_bend * 0.12f;
		add_oriented_prism(tumbleweed_mesh, twig_start, twig_end, 3, 0.018f, 0.01f, twig_colour * shape_random.next_range(0.85f, 1.1f), 1.0f);
	}
	add_rock(tumbleweed_mesh, glm::vec3(0.0f, -0.12f, 0.0f), glm::vec3(0.14f), twig_colour * 0.8f, 101U);
	return tumbleweed_mesh;
}

MeshData build_road_segment(float segment_length)
{
	MeshData road_mesh;
	add_flat_quad(road_mesh, glm::vec3(0.0f, 0.03f, -segment_length * 0.5f), glm::vec2(1.6f, segment_length * 0.5f), glm::vec3(0.58f, 0.57f, 0.62f), 0.5f);
	// Raised kerb strips and worn edge lines
	add_box(road_mesh, glm::vec3(-1.68f, 0.04f, -segment_length * 0.5f), glm::vec3(0.08f, 0.05f, segment_length * 0.5f), glm::vec3(0.7f, 0.66f, 0.64f), 1.0f);
	add_box(road_mesh, glm::vec3(1.68f, 0.04f, -segment_length * 0.5f), glm::vec3(0.08f, 0.05f, segment_length * 0.5f), glm::vec3(0.7f, 0.66f, 0.64f), 1.0f);
	add_flat_quad(road_mesh, glm::vec3(-1.4f, 0.035f, -segment_length * 0.5f), glm::vec2(0.05f, segment_length * 0.5f), glm::vec3(0.82f, 0.8f, 0.76f), 0.5f);
	add_flat_quad(road_mesh, glm::vec3(1.4f, 0.035f, -segment_length * 0.5f), glm::vec2(0.05f, segment_length * 0.5f), glm::vec3(0.82f, 0.8f, 0.76f), 0.5f);
	for (float dash_start = 0.5f; dash_start < segment_length; dash_start += 4.0f) {
		add_flat_quad(road_mesh, glm::vec3(0.0f, 0.04f, -dash_start - 0.8f), glm::vec2(0.07f, 0.8f), glm::vec3(0.92f, 0.86f, 0.72f), 0.5f);
	}
	// A few dark cracks across surface
	SeededRandom crack_random(808U);
	for (int crack_index = 0; crack_index < 3; ++crack_index) {
		float crack_z = -crack_random.next_range(1.0f, segment_length - 1.0f);
		float crack_x = crack_random.next_range(-1.2f, 1.2f);
		glm::vec3 crack_start(crack_x - 0.3f, 0.037f, crack_z);
		glm::vec3 crack_middle(crack_x, 0.037f, crack_z + crack_random.next_range(-0.15f, 0.15f));
		glm::vec3 crack_end(crack_x + 0.35f, 0.037f, crack_z + crack_random.next_range(-0.2f, 0.2f));
		add_double_sided_triangle(road_mesh, crack_start, crack_middle + glm::vec3(0.0f, 0.0f, 0.02f), crack_middle, glm::vec3(0.38f, 0.37f, 0.42f));
		add_double_sided_triangle(road_mesh, crack_middle, crack_middle + glm::vec3(0.0f, 0.0f, 0.02f), crack_end, glm::vec3(0.38f, 0.37f, 0.42f));
	}
	return road_mesh;
}

MeshData build_bare_tree(uint32_t shape_seed, int tree_style)
{
	MeshData tree_mesh;
	SeededRandom shape_random(shape_seed);
	glm::vec3 bark_colour(1.0f);

	// Style sets proportions: 0 tall crown, 1 very tall and thin, 2 leaning, 3 forked, 4 broken snag, 5 young sapling
	float trunk_height = shape_random.next_range(9.0f, 12.0f);
	float base_radius = 0.26f;
	int limb_count = 5;
	int branch_depth = 3;
	float crown_start = 0.55f;
	glm::vec3 lean_offset(0.0f);
	switch (tree_style) {
	case 1: trunk_height = shape_random.next_range(12.0f, 15.0f); base_radius = 0.22f; limb_count = 4; crown_start = 0.7f; break;
	case 2: lean_offset = glm::vec3(shape_random.next_range(0.9f, 1.5f), 0.0f, shape_random.next_range(-0.4f, 0.4f)); break;
	case 3: trunk_height = shape_random.next_range(8.0f, 10.0f); base_radius = 0.32f; limb_count = 2; crown_start = 0.4f; break;
	case 4: trunk_height = shape_random.next_range(3.5f, 5.0f); base_radius = 0.3f; limb_count = 2; branch_depth = 1; crown_start = 0.6f; break;
	case 5: trunk_height = shape_random.next_range(3.0f, 4.5f); base_radius = 0.09f; limb_count = 4; branch_depth = 2; crown_start = 0.35f; break;
	default: break;
	}

	// Trunk in four tapered segments that wander a little, five sided for a blocky low poly read
	std::vector<glm::vec3> trunk_points = { glm::vec3(0.0f) };
	std::vector<float> trunk_radii = { base_radius };
	glm::vec3 segment_start(0.0f);
	float segment_radius = base_radius;
	const int trunk_segment_count = 4;
	for (int segment_index = 0; segment_index < trunk_segment_count; ++segment_index) {
		float rise_fraction = (segment_index + 1) / static_cast<float>(trunk_segment_count);
		glm::vec3 segment_end = glm::vec3(shape_random.next_range(-0.2f, 0.2f), trunk_height * rise_fraction, shape_random.next_range(-0.2f, 0.2f)) + lean_offset * rise_fraction * rise_fraction;
		float end_radius = segment_radius * 0.78f;
		add_oriented_prism(tree_mesh, segment_start, segment_end, 5, segment_radius, end_radius, bark_colour, 1.0f);
		trunk_points.push_back(segment_end);
		trunk_radii.push_back(end_radius);
		segment_start = segment_end;
		segment_radius = end_radius;
	}
	add_prism(tree_mesh, glm::vec3(0.0f, -0.05f, 0.0f), 5, base_radius * 1.8f, base_radius, 0.4f, bark_colour * 0.9f, 1.0f);

	// Recursive branch: square section, splits into thinner children that turn upward and spread
	std::function<void(glm::vec3, glm::vec3, float, float, int)> grow_branch;
	grow_branch = [&](glm::vec3 branch_start, glm::vec3 branch_direction, float branch_length, float branch_radius, int remaining_depth) {
		glm::vec3 branch_end = branch_start + branch_direction * branch_length;
		if (remaining_depth == 0) {
			add_oriented_prism(tree_mesh, branch_start, branch_end, 3, branch_radius, 0.0f, bark_colour * 0.88f, 1.0f);
			return;
		}
		add_oriented_prism(tree_mesh, branch_start, branch_end, 4, branch_radius, branch_radius * 0.7f, bark_colour * 0.92f, 1.0f);
		int child_count = 2 + (shape_random.next_unit_float() > 0.55f ? 1 : 0);
		glm::vec3 side_axis = glm::normalize(glm::cross(branch_direction, glm::vec3(0.31f, 0.2f, 0.93f)));
		for (int child_index = 0; child_index < child_count; ++child_index) {
			float split_point = child_index == 0 ? 1.0f : shape_random.next_range(0.45f, 0.85f);
			float spread_angle = shape_random.next_range(0.35f, 0.75f) * (child_index % 2 == 0 ? 1.0f : -1.0f);
			float twist_angle = shape_random.next_range(0.0f, 6.2831853f);
			glm::vec3 twisted_side = side_axis * std::cos(twist_angle) + glm::cross(branch_direction, side_axis) * std::sin(twist_angle);
			glm::vec3 child_direction = glm::normalize(branch_direction * std::cos(spread_angle) + twisted_side * std::sin(spread_angle) + glm::vec3(0.0f, 0.25f, 0.0f));
			grow_branch(glm::mix(branch_start, branch_end, split_point), child_direction, branch_length * shape_random.next_range(0.55f, 0.75f), branch_radius * 0.6f, remaining_depth - 1);
		}
	};

	// Limbs leave upper trunk and climb outward, giving a fine high crown over a bare trunk
	for (int limb_index = 0; limb_index < limb_count; ++limb_index) {
		float height_fraction = crown_start + (1.0f - crown_start) * (limb_index + shape_random.next_range(0.0f, 0.8f)) / limb_count;
		float segment_position = height_fraction * trunk_segment_count;
		int segment_index = std::min(trunk_segment_count - 1, static_cast<int>(segment_position));
		glm::vec3 limb_start = glm::mix(trunk_points[segment_index], trunk_points[segment_index + 1], segment_position - segment_index);
		float limb_angle = full_turn_radians * limb_index / limb_count + shape_random.next_range(-0.4f, 0.4f);
		if (tree_style == 2) limb_angle = shape_random.next_range(-0.8f, 0.8f);
		glm::vec3 limb_direction = glm::normalize(glm::vec3(std::cos(limb_angle), shape_random.next_range(0.9f, 1.6f), std::sin(limb_angle)));
		float limb_length = trunk_height * shape_random.next_range(0.22f, 0.32f) * (tree_style == 3 ? 1.5f : 1.0f);
		float limb_radius = std::max(0.03f, trunk_radii[segment_index] * 0.5f);
		grow_branch(limb_start, limb_direction, limb_length, limb_radius, branch_depth);
	}
	// Leader continues trunk upward into crown
	if (tree_style != 4) {
		grow_branch(trunk_points.back(), glm::normalize(glm::vec3(shape_random.next_range(-0.2f, 0.2f), 1.0f, shape_random.next_range(-0.2f, 0.2f))),
			trunk_height * 0.22f, segment_radius, std::max(1, branch_depth - 1));
	} else {
		// Snag ends in jagged spikes where top broke off
		for (int spike_index = 0; spike_index < 3; ++spike_index) {
			float spike_angle = full_turn_radians * spike_index / 3.0f + shape_random.next_range(-0.3f, 0.3f);
			glm::vec3 spike_base = trunk_points.back() + glm::vec3(std::cos(spike_angle), 0.0f, std::sin(spike_angle)) * segment_radius * 0.5f;
			add_oriented_prism(tree_mesh, spike_base, spike_base + glm::vec3(std::cos(spike_angle) * 0.1f, shape_random.next_range(0.3f, 0.7f), std::sin(spike_angle) * 0.1f), 4, segment_radius * 0.45f, 0.0f, bark_colour * 0.85f, 1.0f);
		}
	}
	// A couple of short dead stubs low on trunk
	for (int stub_index = 0; stub_index < 2; ++stub_index) {
		float stub_height = trunk_height * shape_random.next_range(0.2f, 0.45f);
		float stub_angle = shape_random.next_range(0.0f, full_turn_radians);
		glm::vec3 stub_start(lean_offset.x * 0.1f, stub_height, lean_offset.z * 0.1f);
		add_oriented_prism(tree_mesh, stub_start, stub_start + glm::vec3(std::cos(stub_angle) * 0.5f, 0.2f, std::sin(stub_angle) * 0.5f), 4, 0.05f, 0.015f, bark_colour * 0.9f, 1.0f);
	}
	return tree_mesh;
}

MeshData build_snowy_pine(uint32_t shape_seed)
{
	MeshData pine_mesh;
	SeededRandom shape_random(shape_seed);
	glm::vec3 needle_colour(0.16f, 0.24f, 0.24f);
	glm::vec3 snow_colour(0.86f, 0.9f, 0.98f);
	float tree_height = shape_random.next_range(5.0f, 7.5f);
	add_prism(pine_mesh, glm::vec3(0.0f), 6, 0.16f, 0.1f, tree_height * 0.3f, glm::vec3(0.22f, 0.18f, 0.17f), 1.0f);
	// Stacked cones, each with a thin snow cap sitting on its upper slope
	int layer_count = 5;
	for (int layer_index = 0; layer_index < layer_count; ++layer_index) {
		float layer_fraction = static_cast<float>(layer_index) / layer_count;
		float layer_base = tree_height * (0.18f + 0.66f * layer_fraction);
		float layer_radius = (1.5f - 1.1f * layer_fraction) * shape_random.next_range(0.9f, 1.1f);
		float layer_height = tree_height * 0.3f;
		float layer_twist = shape_random.next_range(0.0f, 1.0f);
		add_prism(pine_mesh, glm::vec3(0.0f, layer_base, 0.0f), 8, layer_radius, 0.0f, layer_height, needle_colour * shape_random.next_range(0.9f, 1.1f), 1.0f, layer_twist);
		add_prism(pine_mesh, glm::vec3(0.0f, layer_base + layer_height * 0.45f, 0.0f), 8, layer_radius * 0.58f, 0.0f, layer_height * 0.56f, snow_colour, 1.0f, layer_twist);
	}
	return pine_mesh;
}

MeshData build_tree_stump()
{
	MeshData stump_mesh;
	add_prism(stump_mesh, glm::vec3(0.0f), 8, 0.36f, 0.3f, 0.45f, glm::vec3(0.3f, 0.26f, 0.26f), 1.0f);
	add_prism(stump_mesh, glm::vec3(0.0f, 0.45f, 0.0f), 8, 0.28f, 0.28f, 0.02f, glm::vec3(0.62f, 0.5f, 0.4f), 1.0f);
	add_prism(stump_mesh, glm::vec3(0.0f, 0.47f, 0.0f), 8, 0.24f, 0.05f, 0.08f, glm::vec3(0.86f, 0.9f, 0.98f), 1.0f);
	// Roots spread out across ground
	for (int root_index = 0; root_index < 4; ++root_index) {
		float root_angle = full_turn_radians * root_index / 4.0f + 0.4f;
		glm::vec3 root_direction(std::cos(root_angle), 0.0f, std::sin(root_angle));
		add_oriented_prism(stump_mesh, root_direction * 0.2f + glm::vec3(0.0f, 0.12f, 0.0f), root_direction * 0.65f, 5, 0.09f, 0.03f, glm::vec3(0.28f, 0.24f, 0.24f), 1.0f);
	}
	return stump_mesh;
}

MeshData build_saguaro_cactus(uint32_t shape_seed)
{
	MeshData cactus_mesh;
	SeededRandom shape_random(shape_seed);
	glm::vec3 cactus_colour(0.42f, 0.56f, 0.4f);
	glm::vec3 rib_shade = cactus_colour * 0.86f;
	float trunk_height = shape_random.next_range(2.6f, 4.2f);
	float trunk_radius = 0.24f;
	// Eight sided trunk, flat shading of faces reads as ribs, plus thin dark rib strips
	add_prism(cactus_mesh, glm::vec3(0.0f), 8, trunk_radius, trunk_radius * 0.95f, trunk_height, cactus_colour, 1.0f);
	add_prism(cactus_mesh, glm::vec3(0.0f, trunk_height, 0.0f), 8, trunk_radius * 0.95f, 0.0f, 0.22f, cactus_colour * 1.05f, 1.0f);
	for (int rib_index = 0; rib_index < 8; ++rib_index) {
		float rib_angle = full_turn_radians * (rib_index + 0.5f) / 8.0f;
		glm::vec3 rib_offset(std::cos(rib_angle) * trunk_radius * 0.93f, 0.0f, std::sin(rib_angle) * trunk_radius * 0.93f);
		add_oriented_prism(cactus_mesh, rib_offset + glm::vec3(0.0f, 0.05f, 0.0f), rib_offset * 0.98f + glm::vec3(0.0f, trunk_height - 0.05f, 0.0f), 3, 0.018f, 0.018f, rib_shade, 1.0f);
	}
	// Arms go out sideways, turn at an elbow and rise
	int arm_count = 1 + static_cast<int>(shape_random.next_unit_float() * 3.0f);
	for (int arm_index = 0; arm_index < arm_count; ++arm_index) {
		float arm_angle = shape_random.next_range(0.0f, full_turn_radians) + arm_index * 2.1f;
		glm::vec3 arm_direction(std::cos(arm_angle), 0.0f, std::sin(arm_angle));
		float arm_height = trunk_height * shape_random.next_range(0.35f, 0.65f);
		float arm_radius = trunk_radius * 0.68f;
		glm::vec3 arm_root(0.0f, arm_height, 0.0f);
		glm::vec3 arm_elbow = arm_root + arm_direction * shape_random.next_range(0.45f, 0.65f) + glm::vec3(0.0f, 0.12f, 0.0f);
		glm::vec3 arm_top = arm_elbow + glm::vec3(0.0f, shape_random.next_range(0.7f, 1.4f), 0.0f);
		add_oriented_prism(cactus_mesh, arm_root, arm_elbow, 8, arm_radius, arm_radius, cactus_colour, 1.0f);
		add_prism(cactus_mesh, arm_elbow - glm::vec3(0.0f, arm_radius, 0.0f), 8, arm_radius, arm_radius, arm_top.y - arm_elbow.y + arm_radius, cactus_colour, 1.0f);
		add_prism(cactus_mesh, arm_top, 8, arm_radius, 0.0f, 0.16f, cactus_colour * 1.05f, 1.0f);
	}
	// Small pale flowers on crown of some cacti
	if (shape_random.next_unit_float() > 0.4f) {
		for (int flower_index = 0; flower_index < 3; ++flower_index) {
			float flower_angle = full_turn_radians * flower_index / 3.0f;
			glm::vec3 flower_position(std::cos(flower_angle) * 0.1f, trunk_height + 0.12f, std::sin(flower_angle) * 0.1f);
			add_prism(cactus_mesh, flower_position, 5, 0.04f, 0.06f, 0.06f, glm::vec3(0.96f, 0.88f, 0.78f), 1.0f);
		}
	}
	return cactus_mesh;
}

MeshData build_barrel_cactus()
{
	MeshData cactus_mesh;
	glm::vec3 cactus_colour(0.45f, 0.58f, 0.4f);
	add_prism(cactus_mesh, glm::vec3(0.0f), 10, 0.3f, 0.34f, 0.32f, cactus_colour, 1.0f);
	add_prism(cactus_mesh, glm::vec3(0.0f, 0.32f, 0.0f), 10, 0.34f, 0.18f, 0.2f, cactus_colour * 1.04f, 1.0f);
	add_prism(cactus_mesh, glm::vec3(0.0f, 0.52f, 0.0f), 10, 0.18f, 0.0f, 0.05f, cactus_colour * 1.08f, 1.0f);
	// Ring of yellow blooms on top
	for (int flower_index = 0; flower_index < 5; ++flower_index) {
		float flower_angle = full_turn_radians * flower_index / 5.0f;
		glm::vec3 flower_position(std::cos(flower_angle) * 0.13f, 0.5f, std::sin(flower_angle) * 0.13f);
		add_prism(cactus_mesh, flower_position, 5, 0.035f, 0.055f, 0.05f, glm::vec3(0.95f, 0.78f, 0.35f), 1.0f);
	}
	return cactus_mesh;
}

MeshData build_prickly_pear_cactus(uint32_t shape_seed)
{
	MeshData cactus_mesh;
	SeededRandom shape_random(shape_seed);
	glm::vec3 pad_colour(0.48f, 0.6f, 0.4f);
	// Each pad is a flattened eight sided disc standing on its edge
	MeshData unit_pad;
	add_prism(unit_pad, glm::vec3(0.0f, -0.5f, 0.0f), 8, 0.5f, 0.5f, 1.0f, glm::vec3(1.0f), 1.0f);
	struct PadPlacement { glm::vec3 centre; float yaw; float tilt; float size; };
	std::vector<PadPlacement> pads = { { glm::vec3(0.0f, 0.28f, 0.0f), 0.0f, 0.0f, 0.55f } };
	for (int pad_index = 0; pad_index < 5; ++pad_index) {
		const PadPlacement &parent_pad = pads[shape_random.next_unsigned() % pads.size()];
		float side_sign = shape_random.next_unit_float() > 0.5f ? 1.0f : -1.0f;
		float child_tilt = parent_pad.tilt + side_sign * shape_random.next_range(0.3f, 0.6f);
		float child_size = parent_pad.size * shape_random.next_range(0.75f, 0.95f);
		glm::vec3 child_offset(std::sin(child_tilt) * parent_pad.size * 0.45f, std::cos(child_tilt) * parent_pad.size * 0.45f + child_size * 0.4f, 0.0f);
		float yaw = parent_pad.yaw + shape_random.next_range(-0.6f, 0.6f);
		glm::vec3 rotated_offset(child_offset.x * std::cos(parent_pad.yaw), child_offset.y, -child_offset.x * std::sin(parent_pad.yaw));
		pads.push_back({ parent_pad.centre + rotated_offset, yaw, child_tilt, child_size });
		if (pads.back().centre.y > 1.4f) pads.pop_back();
	}
	for (const PadPlacement &pad : pads) {
		glm::mat4 pad_transform = glm::translate(glm::mat4(1.0f), pad.centre);
		pad_transform = glm::rotate(pad_transform, pad.yaw, glm::vec3(0.0f, 1.0f, 0.0f));
		pad_transform = glm::rotate(pad_transform, -pad.tilt, glm::vec3(0.0f, 0.0f, 1.0f));
		pad_transform = glm::rotate(pad_transform, 1.5707963f, glm::vec3(1.0f, 0.0f, 0.0f));
		pad_transform = glm::scale(pad_transform, glm::vec3(pad.size * 0.75f, 0.08f, pad.size));
		MeshData coloured_pad = unit_pad;
		glm::vec3 shade = pad_colour * shape_random.next_range(0.9f, 1.1f);
		for (MeshVertex &pad_vertex : coloured_pad.vertices) pad_vertex.colour = shade;
		cactus_mesh.append_mesh(coloured_pad, pad_transform);
		// Red fruit on upper edge of some pads
		if (shape_random.next_unit_float() > 0.5f) {
			glm::vec3 fruit_position = glm::vec3(pad_transform * glm::vec4(0.0f, 0.0f, -0.5f, 1.0f));
			add_prism(cactus_mesh, fruit_position, 6, 0.04f, 0.05f, 0.08f, glm::vec3(0.75f, 0.22f, 0.3f), 1.0f);
		}
	}
	return cactus_mesh;
}

MeshData build_gravestone()
{
	MeshData gravestone_mesh;
	glm::vec3 stone_colour(1.0f);
	// Slab with a rounded top made from a fan of eight wedges
	add_box(gravestone_mesh, glm::vec3(0.0f, 0.4f, 0.0f), glm::vec3(0.3f, 0.4f, 0.07f), stone_colour, 1.5f);
	glm::vec3 arch_centre(0.0f, 0.8f, 0.0f);
	for (int wedge_index = 0; wedge_index < 8; ++wedge_index) {
		float angle_start = 3.14159265f * wedge_index / 8.0f;
		float angle_end = 3.14159265f * (wedge_index + 1) / 8.0f;
		glm::vec3 edge_start = arch_centre + glm::vec3(std::cos(angle_start) * 0.3f, std::sin(angle_start) * 0.3f, 0.0f);
		glm::vec3 edge_end = arch_centre + glm::vec3(std::cos(angle_end) * 0.3f, std::sin(angle_end) * 0.3f, 0.0f);
		glm::vec3 front_offset(0.0f, 0.0f, 0.07f);
		add_flat_triangle(gravestone_mesh, arch_centre + front_offset, edge_start + front_offset, edge_end + front_offset, stone_colour, 1.5f);
		add_flat_triangle(gravestone_mesh, arch_centre - front_offset, edge_end - front_offset, edge_start - front_offset, stone_colour, 1.5f);
		add_flat_quad_corners(gravestone_mesh, edge_start - front_offset, edge_end - front_offset, edge_end + front_offset, edge_start + front_offset, stone_colour * 0.95f, 1.5f);
	}
	// Carved cross shown as a shallow raised panel, then a stepped plinth
	add_box(gravestone_mesh, glm::vec3(0.0f, 0.72f, 0.075f), glm::vec3(0.025f, 0.13f, 0.008f), stone_colour * 0.8f, 1.5f);
	add_box(gravestone_mesh, glm::vec3(0.0f, 0.76f, 0.075f), glm::vec3(0.08f, 0.025f, 0.008f), stone_colour * 0.8f, 1.5f);
	add_box(gravestone_mesh, glm::vec3(0.0f, 0.05f, 0.0f), glm::vec3(0.4f, 0.05f, 0.17f), stone_colour * 0.85f, 1.5f);
	add_box(gravestone_mesh, glm::vec3(0.0f, 0.12f, 0.0f), glm::vec3(0.35f, 0.03f, 0.12f), stone_colour * 0.9f, 1.5f);
	return gravestone_mesh;
}

MeshData build_iron_fence_section(float section_length)
{
	MeshData fence_mesh;
	glm::vec3 iron_colour(0.09f, 0.09f, 0.11f);
	add_box(fence_mesh, glm::vec3(section_length * 0.5f, 1.05f, 0.0f), glm::vec3(section_length * 0.5f, 0.022f, 0.022f), iron_colour, 1.0f);
	add_box(fence_mesh, glm::vec3(section_length * 0.5f, 0.2f, 0.0f), glm::vec3(section_length * 0.5f, 0.022f, 0.022f), iron_colour, 1.0f);
	// Thin bars with spear tips, thick posts with ball finials at each end
	for (float bar_position = 0.16f; bar_position < section_length - 0.08f; bar_position += 0.16f) {
		add_prism(fence_mesh, glm::vec3(bar_position, 0.0f, 0.0f), 4, 0.013f, 0.013f, 1.2f, iron_colour, 1.0f, 0.785f);
		add_prism(fence_mesh, glm::vec3(bar_position, 1.2f, 0.0f), 4, 0.035f, 0.0f, 0.09f, iron_colour, 1.0f, 0.785f);
	}
	for (float post_position : { 0.0f, section_length }) {
		add_prism(fence_mesh, glm::vec3(post_position, 0.0f, 0.0f), 6, 0.04f, 0.035f, 1.3f, iron_colour, 1.0f);
		add_prism(fence_mesh, glm::vec3(post_position, 1.3f, 0.0f), 6, 0.055f, 0.055f, 0.06f, iron_colour, 1.0f);
		add_prism(fence_mesh, glm::vec3(post_position, 1.36f, 0.0f), 6, 0.05f, 0.0f, 0.08f, iron_colour, 1.0f);
	}
	return fence_mesh;
}

MeshData build_flower_clump(uint32_t shape_seed, bool is_distant_version)
{
	MeshData clump_mesh;
	SeededRandom shape_random(shape_seed);
	glm::vec3 petal_colour(1.0f, 0.95f, 0.95f);
	glm::vec3 stem_colour(0.12f, 0.2f, 0.08f);
	for (int flower_index = 0; flower_index < 8; ++flower_index) {
		glm::vec3 stem_base(shape_random.next_range(-0.55f, 0.55f), 0.0f, shape_random.next_range(-0.55f, 0.55f));
		float stem_height = shape_random.next_range(0.35f, 0.6f);
		glm::vec3 head_centre = stem_base + glm::vec3(shape_random.next_range(-0.05f, 0.05f), stem_height, shape_random.next_range(-0.05f, 0.05f));
		add_double_sided_triangle(clump_mesh, stem_base + glm::vec3(-0.015f, 0.0f, 0.0f), stem_base + glm::vec3(0.015f, 0.0f, 0.0f), head_centre, stem_colour);
		// Spider lily head: six petals that curl back in two segments, plus long upturned stamens
		float head_rotation = shape_random.next_range(0.0f, full_turn_radians);
		for (int petal_index = 0; petal_index < 6; ++petal_index) {
			float petal_angle = head_rotation + full_turn_radians * petal_index / 6.0f;
			glm::vec3 petal_direction(std::cos(petal_angle), 0.0f, std::sin(petal_angle));
			glm::vec3 petal_side(-petal_direction.z, 0.0f, petal_direction.x);
			glm::vec3 petal_middle = head_centre + petal_direction * 0.11f + glm::vec3(0.0f, 0.03f, 0.0f);
			glm::vec3 petal_tip = head_centre + petal_direction * 0.17f + glm::vec3(0.0f, 0.1f, 0.0f);
			glm::vec3 shade = petal_colour * shape_random.next_range(0.85f, 1.0f);
			if (is_distant_version) {
				// One flat triangle per petal is enough where a petal covers a pixel or two
				add_double_sided_triangle(clump_mesh, head_centre - petal_side * 0.04f, head_centre + petal_side * 0.04f, petal_tip, shade);
				continue;
			}
			add_double_sided_triangle(clump_mesh, head_centre - petal_side * 0.03f, head_centre + petal_side * 0.03f, petal_middle + petal_side * 0.035f, shade);
			add_double_sided_triangle(clump_mesh, head_centre - petal_side * 0.03f, petal_middle + petal_side * 0.035f, petal_middle - petal_side * 0.035f, shade);
			add_double_sided_triangle(clump_mesh, petal_middle - petal_side * 0.035f, petal_middle + petal_side * 0.035f, petal_tip, shade * 1.05f);
			glm::vec3 stamen_tip = head_centre + glm::normalize(petal_direction + glm::vec3(0.0f, 1.4f, 0.0f)) * 0.24f;
			add_double_sided_triangle(clump_mesh, head_centre - petal_side * 0.006f, head_centre + petal_side * 0.006f, stamen_tip, petal_colour);
		}
	}
	return clump_mesh;
}

MeshData build_tall_stem_grass()
{
	MeshData grass_mesh;
	SeededRandom shape_random(313U);
	for (int blade_index = 0; blade_index < 9; ++blade_index) {
		glm::vec3 blade_base(shape_random.next_range(-0.2f, 0.2f), 0.0f, shape_random.next_range(-0.2f, 0.2f));
		glm::vec3 lean(shape_random.next_range(-0.15f, 0.15f), 0.0f, shape_random.next_range(-0.15f, 0.15f));
		float blade_height = shape_random.next_range(0.3f, 0.6f);
		glm::vec3 blade_bend = blade_base + lean * 0.4f + glm::vec3(0.0f, blade_height * 0.6f, 0.0f);
		glm::vec3 blade_tip = blade_base + lean + glm::vec3(0.0f, blade_height, 0.0f);
		add_double_sided_triangle(grass_mesh, blade_base + glm::vec3(-0.02f, 0.0f, 0.0f), blade_base + glm::vec3(0.02f, 0.0f, 0.0f), blade_bend, glm::vec3(0.68f, 0.73f, 0.8f));
		add_double_sided_triangle(grass_mesh, blade_bend + glm::vec3(-0.012f, 0.0f, 0.0f), blade_bend + glm::vec3(0.012f, 0.0f, 0.0f), blade_tip, glm::vec3(0.8f, 0.84f, 0.9f));
	}
	return grass_mesh;
}

// Pool room segment runs from z = 0 to z = segment_length. Raised ledge on left, doorway to a dark side room on right,
// cross wall with a square opening at z = 0 so rooms repeat into distance
MeshData build_tunnel_walls(float segment_length, float half_width, float wall_height)
{
	MeshData walls_mesh;
	glm::vec3 tile_colour(1.0f);
	glm::vec3 waterline_colour(0.62f, 0.78f, 0.74f);
	glm::vec3 coping_colour(0.82f, 0.8f, 0.72f);
	const float ledge_width = 1.4f;
	const float ledge_top = 0.4f;
	const float doorway_start = 6.0f, doorway_end = 8.4f, doorway_height = 2.6f;
	const float half_length = segment_length * 0.5f;

	// Left wall and raised ledge with rounded looking coping edge
	add_box(walls_mesh, glm::vec3(-half_width - 0.25f, (wall_height - 1.0f) * 0.5f, half_length), glm::vec3(0.25f, (wall_height + 1.0f) * 0.5f, half_length), tile_colour, 0.5f);
	add_box(walls_mesh, glm::vec3(-half_width + ledge_width * 0.5f, (ledge_top - 1.0f) * 0.5f, half_length), glm::vec3(ledge_width * 0.5f, (ledge_top + 1.0f) * 0.5f, half_length), tile_colour, 0.5f);
	add_box(walls_mesh, glm::vec3(-half_width + ledge_width, ledge_top - 0.02f, half_length), glm::vec3(0.09f, 0.06f, half_length), coping_colour, 0.5f);
	add_box(walls_mesh, glm::vec3(-half_width + ledge_width + 0.005f, 0.08f, half_length), glm::vec3(0.01f, 0.1f, half_length), waterline_colour, 0.5f);

	// Right wall in three pieces round doorway, then waterline band
	add_box(walls_mesh, glm::vec3(half_width + 0.25f, (wall_height - 1.0f) * 0.5f, doorway_start * 0.5f), glm::vec3(0.25f, (wall_height + 1.0f) * 0.5f, doorway_start * 0.5f), tile_colour, 0.5f);
	add_box(walls_mesh, glm::vec3(half_width + 0.25f, (wall_height - 1.0f) * 0.5f, (doorway_end + segment_length) * 0.5f), glm::vec3(0.25f, (wall_height + 1.0f) * 0.5f, (segment_length - doorway_end) * 0.5f), tile_colour, 0.5f);
	add_box(walls_mesh, glm::vec3(half_width + 0.25f, (doorway_height + wall_height) * 0.5f, (doorway_start + doorway_end) * 0.5f), glm::vec3(0.25f, (wall_height - doorway_height) * 0.5f, (doorway_end - doorway_start) * 0.5f), tile_colour, 0.5f);
	add_box(walls_mesh, glm::vec3(half_width - 0.005f, 0.08f, doorway_start * 0.5f), glm::vec3(0.01f, 0.1f, doorway_start * 0.5f), waterline_colour, 0.5f);
	add_box(walls_mesh, glm::vec3(half_width - 0.005f, 0.08f, (doorway_end + segment_length) * 0.5f), glm::vec3(0.01f, 0.1f, (segment_length - doorway_end) * 0.5f), waterline_colour, 0.5f);

	// Side room behind doorway: dry tiled floor one step up, own ceiling so it stays dim
	float room_depth = 3.2f;
	float room_centre_x = half_width + 0.5f + room_depth * 0.5f;
	float room_start_z = doorway_start - 0.6f, room_end_z = doorway_end + 0.6f;
	add_box(walls_mesh, glm::vec3(room_centre_x, 0.05f, (room_start_z + room_end_z) * 0.5f), glm::vec3(room_depth * 0.5f + 0.25f, 0.15f, (room_end_z - room_start_z) * 0.5f), tile_colour, 0.5f);
	add_box(walls_mesh, glm::vec3(half_width + 0.75f + room_depth, 1.5f, (room_start_z + room_end_z) * 0.5f), glm::vec3(0.25f, 1.6f, (room_end_z - room_start_z) * 0.5f + 0.25f), tile_colour, 0.5f);
	add_box(walls_mesh, glm::vec3(room_centre_x, 1.5f, room_start_z - 0.25f), glm::vec3(room_depth * 0.5f + 0.25f, 1.6f, 0.25f), tile_colour, 0.5f);
	add_box(walls_mesh, glm::vec3(room_centre_x, 1.5f, room_end_z + 0.25f), glm::vec3(room_depth * 0.5f + 0.25f, 1.6f, 0.25f), tile_colour, 0.5f);
	add_box(walls_mesh, glm::vec3(room_centre_x, 3.1f, (room_start_z + room_end_z) * 0.5f), glm::vec3(room_depth * 0.5f + 0.5f, 0.2f, (room_end_z - room_start_z) * 0.5f + 0.5f), tile_colour * 0.9f, 0.5f);
	// Small bench left in side room
	add_box(walls_mesh, glm::vec3(half_width + 0.75f + room_depth - 0.45f, 0.45f, (room_start_z + room_end_z) * 0.5f), glm::vec3(0.22f, 0.04f, 0.9f), coping_colour, 0.5f);
	add_box(walls_mesh, glm::vec3(half_width + 0.75f + room_depth - 0.45f, 0.32f, (room_start_z + room_end_z) * 0.5f), glm::vec3(0.18f, 0.12f, 0.8f), coping_colour * 0.9f, 0.5f);

	// Cross wall at z = 0 with a square opening, thick enough to read as a passage
	const float opening_half_width = 1.6f, opening_height = 3.2f;
	float side_piece_width = half_width - opening_half_width;
	add_box(walls_mesh, glm::vec3(-opening_half_width - side_piece_width * 0.5f, (wall_height - 1.0f) * 0.5f, 0.0f), glm::vec3(side_piece_width * 0.5f, (wall_height + 1.0f) * 0.5f, 0.3f), tile_colour, 0.5f);
	add_box(walls_mesh, glm::vec3(opening_half_width + side_piece_width * 0.5f, (wall_height - 1.0f) * 0.5f, 0.0f), glm::vec3(side_piece_width * 0.5f, (wall_height + 1.0f) * 0.5f, 0.3f), tile_colour, 0.5f);
	add_box(walls_mesh, glm::vec3(0.0f, (opening_height + wall_height) * 0.5f, 0.0f), glm::vec3(opening_half_width, (wall_height - opening_height) * 0.5f, 0.3f), tile_colour, 0.5f);
	return walls_mesh;
}

MeshData build_tunnel_ceiling(float segment_length, float half_width, float wall_height)
{
	MeshData ceiling_mesh;
	// Solid tiled ceiling, light passes it so room reads as bright and diffuse like an indoor pool
	add_box(ceiling_mesh, glm::vec3(0.0f, wall_height + 0.15f, segment_length * 0.5f), glm::vec3(half_width + 0.5f, 0.15f, segment_length * 0.5f), glm::vec3(0.96f), 0.5f);
	return ceiling_mesh;
}

MeshData build_tunnel_light_strip(float segment_length, float wall_height)
{
	MeshData strip_mesh;
	// Two flat rectangular panels set into ceiling of each room
	for (float panel_z : { segment_length * 0.3f, segment_length * 0.75f }) {
		add_box(strip_mesh, glm::vec3(0.0f, wall_height - 0.01f, panel_z), glm::vec3(0.9f, 0.02f, 0.45f), glm::vec3(1.0f, 0.99f, 0.94f), 1.0f);
	}
	return strip_mesh;
}

// Chrome pool ladder on ledge edge: two bent rails and three treads
MeshData build_pool_ladder()
{
	MeshData ladder_mesh;
	glm::vec3 metal_colour(0.8f, 0.83f, 0.85f);
	for (float rail_z : { 10.8f, 11.45f }) {
		glm::vec3 rail_bottom(-2.45f, -0.6f, rail_z);
		glm::vec3 rail_top(-2.45f, 0.95f, rail_z);
		glm::vec3 rail_over(-2.72f, 1.1f, rail_z);
		glm::vec3 rail_down(-2.95f, 0.95f, rail_z);
		glm::vec3 rail_foot(-2.95f, 0.38f, rail_z);
		add_oriented_prism(ladder_mesh, rail_bottom, rail_top, 6, 0.025f, 0.025f, metal_colour, 1.0f);
		add_oriented_prism(ladder_mesh, rail_top, rail_over, 6, 0.025f, 0.025f, metal_colour, 1.0f);
		add_oriented_prism(ladder_mesh, rail_over, rail_down, 6, 0.025f, 0.025f, metal_colour, 1.0f);
		add_oriented_prism(ladder_mesh, rail_down, rail_foot, 6, 0.025f, 0.025f, metal_colour, 1.0f);
	}
	for (float tread_height : { -0.3f, 0.0f, 0.3f }) {
		add_box(ladder_mesh, glm::vec3(-2.5f, tread_height, 11.125f), glm::vec3(0.05f, 0.015f, 0.32f), metal_colour, 1.0f);
	}
	return ladder_mesh;
}

}

namespace {

using namespace mesh_builder;

// Half ring extruded along depth axis, for tiled arches. Angle runs from right side over top to left side
void add_arch_ring(MeshData &target_mesh, glm::vec3 spring_centre, glm::vec3 right_axis, glm::vec3 depth_axis,
	float inner_radius, float outer_radius, float half_depth, int segment_count, glm::vec3 face_colour, float uv_per_metre)
{
	const glm::vec3 up_axis(0.0f, 1.0f, 0.0f);
	auto ring_point = [&](float angle, float radius, float depth_sign) {
		return spring_centre + right_axis * (std::cos(angle) * radius) + up_axis * (std::sin(angle) * radius) + depth_axis * (half_depth * depth_sign);
	};
	for (int segment_index = 0; segment_index < segment_count; ++segment_index) {
		float start_angle = 3.14159265f * segment_index / segment_count;
		float end_angle = 3.14159265f * (segment_index + 1) / segment_count;
		for (float depth_sign : { -1.0f, 1.0f }) {
			add_flat_quad_corners(target_mesh, ring_point(start_angle, inner_radius, depth_sign), ring_point(end_angle, inner_radius, depth_sign),
				ring_point(end_angle, outer_radius, depth_sign), ring_point(start_angle, outer_radius, depth_sign), face_colour, uv_per_metre);
		}
		// Underside of arch, what player sees walking under it
		add_flat_quad_corners(target_mesh, ring_point(start_angle, inner_radius, -1.0f), ring_point(end_angle, inner_radius, -1.0f),
			ring_point(end_angle, inner_radius, 1.0f), ring_point(start_angle, inner_radius, 1.0f), face_colour, uv_per_metre);
	}
}

// Wall across pool room with a round topped opening, edges sink into side walls and ceiling so no faces share a plane
void add_arched_wall(MeshData &target_mesh, float wall_z, glm::vec3 face_colour)
{
	const float opening_radius = 3.2f, spring_height = 0.75f, half_depth = 0.25f;
	const float outer_half_width = 4.05f, outer_height = 4.55f, pi = 3.14159265f;
	float corner_angle = std::atan2(outer_height - spring_height, outer_half_width);
	std::vector<float> angles = { corner_angle, pi - corner_angle };
	for (int segment_index = 0; segment_index <= 20; ++segment_index) angles.push_back(pi * segment_index / 20);
	std::sort(angles.begin(), angles.end());
	auto inner_point = [&](float angle, float z) {
		return glm::vec3(std::cos(angle) * opening_radius, spring_height + std::sin(angle) * opening_radius, z);
	};
	// Ray from centre of arch out to surrounding rectangle
	auto outer_point = [&](float angle, float z) {
		float reach = outer_half_width / std::max(std::fabs(std::cos(angle)), 1e-4f);
		reach = std::min(reach, (outer_height - spring_height) / std::max(std::sin(angle), 1e-4f));
		return glm::vec3(std::cos(angle) * reach, spring_height + std::sin(angle) * reach, z);
	};
	for (size_t angle_index = 0; angle_index + 1 < angles.size(); ++angle_index) {
		float start_angle = angles[angle_index], end_angle = angles[angle_index + 1];
		if (end_angle - start_angle < 1e-4f) continue;
		for (float face_z : { wall_z - half_depth, wall_z + half_depth }) {
			add_flat_quad_corners(target_mesh, inner_point(start_angle, face_z), inner_point(end_angle, face_z),
				outer_point(end_angle, face_z), outer_point(start_angle, face_z), face_colour, 0.5f);
		}
		add_flat_quad_corners(target_mesh, inner_point(start_angle, wall_z - half_depth), inner_point(end_angle, wall_z - half_depth),
			inner_point(end_angle, wall_z + half_depth), inner_point(start_angle, wall_z + half_depth), face_colour, 0.5f);
	}
	for (float side_sign : { -1.0f, 1.0f }) {
		float jamb_half_width = (outer_half_width - opening_radius) * 0.5f;
		add_box(target_mesh, glm::vec3(side_sign * (opening_radius + jamb_half_width), (spring_height - 1.0f) * 0.5f, wall_z),
			glm::vec3(jamb_half_width, (spring_height + 1.0f) * 0.5f, half_depth), face_colour, 0.5f);
	}
}

// Flat panel shaped like a doorway with round top, lying in a wall plane
void add_round_top_panel(MeshData &target_mesh, glm::vec3 bottom_centre, glm::vec3 right_axis, float half_width, float straight_height, int segment_count, glm::vec3 face_colour)
{
	const glm::vec3 up_axis(0.0f, 1.0f, 0.0f);
	glm::vec3 spring_centre = bottom_centre + up_axis * straight_height;
	add_flat_quad_corners(target_mesh, bottom_centre - right_axis * half_width, bottom_centre + right_axis * half_width,
		spring_centre + right_axis * half_width, spring_centre - right_axis * half_width, face_colour, 0.5f);
	for (int segment_index = 0; segment_index < segment_count; ++segment_index) {
		float start_angle = 3.14159265f * segment_index / segment_count;
		float end_angle = 3.14159265f * (segment_index + 1) / segment_count;
		add_flat_triangle(target_mesh, spring_centre,
			spring_centre + right_axis * (std::cos(start_angle) * half_width) + up_axis * (std::sin(start_angle) * half_width),
			spring_centre + right_axis * (std::cos(end_angle) * half_width) + up_axis * (std::sin(end_angle) * half_width), face_colour, 0.5f);
	}
}

// Round topped opening in a wall: dark backing panel, tiled frame ring and two jambs standing out from wall
void add_arched_alcove(MeshData &target_mesh, glm::vec3 bottom_centre, glm::vec3 right_axis, glm::vec3 out_of_wall_axis,
	float half_width, float straight_height, glm::vec3 frame_colour, glm::vec3 shadow_colour)
{
	// Backing panel stands 2 cm clear of wall surface, sitting flush with it made the two fight for the same pixels
	add_round_top_panel(target_mesh, bottom_centre + out_of_wall_axis * 0.01f, right_axis, half_width, straight_height, 10, shadow_colour);
	glm::vec3 frame_centre = bottom_centre + glm::vec3(0.0f, straight_height, 0.0f) + out_of_wall_axis * 0.08f;
	add_arch_ring(target_mesh, frame_centre, right_axis, out_of_wall_axis, half_width, half_width + 0.22f, 0.08f, 10, frame_colour, 0.5f);
	for (float side_sign : { -1.0f, 1.0f }) {
		glm::vec3 jamb_centre = bottom_centre + right_axis * (side_sign * (half_width + 0.11f)) + glm::vec3(0.0f, straight_height * 0.5f, 0.0f) + out_of_wall_axis * 0.08f;
		glm::vec3 jamb_half_extents = glm::abs(right_axis) * 0.11f + glm::vec3(0.0f, straight_height * 0.5f, 0.0f) + glm::abs(out_of_wall_axis) * 0.08f;
		add_box(target_mesh, jamb_centre, jamb_half_extents, frame_colour, 0.5f);
	}
}

}

namespace prop_meshes {

// Room runs z = 0 to 16, corridor x = -4 to 4, ledge on left is x = -4 to -2.6 and 0.4 high,
// right wall has doorway at z = 6 to 8.4, ceiling at 4.5
MeshData build_pool_room_dressing(int variant_index)
{
	MeshData dressing_mesh;
	glm::vec3 tile_colour(1.0f);
	glm::vec3 shadow_colour(0.07f, 0.09f, 0.08f);
	const glm::vec3 along_x(1.0f, 0.0f, 0.0f), along_z(0.0f, 0.0f, 1.0f);
	if (variant_index == 0) {
		// Two tiled arches across water, like looking down a row of rings
		for (float arch_z : { 3.6f, 12.4f }) {
			add_arched_wall(dressing_mesh, arch_z, tile_colour);
		}
		// Low tiled step along foot of right wall, buried 10 cm into it so no face shares the wall plane
		add_box(dressing_mesh, glm::vec3(3.85f, 0.12f, 12.0f), glm::vec3(0.25f, 0.12f, 3.4f), tile_colour * 0.97f, 0.5f);
	} else if (variant_index == 1) {
		// Stairs climb out of water onto ledge and up along left wall to a dark doorway
		const int step_count = 6;
		for (int step_index = 0; step_index < step_count; ++step_index) {
			float step_top = 0.4f + 0.3f * (step_index + 1);
			float step_start_z = 8.6f + 0.55f * step_index;
			add_box(dressing_mesh, glm::vec3(-3.45f, (step_top - 0.5f) * 0.5f, step_start_z + 0.275f + (16.0f - step_start_z - 0.55f) * 0.5f),
				glm::vec3(0.65f, (step_top + 0.5f) * 0.5f, 0.275f + (16.0f - step_start_z - 0.55f) * 0.5f), tile_colour, 0.5f);
		}
		// Two steps down from ledge into water, so stairs seem to rise from pool
		add_box(dressing_mesh, glm::vec3(-2.35f, 0.13f, 6.0f), glm::vec3(0.25f, 0.13f, 1.2f), tile_colour, 0.5f);
		add_arched_alcove(dressing_mesh, glm::vec3(-3.99f, 2.2f, 14.6f), along_z, along_x, 0.55f, 1.3f, tile_colour, shadow_colour);
		// Arched opening into dark on right wall
		add_arched_alcove(dressing_mesh, glm::vec3(3.99f, -0.3f, 12.6f), along_z, -along_x, 0.9f, 1.9f, tile_colour, shadow_colour);
	} else {
		// Square pillars standing in water, tall windows glow between them
		for (float pillar_z : { 3.0f, 9.8f, 14.2f }) {
			add_box(dressing_mesh, glm::vec3(2.7f, 1.9f, pillar_z), glm::vec3(0.32f, 2.6f, 0.32f), tile_colour, 0.5f);
		}
		add_arched_alcove(dressing_mesh, glm::vec3(-3.99f, 0.4f, 4.6f), along_z, along_x, 0.6f, 1.6f, tile_colour, shadow_colour);
	}
	return dressing_mesh;
}

MeshData build_pool_room_glow(int variant_index)
{
	MeshData glow_mesh;
	glm::vec3 daylight_colour(1.0f, 0.95f, 0.82f);
	const glm::vec3 along_z(0.0f, 0.0f, 1.0f);
	if (variant_index == 0) {
		// Tall bright slit with round top on right wall, as if sun lies outside
		add_round_top_panel(glow_mesh, glm::vec3(3.985f, 0.2f, 12.4f), along_z, 0.3f, 2.6f, 8, daylight_colour);
	} else if (variant_index == 1) {
		// Narrow slit at top of stairs
		add_round_top_panel(glow_mesh, glm::vec3(-3.985f, 2.6f, 15.5f), along_z, 0.12f, 1.2f, 6, daylight_colour);
	} else {
		for (float window_z : { 11.9f, 15.0f }) {
			add_round_top_panel(glow_mesh, glm::vec3(3.985f, 0.6f, window_z), along_z, 0.45f, 2.3f, 8, daylight_colour);
		}
	}
	return glow_mesh;
}

// Glass needs every face normal pointing out, tracer tells entering from leaving by it
void orient_faces_away_from(MeshData &target_mesh, glm::vec3 inside_point)
{
	for (size_t index_offset = 0; index_offset + 2 < target_mesh.indices.size(); index_offset += 3) {
		MeshVertex &vertex_a = target_mesh.vertices[target_mesh.indices[index_offset]];
		MeshVertex &vertex_b = target_mesh.vertices[target_mesh.indices[index_offset + 1]];
		MeshVertex &vertex_c = target_mesh.vertices[target_mesh.indices[index_offset + 2]];
		glm::vec3 face_normal = glm::cross(vertex_b.position - vertex_a.position, vertex_c.position - vertex_a.position);
		glm::vec3 face_centre = (vertex_a.position + vertex_b.position + vertex_c.position) / 3.0f;
		if (glm::dot(face_normal, face_centre - inside_point) < 0.0f) {
			std::swap(target_mesh.indices[index_offset + 1], target_mesh.indices[index_offset + 2]);
			glm::vec3 outward_normal = -glm::normalize(face_normal);
			vertex_a.normal = vertex_b.normal = vertex_c.normal = outward_normal;
		}
	}
}

MeshData build_glass_orb()
{
	MeshData orb_mesh;
	const float golden_ratio = 1.618034f;
	std::vector<glm::vec3> corners = {
		{ -1, golden_ratio, 0 }, { 1, golden_ratio, 0 }, { -1, -golden_ratio, 0 }, { 1, -golden_ratio, 0 },
		{ 0, -1, golden_ratio }, { 0, 1, golden_ratio }, { 0, -1, -golden_ratio }, { 0, 1, -golden_ratio },
		{ golden_ratio, 0, -1 }, { golden_ratio, 0, 1 }, { -golden_ratio, 0, -1 }, { -golden_ratio, 0, 1 } };
	const int faces[20][3] = { { 0, 11, 5 }, { 0, 5, 1 }, { 0, 1, 7 }, { 0, 7, 10 }, { 0, 10, 11 }, { 1, 5, 9 }, { 5, 11, 4 }, { 11, 10, 2 }, { 10, 7, 6 }, { 7, 1, 8 },
		{ 3, 9, 4 }, { 3, 4, 2 }, { 3, 2, 6 }, { 3, 6, 8 }, { 3, 8, 9 }, { 4, 9, 5 }, { 2, 4, 11 }, { 6, 2, 10 }, { 8, 6, 7 }, { 9, 8, 1 } };
	glm::vec3 glass_tint(0.86f, 0.95f, 1.0f);
	// Each face splits into four, new corners pushed out onto sphere of radius 0.5 sitting on y = 0
	glm::vec3 centre(0.0f, 0.5f, 0.0f);
	auto on_sphere = [&](glm::vec3 direction) { return centre + glm::normalize(direction) * 0.5f; };
	for (const auto &face : faces) {
		glm::vec3 corner_a = corners[face[0]], corner_b = corners[face[1]], corner_c = corners[face[2]];
		glm::vec3 middle_ab = corner_a + corner_b, middle_bc = corner_b + corner_c, middle_ca = corner_c + corner_a;
		add_flat_triangle(orb_mesh, on_sphere(corner_a), on_sphere(middle_ab), on_sphere(middle_ca), glass_tint, 1.0f);
		add_flat_triangle(orb_mesh, on_sphere(middle_ab), on_sphere(corner_b), on_sphere(middle_bc), glass_tint, 1.0f);
		add_flat_triangle(orb_mesh, on_sphere(middle_ca), on_sphere(middle_bc), on_sphere(corner_c), glass_tint, 1.0f);
		add_flat_triangle(orb_mesh, on_sphere(middle_ab), on_sphere(middle_bc), on_sphere(middle_ca), glass_tint, 1.0f);
	}
	orient_faces_away_from(orb_mesh, centre);
	return orb_mesh;
}

MeshData build_glass_vase()
{
	MeshData vase_mesh;
	glm::vec3 bottle_green(0.72f, 0.92f, 0.82f);
	// Bulging body then a narrow neck, eight sided like old pressed glass
	add_prism(vase_mesh, glm::vec3(0.0f), 8, 0.045f, 0.06f, 0.09f, bottle_green, 1.0f);
	add_prism(vase_mesh, glm::vec3(0.0f, 0.09f, 0.0f), 8, 0.06f, 0.025f, 0.07f, bottle_green, 1.0f);
	add_prism(vase_mesh, glm::vec3(0.0f, 0.16f, 0.0f), 8, 0.025f, 0.03f, 0.05f, bottle_green, 1.0f);
	orient_faces_away_from(vase_mesh, glm::vec3(0.0f, 0.1f, 0.0f));
	return vase_mesh;
}

// Stairwell runs z = 0 to 16 inside one chunk, walls at x = -2 and 2. Height rises with z, so walking toward minus z goes down
MeshData build_stairwell_segment(float rise_per_metre, float tread_depth)
{
	MeshData stair_mesh;
	glm::vec3 concrete_colour(0.62f, 0.64f, 0.66f);
	glm::vec3 nosing_colour(0.82f, 0.78f, 0.66f);
	glm::vec3 wall_colour(0.55f, 0.6f, 0.6f);
	glm::vec3 rail_colour(0.3f, 0.32f, 0.34f);
	glm::vec3 door_colour(0.32f, 0.24f, 0.2f);
	const float segment_length = 16.0f, half_width = 2.0f;
	int tread_count = static_cast<int>(std::round(segment_length / tread_depth));
	for (int tread_index = 0; tread_index < tread_count; ++tread_index) {
		float tread_centre_z = (tread_index + 0.5f) * tread_depth;
		float tread_top = rise_per_metre * tread_centre_z;
		add_box(stair_mesh, glm::vec3(0.0f, tread_top - 0.6f, tread_centre_z), glm::vec3(half_width, 0.6f, tread_depth * 0.5f), concrete_colour, 0.6f);
		// Worn pale edge on each step, makes flight readable in dark
		// Its front sits 4 mm proud of the riser, flush faces flickered as camera moved
		add_box(stair_mesh, glm::vec3(0.0f, tread_top - 0.01f, tread_index * tread_depth + 0.036f), glm::vec3(half_width - 0.05f, 0.015f, 0.04f), nosing_colour, 0.6f);
	}
	// Side walls follow slope
	auto sloped_height = [&](float z_position, float offset) { return rise_per_metre * z_position + offset; };
	for (float side_sign : { -1.0f, 1.0f }) {
		float wall_x = side_sign * half_width;
		add_flat_quad_corners(stair_mesh, glm::vec3(wall_x, sloped_height(0.0f, -1.2f), 0.0f), glm::vec3(wall_x, sloped_height(segment_length, -1.2f), segment_length),
			glm::vec3(wall_x, sloped_height(segment_length, 3.6f), segment_length), glm::vec3(wall_x, sloped_height(0.0f, 3.6f), 0.0f), wall_colour, 0.35f);
		// Handrail on brackets, parallel to stairs
		float rail_x = side_sign * (half_width - 0.12f);
		add_oriented_prism(stair_mesh, glm::vec3(rail_x, sloped_height(0.0f, 0.95f), 0.0f), glm::vec3(rail_x, sloped_height(segment_length, 0.95f), segment_length), 6, 0.025f, 0.025f, rail_colour, 1.0f);
		for (float bracket_z : { 2.0f, 6.0f, 10.0f, 14.0f }) {
			add_box(stair_mesh, glm::vec3(side_sign * (half_width - 0.06f), sloped_height(bracket_z, 0.92f), bracket_z), glm::vec3(0.06f, 0.012f, 0.012f), rail_colour, 1.0f);
		}
	}
	// A shut door in right wall every flight, floors passed on way down
	float door_z = 8.0f;
	float door_base = sloped_height(door_z, 0.0f);
	add_box(stair_mesh, glm::vec3(half_width - 0.02f, door_base + 1.0f, door_z), glm::vec3(0.03f, 1.0f, 0.45f), door_colour, 1.0f);
	add_box(stair_mesh, glm::vec3(half_width - 0.03f, door_base + 2.05f, door_z), glm::vec3(0.04f, 0.06f, 0.55f), wall_colour * 0.8f, 1.0f);
	for (float jamb_side : { -1.0f, 1.0f }) {
		add_box(stair_mesh, glm::vec3(half_width - 0.03f, door_base + 1.0f, door_z + jamb_side * 0.5f), glm::vec3(0.04f, 1.05f, 0.05f), wall_colour * 0.8f, 1.0f);
	}
	add_box(stair_mesh, glm::vec3(half_width - 0.07f, door_base + 1.0f, door_z - 0.33f), glm::vec3(0.03f, 0.015f, 0.05f), nosing_colour, 1.0f);
	return stair_mesh;
}

MeshData build_stairwell_ceiling(float rise_per_metre)
{
	MeshData ceiling_mesh;
	glm::vec3 ceiling_colour(0.48f, 0.52f, 0.54f);
	add_flat_quad_corners(ceiling_mesh, glm::vec3(-2.0f, 3.4f, 0.0f), glm::vec3(2.0f, 3.4f, 0.0f),
		glm::vec3(2.0f, 3.4f + rise_per_metre * 16.0f, 16.0f), glm::vec3(-2.0f, 3.4f + rise_per_metre * 16.0f, 16.0f), ceiling_colour, 0.35f);
	return ceiling_mesh;
}

MeshData build_stairwell_lamps(float rise_per_metre)
{
	MeshData lamp_mesh;
	glm::vec3 lamp_colour(1.0f, 0.82f, 0.55f);
	// Two caged bulkhead lamps per flight, one on each wall
	add_box(lamp_mesh, glm::vec3(-1.97f, rise_per_metre * 4.0f + 2.2f, 4.0f), glm::vec3(0.04f, 0.08f, 0.12f), lamp_colour, 1.0f);
	add_box(lamp_mesh, glm::vec3(1.97f, rise_per_metre * 12.0f + 2.2f, 12.0f), glm::vec3(0.04f, 0.08f, 0.12f), lamp_colour, 1.0f);
	return lamp_mesh;
}

// Plaster block standing in sea. Inside is x = -2.2 to 2.2, z = -2.6 to 7.6, ceiling at 4.2
// Big opening in front wall at z = -2.6, a narrow door slot in right wall near back
MeshData build_white_arrival_building()
{
	MeshData building_mesh;
	glm::vec3 plaster_colour(0.93f, 0.95f, 1.0f);
	const float wall_bottom = -1.0f, ceiling_height = 4.2f, roof_top = 4.6f;
	const float inside_half_width = 2.2f, wall_thickness = 0.4f;
	const float front_z = -2.6f, back_z = 7.6f;
	const float opening_half_width = 1.5f, opening_height = 3.3f;
	float wall_centre_y = (ceiling_height + wall_bottom) * 0.5f;
	float wall_half_height = (ceiling_height - wall_bottom) * 0.5f;
	float outer_half_width = inside_half_width + wall_thickness;
	// Left wall, solid
	add_box(building_mesh, glm::vec3(-inside_half_width - wall_thickness * 0.5f, wall_centre_y, (front_z + back_z) * 0.5f),
		glm::vec3(wall_thickness * 0.5f, wall_half_height, (back_z - front_z) * 0.5f + wall_thickness), plaster_colour, 0.35f);
	// Right wall with a tall slot at z = 4.6 to 5.6, light falls in through it
	const float slot_start = 4.6f, slot_end = 5.6f;
	float right_wall_x = inside_half_width + wall_thickness * 0.5f;
	add_box(building_mesh, glm::vec3(right_wall_x, wall_centre_y, (front_z - wall_thickness + slot_start) * 0.5f),
		glm::vec3(wall_thickness * 0.5f, wall_half_height, (slot_start - front_z + wall_thickness) * 0.5f), plaster_colour, 0.35f);
	add_box(building_mesh, glm::vec3(right_wall_x, wall_centre_y, (slot_end + back_z + wall_thickness) * 0.5f),
		glm::vec3(wall_thickness * 0.5f, wall_half_height, (back_z + wall_thickness - slot_end) * 0.5f), plaster_colour, 0.35f);
	add_box(building_mesh, glm::vec3(right_wall_x, (3.4f + ceiling_height) * 0.5f, (slot_start + slot_end) * 0.5f),
		glm::vec3(wall_thickness * 0.5f, (ceiling_height - 3.4f) * 0.5f, (slot_end - slot_start) * 0.5f), plaster_colour, 0.35f);
	// Back wall
	add_box(building_mesh, glm::vec3(0.0f, wall_centre_y, back_z + wall_thickness * 0.5f), glm::vec3(outer_half_width, wall_half_height, wall_thickness * 0.5f), plaster_colour, 0.35f);
	// Front wall round big opening: two sides and a lintel
	float side_piece_half_width = (inside_half_width - opening_half_width) * 0.5f + wall_thickness * 0.5f;
	for (float side_sign : { -1.0f, 1.0f }) {
		add_box(building_mesh, glm::vec3(side_sign * (opening_half_width + side_piece_half_width), wall_centre_y, front_z - wall_thickness * 0.5f),
			glm::vec3(side_piece_half_width, wall_half_height, wall_thickness * 0.5f), plaster_colour, 0.35f);
	}
	add_box(building_mesh, glm::vec3(0.0f, (opening_height + ceiling_height) * 0.5f, front_z - wall_thickness * 0.5f),
		glm::vec3(opening_half_width, (ceiling_height - opening_height) * 0.5f, wall_thickness * 0.5f), plaster_colour, 0.35f);
	// Roof slab overhangs a little, its shadow keeps inside cool and dim
	add_box(building_mesh, glm::vec3(0.0f, (ceiling_height + roof_top) * 0.5f, (front_z + back_z) * 0.5f),
		glm::vec3(outer_half_width + 0.1f, (roof_top - ceiling_height) * 0.5f, (back_z - front_z) * 0.5f + wall_thickness + 0.1f), plaster_colour * 0.97f, 0.35f);
	return building_mesh;
}

// Small night bedroom, x and z in [-2, 2], ceiling at 2.5, door in back wall (z = -2), window in left wall (x = -2)
namespace {
const float room_half_size = 2.0f;
const float room_height = 2.5f;
const float wall_half_thickness = 0.1f;
const float door_half_width = 0.6f;
const float door_height = 2.15f;
const float window_z_start = 0.0f, window_z_end = 1.1f, window_bottom = 0.85f, window_top = 1.75f;
}

MeshData build_house_floor()
{
	MeshData floor_mesh;
	add_box(floor_mesh, glm::vec3(0.0f, -0.1f, 0.0f), glm::vec3(room_half_size + 0.2f, 0.1f, room_half_size + 0.2f), glm::vec3(1.0f), 0.8f);
	return floor_mesh;
}

MeshData build_house_walls()
{
	MeshData walls_mesh;
	glm::vec3 wall_colour(1.0f);
	float outer_extent = room_half_size + wall_half_thickness;
	float wall_centre_height = room_height * 0.5f;
	// Back wall with door opening
	add_box(walls_mesh, glm::vec3(-(outer_extent + door_half_width) * 0.5f, wall_centre_height, -room_half_size), glm::vec3((outer_extent - door_half_width) * 0.5f, wall_centre_height, wall_half_thickness), wall_colour, 0.9f);
	add_box(walls_mesh, glm::vec3((outer_extent + door_half_width) * 0.5f, wall_centre_height, -room_half_size), glm::vec3((outer_extent - door_half_width) * 0.5f, wall_centre_height, wall_half_thickness), wall_colour, 0.9f);
	add_box(walls_mesh, glm::vec3(0.0f, (door_height + room_height) * 0.5f, -room_half_size), glm::vec3(door_half_width, (room_height - door_height) * 0.5f, wall_half_thickness), wall_colour, 0.9f);
	// Front and right walls solid, side walls stop at inner face of front and back walls so corners are never two overlapping boxes
	const float inner_extent = room_half_size - wall_half_thickness;
	add_box(walls_mesh, glm::vec3(0.0f, wall_centre_height, room_half_size), glm::vec3(outer_extent, wall_centre_height, wall_half_thickness), wall_colour, 0.9f);
	add_box(walls_mesh, glm::vec3(room_half_size, wall_centre_height, 0.0f), glm::vec3(wall_half_thickness, wall_centre_height, inner_extent), wall_colour, 0.9f);
	// Left wall built round window opening
	add_box(walls_mesh, glm::vec3(-room_half_size, wall_centre_height, (-inner_extent + window_z_start) * 0.5f), glm::vec3(wall_half_thickness, wall_centre_height, (window_z_start + inner_extent) * 0.5f), wall_colour, 0.9f);
	add_box(walls_mesh, glm::vec3(-room_half_size, wall_centre_height, (window_z_end + inner_extent) * 0.5f), glm::vec3(wall_half_thickness, wall_centre_height, (inner_extent - window_z_end) * 0.5f), wall_colour, 0.9f);
	add_box(walls_mesh, glm::vec3(-room_half_size, window_bottom * 0.5f, (window_z_start + window_z_end) * 0.5f), glm::vec3(wall_half_thickness, window_bottom * 0.5f, (window_z_end - window_z_start) * 0.5f), wall_colour, 0.9f);
	add_box(walls_mesh, glm::vec3(-room_half_size, (window_top + room_height) * 0.5f, (window_z_start + window_z_end) * 0.5f), glm::vec3(wall_half_thickness, (room_height - window_top) * 0.5f, (window_z_end - window_z_start) * 0.5f), wall_colour, 0.9f);
	return walls_mesh;
}

MeshData build_house_ceiling()
{
	MeshData ceiling_mesh;
	add_box(ceiling_mesh, glm::vec3(0.0f, room_height + 0.1f, 0.0f), glm::vec3(room_half_size + 0.2f, 0.1f, room_half_size + 0.2f), glm::vec3(0.55f, 0.52f, 0.5f), 1.0f);
	// Coving strip round top of front and right walls
	add_box(ceiling_mesh, glm::vec3(0.0f, room_height - 0.04f, room_half_size - 0.12f), glm::vec3(room_half_size - 0.1f, 0.04f, 0.03f), glm::vec3(0.98f, 0.96f, 0.94f), 1.0f);
	add_box(ceiling_mesh, glm::vec3(room_half_size - 0.12f, room_height - 0.04f, 0.0f), glm::vec3(0.03f, 0.04f, room_half_size - 0.1f), glm::vec3(0.98f, 0.96f, 0.94f), 1.0f);
	return ceiling_mesh;
}

// Layout: back left desk with 90s PC beside door, back right bed, right wall dresser and mirror,
// front wall wardrobe, low bookshelf and laundry basket, window with radiator on left wall
MeshData build_house_furniture()
{
	MeshData furniture_mesh;
	glm::vec3 wood_colour(0.56f, 0.38f, 0.27f);
	glm::vec3 dark_wood_colour(0.4f, 0.27f, 0.2f);
	glm::vec3 painted_white(0.93f, 0.91f, 0.88f);
	glm::vec3 handle_colour(0.82f, 0.7f, 0.42f);
	glm::vec3 computer_beige(0.86f, 0.82f, 0.72f);
	glm::vec3 computer_shadow(0.7f, 0.67f, 0.58f);
	glm::vec3 slot_dark(0.18f, 0.17f, 0.16f);
	const float inner_wall = room_half_size - wall_half_thickness;
	auto add_knob = [&](glm::vec3 knob_position, glm::vec3 facing_direction) {
		add_oriented_prism(furniture_mesh, knob_position, knob_position + facing_direction * 0.03f, 6, 0.018f, 0.022f, handle_colour, 1.0f);
	};

	// Skirting boards
	add_box(furniture_mesh, glm::vec3(0.0f, 0.06f, inner_wall - 0.02f), glm::vec3(inner_wall, 0.06f, 0.02f), painted_white, 1.0f);
	add_box(furniture_mesh, glm::vec3(inner_wall - 0.02f, 0.06f, 0.0f), glm::vec3(0.02f, 0.06f, inner_wall), painted_white, 1.0f);
	add_box(furniture_mesh, glm::vec3(-(inner_wall + 0.67f) * 0.5f, 0.06f, -inner_wall + 0.02f), glm::vec3((inner_wall - 0.67f) * 0.5f, 0.06f, 0.02f), painted_white, 1.0f);
	add_box(furniture_mesh, glm::vec3((inner_wall + 0.67f) * 0.5f, 0.06f, -inner_wall + 0.02f), glm::vec3((inner_wall - 0.67f) * 0.5f, 0.06f, 0.02f), painted_white, 1.0f);

	// Desk against back wall left of door, four legs and a back rail
	add_box(furniture_mesh, glm::vec3(-1.32f, 0.74f, -1.62f), glm::vec3(0.56f, 0.025f, 0.27f), wood_colour, 1.0f);
	for (float leg_x : { -1.84f, -0.8f }) {
		for (float leg_z : { -1.85f, -1.39f }) {
			add_box(furniture_mesh, glm::vec3(leg_x, 0.36f, leg_z), glm::vec3(0.025f, 0.36f, 0.025f), dark_wood_colour, 1.0f);
		}
	}
	add_box(furniture_mesh, glm::vec3(-1.32f, 0.55f, -1.86f), glm::vec3(0.5f, 0.1f, 0.015f), wood_colour * 0.9f, 1.0f);

	// 90s PC: flat desktop case with drive bays, CRT on top with deep back, beige keyboard and mouse
	add_box(furniture_mesh, glm::vec3(-1.32f, 0.84f, -1.66f), glm::vec3(0.24f, 0.075f, 0.2f), computer_beige, 1.0f);
	add_box(furniture_mesh, glm::vec3(-1.32f, 0.84f, -1.457f), glm::vec3(0.235f, 0.07f, 0.004f), computer_shadow, 1.0f);
	add_box(furniture_mesh, glm::vec3(-1.42f, 0.875f, -1.452f), glm::vec3(0.08f, 0.012f, 0.003f), slot_dark, 1.0f);
	add_box(furniture_mesh, glm::vec3(-1.42f, 0.84f, -1.452f), glm::vec3(0.08f, 0.012f, 0.003f), computer_beige * 0.95f, 1.0f);
	add_box(furniture_mesh, glm::vec3(-1.42f, 0.84f, -1.448f), glm::vec3(0.05f, 0.003f, 0.002f), slot_dark, 1.0f);
	add_box(furniture_mesh, glm::vec3(-1.15f, 0.82f, -1.452f), glm::vec3(0.02f, 0.02f, 0.004f), computer_beige * 0.9f, 1.0f);
	add_box(furniture_mesh, glm::vec3(-1.21f, 0.82f, -1.451f), glm::vec3(0.006f, 0.006f, 0.003f), glm::vec3(0.3f, 1.0f, 0.4f), 1.0f);
	add_box(furniture_mesh, glm::vec3(-1.21f, 0.80f, -1.451f), glm::vec3(0.006f, 0.006f, 0.003f), glm::vec3(1.0f, 0.65f, 0.2f), 1.0f);
	add_prism(furniture_mesh, glm::vec3(-1.32f, 0.915f, -1.68f), 8, 0.1f, 0.06f, 0.035f, computer_beige, 1.0f);
	add_box(furniture_mesh, glm::vec3(-1.32f, 1.18f, -1.6f), glm::vec3(0.2f, 0.17f, 0.04f), computer_beige, 1.0f);
	add_box(furniture_mesh, glm::vec3(-1.32f, 1.16f, -1.74f), glm::vec3(0.16f, 0.13f, 0.1f), computer_shadow, 1.0f);
	add_box(furniture_mesh, glm::vec3(-1.32f, 1.14f, -1.84f), glm::vec3(0.1f, 0.08f, 0.02f), computer_shadow * 0.95f, 1.0f);
	add_box(furniture_mesh, glm::vec3(-1.2f, 1.015f, -1.558f), glm::vec3(0.012f, 0.008f, 0.004f), computer_beige * 0.85f, 1.0f);
	add_box(furniture_mesh, glm::vec3(-1.495f, 1.3f, -1.555f), glm::vec3(0.035f, 0.035f, 0.002f), glm::vec3(0.98f, 0.92f, 0.45f), 1.0f);
	add_box(furniture_mesh, glm::vec3(-1.3f, 0.78f, -1.44f), glm::vec3(0.22f, 0.015f, 0.075f), computer_beige, 1.0f);
	for (int key_row = 0; key_row < 4; ++key_row) {
		add_box(furniture_mesh, glm::vec3(-1.32f, 0.797f, -1.495f + key_row * 0.035f), glm::vec3(0.18f, 0.004f, 0.012f), computer_shadow, 1.0f);
	}
	add_box(furniture_mesh, glm::vec3(-1.11f, 0.797f, -1.44f), glm::vec3(0.025f, 0.004f, 0.05f), computer_shadow, 1.0f);
	add_box(furniture_mesh, glm::vec3(-0.94f, 0.767f, -1.46f), glm::vec3(0.09f, 0.003f, 0.08f), glm::vec3(0.3f, 0.36f, 0.55f), 1.0f);
	add_box(furniture_mesh, glm::vec3(-0.94f, 0.783f, -1.46f), glm::vec3(0.028f, 0.014f, 0.045f), computer_beige, 1.0f);
	add_oriented_prism(furniture_mesh, glm::vec3(-0.94f, 0.785f, -1.505f), glm::vec3(-1.08f, 0.77f, -1.62f), 3, 0.004f, 0.004f, computer_shadow * 0.7f, 1.0f);
	for (float speaker_x : { -1.72f, -0.92f }) {
		add_box(furniture_mesh, glm::vec3(speaker_x, 0.86f, -1.7f), glm::vec3(0.05f, 0.095f, 0.06f), computer_beige, 1.0f);
		add_oriented_prism(furniture_mesh, glm::vec3(speaker_x, 0.84f, -1.64f), glm::vec3(speaker_x, 0.84f, -1.637f), 8, 0.032f, 0.032f, slot_dark, 1.0f);
	}
	// Mug of tea, slightly wider at top, with rim, tea, stripe, base ring and handle
	const glm::vec3 mug_centre(-0.82f, 0.765f, -1.42f);
	const glm::vec3 mug_colour(0.75f, 0.85f, 0.9f);
	const glm::vec3 mug_stripe_colour(0.35f, 0.45f, 0.65f);
	add_prism(furniture_mesh, mug_centre, 12, 0.037f, 0.043f, 0.075f, mug_colour, 1.0f);
	add_prism(furniture_mesh, mug_centre, 12, 0.0385f, 0.0385f, 0.012f, mug_stripe_colour, 1.0f);
	add_prism(furniture_mesh, mug_centre + glm::vec3(0.0f, 0.058f, 0.0f), 12, 0.0423f, 0.0428f, 0.01f, mug_stripe_colour, 1.0f);
	add_prism(furniture_mesh, mug_centre + glm::vec3(0.0f, 0.0752f, 0.0f), 12, 0.036f, 0.036f, 0.0006f, glm::vec3(0.4f, 0.24f, 0.12f), 1.0f);
	for (int lip_index = 0; lip_index < 12; ++lip_index) {
		float lip_start_angle = full_turn_radians * lip_index / 12.0f;
		float lip_end_angle = full_turn_radians * (lip_index + 1) / 12.0f;
		glm::vec3 lip_start = mug_centre + glm::vec3(std::cos(lip_start_angle) * 0.0425f, 0.0762f, std::sin(lip_start_angle) * 0.0425f);
		glm::vec3 lip_end = mug_centre + glm::vec3(std::cos(lip_end_angle) * 0.0425f, 0.0762f, std::sin(lip_end_angle) * 0.0425f);
		add_oriented_prism(furniture_mesh, lip_start, lip_end, 4, 0.004f, 0.004f, mug_colour * 1.05f, 1.0f);
	}
	// Handle as three short bars forming a C on side facing room
	glm::vec3 handle_top = mug_centre + glm::vec3(0.043f, 0.058f, 0.0f);
	glm::vec3 handle_outer_top = mug_centre + glm::vec3(0.066f, 0.052f, 0.0f);
	glm::vec3 handle_outer_bottom = mug_centre + glm::vec3(0.066f, 0.026f, 0.0f);
	glm::vec3 handle_bottom = mug_centre + glm::vec3(0.04f, 0.02f, 0.0f);
	add_oriented_prism(furniture_mesh, handle_top, handle_outer_top, 5, 0.006f, 0.006f, mug_colour, 1.0f);
	add_oriented_prism(furniture_mesh, handle_outer_top, handle_outer_bottom, 5, 0.006f, 0.006f, mug_colour, 1.0f);
	add_oriented_prism(furniture_mesh, handle_outer_bottom, handle_bottom, 5, 0.006f, 0.006f, mug_colour, 1.0f);
	// Desk lamp arm, shade is separate emissive mesh
	add_prism(furniture_mesh, glm::vec3(-0.88f, 0.765f, -1.78f), 8, 0.06f, 0.05f, 0.02f, glm::vec3(0.3f), 1.0f);
	add_oriented_prism(furniture_mesh, glm::vec3(-0.88f, 0.78f, -1.78f), glm::vec3(-0.9f, 1.12f, -1.74f), 4, 0.01f, 0.01f, glm::vec3(0.3f), 1.0f);
	add_oriented_prism(furniture_mesh, glm::vec3(-0.9f, 1.12f, -1.74f), glm::vec3(-0.95f, 1.13f, -1.62f), 4, 0.01f, 0.01f, glm::vec3(0.3f), 1.0f);

	// Chair pulled up to desk, back toward room
	glm::vec3 chair_colour(0.6f, 0.44f, 0.34f);
	add_box(furniture_mesh, glm::vec3(-1.32f, 0.45f, -1.05f), glm::vec3(0.2f, 0.025f, 0.19f), chair_colour, 1.0f);
	for (float leg_x : { -1.49f, -1.15f }) {
		for (float leg_z : { -1.21f, -0.89f }) {
			add_box(furniture_mesh, glm::vec3(leg_x, 0.22f, leg_z), glm::vec3(0.02f, 0.22f, 0.02f), dark_wood_colour, 1.0f);
		}
		add_box(furniture_mesh, glm::vec3(leg_x, 0.7f, -0.87f), glm::vec3(0.02f, 0.25f, 0.02f), dark_wood_colour, 1.0f);
	}
	add_box(furniture_mesh, glm::vec3(-1.32f, 0.82f, -0.87f), glm::vec3(0.18f, 0.08f, 0.015f), chair_colour, 1.0f);

	// Shelf and posters above desk
	add_box(furniture_mesh, glm::vec3(-1.4f, 1.5f, -1.8f), glm::vec3(0.42f, 0.02f, 0.09f), wood_colour, 1.0f);
	// Books packed side by side with no gaps, each with a pale band on its spine
	SeededRandom book_random(55U);
	for (float book_edge = -1.78f; book_edge < -1.25f;) {
		float book_width = book_random.next_range(0.04f, 0.065f);
		float book_height = book_random.next_range(0.15f, 0.24f);
		float book_centre = book_edge + book_width * 0.5f;
		glm::vec3 book_colour = glm::mix(glm::vec3(0.45f, 0.4f, 0.38f), glm::vec3(book_random.next_range(0.5f, 0.95f), book_random.next_range(0.4f, 0.8f), book_random.next_range(0.4f, 0.85f)), 0.6f);
		add_box(furniture_mesh, glm::vec3(book_centre, 1.52f + book_height * 0.5f, -1.8f), glm::vec3(book_width * 0.5f, book_height * 0.5f, 0.07f), book_colour, 1.0f);
		add_box(furniture_mesh, glm::vec3(book_centre, 1.52f + book_height * 0.82f, -1.729f), glm::vec3(book_width * 0.5f, 0.012f, 0.0015f), glm::mix(book_colour, glm::vec3(0.95f, 0.9f, 0.8f), 0.6f), 1.0f);
		add_box(furniture_mesh, glm::vec3(book_centre, 1.52f + book_height * 0.2f, -1.729f), glm::vec3(book_width * 0.5f, 0.006f, 0.0015f), glm::mix(book_colour, glm::vec3(0.95f, 0.9f, 0.8f), 0.6f), 1.0f);
		book_edge += book_width;
	}
	add_prism(furniture_mesh, glm::vec3(-1.1f, 1.52f, -1.8f), 8, 0.04f, 0.05f, 0.08f, glm::vec3(0.82f, 0.5f, 0.4f), 1.0f);
	add_prism(furniture_mesh, glm::vec3(-1.1f, 1.6f, -1.8f), 6, 0.06f, 0.0f, 0.1f, glm::vec3(0.4f, 0.6f, 0.4f), 1.0f);
	add_box(furniture_mesh, glm::vec3(-1.55f, 1.95f, -1.895f), glm::vec3(0.22f, 0.28f, 0.004f), glm::vec3(0.86f, 0.8f, 0.68f), 1.0f);
	add_oriented_prism(furniture_mesh, glm::vec3(-1.55f, 2.03f, -1.89f), glm::vec3(-1.55f, 2.03f, -1.886f), 12, 0.11f, 0.11f, glm::vec3(0.92f, 0.55f, 0.45f), 1.0f);
	// Poster detail, each layer sits a hair in front of one under it. Dark frame, night sky, stars, mountains and title lines
	for (float frame_side : { -1.0f, 1.0f }) {
		add_box(furniture_mesh, glm::vec3(-1.55f, 1.95f + frame_side * 0.29f, -1.8935f), glm::vec3(0.24f, 0.01f, 0.0065f), dark_wood_colour, 1.0f);
		add_box(furniture_mesh, glm::vec3(-1.55f + frame_side * 0.23f, 1.95f, -1.8935f), glm::vec3(0.01f, 0.28f, 0.0065f), dark_wood_colour, 1.0f);
	}
	add_box(furniture_mesh, glm::vec3(-1.55f, 2.0f, -1.8905f), glm::vec3(0.18f, 0.21f, 0.0008f), glm::vec3(0.2f, 0.25f, 0.42f), 1.0f);
	SeededRandom star_random(77U);
	for (int star_index = 0; star_index < 14; ++star_index) {
		glm::vec2 star_position(-1.55f + star_random.next_range(-0.16f, 0.16f), 2.0f + star_random.next_range(-0.1f, 0.19f));
		float distance_to_moon = glm::length(star_position - glm::vec2(-1.55f, 2.03f));
		if (distance_to_moon < 0.14f) continue;
		float star_size = star_random.next_range(0.003f, 0.006f);
		add_box(furniture_mesh, glm::vec3(star_position.x, star_position.y, -1.8875f), glm::vec3(star_size, star_size, 0.0005f), glm::vec3(0.98f, 0.94f, 0.7f), 1.0f);
	}
	add_double_sided_triangle(furniture_mesh, glm::vec3(-1.73f, 1.79f, -1.8855f), glm::vec3(-1.57f, 1.95f, -1.8855f), glm::vec3(-1.4f, 1.79f, -1.8855f), glm::vec3(0.16f, 0.22f, 0.32f));
	add_double_sided_triangle(furniture_mesh, glm::vec3(-1.62f, 1.79f, -1.8845f), glm::vec3(-1.46f, 1.99f, -1.8845f), glm::vec3(-1.37f, 1.79f, -1.8845f), glm::vec3(0.12f, 0.17f, 0.26f));
	add_double_sided_triangle(furniture_mesh, glm::vec3(-1.73f, 1.79f, -1.8835f), glm::vec3(-1.69f, 1.85f, -1.8835f), glm::vec3(-1.63f, 1.79f, -1.8835f), glm::vec3(0.08f, 0.12f, 0.2f));
	add_box(furniture_mesh, glm::vec3(-1.55f, 1.745f, -1.8895f), glm::vec3(0.11f, 0.01f, 0.0006f), glm::vec3(0.25f, 0.22f, 0.3f), 1.0f);
	add_box(furniture_mesh, glm::vec3(-1.55f, 1.712f, -1.8895f), glm::vec3(0.07f, 0.005f, 0.0006f), glm::vec3(0.45f, 0.4f, 0.45f), 1.0f);
	// Wall calendar with a picture, month bar, grid of days and a circled date, hung from two rings
	const glm::vec3 calendar_centre(-1.05f, 1.9f, -1.885f);
	add_box(furniture_mesh, calendar_centre, glm::vec3(0.13f, 0.17f, 0.004f), glm::vec3(0.96f, 0.94f, 0.88f), 1.0f);
	add_box(furniture_mesh, calendar_centre + glm::vec3(0.0f, 0.085f, 0.0045f), glm::vec3(0.115f, 0.065f, 0.0005f), glm::vec3(0.5f, 0.66f, 0.62f), 1.0f);
	add_double_sided_triangle(furniture_mesh, calendar_centre + glm::vec3(-0.1f, 0.02f, 0.0052f), calendar_centre + glm::vec3(-0.04f, 0.1f, 0.0052f), calendar_centre + glm::vec3(0.02f, 0.02f, 0.0052f), glm::vec3(0.3f, 0.45f, 0.45f));
	add_double_sided_triangle(furniture_mesh, calendar_centre + glm::vec3(-0.03f, 0.02f, 0.0054f), calendar_centre + glm::vec3(0.045f, 0.12f, 0.0054f), calendar_centre + glm::vec3(0.11f, 0.02f, 0.0054f), glm::vec3(0.22f, 0.36f, 0.4f));
	add_prism(furniture_mesh, calendar_centre + glm::vec3(0.07f, 0.12f, 0.0048f), 8, 0.016f, 0.016f, 0.0008f, glm::vec3(0.95f, 0.85f, 0.55f), 1.0f);
	add_box(furniture_mesh, calendar_centre + glm::vec3(0.0f, -0.003f, 0.0045f), glm::vec3(0.115f, 0.011f, 0.0005f), glm::vec3(0.72f, 0.3f, 0.28f), 1.0f);
	for (int day_row = 0; day_row < 5; ++day_row) {
		for (int day_column = 0; day_column < 7; ++day_column) {
			bool is_weekend = day_column >= 5;
			glm::vec3 day_colour = is_weekend ? glm::vec3(0.72f, 0.3f, 0.28f) : glm::vec3(0.35f, 0.32f, 0.34f);
			add_box(furniture_mesh, calendar_centre + glm::vec3(-0.099f + day_column * 0.033f, -0.04f - day_row * 0.026f, 0.0045f), glm::vec3(0.009f, 0.007f, 0.0005f), day_colour, 1.0f);
		}
	}
	// Circled date in red
	add_oriented_prism(furniture_mesh, calendar_centre + glm::vec3(0.033f, -0.092f, 0.0049f), calendar_centre + glm::vec3(0.033f, -0.092f, 0.0056f), 10, 0.016f, 0.016f, glm::vec3(0.8f, 0.25f, 0.25f), 1.0f);
	add_oriented_prism(furniture_mesh, calendar_centre + glm::vec3(0.033f, -0.092f, 0.0056f), calendar_centre + glm::vec3(0.033f, -0.092f, 0.0062f), 10, 0.012f, 0.012f, glm::vec3(0.96f, 0.94f, 0.88f), 1.0f);
	add_box(furniture_mesh, calendar_centre + glm::vec3(0.033f, -0.092f, 0.0066f), glm::vec3(0.009f, 0.007f, 0.0004f), glm::vec3(0.35f, 0.32f, 0.34f), 1.0f);
	for (float ring_side : { -1.0f, 1.0f }) {
		add_box(furniture_mesh, calendar_centre + glm::vec3(ring_side * 0.05f, 0.17f, 0.002f), glm::vec3(0.006f, 0.008f, 0.004f), glm::vec3(0.2f), 1.0f);
	}

	// Coat hook with tote bag between door and bed
	add_oriented_prism(furniture_mesh, glm::vec3(0.84f, 1.6f, -1.89f), glm::vec3(0.84f, 1.64f, -1.8f), 5, 0.012f, 0.012f, handle_colour, 1.0f);
	add_box(furniture_mesh, glm::vec3(0.84f, 1.36f, -1.84f), glm::vec3(0.09f, 0.17f, 0.025f), glm::vec3(0.88f, 0.82f, 0.7f), 1.0f);
	// Tote bag detail, two straps up to hook, folded top band, stitched front pocket, round print and stripes
	const glm::vec3 strap_colour(0.6f, 0.45f, 0.32f);
	add_oriented_prism(furniture_mesh, glm::vec3(0.79f, 1.53f, -1.84f), glm::vec3(0.835f, 1.605f, -1.835f), 5, 0.008f, 0.008f, strap_colour, 1.0f);
	add_oriented_prism(furniture_mesh, glm::vec3(0.89f, 1.53f, -1.84f), glm::vec3(0.845f, 1.605f, -1.835f), 5, 0.008f, 0.008f, strap_colour, 1.0f);
	add_box(furniture_mesh, glm::vec3(0.84f, 1.5f, -1.84f), glm::vec3(0.092f, 0.02f, 0.027f), glm::vec3(0.8f, 0.74f, 0.62f), 1.0f);
	add_box(furniture_mesh, glm::vec3(0.84f, 1.28f, -1.812f), glm::vec3(0.06f, 0.05f, 0.004f), glm::vec3(0.8f, 0.72f, 0.58f), 1.0f);
	add_box(furniture_mesh, glm::vec3(0.84f, 1.33f, -1.8075f), glm::vec3(0.06f, 0.002f, 0.001f), strap_colour, 1.0f);
	add_oriented_prism(furniture_mesh, glm::vec3(0.84f, 1.43f, -1.8145f), glm::vec3(0.84f, 1.43f, -1.8125f), 10, 0.04f, 0.04f, glm::vec3(0.35f, 0.55f, 0.55f), 1.0f);
	add_oriented_prism(furniture_mesh, glm::vec3(0.84f, 1.43f, -1.8125f), glm::vec3(0.84f, 1.43f, -1.8115f), 10, 0.022f, 0.022f, glm::vec3(0.9f, 0.8f, 0.6f), 1.0f);
	for (float stripe_height : { 1.2f, 1.225f }) {
		add_box(furniture_mesh, glm::vec3(0.84f, stripe_height, -1.8142f), glm::vec3(0.09f, 0.006f, 0.0005f), glm::vec3(0.35f, 0.55f, 0.55f), 1.0f);
	}

	// Single bed in back right corner: legs, frame, headboard, mattress, duvet, pillow, plush rabbit
	for (float leg_x : { 1.0f, 1.86f }) {
		for (float leg_z : { -1.84f, 0.0f }) {
			add_prism(furniture_mesh, glm::vec3(leg_x, 0.0f, leg_z), 6, 0.04f, 0.035f, 0.18f, dark_wood_colour, 1.0f);
		}
	}
	add_rounded_box(furniture_mesh, glm::vec3(1.43f, 0.25f, -0.92f), glm::vec3(0.47f, 0.07f, 0.98f), 0.03f, wood_colour);
	add_rounded_box(furniture_mesh, glm::vec3(1.43f, 0.6f, -1.86f), glm::vec3(0.47f, 0.28f, 0.035f), 0.035f, wood_colour);
	// Soft rounded mattress, then one duvet slab that drapes over its sides, a folded band and a puffy pillow
	add_rounded_box(furniture_mesh, glm::vec3(1.43f, 0.42f, -0.92f), glm::vec3(0.44f, 0.1f, 0.93f), 0.07f, glm::vec3(0.94f, 0.92f, 0.96f));
	add_rounded_box(furniture_mesh, glm::vec3(1.43f, 0.49f, -0.5f), glm::vec3(0.465f, 0.11f, 0.55f), 0.07f, glm::vec3(0.62f, 0.68f, 0.78f));
	add_rounded_box(furniture_mesh, glm::vec3(1.43f, 0.6f, -1.08f), glm::vec3(0.475f, 0.055f, 0.075f), 0.05f, glm::vec3(0.96f, 0.95f, 0.98f));
	add_rounded_box(furniture_mesh, glm::vec3(1.43f, 0.6f, -1.6f), glm::vec3(0.3f, 0.085f, 0.17f), 0.075f, glm::vec3(0.98f, 0.97f, 0.96f));
	// Plush rabbit sitting up facing room, built from smooth ellipsoids with a bow, snout, nose, eyes with highlights, cheeks, long ears, arms and feet
	glm::vec3 plush_colour(0.96f, 0.92f, 0.86f);
	glm::vec3 plush_light(1.0f, 0.97f, 0.93f);
	glm::vec3 plush_pink(0.93f, 0.66f, 0.7f);
	glm::vec3 plush_dark(0.14f, 0.1f, 0.1f);
	glm::vec3 bow_colour(0.8f, 0.3f, 0.36f);
	const glm::vec3 plush_base(1.12f, 0.6f, -1.3f);
	// Round body with a lighter belly patch and a wide head
	add_smooth_ellipsoid(furniture_mesh, ellipsoid_at(plush_base + glm::vec3(0.0f, 0.085f, 0.0f), glm::vec3(0.1f, 0.09f, 0.085f)), plush_colour, 10, 16);
	add_smooth_ellipsoid(furniture_mesh, ellipsoid_at(plush_base + glm::vec3(0.0f, 0.075f, 0.04f), glm::vec3(0.065f, 0.06f, 0.05f)), plush_light);
	add_smooth_ellipsoid(furniture_mesh, ellipsoid_at(plush_base + glm::vec3(0.0f, 0.19f, 0.01f), glm::vec3(0.098f, 0.082f, 0.085f)), plush_colour, 10, 16);
	// Snout, nose, eyes with highlights and soft cheeks
	add_smooth_ellipsoid(furniture_mesh, ellipsoid_at(plush_base + glm::vec3(0.0f, 0.172f, 0.072f), glm::vec3(0.04f, 0.03f, 0.03f)), plush_light);
	add_smooth_ellipsoid(furniture_mesh, ellipsoid_at(plush_base + glm::vec3(0.0f, 0.182f, 0.099f), glm::vec3(0.013f, 0.009f, 0.01f)), plush_pink, 6, 10);
	// Bow at neck
	add_smooth_ellipsoid(furniture_mesh, ellipsoid_at(plush_base + glm::vec3(0.0f, 0.113f, 0.086f), glm::vec3(0.011f, 0.011f, 0.01f)), bow_colour, 6, 10);
	for (float side_sign : { -1.0f, 1.0f }) {
		add_smooth_ellipsoid(furniture_mesh, ellipsoid_at(plush_base + glm::vec3(side_sign * 0.03f, 0.113f, 0.084f), glm::vec3(0.028f, 0.017f, 0.01f)), bow_colour * 0.95f, 6, 10);
		add_smooth_ellipsoid(furniture_mesh, ellipsoid_at(plush_base + glm::vec3(side_sign * 0.04f, 0.2f, 0.083f), glm::vec3(0.011f, 0.014f, 0.008f)), plush_dark, 6, 10);
		add_smooth_ellipsoid(furniture_mesh, ellipsoid_at(plush_base + glm::vec3(side_sign * 0.037f, 0.206f, 0.0895f), glm::vec3(0.004f, 0.004f, 0.003f)), glm::vec3(1.0f), 4, 8);
		add_smooth_ellipsoid(furniture_mesh, ellipsoid_at(plush_base + glm::vec3(side_sign * 0.068f, 0.172f, 0.062f), glm::vec3(0.02f, 0.014f, 0.011f)), glm::mix(plush_colour, plush_pink, 0.55f), 6, 10);
		// Arm resting against front of body, ending in a paw
		add_smooth_ellipsoid(furniture_mesh, along_line_transform(plush_base + glm::vec3(side_sign * 0.095f, 0.135f, 0.0f), plush_base + glm::vec3(side_sign * 0.08f, 0.05f, 0.07f), glm::vec3(1.0f, 0.0f, 0.0f), 0.03f, 0.03f), plush_colour, 8, 12);
		add_smooth_ellipsoid(furniture_mesh, ellipsoid_at(plush_base + glm::vec3(side_sign * 0.08f, 0.055f, 0.075f), glm::vec3(0.024f, 0.022f, 0.024f)), plush_light, 6, 10);
		// Foot with pink pad
		add_smooth_ellipsoid(furniture_mesh, ellipsoid_at(plush_base + glm::vec3(side_sign * 0.055f, 0.026f, 0.065f), glm::vec3(0.036f, 0.026f, 0.06f)), plush_colour, 8, 12);
		add_smooth_ellipsoid(furniture_mesh, ellipsoid_at(plush_base + glm::vec3(side_sign * 0.055f, 0.028f, 0.115f), glm::vec3(0.018f, 0.018f, 0.009f)), plush_pink, 6, 10);
		// Long ear as a flat rounded leaf with a pink inside, right ear stands up and left ear flops outward
		glm::vec3 ear_base = plush_base + glm::vec3(side_sign * 0.045f, 0.245f, -0.005f);
		glm::vec3 ear_tip = side_sign > 0.0f ? plush_base + glm::vec3(0.07f, 0.4f, -0.03f) : plush_base + glm::vec3(-0.15f, 0.34f, -0.03f);
		add_smooth_ellipsoid(furniture_mesh, along_line_transform(ear_base, ear_tip, glm::vec3(0.0f, 0.0f, 1.0f), 0.012f, 0.03f), plush_colour, 8, 12);
		add_smooth_ellipsoid(furniture_mesh, along_line_transform(ear_base + glm::vec3(0.0f, 0.0f, 0.007f) + (ear_tip - ear_base) * 0.1f, ear_tip + glm::vec3(0.0f, 0.0f, 0.007f) - (ear_tip - ear_base) * 0.12f, glm::vec3(0.0f, 0.0f, 1.0f), 0.008f, 0.018f), plush_pink, 8, 12);
	}
	// Round fluffy tail
	add_smooth_ellipsoid(furniture_mesh, ellipsoid_at(plush_base + glm::vec3(0.0f, 0.045f, -0.095f), glm::vec3(0.04f, 0.04f, 0.04f)), plush_light, 8, 12);
	// Clock on back wall above bed, shelf on right wall above bed
	// Clock with dark rim and hour ticks
	add_oriented_prism(furniture_mesh, glm::vec3(1.43f, 1.75f, -1.9f), glm::vec3(1.43f, 1.75f, -1.865f), 16, 0.145f, 0.145f, dark_wood_colour, 1.0f);
	add_oriented_prism(furniture_mesh, glm::vec3(1.43f, 1.75f, -1.9f), glm::vec3(1.43f, 1.75f, -1.86f), 12, 0.13f, 0.13f, glm::vec3(0.96f, 0.95f, 0.92f), 1.0f);
	add_oriented_prism(furniture_mesh, glm::vec3(1.43f, 1.75f, -1.86f), glm::vec3(1.43f, 1.75f, -1.855f), 12, 0.11f, 0.11f, glm::vec3(0.98f, 0.98f, 0.97f), 1.0f);
	for (int tick_index = 0; tick_index < 12; ++tick_index) {
		float tick_angle = full_turn_radians * tick_index / 12.0f;
		float tick_length = tick_index % 3 == 0 ? 0.018f : 0.009f;
		glm::vec3 tick_outer(1.43f + std::sin(tick_angle) * 0.1f, 1.75f + std::cos(tick_angle) * 0.1f, -1.8535f);
		glm::vec3 tick_inner(1.43f + std::sin(tick_angle) * (0.1f - tick_length), 1.75f + std::cos(tick_angle) * (0.1f - tick_length), -1.8535f);
		add_oriented_prism(furniture_mesh, tick_inner, tick_outer, 4, 0.0025f, 0.0025f, glm::vec3(0.2f), 1.0f);
	}
	add_box(furniture_mesh, glm::vec3(1.43f, 1.79f, -1.85f), glm::vec3(0.006f, 0.045f, 0.003f), glm::vec3(0.2f), 1.0f);
	add_box(furniture_mesh, glm::vec3(1.46f, 1.75f, -1.85f), glm::vec3(0.03f, 0.006f, 0.003f), glm::vec3(0.2f), 1.0f);
	add_box(furniture_mesh, glm::vec3(1.8f, 1.35f, -0.9f), glm::vec3(0.1f, 0.02f, 0.4f), wood_colour, 1.0f);
	add_prism(furniture_mesh, glm::vec3(1.8f, 1.37f, -1.15f), 8, 0.05f, 0.06f, 0.08f, glm::vec3(0.82f, 0.5f, 0.4f), 1.0f);
	add_prism(furniture_mesh, glm::vec3(1.8f, 1.45f, -1.15f), 6, 0.06f, 0.0f, 0.1f, glm::vec3(0.4f, 0.6f, 0.4f), 1.0f);
	add_prism(furniture_mesh, glm::vec3(1.8f, 1.37f, -0.8f), 8, 0.03f, 0.03f, 0.07f, glm::vec3(0.95f, 0.92f, 0.85f), 1.0f);
	add_box(furniture_mesh, glm::vec3(1.8f, 1.42f, -0.6f), glm::vec3(0.015f, 0.05f, 0.05f), glm::vec3(0.7f, 0.78f, 0.86f), 1.0f);

	// Dresser on right wall with four drawers, mirror frame above, things on top
	glm::vec3 dresser_colour(0.9f, 0.86f, 0.8f);
	add_box(furniture_mesh, glm::vec3(1.7f, 0.42f, 0.9f), glm::vec3(0.2f, 0.37f, 0.45f), dresser_colour, 1.0f);
	add_box(furniture_mesh, glm::vec3(1.68f, 0.8f, 0.9f), glm::vec3(0.23f, 0.02f, 0.48f), wood_colour, 1.0f);
	for (int drawer_row = 0; drawer_row < 2; ++drawer_row) {
		for (int drawer_column = 0; drawer_column < 2; ++drawer_column) {
			float drawer_y = 0.24f + drawer_row * 0.34f;
			float drawer_z = 0.69f + drawer_column * 0.42f;
			add_box(furniture_mesh, glm::vec3(1.495f, drawer_y, drawer_z), glm::vec3(0.01f, 0.15f, 0.19f), dresser_colour * 1.04f, 1.0f);
			add_knob(glm::vec3(1.49f, drawer_y, drawer_z), glm::vec3(-1.0f, 0.0f, 0.0f));
		}
	}
	add_box(furniture_mesh, glm::vec3(1.89f, 1.35f, 0.9f), glm::vec3(0.012f, 0.38f, 0.32f), wood_colour, 1.0f);
	add_prism(furniture_mesh, glm::vec3(1.72f, 0.82f, 0.6f), 10, 0.08f, 0.07f, 0.05f, glm::vec3(0.75f, 0.82f, 0.8f), 1.0f);
	add_prism(furniture_mesh, glm::vec3(1.74f, 0.82f, 1.2f), 6, 0.025f, 0.025f, 0.11f, glm::vec3(0.88f, 0.75f, 0.85f), 1.0f);

	// Plant in front right corner
	glm::vec3 plant_centre(1.65f, 0.0f, 1.65f);
	add_prism(furniture_mesh, plant_centre, 10, 0.14f, 0.18f, 0.3f, glm::vec3(0.82f, 0.5f, 0.4f), 1.0f);
	add_prism(furniture_mesh, plant_centre + glm::vec3(0.0f, 0.3f, 0.0f), 10, 0.2f, 0.2f, 0.04f, glm::vec3(0.76f, 0.45f, 0.36f), 1.0f);
	SeededRandom leaf_random(66U);
	for (int leaf_index = 0; leaf_index < 10; ++leaf_index) {
		float leaf_angle = full_turn_radians * leaf_index / 10.0f + leaf_random.next_range(-0.2f, 0.2f);
		glm::vec3 leaf_direction(std::cos(leaf_angle), 0.0f, std::sin(leaf_angle));
		glm::vec3 leaf_side(-leaf_direction.z, 0.0f, leaf_direction.x);
		glm::vec3 leaf_base = plant_centre + glm::vec3(0.0f, 0.33f, 0.0f);
		float leaf_reach = leaf_random.next_range(0.2f, 0.35f);
		glm::vec3 leaf_bend = leaf_base + leaf_direction * leaf_reach * 0.5f + glm::vec3(0.0f, leaf_random.next_range(0.3f, 0.45f), 0.0f);
		glm::vec3 leaf_tip = leaf_base + leaf_direction * leaf_reach + glm::vec3(0.0f, leaf_random.next_range(0.15f, 0.3f), 0.0f);
		glm::vec3 leaf_colour = glm::vec3(0.36f, 0.58f, 0.36f) * leaf_random.next_range(0.85f, 1.1f);
		add_double_sided_triangle(furniture_mesh, leaf_base - leaf_side * 0.03f, leaf_base + leaf_side * 0.03f, leaf_bend + leaf_side * 0.06f, leaf_colour);
		add_double_sided_triangle(furniture_mesh, leaf_base - leaf_side * 0.03f, leaf_bend + leaf_side * 0.06f, leaf_bend - leaf_side * 0.06f, leaf_colour);
		add_double_sided_triangle(furniture_mesh, leaf_bend - leaf_side * 0.06f, leaf_bend + leaf_side * 0.06f, leaf_tip, leaf_colour * 1.1f);
	}

	// Wardrobe on front wall, doors face into room
	glm::vec3 wardrobe_colour(0.72f, 0.6f, 0.5f);
	add_box(furniture_mesh, glm::vec3(-1.35f, 1.02f, 1.65f), glm::vec3(0.55f, 0.95f, 0.25f), wardrobe_colour, 1.0f);
	add_box(furniture_mesh, glm::vec3(-1.35f, 2.0f, 1.65f), glm::vec3(0.58f, 0.035f, 0.27f), wardrobe_colour * 0.9f, 1.0f);
	add_box(furniture_mesh, glm::vec3(-1.35f, 0.05f, 1.65f), glm::vec3(0.52f, 0.05f, 0.23f), dark_wood_colour, 1.0f);
	for (float door_x : { -1.62f, -1.08f }) {
		add_box(furniture_mesh, glm::vec3(door_x, 1.15f, 1.395f), glm::vec3(0.26f, 0.75f, 0.01f), wardrobe_colour * 1.06f, 1.0f);
		add_box(furniture_mesh, glm::vec3(door_x, 1.15f, 1.385f), glm::vec3(0.2f, 0.65f, 0.005f), wardrobe_colour * 0.98f, 1.0f);
	}
	add_knob(glm::vec3(-1.41f, 1.1f, 1.38f), glm::vec3(0.0f, 0.0f, -1.0f));
	add_knob(glm::vec3(-1.29f, 1.1f, 1.38f), glm::vec3(0.0f, 0.0f, -1.0f));
	add_box(furniture_mesh, glm::vec3(-1.35f, 0.24f, 1.395f), glm::vec3(0.52f, 0.12f, 0.01f), wardrobe_colour * 1.04f, 1.0f);
	add_box(furniture_mesh, glm::vec3(-1.35f, 0.24f, 1.38f), glm::vec3(0.1f, 0.015f, 0.01f), handle_colour, 1.0f);
	add_box(furniture_mesh, glm::vec3(-1.55f, 2.16f, 1.68f), glm::vec3(0.2f, 0.12f, 0.18f), glm::vec3(0.78f, 0.66f, 0.5f), 1.0f);

	// Low bookshelf in middle of front wall, laundry basket beside it
	add_box(furniture_mesh, glm::vec3(0.0f, 0.55f, 1.88f), glm::vec3(0.5f, 0.55f, 0.02f), dark_wood_colour, 1.0f);
	for (float panel_x : { -0.49f, 0.49f }) {
		add_box(furniture_mesh, glm::vec3(panel_x, 0.55f, 1.78f), glm::vec3(0.02f, 0.55f, 0.11f), wood_colour, 1.0f);
	}
	for (float shelf_height : { 0.04f, 0.5f, 1.08f }) {
		add_box(furniture_mesh, glm::vec3(0.0f, shelf_height, 1.78f), glm::vec3(0.48f, 0.02f, 0.11f), wood_colour, 1.0f);
		if (shelf_height > 1.0f) continue;
		// Same packed books as above desk, side by side with a pale band on each spine
		for (float book_edge = -0.46f; book_edge < 0.42f;) {
			float book_width = book_random.next_range(0.04f, 0.065f);
			float book_height = book_random.next_range(0.2f, 0.34f);
			float book_centre = book_edge + book_width * 0.5f;
			glm::vec3 book_colour = glm::mix(glm::vec3(0.45f, 0.4f, 0.38f), glm::vec3(book_random.next_range(0.5f, 0.95f), book_random.next_range(0.4f, 0.8f), book_random.next_range(0.4f, 0.85f)), 0.6f);
			glm::vec3 band_colour = glm::mix(book_colour, glm::vec3(0.95f, 0.9f, 0.8f), 0.6f);
			float book_base = shelf_height + 0.02f;
			add_box(furniture_mesh, glm::vec3(book_centre, book_base + book_height * 0.5f, 1.76f), glm::vec3(book_width * 0.5f, book_height * 0.5f, 0.08f), book_colour, 1.0f);
			add_box(furniture_mesh, glm::vec3(book_centre, book_base + book_height * 0.82f, 1.679f), glm::vec3(book_width * 0.5f, 0.012f, 0.0015f), band_colour, 1.0f);
			add_box(furniture_mesh, glm::vec3(book_centre, book_base + book_height * 0.2f, 1.679f), glm::vec3(book_width * 0.5f, 0.006f, 0.0015f), band_colour, 1.0f);
			book_edge += book_width;
		}
	}
	add_prism(furniture_mesh, glm::vec3(0.0f, 1.1f, 1.78f), 8, 0.05f, 0.06f, 0.1f, glm::vec3(0.6f, 0.7f, 0.75f), 1.0f);
	add_prism(furniture_mesh, glm::vec3(0.85f, 0.0f, 1.65f), 10, 0.16f, 0.2f, 0.4f, glm::vec3(0.78f, 0.7f, 0.55f), 1.0f);
	add_prism(furniture_mesh, glm::vec3(0.85f, 0.4f, 1.65f), 10, 0.19f, 0.11f, 0.07f, glm::vec3(0.62f, 0.66f, 0.74f), 1.0f);

	// Window frame, sill with cactus, cross bars, rail, curtains, radiator, floor cushion
	add_box(furniture_mesh, glm::vec3(-1.86f, window_bottom - 0.02f, 0.55f), glm::vec3(0.08f, 0.03f, 0.68f), painted_white, 1.0f);
	// Frame bars stand proud of wall face at x = -1.9, so no face shares its plane
	add_box(furniture_mesh, glm::vec3(-1.9f, window_top, 0.55f), glm::vec3(0.04f, 0.04f, 0.62f), painted_white, 1.0f);
	add_box(furniture_mesh, glm::vec3(-1.9f, (window_bottom + window_top) * 0.5f, window_z_start), glm::vec3(0.04f, 0.49f, 0.04f), painted_white, 1.0f);
	add_box(furniture_mesh, glm::vec3(-1.9f, (window_bottom + window_top) * 0.5f, window_z_end), glm::vec3(0.04f, 0.49f, 0.04f), painted_white, 1.0f);
	add_box(furniture_mesh, glm::vec3(-1.94f, (window_bottom + window_top) * 0.5f, 0.55f), glm::vec3(0.02f, 0.45f, 0.02f), painted_white, 1.0f);
	add_box(furniture_mesh, glm::vec3(-1.94f, (window_bottom + window_top) * 0.5f, 0.55f), glm::vec3(0.02f, 0.02f, 0.55f), painted_white, 1.0f);
	add_prism(furniture_mesh, glm::vec3(-1.85f, window_bottom + 0.01f, 0.9f), 8, 0.04f, 0.05f, 0.07f, glm::vec3(0.82f, 0.5f, 0.4f), 1.0f);
	add_prism(furniture_mesh, glm::vec3(-1.85f, window_bottom + 0.08f, 0.9f), 8, 0.03f, 0.0f, 0.1f, glm::vec3(0.42f, 0.56f, 0.4f), 1.0f);
	add_oriented_prism(furniture_mesh, glm::vec3(-1.82f, 1.95f, -0.35f), glm::vec3(-1.82f, 1.95f, 1.45f), 6, 0.015f, 0.015f, glm::vec3(0.3f, 0.26f, 0.24f), 1.0f);
	for (float curtain_z : { -0.2f, 1.3f }) {
		// Folds made from a zigzag of narrow quads
		for (int fold_index = 0; fold_index < 4; ++fold_index) {
			float fold_start = curtain_z - 0.16f + fold_index * 0.08f;
			float fold_depth = (fold_index % 2 == 0) ? 0.0f : 0.05f;
			glm::vec3 top_a(-1.8f - fold_depth, 1.93f, fold_start);
			glm::vec3 top_b(-1.8f - 0.05f + fold_depth, 1.93f, fold_start + 0.08f);
			glm::vec3 curtain_colour = glm::vec3(0.55f, 0.6f, 0.75f) * (fold_index % 2 == 0 ? 1.0f : 0.88f);
			add_flat_quad_corners(furniture_mesh, top_a - glm::vec3(0.0f, 1.2f, 0.0f), top_b - glm::vec3(0.0f, 1.2f, 0.0f), top_b, top_a, curtain_colour, 1.0f);
		}
	}
	add_box(furniture_mesh, glm::vec3(-1.86f, 0.42f, 0.55f), glm::vec3(0.03f, 0.23f, 0.45f), painted_white * 0.95f, 1.0f);
	for (float fin_z = 0.14f; fin_z < 0.98f; fin_z += 0.08f) {
		add_box(furniture_mesh, glm::vec3(-1.82f, 0.42f, fin_z), glm::vec3(0.02f, 0.22f, 0.015f), painted_white, 1.0f);
	}
	add_prism(furniture_mesh, glm::vec3(-1.3f, 0.0f, 0.55f), 8, 0.28f, 0.26f, 0.13f, glm::vec3(0.88f, 0.72f, 0.45f), 1.0f);
	add_prism(furniture_mesh, glm::vec3(-1.3f, 0.13f, 0.55f), 8, 0.26f, 0.05f, 0.03f, glm::vec3(0.82f, 0.66f, 0.42f), 1.0f);

	// Small round ceiling shade, switched off
	add_prism(furniture_mesh, glm::vec3(0.0f, room_height - 0.15f, 0.0f), 6, 0.015f, 0.015f, 0.15f, glm::vec3(0.9f), 1.0f);
	add_prism(furniture_mesh, glm::vec3(0.0f, room_height - 0.22f, 0.0f), 12, 0.2f, 0.1f, 0.07f, glm::vec3(0.96f, 0.94f, 0.9f), 1.0f);
	return furniture_mesh;
}

MeshData build_house_mirror()
{
	MeshData mirror_mesh;
	add_box(mirror_mesh, glm::vec3(1.876f, 1.35f, 0.9f), glm::vec3(0.006f, 0.34f, 0.28f), glm::vec3(0.72f, 0.78f, 0.84f), 1.0f);
	return mirror_mesh;
}

MeshData build_house_rug()
{
	MeshData rug_mesh;
	MeshData unit_quad;
	add_flat_quad(unit_quad, glm::vec3(0.0f), glm::vec2(0.5f, 0.5f), glm::vec3(1.0f), 1.0f);
	// Rug uv spans whole texture once
	for (MeshVertex &quad_vertex : unit_quad.vertices) {
		quad_vertex.texture_coordinate = glm::vec2(quad_vertex.position.x + 0.5f, quad_vertex.position.z + 0.5f);
	}
	rug_mesh.append_mesh(unit_quad, glm::scale(glm::translate(glm::mat4(1.0f), glm::vec3(-0.15f, 0.012f, -0.05f)), glm::vec3(1.6f, 1.0f, 1.3f)));
	return rug_mesh;
}

// Desk lamp shade, glows warm
MeshData build_house_lamp_shade()
{
	MeshData shade_mesh;
	add_oriented_prism(shade_mesh, glm::vec3(-0.95f, 1.14f, -1.64f), glm::vec3(-0.97f, 1.04f, -1.58f), 10, 0.035f, 0.09f, glm::vec3(1.0f, 0.88f, 0.66f), 1.0f);
	return shade_mesh;
}

// CRT picture, texture holds a small retro desktop
MeshData build_computer_screen()
{
	MeshData screen_mesh;
	MeshData screen_box;
	add_box(screen_box, glm::vec3(-1.32f, 1.19f, -1.558f), glm::vec3(0.155f, 0.12f, 0.003f), glm::vec3(1.0f), 1.0f);
	for (MeshVertex &screen_vertex : screen_box.vertices) {
		screen_vertex.texture_coordinate = glm::vec2((screen_vertex.position.x + 1.475f) / 0.31f, (screen_vertex.position.y - 1.07f) / 0.24f);
	}
	screen_mesh.append_mesh(screen_box, glm::mat4(1.0f));
	return screen_mesh;
}

// Door origin sits at centre of opening on ground, opening faces along z
MeshData build_door_frame()
{
	MeshData frame_mesh;
	glm::vec3 frame_colour(1.0f, 0.95f, 0.85f);
	// Posts, lintel with a small cornice, and a step under threshold
	add_box(frame_mesh, glm::vec3(-0.6f, 1.1f, 0.0f), glm::vec3(0.07f, 1.1f, 0.125f), frame_colour, 1.0f);
	add_box(frame_mesh, glm::vec3(0.6f, 1.1f, 0.0f), glm::vec3(0.07f, 1.1f, 0.125f), frame_colour, 1.0f);
	// Lintel reaches a little below wall above door, so their undersides never share a plane
	add_box(frame_mesh, glm::vec3(0.0f, 2.215f, 0.0f), glm::vec3(0.67f, 0.075f, 0.125f), frame_colour, 1.0f);
	add_box(frame_mesh, glm::vec3(0.0f, 2.33f, 0.0f), glm::vec3(0.75f, 0.04f, 0.15f), frame_colour * 0.95f, 1.0f);
	add_box(frame_mesh, glm::vec3(0.0f, 0.03f, 0.05f), glm::vec3(0.72f, 0.03f, 0.2f), frame_colour * 0.9f, 1.0f);
	return frame_mesh;
}

// Leaf hinges at its own origin, extends along +x
MeshData build_door_leaf()
{
	MeshData leaf_mesh;
	MeshData leaf_box;
	add_box(leaf_box, glm::vec3(0.53f, 1.075f, 0.0f), glm::vec3(0.53f, 1.075f, 0.035f), glm::vec3(1.0f), 1.0f);
	// Door texture spans leaf once, front and back
	for (MeshVertex &leaf_vertex : leaf_box.vertices) {
		leaf_vertex.texture_coordinate = glm::vec2(leaf_vertex.position.x / 1.06f, leaf_vertex.position.y / 2.15f);
	}
	leaf_mesh.append_mesh(leaf_box, glm::mat4(1.0f));
	// Four raised panels on each face
	for (float face_sign : { -1.0f, 1.0f }) {
		for (float panel_x : { 0.3f, 0.76f }) {
			for (float panel_y : { 0.55f, 1.55f }) {
				add_box(leaf_mesh, glm::vec3(panel_x, panel_y, face_sign * 0.04f), glm::vec3(0.17f, 0.38f, 0.008f), glm::vec3(0.93f, 0.92f, 0.97f), 1.0f);
			}
		}
	}
	// Round knobs on both sides
	add_oriented_prism(leaf_mesh, glm::vec3(0.92f, 1.0f, 0.035f), glm::vec3(0.92f, 1.0f, 0.1f), 8, 0.012f, 0.012f, glm::vec3(0.9f, 0.75f, 0.35f), 1.0f);
	add_oriented_prism(leaf_mesh, glm::vec3(0.92f, 1.0f, 0.09f), glm::vec3(0.92f, 1.0f, 0.12f), 8, 0.04f, 0.035f, glm::vec3(0.95f, 0.8f, 0.35f), 1.0f);
	add_oriented_prism(leaf_mesh, glm::vec3(0.92f, 1.0f, -0.035f), glm::vec3(0.92f, 1.0f, -0.1f), 8, 0.012f, 0.012f, glm::vec3(0.9f, 0.75f, 0.35f), 1.0f);
	add_oriented_prism(leaf_mesh, glm::vec3(0.92f, 1.0f, -0.09f), glm::vec3(0.92f, 1.0f, -0.12f), 8, 0.04f, 0.035f, glm::vec3(0.95f, 0.8f, 0.35f), 1.0f);
	return leaf_mesh;
}

MeshData build_door_light_plane()
{
	MeshData light_mesh;
	// Two sided black panel, doorway opens onto darkness
	MeshData panel;
	add_flat_quad(panel, glm::vec3(0.0f), glm::vec2(0.53f, 1.075f), glm::vec3(0.0f), 1.0f);
	glm::mat4 stand_up = glm::rotate(glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 1.075f, -0.02f)), 1.5707963f, glm::vec3(1.0f, 0.0f, 0.0f));
	light_mesh.append_mesh(panel, stand_up);
	light_mesh.append_mesh(panel, glm::rotate(stand_up, 3.14159265f, glm::vec3(1.0f, 0.0f, 0.0f)));
	return light_mesh;
}

// Sky world props, built from boxes so they read as low poly blocks

MeshData build_empty_door_frame()
{
	MeshData frame_mesh;
	glm::vec3 frame_colour(0.16f, 0.28f, 0.52f);
	add_box(frame_mesh, glm::vec3(-0.62f, 1.25f, 0.0f), glm::vec3(0.05f, 1.25f, 0.05f), frame_colour, 1.0f);
	add_box(frame_mesh, glm::vec3(0.62f, 1.25f, 0.0f), glm::vec3(0.05f, 1.25f, 0.05f), frame_colour, 1.0f);
	add_box(frame_mesh, glm::vec3(0.0f, 2.5f, 0.0f), glm::vec3(0.67f, 0.05f, 0.05f), frame_colour, 1.0f);
	return frame_mesh;
}

MeshData build_outside_ground()
{
	MeshData ground_mesh;
	// Dark yard beyond bedroom window, gently rising toward distance so tree line sits on a slope
	add_flat_quad(ground_mesh, glm::vec3(-16.0f, -0.05f, 0.0f), glm::vec2(14.0f, 30.0f), glm::vec3(0.16f, 0.1f, 0.1f), 0.5f);
	add_flat_quad_corners(ground_mesh, glm::vec3(-30.0f, -0.05f, 30.0f), glm::vec3(-30.0f, -0.05f, -30.0f), glm::vec3(-60.0f, 4.0f, -30.0f), glm::vec3(-60.0f, 4.0f, 30.0f), glm::vec3(0.12f, 0.07f, 0.08f), 0.5f);
	return ground_mesh;
}

}

