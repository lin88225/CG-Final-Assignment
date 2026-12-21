#ifndef TRAIL_MARK_SHAPE_H
#define TRAIL_MARK_SHAPE_H

#include <glm/glm.hpp>
#include <algorithm>
#include <cmath>

// Shape of one trail mark, C++ copy of shader/trail.frag so ray tracer draws same footprints and rings
// mark_uv is position inside mark: x across, y along walking direction, each in [-1, 1]
// Style numbers follow TrailStyle: 0 footprints, 1 deep footprints, 2 crushed path, 3 ripples

inline float trail_smooth_step(float edge_start, float edge_end, float value)
{
	float amount = std::clamp((value - edge_start) / (edge_end - edge_start), 0.0f, 1.0f);
	return amount * amount * (3.0f - 2.0f * amount);
}

inline float trail_mark_strength(int trail_style, glm::vec2 mark_uv, float mark_age)
{
	float radial_distance = glm::length(mark_uv);
	if (trail_style == 0 || trail_style == 1) {
		glm::vec2 block_uv = (glm::floor((mark_uv * 0.5f + 0.5f) * glm::vec2(5.0f, 8.0f)) + 0.5f) / glm::vec2(5.0f, 8.0f) * 2.0f - 1.0f;
		glm::vec2 sole_uv(block_uv.x * 1.1f, block_uv.y * 0.9f + 0.12f);
		glm::vec2 heel_uv(block_uv.x * 1.3f, (block_uv.y - 0.55f) * 1.6f);
		float footprint_shape = (glm::length(sole_uv) <= 0.62f || glm::length(heel_uv) <= 0.52f) ? 1.0f : 0.0f;
		return footprint_shape * (1.0f - trail_smooth_step(90.0f, 140.0f, mark_age));
	}
	if (trail_style == 2) {
		float ragged_edge = 0.75f + 0.15f * std::sin(mark_uv.x * 9.0f) * std::sin(mark_uv.y * 7.0f);
		return 1.0f - trail_smooth_step(ragged_edge - 0.15f, ragged_edge, radial_distance);
	}
	float distance_in_metres = radial_distance * 1.6f;
	float front_radius = 0.15f + mark_age * 1.1f;
	float ring_sum = 0.0f;
	for (int ring_index = 0; ring_index < 3; ++ring_index) {
		float ring_radius = front_radius - ring_index * 0.42f;
		if (ring_radius <= 0.0f) continue;
		float ring_weight = 1.0f / (1.0f + ring_index * 1.2f);
		ring_sum += ring_weight * (1.0f - trail_smooth_step(0.0f, 0.045f, std::fabs(distance_in_metres - ring_radius)));
	}
	float edge_fade = 1.0f - trail_smooth_step(0.75f, 1.0f, radial_distance);
	return ring_sum * edge_fade * std::exp(-mark_age * 0.7f) * (1.0f - trail_smooth_step(1.5f, 3.2f, mark_age));
}

// Half size of a mark in metres, across then along, matches quad size in TraceTrail::upload
inline glm::vec2 trail_mark_half_size(int trail_style)
{
	if (trail_style == 1) return glm::vec2(0.11f, 0.17f);
	if (trail_style == 2) return glm::vec2(0.5f, 0.3f);
	if (trail_style == 3) return glm::vec2(1.6f, 1.6f);
	return glm::vec2(0.09f, 0.15f);
}

#endif
