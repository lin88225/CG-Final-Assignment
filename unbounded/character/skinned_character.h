#ifndef SKINNED_CHARACTER_H
#define SKINNED_CHARACTER_H

#include <character/idle_fidget.h>
#include <raytrace/tracer_scene.h>
#include <render/texture_library.h>

#include <glad/gl.h>
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <memory>
#include <string>
#include <vector>

namespace tinygltf { class Model; }

// Local transform of one node as separate parts, so two clips can be blended
struct NodePose {
	glm::vec3 translation = glm::vec3(0.0f);
	glm::quat rotation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
	glm::vec3 scale = glm::vec3(1.0f);
};

enum class KeyframeInterpolation { linear, step, cubic_spline };

struct AnimationChannel {
	int target_node = -1;
	enum class TargetPath { translation, rotation, scale } target_path = TargetPath::translation;
	KeyframeInterpolation interpolation = KeyframeInterpolation::linear;
	std::vector<float> keyframe_times;
	std::vector<glm::vec4> keyframe_values;
};

struct AnimationClip {
	std::string clip_name;
	float duration_seconds = 0.0f;
	std::vector<AnimationChannel> channels;
};

struct CharacterVertex {
	glm::vec3 position;
	glm::vec3 normal;
	glm::vec2 texture_coordinate;
	glm::vec4 joint_indices;
	glm::vec4 joint_weights;
};

struct CharacterPrimitive {
	GLuint vertex_array_id = 0;
	GLuint vertex_buffer_id = 0;
	GLuint index_buffer_id = 0;
	GLsizei index_count = 0;
	glm::vec3 base_colour = glm::vec3(1.0f);
	GLuint base_colour_texture_id = 0;
	std::shared_ptr<CpuImage> base_colour_image;
	// CPU copies so ray tracer can skin same mesh
	std::vector<CharacterVertex> cpu_vertices;
	std::vector<uint32_t> cpu_indices;
};

// glTF character with linear blend skinning, completes lab 4 skeleton in a general way
class SkinnedCharacter {
public:
	bool load(const std::string &model_path, float target_height_metres);
	void release();

	// Blends idle and walk by walk_amount in [0, 1]
	void update_pose(float idle_time_seconds, float walk_time_seconds, float walk_amount);

	const std::vector<glm::mat4> &joint_matrices() const { return skinning_matrices; }
	const std::vector<CharacterPrimitive> &primitives() const { return primitive_list; }
	// Puts feet at y = 0, faces -z and scales to target height
	const glm::mat4 &normalisation_matrix() const { return model_normalisation; }

	// CPU skinning for ray tracer, one material per primitive starting at first_material_index
	void append_tracer_triangles(const glm::mat4 &model_matrix, uint32_t first_material_index, std::vector<TracerTriangle> &output_triangles) const;
	void append_tracer_materials(std::vector<TracerMaterial> &output_materials) const;

	float walk_clip_duration() const;
	// Plays a clip once over current pose, used for pushing doors open
	bool play_one_shot(const std::string &clip_name_part);
	void advance_one_shot(float delta_seconds);
	bool is_playing_one_shot() const { return one_shot_clip_index >= 0; }

	// Idle fidgets: index into build_idle_fidget_clips, skipped when rig lacks a joint it needs
	size_t idle_fidget_count() const { return fidget_clips.size(); }
	bool idle_fidget_available(size_t fidget_index) const;
	const std::string &idle_fidget_name(size_t fidget_index) const { return fidget_clips[fidget_index].fidget_name; }
	// Plays a glb clip of same name if model has one, otherwise built in version
	bool play_idle_fidget(size_t fidget_index);
	// Fades fidget out over a quarter second, used when she starts walking
	void stop_idle_fidget();
	void advance_idle_fidget(float delta_seconds);
	bool is_fidgeting() const { return active_fidget_index >= 0 || fidget_from_model_clip; }
	size_t joint_count() const { return skin_joint_nodes.size(); }

	// Foot joints found from toe joints or names, one entry per foot, empty when rig has none
	size_t foot_count() const { return foot_node_indices.size(); }
	// Height of each foot joint above floor in current pose, in metres after normalisation
	std::vector<float> current_foot_heights() const;
	// Below this height a foot counts as planted, set from lowest and highest point of foot in walk clip
	float foot_contact_height(size_t foot_index) const { return foot_contact_heights[foot_index]; }
	bool foot_is_left(size_t foot_index) const { return foot_is_left_side[foot_index]; }
	bool is_loaded() const { return !primitive_list.empty(); }

private:
	void read_nodes(const tinygltf::Model &gltf_model);
	void read_skin(const tinygltf::Model &gltf_model);
	void read_clips(const tinygltf::Model &gltf_model);
	void read_primitives(const tinygltf::Model &gltf_model);
	void choose_clips();
	void sample_clip(const AnimationClip &clip, float clip_time, std::vector<NodePose> &poses) const;
	std::vector<NodePose> build_blended_pose(float idle_time_seconds, float walk_time_seconds, float walk_amount) const;
	void compute_skinning_matrices(const std::vector<NodePose> &poses);
	void compute_normalisation(float target_height_metres);
	// Finds feet and samples walk clip to learn how low a planted foot sits
	void calibrate_foot_contact();
	void find_fidget_joints();
	void apply_idle_fidget(std::vector<NodePose> &poses) const;

	std::vector<NodePose> rest_poses;
	std::vector<std::string> node_names;
	std::vector<int> parent_of_node;
	std::vector<int> root_nodes;
	std::vector<int> skin_joint_nodes;
	std::vector<glm::mat4> inverse_bind_matrices;
	std::vector<AnimationClip> clips;
	int idle_clip_index = -1;
	int walk_clip_index = -1;
	int root_motion_node = -1;
	int one_shot_clip_index = -1;
	float one_shot_time = 0.0f;

	std::vector<CharacterPrimitive> primitive_list;
	std::vector<glm::mat4> skinning_matrices;
	std::vector<glm::mat4> global_node_transforms;
	glm::mat4 model_normalisation = glm::mat4(1.0f);
	std::vector<int> foot_node_indices;
	std::vector<float> foot_contact_heights;
	std::vector<bool> foot_is_left_side;

	std::vector<int> nodes_parent_first;
	std::vector<std::vector<int>> children_of_node;
	// Where she faces in glTF space, found from toes, gives body space for fidgets
	glm::vec3 model_forward_direction = glm::vec3(0.0f, 0.0f, 1.0f);
	std::vector<FidgetClip> fidget_clips;
	// For each fidget and each motion: node it moves, and child that shows which way an aimed bone points
	std::vector<std::vector<int>> fidget_motion_nodes;
	std::vector<std::vector<int>> fidget_motion_child_nodes;
	int active_fidget_index = -1;
	bool fidget_from_model_clip = false;
	float fidget_time = 0.0f;
	// One while playing, falls to zero when stopped early
	float fidget_strength = 0.0f;
	bool fidget_stopping = false;
};

#endif
