#version 330 core

layout(location = 0) in vec2 pixel_position;

uniform vec2 window_size;

void main()
{
	vec2 normalised = pixel_position / window_size * 2.0 - 1.0;
	gl_Position = vec4(normalised.x, -normalised.y, 0.0, 1.0);
}
