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
}

namespace prop_meshes {
// Small night bedroom, x and z in [-2, 2], ceiling at 2.5, door in back wall (z = -2), window in left wall (x = -2)
namespace {
const float room_half_size = 2.0f;
const float room_height = 2.5f;
const float wall_half_thickness = 0.1f;
const float door_half_width = 0.6f;
const float door_height = 2.15f;
const float window_z_start = 0.0f, window_z_end = 1.1f, window_bottom = 0.85f, window_top = 1.75f;
}

// Door origin sits at centre of opening on ground, opening faces along z
MeshData build_door_frame()
{
	MeshData frame_mesh;
	glm::vec3 frame_colour(1.0f, 0.95f, 0.85f);
	// Posts, lintel with a small cornice, and a step under threshold
	add_box(frame_mesh, glm::vec3(-0.6f, 1.1f, 0.0f), glm::vec3(0.07f, 1.1f, 0.1f), frame_colour, 1.0f);
	add_box(frame_mesh, glm::vec3(0.6f, 1.1f, 0.0f), glm::vec3(0.07f, 1.1f, 0.1f), frame_colour, 1.0f);
	add_box(frame_mesh, glm::vec3(0.0f, 2.22f, 0.0f), glm::vec3(0.67f, 0.07f, 0.1f), frame_colour, 1.0f);
	add_box(frame_mesh, glm::vec3(0.0f, 2.33f, 0.0f), glm::vec3(0.75f, 0.04f, 0.13f), frame_colour * 0.95f, 1.0f);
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
	// Two sided panel that fills door opening with light once open
	MeshData panel;
	add_flat_quad(panel, glm::vec3(0.0f), glm::vec2(0.53f, 1.075f), glm::vec3(1.0f, 0.97f, 0.92f), 1.0f);
	glm::mat4 stand_up = glm::rotate(glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 1.075f, -0.02f)), 1.5707963f, glm::vec3(1.0f, 0.0f, 0.0f));
	light_mesh.append_mesh(panel, stand_up);
	light_mesh.append_mesh(panel, glm::rotate(stand_up, 3.14159265f, glm::vec3(1.0f, 0.0f, 0.0f)));
	return light_mesh;
}
}
