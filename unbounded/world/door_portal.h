#ifndef DOOR_PORTAL_H
#define DOOR_PORTAL_H

#include <glm/glm.hpp>

enum class DoorState {
	hidden,
	rising,
	closed,
	opening,
	open,
	closing,
	sinking,
};

// One door standing on its own in a world. Faces local +z, player walks through toward -z
class DoorPortal {
public:
	void spawn(glm::vec3 ground_position, float facing_yaw, bool rise_from_ground);
	void spawn_open_behind(glm::vec3 ground_position, float facing_yaw);
	void hide() { state = DoorState::hidden; }

	// Returns true on frame player crosses door plane through open door
	bool update(float delta_seconds, glm::vec3 player_position);
	// Stops walking through door, only open front side lets her in
	glm::vec3 block_movement(glm::vec3 previous_position, glm::vec3 proposed_position) const;
	// Plane of doorway as normal and offset, normal points to front
	glm::vec4 doorway_plane() const;
	void apply_origin_shift(glm::vec3 origin_shift) { ground_position += origin_shift; previous_player_side = 0.0f; }

	bool is_visible() const { return state != DoorState::hidden; }
	bool is_open() const { return state == DoorState::open || state == DoorState::opening; }
	// True when player stands in doorway, used to relax house walls
	bool player_inside_opening(glm::vec3 player_position) const;
	float distance_to(glm::vec3 point) const;

	glm::mat4 frame_matrix() const;
	glm::mat4 leaf_matrix() const;
	glm::mat4 light_matrix() const;
	float open_fraction() const { return open_amount; }

	glm::vec3 ground_position = glm::vec3(0.0f);
	float facing_yaw = 0.0f;
	DoorState state = DoorState::hidden;

private:
	glm::vec3 to_door_space(glm::vec3 world_point) const;

	float state_timer = 0.0f;
	float open_amount = 0.0f;
	float rise_amount = 1.0f;
	float previous_player_side = 0.0f;
};

#endif
