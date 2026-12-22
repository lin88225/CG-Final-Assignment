#include "door_portal.h"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>

namespace {

const float door_half_width = 0.55f;
const float rise_duration_seconds = 1.6f;
const float open_duration_seconds = 0.9f;
const float sink_duration_seconds = 1.8f;
const float open_trigger_distance = 1.1f;

// Ease so door swings with weight
float smooth_step_unit(float value)
{
	value = std::clamp(value, 0.0f, 1.0f);
	return value * value * (3.0f - 2.0f * value);
}

}

void DoorPortal::spawn(glm::vec3 new_ground_position, float new_facing_yaw, bool rise_from_ground)
{
	ground_position = new_ground_position;
	facing_yaw = new_facing_yaw;
	state = rise_from_ground ? DoorState::rising : DoorState::closed;
	state_timer = 0.0f;
	open_amount = 0.0f;
	rise_amount = rise_from_ground ? 0.0f : 1.0f;
	previous_player_side = 0.0f;
}

void DoorPortal::spawn_open_behind(glm::vec3 new_ground_position, float new_facing_yaw)
{
	spawn(new_ground_position, new_facing_yaw, false);
	state = DoorState::closing;
	open_amount = 1.0f;
}

glm::vec3 DoorPortal::to_door_space(glm::vec3 world_point) const
{
	glm::vec3 offset = world_point - ground_position;
	float cosine_yaw = std::cos(facing_yaw);
	float sine_yaw = std::sin(facing_yaw);
	// Inverse of rotation about y by facing_yaw
	return glm::vec3(cosine_yaw * offset.x - sine_yaw * offset.z, offset.y, sine_yaw * offset.x + cosine_yaw * offset.z);
}

float DoorPortal::distance_to(glm::vec3 point) const
{
	glm::vec3 offset = point - ground_position;
	offset.y = 0.0f;
	return glm::length(offset);
}

bool DoorPortal::player_inside_opening(glm::vec3 player_position) const
{
	glm::vec3 door_space_position = to_door_space(player_position);
	return std::fabs(door_space_position.x) < door_half_width && std::fabs(door_space_position.z) < 1.2f;
}

glm::vec3 DoorPortal::block_movement(glm::vec3 previous_position, glm::vec3 proposed_position) const
{
	const float blocked_half_width = 0.75f, blocked_half_depth = 0.2f;
	if (state == DoorState::hidden || state == DoorState::rising || state == DoorState::sinking) return proposed_position;
	glm::vec3 previous_local = to_door_space(previous_position);
	glm::vec3 proposed_local = to_door_space(proposed_position);
	bool crosses_plane = previous_local.z * proposed_local.z < 0.0f;
	bool inside_box = std::fabs(proposed_local.x) < blocked_half_width && std::fabs(proposed_local.z) < blocked_half_depth;
	// Fast step can jump over box, so crossing within width counts too
	if (!inside_box && !(crosses_plane && std::fabs(proposed_local.x) < blocked_half_width)) return proposed_position;
	bool front_entry = is_open() && open_amount > 0.6f && previous_local.z > 0.0f && std::fabs(proposed_local.x) < door_half_width;
	// Already inside the doorway slab means she came in from the front, so she walks on through and is never shoved sideways
	bool already_in_doorway = is_open() && open_amount > 0.6f && std::fabs(previous_local.z) < blocked_half_depth && std::fabs(proposed_local.x) < door_half_width;
	if (front_entry || already_in_doorway) return proposed_position;
	if (std::fabs(previous_local.z) >= blocked_half_depth) {
		proposed_local.z = previous_local.z > 0.0f ? blocked_half_depth : -blocked_half_depth;
	} else {
		proposed_local.x = previous_local.x > 0.0f ? blocked_half_width : -blocked_half_width;
	}
	float cosine_yaw = std::cos(facing_yaw), sine_yaw = std::sin(facing_yaw);
	glm::vec3 corrected_position = ground_position + glm::vec3(cosine_yaw * proposed_local.x + sine_yaw * proposed_local.z, 0.0f, -sine_yaw * proposed_local.x + cosine_yaw * proposed_local.z);
	corrected_position.y = proposed_position.y;
	return corrected_position;
}

glm::vec4 DoorPortal::doorway_plane() const
{
	glm::vec3 front_normal(std::sin(facing_yaw), 0.0f, std::cos(facing_yaw));
	return glm::vec4(front_normal, -glm::dot(front_normal, ground_position));
}

bool DoorPortal::update(float delta_seconds, glm::vec3 player_position)
{
	state_timer += delta_seconds;
	glm::vec3 door_space_position = to_door_space(player_position);
	bool player_passed = false;

	switch (state) {
	case DoorState::hidden:
		break;
	case DoorState::rising:
		rise_amount = smooth_step_unit(state_timer / rise_duration_seconds);
		if (state_timer >= rise_duration_seconds) {
			state = DoorState::closed;
			state_timer = 0.0f;
		}
		break;
	case DoorState::closed:
		// Opens only when approached from front side
		if (door_space_position.z > 0.0f && door_space_position.z < open_trigger_distance && std::fabs(door_space_position.x) < 1.4f) {
			state = DoorState::opening;
			state_timer = 0.0f;
		}
		break;
	case DoorState::opening:
		open_amount = smooth_step_unit(state_timer / open_duration_seconds);
		if (state_timer >= open_duration_seconds) {
			state = DoorState::open;
			state_timer = 0.0f;
		}
		break;
	case DoorState::open:
		break;
	case DoorState::closing:
		// Entry door waits a moment, then shuts behind player
		open_amount = 1.0f - smooth_step_unit((state_timer - 0.6f) / open_duration_seconds);
		if (state_timer >= 0.6f + open_duration_seconds) {
			state = DoorState::sinking;
			state_timer = 0.0f;
		}
		break;
	case DoorState::sinking:
		rise_amount = 1.0f - smooth_step_unit(state_timer / sink_duration_seconds);
		if (state_timer >= sink_duration_seconds) {
			state = DoorState::hidden;
		}
		break;
	}

	// Crossing test uses sign change of door space z inside opening width
	if (is_open() && open_amount > 0.6f) {
		bool within_width = std::fabs(door_space_position.x) < door_half_width;
		if (within_width && previous_player_side > 0.0f && door_space_position.z <= 0.0f) {
			player_passed = true;
		}
	}
	previous_player_side = door_space_position.z;
	return player_passed;
}

glm::mat4 DoorPortal::frame_matrix() const
{
	// Sunk below ground while rising or sinking
	float sink_offset = (1.0f - rise_amount) * 2.5f;
	glm::mat4 frame_transform = glm::translate(glm::mat4(1.0f), ground_position - glm::vec3(0.0f, sink_offset, 0.0f));
	return glm::rotate(frame_transform, facing_yaw, glm::vec3(0.0f, 1.0f, 0.0f));
}

glm::mat4 DoorPortal::leaf_matrix() const
{
	// Hinge on left post, swings away from player
	glm::mat4 leaf_transform = glm::translate(frame_matrix(), glm::vec3(-0.53f, 0.0f, 0.0f));
	return glm::rotate(leaf_transform, open_amount * 1.85f, glm::vec3(0.0f, 1.0f, 0.0f));
}

glm::mat4 DoorPortal::light_matrix() const
{
	// Whole opening is dark from start, leaf swinging is what reveals it
	return frame_matrix();
}
