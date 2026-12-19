#version 330 core

// Tone map, gamma and PS1 look, drawn at window size from low resolution frame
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
uniform float ps1_effects_enabled;
uniform vec3 fade_colour;
uniform float fade_amount;
uniform int debug_view;

// ACES curve fit by Krzysztof Narkowicz
vec3 aces_tone_map(vec3 linear_colour)
{
	return clamp((linear_colour * (2.51 * linear_colour + 0.03)) / (linear_colour * (2.43 * linear_colour + 0.59) + 0.14), 0.0, 1.0);
}

float bayer_threshold(ivec2 pixel)
{
	int bayer_matrix[16] = int[16](0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5);
	return (float(bayer_matrix[(pixel.y & 3) * 4 + (pixel.x & 3)]) + 0.5) / 16.0 - 0.5;
}

void main()
{
	vec2 internal_pixel = screen_uv * internal_resolution;
	ivec2 pixel_index = ivec2(internal_pixel);
	// Nearest fetch keeps chunky pixels when scaled up
	vec3 hdr_colour = texelFetch(combined_texture, pixel_index, 0).rgb * exposure;
	if (bloom_enabled > 0.5) {
		hdr_colour += texture(bloom_texture, screen_uv).rgb * bloom_strength;
	}

	vec3 display_colour = pow(aces_tone_map(hdr_colour), vec3(1.0 / 2.2));
	if (debug_view == 1) display_colour = vec3(texelFetch(occlusion_texture, pixel_index, 0).r);
	if (debug_view == 2) display_colour = pow(aces_tone_map(texture(bloom_texture, screen_uv).rgb * 2.0), vec3(1.0 / 2.2));
	if (debug_view == 3) display_colour = pow(aces_tone_map(texture(traced_texture, screen_uv).rgb * exposure), vec3(1.0 / 2.2));

	if (ps1_effects_enabled > 0.5 && debug_view == 0) {
		// 18 bit colour with a light ordered dither, gentler than a real PS1 frame buffer
		display_colour = floor(display_colour * 63.0 + 0.5 + bayer_threshold(pixel_index) * 0.6) / 63.0;
		// Very faint scanline on lower half of each low resolution pixel
		float row_fraction = fract(internal_pixel.y);
		display_colour *= row_fraction < 0.5 ? 0.975 : 1.0;
	}
	display_colour = mix(display_colour, fade_colour, fade_amount);
	screen_output = vec4(clamp(display_colour, 0.0, 1.0), 1.0);
}
