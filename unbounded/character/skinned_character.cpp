#include "skinned_character.h"

#include <tiny_gltf.h>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <cctype>
#include <cstring>
#include <iostream>
#include <limits>

namespace {

// Reads one component of any glTF type as float, normalising integer types when asked
template <typename ComponentType>
float read_component_as_float(const unsigned char *component_pointer, bool is_normalised)
{
	ComponentType component_value;
	std::memcpy(&component_value, component_pointer, sizeof(ComponentType));
	if (is_normalised) {
		return static_cast<float>(component_value) / static_cast<float>(std::numeric_limits<ComponentType>::max());
	}
	return static_cast<float>(component_value);
}

// Reads any accessor into vec4, unused components stay zero
std::vector<glm::vec4> read_accessor_as_vec4(const tinygltf::Model &gltf_model, int accessor_index)
{
	std::vector<glm::vec4> output_values;
	if (accessor_index < 0) {
		return output_values;
	}
	const tinygltf::Accessor &accessor = gltf_model.accessors[accessor_index];
	const tinygltf::BufferView &buffer_view = gltf_model.bufferViews[accessor.bufferView];
	const tinygltf::Buffer &buffer = gltf_model.buffers[buffer_view.buffer];
	int component_count = tinygltf::GetNumComponentsInType(accessor.type);
	int component_size = tinygltf::GetComponentSizeInBytes(accessor.componentType);
	int byte_stride = accessor.ByteStride(buffer_view);
	const unsigned char *data_start = buffer.data.data() + buffer_view.byteOffset + accessor.byteOffset;
	output_values.resize(accessor.count, glm::vec4(0.0f));
	for (size_t element_index = 0; element_index < accessor.count; ++element_index) {
		const unsigned char *element_pointer = data_start + element_index * byte_stride;
		for (int component_index = 0; component_index < std::min(component_count, 4); ++component_index) {
			const unsigned char *component_pointer = element_pointer + component_index * component_size;
			float component_value = 0.0f;
			switch (accessor.componentType) {
			case TINYGLTF_COMPONENT_TYPE_FLOAT: component_value = read_component_as_float<float>(component_pointer, false); break;
			case TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE: component_value = read_component_as_float<uint8_t>(component_pointer, accessor.normalized); break;
			case TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT: component_value = read_component_as_float<uint16_t>(component_pointer, accessor.normalized); break;
			case TINYGLTF_COMPONENT_TYPE_UNSIGNED_INT: component_value = read_component_as_float<uint32_t>(component_pointer, false); break;
			case TINYGLTF_COMPONENT_TYPE_BYTE: component_value = read_component_as_float<int8_t>(component_pointer, accessor.normalized); break;
			case TINYGLTF_COMPONENT_TYPE_SHORT: component_value = read_component_as_float<int16_t>(component_pointer, accessor.normalized); break;
			default: break;
			}
			output_values[element_index][component_index] = component_value;
		}
	}
	return output_values;
}

std::vector<glm::mat4> read_accessor_as_mat4(const tinygltf::Model &gltf_model, int accessor_index)
{
	std::vector<glm::mat4> output_matrices;
	const tinygltf::Accessor &accessor = gltf_model.accessors[accessor_index];
	const tinygltf::BufferView &buffer_view = gltf_model.bufferViews[accessor.bufferView];
	const tinygltf::Buffer &buffer = gltf_model.buffers[buffer_view.buffer];
	const unsigned char *data_start = buffer.data.data() + buffer_view.byteOffset + accessor.byteOffset;
	int byte_stride = accessor.ByteStride(buffer_view);
	output_matrices.resize(accessor.count);
	for (size_t matrix_index = 0; matrix_index < accessor.count; ++matrix_index) {
		float matrix_values[16];
		std::memcpy(matrix_values, data_start + matrix_index * byte_stride, sizeof(matrix_values));
		output_matrices[matrix_index] = glm::make_mat4(matrix_values);
	}
	return output_matrices;
}

std::vector<uint32_t> read_indices(const tinygltf::Model &gltf_model, int accessor_index, size_t vertex_count)
{
	std::vector<uint32_t> index_list;
	if (accessor_index < 0) {
		// Non indexed primitive, make plain index list
		index_list.resize(vertex_count);
		for (size_t vertex_index = 0; vertex_index < vertex_count; ++vertex_index) index_list[vertex_index] = static_cast<uint32_t>(vertex_index);
		return index_list;
	}
	std::vector<glm::vec4> raw_values = read_accessor_as_vec4(gltf_model, accessor_index);
	index_list.reserve(raw_values.size());
	for (const glm::vec4 &raw_value : raw_values) {
		index_list.push_back(static_cast<uint32_t>(raw_value.x));
	}
	return index_list;
}

glm::mat4 compose_node_pose(const NodePose &node_pose)
{
	glm::mat4 composed = glm::translate(glm::mat4(1.0f), node_pose.translation);
	composed *= glm::mat4_cast(node_pose.rotation);
	return glm::scale(composed, node_pose.scale);
}

std::string to_lower_case(std::string text)
{
	std::transform(text.begin(), text.end(), text.begin(), [](unsigned char character) { return static_cast<char>(std::tolower(character)); });
	return text;
}

}

bool SkinnedCharacter::load(const std::string &model_path, float target_height_metres)
{
	tinygltf::Model gltf_model;
	tinygltf::TinyGLTF gltf_loader;
	std::string error_text, warning_text;
	bool is_binary = to_lower_case(model_path).size() > 4 && to_lower_case(model_path).substr(model_path.size() - 4) == ".glb";
	bool load_succeeded = is_binary
		? gltf_loader.LoadBinaryFromFile(&gltf_model, &error_text, &warning_text, model_path)
		: gltf_loader.LoadASCIIFromFile(&gltf_model, &error_text, &warning_text, model_path);
	if (!warning_text.empty()) std::cout << "glTF warning: " << warning_text << std::endl;
	if (!error_text.empty()) std::cout << "glTF error: " << error_text << std::endl;
	if (!load_succeeded) {
		std::cout << "Failed to load character " << model_path << std::endl;
		return false;
	}
	read_nodes(gltf_model);
	read_skin(gltf_model);
	read_clips(gltf_model);
	read_primitives(gltf_model);
	choose_clips();
	compute_normalisation(target_height_metres);
	calibrate_foot_contact();
	find_fidget_joints();
	update_pose(0.0f, 0.0f, 0.0f);
	std::cout << "Loaded character " << model_path << " with " << skin_joint_nodes.size() << " joints and " << clips.size() << " clips" << std::endl;
	return true;
}

void SkinnedCharacter::read_nodes(const tinygltf::Model &gltf_model)
{
	size_t node_count = gltf_model.nodes.size();
	rest_poses.assign(node_count, NodePose());
	parent_of_node.assign(node_count, -1);
	node_names.assign(node_count, std::string());
	for (size_t node_index = 0; node_index < node_count; ++node_index) {
		const tinygltf::Node &gltf_node = gltf_model.nodes[node_index];
		node_names[node_index] = to_lower_case(gltf_node.name);
		NodePose &rest_pose = rest_poses[node_index];
		if (gltf_node.matrix.size() == 16) {
			// Matrix nodes split into parts so they can still blend
			glm::mat4 node_matrix = glm::make_mat4(gltf_node.matrix.data());
			rest_pose.translation = glm::vec3(node_matrix[3]);
			rest_pose.scale = glm::vec3(glm::length(glm::vec3(node_matrix[0])), glm::length(glm::vec3(node_matrix[1])), glm::length(glm::vec3(node_matrix[2])));
			glm::mat3 rotation_part(glm::vec3(node_matrix[0]) / rest_pose.scale.x, glm::vec3(node_matrix[1]) / rest_pose.scale.y, glm::vec3(node_matrix[2]) / rest_pose.scale.z);
			rest_pose.rotation = glm::quat_cast(rotation_part);
		} else {
			if (gltf_node.translation.size() == 3) rest_pose.translation = glm::vec3(gltf_node.translation[0], gltf_node.translation[1], gltf_node.translation[2]);
			// glTF stores quaternion as x y z w, glm constructor takes w first
			if (gltf_node.rotation.size() == 4) rest_pose.rotation = glm::quat(static_cast<float>(gltf_node.rotation[3]), static_cast<float>(gltf_node.rotation[0]), static_cast<float>(gltf_node.rotation[1]), static_cast<float>(gltf_node.rotation[2]));
			if (gltf_node.scale.size() == 3) rest_pose.scale = glm::vec3(gltf_node.scale[0], gltf_node.scale[1], gltf_node.scale[2]);
		}
		for (int child_index : gltf_node.children) {
			parent_of_node[child_index] = static_cast<int>(node_index);
		}
	}
	root_nodes.clear();
	for (size_t node_index = 0; node_index < node_count; ++node_index) {
		if (parent_of_node[node_index] < 0) root_nodes.push_back(static_cast<int>(node_index));
	}
	global_node_transforms.assign(node_count, glm::mat4(1.0f));
}

void SkinnedCharacter::read_skin(const tinygltf::Model &gltf_model)
{
	skin_joint_nodes.clear();
	inverse_bind_matrices.clear();
	if (gltf_model.skins.empty()) {
		return;
	}
	const tinygltf::Skin &gltf_skin = gltf_model.skins[0];
	skin_joint_nodes = gltf_skin.joints;
	if (gltf_skin.inverseBindMatrices >= 0) {
		inverse_bind_matrices = read_accessor_as_mat4(gltf_model, gltf_skin.inverseBindMatrices);
	} else {
		inverse_bind_matrices.assign(skin_joint_nodes.size(), glm::mat4(1.0f));
	}
	// Topmost joint carries root motion, which is removed so character walks in place
	root_motion_node = -1;
	for (int joint_node : skin_joint_nodes) {
		int parent_node = parent_of_node[joint_node];
		bool parent_is_joint = std::find(skin_joint_nodes.begin(), skin_joint_nodes.end(), parent_node) != skin_joint_nodes.end();
		if (!parent_is_joint) {
			root_motion_node = joint_node;
			break;
		}
	}
	skinning_matrices.assign(skin_joint_nodes.size(), glm::mat4(1.0f));
}

void SkinnedCharacter::read_clips(const tinygltf::Model &gltf_model)
{
	clips.clear();
	for (const tinygltf::Animation &gltf_animation : gltf_model.animations) {
		AnimationClip new_clip;
		new_clip.clip_name = gltf_animation.name;
		for (const tinygltf::AnimationChannel &gltf_channel : gltf_animation.channels) {
			const tinygltf::AnimationSampler &gltf_sampler = gltf_animation.samplers[gltf_channel.sampler];
			AnimationChannel new_channel;
			new_channel.target_node = gltf_channel.target_node;
			if (gltf_channel.target_path == "translation") new_channel.target_path = AnimationChannel::TargetPath::translation;
			else if (gltf_channel.target_path == "rotation") new_channel.target_path = AnimationChannel::TargetPath::rotation;
			else if (gltf_channel.target_path == "scale") new_channel.target_path = AnimationChannel::TargetPath::scale;
			else continue;
			if (gltf_sampler.interpolation == "STEP") new_channel.interpolation = KeyframeInterpolation::step;
			else if (gltf_sampler.interpolation == "CUBICSPLINE") new_channel.interpolation = KeyframeInterpolation::cubic_spline;
			std::vector<glm::vec4> time_values = read_accessor_as_vec4(gltf_model, gltf_sampler.input);
			for (const glm::vec4 &time_value : time_values) new_channel.keyframe_times.push_back(time_value.x);
			new_channel.keyframe_values = read_accessor_as_vec4(gltf_model, gltf_sampler.output);
			if (!new_channel.keyframe_times.empty()) {
				new_clip.duration_seconds = std::max(new_clip.duration_seconds, new_channel.keyframe_times.back());
			}
			new_clip.channels.push_back(std::move(new_channel));
		}
		clips.push_back(std::move(new_clip));
	}
}

void SkinnedCharacter::read_primitives(const tinygltf::Model &gltf_model)
{
	for (const tinygltf::Mesh &gltf_mesh : gltf_model.meshes) {
		for (const tinygltf::Primitive &gltf_primitive : gltf_mesh.primitives) {
			if (gltf_primitive.mode != -1 && gltf_primitive.mode != TINYGLTF_MODE_TRIANGLES) {
				continue;
			}
			auto attribute_index = [&](const char *attribute_name) {
				auto found_attribute = gltf_primitive.attributes.find(attribute_name);
				return found_attribute == gltf_primitive.attributes.end() ? -1 : found_attribute->second;
			};
			std::vector<glm::vec4> positions = read_accessor_as_vec4(gltf_model, attribute_index("POSITION"));
			std::vector<glm::vec4> normals = read_accessor_as_vec4(gltf_model, attribute_index("NORMAL"));
			std::vector<glm::vec4> texture_coordinates = read_accessor_as_vec4(gltf_model, attribute_index("TEXCOORD_0"));
			std::vector<glm::vec4> joint_indices = read_accessor_as_vec4(gltf_model, attribute_index("JOINTS_0"));
			std::vector<glm::vec4> joint_weights = read_accessor_as_vec4(gltf_model, attribute_index("WEIGHTS_0"));

			CharacterPrimitive new_primitive;
			new_primitive.cpu_vertices.resize(positions.size());
			for (size_t vertex_index = 0; vertex_index < positions.size(); ++vertex_index) {
				CharacterVertex &character_vertex = new_primitive.cpu_vertices[vertex_index];
				character_vertex.position = glm::vec3(positions[vertex_index]);
				character_vertex.normal = vertex_index < normals.size() ? glm::vec3(normals[vertex_index]) : glm::vec3(0.0f, 1.0f, 0.0f);
				character_vertex.texture_coordinate = vertex_index < texture_coordinates.size() ? glm::vec2(texture_coordinates[vertex_index]) : glm::vec2(0.0f);
				character_vertex.joint_indices = vertex_index < joint_indices.size() ? joint_indices[vertex_index] : glm::vec4(0.0f);
				glm::vec4 weights = vertex_index < joint_weights.size() ? joint_weights[vertex_index] : glm::vec4(1.0f, 0.0f, 0.0f, 0.0f);
				// Exporters sometimes leave weights a little off one, so renormalise
				float weight_sum = weights.x + weights.y + weights.z + weights.w;
				character_vertex.joint_weights = weight_sum > 1e-6f ? weights / weight_sum : glm::vec4(1.0f, 0.0f, 0.0f, 0.0f);
			}
			new_primitive.cpu_indices = read_indices(gltf_model, gltf_primitive.indices, positions.size());

			if (gltf_primitive.material >= 0) {
				const tinygltf::Material &gltf_material = gltf_model.materials[gltf_primitive.material];
				const std::vector<double> &colour_factor = gltf_material.pbrMetallicRoughness.baseColorFactor;
				if (colour_factor.size() >= 3) new_primitive.base_colour = glm::vec3(colour_factor[0], colour_factor[1], colour_factor[2]);
				int texture_index = gltf_material.pbrMetallicRoughness.baseColorTexture.index;
				if (texture_index >= 0 && gltf_model.textures[texture_index].source >= 0) {
					const tinygltf::Image &gltf_image = gltf_model.images[gltf_model.textures[texture_index].source];
					if (!gltf_image.image.empty() && gltf_image.component == 4 && gltf_image.bits == 8) {
						auto texture_image = std::make_shared<CpuImage>();
						texture_image->width = gltf_image.width;
						texture_image->height = gltf_image.height;
						texture_image->rgba_pixels = gltf_image.image;
						texture_image->build_linear_table();
						new_primitive.base_colour_image = texture_image;
						new_primitive.base_colour_texture_id = upload_image_to_gl(*texture_image);
					}
				}
			}

			glGenVertexArrays(1, &new_primitive.vertex_array_id);
			glBindVertexArray(new_primitive.vertex_array_id);
			glGenBuffers(1, &new_primitive.vertex_buffer_id);
			glBindBuffer(GL_ARRAY_BUFFER, new_primitive.vertex_buffer_id);
			glBufferData(GL_ARRAY_BUFFER, new_primitive.cpu_vertices.size() * sizeof(CharacterVertex), new_primitive.cpu_vertices.data(), GL_STATIC_DRAW);
			// Locations match scene_skinned.vert
			glEnableVertexAttribArray(0);
			glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(CharacterVertex), reinterpret_cast<void *>(offsetof(CharacterVertex, position)));
			glEnableVertexAttribArray(1);
			glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(CharacterVertex), reinterpret_cast<void *>(offsetof(CharacterVertex, normal)));
			glEnableVertexAttribArray(2);
			glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(CharacterVertex), reinterpret_cast<void *>(offsetof(CharacterVertex, texture_coordinate)));
			glEnableVertexAttribArray(3);
			glVertexAttribPointer(3, 4, GL_FLOAT, GL_FALSE, sizeof(CharacterVertex), reinterpret_cast<void *>(offsetof(CharacterVertex, joint_indices)));
			glEnableVertexAttribArray(4);
			glVertexAttribPointer(4, 4, GL_FLOAT, GL_FALSE, sizeof(CharacterVertex), reinterpret_cast<void *>(offsetof(CharacterVertex, joint_weights)));
			glGenBuffers(1, &new_primitive.index_buffer_id);
			glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, new_primitive.index_buffer_id);
			glBufferData(GL_ELEMENT_ARRAY_BUFFER, new_primitive.cpu_indices.size() * sizeof(uint32_t), new_primitive.cpu_indices.data(), GL_STATIC_DRAW);
			new_primitive.index_count = static_cast<GLsizei>(new_primitive.cpu_indices.size());
			glBindVertexArray(0);

			primitive_list.push_back(std::move(new_primitive));
		}
	}
}

void SkinnedCharacter::choose_clips()
{
	idle_clip_index = walk_clip_index = -1;
	for (size_t clip_index = 0; clip_index < clips.size(); ++clip_index) {
		std::string lower_name = to_lower_case(clips[clip_index].clip_name);
		if (walk_clip_index < 0 && (lower_name.find("walk") != std::string::npos || lower_name.find("jog") != std::string::npos || lower_name.find("run") != std::string::npos)) {
			walk_clip_index = static_cast<int>(clip_index);
		} else if (idle_clip_index < 0 && lower_name.find("idle") != std::string::npos) {
			idle_clip_index = static_cast<int>(clip_index);
		}
	}
	// Fall back to longest clip for walking when names say nothing
	if (walk_clip_index < 0 && !clips.empty()) {
		walk_clip_index = static_cast<int>(std::max_element(clips.begin(), clips.end(), [](const AnimationClip &first_clip, const AnimationClip &second_clip) {
			return first_clip.duration_seconds < second_clip.duration_seconds;
		}) - clips.begin());
	}
	std::cout << "Walk clip: " << (walk_clip_index >= 0 ? clips[walk_clip_index].clip_name : "none")
		<< ", idle clip: " << (idle_clip_index >= 0 ? clips[idle_clip_index].clip_name : "rest pose") << std::endl;
}

bool SkinnedCharacter::play_one_shot(const std::string &clip_name_part)
{
	for (size_t clip_index = 0; clip_index < clips.size(); ++clip_index) {
		if (to_lower_case(clips[clip_index].clip_name).find(clip_name_part) != std::string::npos) {
			one_shot_clip_index = static_cast<int>(clip_index);
			one_shot_time = 0.0f;
			return true;
		}
	}
	return false;
}

void SkinnedCharacter::advance_one_shot(float delta_seconds)
{
	if (one_shot_clip_index < 0) return;
	one_shot_time += delta_seconds;
	if (one_shot_time >= clips[one_shot_clip_index].duration_seconds) {
		one_shot_clip_index = -1;
	}
}

float SkinnedCharacter::walk_clip_duration() const
{
	return walk_clip_index >= 0 ? clips[walk_clip_index].duration_seconds : 1.0f;
}

void SkinnedCharacter::sample_clip(const AnimationClip &clip, float clip_time, std::vector<NodePose> &poses) const
{
	if (clip.duration_seconds > 0.0f) {
		clip_time = std::fmod(clip_time, clip.duration_seconds);
		if (clip_time < 0.0f) clip_time += clip.duration_seconds;
	}
	for (const AnimationChannel &channel : clip.channels) {
		const std::vector<float> &times = channel.keyframe_times;
		if (times.empty() || channel.target_node < 0) continue;
		// Binary search for keyframe pair around clip_time
		size_t upper_index = std::upper_bound(times.begin(), times.end(), clip_time) - times.begin();
		size_t keyframe_index = upper_index == 0 ? 0 : std::min(upper_index - 1, times.size() - 1);
		size_t next_index = std::min(keyframe_index + 1, times.size() - 1);
		float span = times[next_index] - times[keyframe_index];
		float blend_factor = span > 1e-6f ? std::clamp((clip_time - times[keyframe_index]) / span, 0.0f, 1.0f) : 0.0f;
		if (channel.interpolation == KeyframeInterpolation::step) blend_factor = 0.0f;
		// Cubic spline stores in tangent, value, out tangent, value is middle one
		auto value_at = [&](size_t keyframe) {
			return channel.interpolation == KeyframeInterpolation::cubic_spline ? channel.keyframe_values[keyframe * 3 + 1] : channel.keyframe_values[keyframe];
		};
		glm::vec4 value_before = value_at(keyframe_index);
		glm::vec4 value_after = value_at(next_index);
		NodePose &node_pose = poses[channel.target_node];
		switch (channel.target_path) {
		case AnimationChannel::TargetPath::translation:
			node_pose.translation = glm::mix(glm::vec3(value_before), glm::vec3(value_after), blend_factor);
			break;
		case AnimationChannel::TargetPath::rotation: {
			glm::quat rotation_before(value_before.w, value_before.x, value_before.y, value_before.z);
			glm::quat rotation_after(value_after.w, value_after.x, value_after.y, value_after.z);
			node_pose.rotation = glm::normalize(glm::slerp(rotation_before, rotation_after, blend_factor));
			break;
		}
		case AnimationChannel::TargetPath::scale:
			node_pose.scale = glm::mix(glm::vec3(value_before), glm::vec3(value_after), blend_factor);
			break;
		}
	}
}

std::vector<NodePose> SkinnedCharacter::build_blended_pose(float idle_time_seconds, float walk_time_seconds, float walk_amount) const
{
	std::vector<NodePose> idle_poses = rest_poses;
	if (idle_clip_index >= 0) {
		sample_clip(clips[idle_clip_index], idle_time_seconds, idle_poses);
	} else if (walk_clip_index >= 0) {
		// No idle clip, so stand still on first frame of walk instead of bind pose
		sample_clip(clips[walk_clip_index], 0.0f, idle_poses);
	}
	std::vector<NodePose> blended_poses = idle_poses;
	if (walk_clip_index >= 0 && walk_amount > 0.0f) {
		std::vector<NodePose> walk_poses = rest_poses;
		sample_clip(clips[walk_clip_index], walk_time_seconds, walk_poses);
		for (size_t node_index = 0; node_index < blended_poses.size(); ++node_index) {
			blended_poses[node_index].translation = glm::mix(idle_poses[node_index].translation, walk_poses[node_index].translation, walk_amount);
			blended_poses[node_index].rotation = glm::normalize(glm::slerp(idle_poses[node_index].rotation, walk_poses[node_index].rotation, walk_amount));
			blended_poses[node_index].scale = glm::mix(idle_poses[node_index].scale, walk_poses[node_index].scale, walk_amount);
		}
	}
	// One shot clip eases in and out over a fifth of a second at each end
	if (one_shot_clip_index >= 0) {
		const AnimationClip &one_shot_clip = clips[one_shot_clip_index];
		float ease_seconds = 0.2f;
		float one_shot_weight = std::min(1.0f, std::min(one_shot_time, one_shot_clip.duration_seconds - one_shot_time) / ease_seconds);
		one_shot_weight = std::clamp(one_shot_weight, 0.0f, 1.0f);
		std::vector<NodePose> one_shot_poses = rest_poses;
		sample_clip(one_shot_clip, std::min(one_shot_time, one_shot_clip.duration_seconds - 1e-4f), one_shot_poses);
		for (size_t node_index = 0; node_index < blended_poses.size(); ++node_index) {
			blended_poses[node_index].translation = glm::mix(blended_poses[node_index].translation, one_shot_poses[node_index].translation, one_shot_weight);
			blended_poses[node_index].rotation = glm::normalize(glm::slerp(blended_poses[node_index].rotation, one_shot_poses[node_index].rotation, one_shot_weight));
			blended_poses[node_index].scale = glm::mix(blended_poses[node_index].scale, one_shot_poses[node_index].scale, one_shot_weight);
		}
	}
	apply_idle_fidget(blended_poses);
	if (root_motion_node >= 0) {
		NodePose &root_pose = blended_poses[root_motion_node];
		const NodePose &root_rest = rest_poses[root_motion_node];
		// Keep vertical bob of root but drop forward and sideways travel
		root_pose.translation.x = root_rest.translation.x;
		root_pose.translation.z = root_rest.translation.z;
		// Drop turning too, so clip that jogs in circles still faces where player steers
		auto heading_of = [](const glm::quat &rotation) {
			glm::vec3 facing = rotation * glm::vec3(0.0f, 0.0f, 1.0f);
			return std::atan2(facing.x, facing.z);
		};
		float heading_correction = heading_of(root_rest.rotation) - heading_of(root_pose.rotation);
		root_pose.rotation = glm::normalize(glm::angleAxis(heading_correction, glm::vec3(0.0f, 1.0f, 0.0f)) * root_pose.rotation);
	}
	return blended_poses;
}

void SkinnedCharacter::update_pose(float idle_time_seconds, float walk_time_seconds, float walk_amount)
{
	if (rest_poses.empty()) {
		return;
	}
	compute_skinning_matrices(build_blended_pose(idle_time_seconds, walk_time_seconds, walk_amount));
}

void SkinnedCharacter::compute_skinning_matrices(const std::vector<NodePose> &poses)
{
	// Parents before children, walk down from each root
	std::vector<int> pending_nodes(root_nodes.rbegin(), root_nodes.rend());
	std::vector<std::vector<int>> children_of_node(poses.size());
	for (size_t node_index = 0; node_index < poses.size(); ++node_index) {
		if (parent_of_node[node_index] >= 0) children_of_node[parent_of_node[node_index]].push_back(static_cast<int>(node_index));
	}
	while (!pending_nodes.empty()) {
		int node_index = pending_nodes.back();
		pending_nodes.pop_back();
		glm::mat4 local_transform = compose_node_pose(poses[node_index]);
		int parent_index = parent_of_node[node_index];
		global_node_transforms[node_index] = parent_index >= 0 ? global_node_transforms[parent_index] * local_transform : local_transform;
		for (int child_index : children_of_node[node_index]) pending_nodes.push_back(child_index);
	}
	for (size_t joint_index = 0; joint_index < skin_joint_nodes.size(); ++joint_index) {
		skinning_matrices[joint_index] = global_node_transforms[skin_joint_nodes[joint_index]] * inverse_bind_matrices[joint_index];
	}
}

void SkinnedCharacter::compute_normalisation(float target_height_metres)
{
	// Measure in standing pose, bind pose of some rigs puts hips at a different height
	compute_skinning_matrices(build_blended_pose(0.0f, 0.0f, 0.0f));
	glm::vec3 minimum_corner(std::numeric_limits<float>::max());
	glm::vec3 maximum_corner(-std::numeric_limits<float>::max());
	for (const CharacterPrimitive &primitive : primitive_list) {
		for (const CharacterVertex &character_vertex : primitive.cpu_vertices) {
			glm::mat4 vertex_skin(0.0f);
			for (int influence_index = 0; influence_index < 4; ++influence_index) {
				int joint_index = static_cast<int>(character_vertex.joint_indices[influence_index]);
				if (joint_index < static_cast<int>(skinning_matrices.size())) vertex_skin += skinning_matrices[joint_index] * character_vertex.joint_weights[influence_index];
			}
			if (skinning_matrices.empty()) vertex_skin = glm::mat4(1.0f);
			glm::vec3 skinned_position = glm::vec3(vertex_skin * glm::vec4(character_vertex.position, 1.0f));
			minimum_corner = glm::min(minimum_corner, skinned_position);
			maximum_corner = glm::max(maximum_corner, skinned_position);
		}
	}
	float model_height = std::max(maximum_corner.y - minimum_corner.y, 1e-4f);
	float scale_factor = target_height_metres / model_height;
	glm::vec3 foot_centre((minimum_corner.x + maximum_corner.x) * 0.5f, minimum_corner.y, (minimum_corner.z + maximum_corner.z) * 0.5f);

	// Toes point where character faces, so foot to toe joint gives model forward whatever rig root does
	glm::vec3 model_forward(0.0f, 0.0f, 1.0f);
	glm::vec3 toe_direction_sum(0.0f);
	for (size_t node_index = 0; node_index < node_names.size(); ++node_index) {
		bool is_toe = node_names[node_index].find("toe") != std::string::npos;
		int parent_index = parent_of_node[node_index];
		if (is_toe && parent_index >= 0) {
			glm::vec3 toe_position = glm::vec3(global_node_transforms[node_index][3]);
			glm::vec3 foot_position = glm::vec3(global_node_transforms[parent_index][3]);
			toe_direction_sum += toe_position - foot_position;
		}
	}
	toe_direction_sum.y = 0.0f;
	if (glm::length(toe_direction_sum) > 1e-6f) {
		model_forward = glm::normalize(toe_direction_sum);
	}
	model_forward_direction = model_forward;
	// Turn model forward onto -z, which is forward for player here
	float forward_heading = std::atan2(model_forward.x, model_forward.z);
	float turn_to_negative_z = 3.14159265f - forward_heading;
	std::cout << "Character faces heading " << forward_heading << " radians in model space" << std::endl;
	model_normalisation = glm::rotate(glm::mat4(1.0f), turn_to_negative_z, glm::vec3(0.0f, 1.0f, 0.0f));
	model_normalisation = glm::scale(model_normalisation, glm::vec3(scale_factor));
	model_normalisation = glm::translate(model_normalisation, -foot_centre);
	std::cout << "Character bind height " << model_height << " scaled by " << scale_factor << std::endl;
}

std::vector<float> SkinnedCharacter::current_foot_heights() const
{
	std::vector<float> foot_heights;
	for (int foot_node : foot_node_indices) {
		foot_heights.push_back((model_normalisation * global_node_transforms[foot_node][3]).y);
	}
	return foot_heights;
}

void SkinnedCharacter::calibrate_foot_contact()
{
	foot_node_indices.clear();
	foot_contact_heights.clear();
	foot_is_left_side.clear();
	// A foot is parent of a toe joint, or failing that any joint named foot
	for (size_t node_index = 0; node_index < node_names.size(); ++node_index) {
		int parent_index = parent_of_node[node_index];
		if (node_names[node_index].find("toe") != std::string::npos && parent_index >= 0
			&& std::find(foot_node_indices.begin(), foot_node_indices.end(), parent_index) == foot_node_indices.end()) {
			foot_node_indices.push_back(parent_index);
		}
	}
	if (foot_node_indices.empty()) {
		for (size_t node_index = 0; node_index < node_names.size(); ++node_index) {
			if (node_names[node_index].find("foot") != std::string::npos) foot_node_indices.push_back(static_cast<int>(node_index));
		}
	}
	if (foot_node_indices.empty() || walk_clip_index < 0) {
		foot_node_indices.clear();
		return;
	}
	// Sample one walk cycle: a foot is planted in lowest tenth of its swing, so sound lands as foot touches down
	std::vector<float> lowest_heights(foot_node_indices.size(), 1e9f), highest_heights(foot_node_indices.size(), -1e9f);
	float clip_duration = std::max(walk_clip_duration(), 0.1f);
	const int sample_count = 64;
	for (int sample_index = 0; sample_index < sample_count; ++sample_index) {
		update_pose(0.0f, clip_duration * sample_index / sample_count, 1.0f);
		std::vector<float> foot_heights = current_foot_heights();
		for (size_t foot_index = 0; foot_index < foot_heights.size(); ++foot_index) {
			lowest_heights[foot_index] = std::min(lowest_heights[foot_index], foot_heights[foot_index]);
			highest_heights[foot_index] = std::max(highest_heights[foot_index], foot_heights[foot_index]);
		}
	}
	for (size_t foot_index = 0; foot_index < foot_node_indices.size(); ++foot_index) {
		foot_contact_heights.push_back(lowest_heights[foot_index] + 0.1f * (highest_heights[foot_index] - lowest_heights[foot_index]));
		// Rig names mark sides as left, .l or _l
		const std::string &foot_name = node_names[foot_node_indices[foot_index]];
		bool named_left = foot_name.find("left") != std::string::npos || foot_name.find(".l") != std::string::npos || foot_name.find("_l") != std::string::npos;
		foot_is_left_side.push_back(named_left);
	}
	update_pose(0.0f, 0.0f, 0.0f);
	std::cout << "Footsteps follow " << foot_node_indices.size() << " foot joints" << std::endl;
}

void SkinnedCharacter::append_tracer_materials(std::vector<TracerMaterial> &output_materials) const
{
	for (const CharacterPrimitive &primitive : primitive_list) {
		TracerMaterial primitive_material;
		primitive_material.albedo_image = primitive.base_colour_image;
		output_materials.push_back(primitive_material);
	}
}

void SkinnedCharacter::append_tracer_triangles(const glm::mat4 &model_matrix, uint32_t first_material_index, std::vector<TracerTriangle> &output_triangles) const
{
	glm::mat4 full_transform = model_matrix * model_normalisation;
	for (size_t primitive_index = 0; primitive_index < primitive_list.size(); ++primitive_index) {
		const CharacterPrimitive &primitive = primitive_list[primitive_index];
		std::vector<glm::vec3> skinned_positions(primitive.cpu_vertices.size());
		for (size_t vertex_index = 0; vertex_index < primitive.cpu_vertices.size(); ++vertex_index) {
			const CharacterVertex &character_vertex = primitive.cpu_vertices[vertex_index];
			glm::mat4 vertex_skin(0.0f);
			for (int influence_index = 0; influence_index < 4; ++influence_index) {
				int joint_index = static_cast<int>(character_vertex.joint_indices[influence_index]);
				if (joint_index < static_cast<int>(skinning_matrices.size())) vertex_skin += skinning_matrices[joint_index] * character_vertex.joint_weights[influence_index];
			}
			if (skinning_matrices.empty()) vertex_skin = glm::mat4(1.0f);
			skinned_positions[vertex_index] = glm::vec3(full_transform * vertex_skin * glm::vec4(character_vertex.position, 1.0f));
		}
		for (size_t index_offset = 0; index_offset + 2 < primitive.cpu_indices.size(); index_offset += 3) {
			uint32_t index_a = primitive.cpu_indices[index_offset];
			uint32_t index_b = primitive.cpu_indices[index_offset + 1];
			uint32_t index_c = primitive.cpu_indices[index_offset + 2];
			output_triangles.push_back(make_tracer_triangle(skinned_positions[index_a], skinned_positions[index_b], skinned_positions[index_c],
				primitive.cpu_vertices[index_a].texture_coordinate, primitive.cpu_vertices[index_b].texture_coordinate, primitive.cpu_vertices[index_c].texture_coordinate,
				primitive.base_colour, first_material_index + static_cast<uint32_t>(primitive_index)));
		}
	}
}

void SkinnedCharacter::release()
{
	for (CharacterPrimitive &primitive : primitive_list) {
		glDeleteVertexArrays(1, &primitive.vertex_array_id);
		glDeleteBuffers(1, &primitive.vertex_buffer_id);
		glDeleteBuffers(1, &primitive.index_buffer_id);
		if (primitive.base_colour_texture_id) glDeleteTextures(1, &primitive.base_colour_texture_id);
	}
	primitive_list.clear();
}

void SkinnedCharacter::find_fidget_joints()
{
	children_of_node.assign(node_names.size(), {});
	for (size_t node_index = 0; node_index < node_names.size(); ++node_index) {
		if (parent_of_node[node_index] >= 0) children_of_node[parent_of_node[node_index]].push_back(static_cast<int>(node_index));
	}
	nodes_parent_first.clear();
	std::vector<int> pending_nodes(root_nodes.rbegin(), root_nodes.rend());
	while (!pending_nodes.empty()) {
		int node_index = pending_nodes.back();
		pending_nodes.pop_back();
		nodes_parent_first.push_back(node_index);
		for (int child_index : children_of_node[node_index]) pending_nodes.push_back(child_index);
	}

	auto find_node = [&](const std::string &wanted_joint_name) {
		for (size_t node_index = 0; node_index < node_names.size(); ++node_index) {
			if (node_names[node_index] == wanted_joint_name) return static_cast<int>(node_index);
		}
		for (size_t node_index = 0; node_index < node_names.size(); ++node_index) {
			if (joint_name_matches(wanted_joint_name, node_names[node_index])) return static_cast<int>(node_index);
		}
		return -1;
	};
	fidget_clips = build_idle_fidget_clips();
	fidget_motion_nodes.assign(fidget_clips.size(), {});
	fidget_motion_child_nodes.assign(fidget_clips.size(), {});
	for (size_t fidget_index = 0; fidget_index < fidget_clips.size(); ++fidget_index) {
		for (const FidgetJointMotion &motion : fidget_clips[fidget_index].motions) {
			int node_index = find_node(motion.joint_name);
			int child_index = -1;
			if (node_index >= 0) {
				// Longest child bone shows where this bone points, thumb loses to fingers
				float longest_offset = 0.0f;
				for (int candidate_child : children_of_node[node_index]) {
					float offset_length = glm::length(rest_poses[candidate_child].translation);
					if (offset_length > longest_offset) {
						longest_offset = offset_length;
						child_index = candidate_child;
					}
				}
			}
			fidget_motion_nodes[fidget_index].push_back(node_index);
			fidget_motion_child_nodes[fidget_index].push_back(child_index);
		}
		std::cout << "Idle fidget " << fidget_clips[fidget_index].fidget_name << (idle_fidget_available(fidget_index) ? " ready" : " skipped, rig lacks a joint") << std::endl;
	}
}

bool SkinnedCharacter::idle_fidget_available(size_t fidget_index) const
{
	if (fidget_index >= fidget_clips.size()) return false;
	for (size_t motion_index = 0; motion_index < fidget_clips[fidget_index].motions.size(); ++motion_index) {
		if (fidget_motion_nodes[fidget_index][motion_index] < 0) return false;
		bool needs_child = fidget_clips[fidget_index].motions[motion_index].motion_kind == FidgetMotionKind::aim;
		if (needs_child && fidget_motion_child_nodes[fidget_index][motion_index] < 0) return false;
	}
	return true;
}

bool SkinnedCharacter::play_idle_fidget(size_t fidget_index)
{
	if (fidget_index >= fidget_clips.size() || is_playing_one_shot()) return false;
	// Clip made in Blender wins over built in one
	if (play_one_shot(fidget_clips[fidget_index].fidget_name)) {
		fidget_from_model_clip = true;
		return true;
	}
	if (!idle_fidget_available(fidget_index)) return false;
	active_fidget_index = static_cast<int>(fidget_index);
	fidget_time = 0.0f;
	fidget_strength = 1.0f;
	fidget_stopping = false;
	return true;
}

void SkinnedCharacter::stop_idle_fidget()
{
	if (fidget_from_model_clip) {
		// Model clip blends out through its own one shot ease
		one_shot_clip_index = -1;
		fidget_from_model_clip = false;
	}
	if (active_fidget_index >= 0) fidget_stopping = true;
}

void SkinnedCharacter::advance_idle_fidget(float delta_seconds)
{
	if (fidget_from_model_clip && one_shot_clip_index < 0) fidget_from_model_clip = false;
	if (active_fidget_index < 0) return;
	fidget_time += delta_seconds;
	if (fidget_stopping) fidget_strength = std::max(0.0f, fidget_strength - delta_seconds * 4.0f);
	if (fidget_time >= fidget_clips[active_fidget_index].duration_seconds || fidget_strength <= 0.0f) {
		active_fidget_index = -1;
		fidget_stopping = false;
	}
}

void SkinnedCharacter::apply_idle_fidget(std::vector<NodePose> &poses) const
{
	if (active_fidget_index < 0 || fidget_strength <= 0.0f) return;
	const FidgetClip &fidget_clip = fidget_clips[active_fidget_index];
	const std::vector<int> &motion_nodes = fidget_motion_nodes[active_fidget_index];
	const std::vector<int> &motion_child_nodes = fidget_motion_child_nodes[active_fidget_index];
	glm::vec3 body_up(0.0f, 1.0f, 0.0f);
	glm::vec3 body_right = glm::normalize(glm::cross(model_forward_direction, body_up));
	auto body_to_model = [&](glm::vec3 body_vector) {
		return body_vector.x * body_right + body_vector.y * body_up + body_vector.z * model_forward_direction;
	};

	// Walk parents first, so each change is measured against pose its parent already has
	std::vector<glm::mat4> global_transforms(poses.size(), glm::mat4(1.0f));
	for (int node_index : nodes_parent_first) {
		int parent_index = parent_of_node[node_index];
		glm::mat4 parent_global = parent_index >= 0 ? global_transforms[parent_index] : glm::mat4(1.0f);
		glm::mat3 parent_basis(parent_global);
		parent_basis[0] = glm::normalize(parent_basis[0]);
		parent_basis[1] = glm::normalize(parent_basis[1]);
		parent_basis[2] = glm::normalize(parent_basis[2]);
		glm::quat parent_rotation = glm::normalize(glm::quat_cast(parent_basis));
		NodePose &node_pose = poses[node_index];
		for (size_t motion_index = 0; motion_index < fidget_clip.motions.size(); ++motion_index) {
			if (motion_nodes[motion_index] != node_index) continue;
			const FidgetJointMotion &motion = fidget_clip.motions[motion_index];
			float motion_amount = sample_fidget_keys(motion.keys, fidget_time) * fidget_strength;
			glm::quat model_space_turn(1.0f, 0.0f, 0.0f, 0.0f);
			if (motion.motion_kind == FidgetMotionKind::turn) {
				model_space_turn = glm::angleAxis(glm::radians(motion_amount), glm::normalize(body_to_model(motion.body_vector)));
			} else {
				int child_index = motion_child_nodes[motion_index];
				glm::vec3 current_direction = parent_rotation * node_pose.rotation * poses[child_index].translation;
				if (glm::length(current_direction) < 1e-6f) continue;
				current_direction = glm::normalize(current_direction);
				glm::vec3 target_direction = glm::normalize(body_to_model(motion.body_vector));
				float cosine = glm::clamp(glm::dot(current_direction, target_direction), -1.0f, 1.0f);
				glm::vec3 turn_axis = glm::cross(current_direction, target_direction);
				if (glm::length(turn_axis) < 1e-6f) continue;
				float full_angle = std::acos(cosine);
				model_space_turn = glm::angleAxis(full_angle * glm::clamp(motion_amount, 0.0f, 1.0f), glm::normalize(turn_axis));
			}
			// Turn given in model space becomes a turn in parent space before it joins local rotation
			node_pose.rotation = glm::normalize(glm::inverse(parent_rotation) * model_space_turn * parent_rotation * node_pose.rotation);
		}
		global_transforms[node_index] = parent_global * compose_node_pose(node_pose);
	}
}
