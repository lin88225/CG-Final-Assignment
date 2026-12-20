// Unit tests for parts that run without a window: noise, BVH, tracer, doors, trail, dialogue and world data
// Run with "ctest" in build folder, or "./unbounded_tests" directly. Exit code is number of failed checks

#include <core/hash_noise.h>
#include <core/third_person_camera.h>
#include <raytrace/bounding_volume_hierarchy.h>
#include <raytrace/cpu_ray_tracer.h>
#include <world/door_portal.h>
#include <world/trace_trail.h>
#include <world/world_definitions.h>
#include <world/procedural_meshes.h>
#include <character/idle_fidget.h>
#include <core/resource_paths.h>

#include <tiny_gltf.h>

#include <glm/gtc/matrix_transform.hpp>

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

// Reference ray triangle test, slow but plain, used to check BVH answers
bool brute_force_closest(const std::vector<TracerTriangle> &triangles, const TracerRay &ray, float &closest_distance)
{
	closest_distance = 1e30f;
	for (const TracerTriangle &triangle : triangles) {
		glm::vec3 direction_cross_ac = glm::cross(ray.direction, triangle.edge_ac);
		float determinant = glm::dot(triangle.edge_ab, direction_cross_ac);
		if (std::fabs(determinant) < 1e-9f) continue;
		float inverse_determinant = 1.0f / determinant;
		glm::vec3 origin_offset = ray.origin - triangle.vertex_a;
		float barycentric_u = glm::dot(origin_offset, direction_cross_ac) * inverse_determinant;
		if (barycentric_u < 0.0f || barycentric_u > 1.0f) continue;
		glm::vec3 offset_cross_ab = glm::cross(origin_offset, triangle.edge_ab);
		float barycentric_v = glm::dot(ray.direction, offset_cross_ab) * inverse_determinant;
		if (barycentric_v < 0.0f || barycentric_u + barycentric_v > 1.0f) continue;
		float hit_distance = glm::dot(triangle.edge_ac, offset_cross_ab) * inverse_determinant;
		if (hit_distance > 1e-4f && hit_distance < closest_distance) closest_distance = hit_distance;
	}
	return closest_distance < 1e29f;
}

TracerRay make_test_ray(glm::vec3 origin, glm::vec3 direction)
{
	TracerRay ray;
	ray.origin = origin;
	ray.direction = glm::normalize(direction);
	ray.inverse_direction = 1.0f / ray.direction;
	return ray;
}

std::vector<TracerTriangle> make_random_triangle_soup(uint32_t seed_value, int triangle_count)
{
	SeededRandom random_source(seed_value);
	std::vector<TracerTriangle> triangles;
	for (int triangle_index = 0; triangle_index < triangle_count; ++triangle_index) {
		glm::vec3 centre(random_source.next_range(-20.0f, 20.0f), random_source.next_range(-5.0f, 5.0f), random_source.next_range(-20.0f, 20.0f));
		auto random_offset = [&]() { return glm::vec3(random_source.next_range(-1.0f, 1.0f), random_source.next_range(-1.0f, 1.0f), random_source.next_range(-1.0f, 1.0f)); };
		triangles.push_back(make_tracer_triangle(centre + random_offset(), centre + random_offset(), centre + random_offset(),
			glm::vec2(0.0f), glm::vec2(1.0f, 0.0f), glm::vec2(0.0f, 1.0f), glm::vec3(1.0f), 0U));
	}
	return triangles;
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

void test_bvh_matches_brute_force()
{
	std::vector<TracerTriangle> triangles = make_random_triangle_soup(77U, 1500);
	BoundingVolumeHierarchy hierarchy;
	hierarchy.build(triangles);
	check(hierarchy.triangle_count() == triangles.size(), "BVH keeps every triangle");

	SeededRandom random_source(5U);
	int mismatch_count = 0, any_hit_mismatch_count = 0, hit_count = 0;
	for (int ray_index = 0; ray_index < 3000; ++ray_index) {
		glm::vec3 origin(random_source.next_range(-30.0f, 30.0f), random_source.next_range(-8.0f, 8.0f), random_source.next_range(-30.0f, 30.0f));
		glm::vec3 target(random_source.next_range(-20.0f, 20.0f), random_source.next_range(-5.0f, 5.0f), random_source.next_range(-20.0f, 20.0f));
		TracerRay ray = make_test_ray(origin, target - origin);
		float reference_distance = 0.0f;
		bool reference_hit = brute_force_closest(triangles, ray, reference_distance);
		RayHit bvh_hit;
		bool bvh_found = hierarchy.intersect_closest(ray, 1e30f, bvh_hit);
		if (reference_hit) hit_count++;
		if (reference_hit != bvh_found || (reference_hit && std::fabs(reference_distance - bvh_hit.distance) > 1e-3f)) mismatch_count++;
		if (hierarchy.intersect_any(ray, 1e30f) != reference_hit) any_hit_mismatch_count++;
	}
	check(hit_count > 300, "test rays actually hit something");
	check(mismatch_count == 0, "closest hit matches brute force on all 3000 rays (" + std::to_string(mismatch_count) + " differ)");
	check(any_hit_mismatch_count == 0, "any hit agrees with closest hit (" + std::to_string(any_hit_mismatch_count) + " differ)");

	// Shadow rays skip triangles whose material lets light through
	std::vector<uint8_t> blocks_light = { 0 };
	TracerRay downward_ray = make_test_ray(glm::vec3(0.0f, 50.0f, 0.0f), glm::vec3(0.01f, -1.0f, 0.02f));
	float unused_distance = 0.0f;
	if (brute_force_closest(triangles, downward_ray, unused_distance)) {
		check(!hierarchy.intersect_any(downward_ray, 1e30f, &blocks_light), "material without shadow lets shadow ray through");
	}
}

void test_cpu_ray_tracer_runs_threaded()
{
	// Ground quad under a sky, camera looking down at it
	auto static_triangles = std::make_shared<std::vector<TracerTriangle>>();
	glm::vec3 corners[4] = { glm::vec3(-20, 0, -20), glm::vec3(20, 0, -20), glm::vec3(20, 0, 20), glm::vec3(-20, 0, 20) };
	static_triangles->push_back(make_tracer_triangle(corners[0], corners[2], corners[1], glm::vec2(0), glm::vec2(1, 1), glm::vec2(1, 0), glm::vec3(0.8f), 0U));
	static_triangles->push_back(make_tracer_triangle(corners[0], corners[3], corners[2], glm::vec2(0), glm::vec2(0, 1), glm::vec2(1, 1), glm::vec3(0.8f), 0U));

	auto scene_snapshot = std::make_shared<TracerSceneSnapshot>();
	scene_snapshot->static_triangles = static_triangles;
	scene_snapshot->static_geometry_version = 1;
	scene_snapshot->materials.push_back(TracerMaterial());
	TracerFrameSettings &frame_settings = scene_snapshot->frame_settings;
	frame_settings.camera_position = glm::vec3(0.0f, 3.0f, 6.0f);
	glm::mat4 projection_matrix = glm::perspective(glm::radians(60.0f), 4.0f / 3.0f, 0.1f, 300.0f);
	glm::mat4 view_matrix = glm::lookAt(frame_settings.camera_position, glm::vec3(0.0f), glm::vec3(0.0f, 1.0f, 0.0f));
	frame_settings.inverse_view_projection = glm::inverse(projection_matrix * view_matrix);
	frame_settings.key_light_direction = glm::normalize(glm::vec3(0.3f, 1.0f, 0.2f));
	frame_settings.key_light_colour = glm::vec3(2.0f);
	frame_settings.ambient_sky_colour = glm::vec3(0.4f);
	frame_settings.ambient_ground_colour = glm::vec3(0.2f);
	frame_settings.sky_zenith_colour = glm::vec3(0.1f, 0.2f, 0.6f);
	frame_settings.sky_horizon_colour = glm::vec3(0.6f, 0.7f, 0.9f);
	frame_settings.celestial_direction = frame_settings.key_light_direction;
	frame_settings.celestial_colour = glm::vec3(3.0f);
	frame_settings.fog_colour = glm::vec3(0.5f);

	CpuRayTracer ray_tracer;
	ray_tracer.start(64, 48);
	check(ray_tracer.worker_count() >= 1, "tracer has at least one worker thread");
	ray_tracer.submit_snapshot(scene_snapshot, true);
	std::vector<glm::vec3> traced_pixels;
	int samples_per_pixel = 0;
	bool image_ready = false;
	auto start_time = std::chrono::steady_clock::now();
	while (!image_ready && std::chrono::steady_clock::now() - start_time < std::chrono::seconds(10)) {
		int image_width = 0, image_height = 0;
		image_ready = ray_tracer.take_finished_image(traced_pixels, samples_per_pixel, image_width, image_height);
		if (!image_ready) std::this_thread::sleep_for(std::chrono::milliseconds(5));
	}
	ray_tracer.stop();
	check(image_ready, "tracer delivers an image within 10 s");
	check(traced_pixels.size() == 64u * 48u, "image has 64 by 48 pixels");
	bool all_finite = true;
	float brightness_sum = 0.0f;
	for (const glm::vec3 &pixel : traced_pixels) {
		all_finite = all_finite && std::isfinite(pixel.r) && std::isfinite(pixel.g) && std::isfinite(pixel.b) && pixel.r >= 0.0f;
		brightness_sum += pixel.r + pixel.g + pixel.b;
	}
	check(all_finite, "every traced pixel is finite and not negative");
	check(brightness_sum > 0.0f, "lit ground and sky make a non black image");

	// Stopping while a frame is in flight must not hang, worker threads are shared across frames
	for (int cycle_index = 0; cycle_index < 5; ++cycle_index) {
		CpuRayTracer cycling_tracer;
		cycling_tracer.start(48, 36);
		cycling_tracer.submit_snapshot(scene_snapshot, true);
		std::this_thread::sleep_for(std::chrono::milliseconds(3 * cycle_index));
		cycling_tracer.stop();
	}
	check(true, "tracer starts and stops five times with frames in flight");
}

void test_glass_refraction()
{
	// Glass ball in front of an empty sky: light passing through must stay finite and no brighter than sky
	MeshData orb_mesh = prop_meshes::build_glass_orb();
	auto static_triangles = std::make_shared<std::vector<TracerTriangle>>();
	bool faces_point_out = true;
	for (size_t index_offset = 0; index_offset + 2 < orb_mesh.indices.size(); index_offset += 3) {
		const MeshVertex &vertex_a = orb_mesh.vertices[orb_mesh.indices[index_offset]];
		const MeshVertex &vertex_b = orb_mesh.vertices[orb_mesh.indices[index_offset + 1]];
		const MeshVertex &vertex_c = orb_mesh.vertices[orb_mesh.indices[index_offset + 2]];
		TracerTriangle orb_triangle = make_tracer_triangle(vertex_a.position, vertex_b.position, vertex_c.position, glm::vec2(0.0f), glm::vec2(0.0f), glm::vec2(0.0f), vertex_a.colour, 0U);
		glm::vec3 face_centre = (vertex_a.position + vertex_b.position + vertex_c.position) / 3.0f;
		faces_point_out = faces_point_out && glm::dot(orb_triangle.face_normal, face_centre - glm::vec3(0.0f, 0.5f, 0.0f)) > 0.0f;
		static_triangles->push_back(orb_triangle);
	}
	check(faces_point_out, "every glass ball face points outward");
	auto scene_snapshot = std::make_shared<TracerSceneSnapshot>();
	scene_snapshot->static_triangles = static_triangles;
	scene_snapshot->static_geometry_version = 1;
	TracerMaterial glass_material;
	glass_material.glass_refractive_index = 1.5f;
	glass_material.casts_shadow = false;
	scene_snapshot->materials.push_back(glass_material);
	TracerFrameSettings &frame_settings = scene_snapshot->frame_settings;
	frame_settings.camera_position = glm::vec3(0.0f, 0.5f, 3.0f);
	glm::mat4 projection_matrix = glm::perspective(glm::radians(30.0f), 1.0f, 0.1f, 100.0f);
	glm::mat4 view_matrix = glm::lookAt(frame_settings.camera_position, glm::vec3(0.0f, 0.5f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f));
	frame_settings.inverse_view_projection = glm::inverse(projection_matrix * view_matrix);
	frame_settings.sky_zenith_colour = glm::vec3(0.1f, 0.2f, 0.6f);
	frame_settings.sky_horizon_colour = glm::vec3(0.5f, 0.6f, 0.9f);
	frame_settings.celestial_direction = glm::normalize(glm::vec3(0.3f, 0.7f, -0.5f));
	frame_settings.celestial_colour = glm::vec3(5.0f);
	frame_settings.celestial_angular_radius = 0.035f;
	frame_settings.key_light_direction = frame_settings.celestial_direction;
	CpuRayTracer ray_tracer;
	ray_tracer.start(32, 32);
	ray_tracer.submit_snapshot(scene_snapshot, true);
	std::vector<glm::vec3> traced_pixels;
	int samples_per_pixel = 0, image_width = 0, image_height = 0;
	bool image_ready = false;
	for (int wait_index = 0; wait_index < 2000 && !image_ready; ++wait_index) {
		image_ready = ray_tracer.take_finished_image(traced_pixels, samples_per_pixel, image_width, image_height);
		if (!image_ready) std::this_thread::sleep_for(std::chrono::milliseconds(5));
	}
	ray_tracer.stop();
	check(image_ready, "glass scene traced");
	if (!image_ready) return;
	glm::vec3 centre_pixel = traced_pixels[16 * 32 + 16];
	check(std::isfinite(centre_pixel.r) && centre_pixel.r < 2.0f, "light through glass ball stays finite and no brighter than sky");
	// Glass tint is blue green, so red drops more than blue through ball
	check(centre_pixel.b > centre_pixel.r, "glass tints light it lets through");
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

	std::vector<glm::vec4> wake_sources = trail.recent_wake_sources(24, 1.0f);
	bool ordered_newest_first = true;
	bool within_age_limit = true;
	for (size_t source_index = 0; source_index < wake_sources.size(); ++source_index) {
		within_age_limit = within_age_limit && wake_sources[source_index].z <= 1.0f;
		if (source_index > 0) ordered_newest_first = ordered_newest_first && wake_sources[source_index].z >= wake_sources[source_index - 1].z;
	}
	check(!wake_sources.empty(), "recent steps give wake sources");
	check(ordered_newest_first, "wake sources come newest first");
	check(within_age_limit, "wake sources respect age limit");
	check(trail.recent_wake_sources(3, 100.0f).size() == 3, "wake list respects count limit");
	check(std::fabs(wake_sources.front().w - 1.4f) < 1e-5f, "running step keeps its stronger wake");

	// Origin shift moves marks with world so wakes stay under feet
	glm::vec4 before_shift = trail.recent_wake_sources(1, 100.0f).front();
	trail.apply_origin_shift(glm::vec3(16.0f, 0.0f, -32.0f));
	glm::vec4 after_shift = trail.recent_wake_sources(1, 100.0f).front();
	check(std::fabs(after_shift.x - before_shift.x - 16.0f) < 1e-4f && std::fabs(after_shift.y - before_shift.y + 32.0f) < 1e-4f, "origin shift moves wake sources");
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
	check(std::fabs(world_sequence[4].standing_water_depth - 0.3f) < 1e-4f, "pool rooms water comes up to shins");
	check(world_sequence.back().standing_water_depth == 0.0f, "sky mirror is walked on top of");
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
	run_test("BVH matches brute force", test_bvh_matches_brute_force);
	run_test("CPU ray tracer runs on threads", test_cpu_ray_tracer_runs_threaded);
	run_test("glass refraction", test_glass_refraction);
	run_test("door crossing", test_door_crossing);
	run_test("trace trail and water wakes", test_trace_trail);
	run_test("third person camera", test_camera_follows_player);
	run_test("idle fidgets", test_idle_fidgets);
	run_test("world sequence data", test_world_sequence);
	std::cout << passed_check_count << " checks passed, " << failed_check_count << " failed" << std::endl;
	return failed_check_count;
}
