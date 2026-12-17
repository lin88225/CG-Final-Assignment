#version 330 core

// Snaps character outline to a coarser pixel grid: each block on her edge becomes all character or all background
in vec2 screen_uv;
out vec4 pixelated_output;

uniform sampler2D combined_texture;
uniform sampler2D view_normal_texture;
uniform int block_size;

void main()
{
	ivec2 pixel_index = ivec2(gl_FragCoord.xy);
	ivec2 texture_size_in_pixels = textureSize(combined_texture, 0);
	ivec2 block_origin = (pixel_index / block_size) * block_size;
	vec3 character_sum = vec3(0.0);
	vec3 background_sum = vec3(0.0);
	float character_count = 0.0;
	float background_count = 0.0;
	for (int offset_y = 0; offset_y < block_size; ++offset_y) {
		for (int offset_x = 0; offset_x < block_size; ++offset_x) {
			ivec2 sample_index = min(block_origin + ivec2(offset_x, offset_y), texture_size_in_pixels - 1);
			vec3 sample_colour = texelFetch(combined_texture, sample_index, 0).rgb;
			if (texelFetch(view_normal_texture, sample_index, 0).a > 0.5) {
				character_sum += sample_colour;
				character_count += 1.0;
			} else {
				background_sum += sample_colour;
				background_count += 1.0;
			}
		}
	}
	float block_area = float(block_size * block_size);
	bool own_pixel_is_character = texelFetch(view_normal_texture, pixel_index, 0).a > 0.5;
	vec3 own_colour = texelFetch(combined_texture, pixel_index, 0).rgb;
	// Only blocks on silhouette change, so outline steps while face and clothes keep full detail
	// Mostly character: background pixels take character average, filling block out
	// Mostly background: character pixels take background average, cutting block away
	bool block_is_mostly_character = character_count * 2.0 >= block_area;
	if (block_is_mostly_character && !own_pixel_is_character) {
		pixelated_output = vec4(character_sum / character_count, 1.0);
	} else if (!block_is_mostly_character && own_pixel_is_character && background_count > 0.0) {
		pixelated_output = vec4(background_sum / background_count, 1.0);
	} else {
		pixelated_output = vec4(own_colour, 1.0);
	}
}
