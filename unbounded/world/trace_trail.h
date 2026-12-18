#ifndef TRACE_TRAIL_H
#define TRACE_TRAIL_H

#include "world_definitions.h"

#include <render/mesh_buffer.h>

#include <glm/glm.hpp>
#include <deque>
#include <vector>

// One mark left by player: footprint, ripple or crushed patch
struct TrailMark {
	glm::vec3 local_position;
	float yaw_radians;
	float age_seconds;
	float side_sign;
	// How hard step hits water, running makes bigger rings
	float wake_strength;
};

// Records where player has walked in current world, this is "trace" in project title
class TraceTrail {
public:
	void reset(TrailStyle new_style, glm::vec3 new_colour);
	void record_step(glm::vec3 foot_position, float yaw_radians, float travelled_distance, float wake_strength = 1.0f);
	void update(float delta_seconds);
	void apply_origin_shift(glm::vec3 origin_shift);
	void upload(GpuMesh &mark_mesh) const;

	TrailStyle style = TrailStyle::footprints;
	glm::vec3 mark_colour = glm::vec3(0.5f);
	float total_distance_walked = 0.0f;
	size_t mark_count() const { return marks.size(); }
	// Newest marks younger than age limit as x, z, age, strength, for rings in water normal
	std::vector<glm::vec4> recent_wake_sources(size_t count_limit, float age_limit) const;
	// Every mark as x, z, yaw, age, for ray tracer
	std::vector<glm::vec4> marks_for_tracer() const;
	TrailStyle trail_style() const { return style; }
	glm::vec3 colour() const { return mark_colour; }

private:
	std::deque<TrailMark> marks;
	float distance_since_last_mark = 0.0f;
	float next_side_sign = 1.0f;
};

#endif
