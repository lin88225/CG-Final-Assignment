#version 330 core

in vec3 world_position;
in vec3 world_normal;
in vec3 surface_colour;
in vec2 texture_coordinate;

// Lighting split so SSAO can darken ambient only
layout(location = 0) out vec3 direct_light_output;
layout(location = 1) out vec3 ambient_light_output;
layout(location = 2) out vec4 view_normal_output;

uniform sampler2D albedo_texture;
uniform mat4 view_matrix;
uniform vec3 key_light_direction;
uniform vec3 key_light_colour;
uniform vec3 ambient_sky_colour;
uniform vec3 ambient_ground_colour;
uniform float emissive_strength;
uniform float shadow_texel_size;
uniform float time_seconds;

void main()
{
	vec3 albedo = texture(albedo_texture, texture_coordinate).rgb * surface_colour;
	vec3 surface_normal = normalize(world_normal);
	// Thin two sided props light from whichever side faces camera
	if (!gl_FrontFacing) {
		surface_normal = -surface_normal;
	}
	float light_facing = max(dot(surface_normal, key_light_direction), 0.0);
	float shadow_amount = 1.0;

	direct_light_output = albedo * key_light_colour * light_facing * shadow_amount + albedo * emissive_strength;
	// Hemisphere ambient, sky from above and bounce from ground below
	vec3 hemisphere_light = mix(ambient_ground_colour, ambient_sky_colour, surface_normal.y * 0.5 + 0.5);
	ambient_light_output = albedo * hemisphere_light;
	view_normal_output = vec4(normalize(mat3(view_matrix) * surface_normal), 0.0);
}
