#version 330 core

in vec4 fragment_colour;
out vec4 ui_output;

void main()
{
	ui_output = fragment_colour;
}
