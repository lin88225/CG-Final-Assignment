#ifndef THIRD_PERSON_CAMERA_H
#define THIRD_PERSON_CAMERA_H

#include <glm/glm.hpp>

// Orbit camera that trails behind character and follows its turns with a lag
class ThirdPersonCamera {
public:
	void snap_behind(glm::vec3 target_position, float target_yaw);
	void update(glm::vec3 target_position, float target_yaw, float delta_seconds, bool follow_turns);
	void add_orbit_input(float yaw_delta_radians, float pitch_delta_radians);
	void add_zoom_input(float zoom_steps);
	void apply_origin_shift(glm::vec3 origin_shift) { eye_position += origin_shift; focus_position += origin_shift; }

	// Keeps eye inside a box, used in house and tunnel so walls never block view
	void set_eye_limits(glm::vec3 minimum_corner, glm::vec3 maximum_corner, bool limits_enabled);

	glm::mat4 view_matrix() const;
	glm::vec3 eye_position = glm::vec3(0.0f, 2.0f, 4.0f);
	glm::vec3 focus_position = glm::vec3(0.0f, 1.0f, 0.0f);

	float orbit_yaw = 0.0f;
	float orbit_pitch = 0.2f;
	float orbit_distance = 3.6f;
	// How fast camera swings round behind character, per second
	float turn_follow_rate = 2.5f;

private:
	glm::vec3 desired_eye(glm::vec3 target_position) const;
	glm::vec3 eye_minimum_corner = glm::vec3(-1e9f);
	glm::vec3 eye_maximum_corner = glm::vec3(1e9f);
	bool eye_limits_enabled = false;
};

#endif
