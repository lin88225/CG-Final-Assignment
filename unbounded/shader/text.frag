#version 330 core

out vec4 text_output;
uniform vec4 text_colour;

void main()
{
	text_output = text_colour;
}
