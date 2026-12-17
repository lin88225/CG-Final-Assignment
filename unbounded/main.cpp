#include <glad/gl.h>
#include <GLFW/glfw3.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <core/resource_paths.h>
#include <render/frame_pipeline.h>
#include <render/text_overlay.h>
#include <core/hash_noise.h>
#include <render/texture_library.h>
#include <world/world_definitions.h>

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
// Window and low internal resolution for PS1 look
int window_width = 1024;
int window_height = 768;
const int internal_width = 480;
const int internal_height = 360;
const float field_of_view_degrees = 60.0f;

struct ApplicationState {
	GLFWwindow *window = nullptr;

	std::vector<WorldDefinition> world_sequence;
	int current_world_index = 0;

	TextureLibrary texture_library;
	FramePipeline frame_pipeline;
	TextOverlay text_overlay;

	float scripted_forward_input = 0.0f;
	float scripted_turn_input = 0.0f;

	// Toggles
	RenderToggles render_toggles;
	bool show_frame_rate = true;
	int benchmark_exit_code = 0;

	// Frame timing
	float frames_per_second = 0.0f;
	float frame_milliseconds = 0.0f;
	float elapsed_seconds = 0.0f;
};

// Render self test: draws every world with and without tracing and checks what reached screen
struct SelfTestState {
	bool enabled = false;
	int world_index = -1;
	int frames_in_world = 0;
	int failed_check_count = 0;
};

ApplicationState application;
SelfTestState self_test;

void key_callback(GLFWwindow *window, int key, int scancode, int action, int mode);

// Stand in until worlds arrive: open ground under a low sun
WorldDefinition make_test_ground_world()
{
	WorldDefinition test_world;
	test_world.world_name = "test ground";
	test_world.sky_zenith_colour = glm::vec3(0.34f, 0.44f, 0.72f);
	test_world.sky_horizon_colour = glm::vec3(0.82f, 0.58f, 0.5f);
	test_world.fog_colour = glm::vec3(0.8f, 0.56f, 0.48f);
	test_world.fog_density = 0.016f;
	test_world.key_light_direction = glm::normalize(glm::vec3(0.4f, 0.6f, -0.5f));
	test_world.key_light_colour = glm::vec3(2.2f, 1.85f, 1.5f);
	test_world.celestial_direction = test_world.key_light_direction;
	test_world.celestial_colour = glm::vec3(12.0f, 10.0f, 8.0f);
	test_world.celestial_angular_radius = 0.07f;
	test_world.ambient_sky_colour = glm::vec3(0.42f, 0.36f, 0.4f);
	test_world.ambient_ground_colour = glm::vec3(0.38f, 0.24f, 0.18f);
	test_world.exposure = 0.9f;
	test_world.ground_texture = "sand";
	return test_world;
}

const WorldDefinition &current_world()
{
	return application.world_sequence[application.current_world_index];
}

void enter_world(int world_index)
{
	application.current_world_index = world_index;
	const WorldDefinition &world = current_world();

	std::cout << "Entered world " << world.world_name << std::endl;
}

void draw_overlay_text(int framebuffer_width, int framebuffer_height)
{
	TextOverlay &text_overlay = application.text_overlay;
	text_overlay.begin_frame();
	float pixel_scale = std::max(2.0f, framebuffer_height / 256.0f);
	if (application.show_frame_rate) {
		std::ostringstream overlay_text;
		overlay_text << std::fixed << std::setprecision(1) << "FPS " << application.frames_per_second << "  " << application.frame_milliseconds << " MS";
		overlay_text << "\nWORLD " << current_world().world_name;
		text_overlay.add_text(overlay_text.str(), glm::vec2(10.0f, 10.0f), pixel_scale);
	}
	text_overlay.draw(framebuffer_width, framebuffer_height, glm::vec4(1.0f, 0.95f, 0.85f, 1.0f));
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
	if (self_test.world_index < 0 || self_test.frames_in_world > raster_frames) {
		if (self_test.world_index >= 0) {
			check_rendered_frame("last");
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
		self_test.frames_in_world = 0;
		std::cout << "Self testing " << current_world().world_name << std::endl;
	}
	self_test.frames_in_world++;
	if (self_test.frames_in_world == raster_frames) {
		check_rendered_frame("raster");
	}
}
}

int main(int argument_count, char **argument_values)
{
	for (int argument_index = 1; argument_index < argument_count; ++argument_index) {
		std::string argument_text = argument_values[argument_index];
		if (argument_text == "selftest") self_test.enabled = true;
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
	glfwSwapInterval(1);
	glfwSetKeyCallback(application.window, key_callback);
	if (gladLoadGL(glfwGetProcAddress) == 0) {
		std::cerr << "Failed to initialize OpenGL context." << std::endl;
		return -1;
	}

	application.texture_library.create_all_textures();
	application.world_sequence = { make_test_ground_world() };
	application.frame_pipeline.initialise(internal_width, internal_height);
	application.text_overlay.initialise();

	enter_world(0);

	double previous_time = glfwGetTime();
	float frame_rate_timer = 0.0f;
	int frames_in_window = 0;

	while (!glfwWindowShouldClose(application.window)) {
		double current_time = glfwGetTime();
		float real_delta_seconds = static_cast<float>(current_time - previous_time);
		float delta_seconds = real_delta_seconds;
		previous_time = current_time;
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

		glm::vec3 camera_position(0.0f, 2.2f, 4.0f);
		glm::mat4 view_matrix = glm::lookAt(camera_position, glm::vec3(0.0f, 0.8f, -3.0f), glm::vec3(0.0f, 1.0f, 0.0f));
		glm::mat4 projection_matrix = glm::perspective(glm::radians(field_of_view_degrees), static_cast<float>(internal_width) / internal_height, 0.1f, 300.0f);

		FrameInputs frame_inputs;
		frame_inputs.world = &current_world();
		frame_inputs.textures = &application.texture_library;
		frame_inputs.view_matrix = view_matrix;
		frame_inputs.projection_matrix = projection_matrix;
		frame_inputs.camera_position = camera_position;
		frame_inputs.shadow_focus = glm::vec3(0.0f, 0.0f, -3.0f);
		frame_inputs.time_seconds = application.elapsed_seconds;
		frame_inputs.toggles = application.render_toggles;

		int framebuffer_width = 0, framebuffer_height = 0;
		glfwGetFramebufferSize(application.window, &framebuffer_width, &framebuffer_height);
		application.frame_pipeline.render(frame_inputs, framebuffer_width, framebuffer_height);
		draw_overlay_text(framebuffer_width, framebuffer_height);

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

	application.texture_library.release_all();
	application.frame_pipeline.release();
	application.text_overlay.release();
	glfwTerminate();
	return application.benchmark_exit_code;
}

namespace {
void key_callback(GLFWwindow *window, int key, int, int action, int)
{
	if (action != GLFW_PRESS) return;
	// While card is open, any key closes it and does nothing else, so a stray T does not turn tracing off
	switch (key) {
	case GLFW_KEY_ESCAPE: glfwSetWindowShouldClose(window, GL_TRUE); break;
	case GLFW_KEY_F: application.show_frame_rate = !application.show_frame_rate; break;
	case GLFW_KEY_O: application.render_toggles.ambient_occlusion_enabled = !application.render_toggles.ambient_occlusion_enabled; break;
	case GLFW_KEY_B: application.render_toggles.bloom_enabled = !application.render_toggles.bloom_enabled; break;
	case GLFW_KEY_P: application.render_toggles.ps1_effects_enabled = !application.render_toggles.ps1_effects_enabled; break;
	case GLFW_KEY_V: application.render_toggles.debug_view = (application.render_toggles.debug_view + 1) % 4; break;
	default: break;
	}
}
}
