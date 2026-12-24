#version 330 core

// Weather particles live in a box that wraps round camera, so it never runs out
uniform mat4 view_projection;
uniform vec3 camera_position;
uniform vec3 camera_right;
uniform vec3 camera_up;
uniform float time_seconds;
uniform int particle_style;
uniform vec3 wind_direction;

out vec2 particle_uv;
out float particle_fade;

float hash_to_unit(uint seed_value)
{
	seed_value ^= seed_value >> 16;
	seed_value *= 0x7feb352du;
	seed_value ^= seed_value >> 15;
	seed_value *= 0x846ca68bu;
	seed_value ^= seed_value >> 16;
	return float(seed_value & 0xffffffu) / 16777215.0;
}

void main()
{
	uint particle_id = uint(gl_InstanceID);
	vec3 random_base = vec3(hash_to_unit(particle_id * 3u + 1u), hash_to_unit(particle_id * 3u + 2u), hash_to_unit(particle_id * 3u + 3u));
	vec3 box_size = vec3(36.0, 18.0, 36.0);
	float fall_speed = 1.0;
	vec2 quad_half_size = vec2(0.03, 0.03);
	// Steady drift grows with time, sway is a bounded wobble that does not, so flakes never speed up the longer the game runs
	vec3 drift = vec3(0.0);
	vec3 sway = vec3(0.0);
	if (particle_style == 1) { fall_speed = 14.0; quad_half_size = vec2(0.008, 0.45); drift = wind_direction * 1.5; }
	if (particle_style == 2) { fall_speed = 1.1; quad_half_size = vec2(0.035, 0.035); sway = vec3(sin(time_seconds * 0.7 + random_base.x * 30.0) * 0.7, 0.0, cos(time_seconds * 0.5 + random_base.z * 30.0)); }
	if (particle_style == 3) { fall_speed = 0.8; quad_half_size = vec2(0.05, 0.03); drift = wind_direction * 1.2; sway = vec3(sin(time_seconds + random_base.y * 20.0) * 0.6, 0.0, 0.0); }
	if (particle_style == 4) { fall_speed = 0.05; quad_half_size = vec2(0.015, 0.015); sway = vec3(sin(time_seconds * 0.3 + random_base.x * 40.0), cos(time_seconds * 0.4 + random_base.y * 30.0) * 0.75, 0.0); }
	// Own random number for speed, sharing the height one made flakes bunch into layers as time passed
	fall_speed *= 0.75 + 0.5 * hash_to_unit(particle_id * 7u + 13u);
	// Flakes come in many sizes, most small and a few big, like soft crosses seen at different distances
	if (particle_style == 2) {
		float size_random = hash_to_unit(particle_id * 5u + 11u);
		quad_half_size *= 0.8 + 3.2 * size_random * size_random * size_random;
	}

	vec3 travelled = drift * time_seconds + sway - vec3(0.0, fall_speed * time_seconds, 0.0);
	vec3 base_position = random_base * box_size + travelled;
	// Wrap into box centred on camera
	vec3 relative_position = mod(base_position - camera_position + box_size * 0.5, box_size) - box_size * 0.5;
	vec3 particle_centre = camera_position + relative_position;

	int corner_index = gl_VertexID % 6;
	vec2 corner_offsets[6] = vec2[6](vec2(-1, -1), vec2(1, -1), vec2(1, 1), vec2(-1, -1), vec2(1, 1), vec2(-1, 1));
	vec2 corner = corner_offsets[corner_index];
	particle_uv = corner;
	// Rain streaks stay vertical, everything else faces camera
	vec3 up_axis = particle_style == 1 ? vec3(0.0, 1.0, 0.0) : camera_up;
	vec3 world_position = particle_centre + camera_right * corner.x * quad_half_size.x + up_axis * corner.y * quad_half_size.y;
	// Fade near box walls so wrapping never pops
	vec3 edge_distance = box_size * 0.5 - abs(relative_position);
	particle_fade = clamp(min(min(edge_distance.x, edge_distance.y), edge_distance.z) / 3.0, 0.0, 1.0);
	// Flakes right in front of lens would fill screen, so they fade out under two metres
	particle_fade *= smoothstep(0.8, 2.0, length(relative_position));
	gl_Position = view_projection * vec4(world_position, 1.0);
}
