#version 330 core

// Keeps only light above threshold, soft knee avoids hard edge
in vec2 screen_uv;
out vec3 bright_output;

uniform sampler2D combined_texture;
uniform float exposure;
uniform float bloom_threshold;

void main()
{
	vec2 texel_size = 1.0 / vec2(textureSize(combined_texture, 0));
	// Four taps while downsampling to half size
	vec3 colour_sum = texture(combined_texture, screen_uv + texel_size * vec2(-0.5, -0.5)).rgb
		+ texture(combined_texture, screen_uv + texel_size * vec2(0.5, -0.5)).rgb
		+ texture(combined_texture, screen_uv + texel_size * vec2(-0.5, 0.5)).rgb
		+ texture(combined_texture, screen_uv + texel_size * vec2(0.5, 0.5)).rgb;
	vec3 exposed_colour = colour_sum * 0.25 * exposure;
	float brightness = max(max(exposed_colour.r, exposed_colour.g), exposed_colour.b);
	float knee = 0.5;
	float soft_part = clamp(brightness - bloom_threshold + knee, 0.0, 2.0 * knee);
	soft_part = soft_part * soft_part / (4.0 * knee + 1e-4);
	float contribution = max(soft_part, brightness - bloom_threshold) / max(brightness, 1e-4);
	bright_output = exposed_colour * contribution;
}
