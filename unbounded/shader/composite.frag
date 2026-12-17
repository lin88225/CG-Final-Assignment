#version 330 core

in vec2 screen_uv;
out vec4 combined_output;

uniform sampler2D direct_light_texture;
uniform sampler2D ambient_light_texture;
uniform sampler2D occlusion_texture;
uniform sampler2D depth_texture;
uniform mat4 inverse_projection_matrix;
uniform vec3 fog_colour;
uniform float fog_density;
uniform float ambient_occlusion_enabled;
uniform float ambient_occlusion_strength;

void main()
{
	vec3 direct_light = texture(direct_light_texture, screen_uv).rgb;
	float depth_value = texture(depth_texture, screen_uv).r;
	// Sky pixels keep their colour, fog already lives in sky gradient
	if (depth_value >= 1.0) {
		combined_output = vec4(direct_light, 1.0);
		return;
	}
	vec3 ambient_light = texture(ambient_light_texture, screen_uv).rgb;
	float occlusion = texture(occlusion_texture, screen_uv).r;
	occlusion = mix(1.0, pow(occlusion, ambient_occlusion_strength), ambient_occlusion_enabled);
	vec3 lit_colour = direct_light + ambient_light * occlusion;

	vec4 view_position = inverse_projection_matrix * vec4(screen_uv * 2.0 - 1.0, depth_value * 2.0 - 1.0, 1.0);
	float view_distance = length(view_position.xyz / view_position.w);
	// Squared exponential fog hides edge of streamed chunk ring
	float fog_amount = 1.0 - exp(-pow(fog_density * view_distance, 2.0));
	combined_output = vec4(mix(lit_colour, fog_colour, fog_amount), 1.0);
}
