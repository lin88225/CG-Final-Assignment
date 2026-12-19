#include "bounding_volume_hierarchy.h"

#include <algorithm>
#include <cmath>

namespace {

const int bin_count = 12;
const uint32_t leaf_triangle_limit = 4;

struct AxisAlignedBox {
	glm::vec3 minimum_corner = glm::vec3(1e30f);
	glm::vec3 maximum_corner = glm::vec3(-1e30f);

	void grow(glm::vec3 point)
	{
		minimum_corner = glm::min(minimum_corner, point);
		maximum_corner = glm::max(maximum_corner, point);
	}
	void grow(const AxisAlignedBox &other_box)
	{
		if (other_box.minimum_corner.x > other_box.maximum_corner.x) return;
		grow(other_box.minimum_corner);
		grow(other_box.maximum_corner);
	}
	float surface_area() const
	{
		glm::vec3 extent = maximum_corner - minimum_corner;
		if (extent.x < 0.0f) return 0.0f;
		return 2.0f * (extent.x * extent.y + extent.y * extent.z + extent.z * extent.x);
	}
};

AxisAlignedBox triangle_box(const TracerTriangle &triangle)
{
	AxisAlignedBox box;
	box.grow(triangle.vertex_a);
	box.grow(triangle.vertex_a + triangle.edge_ab);
	box.grow(triangle.vertex_a + triangle.edge_ac);
	return box;
}

// Slab test, returns entry distance or 1e30 on miss
inline float intersect_box(const TracerRay &ray, glm::vec3 bounds_minimum, glm::vec3 bounds_maximum, float maximum_distance)
{
	glm::vec3 near_planes = (bounds_minimum - ray.origin) * ray.inverse_direction;
	glm::vec3 far_planes = (bounds_maximum - ray.origin) * ray.inverse_direction;
	glm::vec3 entry_planes = glm::min(near_planes, far_planes);
	glm::vec3 exit_planes = glm::max(near_planes, far_planes);
	float entry_distance = std::max(std::max(entry_planes.x, entry_planes.y), std::max(entry_planes.z, 0.0f));
	float exit_distance = std::min(std::min(exit_planes.x, exit_planes.y), std::min(exit_planes.z, maximum_distance));
	return entry_distance <= exit_distance ? entry_distance : 1e30f;
}

// Moller Trumbore, both faces count as hits
inline bool intersect_triangle(const TracerRay &ray, const TracerTriangle &triangle, float &hit_distance, float &hit_u, float &hit_v)
{
	glm::vec3 perpendicular = glm::cross(ray.direction, triangle.edge_ac);
	float determinant = glm::dot(triangle.edge_ab, perpendicular);
	if (std::fabs(determinant) < 1e-9f) return false;
	float inverse_determinant = 1.0f / determinant;
	glm::vec3 origin_offset = ray.origin - triangle.vertex_a;
	hit_u = glm::dot(origin_offset, perpendicular) * inverse_determinant;
	if (hit_u < 0.0f || hit_u > 1.0f) return false;
	glm::vec3 cross_offset = glm::cross(origin_offset, triangle.edge_ab);
	hit_v = glm::dot(ray.direction, cross_offset) * inverse_determinant;
	if (hit_v < 0.0f || hit_u + hit_v > 1.0f) return false;
	hit_distance = glm::dot(triangle.edge_ac, cross_offset) * inverse_determinant;
	return hit_distance > 1e-4f;
}

}

void BoundingVolumeHierarchy::build(std::vector<TracerTriangle> source_triangles)
{
	triangles = std::move(source_triangles);
	nodes.clear();
	if (triangles.empty()) {
		return;
	}
	nodes.reserve(triangles.size() * 2);
	std::vector<glm::vec3> centroids(triangles.size());
	for (size_t triangle_index = 0; triangle_index < triangles.size(); ++triangle_index) {
		const TracerTriangle &triangle = triangles[triangle_index];
		centroids[triangle_index] = triangle.vertex_a + (triangle.edge_ab + triangle.edge_ac) * (1.0f / 3.0f);
	}
	BvhNode root_node;
	root_node.first_index = 0;
	root_node.triangle_count = static_cast<uint32_t>(triangles.size());
	nodes.push_back(root_node);
	update_bounds(0);
	subdivide(0, centroids, 0);
}

void BoundingVolumeHierarchy::update_bounds(uint32_t node_index)
{
	BvhNode &node = nodes[node_index];
	AxisAlignedBox node_box;
	for (uint32_t offset = 0; offset < node.triangle_count; ++offset) {
		node_box.grow(triangle_box(triangles[node.first_index + offset]));
	}
	node.bounds_minimum = node_box.minimum_corner;
	node.bounds_maximum = node_box.maximum_corner;
}

void BoundingVolumeHierarchy::subdivide(uint32_t node_index, std::vector<glm::vec3> &centroids, int depth)
{
	BvhNode node = nodes[node_index];
	if (node.triangle_count <= leaf_triangle_limit || depth > 40) {
		return;
	}

	// Centroid bounds decide bin placement
	AxisAlignedBox centroid_box;
	for (uint32_t offset = 0; offset < node.triangle_count; ++offset) {
		centroid_box.grow(centroids[node.first_index + offset]);
	}

	float best_cost = 1e30f;
	int best_axis = -1;
	int best_split_bin = -1;
	for (int axis = 0; axis < 3; ++axis) {
		float axis_minimum = centroid_box.minimum_corner[axis];
		float axis_extent = centroid_box.maximum_corner[axis] - axis_minimum;
		if (axis_extent < 1e-6f) continue;
		AxisAlignedBox bin_boxes[bin_count];
		uint32_t bin_counts[bin_count] = {};
		float bin_scale = bin_count / axis_extent;
		for (uint32_t offset = 0; offset < node.triangle_count; ++offset) {
			uint32_t triangle_index = node.first_index + offset;
			int bin_index = std::min(bin_count - 1, static_cast<int>((centroids[triangle_index][axis] - axis_minimum) * bin_scale));
			bin_counts[bin_index]++;
			bin_boxes[bin_index].grow(triangle_box(triangles[triangle_index]));
		}
		// Sweep from both ends to get area and count on each side of every split
		float left_areas[bin_count - 1], right_areas[bin_count - 1];
		uint32_t left_counts[bin_count - 1], right_counts[bin_count - 1];
		AxisAlignedBox left_box, right_box;
		uint32_t left_sum = 0, right_sum = 0;
		for (int split_index = 0; split_index < bin_count - 1; ++split_index) {
			left_sum += bin_counts[split_index];
			left_box.grow(bin_boxes[split_index]);
			left_counts[split_index] = left_sum;
			left_areas[split_index] = left_box.surface_area();
			right_sum += bin_counts[bin_count - 1 - split_index];
			right_box.grow(bin_boxes[bin_count - 1 - split_index]);
			right_counts[bin_count - 2 - split_index] = right_sum;
			right_areas[bin_count - 2 - split_index] = right_box.surface_area();
		}
		for (int split_index = 0; split_index < bin_count - 1; ++split_index) {
			float split_cost = left_counts[split_index] * left_areas[split_index] + right_counts[split_index] * right_areas[split_index];
			if (left_counts[split_index] > 0 && right_counts[split_index] > 0 && split_cost < best_cost) {
				best_cost = split_cost;
				best_axis = axis;
				best_split_bin = split_index;
			}
		}
	}

	AxisAlignedBox node_box;
	node_box.minimum_corner = node.bounds_minimum;
	node_box.maximum_corner = node.bounds_maximum;
	float leaf_cost = static_cast<float>(node.triangle_count) * node_box.surface_area();
	if (best_axis < 0 || best_cost >= leaf_cost) {
		return;
	}

	// Partition triangles and their centroids in place
	float axis_minimum = centroid_box.minimum_corner[best_axis];
	float bin_scale = bin_count / (centroid_box.maximum_corner[best_axis] - axis_minimum);
	uint32_t left_cursor = node.first_index;
	uint32_t right_cursor = node.first_index + node.triangle_count - 1;
	while (left_cursor <= right_cursor) {
		int bin_index = std::min(bin_count - 1, static_cast<int>((centroids[left_cursor][best_axis] - axis_minimum) * bin_scale));
		if (bin_index <= best_split_bin) {
			left_cursor++;
		} else {
			std::swap(triangles[left_cursor], triangles[right_cursor]);
			std::swap(centroids[left_cursor], centroids[right_cursor]);
			if (right_cursor == 0) break;
			right_cursor--;
		}
	}
	uint32_t left_triangle_count = left_cursor - node.first_index;
	if (left_triangle_count == 0 || left_triangle_count == node.triangle_count) {
		return;
	}

	uint32_t left_child_index = static_cast<uint32_t>(nodes.size());
	BvhNode left_child, right_child;
	left_child.first_index = node.first_index;
	left_child.triangle_count = left_triangle_count;
	right_child.first_index = left_cursor;
	right_child.triangle_count = node.triangle_count - left_triangle_count;
	nodes.push_back(left_child);
	nodes.push_back(right_child);
	nodes[node_index].first_index = left_child_index;
	nodes[node_index].triangle_count = 0;
	update_bounds(left_child_index);
	update_bounds(left_child_index + 1);
	subdivide(left_child_index, centroids, depth + 1);
	subdivide(left_child_index + 1, centroids, depth + 1);
}

bool BoundingVolumeHierarchy::intersect_closest(const TracerRay &ray, float maximum_distance, RayHit &closest_hit) const
{
	if (nodes.empty()) return false;
	bool found_hit = false;
	closest_hit.distance = std::min(closest_hit.distance, maximum_distance);
	uint32_t node_stack[64];
	int stack_size = 0;
	if (intersect_box(ray, nodes[0].bounds_minimum, nodes[0].bounds_maximum, closest_hit.distance) >= 1e29f) return false;
	node_stack[stack_size++] = 0;
	while (stack_size > 0) {
		const BvhNode &node = nodes[node_stack[--stack_size]];
		if (node.triangle_count > 0) {
			for (uint32_t offset = 0; offset < node.triangle_count; ++offset) {
				const TracerTriangle &triangle = triangles[node.first_index + offset];
				float hit_distance, hit_u, hit_v;
				if (intersect_triangle(ray, triangle, hit_distance, hit_u, hit_v) && hit_distance < closest_hit.distance) {
					closest_hit.distance = hit_distance;
					closest_hit.barycentric_u = hit_u;
					closest_hit.barycentric_v = hit_v;
					closest_hit.triangle = &triangle;
					found_hit = true;
				}
			}
			continue;
		}
		// Visit nearer child first so far child is often culled
		uint32_t first_child = node.first_index;
		uint32_t second_child = node.first_index + 1;
		float first_entry = intersect_box(ray, nodes[first_child].bounds_minimum, nodes[first_child].bounds_maximum, closest_hit.distance);
		float second_entry = intersect_box(ray, nodes[second_child].bounds_minimum, nodes[second_child].bounds_maximum, closest_hit.distance);
		if (first_entry > second_entry) {
			std::swap(first_entry, second_entry);
			std::swap(first_child, second_child);
		}
		if (second_entry < 1e29f && stack_size < 64) node_stack[stack_size++] = second_child;
		if (first_entry < 1e29f && stack_size < 64) node_stack[stack_size++] = first_child;
	}
	return found_hit;
}

bool BoundingVolumeHierarchy::intersect_any(const TracerRay &ray, float maximum_distance, const std::vector<uint8_t> *blocks_light) const
{
	if (nodes.empty()) return false;
	uint32_t node_stack[64];
	int stack_size = 0;
	node_stack[stack_size++] = 0;
	while (stack_size > 0) {
		const BvhNode &node = nodes[node_stack[--stack_size]];
		if (intersect_box(ray, node.bounds_minimum, node.bounds_maximum, maximum_distance) >= 1e29f) continue;
		if (node.triangle_count > 0) {
			for (uint32_t offset = 0; offset < node.triangle_count; ++offset) {
				const TracerTriangle &triangle = triangles[node.first_index + offset];
				if (blocks_light && triangle.material_index < blocks_light->size() && !(*blocks_light)[triangle.material_index]) continue;
				float hit_distance, hit_u, hit_v;
				if (intersect_triangle(ray, triangle, hit_distance, hit_u, hit_v) && hit_distance < maximum_distance) {
					return true;
				}
			}
			continue;
		}
		if (stack_size < 63) {
			node_stack[stack_size++] = node.first_index;
			node_stack[stack_size++] = node.first_index + 1;
		}
	}
	return false;
}
