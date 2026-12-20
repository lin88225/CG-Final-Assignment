#include "third_person_camera.h"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>

namespace {
const float focus_height_above_feet = 1.05f;
}

glm::vec3 ThirdPersonCamera::desired_eye(glm::vec3 target_position) const
{
	// Yaw 0 puts camera on +z side of target, looking toward -z
	glm::vec3 orbit_offset(std::sin(orbit_yaw) * std::cos(orbit_pitch), std::sin(orbit_pitch), std::cos(orbit_yaw) * std::cos(orbit_pitch));
	glm::vec3 candidate_eye = target_position + glm::vec3(0.0f, focus_height_above_feet, 0.0f) + orbit_offset * orbit_distance;
	if (eye_limits_enabled) {
		candidate_eye = glm::clamp(candidate_eye, eye_minimum_corner, eye_maximum_corner);
	}
	return candidate_eye;
}

void ThirdPersonCamera::snap_behind(glm::vec3 target_position, float target_yaw)
{
	orbit_yaw = target_yaw;
	focus_position = target_position + glm::vec3(0.0f, focus_height_above_feet, 0.0f);
	eye_position = desired_eye(target_position);
}

void ThirdPersonCamera::update(glm::vec3 target_position, float target_yaw, float delta_seconds, bool follow_turns)
{
	if (follow_turns) {
		// Ease orbit yaw toward character yaw along shortest way round
		float yaw_gap = std::remainder(target_yaw - orbit_yaw, 6.2831853f);
		orbit_yaw += yaw_gap * std::min(1.0f, delta_seconds * turn_follow_rate);
	}
	glm::vec3 target_focus = target_position + glm::vec3(0.0f, focus_height_above_feet, 0.0f);
	float follow_rate = std::min(1.0f, delta_seconds * 8.0f);
	focus_position = glm::mix(focus_position, target_focus, follow_rate);
	eye_position = glm::mix(eye_position, desired_eye(target_position), follow_rate);
}

void ThirdPersonCamera::add_orbit_input(float yaw_delta_radians, float pitch_delta_radians)
{
	orbit_yaw += yaw_delta_radians;
	orbit_pitch = std::clamp(orbit_pitch + pitch_delta_radians, -0.15f, 1.2f);
}

void ThirdPersonCamera::add_zoom_input(float zoom_steps)
{
	orbit_distance = std::clamp(orbit_distance * std::pow(0.9f, zoom_steps), 1.6f, 9.0f);
}

void ThirdPersonCamera::set_eye_limits(glm::vec3 minimum_corner, glm::vec3 maximum_corner, bool limits_enabled)
{
	eye_minimum_corner = minimum_corner;
	eye_maximum_corner = maximum_corner;
	eye_limits_enabled = limits_enabled;
}

glm::mat4 ThirdPersonCamera::view_matrix() const
{
	return glm::lookAt(eye_position, focus_position, glm::vec3(0.0f, 1.0f, 0.0f));
}
