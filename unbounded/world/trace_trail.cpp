#include "trace_trail.h"

#include <glm/gtc/matrix_transform.hpp>

#include <vector>

namespace {

// Ring buffer limit keeps trail cheap however long player walks
const size_t maximum_mark_count = 900;

float step_spacing_for(TrailStyle trail_style)
{
	switch (trail_style) {
	case TrailStyle::crushed_path: return 0.35f;
	case TrailStyle::ripples: return 0.7f;
	default: return 0.42f;
	}
}

}

void TraceTrail::reset(TrailStyle new_style, glm::vec3 new_colour)
{
	style = new_style;
	mark_colour = new_colour;
	marks.clear();
	distance_since_last_mark = 0.0f;
	total_distance_walked = 0.0f;
}

void TraceTrail::record_step(glm::vec3 foot_position, float yaw_radians, float travelled_distance, float wake_strength)
{
	distance_since_last_mark += travelled_distance;
	total_distance_walked += travelled_distance;
	if (distance_since_last_mark < step_spacing_for(style)) {
		return;
	}
	distance_since_last_mark = 0.0f;
	TrailMark new_mark;
	new_mark.yaw_radians = yaw_radians;
	new_mark.age_seconds = 0.0f;
	new_mark.side_sign = next_side_sign;
	new_mark.wake_strength = wake_strength;
	// Feet alternate left and right of walking line
	glm::vec3 side_direction(std::cos(yaw_radians), 0.0f, -std::sin(yaw_radians));
	float side_offset = (style == TrailStyle::crushed_path || style == TrailStyle::ripples) ? 0.0f : 0.11f;
	new_mark.local_position = foot_position + side_direction * side_offset * next_side_sign;
	next_side_sign = -next_side_sign;
	marks.push_back(new_mark);
	if (marks.size() > maximum_mark_count) {
		marks.pop_front();
	}
}

void TraceTrail::update(float delta_seconds)
{
	for (TrailMark &trail_mark : marks) {
		trail_mark.age_seconds += delta_seconds;
	}
}

std::vector<glm::vec4> TraceTrail::marks_for_tracer() const
{
	std::vector<glm::vec4> tracer_marks;
	tracer_marks.reserve(marks.size());
	for (const TrailMark &trail_mark : marks) {
		tracer_marks.emplace_back(trail_mark.local_position.x, trail_mark.local_position.z, trail_mark.yaw_radians, trail_mark.age_seconds);
	}
	return tracer_marks;
}

std::vector<glm::vec4> TraceTrail::recent_wake_sources(size_t count_limit, float age_limit) const
{
	std::vector<glm::vec4> wake_sources;
	for (auto mark_iterator = marks.rbegin(); mark_iterator != marks.rend() && wake_sources.size() < count_limit; ++mark_iterator) {
		if (mark_iterator->age_seconds > age_limit) break;
		wake_sources.emplace_back(mark_iterator->local_position.x, mark_iterator->local_position.z, mark_iterator->age_seconds, mark_iterator->wake_strength);
	}
	return wake_sources;
}

void TraceTrail::apply_origin_shift(glm::vec3 origin_shift)
{
	for (TrailMark &trail_mark : marks) {
		trail_mark.local_position += origin_shift;
	}
}

void TraceTrail::upload(GpuMesh &mark_mesh) const
{
	std::vector<InstanceData> mark_instances;
	mark_instances.reserve(marks.size());
	glm::vec2 mark_size(0.09f, 0.15f);
	if (style == TrailStyle::deep_footprints) mark_size = glm::vec2(0.11f, 0.17f);
	if (style == TrailStyle::crushed_path) mark_size = glm::vec2(0.5f, 0.3f);
	if (style == TrailStyle::ripples) mark_size = glm::vec2(1.6f, 1.6f);
	for (const TrailMark &trail_mark : marks) {
		glm::mat4 mark_matrix = glm::translate(glm::mat4(1.0f), trail_mark.local_position + glm::vec3(0.0f, 0.015f, 0.0f));
		mark_matrix = glm::rotate(mark_matrix, trail_mark.yaw_radians, glm::vec3(0.0f, 1.0f, 0.0f));
		mark_matrix = glm::scale(mark_matrix, glm::vec3(mark_size.x * 2.0f, 1.0f, mark_size.y * 2.0f));
		// Tint w carries age so shader can fade and grow marks
		mark_instances.push_back({ mark_matrix, glm::vec4(mark_colour, trail_mark.age_seconds) });
	}
	mark_mesh.set_instances(mark_instances);
}
