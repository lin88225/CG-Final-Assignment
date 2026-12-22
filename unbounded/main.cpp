#include <glad/gl.h>
#include <GLFW/glfw3.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <character/skinned_character.h>
#include <core/resource_paths.h>
#include <core/third_person_camera.h>
#include <raytrace/cpu_ray_tracer.h>
#include <render/frame_pipeline.h>
#include <render/text_overlay.h>
#include <render/dialogue_bubble.h>
#include <core/dialogue_director.h>
#include <core/controls_card_text.h>
#include <core/player_name.h>
#include <audio/footstep_player.h>
#include <core/hash_noise.h>
#include <world/weather_particles.h>
#include <render/texture_library.h>
#include <world/door_portal.h>
#include <world/flower_flattening.h>
#include <world/trace_trail.h>
#include <world/world_definitions.h>
#include <world/world_streamer.h>

#include <stb_image_write.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iomanip>
#include <iostream>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

namespace {

// Window and internal resolution the scene is drawn at
int window_width = 1024;
int window_height = 768;
const int internal_width = 800;
const int internal_height = 600;
const float field_of_view_degrees = 60.0f;

enum class TransitionPhase { none, fading_out, fading_in };

// Step of scripted capture used to make report figures without a person at keyboard
struct CaptureStep {
	int world_index;
	float walk_seconds;
	float turn_rate;
	bool tracing_enabled;
	int settle_frames;
	int debug_view;
	std::string file_name;
	// Orbit offset so a step can look at character from front or side
	float camera_yaw_offset = 0.0f;
	// Zero keeps whatever distance current world set
	float camera_distance = 0.0f;
	// Shows speech bubble with current line fully typed
	bool show_dialogue = false;
	// Starts this idle fidget when step begins, settle frames then set how far into it picture is taken
	std::string fidget_name;
};

struct ApplicationState {
	GLFWwindow *window = nullptr;

	std::vector<WorldDefinition> world_sequence;
	int current_world_index = 0;
	uint32_t world_visit_count = 0;

	TextureLibrary texture_library;
	PropCatalogue prop_catalogue;
	WorldStreamer world_streamer;
	FramePipeline frame_pipeline;
	TextOverlay text_overlay;
	DialogueBubble dialogue_bubble;
	DialogueDirector dialogue_director;
	DoorState previous_exit_door_state = DoorState::hidden;
	SkinnedCharacter player_character;
	ThirdPersonCamera follow_camera;
	TraceTrail trace_trail;
	DoorPortal exit_door;
	DoorPortal entry_door;
	CpuRayTracer ray_tracer;

	// Player
	glm::vec3 player_position = glm::vec3(0.0f);
	float player_yaw = 0.0f;
	float walk_blend = 0.0f;
	float walk_animation_time = 0.0f;
	// Flat surface of standing water in local coordinates, ground at arrival point plus world's water depth
	float standing_water_level = 0.0f;
	uint32_t particle_material_index = 0;
	// Half walk cycles counted so far, a footstep sounds each time this changes
	long long footfall_count = 0;
	// Whether each foot was planted last frame, a step plays when one goes from lifted to planted
	// How far body still hovers above tread after a step down, and which tread she stood on last
	float stair_height_lag = 0.0f;
	int previous_tread_index = 0;
	std::vector<bool> foot_was_planted;
	// Foot heights from last frame, used to see where each foot is heading
	std::vector<float> previous_foot_heights;
	FootstepPlayer footstep_player;
	float idle_animation_time = 0.0f;
	// Idle fidgets: she stretches, scratches her head or cocks a hip after standing still a while
	float seconds_standing_still = 0.0f;
	float next_fidget_after_seconds = seconds_until_next_fidget(0);
	unsigned int fidget_count = 0;
	int last_fidget_index = -1;
	float player_yaw_last_frame = 0.0f;
	float scripted_forward_input = 0.0f;
	float scripted_turn_input = 0.0f;

	// Transition between worlds
	TransitionPhase transition_phase = TransitionPhase::none;
	float transition_timer = 0.0f;

	// Toggles
	RenderToggles render_toggles;
	bool show_frame_rate = true;
	// Controls card opens first thing in a normal run, H brings it back
	bool controls_card_open = false;
	// Name card comes first, controls card follows once player presses enter
	bool name_entry_open = false;
	float name_card_appear = 0.0f;
	std::string typed_name;
	float controls_card_appear = 0.0f;
	ControlsCardContent controls_card_content = build_controls_card_content();
	bool tracing_enabled = true;
	float trace_blend_strength = 1.0f;
	// Share of full blend kept while walking or turning, the warp keeps it lined up with raster picture
	float moving_blend_share = 0.55f;
	bool save_screenshot_requested = false;
	int benchmark_exit_code = 0;

	// Mouse buttons held, right drag steers, both walk forward, middle walks back
	bool left_button_held = false;
	bool right_button_held = false;
	bool middle_button_held = false;

	// Mouse orbit
	bool mouse_dragging = false;
	double last_cursor_x = 0.0, last_cursor_y = 0.0;
	float seconds_since_orbit_input = 10.0f;

	// Ray tracer bridge
	GLuint traced_texture = 0;
	int traced_texture_width = 0, traced_texture_height = 0;
	// Camera and first hit distances of the traced picture on screen, so it can be warped to the live camera
	GLuint traced_distance_texture = 0;
	std::vector<float> traced_distances;
	glm::mat4 traced_view_projection = glm::mat4(1.0f);
	glm::vec3 traced_camera_position = glm::vec3(0.0f);
	// Pictures still to arrive before warping is trusted again, set when local coordinates jump
	int traced_pictures_to_skip = 2;
	int traced_samples_per_pixel = 0;
	std::vector<glm::vec3> traced_pixels;
	std::shared_ptr<const std::vector<TracerTriangle>> gathered_static_triangles;
	uint64_t gathered_streamer_version = 0;
	uint64_t tracer_static_version = 0;
	glm::vec3 gather_centre = glm::vec3(1e9f);
	// Distance walked when tracer last took flower shapes
	float gathered_distance_walked = 0.0f;
	std::vector<TracerMaterial> tracer_materials;
	glm::mat4 last_submitted_view_projection = glm::mat4(0.0f);
	float smoothed_blend_weight = 0.0f;
	bool tracer_waiting_for_snapshot = true;

	// Frame timing
	float frames_per_second = 0.0f;
	float frame_milliseconds = 0.0f;
	float elapsed_seconds = 0.0f;

	// Capture mode
	bool capture_mode = false;
	bool capture_character_only = false;
	// Only steps whose file name starts with this run, empty runs all
	std::string capture_name_prefix;
	std::string capture_folder;
	std::vector<CaptureStep> capture_steps;
	size_t capture_step_index = 0;
	float capture_step_timer = 0.0f;
	int capture_settle_counter = 0;
};

// Benchmark: each world twice, once raster only while walking, once with tracing on while standing
struct BenchmarkResult {
	std::string world_name;
	float raster_only_frames_per_second = 0.0f;
	float raster_with_tracing_frames_per_second = 0.0f;
	float traced_frames_per_second = 0.0f;
};

struct BenchmarkState {
	bool enabled = false;
	float phase_seconds = 6.0f;
	// Frames in first part of each phase are skipped while chunks stream in and tracer warms up
	float warm_up_seconds = 1.5f;
	// Profile mode times each render pass per world instead of checking targets
	bool profile_passes = false;
	// Vsync on gives frame rates as a player sees them, off shows what machine could reach
	bool vsync_enabled = false;
	int world_index = -1;
	int phase_index = 0;
	float phase_timer = 0.0f;
	int measured_frame_count = 0;
	float measured_seconds = 0.0f;
	std::vector<BenchmarkResult> results;
};

// Requirement thresholds from brief
const float required_raster_frames_per_second = 15.0f;
const float required_traced_frames_per_second = 1.0f;

// Render self test: draws every world with and without tracing and checks what reached screen
struct SelfTestState {
	bool enabled = false;
	int world_index = -1;
	int frames_in_world = 0;
	int failed_check_count = 0;
};

ApplicationState application;
BenchmarkState benchmark;
SelfTestState self_test;

void key_callback(GLFWwindow *window, int key, int scancode, int action, int mode);
void character_callback(GLFWwindow *window, unsigned int code_point);
void scroll_callback(GLFWwindow *window, double offset_x, double offset_y);
void mouse_button_callback(GLFWwindow *window, int button, int action, int mods);
void cursor_callback(GLFWwindow *window, double cursor_x, double cursor_y);

const WorldDefinition &current_world()
{
	return application.world_sequence[application.current_world_index];
}

// House reached again after last world, walk is over
bool is_back_home()
{
	return application.current_world_index == 0 && application.world_visit_count > application.world_sequence.size();
}

glm::vec3 forward_from_yaw(float yaw_radians)
{
	return glm::vec3(-std::sin(yaw_radians), 0.0f, -std::cos(yaw_radians));
}

void rebuild_tracer_materials()
{
	application.tracer_materials.clear();
	for (size_t prop_index = 0; prop_index < application.prop_catalogue.size(); ++prop_index) {
		const CatalogueProp &catalogue_prop = application.prop_catalogue.at(static_cast<int>(prop_index));
		TracerMaterial prop_material;
		prop_material.albedo_image = application.texture_library.get(catalogue_prop.material.texture_name).cpu_image;
		prop_material.emissive_strength = catalogue_prop.material.emissive_strength;
		prop_material.mirror_reflectivity = catalogue_prop.material.mirror_reflectivity;
		prop_material.casts_shadow = catalogue_prop.material.casts_shadow;
		prop_material.glass_refractive_index = catalogue_prop.material.glass_refractive_index;
		application.tracer_materials.push_back(prop_material);
	}
	// Ground material follows props
	TracerMaterial ground_material;
	ground_material.albedo_image = application.texture_library.get(current_world().ground_texture).cpu_image;
	ground_material.mirror_reflectivity = current_world().ground_mirror_reflectivity;
	ground_material.is_open_water = current_world().ground_is_open_water;
	application.tracer_materials.push_back(ground_material);
	application.player_character.append_tracer_materials(application.tracer_materials);
	// Weather particles last: flat lit colour like particles.frag, and they never block light
	TracerMaterial particle_material;
	particle_material.emissive_strength = 1.0f;
	particle_material.casts_shadow = false;
	application.particle_material_index = static_cast<uint32_t>(application.tracer_materials.size());
	application.tracer_materials.push_back(particle_material);
}

void enter_world(int world_index)
{
	application.current_world_index = world_index;
	application.world_visit_count++;
	const WorldDefinition &world = current_world();
	application.world_streamer.begin_world(&world, application.world_visit_count, &application.prop_catalogue);
	application.trace_trail.reset(world.trail_style, world.trail_colour);
	application.stair_height_lag = 0.0f;
	application.previous_tread_index = 0;

	if (world.is_infinite) {
		application.player_position = glm::vec3(0.0f, application.world_streamer.ground_height_at(0.0f, 0.0f), 0.0f);
		application.player_yaw = 0.0f;
		// Door player just came through stands behind, then shuts and sinks away
		// Placed behind camera so it never blocks view, orbit round to watch it shut
		application.entry_door.spawn_open_behind(glm::vec3(0.0f, application.world_streamer.ground_height_at(0.0f, 5.5f), 5.5f), 0.0f);
		application.exit_door.hide();
	} else {
		application.player_position = glm::vec3(0.0f, 0.0f, 0.45f);
		application.player_yaw = 0.0f;
		application.entry_door.hide();
		application.exit_door.spawn(world.fixed_door_position, 0.0f, false);
	}
	application.standing_water_level = application.world_streamer.ground_height_at(0.0f, 0.0f) + world.standing_water_depth;
	bool limit_camera = !world.is_infinite || world.is_corridor;
	if (!world.is_infinite) {
		application.follow_camera.set_eye_limits(glm::vec3(-1.75f, 0.3f, -1.75f), glm::vec3(1.75f, 2.3f, 1.3f), true);
	} else if (world.is_corridor && world.descent_rise_per_metre > 0.0f) {
		// Stairwell: eye kept between walls, free to follow her down
		application.follow_camera.set_eye_limits(glm::vec3(-1.6f, -1e9f, -1e9f), glm::vec3(1.6f, 1e9f, 1e9f), true);
	} else if (world.is_corridor) {
		// Eye stays inside cross wall openings so it never cuts through tiles
		application.follow_camera.set_eye_limits(glm::vec3(-1.35f, 0.3f, -1e9f), glm::vec3(1.35f, 2.9f, 1e9f), true);
	} else {
		application.follow_camera.set_eye_limits(glm::vec3(0.0f), glm::vec3(0.0f), limit_camera);
	}
	// Closer camera in small room, usual distance outside
	application.follow_camera.orbit_distance = world.camera_orbit_distance > 0.0f ? world.camera_orbit_distance : (world.is_infinite ? 3.6f : 2.6f);
	application.follow_camera.orbit_pitch = world.camera_orbit_pitch > 0.0f ? world.camera_orbit_pitch : 0.2f;
	// Limits first, so snapped eye already sits inside room
	application.follow_camera.snap_behind(application.player_position, application.player_yaw);

	rebuild_tracer_materials();
	application.ray_tracer.forget_everything();
	application.gather_centre = glm::vec3(1e9f);
	application.tracer_waiting_for_snapshot = true;
	// Traced picture of last world must not blend into this one
	application.traced_samples_per_pixel = 0;
	application.traced_texture_width = 0;
	application.traced_texture_height = 0;
	application.traced_pictures_to_skip = 2;
	application.smoothed_blend_weight = 0.0f;
	// Sequence has looped once visits outnumber worlds
	application.dialogue_director.on_enter_world(world.world_name, application.world_visit_count > application.world_sequence.size());
	std::cout << "Entered world " << world.world_name << std::endl;
}

void advance_to_next_world()
{
	if (is_back_home()) return;
	// Last door leads back to bedroom
	int next_world_index = (application.current_world_index + 1) % static_cast<int>(application.world_sequence.size());
	enter_world(next_world_index);
}

void apply_origin_shift(glm::vec3 origin_shift)
{
	application.player_position += origin_shift;
	application.follow_camera.apply_origin_shift(origin_shift);
	application.trace_trail.apply_origin_shift(origin_shift);
	application.exit_door.apply_origin_shift(origin_shift);
	application.entry_door.apply_origin_shift(origin_shift);
	application.gather_centre += origin_shift;
	// Traced picture stays valid if its camera moves with the world, picture still being traced does not
	application.traced_view_projection *= glm::translate(glm::mat4(1.0f), -origin_shift);
	application.traced_camera_position += origin_shift;
	application.traced_pictures_to_skip = 2;
}

// Local origin in absolute ground coordinates, wrapped into one water pattern period
glm::vec2 water_world_offset()
{
	glm::dvec2 absolute_origin = application.world_streamer.absolute_origin();
	// Water pattern repeats every 256 m, so wrapping here is exact and never shows a seam
	auto wrap_into_period = [](double coordinate) { return static_cast<float>(coordinate - 256.0 * std::floor(coordinate / 256.0)); };
	return glm::vec2(wrap_into_period(absolute_origin.x), wrap_into_period(absolute_origin.y));
}

// Plane of the exit door while she is walking into its opening, so her body is cut away at the doorway and she seems to step into the dark
// Zero when she is not near an open door
glm::vec4 character_clip_plane()
{
	const DoorPortal &door = application.exit_door;
	bool near_open_door = door.is_visible() && door.is_open() && door.distance_to(application.player_position) < 2.5f;
	return near_open_door ? door.doorway_plane() : glm::vec4(0.0f);
}

glm::mat4 character_model_matrix()
{
	glm::mat4 model_matrix = glm::translate(glm::mat4(1.0f), application.player_position);
	return glm::rotate(model_matrix, application.player_yaw, glm::vec3(0.0f, 1.0f, 0.0f));
}

void update_player(float delta_seconds)
{
	GLFWwindow *window = application.window;
	float forward_input = application.scripted_forward_input;
	float turn_input = application.scripted_turn_input;
	bool is_running = false;
	// Keys are read relative to camera, W away from it and D to right of screen
	float key_forward = 0.0f, key_side = 0.0f;
	if (!application.capture_mode && !application.controls_card_open && !application.name_entry_open && application.transition_phase == TransitionPhase::none) {
		if (glfwGetKey(window, GLFW_KEY_W) == GLFW_PRESS || glfwGetKey(window, GLFW_KEY_UP) == GLFW_PRESS) key_forward += 1.0f;
		if (glfwGetKey(window, GLFW_KEY_S) == GLFW_PRESS || glfwGetKey(window, GLFW_KEY_DOWN) == GLFW_PRESS) key_forward -= 1.0f;
		if (glfwGetKey(window, GLFW_KEY_D) == GLFW_PRESS || glfwGetKey(window, GLFW_KEY_RIGHT) == GLFW_PRESS) key_side += 1.0f;
		if (glfwGetKey(window, GLFW_KEY_A) == GLFW_PRESS || glfwGetKey(window, GLFW_KEY_LEFT) == GLFW_PRESS) key_side -= 1.0f;
		is_running = glfwGetKey(window, GLFW_KEY_LEFT_SHIFT) == GLFW_PRESS;
		if (application.left_button_held && application.right_button_held) key_forward += 1.0f;
		if (application.middle_button_held) key_forward -= 1.0f;
		key_forward = std::clamp(key_forward, -1.0f, 1.0f);
	}
	if (key_forward != 0.0f || key_side != 0.0f) {
		float camera_yaw = application.follow_camera.orbit_yaw;
		glm::vec3 camera_right(std::cos(camera_yaw), 0.0f, -std::sin(camera_yaw));
		glm::vec3 wanted_direction = forward_from_yaw(camera_yaw) * key_forward + camera_right * key_side;
		float wanted_yaw = std::atan2(-wanted_direction.x, -wanted_direction.z);
		application.player_yaw += std::remainder(wanted_yaw - application.player_yaw, 6.2831853f) * std::min(1.0f, delta_seconds * 12.0f);
		forward_input = 1.0f;
	}
	// Camera swings behind her slowly when steered, holds still when she walks toward it
	bool keys_held = key_forward != 0.0f || key_side != 0.0f;
	application.follow_camera.turn_follow_rate = keys_held ? (key_forward < 0.0f ? 0.0f : 0.9f) : (forward_input != 0.0f || turn_input != 0.0f ? 2.5f : 0.0f);

	application.player_yaw += turn_input * 2.2f * delta_seconds;
	SkinnedCharacter &fidget_character = application.player_character;
	// Any walking or turning ends a fidget straight away, so controls never feel slow
	bool player_is_still = std::fabs(forward_input) < 0.01f && application.player_yaw == application.player_yaw_last_frame;
	application.player_yaw_last_frame = application.player_yaw;
	if (!player_is_still && fidget_character.is_fidgeting()) fidget_character.stop_idle_fidget();
	bool fidgets_allowed = !application.capture_mode && !benchmark.enabled && !self_test.enabled && application.transition_phase == TransitionPhase::none;
	// Counting starts only once walk has fully blended away
	if (!player_is_still || application.walk_blend > 0.05f || fidget_character.is_fidgeting() || fidget_character.is_playing_one_shot() || !fidgets_allowed) {
		application.seconds_standing_still = 0.0f;
	} else {
		application.seconds_standing_still += delta_seconds;
		if (application.seconds_standing_still > application.next_fidget_after_seconds && fidget_character.idle_fidget_count() > 0) {
			// Hashed pick that never repeats last fidget
			size_t fidget_total = fidget_character.idle_fidget_count();
			size_t fidget_index = hash_unsigned_32(application.fidget_count + 31u) % fidget_total;
			if (static_cast<int>(fidget_index) == application.last_fidget_index) fidget_index = (fidget_index + 1) % fidget_total;
			if (fidget_character.play_idle_fidget(fidget_index)) application.last_fidget_index = static_cast<int>(fidget_index);
			application.fidget_count++;
			application.next_fidget_after_seconds = seconds_until_next_fidget(application.fidget_count);
			application.seconds_standing_still = 0.0f;
		}
	}
	float walk_speed = forward_input > 0.0f ? (is_running ? 4.2f : 2.2f) : 1.3f;
	// Slow down while pushing a door so gesture reads
	if (application.player_character.is_playing_one_shot()) walk_speed *= 0.3f;
	glm::vec3 previous_position = application.player_position;
	glm::vec3 proposed_position = previous_position + forward_from_yaw(application.player_yaw) * forward_input * walk_speed * delta_seconds;

	// House walls stop player except in open doorway
	const WorldDefinition &world = current_world();
	// Once she has stepped through, the walk carries on until the fade ends, so the room walls never pull her back
	bool walking_through_door = !world.is_infinite && (application.transition_phase == TransitionPhase::fading_out
		|| (application.exit_door.is_open() && application.exit_door.player_inside_opening(proposed_position)));
	if (!walking_through_door) {
		proposed_position = application.world_streamer.clamp_to_walkable_area(proposed_position);
	}
	proposed_position = application.world_streamer.push_out_of_props(proposed_position, 0.3f);
	for (const DoorPortal *door : { &application.exit_door, &application.entry_door }) {
		proposed_position = door->block_movement(previous_position, proposed_position);
	}
	proposed_position.y = application.world_streamer.ground_height_at(proposed_position.x, proposed_position.z);
	// Stairs: feet always rest on tread top, so they never sink into a step
	// Walking down, body eases over each drop instead of snapping, which also keeps it from looking harsh
	if (current_world().descent_rise_per_metre > 0.0f) {
		double absolute_depth = proposed_position.z + application.world_streamer.absolute_origin().y;
		int tread_index = static_cast<int>(std::floor(absolute_depth / current_world().descent_tread_depth));
		float tread_drop = current_world().descent_rise_per_metre * current_world().descent_tread_depth;
		if (tread_index < application.previous_tread_index) application.stair_height_lag += tread_drop * static_cast<float>(application.previous_tread_index - tread_index);
		else if (tread_index > application.previous_tread_index) application.stair_height_lag = 0.0f;
		application.previous_tread_index = tread_index;
		application.stair_height_lag = std::min(application.stair_height_lag, 2.0f * tread_drop) * std::exp(-delta_seconds * 16.0f);
		proposed_position.y += application.stair_height_lag;
	}
	application.player_position = proposed_position;

	glm::vec3 horizontal_step = proposed_position - previous_position;
	horizontal_step.y = 0.0f;
	float step_length = glm::length(horizontal_step);
	if (step_length > 0.0f) {
		// Marks sit on surface, so wading steps leave rings on water instead of under it
		glm::vec3 mark_position = proposed_position;
		mark_position.y = application.world_streamer.ground_height_at(proposed_position.x, proposed_position.z);
		if (current_world().standing_water_depth > 0.0f) mark_position.y = application.standing_water_level;
		application.trace_trail.record_step(mark_position, application.player_yaw, step_length, is_running ? 1.4f : 1.0f);
	}

	// Blend toward walk when moving, clip speed follows ground speed
	float target_walk_blend = std::fabs(forward_input) > 0.01f ? 1.0f : 0.0f;
	application.walk_blend += (target_walk_blend - application.walk_blend) * std::min(1.0f, delta_seconds * 6.0f);
	float ground_speed = step_length / std::max(delta_seconds, 1e-4f);
	application.walk_animation_time += delta_seconds * std::clamp(ground_speed / 2.2f, 0.4f, 2.0f) * (forward_input < 0.0f ? -1.0f : 1.0f);

	application.idle_animation_time += delta_seconds;
	application.player_character.advance_one_shot(delta_seconds);
	application.player_character.advance_idle_fidget(delta_seconds);
	application.player_character.update_pose(application.idle_animation_time, application.walk_animation_time, application.walk_blend);

	// A step sounds when a foot joint drops into its planted height, so sound lands with animation
	// Rigs without feet fall back to one step every half walk cycle
	float footstep_volume = is_running ? 0.95f : 0.7f;
	auto play_footstep = [&](bool is_left_foot, uint32_t step_seed) {
		float pitch_jitter = 0.94f + 0.12f * static_cast<float>(hash_unsigned_32(step_seed) & 1023U) / 1023.0f;
		application.footstep_player.play_step(current_world().footstep_surface, footstep_volume, pitch_jitter * (is_running ? 1.06f : 1.0f), is_left_foot ? -0.2f : 0.2f);
	};
	bool walking_now = application.walk_blend > 0.5f && step_length > 0.0f;
	SkinnedCharacter &character = application.player_character;
	if (character.foot_count() > 0) {
		std::vector<float> foot_heights = character.current_foot_heights();
		application.foot_was_planted.resize(foot_heights.size(), true);
		if (application.previous_foot_heights.size() != foot_heights.size()) application.previous_foot_heights = foot_heights;
		// Sound takes a little while to reach ears and screen takes a while to show frame, so each step is called a moment before touchdown
		const float footstep_lead_seconds = 0.045f;
		for (size_t foot_index = 0; foot_index < foot_heights.size(); ++foot_index) {
			float foot_speed = (foot_heights[foot_index] - application.previous_foot_heights[foot_index]) / std::max(delta_seconds, 1.0f / 240.0f);
			float expected_height = foot_heights[foot_index] + foot_speed * footstep_lead_seconds;
			bool planted = expected_height < character.foot_contact_height(foot_index);
			if (planted && !application.foot_was_planted[foot_index] && walking_now) {
				play_footstep(character.foot_is_left(foot_index), static_cast<uint32_t>(++application.footfall_count));
			}
			application.foot_was_planted[foot_index] = planted;
		}
		application.previous_foot_heights = foot_heights;
	} else {
		float half_cycle_seconds = std::max(0.2f, character.walk_clip_duration() * 0.5f);
		long long current_footfall = static_cast<long long>(std::floor(application.walk_animation_time / half_cycle_seconds));
		if (current_footfall != application.footfall_count) {
			application.footfall_count = current_footfall;
			if (walking_now) play_footstep((current_footfall & 1) == 0, static_cast<uint32_t>(current_footfall));
		}
	}
}

void update_doors(float delta_seconds)
{
	const WorldDefinition &world = current_world();
	glm::vec3 forward_direction = forward_from_yaw(application.player_yaw);

	// Exit door rises ahead once player has walked far enough, and comes back if left behind
	if (world.is_infinite && application.transition_phase == TransitionPhase::none) {
		bool walked_far_enough = application.trace_trail.total_distance_walked >= world.door_spawn_distance;
		bool door_left_behind = application.exit_door.is_visible() && application.exit_door.distance_to(application.player_position) > 60.0f;
		if ((walked_far_enough && !application.exit_door.is_visible()) || door_left_behind) {
			glm::vec3 door_position = application.player_position + forward_direction * 16.0f;
			if (world.is_corridor) {
				door_position.x = -static_cast<float>(application.world_streamer.absolute_origin().x);
				door_position.z = application.player_position.z - 16.0f;
			}
			// Door never rises inside a pillar or tree
			door_position = application.world_streamer.push_out_of_props(door_position, 1.0f);
			door_position.y = application.world_streamer.ground_height_at(door_position.x, door_position.z);
			glm::vec3 toward_player = application.player_position - door_position;
			float facing_yaw = world.is_corridor ? 0.0f : std::atan2(toward_player.x, toward_player.z);
			application.exit_door.spawn(door_position, facing_yaw, true);
		}
	}

	application.entry_door.update(delta_seconds, application.player_position);
	DoorState state_before_update = application.exit_door.state;
	// Bedroom door stays shut once walk is over
	bool passed_through = !is_back_home() && application.exit_door.update(delta_seconds, application.player_position);
	// Character pushes door as it starts to swing, if model has a push clip
	if (state_before_update == DoorState::closed && application.exit_door.state == DoorState::opening) {
		application.player_character.play_one_shot("push");
	}
	if (passed_through && application.transition_phase == TransitionPhase::none) {
		application.transition_phase = TransitionPhase::fading_out;
		application.transition_timer = 0.0f;
	}
}

float update_transition(float delta_seconds)
{
	const float fade_out_seconds = 0.7f;
	const float fade_in_seconds = 1.0f;
	application.transition_timer += delta_seconds;
	switch (application.transition_phase) {
	case TransitionPhase::none:
		return 0.0f;
	case TransitionPhase::fading_out: {
		// Keep walking forward into light
		application.scripted_forward_input = 1.0f;
		float fade_amount = std::min(1.0f, application.transition_timer / fade_out_seconds);
		if (application.transition_timer >= fade_out_seconds) {
			advance_to_next_world();
			application.transition_phase = TransitionPhase::fading_in;
			application.transition_timer = 0.0f;
		}
		return fade_amount;
	}
	case TransitionPhase::fading_in: {
		application.scripted_forward_input = 0.0f;
		float fade_amount = 1.0f - std::min(1.0f, application.transition_timer / fade_in_seconds);
		if (application.transition_timer >= fade_in_seconds) {
			application.transition_phase = TransitionPhase::none;
		}
		return fade_amount;
	}
	}
	return 0.0f;
}

// Newest footsteps in flower field, empty elsewhere
std::vector<glm::vec2> current_bend_marks()
{
	std::vector<glm::vec2> bend_marks;
	if (application.trace_trail.trail_style() != TrailStyle::crushed_path) return bend_marks;
	std::vector<glm::vec4> marks = application.trace_trail.marks_for_tracer();
	size_t first_index = marks.size() > maximum_bend_mark_count ? marks.size() - maximum_bend_mark_count : 0;
	for (size_t mark_index = first_index; mark_index < marks.size(); ++mark_index) bend_marks.emplace_back(marks[mark_index].x, marks[mark_index].y);
	return bend_marks;
}

void feed_ray_tracer(const glm::mat4 &view_matrix, const glm::mat4 &projection_matrix)
{
	application.ray_tracer.set_paused(!application.tracing_enabled);
	if (!application.tracing_enabled) {
		return;
	}
	// Collect finished image first, a new snapshot goes out only once tracer is free
	int finished_samples = 0;
	int trace_width = 0, trace_height = 0;
	glm::mat4 finished_view_projection;
	glm::vec3 finished_camera_position;
	if (application.ray_tracer.take_finished_image(application.traced_pixels, finished_samples, trace_width, trace_height,
			&application.traced_distances, &finished_view_projection, &finished_camera_position)) {
		if (application.traced_pixels.size() == static_cast<size_t>(trace_width) * trace_height) {
			glBindTexture(GL_TEXTURE_2D, application.traced_texture);
			if (trace_width != application.traced_texture_width || trace_height != application.traced_texture_height) {
				glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, trace_width, trace_height, 0, GL_RGB, GL_FLOAT, application.traced_pixels.data());
				application.traced_texture_width = trace_width;
				application.traced_texture_height = trace_height;
			} else {
				glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, trace_width, trace_height, GL_RGB, GL_FLOAT, application.traced_pixels.data());
			}
			application.traced_samples_per_pixel = finished_samples;
			if (application.traced_distances.size() == application.traced_pixels.size()) {
				glBindTexture(GL_TEXTURE_2D, application.traced_distance_texture);
				glTexImage2D(GL_TEXTURE_2D, 0, GL_R32F, trace_width, trace_height, 0, GL_RED, GL_FLOAT, application.traced_distances.data());
				application.traced_view_projection = finished_view_projection;
				application.traced_camera_position = finished_camera_position;
				if (application.traced_pictures_to_skip > 0) application.traced_pictures_to_skip--;
			}
		}
		application.tracer_waiting_for_snapshot = true;
	}

	glm::mat4 view_projection = projection_matrix * view_matrix;
	bool camera_moved = false;
	for (int column_index = 0; column_index < 4 && !camera_moved; ++column_index) {
		glm::vec4 column_gap = view_projection[column_index] - application.last_submitted_view_projection[column_index];
		camera_moved = glm::dot(column_gap, column_gap) > 1e-8f;
	}
	// Traced flowers are rebuilt once she stops, so flattened path matches raster
	bool path_is_stale = application.trace_trail.trail_style() == TrailStyle::crushed_path && application.walk_blend < 0.05f
		&& application.trace_trail.total_distance_walked != application.gathered_distance_walked;
	if (!application.tracer_waiting_for_snapshot && !camera_moved && !path_is_stale) {
		return;
	}

	// Static triangles regathered when chunks change or player wanders from last centre
	const float gather_radius = current_world().tracer_gather_radius;
	glm::vec3 gather_gap = application.player_position - application.gather_centre;
	gather_gap.y = 0.0f;
	if (application.world_streamer.geometry_version() != application.gathered_streamer_version || glm::length(gather_gap) > 7.0f || path_is_stale) {
		auto static_triangles = std::make_shared<std::vector<TracerTriangle>>();
		application.world_streamer.append_tracer_triangles(application.player_position, gather_radius,
			static_cast<uint32_t>(application.prop_catalogue.size()), *static_triangles, current_bend_marks());
		application.gathered_distance_walked = application.trace_trail.total_distance_walked;
		application.gathered_static_triangles = static_triangles;
		application.gathered_streamer_version = application.world_streamer.geometry_version();
		application.gather_centre = application.player_position;
		application.tracer_static_version++;
	}

	auto scene_snapshot = std::make_shared<TracerSceneSnapshot>();
	scene_snapshot->static_triangles = application.gathered_static_triangles;
	scene_snapshot->static_geometry_version = application.tracer_static_version;
	scene_snapshot->materials = application.tracer_materials;

	// Dynamic geometry: character, doors and rolling objects
	uint32_t character_material_base = static_cast<uint32_t>(application.prop_catalogue.size() + 1);
	size_t character_triangles_start = scene_snapshot->dynamic_triangles.size();
	application.player_character.append_tracer_triangles(character_model_matrix(), character_material_base, scene_snapshot->dynamic_triangles);
	// Same cut as the raster picture, triangles whose centre is behind the doorway plane are left out
	glm::vec4 traced_clip_plane = character_clip_plane();
	if (glm::dot(glm::vec3(traced_clip_plane), glm::vec3(traced_clip_plane)) > 0.25f) {
		auto &traced_triangles = scene_snapshot->dynamic_triangles;
		auto first_cut = std::remove_if(traced_triangles.begin() + character_triangles_start, traced_triangles.end(), [&](const TracerTriangle &triangle) {
			glm::vec3 centre = triangle.vertex_a + (triangle.edge_ab + triangle.edge_ac) * (1.0f / 3.0f);
			return glm::dot(glm::vec3(traced_clip_plane), centre) + traced_clip_plane.w < 0.0f;
		});
		traced_triangles.erase(first_cut, traced_triangles.end());
	}
	application.world_streamer.append_drifting_tracer_triangles(scene_snapshot->dynamic_triangles);
	// Weather from same formula as particles.vert, as small quads facing camera, so reflections show falling snow and petals
	const WorldDefinition &weather_world = current_world();
	if (weather_world.particle_style != ParticleStyle::none && weather_world.particle_count > 0) {
		glm::mat4 inverse_view = glm::inverse(view_matrix);
		glm::vec3 camera_right(inverse_view[0]), camera_up(inverse_view[1]);
		int particle_style = static_cast<int>(weather_world.particle_style);
		std::vector<WeatherParticle> weather_particles = compute_weather_particles(particle_style, weather_world.particle_count,
			application.follow_camera.eye_position, application.elapsed_seconds, weather_world.wind_direction);
		glm::vec3 up_axis = particle_style == 1 ? glm::vec3(0.0f, 1.0f, 0.0f) : camera_up;
		for (const WeatherParticle &particle : weather_particles) {
			if (particle.fade < 0.3f) continue;
			glm::vec3 across = camera_right * particle.half_size.x, upward = up_axis * particle.half_size.y;
			glm::vec3 corner_a = particle.centre - across - upward, corner_b = particle.centre + across - upward;
			glm::vec3 corner_c = particle.centre + across + upward, corner_d = particle.centre - across + upward;
			scene_snapshot->dynamic_triangles.push_back(make_tracer_triangle(corner_a, corner_b, corner_c, glm::vec2(0.0f), glm::vec2(1.0f, 0.0f), glm::vec2(1.0f), weather_world.particle_colour, application.particle_material_index));
			scene_snapshot->dynamic_triangles.push_back(make_tracer_triangle(corner_a, corner_c, corner_d, glm::vec2(0.0f), glm::vec2(1.0f), glm::vec2(0.0f, 1.0f), weather_world.particle_colour, application.particle_material_index));
		}
	}
	for (const DoorPortal *door : { &application.exit_door, &application.entry_door }) {
		if (!door->is_visible()) continue;
		const char *door_part_names[3] = { "door_frame", "door_leaf", "door_light" };
		glm::mat4 door_part_matrices[3] = { door->frame_matrix(), door->leaf_matrix(), door->light_matrix() };
		for (int part_index = 0; part_index < 3; ++part_index) {
			if (part_index == 2 && door->open_fraction() < 0.01f) continue;
			int prop_index = application.prop_catalogue.index_of(door_part_names[part_index]);
			const MeshData &part_mesh = application.prop_catalogue.at(prop_index).mesh_data;
			for (size_t index_offset = 0; index_offset + 2 < part_mesh.indices.size(); index_offset += 3) {
				const MeshVertex &vertex_a = part_mesh.vertices[part_mesh.indices[index_offset]];
				const MeshVertex &vertex_b = part_mesh.vertices[part_mesh.indices[index_offset + 1]];
				const MeshVertex &vertex_c = part_mesh.vertices[part_mesh.indices[index_offset + 2]];
				glm::vec3 corners[3] = {
					glm::vec3(door_part_matrices[part_index] * glm::vec4(vertex_a.position, 1.0f)),
					glm::vec3(door_part_matrices[part_index] * glm::vec4(vertex_b.position, 1.0f)),
					glm::vec3(door_part_matrices[part_index] * glm::vec4(vertex_c.position, 1.0f)) };
				// Same squeeze onto doorway as scene_static.vert, so leaf shows in traced picture too
				if (part_index == 1) {
					glm::vec4 plane = door->doorway_plane();
					glm::vec3 eye = application.follow_camera.eye_position;
					float eye_side = glm::dot(glm::vec3(plane), eye) + plane.w;
					for (glm::vec3 &corner : corners) {
						float point_side = glm::dot(glm::vec3(plane), corner) + plane.w;
						if (point_side >= 0.0f || eye_side <= 0.0f) continue;
						float target_side = std::max(point_side * 0.012f, -0.015f);
						corner = eye + (corner - eye) * ((target_side - eye_side) / (point_side - eye_side));
					}
				}
				scene_snapshot->dynamic_triangles.push_back(make_tracer_triangle(corners[0], corners[1], corners[2],
					vertex_a.texture_coordinate, vertex_b.texture_coordinate, vertex_c.texture_coordinate,
					vertex_a.colour, static_cast<uint32_t>(prop_index)));
			}
		}
	}

	const WorldDefinition &world = current_world();
	TracerFrameSettings &frame_settings = scene_snapshot->frame_settings;
	frame_settings.camera_position = application.follow_camera.eye_position;
	frame_settings.inverse_view_projection = glm::inverse(view_projection);
	frame_settings.key_light_direction = world.key_light_direction;
	frame_settings.key_light_colour = world.key_light_colour;
	frame_settings.key_light_angular_radius = std::max(0.03f, world.celestial_angular_radius);
	frame_settings.ambient_sky_colour = world.ambient_sky_colour;
	frame_settings.ambient_ground_colour = world.ambient_ground_colour;
	frame_settings.sky_zenith_colour = world.sky_zenith_colour;
	frame_settings.sky_horizon_colour = world.sky_horizon_colour;
	frame_settings.celestial_direction = world.celestial_direction;
	frame_settings.celestial_colour = world.celestial_colour;
	frame_settings.celestial_angular_radius = world.celestial_angular_radius;
	frame_settings.fog_colour = world.fog_colour;
	frame_settings.fog_density = world.fog_density;
	frame_settings.cloud_coverage = world.cloud_coverage;
	frame_settings.cloud_lit_colour = world.cloud_lit_colour;
	frame_settings.cloud_shadow_colour = world.cloud_shadow_colour;
	frame_settings.time_seconds = application.elapsed_seconds;
	frame_settings.water_horizon_enabled = world.ground_is_open_water;
	frame_settings.water_albedo = world.ground_tint;
	frame_settings.water_reflectivity = world.ground_mirror_reflectivity;
	if (world.ground_is_open_water || world.standing_water_depth > 0.0f) {
		frame_settings.water_wake_sources = application.trace_trail.recent_wake_sources(24, 3.5f);
		frame_settings.water_world_offset = water_world_offset();
	}
	frame_settings.trail_marks = application.trace_trail.marks_for_tracer();
	frame_settings.trail_style = static_cast<int>(application.trace_trail.trail_style());
	frame_settings.trail_colour = application.trace_trail.colour();
	frame_settings.ground_material_index = static_cast<uint32_t>(application.prop_catalogue.size());
	frame_settings.particle_material_index = application.particle_material_index;
	frame_settings.standing_water_enabled = world.standing_water_depth > 0.0f;
	frame_settings.standing_water_level = application.standing_water_level;
	frame_settings.standing_water_absorption = world.standing_water_absorption;
	frame_settings.standing_water_scatter_colour = world.standing_water_scatter_colour;
	frame_settings.fog_colour_for_water = world.fog_colour;
	frame_settings.point_light_position = world.point_light_position;
	frame_settings.point_light_colour = world.point_light_colour;
	frame_settings.point_light_range = world.point_light_range;

	application.ray_tracer.submit_snapshot(scene_snapshot, camera_moved);
	application.last_submitted_view_projection = view_projection;
	application.tracer_waiting_for_snapshot = false;
}

void save_screenshot(const std::string &file_path)
{
	int framebuffer_width = 0, framebuffer_height = 0;
	glfwGetFramebufferSize(application.window, &framebuffer_width, &framebuffer_height);
	std::vector<unsigned char> pixel_bytes(static_cast<size_t>(framebuffer_width) * framebuffer_height * 3);
	glBindFramebuffer(GL_FRAMEBUFFER, 0);
	glPixelStorei(GL_PACK_ALIGNMENT, 1);
	glReadPixels(0, 0, framebuffer_width, framebuffer_height, GL_RGB, GL_UNSIGNED_BYTE, pixel_bytes.data());
	// OpenGL rows start at bottom, PNG rows start at top
	stbi_flip_vertically_on_write(1);
	stbi_write_png(file_path.c_str(), framebuffer_width, framebuffer_height, 3, pixel_bytes.data(), framebuffer_width * 3);
	std::cout << "Saved " << file_path << std::endl;
}

void draw_overlay_text(int framebuffer_width, int framebuffer_height)
{
	TextOverlay &text_overlay = application.text_overlay;
	text_overlay.begin_frame();
	float pixel_scale = std::max(2.0f, framebuffer_height / 256.0f);
	if (application.show_frame_rate) {
		std::ostringstream overlay_text;
		overlay_text << std::fixed << std::setprecision(1) << "FPS " << application.frames_per_second << "  " << application.frame_milliseconds << " MS";
		if (application.tracing_enabled) {
			overlay_text << "\nRAY " << application.ray_tracer.traced_frames_per_second() << " FPS  SPP " << application.traced_samples_per_pixel
				<< "  TRIS " << application.ray_tracer.static_triangle_count() << "  THREADS " << application.ray_tracer.worker_count();
		} else {
			overlay_text << "\nRAY OFF";
		}
		overlay_text << "\nWORLD " << current_world().world_name << "  WALKED " << static_cast<int>(application.trace_trail.total_distance_walked) << " M";
		text_overlay.add_text(overlay_text.str(), glm::vec2(10.0f, 10.0f), pixel_scale);
	}
	if (!application.controls_card_open && !application.name_entry_open && !application.capture_mode) {
		text_overlay.add_text("H: CONTROLS", glm::vec2(10.0f, framebuffer_height - 7.0f * pixel_scale - 6.0f), pixel_scale);
	}
	text_overlay.draw(framebuffer_width, framebuffer_height, glm::vec4(1.0f, 0.95f, 0.85f, 1.0f));
}

void finish_benchmark()
{
	std::ostringstream table_text;
	table_text << std::fixed << std::setprecision(1);
	table_text << "\nBenchmark, " << benchmark.phase_seconds << " s per phase\n";
	table_text << "world, raster only fps, raster with tracing fps, traced fps, result\n";
	bool every_world_passes = true;
	std::ofstream csv_file("benchmark_results.csv");
	csv_file << "world,raster_only_fps,raster_with_tracing_fps,traced_fps,passes\n";
	for (const BenchmarkResult &result : benchmark.results) {
		bool world_passes = result.raster_only_frames_per_second >= required_raster_frames_per_second
			&& result.raster_with_tracing_frames_per_second >= required_raster_frames_per_second
			&& result.traced_frames_per_second >= required_traced_frames_per_second;
		every_world_passes = every_world_passes && world_passes;
		table_text << result.world_name << ", " << result.raster_only_frames_per_second << ", " << result.raster_with_tracing_frames_per_second
			<< ", " << result.traced_frames_per_second << ", " << (world_passes ? "PASS" : "FAIL") << "\n";
		csv_file << result.world_name << "," << result.raster_only_frames_per_second << "," << result.raster_with_tracing_frames_per_second
			<< "," << result.traced_frames_per_second << "," << (world_passes ? 1 : 0) << "\n";
	}
	table_text << (every_world_passes ? "All worlds reach " : "Some worlds miss ") << required_raster_frames_per_second
		<< " fps raster and " << required_traced_frames_per_second << " fps traced\n";
	std::cout << table_text.str() << "Saved benchmark_results.csv" << std::endl;
	glfwSetWindowShouldClose(application.window, GL_TRUE);
	application.benchmark_exit_code = every_world_passes ? 0 : 1;
}

// Uses real frame time, so numbers show what this machine manages
void run_benchmark_step(float real_delta_seconds)
{
	if (benchmark.world_index < 0 || benchmark.phase_timer >= benchmark.phase_seconds) {
		if (benchmark.world_index >= 0) {
			float measured_rate = benchmark.measured_frame_count / std::max(benchmark.measured_seconds, 1e-3f);
			BenchmarkResult &result = benchmark.results.back();
			if (benchmark.phase_index == 0) {
				result.raster_only_frames_per_second = measured_rate;
				if (benchmark.profile_passes) {
					std::cout << current_world().world_name << ", " << measured_rate << " fps with glFinish after every pass" << std::endl;
					application.frame_pipeline.print_pass_profile(benchmark.measured_frame_count);
					application.frame_pipeline.pass_total_milliseconds.clear();
					// Profiling skips traced phase, it only looks at raster passes
					benchmark.phase_index++;
				}
			} else {
				result.raster_with_tracing_frames_per_second = measured_rate;
				result.traced_frames_per_second = application.ray_tracer.traced_frames_per_second();
			}
			benchmark.phase_index++;
		}
		if (benchmark.world_index < 0 || benchmark.phase_index > 1) {
			benchmark.world_index++;
			benchmark.phase_index = 0;
			if (benchmark.world_index >= static_cast<int>(application.world_sequence.size())) {
				finish_benchmark();
				return;
			}
			enter_world(benchmark.world_index);
			application.transition_phase = TransitionPhase::none;
			benchmark.results.push_back({ current_world().world_name });
			std::cout << "Benchmarking " << current_world().world_name << std::endl;
		}
		application.tracing_enabled = benchmark.phase_index == 1;
		application.last_submitted_view_projection = glm::mat4(0.0f);
		benchmark.phase_timer = 0.0f;
		benchmark.measured_frame_count = 0;
		benchmark.measured_seconds = 0.0f;
	}
	// Walk outdoors, turn on spot in house so player never leaves through door
	bool walking_phase = benchmark.phase_index == 0;
	application.scripted_forward_input = walking_phase && current_world().is_infinite ? 1.0f : 0.0f;
	application.scripted_turn_input = walking_phase ? 0.25f : 0.0f;
	benchmark.phase_timer += real_delta_seconds;
	application.frame_pipeline.profiling_enabled = benchmark.profile_passes && benchmark.phase_timer > benchmark.warm_up_seconds;
	if (!application.frame_pipeline.profiling_enabled) application.frame_pipeline.pass_total_milliseconds.clear();
	if (benchmark.phase_timer > benchmark.warm_up_seconds) {
		benchmark.measured_frame_count++;
		benchmark.measured_seconds += real_delta_seconds;
	}
}

void self_test_check(bool condition, const std::string &description)
{
	if (!condition) {
		self_test.failed_check_count++;
		std::cout << "  FAIL " << current_world().world_name << ": " << description << std::endl;
	}
}

// Reads back window, frame must hold real picture: some spread of colours and not black
void check_rendered_frame(const char *frame_label)
{
	int framebuffer_width = 0, framebuffer_height = 0;
	glfwGetFramebufferSize(application.window, &framebuffer_width, &framebuffer_height);
	std::vector<unsigned char> pixel_bytes(static_cast<size_t>(framebuffer_width) * framebuffer_height * 3);
	glBindFramebuffer(GL_FRAMEBUFFER, 0);
	glPixelStorei(GL_PACK_ALIGNMENT, 1);
	glReadPixels(0, 0, framebuffer_width, framebuffer_height, GL_RGB, GL_UNSIGNED_BYTE, pixel_bytes.data());
	double brightness_sum = 0.0, brightness_square_sum = 0.0;
	size_t pixel_count = pixel_bytes.size() / 3;
	for (size_t pixel_index = 0; pixel_index < pixel_count; ++pixel_index) {
		double brightness = (pixel_bytes[pixel_index * 3] + pixel_bytes[pixel_index * 3 + 1] + pixel_bytes[pixel_index * 3 + 2]) / 765.0;
		brightness_sum += brightness;
		brightness_square_sum += brightness * brightness;
	}
	double mean_brightness = brightness_sum / std::max<size_t>(pixel_count, 1);
	double brightness_spread = std::sqrt(std::max(0.0, brightness_square_sum / std::max<size_t>(pixel_count, 1) - mean_brightness * mean_brightness));
	self_test_check(mean_brightness > 0.03, std::string(frame_label) + " frame is not black");
	self_test_check(mean_brightness < 0.97, std::string(frame_label) + " frame is not blown out to white");
	self_test_check(brightness_spread > 0.02, std::string(frame_label) + " frame shows detail, not one flat colour");
	GLenum error_code = glGetError();
	self_test_check(error_code == GL_NO_ERROR, std::string(frame_label) + " frame raised no OpenGL error (code " + std::to_string(error_code) + ")");
}

// Each world: 20 raster frames, then tracing on until a traced image arrives or 20 s pass
void run_self_test_step()
{
	const int raster_frames = 20;
	if (self_test.world_index < 0 || (self_test.frames_in_world > raster_frames && (application.traced_samples_per_pixel >= 2 || self_test.frames_in_world > 600))) {
		if (self_test.world_index >= 0) {
			self_test_check(application.traced_samples_per_pixel >= 2, "ray tracer delivered an image");
			bool traced_pixels_finite = !application.traced_pixels.empty();
			for (const glm::vec3 &traced_pixel : application.traced_pixels) {
				traced_pixels_finite = traced_pixels_finite && std::isfinite(traced_pixel.r) && std::isfinite(traced_pixel.g) && std::isfinite(traced_pixel.b);
			}
			self_test_check(traced_pixels_finite, "traced image has no NaN or infinite pixels");
			check_rendered_frame("blended");
		}
		self_test.world_index++;
		if (self_test.world_index >= static_cast<int>(application.world_sequence.size())) {
			self_test_check(FramePipeline::incomplete_framebuffers() == 0, "every framebuffer is complete");
			std::cout << "Render self test: " << self_test.failed_check_count << " checks failed" << std::endl;
			application.benchmark_exit_code = self_test.failed_check_count;
			glfwSetWindowShouldClose(application.window, GL_TRUE);
			return;
		}
		enter_world(self_test.world_index);
		application.transition_phase = TransitionPhase::none;
		application.tracing_enabled = false;
		application.traced_samples_per_pixel = 0;
		application.traced_pixels.clear();
		self_test.frames_in_world = 0;
		std::cout << "Self testing " << current_world().world_name << std::endl;
	}
	self_test.frames_in_world++;
	application.scripted_forward_input = current_world().is_infinite ? 1.0f : 0.0f;
	if (self_test.frames_in_world == raster_frames) {
		check_rendered_frame("raster");
		application.tracing_enabled = true;
		application.scripted_forward_input = 0.0f;
		application.last_submitted_view_projection = glm::mat4(0.0f);
	}
	if (self_test.frames_in_world > raster_frames) application.scripted_forward_input = 0.0f;
}

// Scripted tour: walks each world, waits for tracer to settle and saves images
void prepare_capture_steps()
{
	auto &steps = application.capture_steps;
	if (application.capture_character_only) {
		// Close views of character for checking model, rig and clips
		CaptureStep front_view{ 1, 0.0f, 0.0f, false, 20, 0, "character_front.png" };
		front_view.camera_yaw_offset = 3.14159f;
		front_view.camera_distance = 1.8f;
		steps.push_back(front_view);
		CaptureStep side_view{ 1, 0.0f, 0.0f, false, 20, 0, "character_side.png" };
		side_view.camera_yaw_offset = 1.5708f;
		side_view.camera_distance = 1.8f;
		steps.push_back(side_view);
		CaptureStep walking_view{ 1, 2.3f, 0.0f, false, 1, 0, "character_walk.png" };
		walking_view.camera_distance = 2.2f;
		steps.push_back(walking_view);
		CaptureStep door_push{ 0, 1.3f, 0.0f, false, 1, 0, "character_push_door.png" };
		door_push.camera_yaw_offset = 1.2f;
		door_push.camera_distance = 2.4f;
		steps.push_back(door_push);
		CaptureStep walking_front{ 1, 2.6f, 0.0f, false, 1, 0, "character_walk_front.png" };
		walking_front.camera_yaw_offset = 2.6f;
		walking_front.camera_distance = 2.2f;
		steps.push_back(walking_front);
		// Idle fidgets caught near middle of each, at 30 frames a second
		CaptureStep stretch_view{ 1, 0.0f, 0.0f, false, 54, 0, "character_fidget_stretch.png" };
		stretch_view.camera_yaw_offset = 2.7f;
		stretch_view.camera_distance = 2.0f;
		stretch_view.fidget_name = "stretch";
		steps.push_back(stretch_view);
		CaptureStep scratch_view{ 1, 0.0f, 0.0f, false, 50, 0, "character_fidget_scratch.png" };
		scratch_view.camera_yaw_offset = 2.5f;
		scratch_view.camera_distance = 2.0f;
		scratch_view.fidget_name = "scratch";
		steps.push_back(scratch_view);
		CaptureStep sassy_view{ 1, 0.0f, 0.0f, false, 66, 0, "character_fidget_sassy.png" };
		sassy_view.camera_yaw_offset = 3.14159f;
		sassy_view.camera_distance = 2.0f;
		sassy_view.fidget_name = "sassy";
		steps.push_back(sassy_view);
		return;
	}
	steps.push_back({ 0, 0.0f, 0.0f, false, 6, 0, "house_raster.png" });
	CaptureStep house_dialogue{ 0, 0.0f, 0.0f, false, 8, 0, "house_dialogue.png" };
	house_dialogue.show_dialogue = true;
	steps.push_back(house_dialogue);
	CaptureStep house_front_wall{ 0, 0.0f, 0.0f, false, 20, 0, "house_front_wall.png" };
	house_front_wall.camera_yaw_offset = 3.14159f;
	house_front_wall.camera_distance = 2.4f;
	steps.push_back(house_front_wall);
	CaptureStep house_right_wall{ 0, 0.0f, 0.0f, false, 20, 0, "house_right_wall.png" };
	house_right_wall.camera_yaw_offset = 1.9f;
	house_right_wall.camera_distance = 2.4f;
	steps.push_back(house_right_wall);
	CaptureStep house_mirror_traced{ 0, 0.0f, 0.0f, true, 40, 0, "house_mirror_traced.png" };
	house_mirror_traced.camera_yaw_offset = 1.9f;
	house_mirror_traced.camera_distance = 2.4f;
	steps.push_back(house_mirror_traced);
	CaptureStep house_left_wall{ 0, 0.0f, 0.0f, false, 20, 0, "house_left_wall.png" };
	house_left_wall.camera_yaw_offset = -1.7f;
	house_left_wall.camera_distance = 2.4f;
	steps.push_back(house_left_wall);
	steps.push_back({ 0, 0.0f, 0.0f, true, 40, 0, "house_traced.png" });
	steps.push_back({ 0, 0.0f, 0.0f, true, 0, 3, "house_traced_only.png" });
	steps.push_back({ 0, 1.2f, 0.0f, false, 1, 0, "house_door_opening.png" });
	steps.push_back({ 1, 6.0f, 0.0f, false, 6, 0, "desert_raster.png" });
	steps.push_back({ 1, 0.0f, 0.0f, true, 30, 0, "desert_traced.png" });
	steps.push_back({ 1, 0.0f, 0.0f, false, 2, 1, "desert_ssao.png" });
	steps.push_back({ 2, 6.0f, 0.15f, false, 6, 0, "snow_raster.png" });
	steps.push_back({ 2, 0.0f, 0.0f, false, 2, 1, "snow_ssao.png" });
	steps.push_back({ 3, 6.0f, 0.0f, false, 6, 0, "flowers_raster.png" });
	steps.push_back({ 3, 0.0f, 0.0f, false, 2, 2, "flowers_bloom.png" });
	steps.push_back({ 4, 5.0f, 0.0f, false, 6, 0, "tunnel_raster.png" });
	steps.push_back({ 4, 0.0f, 0.0f, true, 30, 0, "tunnel_traced.png" });
	steps.push_back({ 4, 7.0f, 0.0f, false, 6, 0, "tunnel_second_room.png" });
	steps.push_back({ 4, 7.0f, 0.0f, false, 6, 0, "tunnel_third_room.png" });
	steps.push_back({ 4, 7.0f, 0.0f, false, 6, 0, "tunnel_fourth_room.png" });
	steps.push_back({ 4, 7.0f, 0.0f, false, 6, 0, "tunnel_fifth_room.png" });
	CaptureStep tunnel_side_view{ 4, 0.0f, 0.0f, false, 8, 0, "tunnel_side_view.png" };
	tunnel_side_view.camera_yaw_offset = 0.9f;
	steps.push_back(tunnel_side_view);
	steps.push_back({ 6, 0.0f, 0.0f, false, 8, 0, "sky_inside_building.png" });
	CaptureStep sky_building_facade{ 6, 3.2f, 0.0f, false, 8, 0, "sky_building_facade.png" };
	sky_building_facade.camera_yaw_offset = 2.8f;
	sky_building_facade.camera_distance = 5.0f;
	steps.push_back(sky_building_facade);
	steps.push_back({ 5, 4.0f, 0.0f, false, 6, 0, "stairwell_raster.png" });
	steps.push_back({ 5, 12.0f, 0.0f, false, 6, 0, "stairwell_deeper.png" });
	steps.push_back({ 5, 0.0f, 0.0f, true, 30, 0, "stairwell_traced.png" });
	CaptureStep stair_side{ 5, 0.0f, 0.0f, false, 8, 0, "stairwell_side.png" };
	stair_side.camera_yaw_offset = 2.2f;
	steps.push_back(stair_side);
	steps.push_back({ 6, 4.0f, 0.0f, false, 6, 0, "sky_raster.png" });
	steps.push_back({ 6, 0.0f, 0.0f, true, 30, 0, "sky_traced.png" });
	CaptureStep sky_glass_view{ 6, 3.2f, 0.0f, false, 8, 0, "sky_glass_orb.png" };
	sky_glass_view.camera_yaw_offset = -1.3f;
	sky_glass_view.camera_distance = 4.0f;
	steps.push_back(sky_glass_view);
	CaptureStep sky_glass_traced{ 6, 0.0f, 0.0f, true, 30, 0, "sky_glass_orb_traced.png" };
	sky_glass_traced.camera_yaw_offset = -1.3f;
	steps.push_back(sky_glass_traced);
	CaptureStep sky_side{ 6, 0.0f, 0.0f, false, 10, 0, "sky_side.png" };
	sky_side.camera_yaw_offset = 2.4f;
	steps.push_back(sky_side);
	CaptureStep desert_door{ 1, 27.0f, 0.0f, false, 4, 0, "desert_door.png" };
	desert_door.show_dialogue = true;
	steps.push_back(desert_door);
	steps.push_back({ 3, 0.0f, 0.0f, true, 30, 0, "flowers_traced.png" });
	steps.push_back({ 2, 0.0f, 0.0f, true, 30, 0, "snow_traced.png" });
}

void run_capture_step(float delta_seconds, bool frame_rendered)
{
	if (application.capture_step_index >= application.capture_steps.size()) {
		glfwSetWindowShouldClose(application.window, GL_TRUE);
		return;
	}
	CaptureStep &step = application.capture_steps[application.capture_step_index];
	if (application.capture_step_timer == 0.0f && application.capture_settle_counter == 0) {
		if (application.current_world_index != step.world_index) {
			enter_world(step.world_index);
			application.transition_phase = TransitionPhase::none;
		}
		application.tracing_enabled = step.tracing_enabled;
		application.render_toggles.debug_view = step.debug_view;
		if (step.camera_distance > 0.0f) application.follow_camera.orbit_distance = step.camera_distance;
		application.last_submitted_view_projection = glm::mat4(0.0f);
		if (!step.fidget_name.empty()) {
			SkinnedCharacter &character = application.player_character;
			for (size_t fidget_index = 0; fidget_index < character.idle_fidget_count(); ++fidget_index) {
				if (character.idle_fidget_name(fidget_index) == step.fidget_name) character.play_idle_fidget(fidget_index);
			}
		}
	}
	application.capture_step_timer += delta_seconds;
	if (application.capture_step_timer < step.walk_seconds) {
		application.scripted_forward_input = 1.0f;
		application.scripted_turn_input = step.turn_rate;
		return;
	}
	application.scripted_forward_input = 0.0f;
	application.scripted_turn_input = 0.0f;
	if (step.camera_yaw_offset != 0.0f) {
		application.follow_camera.orbit_yaw = application.player_yaw + step.camera_yaw_offset;
		application.seconds_since_orbit_input = 0.0f;
	}
	if (frame_rendered) application.capture_settle_counter++;
	bool tracer_ready = !step.tracing_enabled || application.traced_samples_per_pixel >= std::min(step.settle_frames, 24);
	if (application.capture_settle_counter >= step.settle_frames && tracer_ready) {
		save_screenshot(application.capture_folder + "/" + step.file_name);
		std::cout << "  raster fps " << application.frames_per_second << ", ray fps " << application.ray_tracer.traced_frames_per_second()
			<< ", spp " << application.traced_samples_per_pixel << ", traced triangles " << application.ray_tracer.static_triangle_count() << std::endl;
		application.capture_step_index++;
		application.capture_step_timer = 0.0f;
		application.capture_settle_counter = 0;
	}
}

}

int main(int argument_count, char **argument_values)
{
	for (int argument_index = 1; argument_index < argument_count; ++argument_index) {
		std::string argument_text = argument_values[argument_index];
		if ((argument_text == "capture" || argument_text == "--capture") && argument_index + 1 < argument_count) {
			application.capture_mode = true;
			application.capture_folder = argument_values[++argument_index];
		}
		if (argument_text == "capture_only" && argument_index + 1 < argument_count) {
			application.capture_name_prefix = argument_values[++argument_index];
		}
		if (argument_text == "vsync") benchmark.vsync_enabled = true;
		if (argument_text == "selftest") self_test.enabled = true;
		if (argument_text == "profile") {
			benchmark.enabled = true;
			benchmark.profile_passes = true;
			if (argument_index + 1 < argument_count && std::atof(argument_values[argument_index + 1]) > 0.0) {
				benchmark.phase_seconds = static_cast<float>(std::atof(argument_values[++argument_index]));
			}
		}
		if (argument_text == "benchmark") {
			benchmark.enabled = true;
			if (argument_index + 1 < argument_count && std::atof(argument_values[argument_index + 1]) > 0.0) {
				benchmark.phase_seconds = static_cast<float>(std::atof(argument_values[++argument_index]));
			}
		}
		if (argument_text == "capture_character" && argument_index + 1 < argument_count) {
			application.capture_mode = true;
			application.capture_character_only = true;
			application.capture_folder = argument_values[++argument_index];
		}
	}

	if (!glfwInit()) {
		std::cerr << "Failed to initialize GLFW." << std::endl;
		return -1;
	}
	glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
	glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
	glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GL_TRUE);
	glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
	application.window = glfwCreateWindow(window_width, window_height, "Tracing the Unbounded World", nullptr, nullptr);
	if (!application.window) {
		std::cerr << "Failed to open a GLFW window." << std::endl;
		glfwTerminate();
		return -1;
	}
	glfwMakeContextCurrent(application.window);
	// No vsync when measuring, so frame rate is not capped at screen refresh
	glfwSwapInterval(application.capture_mode || (benchmark.enabled && !benchmark.vsync_enabled) ? 0 : 1);
	glfwSetKeyCallback(application.window, key_callback);
	glfwSetCharCallback(application.window, character_callback);
	glfwSetScrollCallback(application.window, scroll_callback);
	glfwSetMouseButtonCallback(application.window, mouse_button_callback);
	glfwSetCursorPosCallback(application.window, cursor_callback);
	if (gladLoadGL(glfwGetProcAddress) == 0) {
		std::cerr << "Failed to initialize OpenGL context." << std::endl;
		return -1;
	}

	application.texture_library.create_all_textures();
	application.prop_catalogue.build_all_props();
	application.world_sequence = build_world_sequence();
	application.frame_pipeline.initialise(internal_width, internal_height);
	application.text_overlay.initialise();
	application.dialogue_bubble.initialise();
	application.dialogue_director.set_script(build_dialogue_script());
	// Scripted runs stay silent, they are for pictures and timing
	if (!application.capture_mode && !benchmark.enabled && !self_test.enabled) {
		application.footstep_player.initialise();
		application.name_entry_open = true;
	}

	// Custom design area: put your own character at model/character.glb
	std::string character_path = resource_exists("model/character.glb") ? resolve_resource_path("model/character.glb") : resolve_resource_path("model/bot/bot.gltf");
	application.player_character.load(character_path, 1.4f);

	glGenTextures(1, &application.traced_texture);
	glBindTexture(GL_TEXTURE_2D, application.traced_texture);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	glGenTextures(1, &application.traced_distance_texture);
	glBindTexture(GL_TEXTURE_2D, application.traced_distance_texture);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	application.ray_tracer.start(internal_width / 2, internal_height / 2);

	enter_world(0);
	if (application.capture_mode) {
		prepare_capture_steps();
		if (!application.capture_name_prefix.empty()) {
			auto &steps = application.capture_steps;
			steps.erase(std::remove_if(steps.begin(), steps.end(), [](const CaptureStep &step) {
				return step.file_name.rfind(application.capture_name_prefix, 0) != 0;
			}), steps.end());
		}
	}

	double previous_time = glfwGetTime();
	float frame_rate_timer = 0.0f;
	int frames_in_window = 0;

	while (!glfwWindowShouldClose(application.window)) {
		double current_time = glfwGetTime();
		float real_delta_seconds = static_cast<float>(current_time - previous_time);
		float delta_seconds = real_delta_seconds;
		previous_time = current_time;
		// Capture runs on a fixed step so output does not depend on machine speed
		if (application.capture_mode) delta_seconds = 1.0f / 30.0f;
		delta_seconds = std::min(delta_seconds, 0.1f);
		application.elapsed_seconds += delta_seconds;

		// Frame rate averaged over half a second
		frames_in_window++;
		frame_rate_timer += real_delta_seconds;
		if (frame_rate_timer >= 0.5f) {
			application.frames_per_second = frames_in_window / frame_rate_timer;
			application.frame_milliseconds = 1000.0f * frame_rate_timer / frames_in_window;
			frames_in_window = 0;
			frame_rate_timer = 0.0f;
			std::ostringstream title_text;
			title_text << std::fixed << std::setprecision(1) << "Tracing the Unbounded World | FPS " << application.frames_per_second;
			glfwSetWindowTitle(application.window, title_text.str().c_str());
		}

		if (application.capture_mode) run_capture_step(delta_seconds, true);
		if (benchmark.enabled) run_benchmark_step(real_delta_seconds);

		float fade_amount = update_transition(delta_seconds);
		update_player(delta_seconds);
		glm::vec3 origin_shift = application.world_streamer.update(application.player_position, delta_seconds);
		if (origin_shift != glm::vec3(0.0f)) {
			apply_origin_shift(origin_shift);
		}
		update_doors(delta_seconds);
		application.trace_trail.update(delta_seconds);

		DialogueSituation dialogue_situation;
		dialogue_situation.player_position = application.player_position;
		dialogue_situation.player_is_moving = application.walk_blend > 0.3f;
		dialogue_situation.exit_door_visible = application.exit_door.is_visible() && !is_back_home();
		dialogue_situation.exit_door_rising = current_world().is_infinite && application.previous_exit_door_state == DoorState::hidden && application.exit_door.state == DoorState::rising;
		dialogue_situation.walked_distance = application.trace_trail.total_distance_walked;
		dialogue_situation.transition_running = application.transition_phase != TransitionPhase::none;
		dialogue_situation.is_near_prop = [](const std::string &prop_name, float radius) {
			return application.world_streamer.is_near_prop(prop_name, application.player_position, radius);
		};
		application.previous_exit_door_state = application.exit_door.state;
		// Hints wait behind controls card so arrival line is not missed
		if (!application.controls_card_open && !application.name_entry_open) application.dialogue_director.update(delta_seconds, dialogue_situation);
		float name_card_target = application.name_entry_open ? 1.0f : 0.0f;
		application.name_card_appear += (name_card_target - application.name_card_appear) * std::min(1.0f, delta_seconds * 9.0f);
		if (std::fabs(name_card_target - application.name_card_appear) < 0.01f) application.name_card_appear = name_card_target;
		float controls_card_target = application.controls_card_open ? 1.0f : 0.0f;
		application.controls_card_appear += (controls_card_target - application.controls_card_appear) * std::min(1.0f, delta_seconds * 9.0f);
		if (std::fabs(controls_card_target - application.controls_card_appear) < 0.01f) application.controls_card_appear = controls_card_target;

		application.seconds_since_orbit_input += delta_seconds;
		application.follow_camera.update(application.player_position, application.player_yaw, delta_seconds, application.seconds_since_orbit_input > 1.5f);

		application.world_streamer.upload_instances();
		application.trace_trail.upload(application.frame_pipeline.trail_mark_mesh());

		glm::mat4 view_matrix = application.follow_camera.view_matrix();
		glm::mat4 projection_matrix = glm::perspective(glm::radians(field_of_view_degrees), static_cast<float>(internal_width) / internal_height, 0.1f, 300.0f);
		feed_ray_tracer(view_matrix, projection_matrix);

		FrameInputs frame_inputs;
		frame_inputs.world = &current_world();
		frame_inputs.streamer = &application.world_streamer;
		frame_inputs.catalogue = &application.prop_catalogue;
		frame_inputs.textures = &application.texture_library;
		frame_inputs.character = &application.player_character;
		frame_inputs.character_clip_plane = character_clip_plane();
		frame_inputs.character_model_matrix = character_model_matrix();
		frame_inputs.doors = { &application.exit_door, &application.entry_door };
		frame_inputs.trail_style = application.trace_trail.style;
		frame_inputs.view_matrix = view_matrix;
		frame_inputs.projection_matrix = projection_matrix;
		frame_inputs.camera_position = application.follow_camera.eye_position;
		frame_inputs.shadow_focus = application.player_position;
		frame_inputs.time_seconds = application.elapsed_seconds;
		if (current_world().ground_is_open_water || current_world().standing_water_depth > 0.0f) {
			frame_inputs.water_wake_sources = application.trace_trail.recent_wake_sources(24, 3.5f);
			frame_inputs.water_world_offset = water_world_offset();
		}
		frame_inputs.standing_water_level = application.standing_water_level;
		frame_inputs.bend_marks = current_bend_marks();
		frame_inputs.traced_texture = application.tracing_enabled && application.traced_texture_width > 0 ? application.traced_texture : 0;
		// Weight rises as samples pile up, so noisy first samples barely show while moving
		// Eased over about half a second so image does not pump when walking starts or stops
		float converged_amount = std::clamp((application.traced_samples_per_pixel - 12) / 36.0f, 0.0f, 1.0f);
		// Capture saves after few samples, so it keeps early blend
		if (application.capture_mode) converged_amount = std::min(1.0f, application.traced_samples_per_pixel / 6.0f);
		// Dim bedroom stays grainy longest, raster picture keeps more say there
		float world_blend_share = current_world().is_infinite ? 1.0f : 0.5f;
		float target_blend_weight = application.trace_blend_strength * converged_amount * (application.capture_mode ? 1.0f : world_blend_share);
		// Traced picture is older than the raster one while the camera moves, so each pixel looks up where its surface sat in it
		// Stays off when the camera has not moved since the picture, so a resting view blends exactly as before
		glm::mat4 live_view_projection = projection_matrix * view_matrix;
		float camera_gap = 0.0f;
		for (int column_index = 0; column_index < 4; ++column_index) {
			glm::vec4 column_difference = live_view_projection[column_index] - application.traced_view_projection[column_index];
			camera_gap += glm::dot(column_difference, column_difference);
		}
		bool warp_possible = application.traced_pictures_to_skip == 0 && application.traced_texture_width > 0;
		frame_inputs.traced_distance_texture = application.traced_distance_texture;
		frame_inputs.traced_view_projection = application.traced_view_projection;
		frame_inputs.traced_camera_position = application.traced_camera_position;
		frame_inputs.traced_size = glm::ivec2(application.traced_texture_width, application.traced_texture_height);
		frame_inputs.traced_warp_enabled = warp_possible && camera_gap > 1e-8f;
		// Moving pictures hold fewer samples and show some grain, so they get a lower share than a resting one
		bool view_is_moving = !application.capture_mode && (application.walk_blend > 0.05f || application.seconds_since_orbit_input < 0.4f);
		if (view_is_moving) target_blend_weight = warp_possible ? application.trace_blend_strength * application.moving_blend_share * world_blend_share : 0.0f;
		application.smoothed_blend_weight += (target_blend_weight - application.smoothed_blend_weight) * std::min(1.0f, delta_seconds * 4.0f);
		frame_inputs.traced_blend_weight = application.tracing_enabled ? application.smoothed_blend_weight : 0.0f;
		frame_inputs.fade_colour = glm::vec3(0.0f);
		frame_inputs.fade_amount = fade_amount;
		frame_inputs.toggles = application.render_toggles;

		int framebuffer_width = 0, framebuffer_height = 0;
		glfwGetFramebufferSize(application.window, &framebuffer_width, &framebuffer_height);
		application.frame_pipeline.render(frame_inputs, framebuffer_width, framebuffer_height);
		bool capture_wants_dialogue = application.capture_mode && application.capture_step_index < application.capture_steps.size() && application.capture_steps[application.capture_step_index].show_dialogue;
		if (capture_wants_dialogue) application.dialogue_director.finish_current_line();
		if ((!application.capture_mode && !application.controls_card_open && !application.name_entry_open) || capture_wants_dialogue) {
			application.dialogue_bubble.draw(application.dialogue_director.bubble_content(application.elapsed_seconds), framebuffer_width, framebuffer_height);
		}
		if (!application.capture_mode) draw_overlay_text(framebuffer_width, framebuffer_height);
		if (application.name_card_appear > 0.0f) {
			NameCardContent name_card;
			name_card.title = "Hello";
			name_card.heading = "What is your name?";
			name_card.typed_name = application.typed_name;
			name_card.hint_text = "Up to 12 letters";
			name_card.footer_text = "Press Enter to start";
			name_card.appear_amount = application.name_card_appear;
			name_card.time_seconds = application.elapsed_seconds;
			application.dialogue_bubble.draw_name_card(name_card, framebuffer_width, framebuffer_height);
		}
		if (application.controls_card_appear > 0.0f) {
			application.controls_card_content.appear_amount = application.controls_card_appear;
			application.controls_card_content.time_seconds = application.elapsed_seconds;
			application.dialogue_bubble.draw_controls_card(application.controls_card_content, framebuffer_width, framebuffer_height);
		}

		if (application.save_screenshot_requested) {
			application.save_screenshot_requested = false;
			std::ostringstream screenshot_name;
			screenshot_name << "screenshot_" << static_cast<int>(application.elapsed_seconds * 1000.0f) << ".png";
			save_screenshot(screenshot_name.str());
		}

		if (self_test.enabled) run_self_test_step();
		glfwSwapBuffers(application.window);
#ifdef __APPLE__
		// GLFW 3.1 on newer macOS can leave window black until it moves, a one pixel nudge after first frame fixes it
		static bool window_nudged = false;
		if (!window_nudged) {
			window_nudged = true;
			int window_x = 0, window_y = 0;
			glfwGetWindowPos(application.window, &window_x, &window_y);
			glfwSetWindowPos(application.window, window_x + 1, window_y);
			glfwSetWindowPos(application.window, window_x, window_y);
		}
#endif
		glfwPollEvents();
	}

	if (application.capture_mode) std::cout << "Footfalls during capture: " << application.footfall_count << std::endl;
	application.ray_tracer.stop();
	application.world_streamer.end_world();
	application.player_character.release();
	application.prop_catalogue.release_all();
	application.texture_library.release_all();
	application.frame_pipeline.release();
	application.text_overlay.release();
	application.dialogue_bubble.release();
	application.footstep_player.release();
	glDeleteTextures(1, &application.traced_texture);
	glDeleteTextures(1, &application.traced_distance_texture);
	glfwTerminate();
	return application.benchmark_exit_code;
}

namespace {

void character_callback(GLFWwindow *, unsigned int code_point)
{
	if (application.name_entry_open) application.typed_name = add_name_character(application.typed_name, code_point);
}

void key_callback(GLFWwindow *window, int key, int, int action, int)
{
	// While name card is open keys only edit the name, holding backspace repeats
	if (application.name_entry_open) {
		if (action == GLFW_RELEASE) return;
		if (key == GLFW_KEY_ESCAPE) glfwSetWindowShouldClose(window, GL_TRUE);
		if (key == GLFW_KEY_BACKSPACE) application.typed_name = remove_name_character(application.typed_name);
		if ((key == GLFW_KEY_ENTER || key == GLFW_KEY_KP_ENTER) && action == GLFW_PRESS) {
			application.dialogue_director.set_speaker_name(finished_name(application.typed_name, player_speaker_name));
			application.name_entry_open = false;
			application.controls_card_open = true;
		}
		return;
	}
	if (action != GLFW_PRESS) return;
	// While card is open, any key closes it and does nothing else, so a stray T does not turn tracing off
	if (application.controls_card_open && key != GLFW_KEY_ESCAPE) {
		application.controls_card_open = false;
		return;
	}
	switch (key) {
	case GLFW_KEY_ESCAPE: glfwSetWindowShouldClose(window, GL_TRUE); break;
	case GLFW_KEY_F: application.show_frame_rate = !application.show_frame_rate; break;
	case GLFW_KEY_H: application.controls_card_open = true; break;
	case GLFW_KEY_T:
		application.tracing_enabled = !application.tracing_enabled;
		application.traced_samples_per_pixel = 0;
		application.tracer_waiting_for_snapshot = true;
		application.last_submitted_view_projection = glm::mat4(0.0f);
		break;
	case GLFW_KEY_E:
	case GLFW_KEY_ENTER:
	case GLFW_KEY_SPACE:
		application.dialogue_director.advance();
		break;
	case GLFW_KEY_M:
		application.footstep_player.set_muted(!application.footstep_player.muted());
		break;
	case GLFW_KEY_N:
		if (application.transition_phase == TransitionPhase::none && !is_back_home()) {
			application.transition_phase = TransitionPhase::fading_out;
			application.transition_timer = 0.0f;
		}
		break;
	case GLFW_KEY_F12: application.save_screenshot_requested = true; break;
	default: break;
	}
}

void scroll_callback(GLFWwindow *, double, double offset_y)
{
	application.follow_camera.add_zoom_input(static_cast<float>(offset_y));
}

void mouse_button_callback(GLFWwindow *window, int button, int action, int)
{
	bool is_pressed = action == GLFW_PRESS;
	if (application.name_entry_open) return;
	// A click closes controls card and does not start a drag
	if (is_pressed && application.controls_card_open) {
		application.controls_card_open = false;
		return;
	}
	if (button == GLFW_MOUSE_BUTTON_LEFT) application.left_button_held = is_pressed;
	if (button == GLFW_MOUSE_BUTTON_RIGHT) application.right_button_held = is_pressed;
	if (button == GLFW_MOUSE_BUTTON_MIDDLE) application.middle_button_held = is_pressed;
	application.mouse_dragging = application.left_button_held || application.right_button_held;
	glfwGetCursorPos(window, &application.last_cursor_x, &application.last_cursor_y);
}

void cursor_callback(GLFWwindow *, double cursor_x, double cursor_y)
{
	if (application.mouse_dragging) {
		float delta_x = static_cast<float>(cursor_x - application.last_cursor_x);
		float delta_y = static_cast<float>(cursor_y - application.last_cursor_y);
		// Either drag turns camera, walking keys follow where it looks
		application.follow_camera.add_orbit_input(-delta_x * 0.006f, delta_y * 0.005f);
		application.seconds_since_orbit_input = 0.0f;
	}
	application.last_cursor_x = cursor_x;
	application.last_cursor_y = cursor_y;
}

}
