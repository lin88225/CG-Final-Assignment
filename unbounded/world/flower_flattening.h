#ifndef FLOWER_FLATTENING_H
#define FLOWER_FLATTENING_H

#include <glm/glm.hpp>
#include <algorithm>
#include <vector>

// Most recent crushed marks sent to shader, must match array size in scene_static.vert
const int maximum_bend_mark_count = 128;

// Seconds a fresh mark takes to press plants down, so they fold over instead of snapping
const float bend_press_seconds = 0.35f;

// Folds a plant vertex over near any mark, same maths as scene_static.vert
// Each mark is x, z and how far pressed from 0 to 1, a vertex hinges about its own ground point so stems lean in steps
inline glm::vec3 flatten_plant_vertex(glm::vec3 vertex_position, float base_height, const std::vector<glm::vec3> &bend_marks)
{
	float flatten_amount = 0.0f;
	glm::vec2 push_direction(0.0f);
	for (const glm::vec3 &mark : bend_marks) {
		glm::vec2 offset = glm::vec2(vertex_position.x, vertex_position.z) - glm::vec2(mark.x, mark.y);
		float distance_to_mark = glm::length(offset);
		float amount = (1.0f - glm::smoothstep(0.3f, 0.75f, distance_to_mark)) * mark.z;
		if (amount > flatten_amount) {
			flatten_amount = amount;
			push_direction = offset / std::max(distance_to_mark, 0.001f);
		}
	}
	float plant_height = std::max(vertex_position.y - base_height, 0.0f);
	// Tips fold further than stem bases, so a stem curves as it goes down
	float fold_angle = flatten_amount * 1.45f * glm::mix(0.6f, 1.0f, std::clamp(plant_height / 0.5f, 0.0f, 1.0f));
	vertex_position.y = base_height + plant_height * std::cos(fold_angle) + 0.02f * flatten_amount * std::clamp(plant_height / 0.1f, 0.0f, 1.0f);
	vertex_position.x += push_direction.x * plant_height * std::sin(fold_angle);
	vertex_position.z += push_direction.y * plant_height * std::sin(fold_angle);
	return vertex_position;
}

#endif
