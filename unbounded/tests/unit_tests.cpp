// Unit tests for parts that run without a window: noise, BVH, tracer, doors, trail, dialogue and world data
// Run with "ctest" in build folder, or "./unbounded_tests" directly. Exit code is number of failed checks

#include <core/hash_noise.h>
#include <core/third_person_camera.h>
#include <world/door_portal.h>
#include <world/trace_trail.h>
#include <world/world_definitions.h>
#include <world/procedural_meshes.h>
#include <character/idle_fidget.h>
#include <core/resource_paths.h>

#include <tiny_gltf.h>

#include <chrono>
#include <cmath>
#include <functional>
#include <iostream>
#include <set>
#include <string>
#include <thread>
#include <vector>

namespace {
int failed_check_count = 0;
int passed_check_count = 0;
std::string current_test_name;

// Records one check, prints only failures so output stays short
void check(bool condition, const std::string &description)
{
	if (condition) {
		passed_check_count++;
	} else {
		failed_check_count++;
		std::cout << "  FAIL in " << current_test_name << ": " << description << std::endl;
	}
}

void run_test(const std::string &test_name, const std::function<void()> &test_body)
{
	current_test_name = test_name;
	int failures_before = failed_check_count;
	test_body();
	std::cout << (failed_check_count == failures_before ? "[pass] " : "[FAIL] ") << test_name << std::endl;
}

void test_hash_noise()
{
	check(hash_combine_coordinates(12, -40, 99U, 3U) == hash_combine_coordinates(12, -40, 99U, 3U), "same chunk and seed give same hash");
	check(hash_combine_coordinates(12, -40, 99U, 3U) != hash_combine_coordinates(13, -40, 99U, 3U), "neighbour chunk gives different hash");
	check(hash_combine_coordinates(12, -40, 99U, 3U) != hash_combine_coordinates(12, -40, 100U, 3U), "new seed gives different hash");
	// Chunks far past 32 bit range must still differ, world is unbounded
	check(hash_combine_coordinates(int64_t(1) << 33, 0, 7U, 0U) != hash_combine_coordinates(0, 0, 7U, 0U), "far chunk does not alias origin chunk");

	SeededRandom first_generator(1234U), second_generator(1234U);
	bool sequences_match = true;
	bool values_in_range = true;
	for (int draw_index = 0; draw_index < 1000; ++draw_index) {
		float first_value = first_generator.next_unit_float();
		sequences_match = sequences_match && first_value == second_generator.next_unit_float();
		values_in_range = values_in_range && first_value >= 0.0f && first_value < 1.0f;
	}
	check(sequences_match, "seeded generator repeats exactly");
	check(values_in_range, "unit floats stay in [0, 1)");

	// Noise must stay in range and change smoothly, far from origin too
	bool noise_in_range = true;
	double largest_step = 0.0;
	for (int sample_index = 0; sample_index < 2000; ++sample_index) {
		double sample_x = 1.0e6 + sample_index * 0.01;
		double noise_value = smooth_value_noise(sample_x, -3.0e5, 42U);
		double next_value = smooth_value_noise(sample_x + 0.01, -3.0e5, 42U);
		noise_in_range = noise_in_range && noise_value >= 0.0 && noise_value <= 1.0;
		largest_step = std::max(largest_step, std::fabs(next_value - noise_value));
	}
	check(noise_in_range, "value noise stays in [0, 1] a million metres out");
	check(largest_step < 0.05, "value noise has no jumps between 1 cm samples");
}

void test_door_crossing()
{
	DoorPortal door;
	door.spawn(glm::vec3(0.0f), 0.0f, true);
	check(door.state == DoorState::rising, "door spawned from ground starts rising");
	glm::vec3 far_player(0.0f, 0.0f, 10.0f);
	for (int frame_index = 0; frame_index < 120; ++frame_index) door.update(1.0f / 60.0f, far_player);
	check(door.state == DoorState::closed, "door finishes rising and waits closed");

	// Walk straight at door from front side, one crossing expected
	int crossing_count = 0;
	glm::vec3 player_position(0.0f, 0.0f, 3.0f);
	for (int frame_index = 0; frame_index < 600; ++frame_index) {
		if (door.update(1.0f / 60.0f, player_position)) crossing_count++;
		if (door.open_fraction() > 0.7f || player_position.z > 2.3f) player_position.z -= 2.2f / 60.0f;
	}
	check(crossing_count == 1, "walking through open door counts exactly one crossing (" + std::to_string(crossing_count) + ")");

	// A fast step that jumps over door plane in one frame still counts
	DoorPortal fast_door;
	fast_door.spawn(glm::vec3(0.0f), 0.0f, false);
	for (int frame_index = 0; frame_index < 120; ++frame_index) fast_door.update(1.0f / 60.0f, glm::vec3(0.0f, 0.0f, 1.0f));
	fast_door.update(1.0f / 60.0f, glm::vec3(0.0f, 0.0f, 0.8f));
	check(fast_door.update(1.0f / 60.0f, glm::vec3(0.0f, 0.0f, -0.8f)), "big single step through door still counts");

	// Walking past beside door must not count
	DoorPortal side_door;
	side_door.spawn(glm::vec3(0.0f), 0.0f, false);
	bool side_crossing = false;
	for (int frame_index = 0; frame_index < 300; ++frame_index) {
		side_crossing = side_door.update(1.0f / 60.0f, glm::vec3(1.0f, 0.0f, 2.0f - frame_index * 0.02f)) || side_crossing;
	}
	check(!side_crossing, "passing beside door frame is not a crossing");
}

void test_trace_trail()
{
	TraceTrail trail;
	trail.reset(TrailStyle::ripples, glm::vec3(1.0f));
	for (int step_index = 0; step_index < 100; ++step_index) {
		trail.record_step(glm::vec3(0.0f, 0.0f, -0.1f * step_index), 0.0f, 0.1f, step_index < 50 ? 1.0f : 1.4f);
		trail.update(0.05f);
	}
	check(std::fabs(trail.total_distance_walked - 10.0f) < 1e-3f, "trail adds up walked distance");
	check(trail.mark_count() >= 13 && trail.mark_count() <= 15, "ripple marks are about 0.7 m apart (" + std::to_string(trail.mark_count()) + " marks)");

	// Origin shift moves marks with world
	glm::vec4 before_shift = trail.marks_for_tracer().back();
	trail.apply_origin_shift(glm::vec3(16.0f, 0.0f, -32.0f));
	glm::vec4 after_shift = trail.marks_for_tracer().back();
	check(std::fabs(after_shift.x - before_shift.x - 16.0f) < 1e-4f && std::fabs(after_shift.y - before_shift.y + 32.0f) < 1e-4f, "origin shift moves marks");
}

void test_camera_follows_player()
{
	ThirdPersonCamera follow_camera;
	follow_camera.orbit_distance = 3.6f;
	follow_camera.snap_behind(glm::vec3(5.0f, 0.0f, 5.0f), 0.0f);
	glm::vec3 eye_offset = follow_camera.eye_position - glm::vec3(5.0f, 0.0f, 5.0f);
	// Player faces minus z at yaw zero, so camera sits on plus z side
	check(eye_offset.z > 1.0f, "camera snaps behind player");
	check(std::fabs(glm::length(glm::vec2(eye_offset.x, eye_offset.z)) - 3.6f) < 1.2f, "camera keeps about orbit distance");

	follow_camera.set_eye_limits(glm::vec3(-1.0f, 0.3f, -1.0f), glm::vec3(1.0f, 2.0f, 1.0f), true);
	follow_camera.snap_behind(glm::vec3(0.0f), 0.0f);
	glm::vec3 limited_eye = follow_camera.eye_position;
	check(limited_eye.x <= 1.0f + 1e-4f && limited_eye.z <= 1.0f + 1e-4f && limited_eye.y <= 2.0f + 1e-4f, "eye stays inside room limits");
}

void test_idle_fidgets()
{
	std::vector<FidgetClip> fidget_clips = build_idle_fidget_clips();
	check(fidget_clips.size() == 3, "three fidgets: stretch, scratch and sassy");
	for (const FidgetClip &fidget_clip : fidget_clips) {
		check(fidget_clip.duration_seconds >= 2.5f && fidget_clip.duration_seconds <= 5.0f, fidget_clip.fidget_name + " is short, so it stays a small moment");
		bool every_motion_returns_to_idle = true;
		bool keys_in_order_and_inside_clip = true;
		for (const FidgetJointMotion &motion : fidget_clip.motions) {
			if (std::fabs(sample_fidget_keys(motion.keys, 0.0f)) > 1e-4f || std::fabs(sample_fidget_keys(motion.keys, fidget_clip.duration_seconds)) > 1e-4f) every_motion_returns_to_idle = false;
			for (size_t key_index = 0; key_index < motion.keys.size(); ++key_index) {
				if (motion.keys[key_index].time_seconds > fidget_clip.duration_seconds) keys_in_order_and_inside_clip = false;
				if (key_index > 0 && motion.keys[key_index].time_seconds <= motion.keys[key_index - 1].time_seconds) keys_in_order_and_inside_clip = false;
			}
			if (motion.motion_kind == FidgetMotionKind::turn) {
				for (const FidgetKey &key : motion.keys) {
					if (std::fabs(key.amount) > 20.0f) keys_in_order_and_inside_clip = false;
				}
			}
		}
		check(every_motion_returns_to_idle, fidget_clip.fidget_name + " starts and ends on plain idle pose");
		check(keys_in_order_and_inside_clip, fidget_clip.fidget_name + " keys rise in time, sit inside clip and turn no joint past 20 degrees");
	}

	std::vector<FidgetKey> ramp_keys = { { 1.0f, 0.0f }, { 2.0f, 10.0f } };
	check(std::fabs(sample_fidget_keys(ramp_keys, 1.5f) - 5.0f) < 1e-4f, "eased key sample is halfway at halfway");
	check(sample_fidget_keys(ramp_keys, 1.1f) < 1.0f, "eased key sample starts slowly");
	check(sample_fidget_keys(ramp_keys, 0.0f) == 0.0f && sample_fidget_keys(ramp_keys, 9.0f) == 10.0f, "samples hold flat outside keys");

	check(joint_name_matches("upper_arm_right", "upper_arm_right"), "exact joint name matches");
	check(joint_name_matches("upper_arm_right", "UpperArm.R"), "Blender style short side matches");
	check(!joint_name_matches("upper_arm_right", "UpperArm.L"), "other side does not match");
	check(!joint_name_matches("upper_arm_right", "forearm_right"), "different bone does not match");
	check(!joint_name_matches("hand_left", "hand_right"), "left never picks right");

	float shortest_wait = 1e9f, longest_wait = 0.0f;
	for (unsigned int fidget_count = 0; fidget_count < 200; ++fidget_count) {
		float wait_seconds = seconds_until_next_fidget(fidget_count);
		shortest_wait = std::min(shortest_wait, wait_seconds);
		longest_wait = std::max(longest_wait, wait_seconds);
	}
	check(shortest_wait >= 14.0f && longest_wait <= 26.0f, "fidgets come 14 to 26 seconds apart");
	check(longest_wait - shortest_wait > 6.0f, "wait between fidgets varies");
	check(seconds_until_next_fidget(7) == seconds_until_next_fidget(7), "wait is repeatable for one count");

	// Every joint a fidget moves exists in her model, so none is skipped in game
	tinygltf::Model character_model;
	tinygltf::TinyGLTF gltf_loader;
	std::string error_text, warning_text;
	bool character_loaded = gltf_loader.LoadBinaryFromFile(&character_model, &error_text, &warning_text, resolve_resource_path("model/character.glb"));
	check(character_loaded, "character.glb loads");
	if (!character_loaded) return;
	for (const FidgetClip &fidget_clip : fidget_clips) {
		for (const FidgetJointMotion &motion : fidget_clip.motions) {
			bool joint_found = false;
			for (const tinygltf::Node &node : character_model.nodes) {
				if (joint_name_matches(motion.joint_name, node.name)) joint_found = true;
			}
			check(joint_found, fidget_clip.fidget_name + " finds joint " + motion.joint_name + " in character.glb");
		}
	}
}

void test_world_sequence()
{
	std::vector<WorldDefinition> world_sequence = build_world_sequence();
	std::vector<std::string> expected_names = { "house", "desert", "snow forest", "flower field", "pool rooms", "stairwell", "sky mirror" };
	check(world_sequence.size() == expected_names.size(), "seven worlds in sequence");
	const WorldDefinition &stair_world = world_sequence[5];
	check(stair_world.descent_rise_per_metre > 0.0f && stair_world.is_corridor, "stairwell descends along a corridor");
	for (size_t world_index = 0; world_index < std::min(world_sequence.size(), expected_names.size()); ++world_index) {
		check(world_sequence[world_index].world_name == expected_names[world_index], "world " + std::to_string(world_index) + " is " + expected_names[world_index]);
	}
	check(!world_sequence.front().is_infinite, "walk starts in closed house");

	std::set<uint32_t> seen_seeds;
	for (const WorldDefinition &world : world_sequence) {
		if (world.is_infinite) {
			check(world.door_spawn_distance > 0.0f, world.world_name + " has a door distance");
			check(!world.scatter_rules.empty(), world.world_name + " has foreground props");
		}
		seen_seeds.insert(world.base_seed);
		for (const ScatterRule &scatter_rule : world.scatter_rules) {
			check(scatter_rule.prop_name.find("low_cloud") == std::string::npos, world.world_name + " has no 3D clouds");
		}
	}
	check(seen_seeds.size() == world_sequence.size(), "every world has its own seed");
	bool pool_has_room_variants = false;
	for (const ScatterRule &scatter_rule : world_sequence[4].scatter_rules) {
		pool_has_room_variants = pool_has_room_variants || (scatter_rule.prop_name == "pool_dressing" && scatter_rule.variant_count == 3);
	}
	check(pool_has_room_variants, "pool rooms pick between three dressings");
	const WorldDefinition &sky_world = world_sequence.back();
	bool has_building = !sky_world.fixed_placements.empty() && sky_world.fixed_placements.front().prop_name == "white_arrival_building";
	check(has_building, "sky mirror starts in white building");
	check(sky_world.arrival_clearing_radius > 8.0f, "no props scattered inside arrival building");
	// Player arrives at origin and walks out through front opening, so origin must not sit inside any wall
	bool start_is_free = true;
	bool front_opening_is_free = true;
	for (const glm::vec4 &rectangle : sky_world.blocking_rectangles) {
		start_is_free = start_is_free && !(rectangle.x < 0.0f && rectangle.z > 0.0f && rectangle.y < 0.0f && rectangle.w > 0.0f);
		front_opening_is_free = front_opening_is_free && !(rectangle.x < 0.0f && rectangle.z > 0.0f && rectangle.y < -2.8f && rectangle.w > -2.8f);
	}
	check(start_is_free, "arrival point is clear of building walls");
	check(front_opening_is_free, "front opening of building is clear to walk through");
}
}

int main()
{
	run_test("hash and noise are deterministic and smooth", test_hash_noise);
	run_test("door crossing", test_door_crossing);
	run_test("trace trail and water wakes", test_trace_trail);
	run_test("third person camera", test_camera_follows_player);
	run_test("idle fidgets", test_idle_fidgets);
	run_test("world sequence data", test_world_sequence);
	std::cout << passed_check_count << " checks passed, " << failed_check_count << " failed" << std::endl;
	return failed_check_count;
}
