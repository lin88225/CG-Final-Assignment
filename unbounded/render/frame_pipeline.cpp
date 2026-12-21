#include "frame_pipeline.h"

#include <character/skinned_character.h>
#include <core/hash_noise.h>
#include <core/resource_paths.h>
#include <render/shader.h>
#include <world/door_portal.h>
#include <world/world_streamer.h>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <chrono>
#include <fstream>
#include <map>
#include <string>
#include <iostream>
#include <sstream>

namespace {

int incomplete_framebuffer_count = 0;

// Locations looked up once per program and name, then kept, so per frame uniform calls skip a string search in driver
GLint uniform_location(GLuint program_id, const char *uniform_name)
{
	static std::map<std::pair<GLuint, std::string>, GLint> cached_locations;
	auto cache_key = std::make_pair(program_id, std::string(uniform_name));
	auto found_entry = cached_locations.find(cache_key);
	if (found_entry != cached_locations.end()) return found_entry->second;
	GLint location = glGetUniformLocation(program_id, uniform_name);
	cached_locations.emplace(cache_key, location);
	return location;
}

// Overloads keep uniform calls short for programs used once per frame
void set_uniform(GLuint program_id, const char *uniform_name, float value) { glUniform1f(uniform_location(program_id, uniform_name), value); }
void set_uniform(GLuint program_id, const char *uniform_name, int value) { glUniform1i(uniform_location(program_id, uniform_name), value); }
void set_uniform(GLuint program_id, const char *uniform_name, const glm::vec2 &value) { glUniform2fv(uniform_location(program_id, uniform_name), 1, glm::value_ptr(value)); }
void set_uniform(GLuint program_id, const char *uniform_name, const glm::vec3 &value) { glUniform3fv(uniform_location(program_id, uniform_name), 1, glm::value_ptr(value)); }
void set_uniform(GLuint program_id, const char *uniform_name, const glm::mat4 &value) { glUniformMatrix4fv(uniform_location(program_id, uniform_name), 1, GL_FALSE, glm::value_ptr(value)); }

// Uniforms read by sky_common.glsl, set on every program that includes it
void set_sky_uniforms(GLuint program_id, const WorldDefinition &world, float time_seconds)
{
	set_uniform(program_id, "sky_zenith_colour", world.sky_zenith_colour);
	set_uniform(program_id, "sky_horizon_colour", world.sky_horizon_colour);
	set_uniform(program_id, "celestial_direction", world.celestial_direction);
	set_uniform(program_id, "celestial_colour", world.celestial_colour);
	set_uniform(program_id, "celestial_angular_radius", world.celestial_angular_radius);
	set_uniform(program_id, "cloud_coverage", world.cloud_coverage);
	set_uniform(program_id, "cloud_lit_colour", world.cloud_lit_colour);
	set_uniform(program_id, "cloud_shadow_colour", world.cloud_shadow_colour);
	set_uniform(program_id, "cloud_time", time_seconds);
	set_uniform(program_id, "water_horizon_enabled", world.ground_is_open_water ? 1.0f : 0.0f);
	set_uniform(program_id, "water_albedo", world.ground_tint);
	set_uniform(program_id, "water_reflectivity", world.ground_mirror_reflectivity);
	set_uniform(program_id, "water_ambient_colour", world.ambient_sky_colour);
}

void bind_texture_unit(GLuint program_id, const char *sampler_name, int texture_unit, GLuint texture_id)
{
	glActiveTexture(GL_TEXTURE0 + texture_unit);
	glBindTexture(GL_TEXTURE_2D, texture_id);
	set_uniform(program_id, sampler_name, texture_unit);
}

GLuint create_colour_texture(int texture_width, int texture_height, GLint internal_format, GLenum pixel_format, GLenum filter_mode)
{
	GLuint texture_id = 0;
	glGenTextures(1, &texture_id);
	glBindTexture(GL_TEXTURE_2D, texture_id);
	glTexImage2D(GL_TEXTURE_2D, 0, internal_format, texture_width, texture_height, 0, pixel_format, GL_FLOAT, nullptr);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter_mode);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter_mode);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	return texture_id;
}

GLuint create_framebuffer(const std::vector<GLuint> &colour_textures, GLuint depth_texture)
{
	GLuint framebuffer_id = 0;
	glGenFramebuffers(1, &framebuffer_id);
	glBindFramebuffer(GL_FRAMEBUFFER, framebuffer_id);
	std::vector<GLenum> draw_buffers;
	for (size_t attachment_index = 0; attachment_index < colour_textures.size(); ++attachment_index) {
		glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0 + static_cast<GLenum>(attachment_index), GL_TEXTURE_2D, colour_textures[attachment_index], 0);
		draw_buffers.push_back(GL_COLOR_ATTACHMENT0 + static_cast<GLenum>(attachment_index));
	}
	if (depth_texture) {
		glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, depth_texture, 0);
	}
	if (draw_buffers.empty()) {
		glDrawBuffer(GL_NONE);
		glReadBuffer(GL_NONE);
	} else {
		glDrawBuffers(static_cast<GLsizei>(draw_buffers.size()), draw_buffers.data());
	}
	if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
		std::cerr << "Framebuffer incomplete" << std::endl;
		incomplete_framebuffer_count++;
	}
	glBindFramebuffer(GL_FRAMEBUFFER, 0);
	return framebuffer_id;
}

// Reads a shader and pastes in any file named on an #include line, GLSL 330 has no include of its own
std::string read_shader_with_includes(const std::string &file_name)
{
	std::ifstream shader_stream(resolve_resource_path("shader/" + file_name));
	std::stringstream expanded_source;
	std::string source_line;
	while (std::getline(shader_stream, source_line)) {
		size_t include_position = source_line.find("#include \"");
		if (include_position != std::string::npos) {
			size_t name_start = include_position + 10;
			size_t name_end = source_line.find('"', name_start);
			expanded_source << read_shader_with_includes(source_line.substr(name_start, name_end - name_start)) << "\n";
		} else {
			expanded_source << source_line << "\n";
		}
	}
	return expanded_source.str();
}

GLuint load_program(const char *vertex_file, const char *fragment_file)
{
	GLuint program_id = LoadShadersFromString(read_shader_with_includes(vertex_file), read_shader_with_includes(fragment_file));
	if (program_id == 0) {
		std::cerr << "Failed to load shaders " << vertex_file << " " << fragment_file << std::endl;
	}
	return program_id;
}

}

void FramePipeline::initialise(int new_internal_width, int new_internal_height)
{
	internal_width = new_internal_width;
	internal_height = new_internal_height;
	glGenVertexArrays(1, &empty_vertex_array);
	create_targets();
	load_programs();

	// Unit quad on ground for trail marks
	MeshData mark_quad;
	mark_quad.vertices = {
		{ glm::vec3(-0.5f, 0.0f, -0.5f), glm::vec3(0, 1, 0), glm::vec3(1.0f), glm::vec2(0.0f, 0.0f) },
		{ glm::vec3(-0.5f, 0.0f, 0.5f), glm::vec3(0, 1, 0), glm::vec3(1.0f), glm::vec2(0.0f, 1.0f) },
		{ glm::vec3(0.5f, 0.0f, 0.5f), glm::vec3(0, 1, 0), glm::vec3(1.0f), glm::vec2(1.0f, 1.0f) },
		{ glm::vec3(0.5f, 0.0f, -0.5f), glm::vec3(0, 1, 0), glm::vec3(1.0f), glm::vec2(1.0f, 0.0f) },
	};
	mark_quad.indices = { 0, 1, 2, 0, 2, 3 };
	trail_marks.upload(mark_quad);

	// Hemisphere kernel, samples pulled toward centre so near contacts count more
	SeededRandom kernel_random(4242U);
	const int kernel_size = 24;
	for (int sample_index = 0; sample_index < kernel_size; ++sample_index) {
		glm::vec3 sample_direction(kernel_random.next_range(-1.0f, 1.0f), kernel_random.next_range(-1.0f, 1.0f), kernel_random.next_range(0.05f, 1.0f));
		sample_direction = glm::normalize(sample_direction) * kernel_random.next_unit_float();
		float sample_fraction = static_cast<float>(sample_index) / kernel_size;
		sample_direction *= 0.1f + 0.9f * sample_fraction * sample_fraction;
		ssao_kernel.push_back(sample_direction);
	}
	std::vector<glm::vec3> noise_vectors;
	for (int noise_index = 0; noise_index < 16; ++noise_index) {
		noise_vectors.push_back(glm::vec3(kernel_random.next_range(-1.0f, 1.0f), kernel_random.next_range(-1.0f, 1.0f), 0.0f));
	}
	glGenTextures(1, &rotation_noise_texture);
	glBindTexture(GL_TEXTURE_2D, rotation_noise_texture);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, 4, 4, 0, GL_RGB, GL_FLOAT, noise_vectors.data());
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
}

void FramePipeline::create_targets()
{
	// Shadow map with hardware depth compare for sampler2DShadow
	glGenTextures(1, &shadow_depth_texture);
	glBindTexture(GL_TEXTURE_2D, shadow_depth_texture);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, shadow_map_size, shadow_map_size, 0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
	shadow_framebuffer = create_framebuffer({}, shadow_depth_texture);
	glGenTextures(1, &far_shadow_depth_texture);
	glBindTexture(GL_TEXTURE_2D, far_shadow_depth_texture);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, shadow_map_size, shadow_map_size, 0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
	far_shadow_framebuffer = create_framebuffer({}, far_shadow_depth_texture);

	// Scene targets at low internal resolution, RGBA16F because RGB16F is not always renderable in 3.3
	direct_light_texture = create_colour_texture(internal_width, internal_height, GL_RGBA16F, GL_RGBA, GL_NEAREST);
	ambient_light_texture = create_colour_texture(internal_width, internal_height, GL_RGBA16F, GL_RGBA, GL_NEAREST);
	view_normal_texture = create_colour_texture(internal_width, internal_height, GL_RGBA16F, GL_RGBA, GL_NEAREST);
	glGenTextures(1, &scene_depth_texture);
	glBindTexture(GL_TEXTURE_2D, scene_depth_texture);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, internal_width, internal_height, 0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	scene_framebuffer = create_framebuffer({ direct_light_texture, ambient_light_texture, view_normal_texture }, scene_depth_texture);

	occlusion_texture = create_colour_texture(internal_width, internal_height, GL_R8, GL_RED, GL_LINEAR);
	occlusion_framebuffer = create_framebuffer({ occlusion_texture }, 0);
	occlusion_blurred_texture = create_colour_texture(internal_width, internal_height, GL_R8, GL_RED, GL_LINEAR);
	occlusion_blur_framebuffer = create_framebuffer({ occlusion_blurred_texture }, 0);

	// Combined frame shares scene depth so trail and particles depth test against world
	combined_texture = create_colour_texture(internal_width, internal_height, GL_RGBA16F, GL_RGBA, GL_LINEAR);
	combined_framebuffer = create_framebuffer({ combined_texture }, scene_depth_texture);
	pixelated_texture = create_colour_texture(internal_width, internal_height, GL_RGBA16F, GL_RGBA, GL_NEAREST);
	pixelated_framebuffer = create_framebuffer({ pixelated_texture }, 0);
	glGenTextures(1, &depth_copy_texture);
	glBindTexture(GL_TEXTURE_2D, depth_copy_texture);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, internal_width, internal_height, 0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	depth_copy_framebuffer = create_framebuffer({}, depth_copy_texture);

	// Water sheet: two triangles in unit square, vertex shader scales and centres them on camera
	const float sheet_corners[12] = { -1, -1, 1, -1, 1, 1, -1, -1, 1, 1, -1, 1 };
	glGenVertexArrays(1, &water_sheet_vertex_array);
	glBindVertexArray(water_sheet_vertex_array);
	glGenBuffers(1, &water_sheet_vertex_buffer);
	glBindBuffer(GL_ARRAY_BUFFER, water_sheet_vertex_buffer);
	glBufferData(GL_ARRAY_BUFFER, sizeof(sheet_corners), sheet_corners, GL_STATIC_DRAW);
	glEnableVertexAttribArray(0);
	glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
	glBindVertexArray(0);

	for (int bloom_index = 0; bloom_index < 2; ++bloom_index) {
		bloom_textures[bloom_index] = create_colour_texture(internal_width / 2, internal_height / 2, GL_RGBA16F, GL_RGBA, GL_LINEAR);
		bloom_framebuffers[bloom_index] = create_framebuffer({ bloom_textures[bloom_index] }, 0);
	}
}

FramePipeline::SceneProgram FramePipeline::load_scene_program(const char *vertex_file, const char *fragment_file)
{
	SceneProgram scene_program;
	scene_program.program_id = load_program(vertex_file, fragment_file);
	GLuint program_id = scene_program.program_id;
	scene_program.view_projection = glGetUniformLocation(program_id, "view_projection");
	scene_program.view_matrix = glGetUniformLocation(program_id, "view_matrix");
	scene_program.light_view_projection = glGetUniformLocation(program_id, "light_view_projection");
	scene_program.time_seconds = glGetUniformLocation(program_id, "time_seconds");
	scene_program.wind_direction = glGetUniformLocation(program_id, "wind_direction");
	scene_program.snap_resolution = glGetUniformLocation(program_id, "snap_resolution");
	scene_program.vertex_snap_enabled = glGetUniformLocation(program_id, "vertex_snap_enabled");
	scene_program.key_light_direction = glGetUniformLocation(program_id, "key_light_direction");
	scene_program.key_light_colour = glGetUniformLocation(program_id, "key_light_colour");
	scene_program.ambient_sky_colour = glGetUniformLocation(program_id, "ambient_sky_colour");
	scene_program.ambient_ground_colour = glGetUniformLocation(program_id, "ambient_ground_colour");
	scene_program.emissive_strength = glGetUniformLocation(program_id, "emissive_strength");
	scene_program.shadow_texel_size = glGetUniformLocation(program_id, "shadow_texel_size");
	scene_program.albedo_texture = glGetUniformLocation(program_id, "albedo_texture");
	scene_program.shadow_map = glGetUniformLocation(program_id, "shadow_map");
	scene_program.far_shadow_map = glGetUniformLocation(program_id, "far_shadow_map");
	scene_program.far_light_view_projection = glGetUniformLocation(program_id, "far_light_view_projection");
	scene_program.joint_matrices = glGetUniformLocation(program_id, "joint_matrices");
	scene_program.model_matrix = glGetUniformLocation(program_id, "model_matrix");
	scene_program.base_colour = glGetUniformLocation(program_id, "base_colour");
	return scene_program;
}

void FramePipeline::load_programs()
{
	static_scene_program = load_scene_program("scene_static.vert", "scene.frag");
	skinned_scene_program = load_scene_program("scene_skinned.vert", "scene.frag");
	static_shadow_program = load_scene_program("shadow_static.vert", "shadow.frag");
	skinned_shadow_program = load_scene_program("shadow_skinned.vert", "shadow.frag");
	sky_program = load_program("fullscreen.vert", "sky.frag");
	ssao_program = load_program("fullscreen.vert", "ssao.frag");
	ssao_blur_program = load_program("fullscreen.vert", "ssao_blur.frag");
	composite_program = load_program("fullscreen.vert", "composite.frag");
	traced_blend_program = load_program("fullscreen.vert", "traced_blend.frag");
	character_pixelate_program = load_program("fullscreen.vert", "character_pixelate.frag");
	water_surface_program = load_program("water_surface.vert", "water_surface.frag");
	glass_program = load_program("glass.vert", "glass.frag");
	trail_program = load_program("trail.vert", "trail.frag");
	particle_program = load_program("particles.vert", "particles.frag");
	bloom_bright_program = load_program("fullscreen.vert", "bloom_bright.frag");
	bloom_blur_program = load_program("fullscreen.vert", "bloom_blur.frag");
	final_output_program = load_program("fullscreen.vert", "final_output.frag");
}

void FramePipeline::draw_fullscreen()
{
	glBindVertexArray(empty_vertex_array);
	glDrawArrays(GL_TRIANGLES, 0, 3);
	glBindVertexArray(0);
}

glm::mat4 FramePipeline::compute_light_view_projection(const FrameInputs &frame_inputs, float half_extent) const
{
	glm::vec3 light_direction = frame_inputs.world->key_light_direction;
	glm::vec3 up_vector = std::fabs(light_direction.y) > 0.95f ? glm::vec3(0.0f, 0.0f, 1.0f) : glm::vec3(0.0f, 1.0f, 0.0f);
	glm::vec3 focus_point = frame_inputs.shadow_focus;
	glm::mat4 light_view = glm::lookAt(focus_point + light_direction * 80.0f, focus_point, up_vector);
	// Snap focus to whole shadow texels so edges do not crawl as player walks
	float texel_world_size = 2.0f * half_extent / shadow_map_size;
	glm::vec4 focus_in_light = light_view * glm::vec4(focus_point, 1.0f);
	glm::vec2 snapped_focus = glm::floor(glm::vec2(focus_in_light) / texel_world_size) * texel_world_size;
	glm::vec2 snap_correction = snapped_focus - glm::vec2(focus_in_light);
	glm::mat4 light_projection = glm::ortho(-half_extent + snap_correction.x, half_extent + snap_correction.x,
		-half_extent + snap_correction.y, half_extent + snap_correction.y, 1.0f, 180.0f);
	return light_projection * light_view;
}

void FramePipeline::draw_world_geometry(const FrameInputs &frame_inputs, const SceneProgram &scene_program, bool is_shadow_pass)
{
	const WorldDefinition &world = *frame_inputs.world;
	auto bind_material = [&](const PropMaterial &material) {
		if (is_shadow_pass) return;
		glActiveTexture(GL_TEXTURE0);
		glBindTexture(GL_TEXTURE_2D, frame_inputs.textures->get(material.texture_name).gl_texture_id);
		glUniform1f(scene_program.emissive_strength, material.emissive_strength);
	};

	// Streamed props and fixed room parts
	for (int prop_index : frame_inputs.streamer->props_in_use()) {
		CatalogueProp &catalogue_prop = frame_inputs.catalogue->at(prop_index);
		if (is_shadow_pass && !catalogue_prop.material.casts_shadow) continue;
		// Glass has its own pass after composite
		if (catalogue_prop.material.glass_refractive_index > 0.0f) continue;
		bind_material(catalogue_prop.material);
		catalogue_prop.gpu_mesh.draw_instances();
	}

	// Ground chunks, open water switches on sky mirror for this draw only
	if (world.is_infinite && !world.hide_streamed_ground) {
		PropMaterial ground_material;
		ground_material.texture_name = world.ground_texture;
		bind_material(ground_material);
		GLint water_location = uniform_location(scene_program.program_id, "water_surface_strength");
		GLint fade_end_location = uniform_location(scene_program.program_id, "prop_fade_end");
		if (!is_shadow_pass && world.ground_is_open_water) glUniform1f(water_location, 1.0f);
		// Ground never fades, it has to meet water drawn by sky pass
		if (!is_shadow_pass) glUniform1f(fade_end_location, 0.0f);
		for (const auto &world_chunk : frame_inputs.streamer->loaded_chunks()) {
			world_chunk->ground_gpu_mesh.draw_instances();
		}
		if (!is_shadow_pass && world.ground_is_open_water) glUniform1f(water_location, 0.0f);
		if (!is_shadow_pass) glUniform1f(fade_end_location, world.prop_fade_end);
	}

	// Doors, instance lists refreshed every frame because they animate
	std::vector<InstanceData> frame_instances, leaf_instances, light_instances;
	for (const DoorPortal *door : frame_inputs.doors) {
		if (!door->is_visible()) continue;
		frame_instances.push_back({ door->frame_matrix(), glm::vec4(1.0f, 1.0f, 1.0f, 0.0f) });
		leaf_instances.push_back({ door->leaf_matrix(), glm::vec4(1.0f, 1.0f, 1.0f, 0.0f) });
		if (door->open_fraction() > 0.01f) light_instances.push_back({ door->light_matrix(), glm::vec4(1.0f, 1.0f, 1.0f, 0.0f) });
	}
	const char *door_part_names[3] = { "door_frame", "door_leaf", "door_light" };
	const std::vector<InstanceData> *door_part_instances[3] = { &frame_instances, &leaf_instances, &light_instances };
	for (int part_index = 0; part_index < 3; ++part_index) {
		int prop_index = frame_inputs.catalogue->index_of(door_part_names[part_index]);
		CatalogueProp &door_prop = frame_inputs.catalogue->at(prop_index);
		if (is_shadow_pass && !door_prop.material.casts_shadow) continue;
		bind_material(door_prop.material);
		if (part_index == 1 && !is_shadow_pass) {
			// Each leaf needs its own doorway plane
			size_t instance_index = 0;
			for (const DoorPortal *door : frame_inputs.doors) {
				if (!door->is_visible()) continue;
				glUniform1f(glGetUniformLocation(scene_program.program_id, "portal_enabled"), 1.0f);
				glUniform4fv(glGetUniformLocation(scene_program.program_id, "portal_plane"), 1, glm::value_ptr(door->doorway_plane()));
				glUniform3fv(glGetUniformLocation(scene_program.program_id, "eye_position"), 1, glm::value_ptr(frame_inputs.camera_position));
				door_prop.gpu_mesh.set_instances({ (*door_part_instances[part_index])[instance_index++] });
				door_prop.gpu_mesh.draw_instances();
			}
			glUniform1f(glGetUniformLocation(scene_program.program_id, "portal_enabled"), 0.0f);
		} else {
			door_prop.gpu_mesh.set_instances(*door_part_instances[part_index]);
			door_prop.gpu_mesh.draw_instances();
		}
	}
}

void FramePipeline::draw_character(const FrameInputs &frame_inputs, const SceneProgram &scene_program, bool is_shadow_pass)
{
	const SkinnedCharacter *character = frame_inputs.character;
	if (!character || !character->is_loaded()) return;
	const std::vector<glm::mat4> &joint_matrices = character->joint_matrices();
	if (!joint_matrices.empty()) {
		glUniformMatrix4fv(scene_program.joint_matrices, static_cast<GLsizei>(std::min<size_t>(joint_matrices.size(), 100)), GL_FALSE, glm::value_ptr(joint_matrices[0]));
	}
	glm::mat4 full_model_matrix = frame_inputs.character_model_matrix * character->normalisation_matrix();
	glUniformMatrix4fv(scene_program.model_matrix, 1, GL_FALSE, glm::value_ptr(full_model_matrix));
	for (const CharacterPrimitive &primitive : character->primitives()) {
		if (!is_shadow_pass) {
			glUniform3fv(scene_program.base_colour, 1, glm::value_ptr(primitive.base_colour));
			glUniform1f(scene_program.emissive_strength, 0.0f);
			glActiveTexture(GL_TEXTURE0);
			GLuint texture_id = primitive.base_colour_texture_id ? primitive.base_colour_texture_id : frame_inputs.textures->get("plain").gl_texture_id;
			glBindTexture(GL_TEXTURE_2D, texture_id);
		}
		glBindVertexArray(primitive.vertex_array_id);
		glDrawElements(GL_TRIANGLES, primitive.index_count, GL_UNSIGNED_INT, nullptr);
	}
	glBindVertexArray(0);
}

int FramePipeline::incomplete_framebuffers()
{
	return incomplete_framebuffer_count;
}

void FramePipeline::end_profiled_pass(const char *pass_name)
{
	if (!profiling_enabled) return;
	// Waiting for GPU makes each pass's time its own, only done when profiling since it stalls pipeline
	glFinish();
	auto now_time = std::chrono::steady_clock::now();
	pass_total_milliseconds[pass_name] += std::chrono::duration<double, std::milli>(now_time - profile_mark_time).count();
	profile_mark_time = now_time;
}

void FramePipeline::print_pass_profile(int frame_count) const
{
	std::cout << "Average milliseconds per pass over " << frame_count << " frames" << std::endl;
	for (const auto &pass_entry : pass_total_milliseconds) {
		std::cout << "  " << pass_entry.first << ": " << pass_entry.second / std::max(frame_count, 1) << std::endl;
	}
}

void FramePipeline::render_shadow_cascade(const FrameInputs &frame_inputs, GLuint target_framebuffer, const glm::mat4 &cascade_view_projection, const glm::vec3 &raster_wind, bool include_character)
{
	glBindFramebuffer(GL_FRAMEBUFFER, target_framebuffer);
	glViewport(0, 0, shadow_map_size, shadow_map_size);
	glEnable(GL_DEPTH_TEST);
	glDepthMask(GL_TRUE);
	glClear(GL_DEPTH_BUFFER_BIT);
	glUseProgram(static_shadow_program.program_id);
	glUniformMatrix4fv(uniform_location(static_shadow_program.program_id, "light_view_projection"), 1, GL_FALSE, glm::value_ptr(cascade_view_projection));
	glUniform1f(static_shadow_program.time_seconds, frame_inputs.time_seconds);
	glUniform3fv(static_shadow_program.wind_direction, 1, glm::value_ptr(raster_wind));
	draw_world_geometry(frame_inputs, static_shadow_program, true);
	if (include_character) {
		glUseProgram(skinned_shadow_program.program_id);
		glUniformMatrix4fv(uniform_location(skinned_shadow_program.program_id, "light_view_projection"), 1, GL_FALSE, glm::value_ptr(cascade_view_projection));
		draw_character(frame_inputs, skinned_shadow_program, true);
	}
}

void FramePipeline::render(const FrameInputs &frame_inputs, int window_width, int window_height)
{
	profile_mark_time = std::chrono::steady_clock::now();
	if (profiling_enabled) glFinish();
	const WorldDefinition &world = *frame_inputs.world;
	// Tracer has no plant sway, so it settles while traced image is blended in and two images line up
	glm::vec3 raster_wind = world.wind_direction * (1.0f - std::clamp(frame_inputs.traced_blend_weight, 0.0f, 1.0f));
	glm::mat4 view_projection = frame_inputs.projection_matrix * frame_inputs.view_matrix;
	// Two cascades outdoors: sharp near one round player, wide far one so shadows reach on to fog
	float near_half_extent = world.is_infinite ? 20.0f : 9.0f;
	float far_half_extent = world.is_infinite ? 90.0f : 9.0f;
	glm::mat4 light_view_projection = compute_light_view_projection(frame_inputs, near_half_extent);
	glm::mat4 far_light_view_projection = compute_light_view_projection(frame_inputs, far_half_extent);
	bool far_cascade_enabled = world.is_infinite;
	glDisable(GL_CULL_FACE);

	// Pass 1: shadow maps from key light
	render_shadow_cascade(frame_inputs, shadow_framebuffer, light_view_projection, raster_wind, true);
	if (far_cascade_enabled) {
		// Character is too small to matter in wide cascade, near one always covers her
		render_shadow_cascade(frame_inputs, far_shadow_framebuffer, far_light_view_projection, raster_wind, false);
	}

	end_profiled_pass("shadow map");
	// Pass 2: scene into three targets at internal resolution
	glBindFramebuffer(GL_FRAMEBUFFER, scene_framebuffer);
	glViewport(0, 0, internal_width, internal_height);
	glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
	glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

	glDisable(GL_DEPTH_TEST);
	glDepthMask(GL_FALSE);
	glUseProgram(sky_program);
	set_uniform(sky_program, "inverse_view_projection", glm::inverse(view_projection));
	set_uniform(sky_program, "camera_position", frame_inputs.camera_position);
	set_sky_uniforms(sky_program, world, frame_inputs.time_seconds);
	draw_fullscreen();
	glEnable(GL_DEPTH_TEST);
	glDepthMask(GL_TRUE);

	for (const SceneProgram *scene_program : { &static_scene_program, &skinned_scene_program }) {
		glUseProgram(scene_program->program_id);
		glUniformMatrix4fv(scene_program->view_projection, 1, GL_FALSE, glm::value_ptr(view_projection));
		glUniformMatrix4fv(scene_program->view_matrix, 1, GL_FALSE, glm::value_ptr(frame_inputs.view_matrix));
		glUniformMatrix4fv(scene_program->light_view_projection, 1, GL_FALSE, glm::value_ptr(light_view_projection));
		glUniformMatrix4fv(scene_program->far_light_view_projection, 1, GL_FALSE, glm::value_ptr(far_light_view_projection));
		set_uniform(scene_program->program_id, "far_cascade_enabled", far_cascade_enabled ? 1.0f : 0.0f);
		glUniform1f(scene_program->time_seconds, frame_inputs.time_seconds);
		glUniform3fv(scene_program->wind_direction, 1, glm::value_ptr(raster_wind));
		int bend_mark_count = static_cast<int>(frame_inputs.bend_marks.size());
		glUniform1i(glGetUniformLocation(scene_program->program_id, "bend_mark_count"), bend_mark_count);
		if (bend_mark_count > 0) glUniform2fv(glGetUniformLocation(scene_program->program_id, "bend_marks"), bend_mark_count, glm::value_ptr(frame_inputs.bend_marks[0]));
		glUniform2f(scene_program->snap_resolution, static_cast<float>(internal_width), static_cast<float>(internal_height));
		// Vertex snap stays off, it made distant geometry crawl while camera moved
		glUniform1f(scene_program->vertex_snap_enabled, 0.0f);
		glUniform3fv(scene_program->key_light_direction, 1, glm::value_ptr(world.key_light_direction));
		glUniform3fv(scene_program->key_light_colour, 1, glm::value_ptr(world.key_light_colour));
		glUniform3fv(scene_program->ambient_sky_colour, 1, glm::value_ptr(world.ambient_sky_colour));
		glUniform3fv(scene_program->ambient_ground_colour, 1, glm::value_ptr(world.ambient_ground_colour));
		glUniform1f(scene_program->shadow_texel_size, 1.0f / shadow_map_size);
		set_uniform(scene_program->program_id, "point_light_position", world.point_light_position);
		set_uniform(scene_program->program_id, "point_light_colour", world.point_light_colour);
		set_uniform(scene_program->program_id, "point_light_range", world.point_light_range);
		set_uniform(scene_program->program_id, "camera_position", frame_inputs.camera_position);
		set_uniform(scene_program->program_id, "water_surface_strength", 0.0f);
		set_uniform(scene_program->program_id, "prop_fade_start", world.prop_fade_start);
		set_uniform(scene_program->program_id, "prop_fade_end", world.prop_fade_end);
		set_uniform(scene_program->program_id, "character_mask_value", scene_program == &skinned_scene_program ? 1.0f : 0.0f);
		set_sky_uniforms(scene_program->program_id, world, frame_inputs.time_seconds);
		set_uniform(scene_program->program_id, "water_world_offset", frame_inputs.water_world_offset);
		int wake_count = static_cast<int>(std::min<size_t>(frame_inputs.water_wake_sources.size(), 24));
		set_uniform(scene_program->program_id, "water_wake_count", wake_count);
		if (wake_count > 0) {
			glUniform4fv(uniform_location(scene_program->program_id, "water_wake_sources"), wake_count, glm::value_ptr(frame_inputs.water_wake_sources[0]));
		}
		glUniform1i(scene_program->albedo_texture, 0);
		glUniform1i(scene_program->shadow_map, 1);
		glActiveTexture(GL_TEXTURE1);
		glBindTexture(GL_TEXTURE_2D, shadow_depth_texture);
		glUniform1i(scene_program->far_shadow_map, 2);
		glActiveTexture(GL_TEXTURE2);
		glBindTexture(GL_TEXTURE_2D, far_shadow_depth_texture);
		glActiveTexture(GL_TEXTURE0);
		if (scene_program == &static_scene_program) {
			draw_world_geometry(frame_inputs, *scene_program, false);
		} else {
			draw_character(frame_inputs, *scene_program, false);
		}
	}

	// Depth copy for passes that draw into a framebuffer holding real depth buffer, so none samples a texture it is attached to
	glBindFramebuffer(GL_READ_FRAMEBUFFER, scene_framebuffer);
	glBindFramebuffer(GL_DRAW_FRAMEBUFFER, depth_copy_framebuffer);
	glBlitFramebuffer(0, 0, internal_width, internal_height, 0, 0, internal_width, internal_height, GL_DEPTH_BUFFER_BIT, GL_NEAREST);

	end_profiled_pass("scene");
	// Pass 3: SSAO and its blur
	glDisable(GL_DEPTH_TEST);
	glDepthMask(GL_FALSE);
	glBindFramebuffer(GL_FRAMEBUFFER, occlusion_framebuffer);
	glUseProgram(ssao_program);
	bind_texture_unit(ssao_program, "view_normal_texture", 0, view_normal_texture);
	bind_texture_unit(ssao_program, "depth_texture", 1, scene_depth_texture);
	bind_texture_unit(ssao_program, "rotation_noise_texture", 2, rotation_noise_texture);
	set_uniform(ssao_program, "projection_matrix", frame_inputs.projection_matrix);
	set_uniform(ssao_program, "inverse_projection_matrix", glm::inverse(frame_inputs.projection_matrix));
	set_uniform(ssao_program, "noise_uv_scale", glm::vec2(internal_width / 4.0f, internal_height / 4.0f));
	set_uniform(ssao_program, "sample_radius", 0.6f);
	glUniform3fv(uniform_location(ssao_program, "kernel_samples"), static_cast<GLsizei>(ssao_kernel.size()), glm::value_ptr(ssao_kernel[0]));
	draw_fullscreen();
	glBindFramebuffer(GL_FRAMEBUFFER, occlusion_blur_framebuffer);
	glUseProgram(ssao_blur_program);
	bind_texture_unit(ssao_blur_program, "occlusion_texture", 0, occlusion_texture);
	draw_fullscreen();

	end_profiled_pass("ssao");
	// Pass 4: combine direct, ambient times occlusion, then fog
	glBindFramebuffer(GL_FRAMEBUFFER, combined_framebuffer);
	glUseProgram(composite_program);
	bind_texture_unit(composite_program, "direct_light_texture", 0, direct_light_texture);
	bind_texture_unit(composite_program, "ambient_light_texture", 1, ambient_light_texture);
	bind_texture_unit(composite_program, "occlusion_texture", 2, occlusion_blurred_texture);
	bind_texture_unit(composite_program, "depth_texture", 3, depth_copy_texture);
	set_uniform(composite_program, "inverse_projection_matrix", glm::inverse(frame_inputs.projection_matrix));
	set_uniform(composite_program, "fog_colour", world.fog_colour);
	set_uniform(composite_program, "fog_density", world.fog_density);
	set_uniform(composite_program, "ambient_occlusion_enabled", frame_inputs.toggles.ambient_occlusion_enabled ? 1.0f : 0.0f);
	set_uniform(composite_program, "ambient_occlusion_strength", 1.6f);
	draw_fullscreen();

	end_profiled_pass("composite");
	// Pass 4b: clear standing water over flooded floors, reads colour copy made here and depth copy made after scene pass
	if (world.standing_water_depth > 0.0f) {
		glBindFramebuffer(GL_READ_FRAMEBUFFER, combined_framebuffer);
		glBindFramebuffer(GL_DRAW_FRAMEBUFFER, pixelated_framebuffer);
		glBlitFramebuffer(0, 0, internal_width, internal_height, 0, 0, internal_width, internal_height, GL_COLOR_BUFFER_BIT, GL_NEAREST);
		glBindFramebuffer(GL_FRAMEBUFFER, combined_framebuffer);
		glUseProgram(water_surface_program);
		set_sky_uniforms(water_surface_program, world, frame_inputs.time_seconds);
		bind_texture_unit(water_surface_program, "scene_colour_texture", 0, pixelated_texture);
		bind_texture_unit(water_surface_program, "scene_depth_texture", 1, depth_copy_texture);
		set_uniform(water_surface_program, "view_projection", frame_inputs.projection_matrix * frame_inputs.view_matrix);
		set_uniform(water_surface_program, "view_matrix", frame_inputs.view_matrix);
		set_uniform(water_surface_program, "projection_matrix", frame_inputs.projection_matrix);
		set_uniform(water_surface_program, "camera_position", frame_inputs.camera_position);
		set_uniform(water_surface_program, "sheet_centre", frame_inputs.camera_position);
		set_uniform(water_surface_program, "sheet_half_size", 150.0f);
		set_uniform(water_surface_program, "water_height", frame_inputs.standing_water_level);
		set_uniform(water_surface_program, "water_absorption", world.standing_water_absorption);
		set_uniform(water_surface_program, "water_scatter_colour", world.standing_water_scatter_colour);
		set_uniform(water_surface_program, "fog_colour", world.fog_colour);
		set_uniform(water_surface_program, "fog_density", world.fog_density);
		set_uniform(water_surface_program, "time_seconds", frame_inputs.time_seconds);
		set_uniform(water_surface_program, "water_world_offset", frame_inputs.water_world_offset);
		int wake_count = static_cast<int>(std::min<size_t>(frame_inputs.water_wake_sources.size(), 24));
		set_uniform(water_surface_program, "water_wake_count", wake_count);
		if (wake_count > 0) {
			glUniform4fv(uniform_location(water_surface_program, "water_wake_sources"), wake_count, glm::value_ptr(frame_inputs.water_wake_sources[0]));
		}
		glEnable(GL_DEPTH_TEST);
		glDepthFunc(GL_LESS);
		glDepthMask(GL_FALSE);
		glBindVertexArray(water_sheet_vertex_array);
		glDrawArrays(GL_TRIANGLES, 0, 6);
		glBindVertexArray(0);
		glDepthMask(GL_TRUE);
		glDisable(GL_DEPTH_TEST);
	}

	end_profiled_pass("standing water");
	// Pass 4c: glass props, reading a fresh copy of frame so they show water and everything else behind them
	bool any_glass_in_view = false;
	for (int prop_index : frame_inputs.streamer->props_in_use()) {
		any_glass_in_view = any_glass_in_view || frame_inputs.catalogue->at(prop_index).material.glass_refractive_index > 0.0f;
	}
	if (any_glass_in_view) {
		glBindFramebuffer(GL_READ_FRAMEBUFFER, combined_framebuffer);
		glBindFramebuffer(GL_DRAW_FRAMEBUFFER, pixelated_framebuffer);
		glBlitFramebuffer(0, 0, internal_width, internal_height, 0, 0, internal_width, internal_height, GL_COLOR_BUFFER_BIT, GL_NEAREST);
		glBindFramebuffer(GL_FRAMEBUFFER, combined_framebuffer);
		glUseProgram(glass_program);
		set_sky_uniforms(glass_program, world, frame_inputs.time_seconds);
		bind_texture_unit(glass_program, "scene_colour_texture", 0, pixelated_texture);
		set_uniform(glass_program, "view_projection", view_projection);
		set_uniform(glass_program, "view_matrix", frame_inputs.view_matrix);
		set_uniform(glass_program, "camera_position", frame_inputs.camera_position);
		set_uniform(glass_program, "key_light_direction", world.key_light_direction);
		set_uniform(glass_program, "key_light_colour", world.key_light_colour);
		set_uniform(glass_program, "fog_colour", world.fog_colour);
		set_uniform(glass_program, "fog_density", world.fog_density);
		// Depth writes on, so nearest facet wins whatever order facets are drawn in
		glEnable(GL_DEPTH_TEST);
		glDepthFunc(GL_LESS);
		for (int prop_index : frame_inputs.streamer->props_in_use()) {
			CatalogueProp &catalogue_prop = frame_inputs.catalogue->at(prop_index);
			if (catalogue_prop.material.glass_refractive_index <= 0.0f) continue;
			set_uniform(glass_program, "refractive_index", catalogue_prop.material.glass_refractive_index);
			catalogue_prop.gpu_mesh.draw_instances();
		}
		glDisable(GL_DEPTH_TEST);
	}
	end_profiled_pass("glass");
	// Pass 5: ray traced frame blended over raster frame
	if (frame_inputs.traced_texture && frame_inputs.traced_blend_weight > 0.0f) {
		glEnable(GL_BLEND);
		glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
		glUseProgram(traced_blend_program);
		bind_texture_unit(traced_blend_program, "traced_texture", 0, frame_inputs.traced_texture);
		set_uniform(traced_blend_program, "blend_weight", frame_inputs.traced_blend_weight);
		draw_fullscreen();
		glDisable(GL_BLEND);
	}

	end_profiled_pass("traced blend");
	// Pass 5b: character snapped to coarse pixel grid, then copied back into combined frame
	if (frame_inputs.toggles.character_pixel_block > 1 && frame_inputs.character) {
		// Only pixels round character can change, so pass runs in her screen rectangle alone
		int block_size = frame_inputs.toggles.character_pixel_block;
		glm::mat4 character_clip = frame_inputs.projection_matrix * frame_inputs.view_matrix * frame_inputs.character_model_matrix;
		glm::vec2 minimum_pixel(1e9f), maximum_pixel(-1e9f);
		bool corner_behind_camera = false;
		for (int corner_index = 0; corner_index < 8; ++corner_index) {
			glm::vec4 corner(corner_index & 1 ? 0.6f : -0.6f, corner_index & 2 ? 1.6f : -0.05f, corner_index & 4 ? 0.6f : -0.6f, 1.0f);
			glm::vec4 clip_corner = character_clip * corner;
			if (clip_corner.w <= 0.05f) { corner_behind_camera = true; break; }
			glm::vec2 pixel = (glm::vec2(clip_corner) / clip_corner.w * 0.5f + 0.5f) * glm::vec2(internal_width, internal_height);
			minimum_pixel = glm::min(minimum_pixel, pixel);
			maximum_pixel = glm::max(maximum_pixel, pixel);
		}
		if (corner_behind_camera) {
			minimum_pixel = glm::vec2(0.0f);
			maximum_pixel = glm::vec2(internal_width, internal_height);
		}
		// Snap outward to whole blocks so every block is read and written in full
		int rectangle_left = std::max(0, (static_cast<int>(std::floor(minimum_pixel.x)) / block_size - 1) * block_size);
		int rectangle_bottom = std::max(0, (static_cast<int>(std::floor(minimum_pixel.y)) / block_size - 1) * block_size);
		int rectangle_right = std::min(internal_width, (static_cast<int>(std::ceil(maximum_pixel.x)) / block_size + 2) * block_size);
		int rectangle_top = std::min(internal_height, (static_cast<int>(std::ceil(maximum_pixel.y)) / block_size + 2) * block_size);
		if (rectangle_right > rectangle_left && rectangle_top > rectangle_bottom) {
			glBindFramebuffer(GL_FRAMEBUFFER, pixelated_framebuffer);
			glEnable(GL_SCISSOR_TEST);
			glScissor(rectangle_left, rectangle_bottom, rectangle_right - rectangle_left, rectangle_top - rectangle_bottom);
			glUseProgram(character_pixelate_program);
			bind_texture_unit(character_pixelate_program, "combined_texture", 0, combined_texture);
			bind_texture_unit(character_pixelate_program, "view_normal_texture", 1, view_normal_texture);
			set_uniform(character_pixelate_program, "block_size", block_size);
			draw_fullscreen();
			glDisable(GL_SCISSOR_TEST);
			glBindFramebuffer(GL_READ_FRAMEBUFFER, pixelated_framebuffer);
			glBindFramebuffer(GL_DRAW_FRAMEBUFFER, combined_framebuffer);
			glBlitFramebuffer(rectangle_left, rectangle_bottom, rectangle_right, rectangle_top, rectangle_left, rectangle_bottom, rectangle_right, rectangle_top, GL_COLOR_BUFFER_BIT, GL_NEAREST);
			glBindFramebuffer(GL_FRAMEBUFFER, combined_framebuffer);
		}
	}

	end_profiled_pass("character pixel edge");
	// Pass 6: trail marks multiply frame, then weather particles, both depth tested without writing
	glEnable(GL_DEPTH_TEST);
	glDepthFunc(GL_LEQUAL);
	glEnable(GL_BLEND);
	glBlendFunc(GL_DST_COLOR, GL_ZERO);
	glEnable(GL_POLYGON_OFFSET_FILL);
	glPolygonOffset(-2.0f, -2.0f);
	glUseProgram(trail_program);
	set_uniform(trail_program, "view_projection", view_projection);
	set_uniform(trail_program, "trail_style", static_cast<int>(frame_inputs.trail_style));
	trail_marks.draw_instances();
	glDisable(GL_POLYGON_OFFSET_FILL);

	if (world.particle_style != ParticleStyle::none && world.particle_count > 0) {
		glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
		glm::mat4 inverse_view = glm::inverse(frame_inputs.view_matrix);
		glUseProgram(particle_program);
		set_uniform(particle_program, "view_projection", view_projection);
		set_uniform(particle_program, "camera_position", frame_inputs.camera_position);
		set_uniform(particle_program, "camera_right", glm::vec3(inverse_view[0]));
		set_uniform(particle_program, "camera_up", glm::vec3(inverse_view[1]));
		set_uniform(particle_program, "time_seconds", frame_inputs.time_seconds);
		set_uniform(particle_program, "particle_style", static_cast<int>(world.particle_style));
		set_uniform(particle_program, "particle_colour", world.particle_colour);
		set_uniform(particle_program, "wind_direction", world.wind_direction);
		glBindVertexArray(empty_vertex_array);
		glDrawArraysInstanced(GL_TRIANGLES, 0, 6, world.particle_count);
		glBindVertexArray(0);
	}
	glDisable(GL_BLEND);
	glDepthFunc(GL_LESS);
	glDisable(GL_DEPTH_TEST);

	end_profiled_pass("trail and particles");
	// Pass 7: bloom at half resolution
	glViewport(0, 0, internal_width / 2, internal_height / 2);
	glBindFramebuffer(GL_FRAMEBUFFER, bloom_framebuffers[0]);
	glUseProgram(bloom_bright_program);
	bind_texture_unit(bloom_bright_program, "combined_texture", 0, combined_texture);
	set_uniform(bloom_bright_program, "exposure", world.exposure);
	set_uniform(bloom_bright_program, "bloom_threshold", 1.8f);
	draw_fullscreen();
	glUseProgram(bloom_blur_program);
	for (int blur_iteration = 0; blur_iteration < 3; ++blur_iteration) {
		for (int direction_index = 0; direction_index < 2; ++direction_index) {
			int source_index = direction_index;
			glBindFramebuffer(GL_FRAMEBUFFER, bloom_framebuffers[1 - source_index]);
			bind_texture_unit(bloom_blur_program, "source_texture", 0, bloom_textures[source_index]);
			set_uniform(bloom_blur_program, "blur_direction", direction_index == 0 ? glm::vec2(1.0f + blur_iteration, 0.0f) : glm::vec2(0.0f, 1.0f + blur_iteration));
			draw_fullscreen();
		}
	}

	end_profiled_pass("bloom");
	// Pass 8: tone map and PS1 output at window size
	glBindFramebuffer(GL_FRAMEBUFFER, 0);
	glViewport(0, 0, window_width, window_height);
	glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
	glClear(GL_COLOR_BUFFER_BIT);
	// Largest rectangle with internal aspect, black bars fill rest, so a resized window never stretches picture
	float internal_aspect = static_cast<float>(internal_width) / internal_height;
	int picture_width = std::min(window_width, static_cast<int>(window_height * internal_aspect + 0.5f));
	int picture_height = std::min(window_height, static_cast<int>(window_width / internal_aspect + 0.5f));
	glViewport((window_width - picture_width) / 2, (window_height - picture_height) / 2, picture_width, picture_height);
	glUseProgram(final_output_program);
	bind_texture_unit(final_output_program, "combined_texture", 0, combined_texture);
	bind_texture_unit(final_output_program, "bloom_texture", 1, bloom_textures[0]);
	bind_texture_unit(final_output_program, "occlusion_texture", 2, occlusion_blurred_texture);
	bind_texture_unit(final_output_program, "traced_texture", 3, frame_inputs.traced_texture ? frame_inputs.traced_texture : combined_texture);
	set_uniform(final_output_program, "internal_resolution", glm::vec2(internal_width, internal_height));
	set_uniform(final_output_program, "exposure", world.exposure);
	set_uniform(final_output_program, "bloom_strength", 0.4f);
	set_uniform(final_output_program, "bloom_enabled", frame_inputs.toggles.bloom_enabled ? 1.0f : 0.0f);
	set_uniform(final_output_program, "ps1_effects_enabled", frame_inputs.toggles.ps1_effects_enabled ? 1.0f : 0.0f);
	set_uniform(final_output_program, "fade_colour", frame_inputs.fade_colour);
	set_uniform(final_output_program, "fade_amount", frame_inputs.fade_amount);
	set_uniform(final_output_program, "debug_view", frame_inputs.toggles.debug_view);
	draw_fullscreen();
	end_profiled_pass("output");
	glActiveTexture(GL_TEXTURE0);
	last_light_view_projection = light_view_projection;
}

void FramePipeline::release()
{
	GLuint textures_to_delete[] = { shadow_depth_texture, far_shadow_depth_texture, direct_light_texture, ambient_light_texture, view_normal_texture, scene_depth_texture,
		occlusion_texture, occlusion_blurred_texture, combined_texture, pixelated_texture, depth_copy_texture, bloom_textures[0], bloom_textures[1], rotation_noise_texture };
	glDeleteTextures(sizeof(textures_to_delete) / sizeof(GLuint), textures_to_delete);
	GLuint framebuffers_to_delete[] = { shadow_framebuffer, far_shadow_framebuffer, scene_framebuffer, occlusion_framebuffer, occlusion_blur_framebuffer,
		combined_framebuffer, bloom_framebuffers[0], bloom_framebuffers[1], pixelated_framebuffer, depth_copy_framebuffer };
	glDeleteFramebuffers(sizeof(framebuffers_to_delete) / sizeof(GLuint), framebuffers_to_delete);
	for (GLuint program_id : { static_scene_program.program_id, skinned_scene_program.program_id, static_shadow_program.program_id, skinned_shadow_program.program_id,
		sky_program, ssao_program, ssao_blur_program, composite_program, traced_blend_program, trail_program, particle_program, glass_program, water_surface_program, character_pixelate_program,
		bloom_bright_program, bloom_blur_program, final_output_program }) {
		glDeleteProgram(program_id);
	}
	trail_marks.release();
	glDeleteVertexArrays(1, &empty_vertex_array);
}
