#version 330 core

in vec3 world_position;
in vec3 world_normal;
in vec3 surface_colour;
in vec2 texture_coordinate;

// Lighting split so SSAO can darken ambient only
layout(location = 0) out vec3 direct_light_output;
layout(location = 1) out vec3 ambient_light_output;
// Alpha marks character pixels
layout(location = 2) out vec4 view_normal_output;

uniform sampler2D albedo_texture;
uniform sampler2DShadow shadow_map;
uniform sampler2DShadow far_shadow_map;
uniform mat4 far_light_view_projection;
uniform float far_cascade_enabled;
uniform mat4 light_view_projection;
uniform mat4 view_matrix;
uniform vec3 key_light_direction;
uniform vec3 key_light_colour;
uniform vec3 ambient_sky_colour;
uniform vec3 ambient_ground_colour;
uniform float emissive_strength;
uniform float shadow_texel_size;
uniform vec3 point_light_position;
uniform vec3 point_light_colour;
uniform float point_light_range;
uniform vec3 camera_position;
uniform float time_seconds;
// Above zero on water floor only, then surface mirrors sky and clouds
uniform float water_surface_strength;
uniform float prop_fade_start;
uniform float prop_fade_end;
uniform float character_mask_value;
// Her parts behind this plane are cut away as she steps into a doorway, zero length means off
uniform vec4 character_clip_plane;

#include "sky_common.glsl"

// One cascade: lit fraction from 3 by 3 PCF, and how far inside map point lies (0 at edge, 1 well inside)
float sample_cascade(sampler2DShadow cascade_map, mat4 cascade_view_projection, vec3 offset_position, float texel_size, out float inside_amount)
{
	vec4 light_clip = cascade_view_projection * vec4(offset_position, 1.0);
	vec3 shadow_coordinate = light_clip.xyz / light_clip.w * 0.5 + 0.5;
	vec2 edge_distance = min(shadow_coordinate.xy, 1.0 - shadow_coordinate.xy);
	inside_amount = clamp(min(edge_distance.x, edge_distance.y) / 0.08, 0.0, 1.0);
	if (inside_amount <= 0.0 || shadow_coordinate.z > 1.0) {
		inside_amount = 0.0;
		return 1.0;
	}
	shadow_coordinate.z -= 0.0015;
	float lit_sum = 0.0;
	for (int offset_y = -1; offset_y <= 1; ++offset_y) {
		for (int offset_x = -1; offset_x <= 1; ++offset_x) {
			lit_sum += texture(cascade_map, shadow_coordinate + vec3(offset_x, offset_y, 0.0) * texel_size);
		}
	}
	return lit_sum / 9.0;
}

float sample_shadow(vec3 surface_normal, float light_facing)
{
	// Normal offset plus slope bias stops acne on grazing faces
	vec3 offset_position = world_position + surface_normal * 0.04 * (1.0 - light_facing + 0.2);
	float near_inside, far_inside;
	float near_lit = sample_cascade(shadow_map, light_view_projection, offset_position, shadow_texel_size, near_inside);
	if (far_cascade_enabled < 0.5 || near_inside >= 1.0) return near_lit;
	// Wider cascade needs a bigger offset, its texels are four and a half times larger
	vec3 far_offset_position = world_position + surface_normal * 0.18 * (1.0 - light_facing + 0.2);
	float far_lit = sample_cascade(far_shadow_map, far_light_view_projection, far_offset_position, shadow_texel_size, far_inside);
	// Far cascade fades to lit at its own edge, so shadows never stop on a hard line
	far_lit = mix(1.0, far_lit, far_inside);
	return mix(far_lit, near_lit, near_inside);
}

void main()
{
	if (character_mask_value > 0.5 && dot(character_clip_plane.xyz, character_clip_plane.xyz) > 0.25 && dot(character_clip_plane.xyz, world_position) + character_clip_plane.w < 0.0) discard;
	// Ordered dither fade, props dissolve in at distance with no fog to hide them
	if (prop_fade_end > 0.0) {
		float fade_amount = clamp((length(world_position - camera_position) - prop_fade_start) / (prop_fade_end - prop_fade_start), 0.0, 1.0);
		int bayer_matrix[16] = int[16](0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5);
		ivec2 pixel = ivec2(gl_FragCoord.xy);
		float threshold = (float(bayer_matrix[(pixel.y & 3) * 4 + (pixel.x & 3)]) + 0.5) / 16.0;
		if (fade_amount > threshold) discard;
	}
	vec3 albedo = texture(albedo_texture, texture_coordinate).rgb * surface_colour;
	vec3 surface_normal = normalize(world_normal);
	// Thin two sided props light from whichever side faces camera
	if (!gl_FrontFacing) {
		surface_normal = -surface_normal;
	}
	float light_facing = max(dot(surface_normal, key_light_direction), 0.0);
	float shadow_amount = light_facing > 0.0 ? sample_shadow(surface_normal, light_facing) : 0.0;

	direct_light_output = albedo * key_light_colour * light_facing * shadow_amount + albedo * emissive_strength;
	// Lamp: inverse square with smooth cut off at range, no shadow map in raster
	vec3 to_point_light = point_light_position - world_position;
	float point_distance = length(to_point_light);
	float range_fade = clamp(1.0 - pow(point_distance / point_light_range, 4.0), 0.0, 1.0);
	float point_facing = max(dot(surface_normal, to_point_light / max(point_distance, 1e-4)), 0.0);
	direct_light_output += albedo * point_light_colour * point_facing * range_fade * range_fade / (0.3 + 2.0 * point_distance * point_distance);
	// Hemisphere ambient, sky from above and bounce from ground below
	vec3 hemisphere_light = mix(ambient_ground_colour, ambient_sky_colour, surface_normal.y * 0.5 + 0.5);
	ambient_light_output = albedo * hemisphere_light;
	if (water_surface_strength > 0.0) {
		// Water mostly mirrors sky, ripples tilt normal, matt part keeps its shadows
		vec3 view_direction = normalize(world_position - camera_position);
		float view_distance = length(world_position - camera_position);
		vec3 rippled_normal = water_ripple_normal(world_position.xz, time_seconds, view_distance);
		direct_light_output = water_surface_colour(view_direction, rippled_normal, direct_light_output + ambient_light_output);
		direct_light_output += celestial_colour * 0.14 * water_glint(world_position.xz, time_seconds, view_distance) * shadow_amount;
		ambient_light_output = vec3(0.0);
	}
	view_normal_output = vec4(normalize(mat3(view_matrix) * surface_normal), character_mask_value);
}
