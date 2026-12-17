#version 330 core

// Hemisphere SSAO, method follows LearnOpenGL SSAO chapter
in vec2 screen_uv;
out float occlusion_output;

uniform sampler2D view_normal_texture;
uniform sampler2D depth_texture;
uniform sampler2D rotation_noise_texture;
uniform mat4 projection_matrix;
uniform mat4 inverse_projection_matrix;
uniform vec2 noise_uv_scale;
uniform float sample_radius;

const int kernel_size = 24;
uniform vec3 kernel_samples[kernel_size];

vec3 view_position_from_depth(vec2 uv)
{
	float depth_value = texture(depth_texture, uv).r;
	vec4 clip_position = vec4(uv * 2.0 - 1.0, depth_value * 2.0 - 1.0, 1.0);
	vec4 view_position = inverse_projection_matrix * clip_position;
	return view_position.xyz / view_position.w;
}

void main()
{
	float centre_depth = texture(depth_texture, screen_uv).r;
	if (centre_depth >= 1.0) {
		occlusion_output = 1.0;
		return;
	}
	vec3 surface_position = view_position_from_depth(screen_uv);
	vec3 surface_normal = normalize(texture(view_normal_texture, screen_uv).xyz);
	vec3 random_vector = normalize(texture(rotation_noise_texture, screen_uv * noise_uv_scale).xyz);
	// Gram Schmidt builds a tangent frame around normal with random spin
	vec3 tangent = normalize(random_vector - surface_normal * dot(random_vector, surface_normal));
	vec3 bitangent = cross(surface_normal, tangent);
	mat3 tangent_frame = mat3(tangent, bitangent, surface_normal);

	float occluded_sum = 0.0;
	for (int sample_index = 0; sample_index < kernel_size; ++sample_index) {
		vec3 sample_position = surface_position + tangent_frame * kernel_samples[sample_index] * sample_radius;
		vec4 sample_clip = projection_matrix * vec4(sample_position, 1.0);
		vec2 sample_uv = sample_clip.xy / sample_clip.w * 0.5 + 0.5;
		float scene_depth_at_sample = view_position_from_depth(sample_uv).z;
		// Range check stops far background darkening near edges
		float range_weight = smoothstep(0.0, 1.0, sample_radius / abs(surface_position.z - scene_depth_at_sample));
		occluded_sum += (scene_depth_at_sample >= sample_position.z + 0.025 ? 1.0 : 0.0) * range_weight;
	}
	occlusion_output = 1.0 - occluded_sum / float(kernel_size);
}
