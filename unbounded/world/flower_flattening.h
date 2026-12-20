#ifndef FLOWER_FLATTENING_H
#define FLOWER_FLATTENING_H

#include <glm/glm.hpp>
#include <algorithm>
#include <vector>

// Most recent crushed marks sent to shader, must match array size in scene_static.vert
const int maximum_bend_mark_count = 128;

// Lays a plant vertex down near any mark, same maths as scene_static.vert
inline glm::vec3 flatten_plant_vertex(glm::vec3 vertex_position, float base_height, const std::vector<glm::vec2> &bend_marks)
{
	float flatten_amount = 0.0f;
	glm::vec2 push_direction(0.0f);
	for (const glm::vec2 &mark : bend_marks) {
		glm::vec2 offset = glm::vec2(vertex_position.x, vertex_position.z) - mark;
		float distance_to_mark = glm::length(offset);
		float amount = 1.0f - glm::smoothstep(0.3f, 0.75f, distance_to_mark);
		if (amount > flatten_amount) {
			flatten_amount = amount;
			push_direction = offset / std::max(distance_to_mark, 0.001f);
		}
	}
	vertex_position.y = glm::mix(vertex_position.y, base_height + 0.04f, flatten_amount * 0.9f);
	vertex_position.x += push_direction.x * flatten_amount * 0.12f;
	vertex_position.z += push_direction.y * flatten_amount * 0.12f;
	return vertex_position;
}

#endif
