#version 330 core

// Screen space triangles for dialogue bubble, positions in window pixels, top left origin
layout(location = 0) in vec2 pixel_position;
layout(location = 1) in vec4 vertex_colour;

uniform vec2 window_size;

out vec4 fragment_colour;

void main()
{
	vec2 normalised = pixel_position / window_size * 2.0 - 1.0;
	gl_Position = vec4(normalised.x, -normalised.y, 0.0, 1.0);
	fragment_colour = vertex_colour;
}
