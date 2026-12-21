#version 330 core

// Tone map and gamma, drawn at window size from internal resolution frame
in vec2 screen_uv;
out vec4 screen_output;

uniform sampler2D combined_texture;
uniform sampler2D bloom_texture;
uniform sampler2D occlusion_texture;
uniform sampler2D traced_texture;
uniform vec2 internal_resolution;
uniform float exposure;
uniform float bloom_strength;
uniform float bloom_enabled;
uniform vec3 fade_colour;
uniform float fade_amount;
uniform int debug_view;

// ACES curve fit by Krzysztof Narkowicz
vec3 aces_tone_map(vec3 linear_colour)
{
	return clamp((linear_colour * (2.51 * linear_colour + 0.03)) / (linear_colour * (2.43 * linear_colour + 0.59) + 0.14), 0.0, 1.0);
}

void main()
{
	vec2 internal_pixel = screen_uv * internal_resolution;
	ivec2 pixel_index = ivec2(internal_pixel);
	// Smooth filtering when scaled up, no chunky pixels
	vec3 hdr_colour = texture(combined_texture, screen_uv).rgb * exposure;
	if (bloom_enabled > 0.5) {
		hdr_colour += texture(bloom_texture, screen_uv).rgb * bloom_strength;
	}

	vec3 display_colour = pow(aces_tone_map(hdr_colour), vec3(1.0 / 2.2));
	if (debug_view == 1) display_colour = vec3(texelFetch(occlusion_texture, pixel_index, 0).r);
	if (debug_view == 2) display_colour = pow(aces_tone_map(texture(bloom_texture, screen_uv).rgb * 2.0), vec3(1.0 / 2.2));
	if (debug_view == 3) display_colour = pow(aces_tone_map(texture(traced_texture, screen_uv).rgb * exposure), vec3(1.0 / 2.2));

	display_colour = mix(display_colour, fade_colour, fade_amount);
	screen_output = vec4(clamp(display_colour, 0.0, 1.0), 1.0);
}
