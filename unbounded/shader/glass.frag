#version 330 core

// Clear glass in raster: what lies behind is shifted along facet normal, as if bent passing through,
// sky is mirrored in rim by Fresnel, and sun leaves a small hard highlight
in vec3 world_position;
in vec3 world_normal;
in vec3 glass_tint;
out vec4 glass_output;

#include "sky_common.glsl"

uniform sampler2D scene_colour_texture;
uniform mat4 view_matrix;
uniform vec3 camera_position;
uniform float refractive_index;
uniform vec3 key_light_direction;
uniform vec3 key_light_colour;
uniform vec3 fog_colour;
uniform float fog_density;

void main()
{
	vec3 to_surface = world_position - camera_position;
	float view_distance = length(to_surface);
	vec3 view_direction = to_surface / view_distance;
	vec3 surface_normal = normalize(world_normal);
	// Culling is off, back facets turn their normal to camera
	if (dot(surface_normal, view_direction) > 0.0) surface_normal = -surface_normal;

	// Bend strength grows with index and falls with distance, so near glass warps most
	vec3 view_space_normal = mat3(view_matrix) * surface_normal;
	vec2 screen_position = gl_FragCoord.xy / vec2(textureSize(scene_colour_texture, 0));
	vec2 bent_position = clamp(screen_position - view_space_normal.xy * (refractive_index - 1.0) * 0.25 / max(view_distance * 0.3, 1.0), vec2(0.001), vec2(0.999));
	float facing_amount = clamp(dot(-view_direction, surface_normal), 0.0, 1.0);
	// Light crossing glass near rim travels further through it, so edges tint and darken more
	vec3 rim_absorption = mix(glass_tint * glass_tint * 0.7, glass_tint, facing_amount);
	vec3 seen_through = texture(scene_colour_texture, bent_position).rgb * rim_absorption;

	float facing = facing_amount;
	float base_reflectance = pow((refractive_index - 1.0) / (refractive_index + 1.0), 2.0);
	float fresnel = base_reflectance + (1.0 - base_reflectance) * pow(1.0 - facing, 5.0);
	vec3 reflected_direction = reflect(view_direction, surface_normal);
	vec3 reflected_colour = sky_radiance(reflected_direction);
	float highlight = pow(max(dot(reflected_direction, key_light_direction), 0.0), 120.0);

	vec3 glass_colour = mix(seen_through, reflected_colour, fresnel) + key_light_colour * highlight;
	float fog_amount = 1.0 - exp(-pow(fog_density * view_distance, 2.0));
	glass_output = vec4(mix(glass_colour, fog_colour, fog_amount), 1.0);
}
