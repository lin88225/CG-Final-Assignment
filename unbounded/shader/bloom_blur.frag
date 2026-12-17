#version 330 core

// Separable Gaussian, run once across and once down for each pass
in vec2 screen_uv;
out vec3 blurred_output;

uniform sampler2D source_texture;
uniform vec2 blur_direction;

const float gaussian_weights[5] = float[5](0.227027, 0.1945946, 0.1216216, 0.054054, 0.016216);

void main()
{
	vec2 texel_step = blur_direction / vec2(textureSize(source_texture, 0));
	vec3 colour_sum = texture(source_texture, screen_uv).rgb * gaussian_weights[0];
	for (int tap_index = 1; tap_index < 5; ++tap_index) {
		colour_sum += texture(source_texture, screen_uv + texel_step * float(tap_index)).rgb * gaussian_weights[tap_index];
		colour_sum += texture(source_texture, screen_uv - texel_step * float(tap_index)).rgb * gaussian_weights[tap_index];
	}
	blurred_output = colour_sum;
}
