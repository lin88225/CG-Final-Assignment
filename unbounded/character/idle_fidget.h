#ifndef IDLE_FIDGET_H
#define IDLE_FIDGET_H

#include <glm/glm.hpp>

#include <string>
#include <vector>

// Small idle moves layered over idle clip: a stretch, a head scratch and a hip out stance
// Made from joint aims and turns in body space, so they work on any rig with usual joint names
// A glb clip whose name holds fidget name plays instead, so Blender versions can replace these

// Body space: x is her right, y is up, z is where she faces
enum class FidgetMotionKind {
	// Swings bone so it points along body_vector, amount is how far from 0 to 1
	aim,
	// Turns joint round body_vector axis, amount is angle in degrees
	turn,
};

struct FidgetKey {
	float time_seconds;
	float amount;
};

struct FidgetJointMotion {
	std::string joint_name;
	FidgetMotionKind motion_kind;
	glm::vec3 body_vector;
	std::vector<FidgetKey> keys;
};

struct FidgetClip {
	std::string fidget_name;
	float duration_seconds;
	std::vector<FidgetJointMotion> motions;
};

std::vector<FidgetClip> build_idle_fidget_clips();

// Eased value between keys, held flat before first key and after last
float sample_fidget_keys(const std::vector<FidgetKey> &keys, float time_seconds);

// Matches "upper_arm_right" to names like "upper_arm_right", "UpperArm.R" or "upperarm_r"
bool joint_name_matches(const std::string &wanted_joint_name, const std::string &node_name);

// Seconds of standing still before next fidget, random but repeatable for one count
float seconds_until_next_fidget(unsigned int fidget_count);

#endif
