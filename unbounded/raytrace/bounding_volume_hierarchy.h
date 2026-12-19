#ifndef BOUNDING_VOLUME_HIERARCHY_H
#define BOUNDING_VOLUME_HIERARCHY_H

#include "tracer_scene.h"

#include <glm/glm.hpp>
#include <vector>
#include <cstdint>

struct TracerRay {
	glm::vec3 origin;
	glm::vec3 direction;
	glm::vec3 inverse_direction;
};

struct RayHit {
	float distance = 1e30f;
	float barycentric_u = 0.0f;
	float barycentric_v = 0.0f;
	const TracerTriangle *triangle = nullptr;
};

// Node is a leaf when triangle_count > 0, otherwise first_index points at left child and right child follows it
struct BvhNode {
	glm::vec3 bounds_minimum;
	glm::vec3 bounds_maximum;
	uint32_t first_index;
	uint32_t triangle_count;
};

// Binned SAH build, stack traversal with nearer child first
class BoundingVolumeHierarchy {
public:
	void build(std::vector<TracerTriangle> source_triangles);
	bool intersect_closest(const TracerRay &ray, float maximum_distance, RayHit &closest_hit) const;
	// Triangles whose material has zero in blocks_light are skipped, like casts_shadow in raster
	bool intersect_any(const TracerRay &ray, float maximum_distance, const std::vector<uint8_t> *blocks_light = nullptr) const;
	size_t triangle_count() const { return triangles.size(); }

private:
	void subdivide(uint32_t node_index, std::vector<glm::vec3> &centroids, int depth);
	void update_bounds(uint32_t node_index);

	std::vector<TracerTriangle> triangles;
	std::vector<BvhNode> nodes;
};

#endif
