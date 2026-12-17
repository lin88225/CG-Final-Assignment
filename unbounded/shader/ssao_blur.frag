#version 330 core

// 4 by 4 box blur matches 4 by 4 noise tile, so noise pattern cancels out
in vec2 screen_uv;
out float blurred_occlusion_output;

uniform sampler2D occlusion_texture;

void main()
{
	vec2 texel_size = 1.0 / vec2(textureSize(occlusion_texture, 0));
	float occlusion_sum = 0.0;
	for (int offset_y = -2; offset_y < 2; ++offset_y) {
		for (int offset_x = -2; offset_x < 2; ++offset_x) {
			occlusion_sum += texture(occlusion_texture, screen_uv + vec2(offset_x, offset_y) * texel_size).r;
		}
	}
	blurred_occlusion_output = occlusion_sum / 16.0;
}
