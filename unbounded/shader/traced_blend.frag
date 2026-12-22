#version 330 core

// Ray traced frame laid over raster frame, GL blending mixes them
in vec2 screen_uv;
out vec4 blended_output;

uniform sampler2D traced_texture;
uniform float blend_weight;

void main()
{
	blended_output = vec4(texture(traced_texture, screen_uv).rgb, blend_weight);
}
