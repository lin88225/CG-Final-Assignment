#ifndef FRAME_PIPELINE_H
#define FRAME_PIPELINE_H

#include <render/mesh_buffer.h>
#include <render/texture_library.h>
#include <world/world_definitions.h>

#include <glad/gl.h>
#include <glm/glm.hpp>
#include <chrono>
#include <map>
#include <string>
#include <vector>

class WorldStreamer;
class SkinnedCharacter;
class DoorPortal;

struct RenderToggles {
	bool ambient_occlusion_enabled = true;
	bool bloom_enabled = true;
	int debug_view = 0;
};

// Everything one frame needs, gathered by main loop
struct FrameInputs {
	const WorldDefinition *world = nullptr;
	WorldStreamer *streamer = nullptr;
	PropCatalogue *catalogue = nullptr;
	const TextureLibrary *textures = nullptr;
	const SkinnedCharacter *character = nullptr;
	glm::mat4 character_model_matrix = glm::mat4(1.0f);
	// Plane where she is cut away while she walks into a doorway, zero means no cut
	glm::vec4 character_clip_plane = glm::vec4(0.0f);
	std::vector<const DoorPortal *> doors;
	TrailStyle trail_style = TrailStyle::footprints;
	glm::mat4 view_matrix;
	glm::mat4 projection_matrix;
	glm::vec3 camera_position;
	glm::vec3 shadow_focus;
	// Recent steps on open water as x, z, age, strength, newest first, at most 24
	std::vector<glm::vec4> water_wake_sources;
	// Absolute position of local origin on ground plane, keeps water pattern fixed to world
	glm::vec2 water_world_offset = glm::vec2(0.0f);
	// Height of standing water surface in local coordinates, set when world has standing water
	float standing_water_level = 0.0f;
	// Footsteps that flatten flowers, local x and z, empty in other worlds
	std::vector<glm::vec2> bend_marks;
	float time_seconds = 0.0f;
	GLuint traced_texture = 0;
	// Distance per traced pixel and the camera that traced it, used to warp the traced picture onto this frame while the camera moves
	GLuint traced_distance_texture = 0;
	glm::mat4 traced_view_projection = glm::mat4(1.0f);
	glm::vec3 traced_camera_position = glm::vec3(0.0f);
	glm::ivec2 traced_size = glm::ivec2(1);
	bool traced_warp_enabled = false;
	float traced_blend_weight = 0.0f;
	glm::vec3 fade_colour = glm::vec3(1.0f);
	float fade_amount = 0.0f;
	RenderToggles toggles;
};

class FramePipeline {
public:
	// Times each pass with glFinish between them, for finding which pass costs most
	bool profiling_enabled = false;
	std::map<std::string, double> pass_total_milliseconds;
	void print_pass_profile(int frame_count) const;
	// Framebuffers that failed completeness check when made, zero on a working driver
	static int incomplete_framebuffers();
	void initialise(int new_internal_width, int new_internal_height);
	void render(const FrameInputs &frame_inputs, int window_width, int window_height);
	void release();

	GpuMesh &trail_mark_mesh() { return trail_marks; }
	int internal_width = 800;
	int internal_height = 600;

private:
	void end_profiled_pass(const char *pass_name);
	std::chrono::steady_clock::time_point profile_mark_time;
	struct SceneProgram {
		GLuint program_id = 0;
		GLint far_light_view_projection, far_shadow_map;
		GLint view_projection, view_matrix, light_view_projection, time_seconds, wind_direction, snap_resolution, vertex_snap_enabled;
		GLint key_light_direction, key_light_colour, ambient_sky_colour, ambient_ground_colour, emissive_strength, shadow_texel_size;
		GLint albedo_texture, shadow_map, joint_matrices, model_matrix, base_colour;
	};

	void create_targets();
	void load_programs();
	SceneProgram load_scene_program(const char *vertex_file, const char *fragment_file);
	void draw_world_geometry(const FrameInputs &frame_inputs, const SceneProgram &scene_program, bool is_shadow_pass);
	void draw_character(const FrameInputs &frame_inputs, const SceneProgram &scene_program, bool is_shadow_pass);
	void draw_fullscreen();
	glm::mat4 compute_light_view_projection(const FrameInputs &frame_inputs, float half_extent) const;
	// Renders one shadow cascade into given framebuffer
	void render_shadow_cascade(const FrameInputs &frame_inputs, GLuint target_framebuffer, const glm::mat4 &cascade_view_projection, const glm::vec3 &raster_wind, bool include_character);

	// Render targets
	GLuint shadow_framebuffer = 0, shadow_depth_texture = 0;
	// Second, wider cascade: same texture size over a bigger area, takes over where near one ends
	GLuint far_shadow_framebuffer = 0, far_shadow_depth_texture = 0;
	int shadow_map_size = 2048;
	GLuint scene_framebuffer = 0, direct_light_texture = 0, ambient_light_texture = 0, view_normal_texture = 0, scene_depth_texture = 0;
	GLuint occlusion_framebuffer = 0, occlusion_texture = 0;
	GLuint occlusion_blur_framebuffer = 0, occlusion_blurred_texture = 0;
	GLuint combined_framebuffer = 0, combined_texture = 0;
	GLuint pixelated_framebuffer = 0, pixelated_texture = 0;
	// Copy of scene depth, read by water pass while real depth buffer is bound for testing
	GLuint depth_copy_framebuffer = 0, depth_copy_texture = 0;
	GLuint water_sheet_vertex_array = 0, water_sheet_vertex_buffer = 0;
	GLuint bloom_framebuffers[2] = { 0, 0 }, bloom_textures[2] = { 0, 0 };
	GLuint rotation_noise_texture = 0;
	GLuint empty_vertex_array = 0;
	std::vector<glm::vec3> ssao_kernel;

	// Programs
	SceneProgram static_scene_program, skinned_scene_program, static_shadow_program, skinned_shadow_program;
	GLuint sky_program = 0, ssao_program = 0, ssao_blur_program = 0, composite_program = 0, traced_blend_program = 0;
	GLuint water_surface_program = 0;
	GLuint glass_program = 0;
	GLuint trail_program = 0, particle_program = 0, bloom_bright_program = 0, bloom_blur_program = 0, final_output_program = 0;

	GpuMesh trail_marks;
	glm::mat4 last_light_view_projection = glm::mat4(1.0f);
};

#endif
