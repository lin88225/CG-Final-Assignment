#include "idle_fidget.h"

#include <core/hash_noise.h>

#include <algorithm>
#include <cctype>

namespace {

const glm::vec3 body_right_axis(1.0f, 0.0f, 0.0f);
const glm::vec3 body_up_axis(0.0f, 1.0f, 0.0f);
const glm::vec3 body_forward_axis(0.0f, 0.0f, 1.0f);

// Rises, holds and settles back, so every fidget starts and ends on plain idle
std::vector<FidgetKey> rise_hold_settle(float rise_end, float hold_end, float settle_end, float held_amount)
{
	return { { 0.0f, 0.0f }, { rise_end, held_amount }, { hold_end, held_amount }, { settle_end, 0.0f } };
}

// Arms up, hands meet overhead, back arches a little, chin lifts
FidgetClip build_stretch()
{
	FidgetClip stretch{ "stretch", 3.6f, {} };
	stretch.motions.push_back({ "upper_arm_left", FidgetMotionKind::aim, glm::vec3(-0.28f, 1.0f, 0.08f), rise_hold_settle(0.9f, 2.5f, 3.5f, 1.0f) });
	stretch.motions.push_back({ "upper_arm_right", FidgetMotionKind::aim, glm::vec3(0.28f, 1.0f, 0.08f), rise_hold_settle(0.9f, 2.5f, 3.5f, 1.0f) });
	stretch.motions.push_back({ "forearm_left", FidgetMotionKind::aim, glm::vec3(0.3f, 1.0f, 0.05f), rise_hold_settle(1.0f, 2.4f, 3.4f, 1.0f) });
	stretch.motions.push_back({ "forearm_right", FidgetMotionKind::aim, glm::vec3(-0.3f, 1.0f, 0.05f), rise_hold_settle(1.0f, 2.4f, 3.4f, 1.0f) });
	stretch.motions.push_back({ "spine_upper", FidgetMotionKind::turn, body_right_axis, { { 0.0f, 0.0f }, { 1.0f, 7.0f }, { 2.4f, 9.0f }, { 3.4f, 0.0f } } });
	stretch.motions.push_back({ "head", FidgetMotionKind::turn, body_right_axis, { { 0.0f, 0.0f }, { 1.1f, 12.0f }, { 2.3f, 14.0f }, { 3.3f, 0.0f } } });
	// Little side to side wobble at top of stretch
	stretch.motions.push_back({ "chest", FidgetMotionKind::turn, body_forward_axis, { { 1.2f, 0.0f }, { 1.7f, 3.0f }, { 2.2f, -3.0f }, { 2.6f, 0.0f } } });
	return stretch;
}

// Right hand goes to back of head and scratches, head dips and leans into it
FidgetClip build_scratch_head()
{
	FidgetClip scratch{ "scratch", 3.4f, {} };
	scratch.motions.push_back({ "upper_arm_right", FidgetMotionKind::aim, glm::vec3(0.75f, 0.5f, -0.35f), rise_hold_settle(0.6f, 2.6f, 3.3f, 1.0f) });
	scratch.motions.push_back({ "forearm_right", FidgetMotionKind::aim, glm::vec3(-0.75f, 0.55f, -0.25f), rise_hold_settle(0.7f, 2.6f, 3.3f, 1.0f) });
	// Wrist rocks back and forth, which reads as scratching at this size
	scratch.motions.push_back({ "hand_right", FidgetMotionKind::turn, body_right_axis,
		{ { 0.8f, 0.0f }, { 1.0f, 14.0f }, { 1.2f, -10.0f }, { 1.4f, 14.0f }, { 1.6f, -10.0f }, { 1.8f, 14.0f }, { 2.0f, -10.0f }, { 2.2f, 10.0f }, { 2.5f, 0.0f } } });
	scratch.motions.push_back({ "head", FidgetMotionKind::turn, body_right_axis, rise_hold_settle(0.7f, 2.6f, 3.3f, -8.0f) });
	scratch.motions.push_back({ "neck", FidgetMotionKind::turn, body_forward_axis, rise_hold_settle(0.8f, 2.5f, 3.3f, 6.0f) });
	scratch.motions.push_back({ "chest", FidgetMotionKind::turn, body_up_axis, rise_hold_settle(0.7f, 2.6f, 3.3f, 4.0f) });
	return scratch;
}

// Hip out to her right, hand on that hip, other knee soft, head tilted away
FidgetClip build_sassy_stance()
{
	FidgetClip sassy{ "sassy", 4.6f, {} };
	sassy.motions.push_back({ "hips", FidgetMotionKind::turn, body_forward_axis, rise_hold_settle(0.7f, 3.8f, 4.5f, -5.0f) });
	// Thighs turn back by same angle so both legs stay upright under tilted hips
	sassy.motions.push_back({ "thigh_right", FidgetMotionKind::turn, body_forward_axis, rise_hold_settle(0.7f, 3.8f, 4.5f, 5.0f) });
	sassy.motions.push_back({ "thigh_left", FidgetMotionKind::turn, body_forward_axis, rise_hold_settle(0.7f, 3.8f, 4.5f, 5.0f) });
	sassy.motions.push_back({ "thigh_left", FidgetMotionKind::turn, body_right_axis, rise_hold_settle(0.8f, 3.7f, 4.5f, 5.0f) });
	sassy.motions.push_back({ "shin_left", FidgetMotionKind::turn, body_right_axis, rise_hold_settle(0.8f, 3.7f, 4.5f, -10.0f) });
	sassy.motions.push_back({ "spine_lower", FidgetMotionKind::turn, body_forward_axis, rise_hold_settle(0.7f, 3.8f, 4.5f, 7.0f) });
	sassy.motions.push_back({ "upper_arm_right", FidgetMotionKind::aim, glm::vec3(0.75f, -0.6f, -0.25f), rise_hold_settle(0.6f, 3.8f, 4.4f, 1.0f) });
	sassy.motions.push_back({ "forearm_right", FidgetMotionKind::aim, glm::vec3(-0.75f, -0.35f, 0.4f), rise_hold_settle(0.7f, 3.8f, 4.4f, 1.0f) });
	sassy.motions.push_back({ "head", FidgetMotionKind::turn, body_forward_axis, rise_hold_settle(0.9f, 3.7f, 4.5f, -8.0f) });
	sassy.motions.push_back({ "head", FidgetMotionKind::turn, body_up_axis, rise_hold_settle(1.0f, 3.6f, 4.5f, 12.0f) });
	sassy.motions.push_back({ "neck", FidgetMotionKind::turn, body_right_axis, rise_hold_settle(1.0f, 3.6f, 4.5f, 5.0f) });
	return sassy;
}

std::vector<std::string> split_on_underscores(const std::string &text)
{
	std::vector<std::string> pieces;
	std::string current_piece;
	for (char character : text) {
		if (character == '_') {
			if (!current_piece.empty()) pieces.push_back(current_piece);
			current_piece.clear();
		} else {
			current_piece += character;
		}
	}
	if (!current_piece.empty()) pieces.push_back(current_piece);
	return pieces;
}

}

std::vector<FidgetClip> build_idle_fidget_clips()
{
	return { build_stretch(), build_scratch_head(), build_sassy_stance() };
}

float sample_fidget_keys(const std::vector<FidgetKey> &keys, float time_seconds)
{
	if (keys.empty()) return 0.0f;
	if (time_seconds <= keys.front().time_seconds) return keys.front().amount;
	if (time_seconds >= keys.back().time_seconds) return keys.back().amount;
	for (size_t key_index = 1; key_index < keys.size(); ++key_index) {
		const FidgetKey &later_key = keys[key_index];
		if (time_seconds > later_key.time_seconds) continue;
		const FidgetKey &earlier_key = keys[key_index - 1];
		float span_seconds = std::max(later_key.time_seconds - earlier_key.time_seconds, 1e-4f);
		float fraction = (time_seconds - earlier_key.time_seconds) / span_seconds;
		// Smoothstep, so joints ease in and out of every key with no sudden start
		float eased_fraction = fraction * fraction * (3.0f - 2.0f * fraction);
		return earlier_key.amount + (later_key.amount - earlier_key.amount) * eased_fraction;
	}
	return keys.back().amount;
}

bool joint_name_matches(const std::string &wanted_joint_name, const std::string &node_name)
{
	std::string lower_node_name = node_name;
	std::transform(lower_node_name.begin(), lower_node_name.end(), lower_node_name.begin(), [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
	if (lower_node_name == wanted_joint_name) return true;
	// Letters only, so "UpperArm.R" and "upper_arm_r" both become "upperarmr"
	std::string letters_only;
	for (char character : lower_node_name) {
		if (std::isalpha(static_cast<unsigned char>(character))) letters_only += character;
	}
	for (const std::string &piece : split_on_underscores(wanted_joint_name)) {
		if (piece == "left" || piece == "right") {
			std::string short_side = piece.substr(0, 1);
			bool side_found = letters_only.find(piece) != std::string::npos;
			// Short side marker only counts as last letter, after a dot or underscore
			size_t name_length = lower_node_name.size();
			bool short_side_found = name_length >= 2 && lower_node_name.substr(name_length - 1) == short_side
				&& (lower_node_name[name_length - 2] == '.' || lower_node_name[name_length - 2] == '_');
			if (!side_found && !short_side_found) return false;
		} else if (letters_only.find(piece) == std::string::npos) {
			return false;
		}
	}
	// Opposite side must not also match, or "arm_left" could pick a node with both words
	for (const std::string &piece : split_on_underscores(wanted_joint_name)) {
		if (piece == "left" && letters_only.find("right") != std::string::npos) return false;
		if (piece == "right" && letters_only.find("left") != std::string::npos) return false;
	}
	return true;
}

float seconds_until_next_fidget(unsigned int fidget_count)
{
	// Between 14 and 26 seconds, rare enough that it stays a surprise
	uint32_t hashed_count = hash_unsigned_32(fidget_count * 2654435761u + 977u);
	return 14.0f + 12.0f * static_cast<float>(hashed_count & 1023u) / 1023.0f;
}
