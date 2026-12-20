#version 330 core

// Clear standing water: floor and legs show through with a teal tint that deepens with path length,
// and surface reflects room by marching reflected ray across depth buffer
in vec3 world_position;
out vec4 water_output;

#include "sky_common.glsl"

uniform sampler2D scene_colour_texture;
uniform sampler2D scene_depth_texture;
uniform mat4 view_matrix;
uniform mat4 projection_matrix;
uniform vec3 camera_position;
uniform vec3 water_absorption;
uniform vec3 water_scatter_colour;
uniform vec3 fog_colour;
uniform float fog_density;
uniform float time_seconds;

float view_depth_at(vec2 screen_position)
{
	float depth_value = texture(scene_depth_texture, screen_position).r;
	// Linear view space z from stored depth, z is negative in front of camera
	return -projection_matrix[3][2] / (depth_value * 2.0 - 1.0 + projection_matrix[2][2]);
}

vec2 project_to_screen(vec3 view_position)
{
	vec4 clip_position = projection_matrix * vec4(view_position, 1.0);
	return clip_position.xy / clip_position.w * 0.5 + 0.5;
}

void main()
{
	vec3 to_surface = world_position - camera_position;
	float view_distance = length(to_surface);
	vec3 view_direction = to_surface / view_distance;
	vec3 surface_normal = water_ripple_normal(world_position.xz, time_seconds, view_distance);
	vec2 screen_position = gl_FragCoord.xy / vec2(textureSize(scene_colour_texture, 0));

	// Seen through water: ripples bend what lies under surface a little
	vec2 refracted_position = clamp(screen_position + surface_normal.xz * 0.035, vec2(0.001), vec2(0.999));
	// Refracted sample must lie under water, else it would pull in something in front of surface
	if (view_depth_at(refracted_position) > (view_matrix * vec4(world_position, 1.0)).z) refracted_position = screen_position;
	vec3 under_colour = texture(scene_colour_texture, refracted_position).rgb;
	// Path through water to whatever lies under it, from depth buffer: same ray, distance scales with view depth
	float surface_view_depth = (view_matrix * vec4(world_position, 1.0)).z;
	float under_view_depth = view_depth_at(refracted_position);
	float path_length = clamp(view_distance * (under_view_depth / surface_view_depth - 1.0), 0.0, 30.0);
	vec3 transmittance = exp(-water_absorption * path_length);
	vec3 refracted_colour = under_colour * transmittance + water_scatter_colour * (1.0 - transmittance);

	// Reflection: march along reflected ray in view space, stop where it passes behind depth buffer
	vec3 reflected_direction = reflect(view_direction, surface_normal);
	vec3 march_position = (view_matrix * vec4(world_position, 1.0)).xyz;
	vec3 march_direction = mat3(view_matrix) * reflected_direction;
	vec3 reflected_colour = fog_colour;
	float step_length = 0.25;
	for (int step_index = 0; step_index < 20; ++step_index) {
		march_position += march_direction * step_length;
		step_length *= 1.18;
		vec2 march_screen = project_to_screen(march_position);
		bool left_screen = any(lessThan(march_screen, vec2(0.0))) || any(greaterThan(march_screen, vec2(1.0)));
		if (left_screen || march_position.z > -0.05) {
			// Ray left screen: nearest edge pixel stands in, faded toward fog, better than fog alone for walls just out of view
			if (left_screen && step_index > 0) reflected_colour = mix(fog_colour, texture(scene_colour_texture, clamp(march_screen, vec2(0.002), vec2(0.998))).rgb, 0.55);
			break;
		}
		float scene_depth = view_depth_at(march_screen);
		float depth_gap = scene_depth - march_position.z;
		if (depth_gap > 0.0 && depth_gap < step_length * 2.5 + 0.2) {
			// Fade near screen edges, where missing data would show as a hard cut
			vec2 edge_distance = min(march_screen, 1.0 - march_screen);
			float edge_fade = smoothstep(0.0, 0.08, min(edge_distance.x, edge_distance.y));
			reflected_colour = mix(fog_colour, texture(scene_colour_texture, march_screen).rgb, edge_fade);
			break;
		}
	}

	float facing = clamp(dot(-view_direction, surface_normal), 0.0, 1.0);
	// Schlick Fresnel with a raised floor, so surface always mirrors room a little like reference pools
	float fresnel = 0.12 + 0.88 * pow(1.0 - facing, 5.0);
	vec3 surface_colour = mix(refracted_colour, reflected_colour, fresnel);
	float fog_amount = 1.0 - exp(-pow(fog_density * view_distance, 2.0));
	water_output = vec4(mix(surface_colour, fog_colour, fog_amount), 1.0);
}
