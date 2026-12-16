#version 330 core

// Tone map, gamma and PS1 look, drawn at window size from low resolution frame
in vec2 screen_uv;
out vec4 screen_output;

uniform sampler2D direct_light_texture;
uniform sampler2D ambient_light_texture;
uniform vec2 internal_resolution;
uniform float exposure;

// ACES curve fit by Krzysztof Narkowicz
vec3 aces_tone_map(vec3 linear_colour)
{
	return clamp((linear_colour * (2.51 * linear_colour + 0.03)) / (linear_colour * (2.43 * linear_colour + 0.59) + 0.14), 0.0, 1.0);
}

void main()
{
	vec2 internal_pixel = screen_uv * internal_resolution;
	ivec2 pixel_index = ivec2(internal_pixel);
	// Nearest fetch keeps chunky pixels when scaled up
	// Sum of both light targets until composite pass arrives
	vec3 hdr_colour = (texelFetch(direct_light_texture, pixel_index, 0).rgb + texelFetch(ambient_light_texture, pixel_index, 0).rgb) * exposure;

	vec3 display_colour = pow(aces_tone_map(hdr_colour), vec3(1.0 / 2.2));

	screen_output = vec4(clamp(display_colour, 0.0, 1.0), 1.0);
}
